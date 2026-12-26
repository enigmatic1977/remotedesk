#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <atomic>
#include "../ui/TabBar.h"
#include "../ui/StatusBar.h"
#include "../ui/ToastPopup.h"
#include "../ui/IncomingBar.h"
#include "../ui/PrivacyOverlay.h"
#include "../views/HomeView.h"
#include "../views/SettingsView.h"
#include "../views/SessionView.h"
#include "../net/ServerClient.h"
#include "../net/VirtualClipboard.h"

class MainWindow {
public:
    static constexpr UINT_PTR TIMER_STATUS_ANIM = 2;
    static constexpr UINT_PTR TIMER_FS_BAR_HIDE = 4;
    bool Create(HINSTANCE hInst, int nShow);
    int RunMessageLoop();

private:
    static LRESULT CALLBACK StaticWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    LRESULT WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    void Paint(HWND h, HDC dc);
    bool IsClickableAt(HWND h, int x, int y) const;
    void SetFullscreen(HWND h, bool enable);
    void CheckFullscreenBarTimeout(HWND h);
    void SyncChatControls(HWND h);
    void SendCurrentChatMessage(HWND h);
    void OpenHostChatTab(HWND h, bool overPrivacy);

    HWND m_hwnd = nullptr;
    HDEVNOTIFY m_usbNotify = nullptr;
    bool m_tracking = false;
    bool m_isFullscreen = false;
    bool m_wasMaximized = false;
    ULONGLONG m_fsBarHideAt = 0;
    bool m_panelOpenBeforeFs = false;
    void PressRemote(HWND h, int bit, uint16_t x, uint16_t y);
    void ReleaseRemote(HWND h, int bit, uint16_t x, uint16_t y);
    void ReleaseAllRemote(HWND h);
    int m_remoteHeld = 0;                 // mouse buttons pressed on the remote PC
    uint16_t m_remoteX = 0, m_remoteY = 0;
    bool ApplyPortNames(std::vector<UsbDeviceInfo>& devs);
    void RecordCanvas(ULONGLONG minGapMs);
    std::wstring m_shownUsbNames;
    ULONGLONG m_lastNameCheck = 0, m_lastRefreshAsk = 0, m_lastRecordFrame = 0;
    std::atomic<DWORD> m_selfClipSeq{ 0 };
    std::string m_currentOutgoingId;
    WINDOWPLACEMENT m_savedPlacement{};
    TabBar m_tabBar;
    StatusBar m_statusBar;
    ToastPopup m_toast;
    IncomingBar m_incomingBar;
    PrivacyOverlay m_privacyOverlay;
    HomeView m_homeView;
    SettingsView m_settingsView;
    SessionView m_sessionView;
    ServerClient m_server;
    VirtualClipboard m_virtualClipboard;
    std::vector<std::wstring> m_autoTriggeredUsbIds;
};
