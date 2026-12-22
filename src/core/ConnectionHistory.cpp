#include "ConnectionHistory.h"
#include <shlobj.h>
#include <wincrypt.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace {
constexpr uint32_t kHistMagic = 0x48534452; // "RDSH"
constexpr uint16_t kHistVersion = 3;
constexpr size_t kMaxEntriesPerList = 20;

#pragma pack(push, 1)
struct DiskHistoryHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
};

struct DiskHistoryRecordV1 {
    uint8_t isOutgoing;
    char rawId[12];
    wchar_t name[64];
    wchar_t lastTime[24];
};

struct DiskHistoryRecordV2 {
    uint8_t isOutgoing;
    uint8_t autoAccept;
    char rawId[12];
    wchar_t name[64];
    wchar_t lastTime[24];
};

struct DiskHistoryRecord {
    uint8_t isOutgoing;
    uint8_t autoAccept;
    uint8_t customName;
    char rawId[12];
    wchar_t name[64];
    wchar_t lastTime[24];
};
#pragma pack(pop)
} // namespace

bool ConnectionHistory::GetHistoryPath(wchar_t* outPath, size_t maxChars, bool ensureDir) {
    wchar_t appData[MAX_PATH] = { 0 };
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData))) {
        return false;
    }
    if (ensureDir) {
        wchar_t dir[MAX_PATH] = { 0 };
        _snwprintf(dir, MAX_PATH - 1, L"%s\\RemoteDesk", appData);
        CreateDirectoryW(dir, nullptr);
    }
    _snwprintf(outPath, maxChars - 1, L"%s\\RemoteDesk\\history.dat", appData);
    outPath[maxChars - 1] = L'\0';
    return true;
}

std::wstring ConnectionHistory::CurrentTimeText() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[24] = { 0 };
    _snwprintf(buf, 23, L"%02d.%02d.%04d %02d:%02d",
        st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute);
    return buf;
}

std::wstring ConnectionHistory::FormatId(const std::string& rawId) {
    if (rawId.size() != 9) return std::wstring(rawId.begin(), rawId.end());
    std::wstring out;
    for (size_t i = 0; i < rawId.size(); ++i) {
        if (i > 0 && i % 3 == 0) out.push_back(L' ');
        out.push_back(static_cast<wchar_t>(rawId[i]));
    }
    return out;
}

