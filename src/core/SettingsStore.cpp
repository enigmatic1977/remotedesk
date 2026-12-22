#include "SettingsStore.h"
#include <shlobj.h>
#include <wincrypt.h>
#include <cwchar>

bool SettingsStore::GetSettingsPath(wchar_t* outPath, size_t maxChars, bool ensureDir) {
    wchar_t appData[MAX_PATH] = { 0 };
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData))) {
        return false;
    }

    if (ensureDir) {
        wchar_t dir[MAX_PATH] = { 0 };
        _snwprintf(dir, MAX_PATH - 1, L"%s\\RemoteDesk", appData);
        CreateDirectoryW(dir, nullptr);
    }

    _snwprintf(outPath, maxChars - 1, L"%s\\RemoteDesk\\settings.dat", appData);
    outPath[maxChars - 1] = L'\0';
    return true;
}

bool SettingsStore::Load() {
    s_data = SettingsData{};

    wchar_t path[MAX_PATH] = { 0 };
    if (!GetSettingsPath(path, MAX_PATH, false)) return false;

    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;

    DWORD fileSize = GetFileSize(f, nullptr);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0 || fileSize > 65536) {
        CloseHandle(f);
        return false;
    }

    BYTE* encBuf = new BYTE[fileSize];
    DWORD bytesRead = 0;
    BOOL ok = ReadFile(f, encBuf, fileSize, &bytesRead, nullptr);
    CloseHandle(f);

    if (!ok || bytesRead != fileSize) {
        delete[] encBuf;
        return false;
    }

    DATA_BLOB inBlob{ bytesRead, encBuf };
    DATA_BLOB outBlob{ 0, nullptr };
    BOOL decOk = CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
    delete[] encBuf;

    if (!decOk || !outBlob.pbData) return false;

    bool valid = false;
    if (outBlob.cbData == sizeof(SettingsData)) {
        const auto* loaded = reinterpret_cast<const SettingsData*>(outBlob.pbData);
        if (loaded->magic == 0x4B534452 && loaded->version == 5) {
            s_data = *loaded;
            s_data.deviceId[11] = '\0';
            s_data.recordPath[259] = L'\0';
            valid = true;
        }
    } else if (outBlob.cbData == sizeof(SettingsData) - sizeof(s_data.audioEnabled) - sizeof(s_data.streamQuality) - sizeof(s_data.panelWidth) - 2 /* trailing struct pad if any */ ||
               (outBlob.cbData >= 560 && outBlob.cbData < sizeof(SettingsData))) {
        const auto* magicPtr = reinterpret_cast<const uint32_t*>(outBlob.pbData);
        const auto* verPtr = magicPtr + 1;
        if (*magicPtr == 0x4B534452 && (*verPtr >= 1 && *verPtr <= 4)) {
            memcpy(&s_data, outBlob.pbData, outBlob.cbData);
            s_data.version = 5;
            s_data.deviceId[11] = '\0';
            s_data.recordPath[259] = L'\0';
            if (*verPtr < 4) {
                s_data.usbHideStandard = 1;
                s_data.usbAutoConnect = 1;
            }
            s_data.audioEnabled = 1;
            s_data.streamQuality = 1;
            s_data.panelWidth = 290;
            valid = true;
        }
    }
    LocalFree(outBlob.pbData);
    EnsureMachineDeviceId();
    return valid;
}

