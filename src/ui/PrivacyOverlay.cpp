#include "PrivacyOverlay.h"
#include "Icons.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include "../input/RemoteInput.h"
#include <windowsx.h>
#include <cstring>
#include <cwchar>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

#ifndef OCR_NORMAL
#define OCR_NORMAL 32512
#endif

PrivacyOverlay::~PrivacyOverlay() {
    Hide();
    if (s_instance == this) s_instance = nullptr;
}

void PrivacyOverlay::Init(HINSTANCE hInst, HWND notifyHwnd) {
    m_hInst = hInst;
    m_notifyHwnd = notifyHwnd;
    s_instance = this;
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0); // restore the cursor if an earlier run died while hiding it

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"RemoteDeskPrivacyOverlay";
    RegisterClassExW(&wc);

    WNDCLASSEXW bc{};
    bc.cbSize = sizeof(bc);
    bc.lpfnWndProc = StaticBtnProc;
    bc.hInstance = hInst;
    bc.hCursor = LoadCursor(nullptr, IDC_HAND);
    bc.hbrBackground = nullptr;
    bc.lpszClassName = L"RemoteDeskPrivacyChatBtn";
    RegisterClassExW(&bc);
}

void PrivacyOverlay::HideHostCursor() {
    if (m_cursorHidden) return;
    BYTE andMask[128];
    BYTE xorMask[128];
    memset(andMask, 0xFF, sizeof(andMask));
    memset(xorMask, 0x00, sizeof(xorMask));
    HCURSOR blank = CreateCursor(m_hInst, 0, 0, 32, 32, andMask, xorMask);
    if (blank) {
        if (SetSystemCursor(blank, OCR_NORMAL)) {
            m_cursorHidden = true;
        } else {
            DestroyCursor(blank);
        }
    }
}

void PrivacyOverlay::RestoreHostCursor() {
    if (!m_cursorHidden) return;
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
    m_cursorHidden = false;
}

void CALLBACK PrivacyOverlay::WinEventProc(HWINEVENTHOOK, DWORD event, HWND,
                                           LONG idObject, LONG, DWORD, DWORD) {
    if (!s_instance || !s_instance->IsVisible()) return;
    if (event == EVENT_SYSTEM_FOREGROUND ||
        event == EVENT_SYSTEM_MENUPOPUPSTART ||
        event == EVENT_SYSTEM_DESKTOPSWITCH ||
        (event == EVENT_OBJECT_SHOW && idObject == OBJID_WINDOW)) {
        s_instance->EnforceTopmost();
    }
}

