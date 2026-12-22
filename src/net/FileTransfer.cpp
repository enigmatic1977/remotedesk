#include <winsock2.h>
#include "FileTransfer.h"
#include <algorithm>
#include <cstring>

namespace {

std::string Base64Enc(const BYTE* data, size_t len) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t b = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) b |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < len) b |= static_cast<uint32_t>(data[i + 2]);
        out.push_back(tbl[(b >> 18) & 0x3F]);
        out.push_back(tbl[(b >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? tbl[(b >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? tbl[b & 0x3F] : '=');
    }
    return out;
}

std::vector<BYTE> Base64Dec(const std::string& in) {
    static int T[256];
    static bool init = false;
    if (!init) {
        for (int i = 0; i < 256; ++i) T[i] = -1;
        const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) T[static_cast<unsigned char>(tbl[i])] = i;
        init = true;
    }
    std::vector<BYTE> out;
    out.reserve((in.size() / 4) * 3);
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (T[c] == -1) {
            if (c == '=') break;
            continue;
        }
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<BYTE>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::wstring BaseName(const std::wstring& p) {
    size_t pos = p.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? p : p.substr(pos + 1);
}

bool IsSafeRelPath(const std::wstring& rel) {
    if (rel.empty()) return false;
    if (rel.find(L"..") != std::wstring::npos) return false;
    if (rel.find(L':') != std::wstring::npos) return false;
    if (rel[0] == L'\\' || rel[0] == L'/') return false;
    return true;
}

std::vector<std::string> SplitColon(const std::string& s, size_t maxParts) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (parts.size() + 1 < maxParts) {
        size_t pos = s.find(':', start);
        if (pos == std::string::npos) break;
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    parts.push_back(s.substr(start));
    return parts;
}

} // namespace

FileTransfer::~FileTransfer() {
    Reset();
}

void FileTransfer::CloseSendState() {
    if (m_sendState.hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_sendState.hFile);
        m_sendState.hFile = INVALID_HANDLE_VALUE;
    }
    m_sendState = SendState{};
}

void FileTransfer::Reset() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        CloseSendState();
        m_offeredItems.clear();
        m_offeredTransferId = 0;
        m_buildingEntries.clear();
        m_buildingTransferId = 0;
        m_streamCancelled = true;
        m_streamChunks.clear();
        m_streamCarry.clear();
        m_streamCarryOff = 0;
        m_streamFileId = 0;
    }
    m_streamCv.notify_all();
}

void FileTransfer::CollectPathRecursive(const std::wstring& fullPath, const std::wstring& relPath,
                                        uint32_t& nextId, std::vector<OutItem>& items) {
    DWORD attrs = GetFileAttributesW(fullPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return;

    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        OutItem dirItem{};
        dirItem.fileId = nextId++;
        dirItem.isDir = true;
        dirItem.size = 0;
        dirItem.fullPath = fullPath;
        dirItem.relPath = relPath;
        items.push_back(std::move(dirItem));

        WIN32_FIND_DATAW fd{};
        std::wstring pattern = fullPath + L"\\*";
        HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                CollectPathRecursive(fullPath + L"\\" + fd.cFileName, relPath + L"\\" + fd.cFileName, nextId, items);
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
    } else {
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        uint64_t fsize = 0;
        if (GetFileAttributesExW(fullPath.c_str(), GetFileExInfoStandard, &fad)) {
            fsize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        }
        OutItem fileItem{};
        fileItem.fileId = nextId++;
        fileItem.isDir = false;
        fileItem.size = fsize;
        fileItem.fullPath = fullPath;
        fileItem.relPath = relPath;
        items.push_back(std::move(fileItem));
    }
}

