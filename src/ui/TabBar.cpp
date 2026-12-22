#include "TabBar.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include <initializer_list>

RECT TabBar::BtnRect(HWND h, WinBtn b) const {
    RECT rc;
    GetClientRect(h, &rc);
    int w = Theme::S(Theme::BTN_W);
    int idx = (b == WinBtn::Close) ? 0 : (b == WinBtn::Max) ? 1 : 2;
    return RECT{ rc.right - w * (idx + 1), 0, rc.right - w * idx, Theme::S(Theme::BAR_H) };
}

WinBtn TabBar::HitButton(HWND h, int x, int y) const {
    POINT p = { x, y };
    for (WinBtn b : { WinBtn::Min, WinBtn::Max, WinBtn::Close }) {
        RECT r = BtnRect(h, b);
        if (PtInRect(&r, p)) return b;
    }
    return WinBtn::None;
}

int TabBar::TabIndexOf(int id) const {
    for (int i = 0; i < m_tabCount; ++i) {
        if (m_tabs[i] == id) return i;
    }
    return -1;
}

int TabBar::TotalTabsWidth() const {
    int total = 0;
    for (int i = 0; i < m_tabCount; ++i) {
        int id = m_tabs[i];
        int w = (id == T_SESSION || id == T_CHAT) ? Theme::S(240) : Theme::S(Theme::TAB_W);
        total += w;
        if (i + 1 < m_tabCount) total += Theme::S(2);
    }
    return total;
}

RECT TabBar::ScrollBtnRect(HWND h, int which) const {
    RECT leftIcon = IconRect(h, 0);
    int w = Theme::S(24);
    int hh = Theme::S(26);
    int right = leftIcon.left - Theme::S(6) - (1 - which) * (w + Theme::S(2));
    int cy = Theme::S(Theme::BAR_H) / 2;
    return RECT{ right - w, cy - hh / 2, right, cy + hh / 2 };
}

bool TabBar::NeedsScroll(HWND h, int& outViewRight, int& outMaxScroll) const {
    int tabLeft = Theme::S(Theme::TAB_X);
    RECT leftIcon = IconRect(h, 0);
    int plainRight = leftIcon.left - Theme::S(8);
    int totalW = TotalTabsWidth();
    if (totalW <= plainRight - tabLeft) {
        outViewRight = plainRight;
        outMaxScroll = 0;
        return false;
    }
    RECT leftArrow = ScrollBtnRect(h, 0);
    outViewRight = leftArrow.left - Theme::S(6);
    if (outViewRight < tabLeft) outViewRight = tabLeft;
    int viewW = outViewRight - tabLeft;
    outMaxScroll = totalW - viewW;
    if (outMaxScroll < 0) outMaxScroll = 0;
    return true;
}

RECT TabBar::TabRect(int idx) const {
    int x = Theme::S(Theme::TAB_X) - m_scrollX;
    for (int i = 0; i < idx; ++i) {
        int id = m_tabs[i];
        int w = (id == T_SESSION || id == T_CHAT) ? Theme::S(240) : Theme::S(Theme::TAB_W);
        x += w + Theme::S(2);
    }
    int id = (idx >= 0 && idx < m_tabCount) ? m_tabs[idx] : T_HOME;
    int w = (id == T_SESSION || id == T_CHAT) ? Theme::S(240) : Theme::S(Theme::TAB_W);
    return RECT{ x, Theme::S(6), x + w, Theme::S(Theme::BAR_H) };
}

RECT TabBar::TabCloseRect(int idx) const {
    RECT t = TabRect(idx);
    int sz = Theme::S(18);
    int cy = (t.top + t.bottom) / 2;
    return RECT{ t.right - Theme::S(10) - sz, cy - sz / 2, t.right - Theme::S(10), cy + sz / 2 };
}

