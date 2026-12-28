#define SECURITY_WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <security.h>
#include <schannel.h>
#include "ServerClient.h"
#include "../core/SessionLog.h"
#include "../core/ConnectionHistory.h"
#include "../media/ScreenCapture.h"
#include "../media/FrameCodec.h"
#include "../media/VideoPacket.h"
#include "../media/H264Codec.h"
#include "../input/InputLink.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

namespace {

#pragma pack(push, 1)
struct UdpFrameHeader {
    char magic[4];       // "FRME"
    uint32_t frameId;
    uint16_t chunkIndex;
    uint16_t chunkCount;
    uint32_t totalSize;
};
#pragma pack(pop)

constexpr size_t UDP_CHUNK_PAYLOAD = 1200;

struct FrameAssembler {
    uint32_t frameId = 0;
    uint16_t chunkCount = 0;
    uint16_t receivedCount = 0;
    uint32_t totalSize = 0;
    std::vector<BYTE> buffer;
    std::vector<uint8_t> seen;

    void Reset() {
        frameId = 0;
        chunkCount = 0;
        receivedCount = 0;
        totalSize = 0;
        buffer.clear();
        seen.clear();
    }

    bool PushChunk(const UdpFrameHeader& hdr, const BYTE* payload, size_t payloadLen, std::vector<BYTE>& outComplete) {
        if (hdr.chunkCount == 0 || hdr.chunkIndex >= hdr.chunkCount) return false;
        if (hdr.totalSize == 0 || hdr.totalSize > 8 * 1024 * 1024) return false;

        if (frameId != 0 && hdr.frameId < frameId && frameId - hdr.frameId < 1000) return false;
        if (hdr.frameId != frameId) {
            frameId = hdr.frameId;
            chunkCount = hdr.chunkCount;
            receivedCount = 0;
            totalSize = hdr.totalSize;
            buffer.assign(totalSize, 0);
            seen.assign(chunkCount, 0);
        }

        if (hdr.chunkCount != chunkCount || hdr.totalSize != totalSize) return false;
        size_t offset = static_cast<size_t>(hdr.chunkIndex) * UDP_CHUNK_PAYLOAD;
        if (offset + payloadLen > totalSize) return false;

        if (!seen[hdr.chunkIndex]) {
            memcpy(buffer.data() + offset, payload, payloadLen);
            seen[hdr.chunkIndex] = 1;
            ++receivedCount;
        }

        if (receivedCount == chunkCount) {
            outComplete = std::move(buffer);
            Reset();
            return true;
        }
        return false;
    }
};

std::string GetLocalComputerNameUtf8() {
    wchar_t wname[MAX_COMPUTERNAME_LENGTH + 1] = { 0 };
    DWORD sz = MAX_COMPUTERNAME_LENGTH + 1;
    if (!GetComputerNameW(wname, &sz)) return "PC";
    char utf8[128] = { 0 };
    int n = WideCharToMultiByte(CP_UTF8, 0, wname, -1, utf8, sizeof(utf8) - 1, nullptr, nullptr);
    if (n <= 0) return "PC";
    std::string out;
    for (int i = 0; utf8[i]; ++i) {
        char c = utf8[i];
        if (c == '"' || c == '\\') out.push_back('_');
        else if (static_cast<unsigned char>(c) >= 32) out.push_back(c);
    }
    return out.empty() ? "PC" : out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string Base64Encode(const BYTE* data, size_t len) {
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

std::vector<BYTE> Base64Decode(const std::string& in) {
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

class TlsSocket {
public:
    ~TlsSocket() { Close(); }

    bool Connect(const char* host, int port) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;

        char portStr[16];
        snprintf(portStr, sizeof(portStr), "%d", port);

        addrinfo* res = nullptr;
        if (getaddrinfo(host, portStr, &hints, &res) != 0 || !res) return false;

        m_sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (m_sock == INVALID_SOCKET) {
            freeaddrinfo(res);
            return false;
        }

        DWORD timeoutMs = 6000;
        setsockopt(m_sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
        setsockopt(m_sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

        if (connect(m_sock, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0) {
            freeaddrinfo(res);
            Close();
            return false;
        }
        freeaddrinfo(res);
        BOOL noDelay = TRUE; // small USB/IP messages must not wait for Nagle
        setsockopt(m_sock, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
        return PerformHandshake(host);
    }

    void Close() {
        if (m_hasContext) {
            DeleteSecurityContext(&m_ctxt);
            m_hasContext = false;
        }
        if (m_hasCred) {
            FreeCredentialsHandle(&m_cred);
            m_hasCred = false;
        }
        if (m_sock != INVALID_SOCKET) {
            closesocket(m_sock);
            m_sock = INVALID_SOCKET;
        }
        m_extra.clear();
        m_plainBuf.clear();
    }

    SOCKET RawSocket() const { return m_sock; }

    bool SendAll(const char* data, size_t len) {
        size_t offset = 0;
        while (offset < len) {
            size_t chunk = len - offset;
            if (chunk > m_sizes.cbMaximumMessage) chunk = m_sizes.cbMaximumMessage;

            std::vector<BYTE> buf(m_sizes.cbHeader + chunk + m_sizes.cbTrailer);
            memcpy(buf.data() + m_sizes.cbHeader, data + offset, chunk);

            SecBuffer buffers[4]{};
            buffers[0].BufferType = SECBUFFER_STREAM_HEADER;
            buffers[0].cbBuffer = m_sizes.cbHeader;
            buffers[0].pvBuffer = buf.data();
            buffers[1].BufferType = SECBUFFER_DATA;
            buffers[1].cbBuffer = static_cast<unsigned long>(chunk);
            buffers[1].pvBuffer = buf.data() + m_sizes.cbHeader;
            buffers[2].BufferType = SECBUFFER_STREAM_TRAILER;
            buffers[2].cbBuffer = m_sizes.cbTrailer;
            buffers[2].pvBuffer = buf.data() + m_sizes.cbHeader + chunk;
            buffers[3].BufferType = SECBUFFER_EMPTY;

            SecBufferDesc desc{ SECBUFFER_VERSION, 4, buffers };
            SECURITY_STATUS ss = EncryptMessage(&m_ctxt, 0, &desc, 0);
            if (FAILED(ss)) return false;

            int total = static_cast<int>(buffers[0].cbBuffer + buffers[1].cbBuffer + buffers[2].cbBuffer);
            int sent = 0;
            while (sent < total) {
                int r = send(m_sock, reinterpret_cast<const char*>(buf.data()) + sent, total - sent, 0);
                if (r <= 0) return false;
                sent += r;
            }
            offset += chunk;
        }
        return true;
    }

    int ReadLine(std::string& outLine, int waitMs) {
        auto nlPos = m_plainBuf.find('\n');
        if (nlPos != std::string::npos) {
            outLine = m_plainBuf.substr(0, nlPos);
            m_plainBuf.erase(0, nlPos + 1);
            return 1;
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(m_sock, &rfds);
        timeval tv{ waitMs / 1000, (waitMs % 1000) * 1000 };
        int sel = select(0, &rfds, nullptr, nullptr, &tv);
        if (sel < 0) return -1;
        if (sel == 0) return 0;

        char recvTmp[8192];
        int n = recv(m_sock, recvTmp, sizeof(recvTmp), 0);
        if (n <= 0) return -1;
        m_extra.insert(m_extra.end(), recvTmp, recvTmp + n);

        while (!m_extra.empty()) {
            SecBuffer buffers[4]{};
            buffers[0].BufferType = SECBUFFER_DATA;
            buffers[0].cbBuffer = static_cast<unsigned long>(m_extra.size());
            buffers[0].pvBuffer = m_extra.data();
            buffers[1].BufferType = SECBUFFER_EMPTY;
            buffers[2].BufferType = SECBUFFER_EMPTY;
            buffers[3].BufferType = SECBUFFER_EMPTY;

            SecBufferDesc desc{ SECBUFFER_VERSION, 4, buffers };
            SECURITY_STATUS ss = DecryptMessage(&m_ctxt, &desc, 0, nullptr);
            if (ss == SEC_E_INCOMPLETE_MESSAGE) break;
            if (ss == SEC_I_CONTEXT_EXPIRED) return -1;
            if (ss != SEC_E_OK && ss != SEC_I_RENEGOTIATE) return -1;

            std::vector<BYTE> remaining;
            for (int i = 0; i < 4; ++i) {
                if (buffers[i].BufferType == SECBUFFER_DATA && buffers[i].cbBuffer > 0) {
                    const char* p = static_cast<const char*>(buffers[i].pvBuffer);
                    m_plainBuf.append(p, buffers[i].cbBuffer);
                } else if (buffers[i].BufferType == SECBUFFER_EXTRA && buffers[i].cbBuffer > 0) {
                    const BYTE* p = static_cast<const BYTE*>(buffers[i].pvBuffer);
                    remaining.assign(p, p + buffers[i].cbBuffer);
                }
            }
            m_extra.swap(remaining);
        }

        nlPos = m_plainBuf.find('\n');
        if (nlPos != std::string::npos) {
            outLine = m_plainBuf.substr(0, nlPos);
            m_plainBuf.erase(0, nlPos + 1);
            return 1;
        }
        return 0;
    }

private:
    bool PerformHandshake(const char* host) {
        SCHANNEL_CRED cred{};
        cred.dwVersion = SCHANNEL_CRED_VERSION;
        cred.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION;

        TimeStamp expiry{};
        SECURITY_STATUS ss = AcquireCredentialsHandleW(
            nullptr, const_cast<LPWSTR>(UNISP_NAME_W), SECPKG_CRED_OUTBOUND,
            nullptr, &cred, nullptr, nullptr, &m_cred, &expiry);
        if (FAILED(ss)) return false;
        m_hasCred = true;

        wchar_t wHost[128]{};
        MultiByteToWideChar(CP_UTF8, 0, host, -1, wHost, 128);

        DWORD flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
                      ISC_REQ_CONFIDENTIALITY | ISC_REQ_EXTENDED_ERROR |
                      ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;

        SecBuffer outBuf{ 0, SECBUFFER_TOKEN, nullptr };
        SecBufferDesc outDesc{ SECBUFFER_VERSION, 1, &outBuf };
        DWORD outFlags = 0;

        ss = InitializeSecurityContextW(
            &m_cred, nullptr, wHost, flags, 0, 0, nullptr, 0,
            &m_ctxt, &outDesc, &outFlags, &expiry);
        if (ss != SEC_I_CONTINUE_NEEDED) return false;
        m_hasContext = true;

        if (outBuf.cbBuffer > 0 && outBuf.pvBuffer) {
            int r = send(m_sock, static_cast<const char*>(outBuf.pvBuffer), static_cast<int>(outBuf.cbBuffer), 0);
            FreeContextBuffer(outBuf.pvBuffer);
            if (r <= 0) return false;
        }

        std::vector<BYTE> inData;
        while (ss == SEC_I_CONTINUE_NEEDED || ss == SEC_E_INCOMPLETE_MESSAGE) {
            if (inData.empty() || ss == SEC_E_INCOMPLETE_MESSAGE) {
                char tmp[4096];
                int n = recv(m_sock, tmp, sizeof(tmp), 0);
                if (n <= 0) return false;
                inData.insert(inData.end(), tmp, tmp + n);
            }

            SecBuffer inBufs[2]{};
            inBufs[0].BufferType = SECBUFFER_TOKEN;
            inBufs[0].cbBuffer = static_cast<unsigned long>(inData.size());
            inBufs[0].pvBuffer = inData.data();
            inBufs[1].BufferType = SECBUFFER_EMPTY;
            SecBufferDesc inDesc{ SECBUFFER_VERSION, 2, inBufs };

            SecBuffer respBuf{ 0, SECBUFFER_TOKEN, nullptr };
            SecBufferDesc respDesc{ SECBUFFER_VERSION, 1, &respBuf };

            ss = InitializeSecurityContextW(
                &m_cred, &m_ctxt, wHost, flags, 0, 0, &inDesc, 0,
                nullptr, &respDesc, &outFlags, &expiry);

            if (ss == SEC_E_INCOMPLETE_MESSAGE) continue;

            if (respBuf.cbBuffer > 0 && respBuf.pvBuffer) {
                int r = send(m_sock, static_cast<const char*>(respBuf.pvBuffer), static_cast<int>(respBuf.cbBuffer), 0);
                FreeContextBuffer(respBuf.pvBuffer);
                if (r <= 0) return false;
            }

            if (FAILED(ss)) return false;

            if (inBufs[1].BufferType == SECBUFFER_EXTRA && inBufs[1].cbBuffer > 0) {
                std::vector<BYTE> extra(inData.end() - inBufs[1].cbBuffer, inData.end());
                inData.swap(extra);
            } else {
                inData.clear();
            }
        }

        if (!inData.empty()) m_extra.swap(inData);
        ss = QueryContextAttributesW(&m_ctxt, SECPKG_ATTR_STREAM_SIZES, &m_sizes);
        return SUCCEEDED(ss);
    }

    SOCKET m_sock = INVALID_SOCKET;
    CredHandle m_cred{};
    CtxtHandle m_ctxt{};
    bool m_hasCred = false;
    bool m_hasContext = false;
    SecPkgContext_StreamSizes m_sizes{};
    std::vector<BYTE> m_extra;
    std::string m_plainBuf;
};

void SendUdpHelloPacket(SOCKET u, const char* host, int port, const std::string& rawId, SOCKET tcpSock) {
    if (u == INVALID_SOCKET) return;
    sockaddr_in localUdp{};
    int localUdpLen = sizeof(localUdp);
    int localPort = 0;
    if (getsockname(u, reinterpret_cast<sockaddr*>(&localUdp), &localUdpLen) == 0) {
        localPort = ntohs(localUdp.sin_port);
    }

    char localIp[64] = "127.0.0.1";
    sockaddr_in localTcp{};
    int localTcpLen = sizeof(localTcp);
    if (tcpSock != INVALID_SOCKET && getsockname(tcpSock, reinterpret_cast<sockaddr*>(&localTcp), &localTcpLen) == 0) {
        inet_ntop(AF_INET, &localTcp.sin_addr, localIp, sizeof(localIp));
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, host, &addr.sin_addr);
    std::string pkt = "HELLO " + rawId + " " + localIp + " " + std::to_string(localPort) + "\n";
    sendto(u, pkt.c_str(), static_cast<int>(pkt.size()), 0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
}

SOCKET CreateUdpSocketAndHello(const char* host, int port, const std::string& rawId, SOCKET tcpSock) {
    SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (u == INVALID_SOCKET) return INVALID_SOCKET;

    int rcvBuf = 1024 * 1024;
    int sndBuf = 512 * 1024;
    setsockopt(u, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcvBuf), sizeof(rcvBuf));
    setsockopt(u, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&sndBuf), sizeof(sndBuf));

    sockaddr_in bindAddr{};
    bindAddr.sin_family = AF_INET;
    bindAddr.sin_addr.s_addr = INADDR_ANY;
    bindAddr.sin_port = 0;
    bind(u, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr));

    SendUdpHelloPacket(u, host, port, rawId, tcpSock);
    return u;
}

bool ParseEndpointArray(const std::string& json, const char* key, std::string& outIp, int& outPort) {
    std::string pattern = std::string("\"") + key + "\":[\"";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return false;
    pos += pattern.size();
    size_t qEnd = json.find('"', pos);
    if (qEnd == std::string::npos) return false;
    outIp = json.substr(pos, qEnd - pos);
    size_t comma = json.find(',', qEnd);
    if (comma == std::string::npos) return false;
    outPort = atoi(json.c_str() + comma + 1);
    return !outIp.empty() && outPort > 0;
}

void SendUdpFrame(SOCKET udpSock, const sockaddr_in& peerAddr, uint32_t frameId, const std::vector<BYTE>& jpeg) {
    if (udpSock == INVALID_SOCKET || jpeg.empty()) return;
    uint16_t chunkCount = static_cast<uint16_t>((jpeg.size() + UDP_CHUNK_PAYLOAD - 1) / UDP_CHUNK_PAYLOAD);
    std::vector<BYTE> pkt(sizeof(UdpFrameHeader) + UDP_CHUNK_PAYLOAD);

    for (uint16_t i = 0; i < chunkCount; ++i) {
        size_t offset = static_cast<size_t>(i) * UDP_CHUNK_PAYLOAD;
        size_t chunkLen = jpeg.size() - offset;
        if (chunkLen > UDP_CHUNK_PAYLOAD) chunkLen = UDP_CHUNK_PAYLOAD;

        UdpFrameHeader hdr{};
        memcpy(hdr.magic, "FRME", 4);
        hdr.frameId = frameId;
        hdr.chunkIndex = i;
        hdr.chunkCount = chunkCount;
        hdr.totalSize = static_cast<uint32_t>(jpeg.size());

        memcpy(pkt.data(), &hdr, sizeof(hdr));
        memcpy(pkt.data() + sizeof(hdr), jpeg.data() + offset, chunkLen);
        sendto(udpSock, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(sizeof(hdr) + chunkLen),
            0, reinterpret_cast<const sockaddr*>(&peerAddr), sizeof(peerAddr));
        if ((i & 7) == 7) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

} // namespace

ServerClient::~ServerClient() {
    Stop();
}

namespace {
std::string UsbInstMsg(const char* prefix, const std::wstring& inst) {
    int n = WideCharToMultiByte(CP_UTF8, 0, inst.c_str(), static_cast<int>(inst.size()), nullptr, 0, nullptr, nullptr);
    std::string u8(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, inst.c_str(), static_cast<int>(inst.size()), &u8[0], n, nullptr, nullptr);
    return std::string(prefix) + Base64Encode(reinterpret_cast<const BYTE*>(u8.data()), u8.size());
}

// USB/IP packets are tagged with the device they belong to so that several
// devices can be tunnelled at once: "__RD_USB_URB__:<8 hex tag>:<base64>"
std::string MakeUrbMsg(const std::wstring& inst, const std::vector<uint8_t>& pkt) {
    char tag[16]{};
    snprintf(tag, sizeof(tag), "%08X:", UsbTunnelUtil::TagFor(inst));
    return std::string("__RD_USB_URB__:") + tag + Base64Encode(pkt.data(), pkt.size());
}

bool IdInList(const std::vector<std::wstring>& list, const std::wstring& id) {
    for (const auto& x : list) if (_wcsicmp(x.c_str(), id.c_str()) == 0) return true;
    return false;
}
// The relay cuts the text of a chat message at about 1000 characters. Longer control
// messages (USB data above all) travel in pieces: __RD_FRAG__:<F|M|L>:<part>
constexpr size_t kCtrlPart = 700; // 700 + prefix stays under 1000 once base64 encoded
constexpr const char* kFragTag = "__RD_FRAG__:";

std::vector<std::string> SplitCtrl(const std::string& msg) {
    if (msg.size() <= kCtrlPart) return { msg };
    std::vector<std::string> parts;
    for (size_t off = 0; off < msg.size(); off += kCtrlPart) {
        const char kind = off == 0 ? 'F' : (off + kCtrlPart >= msg.size() ? 'L' : 'M');
        parts.push_back(std::string(kFragTag) + kind + ':' + msg.substr(off, kCtrlPart));
    }
    return parts;
}

// Returns true when msg holds a complete message (possibly rebuilt from its pieces)
bool JoinCtrl(std::string& pending, std::string& msg) {
    if (msg.compare(0, 12, kFragTag) != 0 || msg.size() < 14) return true;
    const char kind = msg[12];
    if (kind == 'F') pending.clear();
    else if (pending.empty()) return false; // start was lost
    pending.append(msg, 14, std::string::npos);
    if (kind != 'L' && pending.size() < 16 * 1024 * 1024) return false;
    msg.swap(pending);
    pending.clear();
    return true;
}
} // namespace

void ServerClient::OnViewerUsbGone(const std::wstring& instW, bool notifyHost) {
    m_usbViewer.DetachDevice(instW);
    if (!m_running.load()) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_connectingUsbIds.begin(); it != m_connectingUsbIds.end(); ) {
            if (_wcsicmp(it->c_str(), instW.c_str()) == 0) it = m_connectingUsbIds.erase(it);
            else ++it;
        }
        for (auto& d : m_remoteUsbDevices) {
            if (_wcsicmp(d.instanceId.c_str(), instW.c_str()) == 0) {
                d.attached = false;
                d.connecting = false;
            }
        }
        if (notifyHost) m_pendingFileCtrl.push_back(UsbInstMsg("__RD_USB_DETACH__:", instW));
    }
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
        PostMessageW(m_notifyHwnd, WM_USB_STATUS, 1, 1);
    }
}

void ServerClient::Start(HWND notifyHwnd, const std::string& preferredId) {
    if (m_running.exchange(true)) return;
    m_notifyHwnd = notifyHwnd;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_preferredId = preferredId;
    }
    UsbViewerBridge::SetLogCallback([this](const std::string& line) {
        if (!m_running.load()) return;
        bool isHost = !m_hostViewerId.empty();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (isHost && m_usbDbgBuf.size() < 512 * 1024) {
                if (m_usbDbgBuf.empty()) m_usbDbgSince = GetTickCount64();
                else m_usbDbgBuf += '\n';
                m_usbDbgBuf += line;
            }
        }
    });
    UsbViewerBridge::SetPortClosedCallback([this](const std::wstring& instanceId) {
        if (!m_running.load() || instanceId.empty()) return;
        OnViewerUsbGone(instanceId, true);
    });
    m_usbHost.SetDeviceLostCallback([this](const std::wstring& instanceId) {
        if (!m_running.load() || instanceId.empty()) return;
        int u8Len = WideCharToMultiByte(CP_UTF8, 0, instanceId.c_str(), static_cast<int>(instanceId.size()), nullptr, 0, nullptr, nullptr);
        std::string u8(u8Len > 0 ? u8Len : 0, '\0');
        if (u8Len > 0) WideCharToMultiByte(CP_UTF8, 0, instanceId.c_str(), static_cast<int>(instanceId.size()), &u8[0], u8Len, nullptr, nullptr);
        std::string msg = "__RD_USB_FORCE_DETACH__:" + Base64Encode(reinterpret_cast<const BYTE*>(u8.data()), u8.size());
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pendingFileCtrl.push_back(std::move(msg));
        m_pendingHostUsbRefresh = true;
    });
    m_thread = std::thread(&ServerClient::WorkerLoop, this);
}

void ServerClient::Stop() {
    m_running.store(false);
    UsbViewerBridge::SetLogCallback(nullptr);
    UsbViewerBridge::SetPortClosedCallback(nullptr);
    m_usbHost.SetDeviceLostCallback(nullptr);
    std::thread([this]() {
        m_usbViewer.DetachAll();
        m_usbHost.DetachAll();
    }).detach();
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_streamer.Stop();
}

void ServerClient::ConnectToPeer(const std::string& rawTargetId) {
    {
        std::lock_guard<std::mutex> lock(m_frameMutex);
        m_frameQueue.clear();
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pendingTarget = rawTargetId;
        m_pendingReconnect = false;
        m_activeTarget = rawTargetId;
    }
    SetSessionState(SessionState::WaitingApproval);
}

void ServerClient::DisconnectSession() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_activeTarget.empty()) {
            m_pendingDisconnect = m_activeTarget;
        }
        m_pendingTarget.clear();
        m_pendingReconnect = false;
        m_activeTarget.clear();
        m_pendingInputs.clear();
    }
    {
        std::lock_guard<std::mutex> lock(m_frameMutex);
        m_frameQueue.clear();
    }
    m_fileTransfer.Reset();
    m_audio.StopPlayback();
    std::thread([this]() { m_usbViewer.DetachAll(); }).detach();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_remoteUsbDevices.clear();
        m_initialUsbIds.clear();
        m_connectingUsbIds.clear();
        m_connectingSince.clear();
        m_initialUsbCaptured = false;
    }
    SetSessionState(SessionState::Idle);
}