bool FileTransfer::QueueManifest(const std::vector<std::wstring>& paths, std::vector<std::string>& outControlMsgs) {
    outControlMsgs.clear();
    if (paths.empty()) return false;

    std::vector<OutItem> items;
    uint32_t fileIdCursor = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        fileIdCursor = m_nextFileId;
    }

    for (const auto& p : paths) {
        std::wstring base = BaseName(p);
        if (!base.empty()) CollectPathRecursive(p, base, fileIdCursor, items);
    }
    if (items.empty()) return false;

    uint64_t totalBytes = 0;
    for (const auto& it : items) totalBytes += it.size;

    std::lock_guard<std::mutex> lock(m_mutex);
    CloseSendState();
    m_nextFileId = fileIdCursor;
    uint32_t tid = m_nextTransferId++;
    m_offeredTransferId = tid;
    m_offeredItems = std::move(items);

    outControlMsgs.push_back("__RD_FILE__:START:" + std::to_string(tid) + ":" +
        std::to_string(m_offeredItems.size()) + ":" + std::to_string(totalBytes));
    for (const auto& it : m_offeredItems) {
        std::string utf8 = WideToUtf8(it.relPath);
        std::string b64 = Base64Enc(reinterpret_cast<const BYTE*>(utf8.data()), utf8.size());
        outControlMsgs.push_back("__RD_FILE__:ITEM:" + std::to_string(tid) + ":" +
            std::to_string(it.fileId) + ":" + (it.isDir ? "1" : "0") + ":" +
            std::to_string(it.size) + ":" + b64);
    }
    outControlMsgs.push_back("__RD_FILE__:GO:" + std::to_string(tid));
    return true;
}

bool FileTransfer::StartPullFile(uint32_t transferId, uint32_t fileId, bool isP2P, std::string& outErrMsg) {
    outErrMsg.clear();
    std::lock_guard<std::mutex> lock(m_mutex);
    CloseSendState();
    if (transferId != m_offeredTransferId) return false;

    const OutItem* found = nullptr;
    for (const auto& it : m_offeredItems) {
        if (it.fileId == fileId) {
            found = &it;
            break;
        }
    }
    if (!found || found->isDir) return false;
    if (!isP2P && found->size > RELAY_MAX_BYTES) {
        outErrMsg = "__RD_FILE__:ERR:" + std::to_string(transferId);
        return false;
    }
    if (found->size == 0) return true;

    HANDLE hFile = CreateFileW(found->fullPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        outErrMsg = "__RD_FILE__:ERR:" + std::to_string(transferId);
        return false;
    }

    uint32_t cSize = isP2P ? static_cast<uint32_t>(UDP_CHUNK_SIZE) : static_cast<uint32_t>(RELAY_CHUNK_SIZE);
    uint32_t cCount = static_cast<uint32_t>((found->size + cSize - 1) / cSize);

    m_sendState.hFile = hFile;
    m_sendState.transferId = transferId;
    m_sendState.fileId = fileId;
    m_sendState.totalSize = found->size;
    m_sendState.chunkSize = cSize;
    m_sendState.chunkCount = cCount;
    m_sendState.windowStart = 0;
    m_sendState.p2p = isP2P;
    m_sendState.acked.assign(cCount, 0);
    m_sendState.sentAt.assign(cCount, std::chrono::steady_clock::time_point{});
    return true;
}

void FileTransfer::CancelOutgoing(uint32_t transferId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_sendState.transferId == transferId || transferId == 0) {
        CloseSendState();
    }
}

