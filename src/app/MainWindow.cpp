#include "MainWindow.h"
#include "../core/Theme.h"
#include "../core/SettingsStore.h"
#include "../core/ConnectionHistory.h"
#include "../core/Localization.h"
#include "../core/ClipboardHelper.h"
#include <windowsx.h>
#include <shlobj.h>
#include <fstream>
#include <sstream>

namespace {

std::wstring UsbHistoryFilePath() {
    wchar_t appData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
        std::wstring dir = std::wstring(appData) + L"\\RemoteDesk";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\usb_history.txt";
    }
    return L"usb_history.txt";
}

std::vector<std::wstring> LoadUsbHistory() {
    std::vector<std::wstring> list;
    std::wifstream in(UsbHistoryFilePath().c_str());
    std::wstring line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (!line.empty()) list.push_back(line);
    }
    return list;
}

void WriteUsbHistory(const std::vector<std::wstring>& list) {
    std::wofstream out(UsbHistoryFilePath().c_str(), std::ios::trunc);
    for (const auto& s : list) out << s << L"\n";
}

static std::wstring ExtractVidPidTag(const std::wstring& instId) {
    const wchar_t* v = wcsstr(instId.c_str(), L"VID_");
    if (!v) v = wcsstr(instId.c_str(), L"vid_");
    const wchar_t* p = wcsstr(instId.c_str(), L"PID_");
    if (!p) p = wcsstr(instId.c_str(), L"pid_");
    if (v && p && wcslen(v) >= 8 && wcslen(p) >= 8) {
        return std::wstring(v, 8) + L"&" + std::wstring(p, 8);
    }
    return L"";
}

bool IsUsbInHistory(const std::wstring& instId, uint16_t vid, uint16_t pid) {
    auto list = LoadUsbHistory();
    wchar_t vpTag[24]{};
    if (vid != 0 || pid != 0) swprintf(vpTag, 24, L"VID_%04X&PID_%04X", vid, pid);
    for (const auto& s : list) {
        if (_wcsicmp(s.c_str(), instId.c_str()) == 0) return true;
        if (vpTag[0] && _wcsicmp(s.c_str(), vpTag) == 0) return true;
    }
    return false;
}

void SaveUsbHistoryId(const std::wstring& instId) {
    if (instId.empty()) return;
    auto list = LoadUsbHistory();
    std::wstring vp = ExtractVidPidTag(instId);
    bool hasInst = false, hasVp = vp.empty();
    for (const auto& s : list) {
        if (_wcsicmp(s.c_str(), instId.c_str()) == 0) hasInst = true;
        if (!vp.empty() && _wcsicmp(s.c_str(), vp.c_str()) == 0) hasVp = true;
    }
    if (hasInst && hasVp) return;
    if (!hasInst) list.push_back(instId);
    if (!hasVp) list.push_back(vp);
    WriteUsbHistory(list);
}

void RemoveUsbHistoryId(const std::wstring& instId) {
    if (instId.empty()) return;
    auto list = LoadUsbHistory();
    bool changed = false;
    const std::wstring vp = ExtractVidPidTag(instId); // IsUsbInHistory matches this too
    for (auto it = list.begin(); it != list.end(); ) {
        if (_wcsicmp(it->c_str(), instId.c_str()) == 0 || (!vp.empty() && _wcsicmp(it->c_str(), vp.c_str()) == 0)) {
            it = list.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed) WriteUsbHistory(list);
}

std::vector<std::wstring> g_usbManualOff; // "VID_xxxx&PID_xxxx", UI thread only

void SetUsbManualOff(const std::wstring& instId, bool off) {
    const std::wstring vp = ExtractVidPidTag(instId);
    if (vp.empty()) return;
    for (auto it = g_usbManualOff.begin(); it != g_usbManualOff.end(); ) {
        if (_wcsicmp(it->c_str(), vp.c_str()) == 0) it = g_usbManualOff.erase(it);
        else ++it;
    }
    if (off) g_usbManualOff.push_back(vp);
}

bool IsUsbManualOff(uint16_t vid, uint16_t pid) {
    wchar_t tag[24]{};
    swprintf(tag, 24, L"VID_%04X&PID_%04X", vid, pid);
    for (const auto& s : g_usbManualOff) {
        if (_wcsicmp(s.c_str(), tag) == 0) return true;
    }
    return false;
}

} // namespace

// Device Manager port names: from this PC once the phone is attached, remembered afterwards
bool MainWindow::ApplyPortNames(std::vector<UsbDeviceInfo>& devs) {
    std::wstring shown;
    for (auto& d : devs) {
        std::wstring port;
        if (d.attached) port = UsbEnumerator::LocalPortName(d.vid, d.pid);
        if (!port.empty()) {
            UsbEnumerator::LearnName(d.vid, d.pid, port);
            d.name = port;
        } else if (d.attached || d.name.rfind(L"USB Device (", 0) == 0) {
            const std::wstring learned = UsbEnumerator::LearnedName(d.vid, d.pid);
            if (!learned.empty()) d.name = learned;
        }
        shown += d.instanceId + L"=" + d.name + L";";
    }
    const bool changed = shown != m_shownUsbNames;
    m_shownUsbNames = shown;
    return changed;
}

// bit: 1 left, 2 right, 4 middle. Down events are even steps after LeftDown, releases follow them.
void MainWindow::PressRemote(HWND h, int bit, uint16_t x, uint16_t y) {
    RemoteInputEvent ev{};
    ev.type = static_cast<uint8_t>(static_cast<int>(RemoteInputType::LeftDown) + (bit == 1 ? 0 : bit == 2 ? 2 : 4));
    ev.x = m_remoteX = x;
    ev.y = m_remoteY = y;
    m_remoteHeld |= bit;
    SetCapture(h);      // the release must reach us even outside the window
    m_server.SendRemoteInput(ev);
}

void MainWindow::ReleaseRemote(HWND h, int bit, uint16_t x, uint16_t y) {
    if (!(m_remoteHeld & bit)) return;
    m_remoteHeld &= ~bit;
    RemoteInputEvent ev{};
    ev.type = static_cast<uint8_t>(static_cast<int>(RemoteInputType::LeftUp) + (bit == 1 ? 0 : bit == 2 ? 2 : 4));
    ev.x = x;
    ev.y = y;
    m_server.SendRemoteInput(ev);
    if (!m_remoteHeld && GetCapture() == h) ReleaseCapture();
}

void MainWindow::ReleaseAllRemote(HWND h) {
    for (int bit = 1; bit <= 4; bit <<= 1) ReleaseRemote(h, bit, m_remoteX, m_remoteY);
}

void MainWindow::RecordCanvas(ULONGLONG minGapMs) {
    if (!m_server.IsRecordingVideo() || GetTickCount64() - m_lastRecordFrame < minGapMs) return;
    std::vector<BYTE> jpeg;
    if (m_sessionView.SnapshotJpeg(jpeg)) {
        m_lastRecordFrame = GetTickCount64();
        m_server.RecordVideoFrame(jpeg);
    }
}