void ServerClient::DisconnectHost() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pendingHostDisconnect = true;
        m_lastAcceptedViewer.clear();
        m_hostUseP2P.store(false);
        m_fileTransfer.Reset();
        m_audio.StopCapture();
    }
    std::thread([this]() { m_usbHost.DetachAll(); }).detach();
}

void ServerClient::SetStreamQuality(int level) {
    if (level < 0) level = 0;
    if (level > 3) level = 3;
    std::lock_guard<std::mutex> lock(m_mutex);
    m_savedQuality = level;
    m_pendingQuality = level;
}

void ServerClient::SendChatMessage(const std::wstring& text) {
    if (text.empty()) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_pendingChatsOut.size() < 32) {
        m_pendingChatsOut.push_back(text);
    }
}

bool ServerClient::TakeIncomingChat(std::wstring& outText) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_incomingChats.empty()) return false;
    outText = std::move(m_incomingChats.front());
    m_incomingChats.erase(m_incomingChats.begin());
    return true;
}

void ServerClient::SendPrivacyMode(bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pendingPrivacy = enabled ? 1 : 0;
}

void ServerClient::SetRemoteAudioEnabled(bool enabled) {
    m_viewerAudioEnabled.store(enabled);
    if (enabled) {
        SessionState st = m_sessionState.load();
        if (st == SessionState::ConnectedP2P || st == SessionState::ConnectedRelay) {
            m_audio.StartPlayback();
        }
    } else {
        m_audio.StopPlayback();
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pendingAudioToggle = enabled ? 1 : 0;
}

bool ServerClient::StartRecording(const std::wstring& folder, int width, int height) {
    return m_recorder.Start(folder, width, height);
}

bool ServerClient::StopRecording(std::wstring& outFilePath) {
    return m_recorder.Stop(outFilePath);
}

void ServerClient::RefreshHostUsbList() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pendingHostUsbRefresh = true;
}

std::vector<UsbDeviceInfo> ServerClient::GetRemoteUsbDevices() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_remoteUsbDevices;
}