bool FileTransfer::TickSend(bool isP2P, uintptr_t udpSockPtr, const void* peerAddrPtr, int peerAddrLen,
                            std::vector<std::string>& outRelayMsgs) {
    outRelayMsgs.clear();
    SOCKET udpSock = static_cast<SOCKET>(udpSockPtr);
    const sockaddr* peerAddr = static_cast<const sockaddr*>(peerAddrPtr);

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_sendState.hFile == INVALID_HANDLE_VALUE) return false;

    if (isP2P && udpSock != INVALID_SOCKET && m_sendState.p2p && peerAddr) {
        auto now = std::chrono::steady_clock::now();
        std::vector<BYTE> buf(sizeof(FileChunkHeader) + UDP_CHUNK_SIZE);
        int sentInWindow = 0;

        for (uint32_t i = m_sendState.windowStart; i < m_sendState.chunkCount && sentInWindow < WINDOW_SIZE; ++i) {
            if (m_sendState.acked[i]) continue;
            if (m_sendState.sentAt[i].time_since_epoch().count() != 0 &&
                now - m_sendState.sentAt[i] < std::chrono::milliseconds(180)) {
                ++sentInWindow;
                continue;
            }

            LARGE_INTEGER off{};
            off.QuadPart = static_cast<LONGLONG>(i) * UDP_CHUNK_SIZE;
            SetFilePointerEx(m_sendState.hFile, off, nullptr, FILE_BEGIN);
            DWORD read = 0;
            if (!ReadFile(m_sendState.hFile, buf.data() + sizeof(FileChunkHeader), UDP_CHUNK_SIZE, &read, nullptr) || read == 0) {
                break;
            }

            FileChunkHeader hdr{};
            memcpy(hdr.magic, "FCHK", 4);
            hdr.fileId = m_sendState.fileId;
            hdr.chunkIndex = i;
            hdr.chunkCount = m_sendState.chunkCount;
            hdr.chunkLen = read;
            memcpy(buf.data(), &hdr, sizeof(hdr));

            sendto(udpSock, reinterpret_cast<const char*>(buf.data()), static_cast<int>(sizeof(hdr) + read), 0,
                peerAddr, peerAddrLen);
            m_sendState.sentAt[i] = now;
            ++sentInWindow;
        }
        return true;
    }

    // Relay TCP fallback
    std::vector<BYTE> buf(RELAY_CHUNK_SIZE);
    for (int burst = 0; burst < 4 && m_sendState.hFile != INVALID_HANDLE_VALUE; ++burst) {
        if (m_sendState.windowStart >= m_sendState.chunkCount) {
            CloseSendState();
            return false;
        }
        uint32_t idx = m_sendState.windowStart++;
        LARGE_INTEGER off{};
        off.QuadPart = static_cast<LONGLONG>(idx) * RELAY_CHUNK_SIZE;
        SetFilePointerEx(m_sendState.hFile, off, nullptr, FILE_BEGIN);
        DWORD read = 0;
        if (!ReadFile(m_sendState.hFile, buf.data(), RELAY_CHUNK_SIZE, &read, nullptr)) break;

        std::string b64 = Base64Enc(buf.data(), read);
        outRelayMsgs.push_back("__RD_FILE__:CHUNK:" + std::to_string(m_sendState.fileId) + ":" +
            std::to_string(idx) + ":" + b64);

        if (m_sendState.windowStart >= m_sendState.chunkCount) {
            CloseSendState();
            return false;
        }
    }
    return m_sendState.hFile != INVALID_HANDLE_VALUE;
}

bool FileTransfer::OnUdpAck(const BYTE* pkt, size_t len) {
    if (len < sizeof(FileAckHeader)) return false;
    FileAckHeader ack{};
    memcpy(&ack, pkt, sizeof(ack));

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_sendState.hFile == INVALID_HANDLE_VALUE) return false;
    if (ack.fileId != m_sendState.fileId || ack.chunkIndex >= m_sendState.chunkCount) return false;

    m_sendState.acked[ack.chunkIndex] = 1;
    while (m_sendState.windowStart < m_sendState.chunkCount && m_sendState.acked[m_sendState.windowStart]) {
        ++m_sendState.windowStart;
    }
    if (m_sendState.windowStart >= m_sendState.chunkCount) {
        CloseSendState();
    }
    return true;
}

