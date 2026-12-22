#include "UsbEnumerator.h"
#include <setupapi.h>
#include <cfgmgr32.h>
#include <dbt.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <unordered_map>

namespace {
std::mutex g_nameCacheMutex;
std::unordered_map<std::wstring, std::wstring> g_origNames;
std::mutex g_armMutex;
std::vector<uint32_t> g_armed;
std::unordered_map<std::wstring, uint32_t> g_locToVidPid;
std::unordered_map<uint32_t, std::wstring> g_nameByVidPid;
// GUID_DEVINTERFACE_USB_DEVICE {A5DCBF10-6530-11D2-901F-00C04FB951ED}
constexpr GUID kGuidUsbDevice = { 0xA5DCBF10, 0x6530, 0x11D2, { 0x90, 0x1F, 0x00, 0xC0, 0x4F, 0xB9, 0x51, 0xED } };

bool ParseVidPid(const std::wstring& instId, uint16_t& outVid, uint16_t& outPid) {
    outVid = 0;
    outPid = 0;
    auto parseHex4 = [](const wchar_t* p, uint16_t& val) -> bool {
        if (!p[0] || !p[1] || !p[2] || !p[3]) return false;
        wchar_t tmp[5] = { p[0], p[1], p[2], p[3], 0 };
        wchar_t* end = nullptr;
        unsigned long v = wcstoul(tmp, &end, 16);
        if (end != tmp + 4) return false;
        val = static_cast<uint16_t>(v);
        return true;
    };
    const wchar_t* vidPtr = wcsstr(instId.c_str(), L"VID_");
    if (!vidPtr) vidPtr = wcsstr(instId.c_str(), L"vid_");
    const wchar_t* pidPtr = wcsstr(instId.c_str(), L"PID_");
    if (!pidPtr) pidPtr = wcsstr(instId.c_str(), L"pid_");
    if (!vidPtr || !pidPtr) return false;
    return parseHex4(vidPtr + 4, outVid) && parseHex4(pidPtr + 4, outPid);
}

std::wstring GetDevRegProp(HDEVINFO info, SP_DEVINFO_DATA& dev, DWORD prop) {
    wchar_t buf[512] = { 0 };
    DWORD regType = 0, reqSize = 0;
    if (SetupDiGetDeviceRegistryPropertyW(info, &dev, prop, &regType,
        reinterpret_cast<PBYTE>(buf), sizeof(buf) - sizeof(wchar_t), &reqSize)) {
        return std::wstring(buf);
    }
    return L"";
}

bool IsInternalHub(const std::wstring& service, const std::wstring& name) {
    if (_wcsicmp(service.c_str(), L"usbhub") == 0 ||
        _wcsicmp(service.c_str(), L"USBHUB3") == 0 ||
        _wcsicmp(service.c_str(), L"usbhub3") == 0) {
        return true;
    }
    if (name.find(L"Root Hub") != std::wstring::npos ||
        name.find(L"Generic USB Hub") != std::wstring::npos) {
        return true;
    }
    return false;
}

bool IsStandardHidInput(const std::wstring& service, const std::wstring& name) {
    if (_wcsicmp(service.c_str(), L"HidUsb") == 0 ||
        _wcsicmp(service.c_str(), L"mouhid") == 0 ||
        _wcsicmp(service.c_str(), L"kbdhid") == 0) {
        return true;
    }
    if (name.find(L"USB Input Device") != std::wstring::npos ||
        name.find(L"USB Giri") != std::wstring::npos) {
        return true;
    }
    return false;
}
} // namespace

void UsbEnumerator::SetArmedFilters(std::vector<uint32_t> keys) {
    std::lock_guard<std::mutex> lk(g_armMutex);
    g_armed = std::move(keys);
}