bool SettingsStore::Save() {
    wchar_t path[MAX_PATH] = { 0 };
    if (!GetSettingsPath(path, MAX_PATH, true)) return false;

    DATA_BLOB inBlob{ sizeof(SettingsData), reinterpret_cast<BYTE*>(&s_data) };
    DATA_BLOB outBlob{ 0, nullptr };
    if (!CryptProtectData(&inBlob, L"RemoteDeskSettings", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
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

void SettingsStore::SaveLanguage(Lang lang) {
    s_data.lang = static_cast<int8_t>(lang);
    Save();
}

void SettingsStore::SaveTheme(AppTheme theme) {
    s_data.theme = static_cast<uint8_t>(theme);
    Save();
}

void SettingsStore::SaveDeviceId(const char* rawId) {
    if (!rawId) return;
    if (strncmp(s_data.deviceId, rawId, 9) == 0 && strlen(s_data.deviceId) == 9) return;
    memset(s_data.deviceId, 0, sizeof(s_data.deviceId));
    strncpy(s_data.deviceId, rawId, 9);
    Save();
}

void SettingsStore::SaveRecordPath(const wchar_t* path) {
    if (!path) return;
    wcsncpy_s(s_data.recordPath, 260, path, _TRUNCATE);
    Save();
}

std::string SettingsStore::EnsureMachineDeviceId() {
    if (strlen(s_data.deviceId) == 9) {
        return std::string(s_data.deviceId);
    }
    HKEY hKey = nullptr;
    wchar_t guid[128]{};
    DWORD sz = sizeof(guid);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0, KEY_READ | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
        RegQueryValueExW(hKey, L"MachineGuid", nullptr, nullptr, reinterpret_cast<LPBYTE>(guid), &sz);
        RegCloseKey(hKey);
    }
    if (guid[0] == L'\0') {
        DWORD volSerial = 0;
        GetVolumeInformationW(L"C:\\", nullptr, 0, &volSerial, nullptr, nullptr, nullptr, 0);
        _snwprintf(guid, 127, L"VOL-%08lX", volSerial);
    }
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; guid[i] != L'\0'; ++i) {
        hash ^= static_cast<uint64_t>(guid[i]);
        hash *= 1099511628211ULL;
    }
    uint32_t num = static_cast<uint32_t>(100000000ULL + (hash % 900000000ULL));
    char buf[12]{};
    snprintf(buf, sizeof(buf), "%09u", num);
    SaveDeviceId(buf);
    return std::string(s_data.deviceId);
}

void SettingsStore::SaveUsbOptions(bool hideStandard, bool autoConnect) {
    s_data.usbHideStandard = hideStandard ? 1 : 0;
    s_data.usbAutoConnect = autoConnect ? 1 : 0;
    Save();
}

void SettingsStore::SaveSessionPrefs(bool audioEnabled, int quality, int panelWidth) {
    s_data.audioEnabled = audioEnabled ? 1 : 0;
    if (quality < 0) quality = 0;
    if (quality > 3) quality = 3;
    s_data.streamQuality = static_cast<uint8_t>(quality);
    if (panelWidth >= 240 && panelWidth <= 540) {
        s_data.panelWidth = panelWidth;
    }
    Save();
}

std::wstring SettingsStore::EffectiveRecordPath() {
    if (s_data.recordPath[0] != L'\0') {
        return std::wstring(s_data.recordPath);
    }
    wchar_t base[MAX_PATH] = { 0 };
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_MYVIDEO, nullptr, SHGFP_TYPE_CURRENT, base))) {
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, base))) {
            GetTempPathW(MAX_PATH, base);
        }
    }
    std::wstring dir = std::wstring(base);
    if (!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
    dir += L"RemoteDesk";
    return dir;
}

void SettingsStore::SaveWindowState(HWND hwnd, Lang lang, AppTheme theme) {
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd, &wp)) {
        RECT r = wp.rcNormalPosition;
        s_data.winX = r.left;
        s_data.winY = r.top;
        s_data.winW = r.right - r.left;
        s_data.winH = r.bottom - r.top;
        s_data.maximized = (wp.showCmd == SW_SHOWMAXIMIZED) ? 1 : 0;
        s_data.hasWindowRect = 1;
    }
    s_data.lang = static_cast<int8_t>(lang);
    s_data.theme = static_cast<uint8_t>(theme);
    Save();
}

bool SettingsStore::IsRectVisibleOnAnyMonitor(const RECT& rc) {
    if (rc.right - rc.left < 100 || rc.bottom - rc.top < 100) return false;
    return MonitorFromRect(&rc, MONITOR_DEFAULTTONULL) != nullptr;
}