LRESULT CALLBACK PrivacyOverlay::LlKeyboardProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && s_instance && s_instance->IsVisible()) {
        auto* k = reinterpret_cast<KBDLLHOOKSTRUCT*>(lp);
        // Allow remote technician's injected SendInput keystrokes
        if (k->flags & LLKHF_INJECTED) {
            return CallNextHookEx(nullptr, code, wp, lp);
        }
        // Allow typing inside the open Chat window (block Win/Alt+Tab shortcuts)
        HWND fg = GetForegroundWindow();
        if (s_instance->m_chatTopHwnd && fg == s_instance->m_chatTopHwnd &&
            IsWindowVisible(s_instance->m_chatTopHwnd) && !IsIconic(s_instance->m_chatTopHwnd)) {
            // Win, Start menu (Ctrl+Esc), Task Manager (Ctrl+Shift+Esc), Alt+Tab/Esc/F4/Space,
            // menu key and the browser / launcher keys all lead out of the chat.
            // (Not every Alt combination: AltGr is needed for characters such as @.)
            const DWORD vk = k->vkCode;
            const bool alt = (k->flags & LLKHF_ALTDOWN) != 0;
            const bool leaves = vk == VK_LWIN || vk == VK_RWIN || vk == VK_ESCAPE || vk == VK_APPS ||
                                (alt && (vk == VK_TAB || vk == VK_F4 || vk == VK_SPACE)) ||
                                (vk >= VK_BROWSER_BACK && vk <= VK_LAUNCH_APP2);
            if (!leaves) {
                return CallNextHookEx(nullptr, code, wp, lp);
            }
        } else if ((wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN) &&
                   (k->vkCode == VK_RETURN || k->vkCode == VK_SPACE) &&
                   s_instance->m_notifyHwnd && IsWindow(s_instance->m_notifyHwnd)) {
            PostMessageW(s_instance->m_notifyHwnd, WM_PRIVACY_OPEN_CHAT, 0, 0);
            return 1;
        }
        return 1; // Swallow local physical keystrokes
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK PrivacyOverlay::LlMouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && s_instance && s_instance->IsVisible()) {
        auto* m = reinterpret_cast<MSLLHOOKSTRUCT*>(lp);
        // Allow remote technician's injected SendInput mouse events
        if (m->flags & LLMHF_INJECTED) {
            if (!s_instance->m_cursorHidden && s_instance->m_hwnd) {
                PostMessageW(s_instance->m_hwnd, WM_APP + 1, 0, 0);
            }
            return CallNextHookEx(nullptr, code, wp, lp);
        }
        // Let Host move the physical cursor to reach the Chat button, and show cursor while Host moves it
        if (wp == WM_MOUSEMOVE) {
            if (s_instance->m_cursorHidden && s_instance->m_hwnd) {
                PostMessageW(s_instance->m_hwnd, WM_APP + 1, 1, 0);
            }
            return CallNextHookEx(nullptr, code, wp, lp);
        }
        // Allow clicking the Chat button or interacting with the open Chat window
        RECT br{};
        if (s_instance->m_btnHwnd && IsWindowVisible(s_instance->m_btnHwnd) &&
            GetWindowRect(s_instance->m_btnHwnd, &br) && PtInRect(&br, m->pt)) {
            return CallNextHookEx(nullptr, code, wp, lp);
        }
        if (s_instance->m_chatTopHwnd && IsWindowVisible(s_instance->m_chatTopHwnd) &&
            !IsIconic(s_instance->m_chatTopHwnd)) {
            RECT cr{};
            if (GetWindowRect(s_instance->m_chatTopHwnd, &cr) && PtInRect(&cr, m->pt)) {
                return CallNextHookEx(nullptr, code, wp, lp);
            }
        }
        return 1; // Swallow local physical mouse events
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

void PrivacyOverlay::EnforceTopmost() {
    if (!m_hwnd || !IsWindowVisible(m_hwnd)) return;

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) {
        vx = 0; vy = 0;
        vw = GetSystemMetrics(SM_CXSCREEN);
        vh = GetSystemMetrics(SM_CYSCREEN);
    }

    RECT mr{};
    GetWindowRect(m_hwnd, &mr);
    bool rectOk = (mr.left == vx && mr.top == vy && (mr.right - mr.left) == vw && (mr.bottom - mr.top) == vh);
    bool hasBtn = (m_btnHwnd && IsWindowVisible(m_btnHwnd));
    bool hasChat = (m_chatTopHwnd && IsWindow(m_chatTopHwnd) && IsWindowVisible(m_chatTopHwnd) && !IsIconic(m_chatTopHwnd));
    HWND chat = hasChat ? m_chatTopHwnd : nullptr;

    // What is really on screen, top down. Hidden windows and our own menus / tooltips do not count,
    // a foreign window such as a context menu above us does.
    auto skipIrrelevant = [&](HWND w) {
        const DWORD self = GetCurrentProcessId();
        for (; w; w = GetWindow(w, GW_HWNDNEXT)) {
            if (w == chat || w == m_btnHwnd || w == m_hwnd) break;
            RECT r{};
            if (!IsWindowVisible(w) || !GetWindowRect(w, &r) || IsRectEmpty(&r)) continue;
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid != self) break;
        }
        return w;
    };
    HWND w = skipIrrelevant(GetTopWindow(nullptr));
    bool orderOk = true;
    const HWND expected[] = { chat, hasBtn ? m_btnHwnd : nullptr, m_hwnd };
    for (HWND e : expected) {
        if (!e) continue;
        if (w != e) { orderOk = false; break; }
        w = skipIrrelevant(GetWindow(w, GW_HWNDNEXT));
    }
    if (orderOk && rectOk) return;

    constexpr UINT kKeep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOSENDCHANGING;
    if (hasChat) {
        SetWindowPos(chat, HWND_TOPMOST, 0, 0, 0, 0, kKeep);
        PlaceBelow(chat);
        if (!rectOk) {
            SetWindowPos(m_hwnd, hasBtn ? m_btnHwnd : chat, vx, vy, vw, vh, SWP_NOACTIVATE | SWP_NOSENDCHANGING);
        }
        return;
    }
    // Raising the owner brings the owned button along, above it
    SetWindowPos(m_hwnd, HWND_TOPMOST, vx, vy, vw, vh, SWP_NOACTIVATE | SWP_NOSENDCHANGING);
}