bool FileTransfer::OnControlMessage(const std::string& payload,
                                    bool& outManifestReady, uint32_t& outTransferId, std::vector<RemoteFileEntry>& outEntries,
                                    bool& outPullRequested, uint32_t& outPullTid, uint32_t& outPullFid,
                                    bool& outCancelRequested, uint32_t& outCancelTid,
                                    bool& outRelayLimitErr) {
    outManifestReady = false;
    outPullRequested = false;
    outCancelRequested = false;
    outRelayLimitErr = false;

    const std::string prefix = "__RD_FILE__:";
    if (payload.compare(0, prefix.size(), prefix) != 0) return false;
    std::string body = payload.substr(prefix.size());

    if (body.compare(0, 6, "START:") == 0) {
        auto parts = SplitColon(body.substr(6), 3);
        if (parts.size() < 3) return true;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_buildingTransferId = static_cast<uint32_t>(strtoul(parts[0].c_str(), nullptr, 10));
        m_buildingEntries.clear();
        return true;
    }

    if (body.compare(0, 5, "ITEM:") == 0) {
        auto parts = SplitColon(body.substr(5), 5);
        if (parts.size() < 5) return true;
        uint32_t tid = static_cast<uint32_t>(strtoul(parts[0].c_str(), nullptr, 10));
        uint32_t fid = static_cast<uint32_t>(strtoul(parts[1].c_str(), nullptr, 10));
        bool isDir = (parts[2] == "1");
        uint64_t fsize = strtoull(parts[3].c_str(), nullptr, 10);
        std::vector<BYTE> raw = Base64Dec(parts[4]);
        std::wstring rel = Utf8ToWide(std::string(raw.begin(), raw.end()));
        if (!IsSafeRelPath(rel)) return true;

        std::lock_guard<std::mutex> lock(m_mutex);
        if (tid == m_buildingTransferId) {
            m_buildingEntries.push_back(RemoteFileEntry{ fid, isDir, fsize, std::move(rel) });
        }
        return true;
    }

    if (body.compare(0, 3, "GO:") == 0) {
        uint32_t tid = static_cast<uint32_t>(strtoul(body.substr(3).c_str(), nullptr, 10));
        std::lock_guard<std::mutex> lock(m_mutex);
        if (tid == m_buildingTransferId && !m_buildingEntries.empty()) {
            outManifestReady = true;
            outTransferId = tid;
            outEntries = std::move(m_buildingEntries);
            m_buildingEntries.clear();
        }
        return true;
    }

    if (body.compare(0, 5, "PULL:") == 0) {
        auto parts = SplitColon(body.substr(5), 2);
        if (parts.size() == 2) {
            outPullRequested = true;
            outPullTid = static_cast<uint32_t>(strtoul(parts[0].c_str(), nullptr, 10));
            outPullFid = static_cast<uint32_t>(strtoul(parts[1].c_str(), nullptr, 10));
        }
        return true;
    }

    if (body.compare(0, 7, "CANCEL:") == 0) {
        outCancelRequested = true;
        outCancelTid = static_cast<uint32_t>(strtoul(body.substr(7).c_str(), nullptr, 10));
        return true;
    }

    if (body.compare(0, 4, "ERR:") == 0) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_streamError = true;
        }
        m_streamCv.notify_all();
        outRelayLimitErr = true;
        return true;
    }

    if (body.compare(0, 6, "CHUNK:") == 0) {
        auto parts = SplitColon(body.substr(6), 3);
        if (parts.size() < 3) return true;
        uint32_t fid = static_cast<uint32_t>(strtoul(parts[0].c_str(), nullptr, 10));
        uint32_t idx = static_cast<uint32_t>(strtoul(parts[1].c_str(), nullptr, 10));
        std::vector<BYTE> data = Base64Dec(parts[2]);

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (fid == m_streamFileId && idx >= m_streamNextChunk) {
                m_streamChunks.emplace(idx, std::move(data));
            }
        }
        m_streamCv.notify_all();
        return true;
    }

    return true;
}