bool MainWindow::Create(HINSTANCE hInst, int nShow) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"RemoteDeskWindow";
    RegisterClassExW(&wc);

    RECT wa = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);

    int ww = Theme::S(Theme::CARD_W) * 2 + Theme::S(20) + Theme::S(24) * 2;
    int wh = Theme::S(600);
    if (ww < Theme::S(700)) ww = Theme::S(700);
    int wx = wa.left + ((wa.right - wa.left) - ww) / 2;
    int wy = wa.top + ((wa.bottom - wa.top) - wh) / 2;

    const auto& cfg = SettingsStore::Data();
    if (cfg.hasWindowRect) {
        RECT saved = { cfg.winX, cfg.winY, cfg.winX + cfg.winW, cfg.winY + cfg.winH };
        if (SettingsStore::IsRectVisibleOnAnyMonitor(saved)) {
            wx = cfg.winX;
            wy = cfg.winY;
            ww = (cfg.winW >= Theme::S(700)) ? cfg.winW : Theme::S(700);
            wh = (cfg.winH >= Theme::S(250)) ? cfg.winH : Theme::S(250);
        }
    }

    m_hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"RemoteDesk",
        WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
        wx, wy, ww, wh,
        nullptr, nullptr, hInst, this);
    if (!m_hwnd) return false;

    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

    // Disable Windows 11 DWM border color if supported (safe no-op on Windows 10)
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
        using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        auto fn = reinterpret_cast<DwmSetAttrFn>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
        if (fn) {
            DWORD noColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
            fn(m_hwnd, 34 /* DWMWA_BORDER_COLOR */, &noColor, sizeof(noColor));
        }
        FreeLibrary(dwm);
    }

    m_toast.Init(hInst);
    m_privacyOverlay.Init(hInst, m_hwnd);
    m_virtualClipboard.Start([this](DWORD seq) { m_selfClipSeq.store(seq); });
    AddClipboardFormatListener(m_hwnd);
    m_usbNotify = UsbEnumerator::RegisterHotplug(m_hwnd);
    m_sessionView.Panel().SetUsbOptions(cfg.usbHideStandard != 0, cfg.usbAutoConnect != 0);
    m_sessionView.ApplyPreferences(cfg.audioEnabled != 0, cfg.streamQuality, cfg.panelWidth);
    m_server.SetRemoteAudioEnabled(cfg.audioEnabled != 0);
    m_server.SetStreamQuality(cfg.streamQuality);
    m_homeView.CreateControls(m_hwnd, hInst);
    m_homeView.SetServerInfo(false, L"");
    m_sessionView.Panel().CreateControls(m_hwnd, hInst);
    SetTimer(m_hwnd, TIMER_STATUS_ANIM, 60, nullptr);

    ShowWindow(m_hwnd, cfg.maximized ? SW_SHOWMAXIMIZED : nShow);
    UpdateWindow(m_hwnd);
    m_server.Start(m_hwnd, cfg.deviceId);
    return true;
}

int MainWindow::RunMessageLoop() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            if (m_tabBar.ActiveTab() == T_HOME && m_homeView.IsRemoteEdit(msg.hwnd)) {
                PostMessageW(m_hwnd, HomeView::WM_ENTER_CONNECT, 0, 0);
                continue;
            }
            if (m_tabBar.ActiveTab() == T_HOME && m_homeView.IsRenameEdit(msg.hwnd)) {
                PostMessageW(m_hwnd, HomeView::WM_RENAME_COMMIT, 0, 0);
                continue;
            }
            if (m_sessionView.Panel().IsChatEdit(msg.hwnd)) {
                PostMessageW(m_hwnd, ChatPanel::WM_CHAT_ENTER, 0, 0);
                continue;
            }
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            if (m_tabBar.ActiveTab() == T_HOME && m_homeView.IsRenameEdit(msg.hwnd)) {
                PostMessageW(m_hwnd, HomeView::WM_RENAME_CANCEL, 0, 0);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

LRESULT CALLBACK MainWindow::StaticWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    }
    if (self) return self->WndProc(h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

bool MainWindow::IsClickableAt(HWND h, int x, int y) const {
    if (!m_isFullscreen && m_tabBar.IsClickableAt(h, x, y)) return true;
    RECT rc;
    GetClientRect(h, &rc);
    if (!m_isFullscreen && m_incomingBar.IsClickableAt(rc.right, rc.bottom, x, y)) return true;
    if (m_tabBar.ActiveTab() == T_HOME && m_homeView.IsClickableAt(h, x, y)) return true;
    if (m_tabBar.ActiveTab() == T_SETTINGS && m_settingsView.IsClickableAt(h, x, y)) return true;
    if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.IsClickableAt(h, x, y)) return true;
    if (m_tabBar.ActiveTab() == T_CHAT) {
        int topY = Theme::S(Theme::BAR_H);
        int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
        if (m_sessionView.Panel().IsClickableAt(rc.right, rc.bottom, topY, botY, x, y)) return true;
    }
    return false;
}

void MainWindow::SyncChatControls(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.HasVideoFrame()) {
        int barTop = m_isFullscreen ? 0 : Theme::S(Theme::BAR_H);
        int barH = Theme::S(36);
        int botArea = m_isFullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
        int panelTop = (m_isFullscreen && !m_sessionView.IsFullscreenBarVisible()) ? 0 : (barTop + barH);
        m_sessionView.Panel().SetFullTabMode(false);
        m_sessionView.Panel().SyncControls(h, true, rc.right, rc.bottom, panelTop, botArea);
    } else if (m_tabBar.ActiveTab() == T_CHAT) {
        int topY = Theme::S(Theme::BAR_H);
        int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
        m_sessionView.Panel().SetFullTabMode(true);
        m_sessionView.Panel().SetOpen(true);
        m_sessionView.Panel().SyncControls(h, true, rc.right, rc.bottom, topY, botY);
    } else {
        m_sessionView.Panel().SyncControls(h, false, rc.right, rc.bottom, 0, 0);
    }
    m_homeView.SetVisible(m_tabBar.ActiveTab() == T_HOME);
}

void MainWindow::SendCurrentChatMessage(HWND h) {
    std::wstring text;
    if (m_sessionView.Panel().TryTakeInputText(text)) {
        m_sessionView.Panel().AddMessage(true, text);
        m_server.SendChatMessage(text);
        InvalidateRect(h, nullptr, FALSE);
    }
}

void MainWindow::OpenHostChatTab(HWND h, bool overPrivacy) {
    m_sessionView.Panel().SetFullTabMode(true);
    m_sessionView.Panel().SetOpen(true);
    m_sessionView.Panel().SetActiveTab(0);
    std::wstring title = m_server.PeerName();
    if (title.empty() && !m_server.HostViewerId().empty()) {
        title = ServerClient::FormatId(m_server.HostViewerId());
    }
    if (title.empty()) title = Localization::Strings().chatTitle;
    m_tabBar.OpenChatTab(h, title);
    SyncChatControls(h);
    if (overPrivacy) {
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetForegroundWindow(h);
        m_privacyOverlay.SetChatWindow(h);
    }
    InvalidateRect(h, nullptr, FALSE);
}

namespace {
void BringToFront(HWND h) {
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(h);
    FlashWindow(h, TRUE);
}
} // namespace

