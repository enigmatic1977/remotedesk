#include "UsbEnumerator.h"
#include <setupapi.h>
#include <cfgmgr32.h>
#include <dbt.h>
#include <winioctl.h>
#include <usbiodef.h>
#include <usbioctl.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <mutex>

namespace {
std::mutex g_armMutex;
std::vector<uint32_t> g_armed;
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
constexpr GUID kGuidPortsClass = { 0x4D36E978, 0xE325, 0x11CE, { 0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18 } };
constexpr GUID kGuidUsbHub = { 0xF18A0E88, 0xC30C, 0x11D0, { 0x88, 0x15, 0x00, 0xA0, 0xC9, 0x06, 0xBE, 0xD8 } };
constexpr wchar_t kNameKey[] = L"Software\\RemoteDesk\\UsbNames";

std::wstring NodeText(DEVINST node, ULONG prop) {
    wchar_t buf[512]{};
    ULONG size = sizeof(buf) - sizeof(wchar_t);
    return CM_Get_DevNode_Registry_PropertyW(node, prop, nullptr, buf, &size, 0) == CR_SUCCESS ? std::wstring(buf) : L"";
}

// The "Ports (COM & LPT)" name under a USB device; a diagnostic port wins over the others
std::wstring PortNameBelow(DEVINST node, int depth) {
    std::wstring first;
    if (_wcsicmp(NodeText(node, CM_DRP_CLASS).c_str(), L"Ports") == 0) first = NodeText(node, CM_DRP_FRIENDLYNAME);
    DEVINST child = 0;
    if (depth < 3 && CM_Get_Child(&child, node, 0) == CR_SUCCESS) {
        do {
            std::wstring n = PortNameBelow(child, depth + 1);
            if (n.find(L"Diag") != std::wstring::npos) return n;
            if (first.empty()) first = n;
        } while (CM_Get_Sibling(&child, child, 0) == CR_SUCCESS);
    }
    return first;
}

std::wstring VendorName(uint16_t vid, uint16_t pid) {
    if (vid == 0x1782 && pid == 0x4D00) return L"SPRD U2S Diag";
    if (vid == 0x0E8D && pid == 0x2000) return L"MediaTek PreLoader USB VCOM";
    if (vid == 0x0E8D && pid == 0x0003) return L"MediaTek USB Port";
    if (vid == 0x05C6 && pid == 0x9008) return L"Qualcomm HS-USB QDLoader 9008";
    wchar_t fb[64]{};
    swprintf(fb, 64, L"USB Device (%04X:%04X)", vid, pid);
    return fb;
}
} // namespace