void PrivacyOverlay::SetChatWindow(HWND chatHwnd) {
    m_chatTopHwnd = chatHwnd;
    if (IsVisible()) EnforceTopmost();
}

void PrivacyOverlay::Show() {
    if (!m_hInst) return;
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) {
        vx = 0; vy = 0;
        vw = GetSystemMetrics(SM_CXSCREEN);
        vh = GetSystemMetrics(SM_CYSCREEN);
    }

    if (!m_hwnd) {
        m_hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
            L"RemoteDeskPrivacyOverlay", L"",
            WS_POPUP,
            vx, vy, vw, vh,
            nullptr, nullptr, m_hInst, this);
        if (!m_hwnd) return;
        SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);
        SetWindowDisplayAffinity(m_hwnd, WDA_EXCLUDEFROMCAPTURE);
    } else {
        SetWindowPos(m_hwnd, HWND_TOPMOST, vx, vy, vw, vh, SWP_NOACTIVATE);
    }

    RECT cb = ChatBtnRect(vw, vh);
    int bx = vx + cb.left;
    int by = vy + cb.top;
    int bw = cb.right - cb.left;
    int bh = cb.bottom - cb.top;

    if (!m_btnHwnd) {
        m_btnHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
            L"RemoteDeskPrivacyChatBtn", L"",
            WS_POPUP,
            bx, by, bw, bh,
            m_hwnd, nullptr, m_hInst, this);
        if (m_btnHwnd) {
            SetLayeredWindowAttributes(m_btnHwnd, 0, 255, LWA_ALPHA);
            SetWindowDisplayAffinity(m_btnHwnd, WDA_EXCLUDEFROMCAPTURE);
        }
    } else {
        SetWindowPos(m_btnHwnd, HWND_TOPMOST, bx, by, bw, bh, SWP_NOACTIVATE);
    }

    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    if (m_btnHwnd) {
        ShowWindow(m_btnHwnd, SW_SHOWNOACTIVATE);
        InvalidateRect(m_btnHwnd, nullptr, FALSE);
    }
    HideHostCursor();

    if (!m_winEventHook) {
        m_winEventHook = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_SHOW,
            nullptr, WinEventProc, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (!m_kbHook) {
        m_kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, LlKeyboardProc, m_hInst, 0);
    }
    if (!m_mouseHook) {
        m_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LlMouseProc, m_hInst, 0);
    }
    SetTimer(m_hwnd, 1, 50, nullptr);
    EnforceTopmost();
}

void PrivacyOverlay::Hide() {
    RestoreHostCursor();
    RemoteInput::ReleaseAllModifiers();
    m_chatTopHwnd = nullptr;
    if (m_kbHook) {
        UnhookWindowsHookEx(m_kbHook);
        m_kbHook = nullptr;
    }
    if (m_mouseHook) {
        UnhookWindowsHookEx(m_mouseHook);
        m_mouseHook = nullptr;
    }
    if (m_winEventHook) {
        UnhookWinEvent(m_winEventHook);
        m_winEventHook = nullptr;
    }
    if (m_hwnd) {
        KillTimer(m_hwnd, 1);
    }
    if (m_btnHwnd && IsWindowVisible(m_btnHwnd)) {
        ShowWindow(m_btnHwnd, SW_HIDE);
    }
    if (m_hwnd && IsWindowVisible(m_hwnd)) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_hoverChat = false;
    m_downChat = false;
}