void MainWindow::SetFullscreen(HWND h, bool enable) {
    if (m_isFullscreen == enable) return;
    if (enable) {
        m_savedPlacement.length = sizeof(m_savedPlacement);
        GetWindowPlacement(h, &m_savedPlacement);
        m_wasMaximized = (m_savedPlacement.showCmd == SW_SHOWMAXIMIZED);
        HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(mon, &info)) {
            if (m_wasMaximized) ShowWindow(h, SW_RESTORE);
            m_isFullscreen = true;
            m_panelOpenBeforeFs = m_sessionView.Panel().IsOpen();
            m_sessionView.SetFullscreen(true);
            SyncChatControls(h);
            m_fsBarHideAt = GetTickCount64() + 1000;
            SetWindowPos(h, HWND_TOP,
                info.rcMonitor.left, info.rcMonitor.top,
                info.rcMonitor.right - info.rcMonitor.left,
                info.rcMonitor.bottom - info.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
            SetTimer(h, TIMER_FS_BAR_HIDE, 100, nullptr);
        }
    } else {
        KillTimer(h, TIMER_FS_BAR_HIDE);
        m_isFullscreen = false;
        m_fsBarHideAt = 0;
        m_sessionView.SetFullscreen(false);
        const SessionState st = m_server.CurrentSessionState();
        if (m_panelOpenBeforeFs && (st == SessionState::ConnectedP2P || st == SessionState::ConnectedRelay ||
                                    st == SessionState::PeerReconnecting || st == SessionState::Reconnecting)) {
            m_sessionView.Panel().SetOpen(true);
        }
        if (m_savedPlacement.length == sizeof(m_savedPlacement)) {
            // Restore exact normal rect and show state (keeps taskbar visible & max/restore working)
            SetWindowPlacement(h, &m_savedPlacement);
            if (m_wasMaximized) {
                ShowWindow(h, SW_MAXIMIZE);
            }
        }
        m_wasMaximized = false;
        SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0,
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE);
        SyncChatControls(h);
    }
    InvalidateRect(h, nullptr, FALSE);
}

void MainWindow::CheckFullscreenBarTimeout(HWND h) {
    if (!m_isFullscreen || !m_sessionView.IsFullscreenBarVisible()) return;
    if (m_sessionView.IsQualityMenuOpen()) {
        m_fsBarHideAt = GetTickCount64() + 1000;
        return;
    }
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(h, &pt);
    if (pt.y <= Theme::S(36)) {
        m_fsBarHideAt = GetTickCount64() + 1000;
        return;
    }
    if (GetTickCount64() >= m_fsBarHideAt) {
        m_sessionView.SetFullscreenBarVisible(false);
        SyncChatControls(h);
        InvalidateRect(h, nullptr, FALSE);
    }
}

