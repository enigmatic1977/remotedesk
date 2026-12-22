#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include "Localization.h"
#include "Theme.h"

struct SettingsData {
    uint32_t magic = 0x4B534452; // 'RDSK'
    uint32_t version = 5;
    int32_t winX = 0;
    int32_t winY = 0;
    int32_t winW = 0;
    int32_t winH = 0;
    uint8_t maximized = 0;
    int8_t lang = -1; // -1 = system language, 0 = En, 1 = Tr
    uint8_t hasWindowRect = 0;
    uint8_t theme = 0; // 0 = Dark, 1 = Light
    char deviceId[12] = {}; // 9-digit persistent ID
    wchar_t recordPath[260] = {};
    uint8_t usbHideStandard = 1;
    uint8_t usbAutoConnect = 1;
    uint8_t audioEnabled = 1;
    uint8_t streamQuality = 1;
    int32_t panelWidth = 290;
};

class SettingsStore {
public:
    static bool Load();
    static bool Save();
    static const SettingsData& Data() { return s_data; }

    static void SaveLanguage(Lang lang);
    static void SaveTheme(AppTheme theme);
    static void SaveDeviceId(const char* rawId);
    static std::string EnsureMachineDeviceId();
    static void SaveRecordPath(const wchar_t* path);
    static void SaveUsbOptions(bool hideStandard, bool autoConnect);
    static void SaveSessionPrefs(bool audioEnabled, int quality, int panelWidth);
    static std::wstring EffectiveRecordPath();
    static void SaveWindowState(HWND hwnd, Lang lang, AppTheme theme);
    static bool IsRectVisibleOnAnyMonitor(const RECT& rc);

private:
    static bool GetSettingsPath(wchar_t* outPath, size_t maxChars, bool ensureDir);
    static inline SettingsData s_data{};
};