bool PrivacyOverlay::IsVisible() const {
    return m_hwnd && IsWindowVisible(m_hwnd);
}

void PrivacyOverlay::PlaceBelow(HWND topHwnd) {
    if (!topHwnd || !IsWindow(topHwnd)) return;
    if (m_btnHwnd && IsWindowVisible(m_btnHwnd)) {
        SetWindowPos(m_btnHwnd, topHwnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (m_hwnd && IsWindowVisible(m_hwnd)) {
        HWND after = (m_btnHwnd && IsWindowVisible(m_btnHwnd)) ? m_btnHwnd : topHwnd;
        SetWindowPos(m_hwnd, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

RECT PrivacyOverlay::CardRect(int width, int height) const {
    int cw = Theme::S(480);
    int ch = Theme::S(250);
    int left = (width - cw) / 2;
    int top = (height - ch) / 2;
    return RECT{ left, top, left + cw, top + ch };
}

RECT PrivacyOverlay::ChatBtnRect(int width, int height) const {
    RECT c = CardRect(width, height);
    int bw = Theme::S(170);
    int bh = Theme::S(40);
    int cx = (c.left + c.right) / 2;
    int bot = c.bottom - Theme::S(26);
    return RECT{ cx - bw / 2, bot - bh, cx + bw / 2, bot };
}

void PrivacyOverlay::Paint(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    int w = rc.right, hgt = rc.bottom;

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, hgt);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();

    Theme::FillRectColor(mem, rc, RGB(14, 17, 23));

    RECT card = CardRect(w, hgt);
    HBRUSH cBr = CreateSolidBrush(col.card);
    HPEN cPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB = SelectObject(mem, cBr);
    HGDIOBJ oP = SelectObject(mem, cPen);
    RoundRect(mem, card.left, card.top, card.right + 1, card.bottom + 1, Theme::S(12), Theme::S(12));
    SelectObject(mem, oB); SelectObject(mem, oP);
    DeleteObject(cBr); DeleteObject(cPen);

    // Shield badge
    int badgeR = Theme::S(22);
    int bcx = (card.left + card.right) / 2;
    int bcy = card.top + Theme::S(44);
    HBRUSH bBr = CreateSolidBrush(col.input);
    HPEN bPen = CreatePen(PS_SOLID, 1, col.accentHover);
    HGDIOBJ oBB = SelectObject(mem, bBr);
    HGDIOBJ oBP = SelectObject(mem, bPen);
    Ellipse(mem, bcx - badgeR, bcy - badgeR, bcx + badgeR + 1, bcy + badgeR + 1);
    SelectObject(mem, oBB); SelectObject(mem, oBP);
    DeleteObject(bBr); DeleteObject(bPen);
    Icons::DrawPrivacy(mem, bcx, bcy, Theme::S(10), col.accentHover);

    // Title
    HFONT tf = CreateFontW(-Theme::S(18), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT tr = { card.left + Theme::S(24), card.top + Theme::S(76), card.right - Theme::S(24), card.top + Theme::S(106) };
    DrawTextW(mem, str.privacyTitle, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    SelectObject(mem, oTF);
    DeleteObject(tf);

    // Subtitle
    HFONT mf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oMF = SelectObject(mem, mf);
    SetTextColor(mem, col.mute);
    RECT mr = { card.left + Theme::S(28), card.top + Theme::S(112), card.right - Theme::S(28), card.top + Theme::S(170) };
    DrawTextW(mem, str.privacyMsg, -1, &mr, DT_WORDBREAK | DT_CENTER);
    SelectObject(mem, oMF);
    DeleteObject(mf);

    BitBlt(dc, 0, 0, w, hgt, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void PrivacyOverlay::PaintButton(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    int w = rc.right, hgt = rc.bottom;

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, hgt);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    Theme::FillRectColor(mem, rc, col.card);

    RECT cb = rc;
    bool down = m_downChat && m_hoverChat;
    if (down) OffsetRect(&cb, 0, Theme::S(1));
    COLORREF cBg = down ? col.accentDown : (m_hoverChat ? col.accentHover : col.accent);
    HBRUSH btnBr = CreateSolidBrush(cBg);
    HPEN np = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oBtnB = SelectObject(mem, btnBr);
    HGDIOBJ oBtnP = SelectObject(mem, np);
    RoundRect(mem, cb.left, cb.top, cb.right + 1, cb.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, oBtnB); SelectObject(mem, oBtnP);
    DeleteObject(btnBr);

    HFONT bf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oBF = SelectObject(mem, bf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));
    SIZE ssz{};
    GetTextExtentPoint32W(mem, str.chatTitle, static_cast<int>(wcslen(str.chatTitle)), &ssz);
    int iconR = Theme::S(7);
    int iconW = iconR * 2;
    int gap = Theme::S(8);
    int totalW = iconW + gap + ssz.cx;
    int startX = cb.left + ((cb.right - cb.left) - totalW) / 2;
    int cy = (cb.top + cb.bottom) / 2;
    Icons::DrawChat(mem, startX + iconR, cy, iconR, RGB(255, 255, 255));
    RECT btr = { startX + iconW + gap, cb.top, cb.right - Theme::S(8), cb.bottom };
    DrawTextW(mem, str.chatTitle, -1, &btr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oBF);
    DeleteObject(bf);

    BitBlt(dc, 0, 0, w, hgt, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK PrivacyOverlay::StaticWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    PrivacyOverlay* self = nullptr;
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<PrivacyOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<PrivacyOverlay*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    }
    if (self) return self->WndProc(h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

LRESULT CALLBACK PrivacyOverlay::StaticBtnProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    PrivacyOverlay* self = nullptr;
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<PrivacyOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<PrivacyOverlay*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    }
    if (self) return self->BtnProc(h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

LRESULT PrivacyOverlay::WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_TIMER:
        if (wp == 1) EnforceTopmost();
        else if (wp == 2) {
            KillTimer(h, 2);
            if (!m_chatTopHwnd || GetForegroundWindow() != m_chatTopHwnd) {
                HideHostCursor();
            }
        }
        return 0;

    case WM_APP + 1:
        if (wp == 1) {
            RestoreHostCursor();
            SetTimer(h, 2, 3000, nullptr);
        } else {
            KillTimer(h, 2);
            if (!m_chatTopHwnd || GetForegroundWindow() != m_chatTopHwnd) {
                HideHostCursor();
            }
        }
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
    }
    return DefWindowProcW(h, m, wp, lp);
}

LRESULT PrivacyOverlay::BtnProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_MOUSEMOVE:
        if (!m_hoverChat) {
            m_hoverChat = true;
            InvalidateRect(h, nullptr, FALSE);
        }
        if (!m_tracking) {
            TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
            TrackMouseEvent(&t);
            m_tracking = true;
        }
        return 0;

    case WM_MOUSELEAVE:
        m_tracking = false;
        if (m_hoverChat) {
            m_hoverChat = false;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN:
        m_downChat = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return 0;

    case WM_LBUTTONUP: {
        if (GetCapture() == h) ReleaseCapture();
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        POINT pt = { mx, my };
        bool clicked = m_downChat && (PtInRect(&rc, pt) != 0);
        m_downChat = false;
        InvalidateRect(h, nullptr, FALSE);
        if (clicked && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
            PostMessageW(m_notifyHwnd, WM_PRIVACY_OPEN_CHAT, 0, 0);
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        PaintButton(h, dc);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, wp, lp);
}