void ServerClient::RequestUsbAttach(const std::wstring& instanceId) {
    if (instanceId.empty()) return;
    int u8Len = WideCharToMultiByte(CP_UTF8, 0, instanceId.c_str(), static_cast<int>(instanceId.size()), nullptr, 0, nullptr, nullptr);
    std::string u8(u8Len > 0 ? u8Len : 0, '\0');
    if (u8Len > 0) WideCharToMultiByte(CP_UTF8, 0, instanceId.c_str(), static_cast<int>(instanceId.size()), &u8[0], u8Len, nullptr, nullptr);
    std::string msg = "__RD_USB_ATTACH__:" + Base64Encode(reinterpret_cast<const BYTE*>(u8.data()), u8.size());
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bool exists = false;
        for (const auto& cid : m_connectingUsbIds) {
            if (_wcsicmp(cid.c_str(), instanceId.c_str()) == 0) { exists = true; break; }
        }
        if (!exists) {
            m_connectingUsbIds.push_back(instanceId);
            m_connectingSince.emplace_back(instanceId, GetTickCount64());
        }
        for (auto& d : m_remoteUsbDevices) {
            if (_wcsicmp(d.instanceId.c_str(), instanceId.c_str()) == 0) {
                d.connecting = true;
            }
        }
        m_pendingFileCtrl.push_back(std::move(msg));
    }
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
    }
}

void ServerClient::RequestUsbDetach(const std::wstring& instanceId) {
    if (instanceId.empty()) return;
    // Plugging a virtual port out can take a while: never do it on the UI thread
    std::thread([this, instanceId]() { m_usbViewer.DetachDevice(instanceId); }).detach();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_connectingUsbIds.begin(); it != m_connectingUsbIds.end(); ) {
            if (_wcsicmp(it->c_str(), instanceId.c_str()) == 0) it = m_connectingUsbIds.erase(it);
            else ++it;
        }
        for (auto& d : m_remoteUsbDevices) {
            if (_wcsicmp(d.instanceId.c_str(), instanceId.c_str()) == 0) {
                d.attached = false;
                d.connecting = false;
            }
        }
        m_pendingFileCtrl.push_back(UsbInstMsg("__RD_USB_DETACH__:", instanceId));
        m_userDetached.emplace_back(instanceId, GetTickCount64());
        if (m_userDetached.size() > 16) m_userDetached.erase(m_userDetached.begin());
    }
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
        PostMessageW(m_notifyHwnd, WM_USB_STATUS, 1, 0);
    }
}

void ServerClient::SendClipboardFiles(const std::vector<std::wstring>& paths) {
    SessionState st = m_sessionState.load();
    bool isViewerConn = (st == SessionState::ConnectedP2P || st == SessionState::ConnectedRelay);
    bool isHostConn = !HostViewerId().empty();
    if (!isViewerConn && !isHostConn) return;

    std::vector<std::string> ctrlMsgs;
    if (!m_fileTransfer.QueueManifest(paths, ctrlMsgs)) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& m : ctrlMsgs) {
            m_pendingFileCtrl.push_back(std::move(m));
        }
    }
}

bool ServerClient::TakeReceivedManifest(uint32_t& outTransferId, std::vector<RemoteFileEntry>& outEntries) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_recvManifestEntries.empty()) return false;
    outTransferId = m_recvManifestTid;
    outEntries = std::move(m_recvManifestEntries);
    m_recvManifestEntries.clear();
    m_recvFileSizes.clear();
    for (const auto& e : outEntries) {
        if (!e.isDir) m_recvFileSizes[e.fileId] = e.size;
    }
    m_activePullTid = 0;
    m_activePullFid = 0;
    return true;
}

bool ServerClient::PullRemoteFile(uint32_t transferId, uint32_t fileId, uint64_t offset,
                                  BYTE* dst, DWORD want, DWORD& outRead, bool& outEof) {
    bool needRequest = false;
    uint64_t totalSize = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_recvFileSizes.find(fileId);
        if (it == m_recvFileSizes.end()) return false;
        totalSize = it->second;
        if (offset == 0 && (m_activePullTid != transferId || m_activePullFid != fileId)) {
            m_activePullTid = transferId;
            m_activePullFid = fileId;
            needRequest = true;
        }
    }
    if (needRequest) {
        m_fileTransfer.PreparePullFile(transferId, fileId, totalSize);
        if (totalSize > 0) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_pendingFileCtrl.push_back("__RD_FILE__:PULL:" + std::to_string(transferId) + ":" + std::to_string(fileId));
        }
    }
    return m_fileTransfer.ReadStreamBytes(transferId, fileId, offset, dst, want, outRead, outEof);
}

void ServerClient::CancelRemoteTransfer(uint32_t transferId) {
    m_fileTransfer.CancelPull(transferId);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_activePullTid = 0;
    m_activePullFid = 0;
    m_pendingFileCtrl.push_back("__RD_FILE__:CANCEL:" + std::to_string(transferId));
}

void ServerClient::SendRemoteInput(const RemoteInputEvent& ev) {
    SessionState st = m_sessionState.load();
    if (st != SessionState::ConnectedP2P && st != SessionState::ConnectedRelay) return;
    // releases always go through: a dropped one leaves the button or key stuck on the host
    const RemoteInputType type = static_cast<RemoteInputType>(ev.type);
    const bool release = type == RemoteInputType::LeftUp || type == RemoteInputType::RightUp ||
                         type == RemoteInputType::MiddleUp || type == RemoteInputType::KeyUp;
    if (IsHostMouseLocked() && !release) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_pendingInputs.size() < 64 || release) {
        if (ev.type == static_cast<uint8_t>(RemoteInputType::MouseMove) && !m_pendingInputs.empty() &&
            m_pendingInputs.back().type == static_cast<uint8_t>(RemoteInputType::MouseMove)) {
            m_pendingInputs.back() = ev;
        } else {
            m_pendingInputs.push_back(ev);
        }
    }
}

std::string ServerClient::HostViewerId() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_hostViewerId;
}

std::wstring ServerClient::PeerName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_peerName;
}

bool ServerClient::RespondToIncoming(const std::string& fromId, bool accept) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_cancelledIncomingId == fromId || m_pendingIncoming.fromId != fromId) {
        m_cancelledIncomingId.clear();
        return false;
    }
    if (accept) {
        m_pendingAcceptId = fromId;
        m_lastAcceptedViewer = fromId;
    } else {
        m_pendingRejectId = fromId;
    }
    return true;
}

std::string ServerClient::TakeIncomingFromRaw() {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::string out = m_incomingFrom;
    m_incomingFrom.clear();
    return out;
}

std::wstring ServerClient::MyFormattedId() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_formattedId;
}

std::string ServerClient::MyRawId() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_rawId;
}

std::vector<std::vector<BYTE>> ServerClient::TakeFrames() {
    std::lock_guard<std::mutex> lock(m_frameMutex);
    std::vector<std::vector<BYTE>> out;
    out.swap(m_frameQueue);
    return out;
}

void ServerClient::DisableH264() {
    m_noH264Until.store(GetTickCount64() + 24ull * 3600 * 1000);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pendingFileCtrl.push_back("__RD_VCAP__:jpeg");
    SessionLog::Write("video: H.264 gives no picture on this PC, switching to JPEG");
}

void ServerClient::RequestVideoRefresh() {
    m_videoRefresh.store(true);
}

void ServerClient::OnFrameReceived(std::vector<BYTE>&& packet) {
    if (packet.size() >= sizeof(VideoHeader) && memcmp(packet.data(), "RDV1", 4) == 0) {
        VideoHeader vh;
        memcpy(&vh, packet.data(), sizeof(vh));
        if (packet.size() > sizeof(vh)) m_videoAck.store(vh.seq);
        m_videoIsJpeg.store(false);
    } else {
        FrameCodec::PacketHeader h{};
        if (packet.size() < sizeof(h)) return;
        memcpy(&h, packet.data(), sizeof(h));
        if (h.rects) m_videoAck.store(h.seq);
        m_videoIsJpeg.store(true);
    }
    {
        std::lock_guard<std::mutex> lock(m_frameMutex);
        if (m_frameQueue.size() >= 256) {   // the window is not keeping up
            m_frameQueue.clear();
            m_videoRefresh.store(true);
        }
        m_frameQueue.push_back(std::move(packet));
    }
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_VIDEO_FRAME, 0, 0);
    }
}

void ServerClient::SetState(ServerState state, const std::wstring& formattedId) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_formattedId = formattedId;
    }
    m_state.store(state);
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_SERVER_STATUS, static_cast<WPARAM>(state), 0);
    }
}

void ServerClient::SetSessionState(SessionState state) {
    if (state != m_sessionState.load()) SessionLog::Write("session state -> " + std::to_string(static_cast<int>(state)));
    m_sessionState.store(state);
    if (state == SessionState::Idle || state == SessionState::PeerOffline ||
        state == SessionState::PeerClosed || state == SessionState::Rejected) {
        std::thread([this]() { m_usbViewer.DetachAll(); }).detach();
    }
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_SESSION_STATUS, static_cast<WPARAM>(state), 0);
    }
}

std::wstring ServerClient::FormatId(const std::string& raw) {
    if (raw.size() != 9) return L"";
    std::wstring w;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && i % 3 == 0) w.push_back(L' ');
        w.push_back(static_cast<wchar_t>(raw[i]));
    }
    return w;
}

std::string ServerClient::ExtractJsonString(const std::string& json, const char* key) {
    std::string pattern = std::string("\"") + key + "\":\"";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return "";
    pos += pattern.size();
    size_t end = json.find('"', pos);
    if (end == std::string::npos) return "";
    return json.substr(pos, end - pos);
}

bool ServerClient::TryUdpPunch(SOCKET udpSock, const std::string& pubIp, int pubPort, const std::string& lanIp, int lanPort, sockaddr_in& outPeerAddr) {
    if (udpSock == INVALID_SOCKET) return false;

    sockaddr_in pubAddr{};
    bool hasPub = false;
    if (!pubIp.empty() && pubPort > 0 && inet_pton(AF_INET, pubIp.c_str(), &pubAddr.sin_addr) == 1) {
        pubAddr.sin_family = AF_INET;
        pubAddr.sin_port = htons(static_cast<u_short>(pubPort));
        hasPub = true;
    }

    sockaddr_in lanAddr{};
    bool hasLan = false;
    if (!lanIp.empty() && lanPort > 0 && inet_pton(AF_INET, lanIp.c_str(), &lanAddr.sin_addr) == 1) {
        lanAddr.sin_family = AF_INET;
        lanAddr.sin_port = htons(static_cast<u_short>(lanPort));
        hasLan = true;
    }

    if (!hasPub && !hasLan) return false;

    const char* ping = "P2P_PING";
    for (int attempt = 0; attempt < 8 && m_running.load(); ++attempt) {
        if (hasLan) sendto(udpSock, ping, static_cast<int>(strlen(ping)), 0, reinterpret_cast<const sockaddr*>(&lanAddr), sizeof(lanAddr));
        if (hasPub) sendto(udpSock, ping, static_cast<int>(strlen(ping)), 0, reinterpret_cast<const sockaddr*>(&pubAddr), sizeof(pubAddr));

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(udpSock, &rfds);
        timeval tv{ 0, 200000 };
        if (select(0, &rfds, nullptr, nullptr, &tv) > 0) {
            char buf[2048]{};
            sockaddr_in from{};
            int fromLen = sizeof(from);
            int n = recvfrom(udpSock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n > 0) {
                if (n >= 8 && memcmp(buf, "P2P_PING", 8) == 0) {
                    const char* ack = "P2P_ACK";
                    for (int a = 0; a < 3; ++a) {
                        sendto(udpSock, ack, static_cast<int>(strlen(ack)), 0, reinterpret_cast<const sockaddr*>(&from), fromLen);
                    }
                    outPeerAddr = from;
                    return true;
                }
                if (n >= 7 && memcmp(buf, "P2P_ACK", 7) == 0) {
                    const char* keep = "P2P_KEEP";
                    sendto(udpSock, keep, static_cast<int>(strlen(keep)), 0, reinterpret_cast<const sockaddr*>(&from), fromLen);
                    outPeerAddr = from;
                    return true;
                }
            }
        }
    }
    return false;
}

