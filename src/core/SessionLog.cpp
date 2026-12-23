#include "SessionLog.h"
#include <windows.h>
#include <cstdio>
#include <mutex>

namespace {
std::mutex g_mutex;
std::string g_peerId;
std::wstring g_peerName; // already safe for a file name

std::wstring PathForToday() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring path = std::wstring(tmp) + L"RemoteDesk";
    CreateDirectoryW(path.c_str(), nullptr);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t date[16]{};
    swprintf(date, 16, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
    path += L"\\";
    if (g_peerId.empty()) {
        path += L"general";
    } else {
        path += std::wstring(g_peerId.begin(), g_peerId.end());
        if (!g_peerName.empty()) path += L"_" + g_peerName;
    }
    return path + L"_" + date + L".log";
}

void AppendLocked(const std::string& line) {
    FILE* f = _wfopen(PathForToday().c_str(), L"a");
    if (!f) return;
    fprintf(f, "%s\n", line.c_str());
    fclose(f);
}

std::string Stamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[32]{};
    snprintf(buf, sizeof(buf), "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return buf;
}
} // namespace

namespace SessionLog {
void SetPeer(const std::string& peerId, const std::wstring& peerName, const char* role) {
    if (peerId.empty()) return; // keep writing to the last peer's file after a disconnect
    std::wstring safe;
    for (wchar_t c : peerName) {
        if (safe.size() >= 40) break;
        safe += (c < 32 || wcschr(L"<>:\"/\\|?* ", c)) ? L'-' : c;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string id;
    for (char c : peerId) if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) id += c;
    if (id == g_peerId && safe == g_peerName) return;
    g_peerId = id;
    g_peerName = safe;
    AppendLocked(Stamp() + "===== session with " + id + ", this PC is the " + role + ", build " __DATE__ " " __TIME__);
}

void Write(const std::string& line) {
    std::lock_guard<std::mutex> lock(g_mutex);
    AppendLocked(Stamp() + line);
}

void WriteStamped(const std::string& line) {
    std::lock_guard<std::mutex> lock(g_mutex);
    AppendLocked(line);
}
} // namespace SessionLog