std::vector<UsbDeviceInfo> UsbEnumerator::EnumerateExternal() {
    std::vector<UsbDeviceInfo> out;
    HDEVINFO info = SetupDiGetClassDevsW(&kGuidUsbDevice, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE) return out;

    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(info, i, &dev); ++i) {
        wchar_t instBuf[512] = { 0 };
        if (!SetupDiGetDeviceInstanceIdW(info, &dev, instBuf, 511, nullptr)) continue;
        std::wstring instId = instBuf;

        uint16_t vid = 0, pid = 0;
        if (!ParseVidPid(instId, vid, pid)) continue;

        std::wstring loc = GetDevRegProp(info, dev, SPDRP_LOCATION_INFORMATION);
        bool preArmed = false;
        if (vid == 0x80EE && pid == 0xCAFE) {
            uint32_t key = 0;
            {
                std::lock_guard<std::mutex> lk(g_armMutex);
                if (!loc.empty()) {
                    auto it = g_locToVidPid.find(loc);
                    if (it != g_locToVidPid.end()) {
                        uint32_t cand = it->second;
                        if (std::find(g_armed.begin(), g_armed.end(), cand) != g_armed.end()) {
                            key = cand;
                        }
                    }
                }
                if (key == 0 && g_armed.size() == 1) {
                    key = g_armed[0];
                }
            }
            if (key == 0) continue;
            vid = static_cast<uint16_t>(key >> 16);
            pid = static_cast<uint16_t>(key & 0xFFFF);
            preArmed = true;
        } else if (!loc.empty()) {
            std::lock_guard<std::mutex> lk(g_armMutex);
            g_locToVidPid[loc] = (static_cast<uint32_t>(vid) << 16) | pid;
        }

        std::wstring service = GetDevRegProp(info, dev, SPDRP_SERVICE);
        std::wstring friendly = GetDevRegProp(info, dev, SPDRP_FRIENDLYNAME);
        std::wstring desc = GetDevRegProp(info, dev, SPDRP_DEVICEDESC);
        std::wstring name = !friendly.empty() ? friendly : desc;
        if (friendly.empty()) {
            bool isGeneric = (name.find(L"Composite") != std::wstring::npos ||
                              name.find(L"Bile") != std::wstring::npos ||
                              name.find(L"Mass Storage") != std::wstring::npos ||
                              name.find(L"Yığın Depolama") != std::wstring::npos ||
                              name.find(L"Input Device") != std::wstring::npos);
            if (isGeneric) {
                DEVINST child = 0;
                if (CM_Get_Child(&child, dev.DevInst, 0) == CR_SUCCESS) {
                    wchar_t cbuf[512]{};
                    ULONG csz = sizeof(cbuf) - sizeof(wchar_t);
                    if (CM_Get_DevNode_Registry_PropertyW(child, CM_DRP_FRIENDLYNAME, nullptr, cbuf, &csz, 0) == CR_SUCCESS && cbuf[0]) {
                        name = cbuf;
                    } else {
                        csz = sizeof(cbuf) - sizeof(wchar_t);
                        if (CM_Get_DevNode_Registry_PropertyW(child, CM_DRP_DEVICEDESC, nullptr, cbuf, &csz, 0) == CR_SUCCESS && cbuf[0]) {
                            name = cbuf;
                        }
                    }
                }
            }
        }
        if (name.empty()) {
            wchar_t fallback[64]{};
            _snwprintf_s(fallback, _countof(fallback), _TRUNCATE, L"USB Device (%04X:%04X)", vid, pid);
            name = fallback;
        }
        if (IsInternalHub(service, name)) continue;

        {
            uint32_t vpKey = (static_cast<uint32_t>(vid) << 16) | pid;
            std::lock_guard<std::mutex> lk(g_nameCacheMutex);
            bool isVBox = (_wcsicmp(service.c_str(), L"VBoxUSB") == 0) ||
                          (name.find(L"VirtualBox USB") != std::wstring::npos);
            if (isVBox) {
                auto it = g_origNames.find(instId);
                if (it != g_origNames.end() && !it->second.empty()) {
                    name = it->second;
                } else {
                    auto vit = g_nameByVidPid.find(vpKey);
                    if (vit != g_nameByVidPid.end() && !vit->second.empty()) {
                        name = vit->second;
                    } else if (vid == 0x1782 && pid == 0x4D00) {
                        // Captured before Windows ever showed it under its own name
                        name = L"SPRD U2S Diag";
                    } else if (vid != 0x80EE) {
                        wchar_t fb[64]{};
                        _snwprintf_s(fb, _countof(fb), _TRUNCATE, L"USB Device (%04X:%04X)", vid, pid);
                        name = fb;
                    }
                }
            } else {
                g_origNames[instId] = name;
                g_nameByVidPid[vpKey] = name;
            }
        }

        DWORD caps = 0;
        DWORD regType = 0, reqSize = 0;
        SetupDiGetDeviceRegistryPropertyW(info, &dev, SPDRP_CAPABILITIES, &regType,
            reinterpret_cast<PBYTE>(&caps), sizeof(caps), &reqSize);
        bool removable = (caps & CM_DEVCAP_REMOVABLE) != 0;
        if (preArmed) removable = true;
        if (IsStandardHidInput(service, name)) removable = false;

        UsbDeviceInfo item{};
        item.instanceId = std::move(instId);
        item.name = std::move(name);
        item.service = std::move(service);
        item.vid = vid;
        item.pid = pid;
        item.removable = removable;
        item.preArmed = preArmed;
        out.push_back(std::move(item));
    }

    SetupDiDestroyDeviceInfoList(info);

    // Put removable (externally plugged) devices first
    std::stable_sort(out.begin(), out.end(), [](const UsbDeviceInfo& a, const UsbDeviceInfo& b) {
        return a.removable && !b.removable;
    });
    return out;
}

HDEVNOTIFY UsbEnumerator::RegisterHotplug(HWND hwnd) {
    DEV_BROADCAST_DEVICEINTERFACE_W filter{};
    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid = kGuidUsbDevice;
    return RegisterDeviceNotificationW(hwnd, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
}

void UsbEnumerator::UnregisterHotplug(HDEVNOTIFY notify) {
    if (notify) UnregisterDeviceNotification(notify);
}