// Vendor / product id as reported by the hub: true also while VirtualBox shows the device as 80EE:CAFE
bool UsbEnumerator::RealId(DWORD devInst, uint16_t& vid, uint16_t& pid) {
    DEVINST parent = 0;
    wchar_t parentId[MAX_DEVICE_ID_LEN]{};
    ULONG port = 0, size = sizeof(port);
    if (CM_Get_DevNode_Registry_PropertyW(devInst, CM_DRP_ADDRESS, nullptr, &port, &size, 0) != CR_SUCCESS ||
        CM_Get_Parent(&parent, devInst, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(parent, parentId, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return false;
    HDEVINFO hubs = SetupDiGetClassDevsW(&kGuidUsbHub, parentId, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (hubs == INVALID_HANDLE_VALUE) return false;
    bool ok = false;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    if (SetupDiEnumDeviceInterfaces(hubs, nullptr, &kGuidUsbHub, 0, &iface)) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(hubs, &iface, nullptr, 0, &need, nullptr);
        std::vector<BYTE> buf(need + sizeof(wchar_t));
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (need && SetupDiGetDeviceInterfaceDetailW(hubs, &iface, detail, need, nullptr, nullptr)) {
            HANDLE hub = CreateFileW(detail->DevicePath, GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (hub != INVALID_HANDLE_VALUE) {
                BYTE out[sizeof(USB_NODE_CONNECTION_INFORMATION_EX) + 30 * sizeof(USB_PIPE_INFO)]{};
                auto* info = reinterpret_cast<USB_NODE_CONNECTION_INFORMATION_EX*>(out);
                info->ConnectionIndex = port;
                DWORD got = 0;
                if (DeviceIoControl(hub, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX, info, sizeof(out), info, sizeof(out), &got, nullptr) &&
                    info->DeviceDescriptor.idVendor != 0) {
                    vid = info->DeviceDescriptor.idVendor;
                    pid = info->DeviceDescriptor.idProduct;
                    ok = true;
                }
                CloseHandle(hub);
            }
        }
    }
    SetupDiDestroyDeviceInfoList(hubs);
    return ok;
}

std::wstring UsbEnumerator::LearnedName(uint16_t vid, uint16_t pid) {
    wchar_t value[16]{}, name[256]{};
    swprintf(value, 16, L"%04X:%04X", vid, pid);
    DWORD size = sizeof(name) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_CURRENT_USER, kNameKey, value, RRF_RT_REG_SZ, nullptr, name, &size) != ERROR_SUCCESS) return L"";
    return name;
}

// Remembers a Device Manager port name (without its "(COMn)") for this exact vendor / product id
void UsbEnumerator::LearnName(uint16_t vid, uint16_t pid, const std::wstring& portName) {
    const std::wstring name = portName.substr(0, portName.rfind(L" (COM"));
    if (name.empty() || name == LearnedName(vid, pid)) return;
    wchar_t value[16]{};
    swprintf(value, 16, L"%04X:%04X", vid, pid);
    RegSetKeyValueW(HKEY_CURRENT_USER, kNameKey, value, REG_SZ, name.c_str(),
                    static_cast<DWORD>((name.size() + 1) * sizeof(wchar_t)));
}

// Port name of a device present on this PC (on the viewer: of the tunnelled phone)
std::wstring UsbEnumerator::LocalPortName(uint16_t vid, uint16_t pid) {
    std::wstring result;
    HDEVINFO ports = SetupDiGetClassDevsW(&kGuidPortsClass, nullptr, nullptr, DIGCF_PRESENT);
    if (ports == INVALID_HANDLE_VALUE) return result;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(ports, i, &dev); ++i) {
        wchar_t inst[512]{};
        uint16_t v = 0, p = 0;
        if (!SetupDiGetDeviceInstanceIdW(ports, &dev, inst, 511, nullptr) || !ParseVidPid(inst, v, p) || v != vid || p != pid) continue;
        std::wstring n = GetDevRegProp(ports, dev, SPDRP_FRIENDLYNAME);
        if (result.empty() || n.find(L"Diag") != std::wstring::npos) result = n;
    }
    SetupDiDestroyDeviceInfoList(ports);
    return result;
}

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

        bool preArmed = false;
        if (vid == 0x80EE && pid == 0xCAFE) {
            uint16_t rv = 0, rp = 0;
            const bool known = RealId(dev.DevInst, rv, rp);
            uint32_t key = (static_cast<uint32_t>(rv) << 16) | rp;
            {
                std::lock_guard<std::mutex> lk(g_armMutex);
                if (!known && g_armed.size() == 1) key = g_armed[0];
                if (std::find(g_armed.begin(), g_armed.end(), key) == g_armed.end()) key = 0;
            }
            if (key == 0) continue;
            vid = static_cast<uint16_t>(key >> 16);
            pid = static_cast<uint16_t>(key & 0xFFFF);
            preArmed = true;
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

        // Names are tied to the exact vendor / product id, never to the USB socket
        if (preArmed || _wcsicmp(service.c_str(), L"VBoxUSB") == 0 || name.find(L"VirtualBox USB") != std::wstring::npos) {
            std::wstring learned = LearnedName(vid, pid);
            name = learned.empty() ? VendorName(vid, pid) : learned;
        } else {
            std::wstring port = PortNameBelow(dev.DevInst, 0);
            if (!port.empty()) {
                LearnName(vid, pid, port);
                name = port;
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
