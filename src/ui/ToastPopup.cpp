#include "ToastPopup.h"
#include "Icons.h"
#include "../core/Theme.h"

ToastPopup::~ToastPopup() {
    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void ToastPopup::Init(HINSTANCE hInst) {
    if (m_hwnd) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_HAND);
    wc.lpszClassName = L"RemoteDeskToastWindow";
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName, L"",
        WS_POPUP,
        0, 0, Theme::S(336), Theme::S(76),
        nullptr, nullptr, hInst, this);
}

void ToastPopup::Show(const std::wstring& title, const std::wstring& message, ToastKind kind) {
    if (!m_hwnd) return;
    m_title = title;
    m_message = message;
    m_kind = kind;

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = Theme::S(336);
    int h = Theme::S(76);
    int x = wa.right - w - Theme::S(18);
    int y = wa.bottom - h - Theme::S(18);

    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    SetTimer(m_hwnd, TIMER_HIDE, 8000, nullptr);
}

void ToastPopup::Hide() {
    if (m_hwnd && IsWindow(m_hwnd)) {
        KillTimer(m_hwnd, TIMER_HIDE);
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

LRESULT CALLBACK ToastPopup::StaticWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    ToastPopup* self = nullptr;
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<ToastPopup*>(cs->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ToastPopup*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    }
    if (self) return self->WndProc(h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

LRESULT ToastPopup::WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        Paint(h, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        Hide();
        return 0;
    case WM_TIMER:
        if (wp == TIMER_HIDE) {
            Hide();
            return 0;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

void ToastPopup::Paint(HWND h, HDC dc) const {
    RECT rc;
    GetClientRect(h, &rc);
    int w = rc.right, hgt = rc.bottom;

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, hgt);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    const auto& col = Theme::Colors();
    Theme::FillRectColor(mem, rc, col.card);

    // Outer border
    HPEN borderPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oldPen = SelectObject(mem, borderPen);
    HGDIOBJ oldBr = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Rectangle(mem, 0, 0, w, hgt);
    SelectObject(mem, oldBr);
    SelectObject(mem, oldPen);
    DeleteObject(borderPen);

    // Left colored accent bar
    COLORREF accent = (m_kind == ToastKind::Success) ? col.greenHover
        : (m_kind == ToastKind::Error ? RGB(239, 68, 68) : col.accentHover);
    RECT bar = { 0, 0, Theme::S(4), hgt };
    Theme::FillRectColor(mem, bar, accent);

    // Circular icon badge
    int badgeSz = Theme::S(34);
    int bx = Theme::S(18);
    int by = (hgt - badgeSz) / 2;
    HBRUSH badgeBr = CreateSolidBrush(accent);
    HPEN np = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ ob = SelectObject(mem, badgeBr);
    HGDIOBJ op = SelectObject(mem, np);
    Ellipse(mem, bx, by, bx + badgeSz + 1, by + badgeSz + 1);
    SelectObject(mem, ob);
    SelectObject(mem, op);
    DeleteObject(badgeBr);

    int icx = bx + badgeSz / 2;
    int icy = by + badgeSz / 2;
    COLORREF white = RGB(255, 255, 255);
    if (m_kind == ToastKind::Success) {
        Icons::DrawCheck(mem, icx, icy, Theme::S(7), white);
    } else if (m_kind == ToastKind::Error) {
        HPEN xp = CreatePen(PS_SOLID, Theme::S(2) < 2 ? 2 : Theme::S(2), white);
        HGDIOBJ ox = SelectObject(mem, xp);
        int d = Theme::S(5);
        MoveToEx(mem, icx - d, icy - d, nullptr); LineTo(mem, icx + d + 1, icy + d + 1);
        MoveToEx(mem, icx + d, icy - d, nullptr); LineTo(mem, icx - d - 1, icy + d + 1);
        SelectObject(mem, ox);
        DeleteObject(xp);
    } else {
        Icons::DrawInfo(mem, icx, icy, Theme::S(8), white);
    }

    // Text area
    int textLeft = bx + badgeSz + Theme::S(14);
    SetBkMode(mem, TRANSPARENT);
    HFONT tf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetTextColor(mem, col.text);
    RECT tr = { textLeft, Theme::S(14), w - Theme::S(14), Theme::S(36) };
    DrawTextW(mem, m_title.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    SelectObject(mem, oTF);
    DeleteObject(tf);

    HFONT mf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oMF = SelectObject(mem, mf);
    SetTextColor(mem, col.mute);
    RECT mr = { textLeft, Theme::S(38), w - Theme::S(14), hgt - Theme::S(12) };
    DrawTextW(mem, m_message.c_str(), -1, &mr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    SelectObject(mem, oMF);
    DeleteObject(mf);

    BitBlt(dc, 0, 0, w, hgt, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}
