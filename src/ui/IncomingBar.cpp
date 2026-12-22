#include "IncomingBar.h"
#include "Icons.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include <cwchar>

void IncomingBar::Show(const std::string& fromRawId, const std::wstring& fromFormattedId) {
    m_fromRawId = fromRawId;
    m_fromFormattedId = fromFormattedId;
    m_mode = fromRawId.empty() ? IncomingBarMode::Hidden : IncomingBarMode::ApprovalPrompt;
    m_hoverBtn = 0;
    m_downBtn = 0;
}

void IncomingBar::ShowActiveHost(const std::string& fromRawId, const std::wstring& fromFormattedId) {
    m_fromRawId = fromRawId;
    m_fromFormattedId = fromFormattedId;
    m_mode = fromRawId.empty() ? IncomingBarMode::Hidden : IncomingBarMode::ActiveHost;
    m_hoverBtn = 0;
    m_downBtn = 0;
}

void IncomingBar::Hide() {
    m_mode = IncomingBarMode::Hidden;
    m_fromRawId.clear();
    m_fromFormattedId.clear();
    m_hoverBtn = 0;
    m_downBtn = 0;
}

RECT IncomingBar::BarRect(int width, int height) const {
    int sbTop = height - Theme::S(Theme::STATUSBAR_H);
    int barH = Theme::S(BAR_HEIGHT);
    return RECT{ 0, sbTop - barH, width, sbTop };
}

RECT IncomingBar::RejectBtnRect(int width, int height) const {
    RECT br = BarRect(width, height);
    int btnW = Theme::S(96);
    int btnH = Theme::S(30);
    int cy = (br.top + br.bottom) / 2;
    int right = width - Theme::S(14);
    return RECT{ right - btnW, cy - btnH / 2, right, cy + btnH / 2 };
}

RECT IncomingBar::AcceptBtnRect(int width, int height) const {
    RECT rj = RejectBtnRect(width, height);
    int btnW = Theme::S(96);
    int gap = Theme::S(10);
    return RECT{ rj.left - gap - btnW, rj.top, rj.left - gap, rj.bottom };
}