RECT TabBar::IconRect(HWND h, int which) const {
    RECT m = BtnRect(h, WinBtn::Min);
    int sz = Theme::S(30);
    int right = m.left - Theme::S(8) - (2 - which) * (sz + Theme::S(4));
    int cy = Theme::S(Theme::BAR_H) / 2;
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

int TabBar::HitTab(HWND h, int x, int y) const {
    int viewRight = 0, maxScroll = 0;
    NeedsScroll(h, viewRight, maxScroll);
    if (m_scrollX > maxScroll) m_scrollX = maxScroll;
    if (m_scrollX < 0) m_scrollX = 0;
    if (x < Theme::S(Theme::TAB_X) || x >= viewRight) return -1;

    POINT p = { x, y };
    for (int i = 0; i < m_tabCount; ++i) {
        RECT r = TabRect(i);
        if (PtInRect(&r, p)) return i;
    }
    return -1;
}

int TabBar::HitIcon(HWND h, int x, int y) const {
    POINT p = { x, y };
    for (int k = 0; k < 3; ++k) {
        RECT r = IconRect(h, k);
        if (PtInRect(&r, p)) return k;
    }
    return -1;
}

int TabBar::HitScrollBtn(HWND h, int x, int y) const {
    int viewRight = 0, maxScroll = 0;
    if (!NeedsScroll(h, viewRight, maxScroll)) return -1;
    POINT p = { x, y };
    for (int k = 0; k < 2; ++k) {
        RECT r = ScrollBtnRect(h, k);
        if (PtInRect(&r, p)) return k;
    }
    return -1;
}

bool TabBar::IsClickableAt(HWND h, int x, int y) const {
    return HitButton(h, x, y) != WinBtn::None || HitTab(h, x, y) >= 0 ||
           HitScrollBtn(h, x, y) >= 0 || HitIcon(h, x, y) >= 0;
}

void TabBar::EnsureTabVisible(HWND h, int idx) {
    if (idx < 0 || idx >= m_tabCount) return;
    int viewRight = 0, maxScroll = 0;
    if (!NeedsScroll(h, viewRight, maxScroll)) {
        m_scrollX = 0;
        return;
    }
    int tabLeft = Theme::S(Theme::TAB_X);
    RECT r = TabRect(idx);
    if (r.left < tabLeft) {
        m_scrollX -= (tabLeft - r.left);
    } else if (r.right > viewRight) {
        m_scrollX += (r.right - viewRight);
    }
    if (m_scrollX < 0) m_scrollX = 0;
    if (m_scrollX > maxScroll) m_scrollX = maxScroll;
}

void TabBar::SetActiveTab(HWND h, int id) {
    m_active = id;
    EnsureTabVisible(h, TabIndexOf(id));
    InvalidateRect(h, nullptr, FALSE);
}

void TabBar::OpenOrFocusTab(HWND h, int id) {
    if (TabIndexOf(id) < 0 && m_tabCount < 6) m_tabs[m_tabCount++] = id;
    SetActiveTab(h, id);
}

void TabBar::OpenSessionTab(HWND h, const std::wstring& title) {
    m_sessionTitle = title;
    OpenOrFocusTab(h, T_SESSION);
}

void TabBar::SetSessionTitle(HWND h, const std::wstring& title) {
    if (title.empty() || m_sessionTitle == title) return;
    m_sessionTitle = title;
    InvalidateRect(h, nullptr, FALSE);
}

void TabBar::CloseSessionTab(HWND h) {
    int idx = TabIndexOf(T_SESSION);
    if (idx > 0) CloseTab(h, idx);
}

void TabBar::OpenChatTab(HWND h, const std::wstring& title) {
    m_chatTitle = title;
    OpenOrFocusTab(h, T_CHAT);
}

void TabBar::CloseChatTab(HWND h) {
    int idx = TabIndexOf(T_CHAT);
    if (idx > 0) CloseTab(h, idx);
}

void TabBar::CloseTab(HWND h, int idx) {
    if (idx <= 0 || idx >= m_tabCount) return;
    int id = m_tabs[idx];
    for (int i = idx; i < m_tabCount - 1; ++i) m_tabs[i] = m_tabs[i + 1];
    --m_tabCount;
    m_hoverTab = -1;
    m_hoverTabClose = false;
    if (m_active == id) SetActiveTab(h, m_tabs[idx - 1]);
    else InvalidateRect(h, nullptr, FALSE);
}

void TabBar::Paint(HWND h, HDC mem, int width) const {
    const auto& col = Theme::Colors();
    int tb = Theme::S(Theme::BAR_H);
    int savedDc = SaveDC(mem);
    IntersectClipRect(mem, 0, 0, width, tb);
    RECT bar = { 0, 0, width, tb };
    Theme::FillRectColor(mem, bar, col.bar);

    HFONT font = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oF = SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);

    const auto& str = Localization::Strings();
    int viewRight = 0, maxScroll = 0;
    bool hasScroll = NeedsScroll(h, viewRight, maxScroll);
    if (m_scrollX > maxScroll) m_scrollX = maxScroll;
    if (m_scrollX < 0) m_scrollX = 0;

    int tabClipDc = SaveDC(mem);
    IntersectClipRect(mem, Theme::S(Theme::TAB_X), 0, viewRight, tb);

    for (int i = 0; i < m_tabCount; ++i) {
        int id = m_tabs[i];
        bool active = (id == m_active);
        RECT t = TabRect(i);

        if (active || m_hoverTab == i) {
            HBRUSH tabBr = CreateSolidBrush(active ? col.tab : col.hover);
            HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
            HGDIOBJ oB = SelectObject(mem, tabBr);
            HGDIOBJ oP = SelectObject(mem, nullPen);
            RoundRect(mem, t.left, t.top, t.right + 1, tb + Theme::S(10), Theme::S(12), Theme::S(12));
            SelectObject(mem, oB);
            SelectObject(mem, oP);
            DeleteObject(tabBr);
            RECT fix = { t.left, tb, t.right + 1, tb + Theme::S(10) };
            Theme::FillRectColor(mem, fix, col.tab);
            if (active) {
                RECT join = { t.left, tb - Theme::S(2), t.right + 1, tb + 1 };
                Theme::FillRectColor(mem, join, col.tab);
            }
        }

        int cy = (t.top + tb) / 2;
        COLORREF fg = active ? col.text : col.mute;
        if (id == T_HOME) Icons::DrawHome(mem, t.left + Theme::S(14), cy - Theme::S(3), fg);
        else if (id == T_SETTINGS) Icons::DrawGear(mem, t.left + Theme::S(22), cy, Theme::S(8), fg);
        else if (id == T_LICENSE) Icons::DrawCart(mem, t.left + Theme::S(22), cy, Theme::S(7), fg);
        else if (id == T_SESSION) Icons::DrawRemote(mem, t.left + Theme::S(22), cy, Theme::S(7), fg);
        else if (id == T_CHAT) Icons::DrawChat(mem, t.left + Theme::S(22), cy, Theme::S(7), fg);
        else Icons::DrawInfo(mem, t.left + Theme::S(22), cy, Theme::S(8), fg);

        SetTextColor(mem, fg);
        const wchar_t* title = (id == T_SESSION) ? m_sessionTitle.c_str()
            : ((id == T_CHAT) ? m_chatTitle.c_str() : str.tabs[id]);
        RECT tr = { t.left + Theme::S(38), t.top, t.right - Theme::S(10) - (id == T_HOME ? 0 : Theme::S(22)), tb };
        DrawTextW(mem, title, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        if (id != T_HOME) {
            RECT cr = TabCloseRect(i);
            if (m_hoverTab == i && m_hoverTabClose) {
                HBRUSH cb = CreateSolidBrush(col.cardLine);
                HPEN np = (HPEN)GetStockObject(NULL_PEN);
                HGDIOBJ ob = SelectObject(mem, cb);
                HGDIOBJ op = SelectObject(mem, np);
                Ellipse(mem, cr.left, cr.top, cr.right + 1, cr.bottom + 1);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(cb);
            }
            HPEN xp = CreatePen(PS_SOLID, 1, col.text);
            HGDIOBJ ox = SelectObject(mem, xp);
            int ccx = (cr.left + cr.right) / 2, ccy = (cr.top + cr.bottom) / 2, d = Theme::S(4);
            MoveToEx(mem, ccx - d, ccy - d, nullptr); LineTo(mem, ccx + d + 1, ccy + d + 1);
            MoveToEx(mem, ccx + d, ccy - d, nullptr); LineTo(mem, ccx - d - 1, ccy + d + 1);
            SelectObject(mem, ox);
            DeleteObject(xp);
        }
    }
    RestoreDC(mem, tabClipDc);
    SelectObject(mem, oF);
    DeleteObject(font);

    if (hasScroll) {
        for (int k = 0; k < 2; ++k) {
            RECT sr = ScrollBtnRect(h, k);
            bool enabled = (k == 0) ? (m_scrollX > 0) : (m_scrollX < maxScroll);
            if (enabled && m_hoverScroll == k) {
                HBRUSH hb = CreateSolidBrush(col.hover);
                HPEN np = (HPEN)GetStockObject(NULL_PEN);
                HGDIOBJ ob = SelectObject(mem, hb);
                HGDIOBJ op = SelectObject(mem, np);
                RoundRect(mem, sr.left, sr.top, sr.right + 1, sr.bottom + 1, Theme::S(6), Theme::S(6));
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(hb);
            }
            COLORREF arrowCol = enabled ? col.text : col.cardLine;
            HPEN ap = CreatePen(PS_SOLID, Theme::S(2) > 1 ? Theme::S(2) : 1, arrowCol);
            HGDIOBJ oa = SelectObject(mem, ap);
            int cx = (sr.left + sr.right) / 2;
            int cy = (sr.top + sr.bottom) / 2;
            int dx = Theme::S(3);
            int dy = Theme::S(4);
            if (k == 0) {
                MoveToEx(mem, cx + dx / 2, cy - dy, nullptr);
                LineTo(mem, cx - dx, cy);
                LineTo(mem, cx + dx / 2 + 1, cy + dy + 1);
            } else {
                MoveToEx(mem, cx - dx / 2, cy - dy, nullptr);
                LineTo(mem, cx + dx, cy);
                LineTo(mem, cx - dx / 2 - 1, cy + dy + 1);
            }
            SelectObject(mem, oa);
            DeleteObject(ap);
        }
    }

    // Top-right tab bar icons: Settings, About, and License
    for (int k = 0; k < 3; ++k) {
        RECT ir = IconRect(h, k);
        bool act = (k == 0 && m_active == T_SETTINGS) || (k == 1 && m_active == T_ABOUT) || (k == 2 && m_active == T_LICENSE);
        if (m_hoverIcon == k || act) {
            HBRUSH hb = CreateSolidBrush(col.hover);
            HPEN np = (HPEN)GetStockObject(NULL_PEN);
            HGDIOBJ ob = SelectObject(mem, hb);
            HGDIOBJ op = SelectObject(mem, np);
            RoundRect(mem, ir.left, ir.top, ir.right + 1, ir.bottom + 1, Theme::S(8), Theme::S(8));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(hb);
        }
        int icx = (ir.left + ir.right) / 2, icy = (ir.top + ir.bottom) / 2;
        if (k == 0) Icons::DrawGear(mem, icx, icy, Theme::S(9), col.text);
        else if (k == 1) Icons::DrawInfo(mem, icx, icy, Theme::S(8), col.text);
        else Icons::DrawCart(mem, icx, icy, Theme::S(8), col.text);
    }

    // Window caption buttons on the right
    bool maxed = Theme::IsMax(h);
    for (WinBtn b : { WinBtn::Min, WinBtn::Max, WinBtn::Close }) {
        RECT r = BtnRect(h, b);
        COLORREF icon = col.text;
        if (m_hoverBtn == b) {
            if (b == WinBtn::Close) {
                Theme::FillRectColor(mem, r, col.close);
                icon = RGB(255, 255, 255);
            } else {
                Theme::FillRectColor(mem, r, col.hover);
            }
        }
        Icons::DrawWindowBtn(mem, r, b, maxed, icon);
    }
    RestoreDC(mem, savedDc);
}

bool TabBar::OnMouseMove(HWND h, int x, int y) {
    bool changed = false;
    WinBtn b = HitButton(h, x, y);
    if (b != m_hoverBtn) { m_hoverBtn = b; changed = true; }

    int ht = HitTab(h, x, y);
    bool hcl = false;
    if (ht > 0) {
        RECT cr = TabCloseRect(ht);
        POINT q = { x, y };
        hcl = PtInRect(&cr, q) != 0;
    }
    int hs = HitScrollBtn(h, x, y);
    int hi = HitIcon(h, x, y);
    if (ht != m_hoverTab || hcl != m_hoverTabClose || hi != m_hoverIcon || hs != m_hoverScroll) {
        m_hoverTab = ht;
        m_hoverTabClose = hcl;
        m_hoverIcon = hi;
        m_hoverScroll = hs;
        changed = true;
    }
    return changed;
}

void TabBar::OnMouseLeave() {
    m_hoverBtn = WinBtn::None;
    m_hoverTab = -1;
    m_hoverTabClose = false;
    m_hoverIcon = -1;
    m_hoverScroll = -1;
}

bool TabBar::OnLButtonDown(HWND h, int x, int y, bool& tabChanged, bool& sessionClosed) {
    tabChanged = false;
    sessionClosed = false;
    m_downBtn = HitButton(h, x, y);
    if (m_downBtn != WinBtn::None) {
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }

    int hs = HitScrollBtn(h, x, y);
    if (hs >= 0) {
        int viewRight = 0, maxScroll = 0;
        if (NeedsScroll(h, viewRight, maxScroll)) {
            int step = Theme::S(140);
            m_scrollX += (hs == 0) ? -step : step;
            if (m_scrollX < 0) m_scrollX = 0;
            if (m_scrollX > maxScroll) m_scrollX = maxScroll;
            InvalidateRect(h, nullptr, FALSE);
        }
        return true;
    }

    int ht = HitTab(h, x, y);
    if (ht >= 0) {
        int prev = m_active;
        if (ht > 0) {
            RECT cr = TabCloseRect(ht);
            POINT p = { x, y };
            if (PtInRect(&cr, p)) {
                if (m_tabs[ht] == T_SESSION) {
                    sessionClosed = true;
                    return true;
                }
                CloseTab(h, ht);
                tabChanged = (m_active != prev);
                return true;
            }
        }
        SetActiveTab(h, m_tabs[ht]);
        tabChanged = (m_active != prev);
        return true;
    }

    int hi = HitIcon(h, x, y);
    if (hi >= 0) {
        int prev = m_active;
        int id = (hi == 0) ? T_SETTINGS : ((hi == 1) ? T_ABOUT : T_LICENSE);
        OpenOrFocusTab(h, id);
        tabChanged = (m_active != prev);
        return true;
    }

    return false;
}

bool TabBar::OnLButtonUp(HWND h, int x, int y) {
    WinBtn b = HitButton(h, x, y);
    bool handled = false;
    if (b != WinBtn::None && b == m_downBtn) {
        if (b == WinBtn::Min) ShowWindow(h, SW_MINIMIZE);
        else if (b == WinBtn::Max) ShowWindow(h, Theme::IsMax(h) ? SW_RESTORE : SW_MAXIMIZE);
        else if (b == WinBtn::Close) PostMessageW(h, WM_CLOSE, 0, 0);
        handled = true;
    }
    m_downBtn = WinBtn::None;
    return handled;
}