bool ConnectionHistory::Load() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_outgoing.clear();
    s_incoming.clear();

    wchar_t path[MAX_PATH] = { 0 };
    if (!GetHistoryPath(path, MAX_PATH, false)) return false;

    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;

    DWORD fileSize = GetFileSize(f, nullptr);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0 || fileSize > 256 * 1024) {
        CloseHandle(f);
        return false;
    }

    std::vector<BYTE> encBuf(fileSize);
    DWORD bytesRead = 0;
    BOOL ok = ReadFile(f, encBuf.data(), fileSize, &bytesRead, nullptr);
    CloseHandle(f);
    if (!ok || bytesRead != fileSize) return false;

    DATA_BLOB inBlob{ bytesRead, encBuf.data() };
    DATA_BLOB outBlob{ 0, nullptr };
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob) || !outBlob.pbData) {
        return false;
    }

    bool valid = false;
    if (outBlob.cbData >= sizeof(DiskHistoryHeader)) {
        const auto* hdr = reinterpret_cast<const DiskHistoryHeader*>(outBlob.pbData);
        if (hdr->magic == kHistMagic && hdr->version == kHistVersion) {
            size_t expected = sizeof(DiskHistoryHeader) + static_cast<size_t>(hdr->count) * sizeof(DiskHistoryRecord);
            if (outBlob.cbData == expected) {
                const auto* recs = reinterpret_cast<const DiskHistoryRecord*>(outBlob.pbData + sizeof(DiskHistoryHeader));
                for (uint16_t i = 0; i < hdr->count; ++i) {
                    HistoryEntry e{};
                    e.isOutgoing = (recs[i].isOutgoing != 0);
                    e.autoAccept = (recs[i].autoAccept != 0);
                    e.customName = (recs[i].customName != 0);
                    char idBuf[12]{};
                    memcpy(idBuf, recs[i].rawId, sizeof(idBuf));
                    idBuf[11] = '\0';
                    e.rawId = idBuf;

                    wchar_t nameBuf[64]{};
                    memcpy(nameBuf, recs[i].name, sizeof(nameBuf));
                    nameBuf[63] = L'\0';
                    e.name = nameBuf;

                    wchar_t timeBuf[24]{};
                    memcpy(timeBuf, recs[i].lastTime, sizeof(timeBuf));
                    timeBuf[23] = L'\0';
                    e.lastTime = timeBuf;

                    if (e.rawId.size() == 9) {
                        if (e.isOutgoing) {
                            if (s_outgoing.size() < kMaxEntriesPerList) s_outgoing.push_back(std::move(e));
                        } else {
                            if (s_incoming.size() < kMaxEntriesPerList) s_incoming.push_back(std::move(e));
                        }
                    }
                }
                valid = true;
            }
        } else if (hdr->magic == kHistMagic && hdr->version == 2) {
            size_t expected = sizeof(DiskHistoryHeader) + static_cast<size_t>(hdr->count) * sizeof(DiskHistoryRecordV2);
            if (outBlob.cbData == expected) {
                const auto* recs = reinterpret_cast<const DiskHistoryRecordV2*>(outBlob.pbData + sizeof(DiskHistoryHeader));
                for (uint16_t i = 0; i < hdr->count; ++i) {
                    HistoryEntry e{};
                    e.isOutgoing = (recs[i].isOutgoing != 0);
                    e.autoAccept = (recs[i].autoAccept != 0);
                    e.customName = false;
                    char idBuf[12]{};
                    memcpy(idBuf, recs[i].rawId, sizeof(idBuf));
                    idBuf[11] = '\0';
                    e.rawId = idBuf;

                    wchar_t nameBuf[64]{};
                    memcpy(nameBuf, recs[i].name, sizeof(nameBuf));
                    nameBuf[63] = L'\0';
                    e.name = nameBuf;

                    wchar_t timeBuf[24]{};
                    memcpy(timeBuf, recs[i].lastTime, sizeof(timeBuf));
                    timeBuf[23] = L'\0';
                    e.lastTime = timeBuf;

                    if (e.rawId.size() == 9) {
                        if (e.isOutgoing) {
                            if (s_outgoing.size() < kMaxEntriesPerList) s_outgoing.push_back(std::move(e));
                        } else {
                            if (s_incoming.size() < kMaxEntriesPerList) s_incoming.push_back(std::move(e));
                        }
                    }
                }
                valid = true;
            }
        } else if (hdr->magic == kHistMagic && hdr->version == 1) {
            size_t expected = sizeof(DiskHistoryHeader) + static_cast<size_t>(hdr->count) * sizeof(DiskHistoryRecordV1);
            if (outBlob.cbData == expected) {
                const auto* recs = reinterpret_cast<const DiskHistoryRecordV1*>(outBlob.pbData + sizeof(DiskHistoryHeader));
                for (uint16_t i = 0; i < hdr->count; ++i) {
                    HistoryEntry e{};
                    e.isOutgoing = (recs[i].isOutgoing != 0);
                    e.autoAccept = false;
                    char idBuf[12]{};
                    memcpy(idBuf, recs[i].rawId, sizeof(idBuf));
                    idBuf[11] = '\0';
                    e.rawId = idBuf;

                    wchar_t nameBuf[64]{};
                    memcpy(nameBuf, recs[i].name, sizeof(nameBuf));
                    nameBuf[63] = L'\0';
                    e.name = nameBuf;

                    wchar_t timeBuf[24]{};
                    memcpy(timeBuf, recs[i].lastTime, sizeof(timeBuf));
                    timeBuf[23] = L'\0';
                    e.lastTime = timeBuf;

                    if (e.rawId.size() == 9) {
                        if (e.isOutgoing) {
                            if (s_outgoing.size() < kMaxEntriesPerList) s_outgoing.push_back(std::move(e));
                        } else {
                            if (s_incoming.size() < kMaxEntriesPerList) s_incoming.push_back(std::move(e));
                        }
                    }
                }
                valid = true;
            }
        }
    }
    LocalFree(outBlob.pbData);
    return valid;
}

bool ConnectionHistory::Save() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return SaveLocked();
}

