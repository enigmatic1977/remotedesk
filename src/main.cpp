#include <windows.h>
#include <mmsystem.h>
#include "core/Theme.h"
#include "core/Localization.h"
#include "core/SettingsStore.h"
#include "core/ConnectionHistory.h"
#include "core/SingleInstance.h"
#include "media/ScreenCapture.h"
#include "usb/UsbDriverInstaller.h"
#include "app/MainWindow.h"

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR lpCmdLine, int nShow) {
    int cliRes = UsbDriverInstaller::HandleElevatedCli(lpCmdLine);
    if (cliRes >= 0) return cliRes;

    SingleInstance instance(L"Local\\RemoteDesk_SingleInstance_Mutex", L"RemoteDeskWindow");
    if (!instance.TryAcquire()) return 0;

    SetProcessDPIAware();
    // 1 ms timer: by default every short wait rounds up to ~15 ms, which adds up on USB round trips
    timeBeginPeriod(1);
    ScreenCapture::Init();
    HDC sdc = GetDC(nullptr);
    Theme::Dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(nullptr, sdc);

    SettingsStore::Load();
    SettingsStore::EnsureMachineDeviceId();
    ConnectionHistory::Load();
    const auto& cfg = SettingsStore::Data();
    if (cfg.lang == static_cast<int8_t>(Lang::En) || cfg.lang == static_cast<int8_t>(Lang::Tr)) {
        Localization::SetLanguage(static_cast<Lang>(cfg.lang));
    } else {
        Localization::DetectSystemLanguage();
    }
    AppTheme initTheme = (cfg.theme == 1) ? AppTheme::Light : (cfg.theme == 2 ? AppTheme::Gray : AppTheme::Dark);
    Theme::SetTheme(initTheme);

    MainWindow win;
    int exitCode = 1;
    if (win.Create(hInst, nShow)) {
        exitCode = win.RunMessageLoop();
    }
    ScreenCapture::Shutdown();
    ExitProcess(static_cast<UINT>(exitCode));
}
