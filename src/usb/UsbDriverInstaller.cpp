#include "UsbDriverInstaller.h"
#include "UsbDriverIds.h"
#include "UsbIpProtocol.h"
#include <setupapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <vector>

namespace {

bool ExtractResToFile(int resId, const std::wstring& outPath) {
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC hr = FindResourceW(mod, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hr) return false;
    HGLOBAL hg = LoadResource(mod, hr);
    if (!hg) return false;
    DWORD sz = SizeofResource(mod, hr);
    const void* ptr = LockResource(hg);
    if (!ptr || sz == 0) return false;

    HANDLE f = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(f, ptr, sz, &written, nullptr);
    CloseHandle(f);
    return ok && written == sz;
}

std::wstring GetDriverTempDir() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"RemoteDesk_UsbDrv";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool RunHiddenCmd(const std::wstring& cmdLine, DWORD timeoutMs = 30000) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mut = cmdLine;
    if (!CreateProcessW(nullptr, &mut[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return exitCode == 0;
}

bool RunElevatedSelf(const wchar_t* arg) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exePath;
    sei.lpParameters = arg;
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return false;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 45000);
        CloseHandle(sei.hProcess);
    }
    return true;
}

bool HasRootUdeDevNode() {
    if (UsbDriverInstaller::IsViewerUdeReady()) return true;
    static const GUID kUsbClass = { 0x36fc9e60, 0xc465, 0x11cf, { 0x80, 0x56, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
    HDEVINFO devs = SetupDiGetClassDevsW(&kUsbClass, L"ROOT", nullptr, DIGCF_ALLCLASSES);
    if (devs == INVALID_HANDLE_VALUE) return false;
    SP_DEVINFO_DATA data{};
    data.cbSize = sizeof(data);
    bool found = false;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devs, i, &data); ++i) {
        wchar_t hw[256]{};
        if (SetupDiGetDeviceRegistryPropertyW(devs, &data, SPDRP_HARDWAREID, nullptr,
                                            reinterpret_cast<PBYTE>(hw), sizeof(hw) - 2, nullptr)) {
            if (_wcsicmp(hw, L"ROOT\\USBIP_WIN2\\UDE") == 0) {
                found = true;
                break;
            }
        }
    }
    SetupDiDestroyDeviceInfoList(devs);
    return found;
}

