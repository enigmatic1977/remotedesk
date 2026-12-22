#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

class UsbDriverInstaller {
public:
    static bool IsViewerUdeReady();
    static bool EnsureViewerUdeInstalled();

    static bool IsHostVBoxReady();
    static bool EnsureHostVBoxInstalled();

    // Called from wWinMain when invoked with --install-usb-viewer or --install-usb-host
    static int HandleElevatedCli(const wchar_t* cmdLine);
};