bool ConnectionHistory::SaveLocked() {
    wchar_t path[MAX_PATH] = { 0 };
    if (!GetHistoryPath(path, MAX_PATH, true)) return false;

    size_t total = s_outgoing.size() + s_incoming.size();
    std::vector<BYTE> plain(sizeof(DiskHistoryHeader) + total * sizeof(DiskHistoryRecord), 0);
    auto* hdr = reinterpret_cast<DiskHistoryHeader*>(plain.data());
    hdr->magic = kHistMagic;
    hdr->version = kHistVersion;
    hdr->count = static_cast<uint16_t>(total);

    auto* recs = reinterpret_cast<DiskHistoryRecord*>(plain.data() + sizeof(DiskHistoryHeader));
    size_t idx = 0;
    auto writeList = [&](const std::vector<HistoryEntry>& list) {
        for (const auto& e : list) {
            DiskHistoryRecord& r = recs[idx++];
            r.isOutgoing = e.isOutgoing ? 1 : 0;
            r.autoAccept = e.autoAccept ? 1 : 0;
            r.customName = e.customName ? 1 : 0;
            strncpy_s(r.rawId, sizeof(r.rawId), e.rawId.c_str(), _TRUNCATE);
            wcsncpy_s(r.name, 64, e.name.c_str(), _TRUNCATE);
            wcsncpy_s(r.lastTime, 24, e.lastTime.c_str(), _TRUNCATE);
        }
    };
    writeList(s_outgoing);
    writeList(s_incoming);

    DATA_BLOB inBlob{ static_cast<DWORD>(plain.size()), plain.data() };
    DATA_BLOB outBlob{ 0, nullptr };
    if (!CryptProtectData(&inBlob, L"RemoteDeskHistory", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return false;
    }

    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        LocalFree(outBlob.pbData);
        return false;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(f, outBlob.pbData, outBlob.cbData, &written, nullptr);
    CloseHandle(f);
    LocalFree(outBlob.pbData);
    return ok && written == outBlob.cbData;
}

void ConnectionHistory::Record(bool isOutgoing, const std::string& rawId, const std::wstring& name) {
    if (rawId.size() != 9) return;
    std::lock_guard<std::mutex> lock(s_mutex);
    auto& list = isOutgoing ? s_outgoing : s_incoming;

    std::wstring keptName = name;
    bool keptAuto = false;
    bool keptCustom = false;
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (it->rawId == rawId) {
            if (it->customName && !it->name.empty()) {
                keptName = it->name;
                keptCustom = true;
            } else if (keptName.empty()) {
                keptName = it->name;
            }
            keptAuto = it->autoAccept;
            list.erase(it);
            break;
        }
    }

    HistoryEntry entry{};
    entry.isOutgoing = isOutgoing;
    entry.autoAccept = isOutgoing ? false : keptAuto;
    entry.customName = keptCustom;
    entry.rawId = rawId;
    entry.name = keptName;
    entry.lastTime = CurrentTimeText();
    list.insert(list.begin(), std::move(entry));
    if (list.size() > kMaxEntriesPerList) {
        list.resize(kMaxEntriesPerList);
    }
    SaveLocked();
}

void ConnectionHistory::Rename(bool isOutgoing, const std::string& rawId, const std::wstring& newName) {
    std::lock_guard<std::mutex> lock(s_mutex);
    auto& list = isOutgoing ? s_outgoing : s_incoming;
    std::wstring trimmed = newName;
    while (!trimmed.empty() && (trimmed.front() == L' ' || trimmed.front() == L'\t')) trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && (trimmed.back() == L' ' || trimmed.back() == L'\t')) trimmed.pop_back();
    for (auto& e : list) {
        if (e.rawId == rawId) {
            e.name = trimmed;
            e.customName = !trimmed.empty();
            SaveLocked();
            return;
        }
    }
}

void ConnectionHistory::Remove(bool isOutgoing, const std::string& rawId) {
    std::lock_guard<std::mutex> lock(s_mutex);
    auto& list = isOutgoing ? s_outgoing : s_incoming;
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (it->rawId == rawId) {
            list.erase(it);
            SaveLocked();
            return;
        }
    }
}

std::wstring ConnectionHistory::DisplayName(bool isOutgoing, const std::string& rawId) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const auto& list = isOutgoing ? s_outgoing : s_incoming;
    for (const auto& e : list) {
        if (e.rawId == rawId) return e.name;
    }
    return L"";
}

void ConnectionHistory::ToggleAutoAccept(const std::string& rawId) {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (auto& e : s_incoming) {
        if (e.rawId == rawId) {
            e.autoAccept = !e.autoAccept;
            SaveLocked();
            return;
        }
    }
}

bool ConnectionHistory::IsAutoAccept(const std::string& rawId) {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (const auto& e : s_incoming) {
        if (e.rawId == rawId) return e.autoAccept;
    }
    return false;
}

std::vector<HistoryEntry> ConnectionHistory::Outgoing() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_outgoing;
}

std::vector<HistoryEntry> ConnectionHistory::Incoming() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_incoming;
}