bool InstallViewerUdeElevated() {
    std::wstring dir = GetDriverTempDir();
    ExtractResToFile(IDR_DRV_UDE_SYS, dir + L"\\usbip2_ude.sys");
    ExtractResToFile(IDR_DRV_UDE_INF, dir + L"\\usbip2_ude.inf");
    ExtractResToFile(IDR_DRV_UDE_CAT, dir + L"\\usbip2_ude.cat");
    ExtractResToFile(IDR_DRV_FLT_SYS, dir + L"\\usbip2_filter.sys");
    ExtractResToFile(IDR_DRV_FLT_INF, dir + L"\\usbip2_filter.inf");
    ExtractResToFile(IDR_DRV_FLT_CAT, dir + L"\\usbip2_filter.cat");

    std::wstring infUde = dir + L"\\usbip2_ude.inf";
    std::wstring infFlt = dir + L"\\usbip2_filter.inf";

    wchar_t sysDir[MAX_PATH]{};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    std::wstring pnpExe = std::wstring(sysDir) + L"\\pnputil.exe";
    RunHiddenCmd(L"\"" + pnpExe + L"\" /add-driver \"" + infUde + L"\" /install");
    RunHiddenCmd(L"\"" + pnpExe + L"\" /add-driver \"" + infFlt + L"\" /install");

    if (!HasRootUdeDevNode()) {
        // {36FC9E60-C465-11CF-8056-444553540000} GUID_DEVCLASS_USB
        static const GUID kUsbClass = { 0x36fc9e60, 0xc465, 0x11cf, { 0x80, 0x56, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
        HDEVINFO devs = SetupDiCreateDeviceInfoList(&kUsbClass, nullptr);
        if (devs != INVALID_HANDLE_VALUE) {
            SP_DEVINFO_DATA devData{};
            devData.cbSize = sizeof(devData);
            if (SetupDiCreateDeviceInfoW(devs, L"USB", &kUsbClass, L"USBip 3.X Emulated Host Controller",
                                         nullptr, DICD_GENERATE_ID, &devData)) {
                const wchar_t hwId[] = L"ROOT\\USBIP_WIN2\\UDE\0";
                SetupDiSetDeviceRegistryPropertyW(devs, &devData, SPDRP_HARDWAREID,
                    reinterpret_cast<const BYTE*>(hwId), sizeof(hwId));
                SetupDiCallClassInstaller(DIF_REGISTERDEVICE, devs, &devData);
            }
            SetupDiDestroyDeviceInfoList(devs);
        }
    }

    typedef BOOL(WINAPI* UpdateDriverFn)(HWND, LPCWSTR, LPCWSTR, DWORD, PBOOL);
    HMODULE hNewDev = LoadLibraryW(L"newdev.dll");
    if (hNewDev) {
        auto fnUpdate = reinterpret_cast<UpdateDriverFn>(GetProcAddress(hNewDev, "UpdateDriverForPlugAndPlayDevicesW"));
        if (fnUpdate) {
            BOOL reboot = FALSE;
            fnUpdate(nullptr, L"ROOT\\USBIP_WIN2\\UDE", infUde.c_str(), 1 /* INSTALLFLAG_FORCE */, &reboot);
        }
        FreeLibrary(hNewDev);
    }

    for (int i = 0; i < 30; ++i) {
        if (UsbDriverInstaller::IsViewerUdeReady()) return true;
        Sleep(100);
    }
    return UsbDriverInstaller::IsViewerUdeReady();
}

bool InstallHostVBoxElevated() {
    std::wstring dir = GetDriverTempDir();
    ExtractResToFile(IDR_DRV_VBOX_SYS, dir + L"\\VBoxUSB.sys");
    ExtractResToFile(IDR_DRV_VBOXMON_SYS, dir + L"\\VBoxUSBMon.sys");
    ExtractResToFile(IDR_DRV_VBOX_INF, dir + L"\\VBoxUSB.inf");
    ExtractResToFile(IDR_DRV_VBOX_CAT, dir + L"\\VBoxUSB.cat");

    wchar_t sysDir[MAX_PATH]{};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    std::wstring monDst = std::wstring(sysDir) + L"\\drivers\\VBoxUSBMon.sys";
    CopyFileW((dir + L"\\VBoxUSBMon.sys").c_str(), monDst.c_str(), FALSE);

    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (scm) {
        SC_HANDLE svc = OpenServiceW(scm, L"VBoxUSBMon", SERVICE_ALL_ACCESS);
        if (!svc) {
            svc = CreateServiceW(scm, L"VBoxUSBMon", L"VirtualBox USB Monitor Driver",
                                 SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START,
                                 SERVICE_ERROR_NORMAL, monDst.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
        }
        if (svc) {
            StartServiceW(svc, 0, nullptr);
            CloseServiceHandle(svc);
        }
        CloseServiceHandle(scm);
    }

    std::wstring pnpExe = std::wstring(sysDir) + L"\\pnputil.exe";
    RunHiddenCmd(L"\"" + pnpExe + L"\" /add-driver \"" + dir + L"\\VBoxUSB.inf\" /install");

    for (int i = 0; i < 20; ++i) {
        if (UsbDriverInstaller::IsHostVBoxReady()) return true;
        Sleep(100);
    }
    return UsbDriverInstaller::IsHostVBoxReady();
}

} // namespace

bool UsbDriverInstaller::IsViewerUdeReady() {
    HDEVINFO devs = SetupDiGetClassDevsW(&UsbIpProto::GUID_DEVINTERFACE_USBIP_VHCI, nullptr, nullptr,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) return false;
    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);
    bool ok = SetupDiEnumDeviceInterfaces(devs, nullptr, &UsbIpProto::GUID_DEVINTERFACE_USBIP_VHCI, 0, &ifData) != FALSE;
    SetupDiDestroyDeviceInfoList(devs);
    return ok;
}

bool UsbDriverInstaller::EnsureViewerUdeInstalled() {
    if (IsViewerUdeReady()) return true;
    if (IsUserAnAdmin()) {
        return InstallViewerUdeElevated();
    }
    RunElevatedSelf(L"--install-usb-viewer");
    return IsViewerUdeReady();
}

bool UsbDriverInstaller::IsHostVBoxReady() {
    HANDLE h = CreateFileW(L"\\\\.\\VBoxUSBMon", GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return true;
    }
    return false;
}

bool UsbDriverInstaller::EnsureHostVBoxInstalled() {
    if (IsHostVBoxReady()) return true;
    if (IsUserAnAdmin()) {
        return InstallHostVBoxElevated();
    }
    RunElevatedSelf(L"--install-usb-host");
    return IsHostVBoxReady();
}

int UsbDriverInstaller::HandleElevatedCli(const wchar_t* cmdLine) {
    if (!cmdLine) return -1;
    if (wcsstr(cmdLine, L"--install-usb-viewer") != nullptr) {
        return InstallViewerUdeElevated() ? 0 : 1;
    }
    if (wcsstr(cmdLine, L"--install-usb-host") != nullptr) {
        return InstallHostVBoxElevated() ? 0 : 1;
    }
    return -1;
}
