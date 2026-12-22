#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct UsbDeviceInfo {
    std::wstring instanceId;
    std::wstring name;
    std::wstring service;
    uint16_t vid = 0;
    uint16_t pid = 0;
    bool removable = false;
    bool attached = false;
    bool connecting = false;
    bool newlyPlugged = false;
    bool preArmed = false;
};

class UsbEnumerator {
public:
    static void SetArmedFilters(std::vector<uint32_t> keys);
    static std::vector<UsbDeviceInfo> EnumerateExternal();
    static HDEVNOTIFY RegisterHotplug(HWND hwnd);
    static void UnregisterHotplug(HDEVNOTIFY notify);
};