void ServerClient::WorkerLoop() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;

    while (m_running.load()) {
        SetState(ServerState::Connecting, L"");

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_activeTarget.empty()) {
                m_pendingTarget = m_activeTarget;
                m_pendingReconnect = true;
                SetSessionState(SessionState::Reconnecting);
            }
        }

        TlsSocket tls;
        if (!tls.Connect(SERVER_HOST, SERVER_TLS_PORT)) {
            SetState(ServerState::Disconnected, L"");
            for (int i = 0; i < 30 && m_running.load(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            continue;
        }

        std::string localName = GetLocalComputerNameUtf8();
        std::string regMsg;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_preferredId.size() == 9) {
                regMsg = "{\"type\":\"register\",\"id\":\"" + m_preferredId + "\",\"name\":\"" + localName + "\"}\n";
            } else {
                regMsg = "{\"type\":\"register\",\"name\":\"" + localName + "\"}\n";
            }
        }
        if (!tls.SendAll(regMsg.c_str(), regMsg.size())) continue;

        std::string line;
        int rr = tls.ReadLine(line, 5000);
        if (rr <= 0) continue;

        std::string mtype = ExtractJsonString(line, "type");
        std::string rawId = ExtractJsonString(line, "id");
        if (mtype != "registered" || rawId.size() != 9) continue;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_preferredId.size() != 9) {
                m_preferredId = rawId;
            }
            m_rawId = rawId;
        }
        SOCKET udpSock = CreateUdpSocketAndHello(SERVER_HOST, SERVER_UDP_PORT, rawId, tls.RawSocket());
        SetState(ServerState::Online, FormatId(rawId));

        FrameAssembler assembler;
        bool hostMode = false;
        bool hostUseP2P = false;
        std::string ctrlParts; // pieces of a long control message
        std::string loggedPeer;
        int hostQualityLevel = 1; // 0=Low, 1=Medium, 2=High, 3=Ultra
        std::string hostTargetId;
        sockaddr_in hostPeerAddr{};
        sockaddr_in hostExpectedPub{};
        sockaddr_in hostExpectedLan{};
        bool hasHostExpectedPub = false;
        bool hasHostExpectedLan = false;
        sockaddr_in viewerPeerAddr{};
        sockaddr_in viewerExpectedPub{};
        sockaddr_in viewerExpectedLan{};
        bool hasViewerExpectedPub = false;
        bool hasViewerExpectedLan = false;
        std::string viewerTargetId;
        uint32_t nextFrameId = 1;
        auto lastFrameRecv = std::chrono::steady_clock::now();
        auto lastPeerReconnTry = std::chrono::steady_clock::now();
        auto peerLostStart = std::chrono::steady_clock::now();
        auto lastHostMouseNotify = std::chrono::steady_clock::now();
        POINT lastHostCursor{};
        bool hasLastHostCursor = false;
        auto lastPing = std::chrono::steady_clock::now();
        auto lastP2pKeep = std::chrono::steady_clock::now();
        m_hostUseP2P.store(false);

        std::string streamPeer;
        bool streamP2p = false;
        bool udpBuffered = false;
        ULONGLONG capSent = 0, lossSince = 0;
        int losses = 0;
        InputLink::Sender inputSender(static_cast<uint32_t>(GetTickCount64()) | 1u);
        InputLink::Receiver inputReceiver;
        ULONGLONG lastInputSend = 0;
        m_streamer.Start();

        while (m_running.load()) {
            if (udpSock != INVALID_SOCKET && !udpBuffered) {
                int size = 2 * 1024 * 1024;   // bursts of screen data
                setsockopt(udpSock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&size), sizeof(size));
                udpBuffered = true;
            }
            // Drain incoming UDP packets (P2P pings and video frame chunks)
            if (udpSock != INVALID_SOCKET) {
                for (int i = 0; i < 512; ++i) {
                    fd_set rfds;
                    FD_ZERO(&rfds);
                    FD_SET(udpSock, &rfds);
                    timeval tv{ 0, 0 };
                    if (select(0, &rfds, nullptr, nullptr, &tv) <= 0) break;

                    BYTE buf[2048];
                    sockaddr_in from{};
                    int fromLen = sizeof(from);
                    int n = recvfrom(udpSock, reinterpret_cast<char*>(buf), sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
                    if (n <= 0) break;

                    auto isSameEndpoint = [](const sockaddr_in& a, const sockaddr_in& b) {
                        return a.sin_family == AF_INET && b.sin_family == AF_INET &&
                               a.sin_addr.s_addr == b.sin_addr.s_addr &&
                               a.sin_port == b.sin_port;
                    };
                    auto isExpectedHostPeerIp = [&](const sockaddr_in& addr) {
                        if (addr.sin_family != AF_INET) return false;
                        if (hasHostExpectedPub && addr.sin_addr.s_addr == hostExpectedPub.sin_addr.s_addr) return true;
                        if (hasHostExpectedLan && addr.sin_addr.s_addr == hostExpectedLan.sin_addr.s_addr) return true;
                        return false;
                    };
                    auto isExpectedViewerPeerIp = [&](const sockaddr_in& addr) {
                        if (addr.sin_family != AF_INET) return false;
                        if (hasViewerExpectedPub && addr.sin_addr.s_addr == viewerExpectedPub.sin_addr.s_addr) return true;
                        if (hasViewerExpectedLan && addr.sin_addr.s_addr == viewerExpectedLan.sin_addr.s_addr) return true;
                        return false;
                    };
                    SessionState vSt = m_sessionState.load();
                    bool fromHostPeer = hostMode && ((hostUseP2P && isSameEndpoint(from, hostPeerAddr)) || isExpectedHostPeerIp(from));
                    bool fromViewerPeer = (vSt == SessionState::ConnectedP2P || vSt == SessionState::PeerReconnecting) &&
                                          (isSameEndpoint(from, viewerPeerAddr) || isExpectedViewerPeerIp(from));

                    if (n >= 8 && memcmp(buf, "P2P_PING", 8) == 0) {
                        if (hostMode && (fromHostPeer || (!hostUseP2P && isExpectedHostPeerIp(from)))) {
                            const char* ack = "P2P_ACK";
                            sendto(udpSock, ack, static_cast<int>(strlen(ack)), 0, reinterpret_cast<const sockaddr*>(&from), fromLen);
                            hostPeerAddr = from;
                            hostUseP2P = true;
                            m_hostUseP2P.store(true);
                        }
                    } else if ((n >= 7 && memcmp(buf, "P2P_ACK", 7) == 0) || (n >= 8 && memcmp(buf, "P2P_KEEP", 8) == 0)) {
                        if (hostMode && (fromHostPeer || (!hostUseP2P && isExpectedHostPeerIp(from)))) {
                            hostPeerAddr = from;
                            hostUseP2P = true;
                            m_hostUseP2P.store(true);
                        }
                    } else if ((fromHostPeer || fromViewerPeer) &&
                               n >= static_cast<int>(sizeof(FileChunkHeader)) && memcmp(buf, "FCHK", 4) == 0) {
                        m_fileTransfer.OnUdpChunk(buf, static_cast<size_t>(n), static_cast<uintptr_t>(udpSock), &from, fromLen);
                    } else if ((fromHostPeer || fromViewerPeer) &&
                               n >= static_cast<int>(sizeof(FileAckHeader)) && memcmp(buf, "FACK", 4) == 0) {
                        m_fileTransfer.OnUdpAck(buf, static_cast<size_t>(n));
                    } else if (fromViewerPeer && n > 4 && memcmp(buf, "AUDI", 4) == 0) {
                        const BYTE* pcm = buf + 4;
                        size_t pcmLen = static_cast<size_t>(n - 4);
                        if (m_viewerAudioEnabled.load()) {
                            m_audio.PushPlaybackPcm(pcm, pcmLen);
                        }
                        if (m_recorder.IsRecording()) {
                            m_recorder.PushAudioPcm(pcm, pcmLen);
                        }
                    } else if (fromViewerPeer &&
                               n >= static_cast<int>(sizeof(UdpFrameHeader)) && memcmp(buf, "FRME", 4) == 0) {
                        UdpFrameHeader hdr{};
                        memcpy(&hdr, buf, sizeof(hdr));
                        std::vector<BYTE> complete;
                        if (assembler.PushChunk(hdr, buf + sizeof(hdr), static_cast<size_t>(n) - sizeof(hdr), complete)) {
                            lastFrameRecv = std::chrono::steady_clock::now();
                            if (m_sessionState.load() == SessionState::PeerReconnecting) {
                                SetSessionState(SessionState::ConnectedP2P);
                            }
                            OnFrameReceived(std::move(complete));
                        }
                    } else if (fromHostPeer && n >= 8 && memcmp(buf, "INP2", 4) == 0) {
                        uint32_t epoch = 0, seq = 0;
                        if (inputReceiver.Read(reinterpret_cast<const uint8_t*>(buf), static_cast<size_t>(n), epoch, seq,
                                               [](const RemoteInputEvent& ev) { RemoteInput::Inject(ev); })) {
                            BYTE pkt[12];
                            memcpy(pkt, "IACK", 4);
                            memcpy(pkt + 4, &epoch, 4);
                            memcpy(pkt + 8, &seq, 4);
                            sendto(udpSock, reinterpret_cast<const char*>(pkt), sizeof(pkt), 0,
                                   reinterpret_cast<const sockaddr*>(&hostPeerAddr), sizeof(hostPeerAddr));
                        }
                    } else if (fromViewerPeer && n == 12 && memcmp(buf, "IACK", 4) == 0) {
                        uint32_t epoch = 0, seq = 0;
                        memcpy(&epoch, buf + 4, 4);
                        memcpy(&seq, buf + 8, 4);
                        inputSender.Ack(epoch, seq);
                    } else if (fromViewerPeer && n >= 4 && memcmp(buf, "HMOU", 4) == 0) {
                        m_hostMouseLockUntil.store(GetTickCount64() + 2000);
                    } else if (fromHostPeer && n >= 5 && memcmp(buf, "QSET", 4) == 0) {
                        int q = static_cast<int>(buf[4]);
                        if (q >= 0 && q <= 3) hostQualityLevel = q;
                    }
                }
            }

            {
                const std::string& peer = hostMode ? hostTargetId : viewerTargetId;
                if (!peer.empty()) {
                    std::wstring peerName;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        peerName = m_peerName;
                    }
                    SessionLog::SetPeer(peer, peerName, hostMode ? "HOST (controlled)" : "VIEWER");
                }
                if (peer.empty() && !loggedPeer.empty()) SessionLog::Write("peer " + loggedPeer + " disconnected");
                else if (!peer.empty() && peer != loggedPeer) SessionLog::Write("peer " + peer + " connected");
                loggedPeer = peer;
            }

            if (!hostMode && !viewerTargetId.empty()) {
                const uint32_t ack = m_videoAck.exchange(0);
                const bool refresh = m_videoRefresh.exchange(false);
                if (ack && m_sessionState.load() == SessionState::ConnectedP2P && udpSock != INVALID_SOCKET) {
                    BYTE pkt[8];
                    memcpy(pkt, "VACK", 4);
                    memcpy(pkt + 4, &ack, 4);
                    sendto(udpSock, reinterpret_cast<const char*>(pkt), sizeof(pkt), 0,
                           reinterpret_cast<const sockaddr*>(&viewerPeerAddr), sizeof(viewerPeerAddr));
                } else if (ack) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_pendingFileCtrl.push_back("__RD_VACK__:" + std::to_string(ack));
                }
                // Ask for H.264 while JPEG arrives. Repeated refreshes on UDP mean packet loss that
                // large video frames do not survive: fall back to JPEG tiles for a minute.
                const ULONGLONG tick = GetTickCount64();
                if (refresh && !m_videoIsJpeg.load() && m_sessionState.load() == SessionState::ConnectedP2P) {
                    if (tick - lossSince > 10000) { lossSince = tick; losses = 0; }
                    if (++losses >= 5) {
                        losses = 0;
                        m_noH264Until.store(tick + 60000);
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_pendingFileCtrl.push_back("__RD_VCAP__:jpeg");
                    }
                }
                if (m_videoIsJpeg.load() && tick >= m_noH264Until.load() && tick - capSent > 3000 && H264Decoder::Available()) {
                    capSent = tick;
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_pendingFileCtrl.push_back("__RD_VCAP__:h264");
                }
                if (refresh) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_pendingFileCtrl.push_back("__RD_VREF__");
                }
            }

            if (hostMode) {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_usbDbgBuf.empty() && (GetTickCount64() - m_usbDbgSince >= 500 || m_usbDbgBuf.size() > 16000)) {
                    m_pendingFileCtrl.push_back("__RD_USB_DBG__:" + Base64Encode(reinterpret_cast<const BYTE*>(m_usbDbgBuf.data()), m_usbDbgBuf.size()));
                    m_usbDbgBuf.clear();
                }
            }

            // Send queued control messages and remote input events
            std::string pendingConn, pendingDisc, pendingAccept, pendingReject;
            bool isReconn = false;
            bool hostDisc = false;
            int pendingQuality = -1;
            int pendingPrivacy = -1;
            int pendingAudioToggle = -1;
            std::vector<std::wstring> chatsToSend;
            std::vector<std::string> fileCtrlToSend;
            std::vector<RemoteInputEvent> inputsToSend;
            if (hostMode && !m_usbHost.GetExportedDevices().empty()) {
                static ULONGLONG lastPruneTick = 0;
                ULONGLONG nowPrune = GetTickCount64();
                if (nowPrune - lastPruneTick >= 250) {
                    lastPruneTick = nowPrune;
                    m_usbHost.PruneDisconnectedDevices();
                }
            }
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_pendingTarget.empty()) {
                    pendingConn = m_pendingTarget;
                    isReconn = m_pendingReconnect;
                    m_pendingTarget.clear();
                    m_pendingReconnect = false;
                }
                if (!m_pendingDisconnect.empty()) {
                    pendingDisc = m_pendingDisconnect;
                    m_pendingDisconnect.clear();
                }
                if (!m_pendingAcceptId.empty()) {
                    pendingAccept = m_pendingAcceptId;
                    m_pendingAcceptId.clear();
                }
                if (!m_pendingRejectId.empty()) {
                    pendingReject = m_pendingRejectId;
                    m_pendingRejectId.clear();
                }
                if (m_pendingHostDisconnect) {
                    hostDisc = true;
                    m_pendingHostDisconnect = false;
                }
                if (m_pendingQuality >= 0) {
                    pendingQuality = m_pendingQuality;
                    m_pendingQuality = -1;
                }
                if (m_pendingPrivacy >= 0) {
                    pendingPrivacy = m_pendingPrivacy;
                    m_pendingPrivacy = -1;
                }
                if (m_pendingAudioToggle >= 0) {
                    pendingAudioToggle = m_pendingAudioToggle;
                    m_pendingAudioToggle = -1;
                }
                if (!m_connectingSince.empty()) {
                    // Attach attempts that never finish (peer gone, host stuck...) must not spin forever
                    ULONGLONG nowTick = GetTickCount64();
                    bool expired = false;
                    for (auto it = m_connectingSince.begin(); it != m_connectingSince.end(); ) {
                        if (!IdInList(m_connectingUsbIds, it->first)) { it = m_connectingSince.erase(it); continue; }
                        if (nowTick - it->second > 90000) {
                            std::wstring expId = it->first;
                            for (auto c = m_connectingUsbIds.begin(); c != m_connectingUsbIds.end(); ) {
                                if (_wcsicmp(c->c_str(), expId.c_str()) == 0) c = m_connectingUsbIds.erase(c);
                                else ++c;
                            }
                            for (auto& d : m_remoteUsbDevices) {
                                if (_wcsicmp(d.instanceId.c_str(), expId.c_str()) == 0) d.connecting = false;
                            }
                            m_pendingFileCtrl.push_back(UsbInstMsg("__RD_USB_DETACH__:", expId));
                            expired = true;
                            it = m_connectingSince.erase(it);
                        } else {
                            ++it;
                        }
                    }
                    if (expired && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                        PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
                        PostMessageW(m_notifyHwnd, WM_USB_STATUS, 7, 0);
                    }
                }
                if (m_pendingHostUsbRefresh && hostMode) {
                    m_pendingHostUsbRefresh = false;
                    auto devs = UsbEnumerator::EnumerateExternal();
                    auto exported = m_usbHost.GetExportedDevices();
                    for (const auto& ed : exported) {
                        bool exists = false;
                        for (const auto& d : devs) {
                            if (_wcsicmp(d.instanceId.c_str(), ed.instanceId.c_str()) == 0) { exists = true; break; }
                        }
                        if (!exists) devs.push_back(ed);
                    }
                    // m_mutex is already held here: locking it again deadlocks the network thread
                    exported.insert(exported.end(), m_hostAttaching.begin(), m_hostAttaching.end());
                    // A captured phone is enumerated again as the VirtualBox devnode: drop that twin
                    for (const auto& ed : exported) {
                        for (auto it = devs.begin(); it != devs.end(); ++it) {
                            if (it->vid == ed.vid && it->pid == ed.pid &&
                                _wcsicmp(it->instanceId.c_str(), ed.instanceId.c_str()) != 0 &&
                                (it->preArmed || _wcsicmp(it->service.c_str(), L"VBoxUSB") == 0)) {
                                devs.erase(it);
                                break;
                            }
                        }
                    }
                    std::string payload = "__RD_USB_LIST__:";
                    for (size_t di = 0; di < devs.size(); ++di) {
                        const auto& d = devs[di];
                        if (di > 0) payload += ";";
                        int n1 = WideCharToMultiByte(CP_UTF8, 0, d.name.c_str(), static_cast<int>(d.name.size()), nullptr, 0, nullptr, nullptr);
                        std::string uName(n1 > 0 ? n1 : 0, '\0');
                        if (n1 > 0) WideCharToMultiByte(CP_UTF8, 0, d.name.c_str(), static_cast<int>(d.name.size()), &uName[0], n1, nullptr, nullptr);
                        int n2 = WideCharToMultiByte(CP_UTF8, 0, d.instanceId.c_str(), static_cast<int>(d.instanceId.size()), nullptr, 0, nullptr, nullptr);
                        std::string uInst(n2 > 0 ? n2 : 0, '\0');
                        if (n2 > 0) WideCharToMultiByte(CP_UTF8, 0, d.instanceId.c_str(), static_cast<int>(d.instanceId.size()), &uInst[0], n2, nullptr, nullptr);
                        char hexBuf[32]{};
                        snprintf(hexBuf, sizeof(hexBuf), "%04X,%04X,%d,", d.vid, d.pid, d.removable ? 1 : 0);
                        payload += hexBuf;
                        payload += Base64Encode(reinterpret_cast<const BYTE*>(uName.data()), uName.size());
                        payload += ",";
                        payload += Base64Encode(reinterpret_cast<const BYTE*>(uInst.data()), uInst.size());
                    }
                    fileCtrlToSend.push_back(std::move(payload));
                }
                if (!m_pendingChatsOut.empty()) {
                    chatsToSend.swap(m_pendingChatsOut);
                }
                if (!m_pendingFileCtrl.empty()) {
                    fileCtrlToSend.swap(m_pendingFileCtrl);
                }
                if (!m_pendingInputs.empty()) {
                    inputsToSend.swap(m_pendingInputs);
                }
            }
            if (!fileCtrlToSend.empty()) {
                std::string target = hostMode ? hostTargetId : viewerTargetId;
                if (!target.empty()) {
                    bool sendFailed = false;
                    for (const auto& fctrl : fileCtrlToSend) {
                        for (const auto& part : SplitCtrl(fctrl)) {
                            std::string b64 = Base64Encode(reinterpret_cast<const BYTE*>(part.data()), part.size());
                            std::string cmsg = "{\"type\":\"chat\",\"target\":\"" + target + "\",\"text\":\"" + b64 + "\"}\n";
                            if (!tls.SendAll(cmsg.c_str(), cmsg.size())) { sendFailed = true; break; }
                        }
                        if (sendFailed) break;
                    }
                }
            }
            if (!chatsToSend.empty()) {
                std::string target = hostMode ? hostTargetId : viewerTargetId;
                if (!target.empty()) {
                    for (const auto& wmsg : chatsToSend) {
                        int n = WideCharToMultiByte(CP_UTF8, 0, wmsg.c_str(), static_cast<int>(wmsg.size()), nullptr, 0, nullptr, nullptr);
                        if (n > 0) {
                            std::string utf8(n, '\0');
                            WideCharToMultiByte(CP_UTF8, 0, wmsg.c_str(), static_cast<int>(wmsg.size()), &utf8[0], n, nullptr, nullptr);
                            std::string b64 = Base64Encode(reinterpret_cast<const BYTE*>(utf8.data()), utf8.size());
                            std::string cmsg = "{\"type\":\"chat\",\"target\":\"" + target + "\",\"text\":\"" + b64 + "\"}\n";
                            if (!tls.SendAll(cmsg.c_str(), cmsg.size())) break;
                        }
                    }
                }
            }
            if (pendingPrivacy >= 0 && !viewerTargetId.empty()) {
                std::string ptext = (pendingPrivacy == 1) ? "__RD_PRIVACY__:1" : "__RD_PRIVACY__:0";
                std::string b64 = Base64Encode(reinterpret_cast<const BYTE*>(ptext.data()), ptext.size());
                std::string pmsg = "{\"type\":\"chat\",\"target\":\"" + viewerTargetId + "\",\"text\":\"" + b64 + "\"}\n";
                if (!tls.SendAll(pmsg.c_str(), pmsg.size())) break;
            }
            if (pendingAudioToggle >= 0 && !viewerTargetId.empty()) {
                std::string atext = (pendingAudioToggle == 1) ? "__RD_AUDI_ON__:1" : "__RD_AUDI_ON__:0";
                std::string b64 = Base64Encode(reinterpret_cast<const BYTE*>(atext.data()), atext.size());
                std::string amsg = "{\"type\":\"chat\",\"target\":\"" + viewerTargetId + "\",\"text\":\"" + b64 + "\"}\n";
                if (!tls.SendAll(amsg.c_str(), amsg.size())) break;
            }
            if (pendingQuality >= 0) {
                SessionState st = m_sessionState.load();
                if (st == SessionState::ConnectedP2P && udpSock != INVALID_SOCKET) {
                    BYTE pkt[5] = { 'Q', 'S', 'E', 'T', static_cast<BYTE>(pendingQuality) };
                    sendto(udpSock, reinterpret_cast<const char*>(pkt), sizeof(pkt), 0,
                        reinterpret_cast<const sockaddr*>(&viewerPeerAddr), sizeof(viewerPeerAddr));
                } else if (!viewerTargetId.empty()) {
                    std::string qmsg = "{\"type\":\"quality\",\"target\":\"" + viewerTargetId + "\",\"q\":\"" + std::to_string(pendingQuality) + "\"}\n";
                    if (!tls.SendAll(qmsg.c_str(), qmsg.size())) break;
                }
            }
            if (hostDisc && hostMode && !hostTargetId.empty()) {
                RemoteInput::ReleaseAllModifiers();
                std::string dreq = "{\"type\":\"disconnect\",\"target\":\"" + hostTargetId + "\"}\n";
                if (!tls.SendAll(dreq.c_str(), dreq.size())) break;
                hostMode = false;
                hostTargetId.clear();
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_hostViewerId.clear();
                }
            }
            if (!inputsToSend.empty()) {
                SessionState st = m_sessionState.load();
                for (const auto& ev : inputsToSend) {
                    if (st == SessionState::ConnectedP2P && udpSock != INVALID_SOCKET) {
                        const auto pkt = inputSender.Packet(&ev);
                        sendto(udpSock, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), 0,
                            reinterpret_cast<const sockaddr*>(&viewerPeerAddr), sizeof(viewerPeerAddr));
                        lastInputSend = GetTickCount64();
                    } else if (st == SessionState::ConnectedRelay && !viewerTargetId.empty()) {
                        std::string b64 = Base64Encode(reinterpret_cast<const BYTE*>(&ev), sizeof(ev));
                        std::string imsg = "{\"type\":\"input\",\"target\":\"" + viewerTargetId + "\",\"ev\":\"" + b64 + "\"}\n";
                        if (!tls.SendAll(imsg.c_str(), imsg.size())) break;
                    }
                }
            }
            // repeat clicks and keys until the other side confirms them
            if (m_sessionState.load() != SessionState::ConnectedP2P) {
                inputSender.Clear();
            } else if (inputSender.Waiting() && udpSock != INVALID_SOCKET && GetTickCount64() - lastInputSend >= 40) {
                const auto pkt = inputSender.Packet(nullptr);
                sendto(udpSock, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), 0,
                       reinterpret_cast<const sockaddr*>(&viewerPeerAddr), sizeof(viewerPeerAddr));
                lastInputSend = GetTickCount64();
            }

            if (!pendingDisc.empty()) {
                std::string dreq = "{\"type\":\"disconnect\",\"target\":\"" + pendingDisc + "\"}\n";
                if (!tls.SendAll(dreq.c_str(), dreq.size())) break;
            }
            if (!pendingAccept.empty()) {
                std::string areq = "{\"type\":\"connect_accept\",\"target\":\"" + pendingAccept + "\"}\n";
                if (!tls.SendAll(areq.c_str(), areq.size())) break;
            }
            if (!pendingReject.empty()) {
                std::string rreq = "{\"type\":\"connect_reject\",\"target\":\"" + pendingReject + "\"}\n";
                if (!tls.SendAll(rreq.c_str(), rreq.size())) break;
            }
            if (!pendingConn.empty()) {
                assembler.Reset();
                std::string req = std::string("{\"type\":\"connect\",\"target\":\"") + pendingConn +
                    (isReconn ? "\",\"reconnect\":true}\n" : "\"}\n");
                if (!tls.SendAll(req.c_str(), req.size())) break;
            }

            bool usbBusy = !m_usbHost.GetExportedDevices().empty() || m_usbViewer.HasAttached();
            bool activeLoop = hostMode || usbBusy || (m_sessionState.load() == SessionState::ConnectedP2P) || (m_sessionState.load() == SessionState::ConnectedRelay);
            bool tlsBroken = false;
            for (int burst = 0; burst < 64; ++burst) {
                int r = tls.ReadLine(line, (burst == 0) ? (usbBusy ? 2 : (activeLoop ? 5 : 30)) : 0);
                if (r < 0) { tlsBroken = true; break; }
                if (r == 0) break;
                {
                std::string t = ExtractJsonString(line, "type");
                if (t == "connect_error") {
                    if (m_sessionState.load() != SessionState::PeerReconnecting) {
                        {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            m_activeTarget.clear();
                        }
                        SetSessionState(SessionState::PeerOffline);
                    }
                } else if (t == "connect_rejected") {
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_activeTarget.clear();
                    }
                    SetSessionState(SessionState::Rejected);
                } else if (t == "connect_accepted") {
                    std::string target = ExtractJsonString(line, "target");
                    std::string pName = ExtractJsonString(line, "name");
                    bool stillActive = false;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        stillActive = (!m_activeTarget.empty() && m_activeTarget == target);
                        if (stillActive) m_peerName = Utf8ToWide(pName);
                    }
                    if (!stillActive) {
                        std::string dreq = "{\"type\":\"disconnect\",\"target\":\"" + target + "\"}\n";
                        tls.SendAll(dreq.c_str(), dreq.size());
                        continue;
                    }
                    SetSessionState(SessionState::ConnectingP2P);
                    viewerTargetId = target;
                    lastFrameRecv = std::chrono::steady_clock::now();
                    std::string pubIp, lanIp;
                    int pubPort = 0, lanPort = 0;
                    ParseEndpointArray(line, "udp", pubIp, pubPort);
                    ParseEndpointArray(line, "lan", lanIp, lanPort);
                    hasViewerExpectedPub = (!pubIp.empty() && inet_pton(AF_INET, pubIp.c_str(), &viewerExpectedPub.sin_addr) == 1);
                    if (hasViewerExpectedPub) { viewerExpectedPub.sin_family = AF_INET; viewerExpectedPub.sin_port = htons(static_cast<u_short>(pubPort)); }
                    hasViewerExpectedLan = (!lanIp.empty() && inet_pton(AF_INET, lanIp.c_str(), &viewerExpectedLan.sin_addr) == 1);
                    if (hasViewerExpectedLan) { viewerExpectedLan.sin_family = AF_INET; viewerExpectedLan.sin_port = htons(static_cast<u_short>(lanPort)); }
                    sockaddr_in peerAddr{};
                    bool punched = TryUdpPunch(udpSock, pubIp, pubPort, lanIp, lanPort, peerAddr);
                    if (punched) {
                        viewerPeerAddr = peerAddr;
                        lastFrameRecv = std::chrono::steady_clock::now();
                        if (m_viewerAudioEnabled.load()) m_audio.StartPlayback();
                        {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            m_pendingQuality = m_savedQuality;
                            m_pendingAudioToggle = m_viewerAudioEnabled.load() ? 1 : 0;
                        }
                        SetSessionState(SessionState::ConnectedP2P);
                    } else {
                        SetSessionState(SessionState::ConnectingRelay);
                        std::string rreq = "{\"type\":\"relay_open\",\"target\":\"" + target + "\"}\n";
                        if (!tls.SendAll(rreq.c_str(), rreq.size())) break;
                    }
                } else if (t == "host_started") {
                    std::string target = ExtractJsonString(line, "target");
                    hostTargetId = target;
                    hostMode = !target.empty();
                    hostUseP2P = false;
                    if (hostMode) {
                        // Pre-arm Unisoc BROM (1782:4d00) so it is captured immediately without PnP restart delay
                        std::thread([this]() { m_usbHost.ArmFilter(0x1782, 0x4D00); }).detach();
                    }
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_hostViewerId = target;
                        if (m_pendingIncoming.fromId == target) {
                            m_peerName = Utf8ToWide(m_pendingIncoming.nameUtf8);
                        }
                    }

                    PendingRequest reqCopy;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        reqCopy = m_pendingIncoming;
                    }
                    if (udpSock != INVALID_SOCKET && reqCopy.fromId == target) {
                        sockaddr_in pubAddr{}, lanAddr{};
                        bool hasPub = (!reqCopy.pubIp.empty() && reqCopy.pubPort > 0 && inet_pton(AF_INET, reqCopy.pubIp.c_str(), &pubAddr.sin_addr) == 1);
                        bool hasLan = (!reqCopy.lanIp.empty() && reqCopy.lanPort > 0 && inet_pton(AF_INET, reqCopy.lanIp.c_str(), &lanAddr.sin_addr) == 1);
                        if (hasPub) { pubAddr.sin_family = AF_INET; pubAddr.sin_port = htons(static_cast<u_short>(reqCopy.pubPort)); }
                        if (hasLan) { lanAddr.sin_family = AF_INET; lanAddr.sin_port = htons(static_cast<u_short>(reqCopy.lanPort)); }
                        hostExpectedPub = pubAddr;
                        hasHostExpectedPub = hasPub;
                        hostExpectedLan = lanAddr;
                        hasHostExpectedLan = hasLan;
                        const char* ping = "P2P_PING";
                        for (int k = 0; k < 5 && m_running.load(); ++k) {
                            if (hasPub) sendto(udpSock, ping, static_cast<int>(strlen(ping)), 0, reinterpret_cast<const sockaddr*>(&pubAddr), sizeof(pubAddr));
                            if (hasLan) sendto(udpSock, ping, static_cast<int>(strlen(ping)), 0, reinterpret_cast<const sockaddr*>(&lanAddr), sizeof(lanAddr));
                            std::this_thread::sleep_for(std::chrono::milliseconds(50));
                        }
                    }
                    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                        PostMessageW(m_notifyHwnd, WM_HOST_EVENT, 1, 0);
                    }
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_pendingHostUsbRefresh = true;
                    }
                    m_audio.StartCapture([this](const BYTE* data, size_t len) {
                        std::lock_guard<std::mutex> lock(m_audioOutMutex);
                        if (m_pendingAudioOut.size() < 24 * AudioEngine::CHUNK_BYTES) {
                            m_pendingAudioOut.insert(m_pendingAudioOut.end(), data, data + len);
                        }
                    });
                } else if (t == "host_cancelled") {
                    m_audio.StopCapture();
                    m_usbHost.DetachAll();
                    RemoteInput::ReleaseAllModifiers();
                    hostMode = false;
                    hostTargetId.clear();
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_lastAcceptedViewer.clear();
                    }
                    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                        PostMessageW(m_notifyHwnd, WM_HOST_EVENT, 2, 0);
                    }
                } else if (t == "relay_ready") {
                    lastFrameRecv = std::chrono::steady_clock::now();
                    if (m_viewerAudioEnabled.load()) m_audio.StartPlayback();
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_pendingQuality = m_savedQuality;
                        m_pendingAudioToggle = m_viewerAudioEnabled.load() ? 1 : 0;
                    }
                    SetSessionState(SessionState::ConnectedRelay);
                } else if (t == "connect_req") {
                    std::string from = ExtractJsonString(line, "from");
                    std::string fromName = ExtractJsonString(line, "name");
                    std::string reconn = ExtractJsonString(line, "reconnect");
                    PendingRequest req{};
                    req.fromId = from;
                    req.nameUtf8 = fromName;
                    ParseEndpointArray(line, "udp", req.pubIp, req.pubPort);
                    ParseEndpointArray(line, "lan", req.lanIp, req.lanPort);

                    bool autoAccept = false;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_pendingIncoming = req;
                        m_cancelledIncomingId.clear();
                        m_peerName = Utf8ToWide(fromName);
                        bool trustedPeer = ConnectionHistory::IsAutoAccept(from);
                        if (trustedPeer || (reconn == "1" && !m_lastAcceptedViewer.empty() && m_lastAcceptedViewer == from)) {
                            autoAccept = true;
                            m_pendingAcceptId = from;
                            m_lastAcceptedViewer = from;
                        } else {
                            m_incomingFrom = from;
                        }
                    }
                    if (!autoAccept && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                        PostMessageW(m_notifyHwnd, WM_INCOMING_REQUEST, 0, 0);
                    }
                } else if (t == "relay_incoming") {
                    std::string from = ExtractJsonString(line, "from");
                    if (!from.empty() && from == hostTargetId) {
                        hostUseP2P = false;
                    }
                } else if (t == "frame") {
                    std::string b64 = ExtractJsonString(line, "data");
                    if (!b64.empty()) {
                        lastFrameRecv = std::chrono::steady_clock::now();
                        if (m_sessionState.load() == SessionState::PeerReconnecting) {
                            SetSessionState(SessionState::ConnectedRelay);
                        }
                        std::vector<BYTE> jpeg = Base64Decode(b64);
                        OnFrameReceived(std::move(jpeg));
                    }
                } else if (t == "peer_lost") {
                    std::string from = ExtractJsonString(line, "from");
                    if (hostMode && from == hostTargetId) {
                        m_audio.StopCapture();
                        m_usbHost.DetachAll();
                        RemoteInput::ReleaseAllModifiers();
                        hostMode = false;
                        hostTargetId.clear();
                        if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                            PostMessageW(m_notifyHwnd, WM_HOST_EVENT, 3, 0);
                        }
                    }
                    bool isViewerTarget = false;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        if (!m_activeTarget.empty() && from == m_activeTarget) {
                            isViewerTarget = true;
                        }
                    }
                    if (isViewerTarget && m_sessionState.load() != SessionState::PeerReconnecting) {
                        peerLostStart = std::chrono::steady_clock::now();
                        lastPeerReconnTry = peerLostStart;
                        SetSessionState(SessionState::PeerReconnecting);
                    }
                } else if (t == "host_mouse") {
                    m_hostMouseLockUntil.store(GetTickCount64() + 2000);
                } else if (t == "chat") {
                    lastFrameRecv = std::chrono::steady_clock::now();
                    if (m_sessionState.load() == SessionState::PeerReconnecting) {
                        SetSessionState(viewerPeerAddr.sin_port != 0 ? SessionState::ConnectedP2P : SessionState::ConnectedRelay);
                    }
                    std::string b64 = ExtractJsonString(line, "text");
                    if (!b64.empty()) {
                        std::vector<BYTE> raw = Base64Decode(b64);
                        std::string utf8(raw.begin(), raw.end());
                        if (!JoinCtrl(ctrlParts, utf8)) continue;
                        if (utf8.compare(0, 12, "__RD_VACK__:") == 0) {
                            if (hostMode) m_streamer.Ack(static_cast<uint32_t>(strtoul(utf8.c_str() + 12, nullptr, 10)));
                            continue;
                        }
                        if (utf8.compare(0, 12, "__RD_VCAP__:") == 0) {
                            if (hostMode) m_streamer.SetH264(utf8.compare(12, std::string::npos, "h264") == 0);
                            continue;
                        }
                        if (utf8 == "__RD_VREF__") {
                            if (hostMode) m_streamer.Refresh();
                            continue;
                        }
                        if (utf8 == "__RD_PRIVACY__:1" || utf8 == "__RD_PRIVACY__:0") {
                            if (hostMode && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                PostMessageW(m_notifyHwnd, WM_PRIVACY_MODE, utf8 == "__RD_PRIVACY__:1" ? 1 : 0, 0);
                            }
                        } else if (utf8 == "__RD_AUDI_ON__:1" || utf8 == "__RD_AUDI_ON__:0") {
                            if (hostMode) {
                                if (utf8 == "__RD_AUDI_ON__:1") {
                                    m_audio.StartCapture([this](const BYTE* data, size_t len) {
                                        std::lock_guard<std::mutex> lock(m_audioOutMutex);
                                        if (m_pendingAudioOut.size() < 24 * AudioEngine::CHUNK_BYTES) {
                                            m_pendingAudioOut.insert(m_pendingAudioOut.end(), data, data + len);
                                        }
                                    });
                                } else {
                                    m_audio.StopCapture();
                                }
                            }
                        } else if (utf8.compare(0, 16, "__RD_AUDI_PCM__:") == 0) {
                            std::vector<BYTE> pcm = Base64Decode(utf8.substr(16));
                            if (!pcm.empty()) {
                                if (m_viewerAudioEnabled.load()) m_audio.PushPlaybackPcm(pcm.data(), pcm.size());
                                if (m_recorder.IsRecording()) m_recorder.PushAudioPcm(pcm.data(), pcm.size());
                            }
                        } else if (utf8.compare(0, 16, "__RD_USB_LIST__:") == 0) {
                            std::string body = utf8.substr(16);
                            std::vector<UsbDeviceInfo> parsed;
                            size_t start = 0;
                            while (start < body.size()) {
                                size_t semi = body.find(';', start);
                                std::string item = (semi == std::string::npos) ? body.substr(start) : body.substr(start, semi - start);
                                if (!item.empty()) {
                                    size_t c1 = item.find(',');
                                    size_t c2 = (c1 != std::string::npos) ? item.find(',', c1 + 1) : std::string::npos;
                                    size_t c3 = (c2 != std::string::npos) ? item.find(',', c2 + 1) : std::string::npos;
                                    size_t c4 = (c3 != std::string::npos) ? item.find(',', c3 + 1) : std::string::npos;
                                    if (c4 != std::string::npos) {
                                        UsbDeviceInfo info{};
                                        info.vid = static_cast<uint16_t>(strtoul(item.substr(0, c1).c_str(), nullptr, 16));
                                        info.pid = static_cast<uint16_t>(strtoul(item.substr(c1 + 1, c2 - c1 - 1).c_str(), nullptr, 16));
                                        info.removable = (item.substr(c2 + 1, c3 - c2 - 1) == "1");
                                        std::vector<BYTE> b1 = Base64Decode(item.substr(c3 + 1, c4 - c3 - 1));
                                        std::vector<BYTE> b2 = Base64Decode(item.substr(c4 + 1));
                                        info.name = Utf8ToWide(std::string(b1.begin(), b1.end()));
                                        info.instanceId = Utf8ToWide(std::string(b2.begin(), b2.end()));
                                        info.attached = m_usbViewer.IsAttached(info.instanceId);
                                        parsed.push_back(std::move(info));
                                    }
                                }
                                if (semi == std::string::npos) break;
                                start = semi + 1;
                            }
                            {
                                std::lock_guard<std::mutex> lock(m_mutex);
                                if (!m_initialUsbCaptured) {
                                    m_initialUsbIds.clear();
                                    for (const auto& p : parsed) m_initialUsbIds.push_back(p.instanceId);
                                    m_initialUsbCaptured = true;
                                }
                                // Forget devices that went away, so that a replug / reboot counts as newly plugged
                                for (auto it = m_initialUsbIds.begin(); it != m_initialUsbIds.end(); ) {
                                    bool present = false;
                                    for (const auto& p : parsed) {
                                        if (_wcsicmp(it->c_str(), p.instanceId.c_str()) == 0) { present = true; break; }
                                    }
                                    if (present) ++it;
                                    else it = m_initialUsbIds.erase(it);
                                }
                                // ...except right after the user disconnected it (the host restarts the devnode then)
                                for (const auto& ud : m_userDetached) {
                                    if (GetTickCount64() - ud.second < 15000 && !IdInList(m_initialUsbIds, ud.first)) {
                                        m_initialUsbIds.push_back(ud.first);
                                    }
                                }
                                for (auto& p : parsed) {
                                    bool wasInitial = false;
                                    for (const auto& iid : m_initialUsbIds) {
                                        if (_wcsicmp(iid.c_str(), p.instanceId.c_str()) == 0) { wasInitial = true; break; }
                                    }
                                    p.newlyPlugged = !wasInitial;
                                    if (!p.attached) {
                                        for (const auto& cid : m_connectingUsbIds) {
                                            if (_wcsicmp(cid.c_str(), p.instanceId.c_str()) == 0) { p.connecting = true; break; }
                                        }
                                    }
                                }
                                m_remoteUsbDevices = std::move(parsed);
                            }
                            if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
                            }
                        } else if (utf8.compare(0, 18, "__RD_USB_ATTACH__:") == 0) {
                            if (hostMode) {
                                std::string b64Inst = utf8.substr(18);
                                std::vector<BYTE> instBytes = Base64Decode(b64Inst);
                                std::wstring instW = Utf8ToWide(std::string(instBytes.begin(), instBytes.end()));
                                UsbDeviceInfo devInfo{};
                                devInfo.instanceId = instW;
                                devInfo.removable = true;
                                auto localDevs = UsbEnumerator::EnumerateExternal();
                                bool present = false;
                                for (const auto& ld : localDevs) {
                                    if (_wcsicmp(ld.instanceId.c_str(), instW.c_str()) == 0) {
                                        devInfo = ld;
                                        present = true;
                                        break;
                                    }
                                }
                                for (const auto& ed : m_usbHost.GetExportedDevices()) {
                                    if (_wcsicmp(ed.instanceId.c_str(), instW.c_str()) == 0) {
                                        devInfo = ed;
                                        present = true;
                                        break;
                                    }
                                }
                                if (!present) {
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_pendingFileCtrl.push_back("__RD_USB_ATTACH_RES__:5," + b64Inst);
                                    m_pendingHostUsbRefresh = true;
                                    continue;
                                }
                                if (devInfo.vid == 0 && devInfo.pid == 0) {
                                    const wchar_t* vp = wcsstr(instW.c_str(), L"VID_");
                                    const wchar_t* pp = wcsstr(instW.c_str(), L"PID_");
                                    if (vp) devInfo.vid = static_cast<uint16_t>(wcstoul(vp + 4, nullptr, 16));
                                    if (pp) devInfo.pid = static_cast<uint16_t>(wcstoul(pp + 4, nullptr, 16));
                                }
                                // Second request for a phone we are already capturing / exporting
                                // (its VirtualBox twin): a second virtual port would only show an unknown device
                                bool twin = false;
                                if (devInfo.preArmed || _wcsicmp(devInfo.service.c_str(), L"VBoxUSB") == 0) {
                                    auto owners = m_usbHost.GetExportedDevices();
                                    {
                                        std::lock_guard<std::mutex> lock(m_mutex);
                                        owners.insert(owners.end(), m_hostAttaching.begin(), m_hostAttaching.end());
                                    }
                                    for (const auto& o : owners) {
                                        if (o.vid == devInfo.vid && o.pid == devInfo.pid &&
                                            _wcsicmp(o.instanceId.c_str(), instW.c_str()) != 0) { twin = true; break; }
                                    }
                                }
                                if (twin) {
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_pendingFileCtrl.push_back("__RD_USB_ATTACH_RES__:9," + b64Inst); // silent
                                    m_pendingHostUsbRefresh = true;
                                    continue;
                                }
                                {
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_hostAttaching.push_back(devInfo);
                                }
                                std::thread([this, b64Inst, devInfo, instW]() {
                                    UsbTunnelError err = m_usbHost.AttachDevice(devInfo, [this, instW](const std::vector<uint8_t>& pkt) {
                                        if (!m_running.load()) return;
                                        std::string msg = MakeUrbMsg(instW, pkt);
                                        std::lock_guard<std::mutex> lk(m_mutex);
                                        m_pendingFileCtrl.push_back(std::move(msg));
                                    });
                                    {
                                        std::lock_guard<std::mutex> lock(m_mutex);
                                        for (auto it = m_hostAttaching.begin(); it != m_hostAttaching.end(); ) {
                                            if (_wcsicmp(it->instanceId.c_str(), instW.c_str()) == 0) it = m_hostAttaching.erase(it);
                                            else ++it;
                                        }
                                    }
                                    if (!m_running.load()) return;
                                    int code = 4;
                                    switch (err) {
                                        case UsbTunnelError::Ok: code = 0; break;
                                        case UsbTunnelError::DriverMissingHost: code = 2; break;
                                        case UsbTunnelError::OpenFailed:
                                        case UsbTunnelError::DeviceNotFound: code = 5; break;
                                        default: code = 4; break;
                                    }
                                    std::string resMsg = "__RD_USB_ATTACH_RES__:" + std::to_string(code) + "," + b64Inst;
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_pendingFileCtrl.push_back(std::move(resMsg));
                                    m_pendingHostUsbRefresh = true;
                                }).detach();
                            }
                        } else if (utf8.compare(0, 18, "__RD_USB_DETACH__:") == 0) {
                            if (hostMode) {
                                std::vector<BYTE> instBytes = Base64Decode(utf8.substr(18));
                                std::wstring instW = Utf8ToWide(std::string(instBytes.begin(), instBytes.end()));
                                std::thread([this, instW]() {
                                    m_usbHost.DetachDevice(instW);
                                    if (!m_running.load()) return;
                                    bool stillHosting = false;
                                    {
                                        std::lock_guard<std::mutex> lock(m_mutex);
                                        stillHosting = !m_hostViewerId.empty();
                                    }
                                    // DetachDevice(keepFilter=false) removed the capture filter: arm it again for the next plug
                                    if (stillHosting) m_usbHost.ArmFilter(0x1782, 0x4D00, false);
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_pendingHostUsbRefresh = true;
                                }).detach();
                            }
                        } else if (utf8.compare(0, 24, "__RD_USB_FORCE_DETACH__:") == 0) {
                            if (!hostMode) {
                                std::vector<BYTE> instBytes = Base64Decode(utf8.substr(24));
                                std::wstring instW = Utf8ToWide(std::string(instBytes.begin(), instBytes.end()));
                                std::thread([this, instW]() { OnViewerUsbGone(instW, false); }).detach();
                            }
                        } else if (utf8.compare(0, 22, "__RD_USB_ATTACH_RES__:") == 0) {
                            if (!hostMode) {
                                std::string body = utf8.substr(22);
                                size_t comma = body.find(',');
                                if (comma != std::string::npos) {
                                    int code = atoi(body.substr(0, comma).c_str());
                                    std::vector<BYTE> instBytes = Base64Decode(body.substr(comma + 1));
                                    std::wstring instW = Utf8ToWide(std::string(instBytes.begin(), instBytes.end()));
                                    WPARAM statusWp = 4;
                                    if (code == 0) {
                                        UsbDeviceInfo targetDev{};
                                        targetDev.instanceId = instW;
                                        targetDev.removable = true;
                                        // Fallback if the list no longer holds it: never attach as 0000:0000
                                        if (const wchar_t* vp = wcsstr(instW.c_str(), L"VID_")) targetDev.vid = static_cast<uint16_t>(wcstoul(vp + 4, nullptr, 16));
                                        if (const wchar_t* pp = wcsstr(instW.c_str(), L"PID_")) targetDev.pid = static_cast<uint16_t>(wcstoul(pp + 4, nullptr, 16));
                                        {
                                            std::lock_guard<std::mutex> lock(m_mutex);
                                            for (const auto& d : m_remoteUsbDevices) {
                                                if (_wcsicmp(d.instanceId.c_str(), instW.c_str()) == 0) {
                                                    targetDev = d;
                                                    break;
                                                }
                                            }
                                        }
                                        std::thread([this, targetDev, instW]() {
                                            // The user may have cancelled (or the attempt timed out) while the host was preparing
                                            bool stillWanted = false;
                                            {
                                                std::lock_guard<std::mutex> lock(m_mutex);
                                                stillWanted = IdInList(m_connectingUsbIds, instW);
                                                if (!stillWanted) m_pendingFileCtrl.push_back(UsbInstMsg("__RD_USB_DETACH__:", instW));
                                            }
                                            if (!stillWanted) return;

                                            UsbTunnelError vErr = m_usbViewer.AttachDevice(targetDev, [this, instW](const std::vector<uint8_t>& pkt) {
                                                if (!m_running.load()) return;
                                                std::string msg = MakeUrbMsg(instW, pkt);
                                                std::lock_guard<std::mutex> lk(m_mutex);
                                                m_pendingFileCtrl.push_back(std::move(msg));
                                            });
                                            if (!m_running.load()) return;
                                            if (vErr == UsbTunnelError::Busy) return; // another attempt for the same device is running

                                            bool cancelledMeanwhile = false;
                                            {
                                                std::lock_guard<std::mutex> lock(m_mutex);
                                                cancelledMeanwhile = !IdInList(m_connectingUsbIds, instW);
                                            }
                                            if (vErr == UsbTunnelError::Ok && cancelledMeanwhile) {
                                                m_usbViewer.DetachDevice(instW);
                                                std::lock_guard<std::mutex> lock(m_mutex);
                                                m_pendingFileCtrl.push_back(UsbInstMsg("__RD_USB_DETACH__:", instW));
                                                return;
                                            }

                                            WPARAM wpOut = 4;
                                            {
                                                std::lock_guard<std::mutex> lock(m_mutex);
                                                for (auto it = m_connectingUsbIds.begin(); it != m_connectingUsbIds.end(); ) {
                                                    if (_wcsicmp(it->c_str(), instW.c_str()) == 0) it = m_connectingUsbIds.erase(it);
                                                    else ++it;
                                                }
                                                for (auto& d : m_remoteUsbDevices) {
                                                    if (_wcsicmp(d.instanceId.c_str(), instW.c_str()) == 0) {
                                                        d.connecting = false;
                                                        if (vErr == UsbTunnelError::Ok) d.attached = true;
                                                    }
                                                }
                                                // Viewer side failed: make the host release the physical device again
                                                if (vErr != UsbTunnelError::Ok) {
                                                    m_pendingFileCtrl.push_back(UsbInstMsg("__RD_USB_DETACH__:", instW));
                                                }
                                            }
                                            if (vErr == UsbTunnelError::Ok) wpOut = 0;
                                            else if (vErr == UsbTunnelError::DriverMissingViewer) wpOut = 2;
                                            else if (vErr == UsbTunnelError::OpenFailed) wpOut = 6;
                                            if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                                PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
                                                PostMessageW(m_notifyHwnd, WM_USB_STATUS, wpOut, 0);
                                            }
                                        }).detach();
                                            continue;
                                    } else {
                                        {
                                            std::lock_guard<std::mutex> lock(m_mutex);
                                            for (auto it = m_connectingUsbIds.begin(); it != m_connectingUsbIds.end(); ) {
                                                if (_wcsicmp(it->c_str(), instW.c_str()) == 0) it = m_connectingUsbIds.erase(it);
                                                else ++it;
                                            }
                                            for (auto& d : m_remoteUsbDevices) {
                                                if (_wcsicmp(d.instanceId.c_str(), instW.c_str()) == 0) {
                                                    d.connecting = false;
                                                }
                                            }
                                        }
                                        if (code == 9) statusWp = 9;
                                        else if (code == 2) statusWp = 3;
                                        else if (code == 5) statusWp = 5;
                                    }
                                    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                        PostMessageW(m_notifyHwnd, WM_USB_DEVICES, 0, 0);
                                        PostMessageW(m_notifyHwnd, WM_USB_STATUS, statusWp, 0);
                                    }
                                }
                            }
                        } else if (utf8.compare(0, 15, "__RD_USB_DBG__:") == 0) {
                            if (!hostMode) {
                                std::vector<BYTE> dbg = Base64Decode(utf8.substr(15));
                                SessionLog::WriteStamped(std::string(dbg.begin(), dbg.end()));
                            }
                        } else if (utf8.compare(0, 15, "__RD_USB_URB__:") == 0) {
                            std::string body = utf8.substr(15);
                            if (body.size() > 9 && body[8] == ':') {
                                uint32_t tag = static_cast<uint32_t>(strtoul(body.substr(0, 8).c_str(), nullptr, 16));
                                std::vector<BYTE> pkt = Base64Decode(body.substr(9));
                                if (!pkt.empty()) {
                                    if (hostMode) {
                                        m_usbHost.PushUrbRequest(tag, pkt);
                                    } else {
                                        m_usbViewer.PushUrbResponse(tag, pkt);
                                    }
                                }
                            }
                        } else if (utf8.compare(0, 12, "__RD_FILE__:") == 0) {
                            bool manReady = false, pullReq = false, cancelReq = false, relayErr = false;
                            uint32_t manTid = 0, pullTid = 0, pullFid = 0, cancelTid = 0;
                            std::vector<RemoteFileEntry> entries;
                            m_fileTransfer.OnControlMessage(utf8,
                                manReady, manTid, entries,
                                pullReq, pullTid, pullFid,
                                cancelReq, cancelTid,
                                relayErr);
                            if (manReady) {
                                {
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_recvManifestTid = manTid;
                                    m_recvManifestEntries = std::move(entries);
                                }
                                if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                    PostMessageW(m_notifyHwnd, WM_FILE_TRANSFER, 1, 0);
                                }
                            } else if (pullReq) {
                                bool isP2P = hostMode ? hostUseP2P : (m_sessionState.load() == SessionState::ConnectedP2P);
                                std::string errMsg;
                                if (!m_fileTransfer.StartPullFile(pullTid, pullFid, isP2P, errMsg) && !errMsg.empty()) {
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_pendingFileCtrl.push_back(std::move(errMsg));
                                }
                            } else if (cancelReq) {
                                m_fileTransfer.CancelOutgoing(cancelTid);
                            } else if (relayErr && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                PostMessageW(m_notifyHwnd, WM_FILE_TRANSFER, 2, 0);
                            }
                        } else {
                            std::wstring wmsg = Utf8ToWide(utf8);
                            if (!wmsg.empty()) {
                                {
                                    std::lock_guard<std::mutex> lock(m_mutex);
                                    m_incomingChats.push_back(std::move(wmsg));
                                }
                                if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                                    PostMessageW(m_notifyHwnd, WM_CHAT_MESSAGE, 0, 0);
                                }
                            }
                        }
                    }
                } else if (t == "quality") {
                    if (hostMode) {
                        std::string qs = ExtractJsonString(line, "q");
                        if (!qs.empty()) {
                            int q = atoi(qs.c_str());
                            if (q >= 0 && q <= 3) hostQualityLevel = q;
                        }
                    }
                } else if (t == "input") {
                    if (hostMode) {
                        std::string b64 = ExtractJsonString(line, "ev");
                        if (!b64.empty()) {
                            std::vector<BYTE> raw = Base64Decode(b64);
                            if (raw.size() == sizeof(RemoteInputEvent)) {
                                RemoteInputEvent ev{};
                                memcpy(&ev, raw.data(), sizeof(ev));
                                RemoteInput::Inject(ev);
                            }
                        }
                    }
                } else if (t == "disconnect") {
                    std::string from = ExtractJsonString(line, "from");
                    bool hadPending = false;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        if (m_pendingIncoming.fromId == from) {
                            m_cancelledIncomingId = from;
                            m_pendingIncoming = PendingRequest{};
                            m_incomingFrom.clear();
                            hadPending = true;
                        }
                    }
                    if (hadPending && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                        PostMessageW(m_notifyHwnd, WM_HOST_EVENT, 2, 0);
                    }
                    if (hostMode && from == hostTargetId) {
                        m_audio.StopCapture();
                        m_usbHost.DetachAll();
                        RemoteInput::ReleaseAllModifiers();
                        hostMode = false;
                        hostTargetId.clear();
                        {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            m_lastAcceptedViewer.clear();
                        }
                        if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
                            PostMessageW(m_notifyHwnd, WM_HOST_EVENT, 0, 0);
                        }
                    }
                    bool isViewerTarget = false;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        if (!m_activeTarget.empty() && from == m_activeTarget) {
                            m_activeTarget.clear();
                            isViewerTarget = true;
                        }
                    }
                    if (isViewerTarget) {
                        SetSessionState(SessionState::PeerClosed);
                    }
                }
                }
            }
            if (tlsBroken) { SessionLog::Write("server connection lost (TLS read failed)"); break; }

            // Viewer watchdog: detect peer internet drop if no frames arrive for 5s
            auto now = std::chrono::steady_clock::now();
            SessionState curSt = m_sessionState.load();
            if (curSt == SessionState::ConnectedP2P && udpSock != INVALID_SOCKET &&
                std::chrono::duration_cast<std::chrono::seconds>(now - lastP2pKeep).count() >= 2) {
                lastP2pKeep = now;
                const char* keep = "P2P_KEEP";
                sendto(udpSock, keep, static_cast<int>(strlen(keep)), 0,
                    reinterpret_cast<const sockaddr*>(&viewerPeerAddr), sizeof(viewerPeerAddr));
            }
            if ((curSt == SessionState::ConnectedP2P || curSt == SessionState::ConnectedRelay) &&
                std::chrono::duration_cast<std::chrono::milliseconds>(now - lastFrameRecv).count() >= 5000) {
                peerLostStart = now;
                lastPeerReconnTry = now;
                SetSessionState(SessionState::PeerReconnecting);
            } else if (curSt == SessionState::PeerReconnecting) {
                if (std::chrono::duration_cast<std::chrono::seconds>(now - peerLostStart).count() >= 30) {
                    if (!viewerTargetId.empty()) {
                        std::string dmsg = "{\"type\":\"disconnect\",\"target\":\"" + viewerTargetId + "\"}\n";
                        tls.SendAll(dmsg.c_str(), dmsg.size());
                        viewerTargetId.clear();
                    }
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_activeTarget.clear();
                    }
                    SetSessionState(SessionState::PeerOffline);
                } else if (std::chrono::duration_cast<std::chrono::seconds>(now - lastPeerReconnTry).count() >= 2) {
                    lastPeerReconnTry = now;
                    if (!viewerTargetId.empty()) {
                        std::string req = "{\"type\":\"connect\",\"target\":\"" + viewerTargetId + "\",\"reconnect\":true}\n";
                        if (!tls.SendAll(req.c_str(), req.size())) break;
                    }
                }
            }

            // Host mode: detect local user moving their mouse and notify viewer to yield for 2s
            if (hostMode) {
                POINT cur{};
                if (GetCursorPos(&cur)) {
                    if (!hasLastHostCursor) {
                        lastHostCursor = cur;
                        hasLastHostCursor = true;
                    } else {
                        int dx = cur.x - lastHostCursor.x;
                        int dy = cur.y - lastHostCursor.y;
                        if (dx < 0) dx = -dx;
                        if (dy < 0) dy = -dy;
                        lastHostCursor = cur;

                        ULONGLONG sinceInject = GetTickCount64() - RemoteInput::LastInjectTick();
                        if ((dx >= 6 || dy >= 6) && sinceInject >= 180 &&
                            std::chrono::duration_cast<std::chrono::milliseconds>(now - lastHostMouseNotify).count() >= 300) {
                            lastHostMouseNotify = now;
                            if (hostUseP2P && udpSock != INVALID_SOCKET) {
                                const char* hm = "HMOU";
                                sendto(udpSock, hm, 4, 0, reinterpret_cast<const sockaddr*>(&hostPeerAddr), sizeof(hostPeerAddr));
                            } else if (!hostTargetId.empty()) {
                                std::string hmsg = "{\"type\":\"host_mouse\",\"target\":\"" + hostTargetId + "\"}\n";
                                if (!tls.SendAll(hmsg.c_str(), hmsg.size())) break;
                            }
                        }
                    }
                }
            } else {
                hasLastHostCursor = false;
            }

            // Host mode: send what the capture thread has prepared
            m_streamer.Configure(hostMode, (hostQualityLevel >= 0 && hostQualityLevel <= 3) ? hostQualityLevel : 1, usbBusy);
            if (hostMode) {
                if (hostTargetId != streamPeer || static_cast<bool>(hostUseP2P) != streamP2p) {
                    streamPeer = hostTargetId;
                    streamP2p = hostUseP2P;
                    m_streamer.SetH264(false);      // until this viewer asks for it
                    m_streamer.Refresh();
                }
                bool sendFailed = false;
                for (const auto& packet : m_streamer.Take()) {
                    if (hostUseP2P) {
                        SendUdpFrame(udpSock, hostPeerAddr, nextFrameId++, packet);
                    } else {
                        std::string fmsg = "{\"type\":\"frame\",\"target\":\"" + hostTargetId + "\",\"data\":\"" + Base64Encode(packet.data(), packet.size()) + "\"}\n";
                        if (!tls.SendAll(fmsg.c_str(), fmsg.size())) { sendFailed = true; break; }
                    }
                }
                if (sendFailed) break;
            } else {
                streamPeer.clear();
            }

            // Flush captured Host audio to Viewer (UDP AUDI in P2P or batched TLS in Relay)
            if (hostMode) {
                std::vector<BYTE> pcmOut;
                {
                    std::lock_guard<std::mutex> lock(m_audioOutMutex);
                    if (!m_pendingAudioOut.empty()) {
                        pcmOut.swap(m_pendingAudioOut);
                    }
                }
                if (!pcmOut.empty()) {
                    if (hostUseP2P && udpSock != INVALID_SOCKET) {
                        for (size_t off = 0; off + AudioEngine::CHUNK_BYTES <= pcmOut.size(); off += AudioEngine::CHUNK_BYTES) {
                            BYTE pkt[4 + AudioEngine::CHUNK_BYTES];
                            memcpy(pkt, "AUDI", 4);
                            memcpy(pkt + 4, pcmOut.data() + off, AudioEngine::CHUNK_BYTES);
                            sendto(udpSock, reinterpret_cast<const char*>(pkt), sizeof(pkt), 0,
                                reinterpret_cast<const sockaddr*>(&hostPeerAddr), sizeof(hostPeerAddr));
                        }
                    } else if (!hostTargetId.empty()) {
                        std::string b64 = Base64Encode(pcmOut.data(), pcmOut.size());
                        std::string apkt = "__RD_AUDI_PCM__:" + b64;
                        std::string b64Json = Base64Encode(reinterpret_cast<const BYTE*>(apkt.data()), apkt.size());
                        std::string amsg = "{\"type\":\"chat\",\"target\":\"" + hostTargetId + "\",\"text\":\"" + b64Json + "\"}\n";
                        if (!tls.SendAll(amsg.c_str(), amsg.size())) break;
                    }
                }
            }

            // Drive outgoing file transfer (P2P ACKed window or TLS Relay chunks)
            {
                std::string target = hostMode ? hostTargetId : viewerTargetId;
                bool isP2P = hostMode ? hostUseP2P : (curSt == SessionState::ConnectedP2P);
                sockaddr_in peer = hostMode ? hostPeerAddr : viewerPeerAddr;
                std::vector<std::string> relayMsgs;
                m_fileTransfer.TickSend(isP2P, static_cast<uintptr_t>(udpSock), &peer, sizeof(peer), relayMsgs);
                if (!target.empty() && !relayMsgs.empty()) {
                    for (const auto& rm : relayMsgs) {
                        std::string b64 = Base64Encode(reinterpret_cast<const BYTE*>(rm.data()), rm.size());
                        std::string cmsg = "{\"type\":\"chat\",\"target\":\"" + target + "\",\"text\":\"" + b64 + "\"}\n";
                        if (!tls.SendAll(cmsg.c_str(), cmsg.size())) break;
                    }
                }
            }

            if (std::chrono::duration_cast<std::chrono::seconds>(now - lastPing).count() >= 5) {
                const char* pingMsg = "{\"type\":\"ping\"}\n";
                if (!tls.SendAll(pingMsg, strlen(pingMsg))) break;
                SendUdpHelloPacket(udpSock, SERVER_HOST, SERVER_UDP_PORT, rawId, tls.RawSocket());
                lastPing = now;
            }
        }
        // Flush clean disconnect if shutting down during an active session or host mode
        if (!m_running.load()) {
            std::string discTarget;
            if (hostMode && !m_usbHost.GetExportedDevices().empty()) {
                static ULONGLONG lastPruneTick = 0;
                ULONGLONG nowPrune = GetTickCount64();
                if (nowPrune - lastPruneTick >= 250) {
                    lastPruneTick = nowPrune;
                    m_usbHost.PruneDisconnectedDevices();
                }
            }
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_pendingDisconnect.empty()) discTarget = m_pendingDisconnect;
                else if (!m_activeTarget.empty()) discTarget = m_activeTarget;
            }
            if (!discTarget.empty()) {
                std::string dreq = "{\"type\":\"disconnect\",\"target\":\"" + discTarget + "\"}\n";
                tls.SendAll(dreq.c_str(), dreq.size());
            }
            if (hostMode && !hostTargetId.empty()) {
                RemoteInput::ReleaseAllModifiers();
                std::string dreq = "{\"type\":\"disconnect\",\"target\":\"" + hostTargetId + "\"}\n";
                tls.SendAll(dreq.c_str(), dreq.size());
            }
        }
        if (udpSock != INVALID_SOCKET) closesocket(udpSock);
        m_audio.StopCapture();
    }

    SetState(ServerState::Disconnected, L"");
    WSACleanup();
}


