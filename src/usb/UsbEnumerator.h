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
    static bool RealId(DWORD devInst, uint16_t& vid, uint16_t& pid);
    static std::wstring LocalPortName(uint16_t vid, uint16_t pid);
    static std::wstring LearnedName(uint16_t vid, uint16_t pid);
    static void LearnName(uint16_t vid, uint16_t pid, const std::wstring& portName);
    static HDEVNOTIFY RegisterHotplug(HWND hwnd);
    static void UnregisterHotplug(HDEVNOTIFY notify);
};