RECT IncomingBar::HostDisconnectBtnRect(int width, int height) const {
    RECT br = BarRect(width, height);
    int sz = Theme::S(30);
    int cy = (br.top + br.bottom) / 2;
    int right = width - Theme::S(14);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT IncomingBar::HostChatBtnRect(int width, int height) const {
    RECT disc = HostDisconnectBtnRect(width, height);
    int btnW = Theme::S(96);
    int gap = Theme::S(10);
    return RECT{ disc.left - gap - btnW, disc.top, disc.left - gap, disc.bottom };
}

void IncomingBar::Paint(HDC mem, int width, int height) const {
    if (m_mode == IncomingBarMode::Hidden) return;

    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    RECT br = BarRect(width, height);

    Theme::FillRectColor(mem, br, col.card);
    Theme::FillRectColor(mem, RECT{ 0, br.top, width, br.top + 1 }, col.cardLine);

    int cy = (br.top + br.bottom) / 2;
    COLORREF iconCol = (m_mode == IncomingBarMode::ActiveHost) ? col.greenHover : col.accentHover;
    Icons::DrawRemote(mem, Theme::S(24), cy, Theme::S(8), iconCol);

    HFONT tf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);

    if (m_mode == IncomingBarMode::ActiveHost) {
        RECT chatR = HostChatBtnRect(width, height);
        std::wstring msg = m_fromFormattedId + L"  " + str.hostConnectedBanner;
        RECT tr = { Theme::S(42), br.top, chatR.left - Theme::S(12), br.bottom };
        DrawTextW(mem, msg.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        SelectObject(mem, oTF);
        DeleteObject(tf);

        // Chat button (left of red power button)
        {
            RECT r = chatR;
            bool down = (m_downBtn == 4 && m_hoverBtn == 4);
            if (down) OffsetRect(&r, 0, Theme::S(1));
            COLORREF bg = down ? col.bar : (m_hoverBtn == 4 ? col.hover : col.input);
            HBRUSH b = CreateSolidBrush(bg);
            HPEN bp = CreatePen(PS_SOLID, 1, col.cardLine);
            HGDIOBJ ob = SelectObject(mem, b);
            HGDIOBJ op = SelectObject(mem, bp);
            RoundRect(mem, r.left, r.top, r.right + 1, r.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(b); DeleteObject(bp);

            HFONT bf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HGDIOBJ oBF = SelectObject(mem, bf);
            SIZE sz{};
            GetTextExtentPoint32W(mem, str.chatTitle, (int)wcslen(str.chatTitle), &sz);
            int iconSz = Theme::S(14), gap = Theme::S(6);
            int sx = r.left + ((r.right - r.left) - (iconSz + gap + sz.cx)) / 2;
            int bcy = (r.top + r.bottom) / 2;
            Icons::DrawChat(mem, sx + iconSz / 2, bcy, Theme::S(6), col.accentHover);
            SetTextColor(mem, col.text);
            RECT lr = { sx + iconSz + gap, r.top, r.right, r.bottom };
            DrawTextW(mem, str.chatTitle, -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
            SelectObject(mem, oBF);
            DeleteObject(bf);
        }

        // Red power (on/off) button
        RECT r = HostDisconnectBtnRect(width, height);
        bool down = (m_downBtn == 3 && m_hoverBtn == 3);
        if (down) OffsetRect(&r, 0, Theme::S(1));
        COLORREF bg = down ? RGB(175, 22, 36) : (m_hoverBtn == 3 ? RGB(232, 40, 56) : RGB(200, 35, 51));
        HBRUSH b = CreateSolidBrush(bg);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ ob = SelectObject(mem, b);
        HGDIOBJ op = SelectObject(mem, np);
        RoundRect(mem, r.left, r.top, r.right + 1, r.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(b);

        Icons::DrawPower(mem, (r.left + r.right) / 2, (r.top + r.bottom) / 2, Theme::S(6), RGB(255, 255, 255));
        return;
    }

    std::wstring msg = m_fromFormattedId + L"  " + str.incomingReqMsg;
    RECT acc = AcceptBtnRect(width, height);
    RECT tr = { Theme::S(42), br.top, acc.left - Theme::S(12), br.bottom };
    DrawTextW(mem, msg.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    SelectObject(mem, oTF);
    DeleteObject(tf);

    HFONT bf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oBF = SelectObject(mem, bf);
    SetTextColor(mem, RGB(255, 255, 255));

    // Accept button (green + check icon)
    {
        RECT r = acc;
        bool down = (m_downBtn == 1 && m_hoverBtn == 1);
        if (down) OffsetRect(&r, 0, Theme::S(1));
        COLORREF bg = down ? col.greenDown : (m_hoverBtn == 1 ? col.greenHover : col.green);
        HBRUSH b = CreateSolidBrush(bg);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ ob = SelectObject(mem, b);
        HGDIOBJ op = SelectObject(mem, np);
        RoundRect(mem, r.left, r.top, r.right + 1, r.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(b);

        SIZE sz{};
        GetTextExtentPoint32W(mem, str.btnYes, (int)wcslen(str.btnYes), &sz);
        int iconSz = Theme::S(11), gap = Theme::S(6);
        int sx = r.left + ((r.right - r.left) - (iconSz + gap + sz.cx)) / 2;
        int bcy = (r.top + r.bottom) / 2;
        Icons::DrawCheck(mem, sx + iconSz / 2, bcy, Theme::S(5), RGB(255, 255, 255));
        RECT lr = { sx + iconSz + gap, r.top, r.right, r.bottom };
        DrawTextW(mem, str.btnYes, -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    }

    // Reject button (red + X icon)
    {
        RECT r = RejectBtnRect(width, height);
        bool down = (m_downBtn == 2 && m_hoverBtn == 2);
        if (down) OffsetRect(&r, 0, Theme::S(1));
        COLORREF bg = down ? RGB(175, 22, 36) : (m_hoverBtn == 2 ? RGB(232, 40, 56) : RGB(200, 35, 51));
        HBRUSH b = CreateSolidBrush(bg);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ ob = SelectObject(mem, b);
        HGDIOBJ op = SelectObject(mem, np);
        RoundRect(mem, r.left, r.top, r.right + 1, r.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(b);

        SIZE sz{};
        GetTextExtentPoint32W(mem, str.btnNo, (int)wcslen(str.btnNo), &sz);
        int iconSz = Theme::S(10), gap = Theme::S(6);
        int sx = r.left + ((r.right - r.left) - (iconSz + gap + sz.cx)) / 2;
        int bcy = (r.top + r.bottom) / 2;
        int icx = sx + iconSz / 2, d = Theme::S(4);
        HPEN xp = CreatePen(PS_SOLID, Theme::S(2) < 2 ? 2 : Theme::S(2), RGB(255, 255, 255));
        HGDIOBJ ox = SelectObject(mem, xp);
        MoveToEx(mem, icx - d, bcy - d, nullptr); LineTo(mem, icx + d + 1, bcy + d + 1);
        MoveToEx(mem, icx + d, bcy - d, nullptr); LineTo(mem, icx - d - 1, bcy + d + 1);
        SelectObject(mem, ox);
        DeleteObject(xp);

        RECT lr = { sx + iconSz + gap, r.top, r.right, r.bottom };
        DrawTextW(mem, str.btnNo, -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    }

    SelectObject(mem, oBF);
    DeleteObject(bf);
}

bool IncomingBar::IsClickableAt(int width, int height, int x, int y) const {
    if (m_mode == IncomingBarMode::Hidden) return false;
    POINT p = { x, y };
    if (m_mode == IncomingBarMode::ActiveHost) {
        return InRect(HostDisconnectBtnRect(width, height), p) ||
               InRect(HostChatBtnRect(width, height), p);
    }
    return InRect(AcceptBtnRect(width, height), p) || InRect(RejectBtnRect(width, height), p);
}

bool IncomingBar::OnMouseMove(int width, int height, int x, int y) {
    if (m_mode == IncomingBarMode::Hidden) return false;
    POINT p = { x, y };
    int hov = 0;
    if (m_mode == IncomingBarMode::ActiveHost) {
        if (InRect(HostDisconnectBtnRect(width, height), p)) hov = 3;
        else if (InRect(HostChatBtnRect(width, height), p)) hov = 4;
    } else {
        if (InRect(AcceptBtnRect(width, height), p)) hov = 1;
        else if (InRect(RejectBtnRect(width, height), p)) hov = 2;
    }
    if (hov != m_hoverBtn) {
        m_hoverBtn = hov;
        return true;
    }
    return false;
}

void IncomingBar::OnMouseLeave() {
    m_hoverBtn = 0;
}

bool IncomingBar::OnLButtonDown(HWND h, int width, int height, int x, int y) {
    if (m_mode == IncomingBarMode::Hidden) return false;
    POINT p = { x, y };
    if (m_mode == IncomingBarMode::ActiveHost) {
        if (InRect(HostDisconnectBtnRect(width, height), p)) {
            m_downBtn = 3;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
        if (InRect(HostChatBtnRect(width, height), p)) {
            m_downBtn = 4;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
        return false;
    }
    if (InRect(AcceptBtnRect(width, height), p)) {
        m_downBtn = 1;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (InRect(RejectBtnRect(width, height), p)) {
        m_downBtn = 2;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    return false;
}

int IncomingBar::OnLButtonUp(int width, int height, int x, int y) {
    if (m_mode == IncomingBarMode::Hidden) {
        m_downBtn = 0;
        return 0;
    }
    POINT p = { x, y };
    int res = 0;
    if (m_mode == IncomingBarMode::ActiveHost) {
        if (m_downBtn == 3 && InRect(HostDisconnectBtnRect(width, height), p)) res = 3;
        else if (m_downBtn == 4 && InRect(HostChatBtnRect(width, height), p)) res = 4;
    } else {
        if (m_downBtn == 1 && InRect(AcceptBtnRect(width, height), p)) res = 1;
        else if (m_downBtn == 2 && InRect(RejectBtnRect(width, height), p)) res = 2;
    }
    m_downBtn = 0;
    return res;
}