bool FileTransfer::OnUdpChunk(const BYTE* pkt, size_t len, uintptr_t udpSockPtr, const void* fromAddrPtr, int fromLen) {
    if (len < sizeof(FileChunkHeader)) return false;
    FileChunkHeader hdr{};
    memcpy(&hdr, pkt, sizeof(hdr));
    if (len < sizeof(FileChunkHeader) + hdr.chunkLen) return false;

    SOCKET udpSock = static_cast<SOCKET>(udpSockPtr);
    const sockaddr* fromAddr = static_cast<const sockaddr*>(fromAddrPtr);

    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (hdr.fileId == m_streamFileId && hdr.chunkIndex >= m_streamNextChunk) {
            if (m_streamChunks.find(hdr.chunkIndex) == m_streamChunks.end()) {
                const BYTE* p = pkt + sizeof(FileChunkHeader);
                m_streamChunks.emplace(hdr.chunkIndex, std::vector<BYTE>(p, p + hdr.chunkLen));
                notify = true;
            }
        }
    }
    if (notify) m_streamCv.notify_all();

    if (udpSock != INVALID_SOCKET && fromAddr) {
        FileAckHeader ack{};
        memcpy(ack.magic, "FACK", 4);
        ack.fileId = hdr.fileId;
        ack.chunkIndex = hdr.chunkIndex;
        sendto(udpSock, reinterpret_cast<const char*>(&ack), sizeof(ack), 0, fromAddr, fromLen);
    }
    return true;
}

void FileTransfer::PreparePullFile(uint32_t transferId, uint32_t fileId, uint64_t totalSize) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_streamTransferId = transferId;
    m_streamFileId = fileId;
    m_streamSize = totalSize;
    m_streamReadPos = 0;
    m_streamNextChunk = 0;
    m_streamCarry.clear();
    m_streamCarryOff = 0;
    m_streamChunks.clear();
    m_streamError = false;
    m_streamCancelled = false;
}

bool FileTransfer::ReadStreamBytes(uint32_t transferId, uint32_t fileId, uint64_t offset,
                                   BYTE* dst, DWORD want, DWORD& outRead, bool& outEof) {
    outRead = 0;
    outEof = false;

    std::unique_lock<std::mutex> lock(m_mutex);
    if (transferId != m_streamTransferId || fileId != m_streamFileId) return false;
    if (offset >= m_streamSize) {
        outEof = true;
        return true;
    }

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (outRead < want && m_streamReadPos < m_streamSize) {
        if (m_streamError || m_streamCancelled || transferId != m_streamTransferId || fileId != m_streamFileId) {
            return false;
        }
        if (m_streamCarryOff < m_streamCarry.size()) {
            size_t avail = m_streamCarry.size() - m_streamCarryOff;
            size_t take = (std::min)(avail, static_cast<size_t>(want - outRead));
            memcpy(dst + outRead, m_streamCarry.data() + m_streamCarryOff, take);
            m_streamCarryOff += take;
            m_streamReadPos += take;
            outRead += static_cast<DWORD>(take);
            if (m_streamCarryOff >= m_streamCarry.size()) {
                m_streamCarry.clear();
                m_streamCarryOff = 0;
            }
            continue;
        }

        auto it = m_streamChunks.find(m_streamNextChunk);
        if (it != m_streamChunks.end()) {
            m_streamCarry = std::move(it->second);
            m_streamCarryOff = 0;
            m_streamChunks.erase(it);
            ++m_streamNextChunk;
            deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
            continue;
        }

        if (m_streamCv.wait_until(lock, deadline) == std::cv_status::timeout) {
            return false;
        }
    }

    outEof = (m_streamReadPos >= m_streamSize);
    return true;
}

void FileTransfer::CancelPull(uint32_t transferId) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_streamTransferId == transferId || transferId == 0) {
            m_streamCancelled = true;
            m_streamChunks.clear();
            m_streamCarry.clear();
            m_streamCarryOff = 0;
        }
    }
    m_streamCv.notify_all();
}