void MainWindow::Paint(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    int w = rc.right, hgt = rc.bottom;

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, hgt);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    const auto& col = Theme::Colors();
    Theme::FillRectColor(mem, rc, col.tab);

    if (m_isFullscreen && m_tabBar.ActiveTab() == T_SESSION) {
        m_sessionView.Paint(h, mem, w, hgt);
    } else {
        if (m_tabBar.ActiveTab() == T_HOME) {
            m_homeView.Paint(h, mem);
        } else if (m_tabBar.ActiveTab() == T_SETTINGS) {
            m_settingsView.Paint(h, mem);
        } else if (m_tabBar.ActiveTab() == T_SESSION) {
            m_sessionView.Paint(h, mem, w, hgt);
        } else if (m_tabBar.ActiveTab() == T_CHAT) {
            int topY = Theme::S(Theme::BAR_H);
            int botY = hgt - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
            m_sessionView.Panel().Paint(mem, w, hgt, topY, botY);
        }

        m_tabBar.Paint(h, mem, w);
        m_incomingBar.Paint(mem, w, hgt);
        std::wstring sbText = (m_tabBar.ActiveTab() == T_SESSION) ? m_sessionView.StatusBarText() : L"";
        m_statusBar.Paint(mem, w, hgt, m_server.State(), sbText);
    }

    BitBlt(dc, 0, 0, w, hgt, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT MainWindow::WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_NCCALCSIZE:
        if (wp) return 0;
        break;

    case WM_NCPAINT:
        return 0;

    case WM_NCACTIVATE:
        return TRUE;

    case WM_NCHITTEST: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        RECT rc;
        GetClientRect(h, &rc);

        if (!m_isFullscreen && !Theme::IsMax(h)) {
            int b = Theme::S(Theme::RESIZE_B);
            bool L = pt.x < b, R = pt.x >= rc.right - b;
            bool T = pt.y < b, B = pt.y >= rc.bottom - b;
            if (T && L) return HTTOPLEFT;
            if (T && R) return HTTOPRIGHT;
            if (B && L) return HTBOTTOMLEFT;
            if (B && R) return HTBOTTOMRIGHT;
            if (L) return HTLEFT;
            if (R) return HTRIGHT;
            if (T) return HTTOP;
            if (B) return HTBOTTOM;
        }
        if (!m_isFullscreen && pt.y < Theme::S(Theme::BAR_H)) {
            if (m_tabBar.IsClickableAt(h, pt.x, pt.y)) return HTCLIENT;
            return HTCAPTION;
        }
        return HTCLIENT;
    }

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(h, &pt);
            if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.IsOnPanelSplitter(h, pt.x, pt.y)) {
                SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                return TRUE;
            }
            if (IsClickableAt(h, pt.x, pt.y)) {
                SetCursor(LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
            if (m_tabBar.ActiveTab() == T_CHAT || (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.Panel().IsOpen())) {
                RECT rc{};
                GetClientRect(h, &rc);
                int topY = Theme::S(Theme::BAR_H);
                int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H);
                if (m_tabBar.ActiveTab() == T_CHAT && m_incomingBar.Mode() == IncomingBarMode::ActiveHost) {
                    botY -= Theme::S(IncomingBar::BAR_HEIGHT);
                }
                if (m_tabBar.ActiveTab() == T_SESSION) {
                    topY = Theme::S(Theme::BAR_H) + Theme::S(34);
                }
                if (m_sessionView.Panel().IsTextAt(rc.right, rc.bottom, topY, botY, pt.x, pt.y)) {
                    SetCursor(LoadCursor(nullptr, IDC_IBEAM));
                    return TRUE;
                }
            }
            if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.HasVideoFrame() && m_server.IsHostMouseLocked()) {
                uint16_t nx = 0, ny = 0;
                if (m_sessionView.MapToRemote(pt.x, pt.y, nx, ny)) {
                    SetCursor(LoadCursor(nullptr, IDC_NO));
                    return TRUE;
                }
            }
        }
        break;

    case WM_MOUSEMOVE: {
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        bool dirty = false;
        if (!m_isFullscreen) {
            dirty = m_tabBar.OnMouseMove(h, mx, my);
            if (m_incomingBar.OnMouseMove(rc.right, rc.bottom, mx, my)) dirty = true;
        } else if (m_tabBar.ActiveTab() == T_SESSION) {
            if (my <= 0) { // only when the pointer is pushed right against the top edge
                if (!m_sessionView.IsFullscreenBarVisible()) {
                    m_sessionView.SetFullscreenBarVisible(true);
                    dirty = true;
                }
                m_fsBarHideAt = GetTickCount64() + 1000;
            } else if (m_sessionView.IsFullscreenBarVisible() && my <= Theme::S(36)) {
                m_fsBarHideAt = GetTickCount64() + 1000;
            } else if (m_sessionView.IsFullscreenBarVisible()) {
                CheckFullscreenBarTimeout(h);
            }
        }
        if (m_tabBar.ActiveTab() == T_HOME) {
            if (m_homeView.OnMouseMove(h, mx, my)) dirty = true;
            m_settingsView.OnMouseLeave();
            m_sessionView.OnMouseLeave();
        } else if (m_tabBar.ActiveTab() == T_SETTINGS) {
            if (m_settingsView.OnMouseMove(h, mx, my)) dirty = true;
            m_homeView.OnMouseLeave();
            m_sessionView.OnMouseLeave();
        } else if (m_tabBar.ActiveTab() == T_SESSION) {
            if (m_sessionView.OnMouseMove(h, mx, my)) dirty = true;
            m_homeView.OnMouseLeave();
            m_settingsView.OnMouseLeave();

            uint16_t nx = 0, ny = 0;
            const bool dragging = m_remoteHeld != 0 && m_sessionView.MapToRemoteClamped(mx, my, nx, ny);
            if (dragging || (!m_sessionView.IsClickableAt(h, mx, my) && m_sessionView.MapToRemote(mx, my, nx, ny))) {
                m_remoteX = nx;
                m_remoteY = ny;
                RemoteInputEvent ev{};
                ev.type = static_cast<uint8_t>(RemoteInputType::MouseMove);
                ev.x = nx;
                ev.y = ny;
                m_server.SendRemoteInput(ev);
            }
        } else {
            m_homeView.OnMouseLeave();
            m_settingsView.OnMouseLeave();
            m_sessionView.OnMouseLeave();
        }
        if (m_tabBar.ActiveTab() == T_CHAT) {
            int topY = Theme::S(Theme::BAR_H);
            int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
            if (m_sessionView.Panel().OnMouseMove(rc.right, rc.bottom, topY, botY, mx, my)) dirty = true;
        }
        if (dirty) {
            SyncChatControls(h);
            InvalidateRect(h, nullptr, FALSE);
        }

        if (!m_tracking) {
            TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
            TrackMouseEvent(&t);
            m_tracking = true;
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        m_tracking = false;
        m_tabBar.OnMouseLeave();
        m_incomingBar.OnMouseLeave();
        m_homeView.OnMouseLeave();
        m_settingsView.OnMouseLeave();
        m_sessionView.OnMouseLeave();
        InvalidateRect(h, nullptr, FALSE);
        return 0;

    case WM_LBUTTONDOWN: {
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        bool tabChanged = false;
        bool sessionClosed = false;
        if (!m_isFullscreen && m_tabBar.OnLButtonDown(h, mx, my, tabChanged, sessionClosed)) {
            if (m_privacyOverlay.IsVisible() && (tabChanged || sessionClosed || m_tabBar.ActiveTab() != T_CHAT)) {
                OpenHostChatTab(h, true);
            } else if (sessionClosed) {
                SessionState st = m_server.CurrentSessionState();
                bool needsConfirm = (st != SessionState::Idle &&
                                     st != SessionState::PeerOffline &&
                                     st != SessionState::Rejected &&
                                     st != SessionState::PeerClosed);
                const auto& str = Localization::Strings();
                if (!needsConfirm || MessageBoxW(h, str.confirmDisconnectMsg, str.confirmDisconnectTitle, MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    if (m_server.IsRecording()) {
                        std::wstring savedPath;
                        if (m_server.StopRecording(savedPath)) {
                            m_toast.Show(str.toastRecordSavedTitle, savedPath, ToastKind::Success);
                        }
                        m_sessionView.SetRecording(false);
                    }
                    SetFullscreen(h, false);
                    m_autoTriggeredUsbIds.clear();
                    m_server.DisconnectSession();
                    m_tabBar.CloseSessionTab(h);
                    m_homeView.SetVisible(m_tabBar.ActiveTab() == T_HOME);
                }
            } else if (tabChanged) {
                if (m_tabBar.ActiveTab() != T_SESSION && m_isFullscreen) {
                    SetFullscreen(h, false);
                }
                m_homeView.SetVisible(m_tabBar.ActiveTab() == T_HOME);
            }
        } else if (!m_isFullscreen && m_incomingBar.OnLButtonDown(h, rc.right, rc.bottom, mx, my)) {
            // handled by incoming bar
        } else if (m_tabBar.ActiveTab() == T_CHAT &&
                   m_sessionView.Panel().OnLButtonDown(h, rc.right, rc.bottom, Theme::S(Theme::BAR_H),
                       rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0), mx, my)) {
            SyncChatControls(h);
        } else if (m_tabBar.ActiveTab() == T_HOME) {
            m_homeView.OnLButtonDown(h, mx, my);
        } else if (m_tabBar.ActiveTab() == T_SETTINGS) {
            m_settingsView.OnLButtonDown(h, mx, my);
        } else if (m_tabBar.ActiveTab() == T_SESSION) {
            if (!m_sessionView.OnLButtonDown(h, mx, my)) {
                uint16_t nx = 0, ny = 0;
                if (m_sessionView.MapToRemote(mx, my, nx, ny)) {
                    SetFocus(h);
                    PressRemote(h, 1, nx, ny);
                }
            }
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        if (m_remoteHeld & 1) {     // the press went to the remote PC, so does the release
            uint16_t nx = m_remoteX, ny = m_remoteY;
            m_sessionView.MapToRemoteClamped(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), nx, ny);
            ReleaseRemote(h, 1, nx, ny);
            return 0;
        }
        if (GetCapture() == h) ReleaseCapture();
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        m_tabBar.OnLButtonUp(h, mx, my);

        int incAction = m_incomingBar.OnLButtonUp(rc.right, rc.bottom, mx, my);
        if (incAction == 3) {
            const auto& str = Localization::Strings();
            if (MessageBoxW(h, str.confirmDisconnectMsg, str.confirmDisconnectTitle, MB_YESNO | MB_ICONQUESTION) == IDYES) {
                m_server.DisconnectHost();
                m_incomingBar.Hide();
                m_privacyOverlay.Hide();
                SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                m_tabBar.CloseChatTab(h);
                m_sessionView.Panel().SetOpen(false);
                m_sessionView.Panel().SetFullTabMode(false);
                m_sessionView.Panel().ClearMessages();
            }
        } else if (incAction == 4) {
            OpenHostChatTab(h, m_privacyOverlay.IsVisible());
        } else if (incAction != 0) {
            std::string fromId = m_incomingBar.FromRawId();
            m_incomingBar.Hide();
            if (!fromId.empty()) {
                bool accepted = (incAction == 1);
                if (!m_server.RespondToIncoming(fromId, accepted) && accepted) {
                    const auto& str = Localization::Strings();
                    m_toast.Show(str.toastDisconnectedTitle, str.toastCancelledMsg, ToastKind::Error);
                }
            }
        }

        m_homeView.OnLButtonUp(h, mx, my);
        AppTheme prevTheme = Theme::CurrentTheme();
        Lang prevLang = Localization::CurrentLanguage();
        m_settingsView.OnLButtonUp(h, mx, my);
        if (Theme::CurrentTheme() != prevTheme) {
            m_sessionView.Panel().ApplyTheme();
        }
        if (Localization::CurrentLanguage() != prevLang) {
            m_sessionView.Panel().RefreshLogText();
        }
        if (m_tabBar.ActiveTab() == T_CHAT) {
            int topY = Theme::S(Theme::BAR_H);
            int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
            if (m_sessionView.Panel().OnLButtonUp(rc.right, rc.bottom, topY, botY, mx, my)) {
                SendCurrentChatMessage(h);
            }
        }
        if (m_tabBar.ActiveTab() == T_SESSION) {
            bool wasResizing = m_sessionView.Panel().IsResizing();
            int sessAct = m_sessionView.OnLButtonUp(h, mx, my);
            if (wasResizing) {
                SettingsStore::SaveSessionPrefs(m_sessionView.IsAudioEnabled(), m_sessionView.CurrentQuality(), m_sessionView.Panel().RawWidth());
            }
            if (sessAct == 1) {
                SessionState st = m_server.CurrentSessionState();
                bool needsConfirm = (st != SessionState::Idle &&
                                     st != SessionState::PeerOffline &&
                                     st != SessionState::Rejected &&
                                     st != SessionState::PeerClosed);
                const auto& str = Localization::Strings();
                if (!needsConfirm || MessageBoxW(h, str.confirmDisconnectMsg, str.confirmDisconnectTitle, MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    if (m_server.IsRecording()) {
                        std::wstring savedPath;
                        if (m_server.StopRecording(savedPath)) {
                            m_toast.Show(str.toastRecordSavedTitle, savedPath, ToastKind::Success);
                        }
                        m_sessionView.SetRecording(false);
                    }
                    SetFullscreen(h, false);
                    m_autoTriggeredUsbIds.clear();
                    m_server.DisconnectSession();
                    m_tabBar.CloseSessionTab(h);
                    m_homeView.SetVisible(m_tabBar.ActiveTab() == T_HOME);
                }
            } else if (sessAct == 2) {
                SetFullscreen(h, !m_isFullscreen);
            } else if (sessAct >= 10 && sessAct <= 13) {
                m_server.SetStreamQuality(sessAct - 10);
                SettingsStore::SaveSessionPrefs(m_sessionView.IsAudioEnabled(), m_sessionView.CurrentQuality(), m_sessionView.Panel().RawWidth());
            } else if (sessAct == 20) {
                SendCurrentChatMessage(h);
            } else if (sessAct == 21) {
                std::wstring usbInst;
                bool doAttach = false;
                if (m_sessionView.Panel().TakeUsbAction(usbInst, doAttach)) {
                    if (doAttach) {
                        SaveUsbHistoryId(usbInst);
                        SetUsbManualOff(usbInst, false);
                        m_server.RequestUsbAttach(usbInst);
                    } else {
                        RemoveUsbHistoryId(usbInst);
                        SetUsbManualOff(usbInst, true);
                        m_server.RequestUsbDetach(usbInst);
                    }
                }
            } else if (sessAct == 30) {
                m_server.SendPrivacyMode(m_sessionView.IsPrivacyActive());
            } else if (sessAct == 31) {
                m_server.SetRemoteAudioEnabled(m_sessionView.IsAudioEnabled());
                SettingsStore::SaveSessionPrefs(m_sessionView.IsAudioEnabled(), m_sessionView.CurrentQuality(), m_sessionView.Panel().RawWidth());
            } else if (sessAct == 32) {
                const auto& str = Localization::Strings();
                if (m_server.IsRecording()) {
                    std::wstring savedPath;
                    if (m_server.StopRecording(savedPath)) {
                        m_toast.Show(str.toastRecordSavedTitle, savedPath, ToastKind::Success);
                    }
                    m_sessionView.SetRecording(false);
                } else {
                    int vw = m_sessionView.CachedWidth();
                    int vh = m_sessionView.CachedHeight();
                    if (vw > 0 && vh > 0 && m_server.StartRecording(SettingsStore::EffectiveRecordPath(), vw, vh)) {
                        m_sessionView.SetRecording(true);
                    }
                }
            }
        }

        std::wstring targetFormatted;
        std::string targetRaw;
        if (m_homeView.TakeConnectRequest(targetFormatted, targetRaw)) {
            m_currentOutgoingId = targetRaw;
            m_sessionView.SetSession(targetFormatted, SessionState::WaitingApproval);
            m_tabBar.OpenSessionTab(h, targetFormatted);
            m_homeView.SetVisible(false);
            m_server.ConnectToPeer(targetRaw);
        }
        SyncChatControls(h);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }

    case WM_LBUTTONDBLCLK: {
        {
            const int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            RECT rc;
            GetClientRect(h, &rc);
            if (m_tabBar.ActiveTab() == T_CHAT) {
                int topY = Theme::S(Theme::BAR_H);
                int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
                if (m_sessionView.Panel().OnLButtonDblClk(h, rc.right, rc.bottom, topY, botY, mx, my)) return 0;
            } else if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.HasVideoFrame() && m_sessionView.Panel().IsOpen()) {
                int barTop = m_isFullscreen ? 0 : Theme::S(Theme::BAR_H);
                int botArea = m_isFullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
                int panelTop = (m_isFullscreen && !m_sessionView.IsFullscreenBarVisible()) ? 0 : (barTop + Theme::S(36));
                if (m_sessionView.Panel().OnLButtonDblClk(h, rc.right, rc.bottom, panelTop, botArea, mx, my)) return 0;
            }
        }
        if (m_tabBar.ActiveTab() == T_HOME &&
            m_homeView.OnLButtonDblClk(h, GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) {
            std::wstring targetFormatted;
            std::string targetRaw;
            if (m_homeView.TakeConnectRequest(targetFormatted, targetRaw)) {
                m_currentOutgoingId = targetRaw;
                m_sessionView.SetSession(targetFormatted, SessionState::WaitingApproval);
                m_tabBar.OpenSessionTab(h, targetFormatted);
                m_homeView.SetVisible(false);
                m_server.ConnectToPeer(targetRaw);
                SyncChatControls(h);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        if (m_tabBar.ActiveTab() == T_SESSION) return SendMessageW(h, WM_LBUTTONDOWN, wp, lp);
        break;
    }

    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lp) != h) ReleaseAllRemote(h);
        break;

    case ChatPanel::WM_CHAT_ENTER:
        SendCurrentChatMessage(h);
        return 0;

    case ServerClient::WM_CHAT_MESSAGE: {
        std::wstring msg;
        bool any = false;
        while (m_server.TakeIncomingChat(msg)) {
            m_sessionView.Panel().AddMessage(false, msg);
            any = true;
        }
        if (any) {
            m_sessionView.Panel().SetActiveTab(0);
            m_sessionView.Panel().SetOpen(true);
            if (m_incomingBar.Mode() == IncomingBarMode::ActiveHost) {
                OpenHostChatTab(h, m_privacyOverlay.IsVisible());
                MessageBeep(MB_ICONASTERISK);
                if (!m_privacyOverlay.IsVisible()) BringToFront(h);
            } else {
                m_sessionView.Panel().SetFullTabMode(false);
                MessageBeep(MB_ICONASTERISK);
                BringToFront(h);
                SyncChatControls(h);
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    }

    case ServerClient::WM_PRIVACY_MODE:
        if (wp == 1) {
            m_privacyOverlay.Show();
        } else {
            m_privacyOverlay.Hide();
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;

    case PrivacyOverlay::WM_PRIVACY_OPEN_CHAT:
        OpenHostChatTab(h, true);
        return 0;

    case WM_CLIPBOARDUPDATE: {
        if (GetClipboardSequenceNumber() == m_selfClipSeq.load()) return 0;
        SessionState st = m_server.CurrentSessionState();
        bool isViewerConn = (st == SessionState::ConnectedP2P || st == SessionState::ConnectedRelay);
        bool isHostConn = !m_server.HostViewerId().empty();
        if (isViewerConn || isHostConn) {
            std::vector<std::wstring> paths;
            if (ClipboardHelper::GetDropFiles(h, paths)) {
                m_server.SendClipboardFiles(paths);
            }
        }
        return 0;
    }

    case ServerClient::WM_FILE_TRANSFER: {
        const auto& str = Localization::Strings();
        if (wp == 1) {
            uint32_t tid = 0;
            std::vector<RemoteFileEntry> entries;
            if (m_server.TakeReceivedManifest(tid, entries)) {
                m_virtualClipboard.SetRemoteFiles(
                    tid, std::move(entries),
                    [this](uint32_t t, uint32_t f, uint64_t off, BYTE* dst, DWORD want, DWORD& got, bool& eof) {
                        return m_server.PullRemoteFile(t, f, off, dst, want, got, eof);
                    },
                    [this](uint32_t t) {
                        m_server.CancelRemoteTransfer(t);
                    });
            }
        } else if (wp == 2) {
            m_toast.Show(str.fileRelayLimitTitle, str.fileRelayLimitMsg, ToastKind::Error);
        }
        return 0;
    }

    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP: {
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        if (m == WM_RBUTTONUP) {
            if (m_tabBar.ActiveTab() == T_CHAT) {
                int topY = Theme::S(Theme::BAR_H);
                int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
                if (m_sessionView.Panel().OnRButtonUp(h, rc.right, rc.bottom, topY, botY, mx, my)) return 0;
            } else if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.HasVideoFrame() && m_sessionView.Panel().IsOpen()) {
                int barTop = m_isFullscreen ? 0 : Theme::S(Theme::BAR_H);
                int barH = Theme::S(36);
                int botArea = m_isFullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
                int panelTop = (m_isFullscreen && !m_sessionView.IsFullscreenBarVisible()) ? 0 : (barTop + barH);
                if (m_sessionView.Panel().OnRButtonUp(h, rc.right, rc.bottom, panelTop, botArea, mx, my)) return 0;
            }
        }
        if (m_tabBar.ActiveTab() == T_SESSION) {
            const int bit = (m == WM_RBUTTONDOWN || m == WM_RBUTTONUP || m == WM_RBUTTONDBLCLK) ? 2 : 4;
            uint16_t nx = m_remoteX, ny = m_remoteY;
            if (m == WM_RBUTTONUP || m == WM_MBUTTONUP) {
                if (m_remoteHeld & bit) {
                    m_sessionView.MapToRemoteClamped(mx, my, nx, ny);
                    ReleaseRemote(h, bit, nx, ny);
                }
            } else if (m_sessionView.MapToRemote(mx, my, nx, ny)) {
                PressRemote(h, bit, nx, ny);
            }
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        short delta = GET_WHEEL_DELTA_WPARAM(wp);
        RECT rc;
        GetClientRect(h, &rc);
        if (m_tabBar.ActiveTab() == T_HOME) {
            if (m_homeView.OnMouseWheel(h, pt.x, pt.y, delta)) {
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        if (m_tabBar.ActiveTab() == T_CHAT) {
            int topY = Theme::S(Theme::BAR_H);
            int botY = rc.bottom - Theme::S(Theme::STATUSBAR_H) - (m_incomingBar.Mode() == IncomingBarMode::ActiveHost ? Theme::S(IncomingBar::BAR_HEIGHT) : 0);
            if (m_sessionView.Panel().OnMouseWheel(rc.right, rc.bottom, topY, botY, pt.x, pt.y, delta)) {
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        if (m_tabBar.ActiveTab() == T_SESSION) {
            if (m_sessionView.HasVideoFrame() && m_sessionView.Panel().IsOpen()) {
                int barTop = m_isFullscreen ? 0 : Theme::S(Theme::BAR_H);
                int barH = Theme::S(36);
                int botArea = m_isFullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
                int panelTop = (m_isFullscreen && !m_sessionView.IsFullscreenBarVisible()) ? 0 : (barTop + barH);
                if (m_sessionView.Panel().ContainsPoint(rc.right, rc.bottom, panelTop, botArea, pt.x, pt.y)) {
                    if (m_sessionView.Panel().OnMouseWheel(rc.right, rc.bottom, panelTop, botArea, pt.x, pt.y, delta)) {
                        InvalidateRect(h, nullptr, FALSE);
                    }
                    return 0;
                }
            }
            uint16_t nx = 0, ny = 0;
            if (m_sessionView.MapToRemote(pt.x, pt.y, nx, ny)) {
                RemoteInputEvent ev{};
                ev.type = static_cast<uint8_t>(RemoteInputType::MouseWheel);
                ev.x = nx;
                ev.y = ny;
                ev.delta = delta;
                m_server.SendRemoteInput(ev);
            }
        }
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: {
        if (m == WM_KEYDOWN && wp == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (!m_sessionView.Panel().IsChatEdit(GetFocus()) &&
                (m_tabBar.ActiveTab() == T_CHAT || (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.Panel().IsOpen()))) {
                if (m_sessionView.Panel().CopySelectedMessage(h)) return 0;
            }
        }
        if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.HasVideoFrame()) {
            RemoteInputEvent ev{};
            ev.type = static_cast<uint8_t>((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) ? RemoteInputType::KeyDown : RemoteInputType::KeyUp);
            ev.vk = static_cast<uint16_t>(wp);
            m_server.SendRemoteInput(ev);
            return 0;
        }
        break;
    }

    case HomeView::WM_RENAME_COMMIT:
        m_homeView.CommitRename(h);
        return 0;

    case HomeView::WM_RENAME_CANCEL:
        m_homeView.CancelRename(h);
        return 0;

    case HomeView::WM_ENTER_CONNECT: {
        std::wstring targetFormatted;
        std::string targetRaw;
        if (m_homeView.TryGetConnectTarget(targetFormatted, targetRaw)) {
            m_currentOutgoingId = targetRaw;
            m_sessionView.SetSession(targetFormatted, SessionState::WaitingApproval);
            m_tabBar.OpenSessionTab(h, targetFormatted);
            m_homeView.SetVisible(false);
            m_server.ConnectToPeer(targetRaw);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }

    case ServerClient::WM_SERVER_STATUS:
        if (m_server.IsOnline()) {
            if (strlen(SettingsStore::Data().deviceId) != 9) {
                std::string raw = m_server.MyRawId();
                if (raw.size() == 9) SettingsStore::SaveDeviceId(raw.c_str());
            }
        }
        m_homeView.SetServerInfo(m_server.IsOnline(), m_server.MyFormattedId());
        InvalidateRect(h, nullptr, FALSE);
        return 0;

    case ServerClient::WM_SESSION_STATUS: {
        SessionState st = static_cast<SessionState>(wp);
        m_sessionView.SetState(st);
        // The host drops privacy mode when the link breaks: switch it on again after a reconnect
        if ((st == SessionState::ConnectedP2P || st == SessionState::ConnectedRelay) && m_sessionView.IsPrivacyActive()) {
            m_server.SendPrivacyMode(true);
        }
        const auto& str = Localization::Strings();
        std::wstring pName = m_server.PeerName();
        std::wstring titleWithPeer = pName.empty() ? std::wstring(str.toastConnectedTitle) : (pName + L"  •  " + str.toastConnectedTitle);
        std::wstring discTitleWithPeer = pName.empty() ? std::wstring(str.toastDisconnectedTitle) : (pName + L"  •  " + str.toastDisconnectedTitle);
        if (st == SessionState::ConnectedP2P) {
            ConnectionHistory::Record(true, m_currentOutgoingId, pName);
            std::wstring tabName = ConnectionHistory::DisplayName(true, m_currentOutgoingId);
            if (tabName.empty()) tabName = pName;
            if (!tabName.empty()) m_tabBar.SetSessionTitle(h, tabName + L" - " + ServerClient::FormatId(m_currentOutgoingId));
            m_toast.Show(titleWithPeer, str.sessionConnectedP2P, ToastKind::Success);
        } else if (st == SessionState::ConnectedRelay) {
            ConnectionHistory::Record(true, m_currentOutgoingId, pName);
            std::wstring tabName = ConnectionHistory::DisplayName(true, m_currentOutgoingId);
            if (tabName.empty()) tabName = pName;
            if (!tabName.empty()) m_tabBar.SetSessionTitle(h, tabName + L" - " + ServerClient::FormatId(m_currentOutgoingId));
            m_toast.Show(titleWithPeer, str.sessionConnectedRelay, ToastKind::Success);
        } else if (st == SessionState::Rejected) {
            SetFullscreen(h, false);
            m_toast.Show(discTitleWithPeer, str.sessionRejected, ToastKind::Error);
        } else if (st == SessionState::PeerOffline) {
            SetFullscreen(h, false);
            m_toast.Show(discTitleWithPeer, str.sessionOffline, ToastKind::Error);
        } else if (st == SessionState::Reconnecting) {
            BringToFront(h);
            m_toast.Show(str.toastReconnectingTitle, str.toastReconnectingMsg, ToastKind::Info);
        } else if (st == SessionState::PeerReconnecting) {
            BringToFront(h);
            std::wstring lostTitle = pName.empty() ? std::wstring(str.toastReconnectingTitle) : (pName + L"  •  " + str.toastReconnectingTitle);
            m_toast.Show(lostTitle, str.sessionPeerReconnecting, ToastKind::Info);
        } else if (st == SessionState::PeerClosed) {
            SetFullscreen(h, false);
            BringToFront(h);
            m_toast.Show(discTitleWithPeer, str.sessionPeerClosed, ToastKind::Error);
        }
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }

    case ServerClient::WM_INCOMING_REQUEST: {
        std::string fromRaw = m_server.TakeIncomingFromRaw();
        if (!fromRaw.empty()) {
            std::wstring pName = m_server.PeerName();
            std::wstring label = pName.empty() ? ServerClient::FormatId(fromRaw) : (pName + L" (" + ServerClient::FormatId(fromRaw) + L")");
            m_incomingBar.Show(fromRaw, label);
            if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
            SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(h);
            FlashWindow(h, TRUE);
            MessageBeep(MB_ICONASTERISK);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }

    case ServerClient::WM_HOST_EVENT: {
        const auto& str = Localization::Strings();
        std::wstring pName = m_server.PeerName();
        std::wstring connTitle = pName.empty() ? std::wstring(str.toastConnectedTitle) : (pName + L"  •  " + str.toastConnectedTitle);
        std::wstring discTitle = pName.empty() ? std::wstring(str.toastDisconnectedTitle) : (pName + L"  •  " + str.toastDisconnectedTitle);
        if (wp == 1) {
            std::string vid = m_server.HostViewerId();
            if (!vid.empty()) {
                ConnectionHistory::Record(false, vid, pName);
                std::wstring label = pName.empty() ? ServerClient::FormatId(vid) : (pName + L" (" + ServerClient::FormatId(vid) + L")");
                m_incomingBar.ShowActiveHost(vid, label);
                InvalidateRect(h, nullptr, FALSE);
            }
            m_toast.Show(connTitle, str.toastHostConnectedMsg, ToastKind::Success);
            MessageBeep(MB_ICONASTERISK);
        } else if (wp == 2) {
            m_incomingBar.Hide();
            m_privacyOverlay.Hide();
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            m_tabBar.CloseChatTab(h);
            m_sessionView.Panel().SetOpen(false);
            m_sessionView.Panel().SetFullTabMode(false);
            SyncChatControls(h);
            BringToFront(h);
            InvalidateRect(h, nullptr, FALSE);
            m_toast.Show(discTitle, str.toastCancelledMsg, ToastKind::Error);
        } else if (wp == 3) {
            m_incomingBar.Hide();
            m_privacyOverlay.Hide();
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            m_tabBar.CloseChatTab(h);
            m_sessionView.Panel().SetOpen(false);
            m_sessionView.Panel().SetFullTabMode(false);
            SyncChatControls(h);
            BringToFront(h);
            InvalidateRect(h, nullptr, FALSE);
            m_toast.Show(discTitle, str.sessionPeerReconnecting, ToastKind::Info);
        } else {
            m_incomingBar.Hide();
            m_privacyOverlay.Hide();
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            m_tabBar.CloseChatTab(h);
            m_sessionView.Panel().SetOpen(false);
            m_sessionView.Panel().SetFullTabMode(false);
            SyncChatControls(h);
            BringToFront(h);
            InvalidateRect(h, nullptr, FALSE);
            m_toast.Show(discTitle, str.sessionPeerClosed, ToastKind::Error);
        }
        return 0;
    }

    case ServerClient::WM_VIDEO_FRAME: {
        SessionState st = m_server.CurrentSessionState();
        if (st == SessionState::ConnectedP2P || st == SessionState::ConnectedRelay) {
            const auto packets = m_server.TakeFrames();
            if (!packets.empty()) {
                bool hadFrame = m_sessionView.HasVideoFrame();
                const auto applied = m_sessionView.ApplyFrames(packets);
                if (applied.needRefresh && GetTickCount64() - m_lastRefreshAsk > 1000) {
                    m_lastRefreshAsk = GetTickCount64();
                    m_server.RequestVideoRefresh();
                }
                if (applied.codecFailed) m_server.DisableH264();
                if (!applied.changed) return 0;
                RecordCanvas(66);
                CheckFullscreenBarTimeout(h);
                if (m_tabBar.ActiveTab() == T_SESSION) {
                    if (!hadFrame && m_sessionView.HasVideoFrame()) {
                        SyncChatControls(h);
                    }
                    InvalidateRect(h, nullptr, FALSE);
                }
            }
        }
        return 0;
    }

    case WM_TIMER:
        RecordCanvas(500);      // a still screen sends nothing, the video still needs frames
        if (GetTickCount64() - m_lastNameCheck > 2000) {
            m_lastNameCheck = GetTickCount64();
            auto devs = m_server.GetRemoteUsbDevices();
            // the COM port shows up a few seconds after the device is attached
            if (ApplyPortNames(devs)) {
                m_sessionView.Panel().SetUsbDevices(devs);
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        if (wp == TIMER_STATUS_ANIM) {
            if (!m_isFullscreen) {
                m_statusBar.Tick();
                RECT rc;
                GetClientRect(h, &rc);
                RECT sb = { 0, rc.bottom - Theme::S(Theme::STATUSBAR_H), rc.right, rc.bottom };
                InvalidateRect(h, &sb, FALSE);
            }
            if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.Panel().IsOpen() &&
                m_sessionView.Panel().ActiveTab() == 1 && m_sessionView.Panel().HasAnyConnectingUsb()) {
                RECT rc;
                GetClientRect(h, &rc);
                RECT pr = m_sessionView.Panel().PanelRect(rc.right, rc.bottom, Theme::S(Theme::BAR_H), rc.bottom - Theme::S(Theme::STATUSBAR_H));
                InvalidateRect(h, &pr, FALSE);
            }
            return 0;
        }
        if (wp == TIMER_FS_BAR_HIDE) {
            if (!m_isFullscreen) {
                KillTimer(h, TIMER_FS_BAR_HIDE);
            } else {
                CheckFullscreenBarTimeout(h);
            }
            return 0;
        }
        m_homeView.OnTimer(h, wp);
        return 0;

    case WM_COMMAND:
        if (m_homeView.OnCommand(h, wp, lp)) return 0;
        return 0;

    case WM_CTLCOLOREDIT:
        if (m_sessionView.Panel().IsChatEdit((HWND)lp)) {
            return m_sessionView.Panel().OnCtlColorEdit((HDC)wp);
        }
        return m_homeView.OnCtlColorEdit((HDC)wp);

    case WM_CTLCOLORSTATIC:
        if (m_sessionView.Panel().IsChatLog((HWND)lp)) {
            return m_sessionView.Panel().OnCtlColorStatic((HDC)wp);
        }
        break;

    case WM_SIZE:
        m_homeView.OnResize(h);
        SyncChatControls(h);
        InvalidateRect(h, nullptr, FALSE);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        Paint(h, dc);
        EndPaint(h, &ps);
        return 0;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mi = reinterpret_cast<MINMAXINFO*>(lp);
        HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(mon, &info)) {
            const RECT& target = m_isFullscreen ? info.rcMonitor : info.rcWork;
            mi->ptMaxPosition.x = target.left - info.rcMonitor.left;
            mi->ptMaxPosition.y = target.top - info.rcMonitor.top;
            mi->ptMaxSize.x = target.right - target.left;
            mi->ptMaxSize.y = target.bottom - target.top;
        }
        mi->ptMinTrackSize.x = Theme::S(700);
        mi->ptMinTrackSize.y = Theme::S(250);
        return 0;
    }

    case ServerClient::WM_USB_DEVICES: {
        auto devs = m_server.GetRemoteUsbDevices();
        ApplyPortNames(devs);
        m_sessionView.Panel().SetUsbDevices(devs);
        for (auto it = m_autoTriggeredUsbIds.begin(); it != m_autoTriggeredUsbIds.end(); ) {
            bool stillPresent = false;
            for (const auto& d : devs) {
                if (_wcsicmp(it->c_str(), d.instanceId.c_str()) == 0) {
                    stillPresent = true;
                    break;
                }
            }
            if (!stillPresent) it = m_autoTriggeredUsbIds.erase(it);
            else ++it;
        }
        bool autoNew = m_sessionView.Panel().IsUsbAutoConnect();
        std::vector<uint32_t> busy; // one automatic attach per VID:PID
        for (const auto& d : devs) {
            if (d.attached || d.connecting) busy.push_back((static_cast<uint32_t>(d.vid) << 16) | d.pid);
        }
        for (const auto& d : devs) {
            if (d.attached || d.connecting) continue;
            const uint32_t vp = (static_cast<uint32_t>(d.vid) << 16) | d.pid;
            bool isBusy = false;
            for (uint32_t b : busy) if (b == vp) { isBusy = true; break; }
            if (isBusy) continue;
            bool already = false;
            for (const auto& tid : m_autoTriggeredUsbIds) {
                if (_wcsicmp(tid.c_str(), d.instanceId.c_str()) == 0) { already = true; break; }
            }
            if (already) continue;
            // Disconnected by hand: leave it alone until the user connects it again
            if (IsUsbManualOff(d.vid, d.pid)) continue;
            if ((autoNew && d.newlyPlugged) || IsUsbInHistory(d.instanceId, d.vid, d.pid)) {
                m_autoTriggeredUsbIds.push_back(d.instanceId);
                busy.push_back(vp);
                m_server.RequestUsbAttach(d.instanceId);
            }
        }
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }

    case ServerClient::WM_USB_STATUS: {
        // Tell the user what happened instead of silently resetting the button
        const auto& str = Localization::Strings();
        switch (wp) {
        case 0: m_toast.Show(str.usbAttachedTitle, str.usbAttachedMsg, ToastKind::Success); break;
        case 1:
            if (lp == 1) m_toast.Show(str.usbLostTitle, str.usbLostMsg, ToastKind::Error);
            break;
        case 2: m_toast.Show(str.usbDriverMissingTitle, str.usbDriverMissingMsg, ToastKind::Error); break;
        case 3: m_toast.Show(str.usbFailedTitle, str.usbHostDriverMissingMsg, ToastKind::Error); break;
        case 5: m_toast.Show(str.usbFailedTitle, str.usbHostCaptureFailedMsg, ToastKind::Error); break;
        case 6: m_toast.Show(str.usbFailedTitle, str.usbLocalFailedMsg, ToastKind::Error); break;
        case 7: m_toast.Show(str.usbFailedTitle, str.usbTimeoutMsg, ToastKind::Error); break;
        case 4: m_toast.Show(str.usbFailedTitle, str.usbGenericFailedMsg, ToastKind::Error); break;
        default: break;
        }
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }

    case WM_DEVICECHANGE:
        if ((wp == 0x8000 /* DBT_DEVICEARRIVAL */ || wp == 0x8004 /* DBT_DEVICEREMOVECOMPLETE */) &&
            !m_server.HostViewerId().empty()) {
            m_server.RefreshHostUsbList();
        }
        return 0;

    case WM_KILLFOCUS:
        ReleaseAllRemote(h);
        if (m_tabBar.ActiveTab() == T_SESSION && m_sessionView.HasVideoFrame()) {
            static const uint16_t kMods[] = { VK_MENU, VK_CONTROL, VK_SHIFT, VK_LWIN, VK_RWIN };
            for (uint16_t vk : kMods) {
                RemoteInputEvent ev{};
                ev.type = static_cast<uint8_t>(RemoteInputType::KeyUp);
                ev.vk = vk;
                m_server.SendRemoteInput(ev);
            }
        }
        return 0;

    case WM_DESTROY:
        if (m_server.IsRecording()) {
            std::wstring savedPath;
            m_server.StopRecording(savedPath);
            m_sessionView.SetRecording(false);
        }
        RemoveClipboardFormatListener(h);
        UsbEnumerator::UnregisterHotplug(m_usbNotify);
        m_usbNotify = nullptr;
        m_virtualClipboard.Stop();
        KillTimer(h, TIMER_STATUS_ANIM);
        m_privacyOverlay.Hide();
        m_server.DisconnectSession();
        m_server.DisconnectHost();
        m_server.Stop();
        SettingsStore::SaveWindowState(h, Localization::CurrentLanguage(), Theme::CurrentTheme());
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}


