#include "HomeView.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include "../core/ClipboardHelper.h"
#include "../core/ConnectionHistory.h"
#include "../ui/Icons.h"
#include <commctrl.h>
#include <cwchar>

RECT HomeView::Card1Rect(HWND h) const {
    (void)h;
    int margin = Theme::S(24);
    int cw = Theme::S(Theme::CARD_W);
    int ch = Theme::S(Theme::CARD_H);
    int left = margin;
    int top = Theme::S(Theme::BAR_H) + margin;
    return RECT{ left, top, left + cw, top + ch };
}

RECT HomeView::Card2Rect(HWND h) const {
    RECT c = Card1Rect(h);
    int gap = Theme::S(20);
    int cw = Theme::S(Theme::CARD_W);
    int left = c.right + gap;
    return RECT{ left, c.top, left + cw, c.bottom };
}

RECT HomeView::Card3Rect(HWND h) const {
    RECT c1 = Card1Rect(h);
    RECT rc{};
    GetClientRect(h, &rc);
    int gap = Theme::S(20);
    int top = c1.bottom + gap;
    int bot = rc.bottom - Theme::S(Theme::STATUSBAR_H) - Theme::S(20);
    if (bot < top + Theme::S(150)) bot = top + Theme::S(150);
    return RECT{ c1.left, top, c1.right, bot };
}

RECT HomeView::Card4Rect(HWND h) const {
    RECT c2 = Card2Rect(h);
    RECT c3 = Card3Rect(h);
    return RECT{ c2.left, c3.top, c2.right, c3.bottom };
}

RECT HomeView::Card5Rect(HWND h) const {
    RECT c2 = Card2Rect(h);
    int gap = Theme::S(20);
    int cw = Theme::S(Theme::CARD_W);
    int left = c2.right + gap;
    return RECT{ left, c2.top, left + cw, c2.bottom };
}

RECT HomeView::Card6Rect(HWND h) const {
    RECT c5 = Card5Rect(h);
    RECT c3 = Card3Rect(h);
    return RECT{ c5.left, c3.top, c5.right, c3.bottom };
}

RECT HomeView::Card7Rect(HWND h) const {
    RECT c5 = Card5Rect(h);
    int gap = Theme::S(20);
    int cw = Theme::S(Theme::CARD_W);
    int left = c5.right + gap;
    return RECT{ left, c5.top, left + cw, c5.bottom };
}

RECT HomeView::Card8Rect(HWND h) const {
    RECT c7 = Card7Rect(h);
    RECT c3 = Card3Rect(h);
    return RECT{ c7.left, c3.top, c7.right, c3.bottom };
}

RECT HomeView::HistoryListRect(const RECT& card) const {
    return RECT{ card.left + 1, card.top + Theme::S(Theme::CARD_TITLE_H) + 1,
                 card.right, card.bottom - Theme::S(4) };
}

RECT HomeView::HistoryRowRect(const RECT& listR, int visIdx, bool hasScrollbar) const {
    int rowH = Theme::S(48);
    int top = listR.top + visIdx * rowH;
    int right = listR.right - (hasScrollbar ? Theme::S(10) : 0);
    return RECT{ listR.left, top, right, top + rowH };
}

RECT HomeView::HistoryScrollThumbRect(const RECT& listR, int totalCount, int scrollIdx) const {
    int rowH = Theme::S(48);
    int vis = (listR.bottom - listR.top) / rowH;
    if (vis < 1) vis = 1;
    if (totalCount <= vis) return RECT{ 0, 0, 0, 0 };
    int maxS = totalCount - vis;
    if (scrollIdx < 0) scrollIdx = 0;
    if (scrollIdx > maxS) scrollIdx = maxS;

    int trackTop = listR.top + Theme::S(2);
    int trackBot = listR.bottom - Theme::S(2);
    int trackH = trackBot - trackTop;
    if (trackH <= 0) return RECT{ 0, 0, 0, 0 };

    int thumbW = Theme::S(5);
    int thumbH = MulDiv(trackH, vis, totalCount);
    if (thumbH < Theme::S(22)) thumbH = Theme::S(22);
    if (thumbH > trackH) thumbH = trackH;

    int maxTop = trackH - thumbH;
    int thumbTop = trackTop + (maxS > 0 ? MulDiv(maxTop, scrollIdx, maxS) : 0);
    int thumbRight = listR.right - Theme::S(3);
    return RECT{ thumbRight - thumbW, thumbTop, thumbRight, thumbTop + thumbH };
}

RECT HomeView::HistoryRemoveBtnRect(const RECT& rowR) const {
    int sz = Theme::S(24);
    int cy = (rowR.top + rowR.bottom) / 2;
    int right = rowR.right - Theme::S(12);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT HomeView::HistoryConnectBtnRect(const RECT& rowR) const {
    RECT rm = HistoryRemoveBtnRect(rowR);
    int sz = Theme::S(26);
    int cy = (rowR.top + rowR.bottom) / 2;
    int right = rm.left - Theme::S(4);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT HomeView::HistoryAutoBtnRect(const RECT& rowR) const {
    RECT cb = HistoryConnectBtnRect(rowR);
    int sz = Theme::S(26);
    int cy = (rowR.top + rowR.bottom) / 2;
    int right = cb.left - Theme::S(4);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT HomeView::HistoryRenameBtnRect(const RECT& rowR, bool isOutgoing) const {
    RECT anchor = isOutgoing ? HistoryConnectBtnRect(rowR) : HistoryAutoBtnRect(rowR);
    int sz = Theme::S(26);
    int cy = (rowR.top + rowR.bottom) / 2;
    int right = anchor.left - Theme::S(4);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT HomeView::Card1TitleRect(HWND h) const {
    RECT c = Card1Rect(h);
    return RECT{ c.left, c.top, c.right, c.top + Theme::S(Theme::CARD_TITLE_H) };
}

RECT HomeView::Card2TitleRect(HWND h) const {
    RECT c = Card2Rect(h);
    return RECT{ c.left, c.top, c.right, c.top + Theme::S(Theme::CARD_TITLE_H) };
}

RECT HomeView::Input1Rect(HWND h) const {
    RECT c = Card1Rect(h);
    int pad = Theme::S(18);
    int top = c.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(18);
    return RECT{ c.left + pad, top, c.right - pad, top + Theme::S(Theme::INPUT_H) };
}

RECT HomeView::Input2Rect(HWND h) const {
    RECT c = Card2Rect(h);
    int pad = Theme::S(18);
    int top = c.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(18);
    return RECT{ c.left + pad, top, c.right - pad, top + Theme::S(Theme::INPUT_H) };
}

RECT HomeView::InlineCopyRect(HWND h) const {
    RECT in = Input1Rect(h);
    int sz = Theme::S(30);
    int cy = (in.top + in.bottom) / 2;
    int right = in.right - Theme::S(7);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT HomeView::InlineClearRect(HWND h) const {
    RECT in = Input2Rect(h);
    int sz = Theme::S(28);
    int cy = (in.top + in.bottom) / 2;
    int right = in.right - Theme::S(7);
    return RECT{ right - sz, cy - sz / 2, right, cy + sz / 2 };
}

RECT HomeView::CopyBtnRect(HWND h) const {
    RECT c = Card1Rect(h);
    int pad = Theme::S(18);
    int bottom = c.bottom - pad;
    return RECT{ c.left + pad, bottom - Theme::S(Theme::BTN_H), c.right - pad, bottom };
}

RECT HomeView::ConnectBtnRect(HWND h) const {
    RECT c = Card2Rect(h);
    int pad = Theme::S(18);
    int bottom = c.bottom - pad;
    return RECT{ c.left + pad, bottom - Theme::S(Theme::BTN_H), c.right - pad, bottom };
}

void HomeView::ApplyEditVAlign(HWND ed) const {
    HWND parent = GetParent(ed);
    RECT in = Input2Rect(parent);

    HDC dc = GetDC(ed);
    HGDIOBJ of = SelectObject(dc, (HFONT)SendMessageW(ed, WM_GETFONT, 0, 0));
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, of);
    ReleaseDC(ed, dc);

    int boxH = in.bottom - in.top;
    int editH = tm.tmHeight;
    int x = in.left + Theme::S(10);
    int w = (in.right - in.left) - Theme::S(48);
    int y = in.top + (boxH - editH) / 2;
    MoveWindow(ed, x, y, w, editH, TRUE);
}

bool HomeView::HasRemoteInput() const {
    return m_editRemote && GetWindowTextLengthW(m_editRemote) > 0;
}

bool HomeView::IsRemoteIdComplete() const {
    if (!m_editRemote) return false;
    wchar_t buf[32] = { 0 };
    GetWindowTextW(m_editRemote, buf, 31);
    int digits = 0;
    for (int i = 0; buf[i]; ++i) {
        if (buf[i] >= L'0' && buf[i] <= L'9') ++digits;
    }
    return digits == 9;
}

bool HomeView::IsCopyEnabled() const {
    return m_serverOnline && !m_myId.empty();
}

void HomeView::SetServerInfo(bool online, const std::wstring& myId) {
    m_serverOnline = online;
    m_myId = myId;
    if (!IsCopyEnabled()) {
        m_hoverCopy = false;
        m_hoverInlineCopy = false;
        m_downCopy = false;
        m_downInlineCopy = false;
        m_copied = false;
    }
}

void HomeView::CreateControls(HWND parent, HINSTANCE hInst) {
    RECT ir2 = Input2Rect(parent);
    InflateRect(&ir2, -Theme::S(10), 0);
    m_editFont = CreateFontW(-Theme::S(20), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");
    // Do NOT use WS_EX_TRANSPARENT here — it causes typed text to disappear when mouse leaves
    m_editRemote = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL | ES_NUMBER,
        ir2.left, ir2.top, ir2.right - ir2.left, ir2.bottom - ir2.top,
        parent, (HMENU)1002, hInst, nullptr);
    SendMessageW(m_editRemote, WM_SETFONT, (WPARAM)m_editFont, TRUE);
    SendMessageW(m_editRemote, EM_SETLIMITTEXT, 11, 0);
    SendMessageW(m_editRemote, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(Theme::S(4), Theme::S(4)));
    ApplyEditVAlign(m_editRemote);

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);
    m_tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        parent, nullptr, hInst, nullptr);
    if (m_tooltip) {
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
        ti.hwnd = parent;
        ti.uId = reinterpret_cast<UINT_PTR>(parent);
        ti.lpszText = const_cast<LPWSTR>(L"");
        SendMessageW(m_tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        SendMessageW(m_tooltip, TTM_SETMAXTIPWIDTH, 0, Theme::S(300));
        SendMessageW(m_tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 300);
    }

    m_renameFont = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    m_editRename = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_BORDER | ES_LEFT | ES_AUTOHSCROLL,
        0, 0, 100, 22, parent, (HMENU)1003, hInst, nullptr);
    SendMessageW(m_editRename, WM_SETFONT, (WPARAM)m_renameFont, TRUE);
    SendMessageW(m_editRename, EM_SETLIMITTEXT, 63, 0);
}

void HomeView::UpdateTooltip(HWND parent, const wchar_t* text) {
    if (!m_tooltip) return;
    if (text == m_lastTip) return;
    m_lastTip = text;

    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = parent;
    ti.uId = reinterpret_cast<UINT_PTR>(parent);
    if (!text || !text[0]) {
        SendMessageW(m_tooltip, TTM_POP, 0, 0);
        SendMessageW(m_tooltip, TTM_ACTIVATE, FALSE, 0);
    } else {
        ti.lpszText = const_cast<LPWSTR>(text);
        SendMessageW(m_tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        SendMessageW(m_tooltip, TTM_ACTIVATE, TRUE, 0);
    }
}

void HomeView::SetVisible(bool visible) {
    if (!m_editRemote) return;
    if (!visible) {
        UpdateTooltip(GetParent(m_editRemote), nullptr);
        CancelRename(GetParent(m_editRemote));
    }
    bool isVis = IsWindowVisible(m_editRemote) != 0;
    if (isVis != visible) {
        ShowWindow(m_editRemote, visible ? SW_SHOW : SW_HIDE);
    }
}

bool HomeView::IsOverlappedByRight(HWND parent, int rightBound) const {
    RECT in2 = Input2Rect(parent);
    return rightBound < in2.right + Theme::S(6);
}

void HomeView::OnResize(HWND parent) {
    CancelRename(parent);
    if (m_editRemote) {
        RECT ir2 = Input2Rect(parent);
        InflateRect(&ir2, -Theme::S(10), 0);
        MoveWindow(m_editRemote, ir2.left, ir2.top, ir2.right - ir2.left, ir2.bottom - ir2.top, TRUE);
        ApplyEditVAlign(m_editRemote);
    }
    int rowH = Theme::S(48);
    RECT lr3 = HistoryListRect(Card3Rect(parent));
    int vis3 = (lr3.bottom - lr3.top) / rowH;
    if (vis3 < 1) vis3 = 1;
    int max3 = static_cast<int>(ConnectionHistory::Outgoing().size()) - vis3;
    if (max3 < 0) max3 = 0;
    if (m_scrollOut > max3) m_scrollOut = max3;

    RECT lr4 = HistoryListRect(Card4Rect(parent));
    int vis4 = (lr4.bottom - lr4.top) / rowH;
    if (vis4 < 1) vis4 = 1;
    int max4 = static_cast<int>(ConnectionHistory::Incoming().size()) - vis4;
    if (max4 < 0) max4 = 0;
    if (m_scrollIn > max4) m_scrollIn = max4;
}

void HomeView::Paint(HWND h, HDC mem) const {
    const auto& str = Localization::Strings();
    const auto& col = Theme::Colors();

    // ------------------------------------------------------------ Left card (My ID)
    RECT card = Card1Rect(h);
    RECT sh = card;
    OffsetRect(&sh, 0, Theme::S(1));
    HBRUSH shBr = CreateSolidBrush(col.cardShadow);
    HPEN shPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB2 = SelectObject(mem, shBr);
    HGDIOBJ oP2 = SelectObject(mem, shPen);
    RoundRect(mem, sh.left, sh.top, sh.right + 1, sh.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB2); SelectObject(mem, oP2);
    DeleteObject(shBr);

    HBRUSH cardBr = CreateSolidBrush(col.card);
    HPEN cardPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB3 = SelectObject(mem, cardBr);
    HGDIOBJ oP3 = SelectObject(mem, cardPen);
    RoundRect(mem, card.left, card.top, card.right + 1, card.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB3); SelectObject(mem, oP3);
    DeleteObject(cardBr); DeleteObject(cardPen);

    RECT tl = Card1TitleRect(h);
    Theme::FillRectColor(mem, RECT{ card.left + Theme::S(1), tl.bottom, card.right, tl.bottom + 1 }, col.cardLine);

    Icons::DrawMonitor(mem, tl.left + Theme::S(26), (tl.top + tl.bottom) / 2, Theme::S(7), col.accentHover);
    HFONT tf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT tr2 = tl; tr2.left += Theme::S(42); tr2.right -= Theme::S(18);
    DrawTextW(mem, str.myId, -1, &tr2, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oTF);
    DeleteObject(tf);

    RECT in = Input1Rect(h);
    HBRUSH inBr = CreateSolidBrush(col.input);
    HPEN inPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB4 = SelectObject(mem, inBr);
    HGDIOBJ oP4 = SelectObject(mem, inPen);
    RoundRect(mem, in.left, in.top, in.right + 1, in.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, oB4); SelectObject(mem, oP4);
    DeleteObject(inBr); DeleteObject(inPen);

    RECT icr = InlineCopyRect(h);
    bool copyEnabled = IsCopyEnabled();
    {
        HFONT vf = CreateFontW(-Theme::S(20), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");
        HGDIOBJ oVF = SelectObject(mem, vf);
        SetTextColor(mem, copyEnabled ? col.text : col.mute);
        RECT vr = in; vr.left += Theme::S(14); vr.right = icr.left - Theme::S(6);
        DrawTextW(mem, copyEnabled ? m_myId.c_str() : L"--- --- ---", -1, &vr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        SelectObject(mem, oVF);
        DeleteObject(vf);
    }

    bool icDown = copyEnabled && m_downInlineCopy && m_hoverInlineCopy;
    if (copyEnabled && (icDown || m_hoverInlineCopy)) {
        HBRUSH icBr = CreateSolidBrush(icDown ? col.card : col.hover);
        HPEN icPen = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ oBI = SelectObject(mem, icBr);
        HGDIOBJ oPI = SelectObject(mem, icPen);
        RoundRect(mem, icr.left, icr.top, icr.right + 1, icr.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, oBI); SelectObject(mem, oPI);
        DeleteObject(icBr);
    }
    int icx = (icr.left + icr.right) / 2;
    int icy = (icr.top + icr.bottom) / 2 + (icDown ? Theme::S(1) : 0);
    if (copyEnabled && m_copied) Icons::DrawCheck(mem, icx, icy, Theme::S(6), col.greenHover);
    else Icons::DrawCopy(mem, icx, icy, Theme::S(6), (copyEnabled && m_hoverInlineCopy) ? col.text : col.mute);

    RECT bp = CopyBtnRect(h);
    bool copyDown = copyEnabled && m_downCopy && m_hoverCopy;
    if (copyDown) OffsetRect(&bp, 0, Theme::S(1));
    COLORREF copyCol = !copyEnabled ? col.accentDisabled
        : (copyDown ? col.greenDown : (m_hoverCopy ? col.greenHover : col.green));
    COLORREF copyFg = copyEnabled ? RGB(255, 255, 255) : col.mute;
    HBRUSH btnBr = CreateSolidBrush(copyCol);
    HPEN btnPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB5 = SelectObject(mem, btnBr);
    HGDIOBJ oP5 = SelectObject(mem, btnPen);
    RoundRect(mem, bp.left, bp.top, bp.right + 1, bp.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, oB5); SelectObject(mem, oP5);
    DeleteObject(btnBr);

    HFONT bf = CreateFontW(-Theme::S(15), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oBF = SelectObject(mem, bf);
    SetTextColor(mem, copyFg);
    const wchar_t* copyLbl = (copyEnabled && m_copied) ? str.copied : str.copyId;
    SIZE csz{};
    GetTextExtentPoint32W(mem, copyLbl, (int)wcslen(copyLbl), &csz);
    int iconSz = Theme::S(12), iconGap = Theme::S(8);
    int cStartX = bp.left + ((bp.right - bp.left) - (iconSz + iconGap + csz.cx)) / 2;
    int cCy = (bp.top + bp.bottom) / 2;
    if (copyEnabled && m_copied) Icons::DrawCheck(mem, cStartX + iconSz / 2, cCy, Theme::S(6), copyFg);
    else Icons::DrawCopy(mem, cStartX + iconSz / 2, cCy, Theme::S(6), copyFg);
    RECT br2 = { cStartX + iconSz + iconGap, bp.top, bp.right, bp.bottom };
    DrawTextW(mem, copyLbl, -1, &br2, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oBF);
    DeleteObject(bf);

    // ------------------------------------------------------------ Right card (Remote ID)
    RECT c2 = Card2Rect(h);
    RECT sh2 = c2;
    OffsetRect(&sh2, 0, Theme::S(1));
    HBRUSH shBr2 = CreateSolidBrush(col.cardShadow);
    HPEN nullPen2 = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB6 = SelectObject(mem, shBr2);
    HGDIOBJ oP6 = SelectObject(mem, nullPen2);
    RoundRect(mem, sh2.left, sh2.top, sh2.right + 1, sh2.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB6); SelectObject(mem, oP6);
    DeleteObject(shBr2);

    HBRUSH cardBr2 = CreateSolidBrush(col.card);
    HPEN cardPen2 = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB7 = SelectObject(mem, cardBr2);
    HGDIOBJ oP7 = SelectObject(mem, cardPen2);
    RoundRect(mem, c2.left, c2.top, c2.right + 1, c2.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB7); SelectObject(mem, oP7);
    DeleteObject(cardBr2); DeleteObject(cardPen2);

    RECT tl2 = Card2TitleRect(h);
    Theme::FillRectColor(mem, RECT{ c2.left + Theme::S(1), tl2.bottom, c2.right, tl2.bottom + 1 }, col.cardLine);

    Icons::DrawRemote(mem, tl2.left + Theme::S(26), (tl2.top + tl2.bottom) / 2, Theme::S(7), col.greenHover);
    HFONT tf2 = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF2 = SelectObject(mem, tf2);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT tr3 = tl2; tr3.left += Theme::S(42); tr3.right -= Theme::S(18);
    DrawTextW(mem, str.remoteId, -1, &tr3, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oTF2);
    DeleteObject(tf2);

    RECT in2 = Input2Rect(h);
    HBRUSH inBr2 = CreateSolidBrush(col.input);
    HPEN inPen2 = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB8 = SelectObject(mem, inBr2);
    HGDIOBJ oP8 = SelectObject(mem, inPen2);
    RoundRect(mem, in2.left, in2.top, in2.right + 1, in2.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, oB8); SelectObject(mem, oP8);
    DeleteObject(inBr2); DeleteObject(inPen2);

    {
        bool hasInput = HasRemoteInput();
        RECT clr = InlineClearRect(h);
        bool clrDown = hasInput && m_downClear && m_hoverClear;
        if (hasInput && (clrDown || m_hoverClear)) {
            HBRUSH cBr = CreateSolidBrush(clrDown ? col.card : col.hover);
            HPEN cPen = (HPEN)GetStockObject(NULL_PEN);
            HGDIOBJ oBC = SelectObject(mem, cBr);
            HGDIOBJ oPC = SelectObject(mem, cPen);
            RoundRect(mem, clr.left, clr.top, clr.right + 1, clr.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, oBC); SelectObject(mem, oPC);
            DeleteObject(cBr);
        }
        int cx = (clr.left + clr.right) / 2;
        int cy = (clr.top + clr.bottom) / 2 + (clrDown ? Theme::S(1) : 0);
        int d = Theme::S(5);
        COLORREF xCol = !hasInput ? col.mute : (m_hoverClear ? RGB(239, 68, 68) : col.close);
        HPEN xp = CreatePen(PS_SOLID, Theme::S(2) > 1 ? Theme::S(2) : 1, xCol);
        HGDIOBJ oxp = SelectObject(mem, xp);
        MoveToEx(mem, cx - d, cy - d, nullptr); LineTo(mem, cx + d + 1, cy + d + 1);
        MoveToEx(mem, cx + d, cy - d, nullptr); LineTo(mem, cx - d - 1, cy + d + 1);
        SelectObject(mem, oxp);
        DeleteObject(xp);
    }

    RECT bp2 = ConnectBtnRect(h);
    bool connEnabled = IsRemoteIdComplete();
    bool connDown = connEnabled && m_downConnect && m_hoverConnect;
    if (connDown) OffsetRect(&bp2, 0, Theme::S(1));
    COLORREF connCol = !connEnabled ? col.accentDisabled
        : (connDown ? col.accentDown : (m_hoverConnect ? col.accentHover : col.accent));
    COLORREF connFg = connEnabled ? RGB(255, 255, 255) : col.mute;
    HBRUSH btnBr2 = CreateSolidBrush(connCol);
    HPEN btnPen2 = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB9 = SelectObject(mem, btnBr2);
    HGDIOBJ oP9 = SelectObject(mem, btnPen2);
    RoundRect(mem, bp2.left, bp2.top, bp2.right + 1, bp2.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, oB9); SelectObject(mem, oP9);
    DeleteObject(btnBr2);

    HFONT bf2 = CreateFontW(-Theme::S(15), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oBF2 = SelectObject(mem, bf2);
    SetTextColor(mem, connFg);
    const wchar_t* connLbl = str.connect;
    SIZE bsz{};
    GetTextExtentPoint32W(mem, connLbl, (int)wcslen(connLbl), &bsz);
    int iconSz2 = Theme::S(12), iconGap2 = Theme::S(8);
    int bStartX = bp2.left + ((bp2.right - bp2.left) - (iconSz2 + iconGap2 + bsz.cx)) / 2;
    int bCy = (bp2.top + bp2.bottom) / 2;
    Icons::DrawConnect(mem, bStartX + iconSz2 / 2, bCy, Theme::S(6), connFg);
    RECT br3 = { bStartX + iconSz2 + iconGap2, bp2.top, bp2.right, bp2.bottom };
    DrawTextW(mem, connLbl, -1, &br3, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oBF2);
    DeleteObject(bf2);

    // ------------------------------------------------------------ Bottom cards (Outgoing & Incoming History)
    PaintHistoryCard(mem, 0, Card3Rect(h), true, str.historyOutgoingTitle, m_scrollOut,
        (m_hoverHistCard == 0) ? m_hoverHistRow : -1, m_hoverHistSub);
    PaintHistoryCard(mem, 1, Card4Rect(h), false, str.historyIncomingTitle, m_scrollIn,
        (m_hoverHistCard == 1) ? m_hoverHistRow : -1, m_hoverHistSub);

    RECT rcClient{};
    GetClientRect(h, &rcClient);
    RECT c5 = Card5Rect(h);
    if (c5.left < rcClient.right) {
        PaintNewsCard(mem, c5);
        PaintChangelogCard(mem, Card6Rect(h));
        RECT c7 = Card7Rect(h);
        if (c7.left < rcClient.right) {
            PaintSystemCard(mem, c7);
            PaintTipsCard(mem, Card8Rect(h));
        }
    }

    PaintHistoryTooltip(h, mem);
}

void HomeView::PaintHistoryCard(HDC mem, int cardIdx, const RECT& card, bool isOutgoing, const wchar_t* title,
                                int scrollIdx, int hoverRow, int hoverSub) const {
    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    const auto& list = isOutgoing ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();

    RECT sh = card;
    OffsetRect(&sh, 0, Theme::S(1));
    HBRUSH shBr = CreateSolidBrush(col.cardShadow);
    HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB0 = SelectObject(mem, shBr);
    HGDIOBJ oP0 = SelectObject(mem, nullPen);
    RoundRect(mem, sh.left, sh.top, sh.right + 1, sh.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB0); SelectObject(mem, oP0);
    DeleteObject(shBr);

    HBRUSH cardBr = CreateSolidBrush(col.card);
    HPEN cardPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB1 = SelectObject(mem, cardBr);
    HGDIOBJ oP1 = SelectObject(mem, cardPen);
    RoundRect(mem, card.left, card.top, card.right + 1, card.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB1); SelectObject(mem, oP1);
    DeleteObject(cardBr); DeleteObject(cardPen);

    RECT tl = { card.left, card.top, card.right, card.top + Theme::S(Theme::CARD_TITLE_H) };
    Theme::FillRectColor(mem, RECT{ card.left + Theme::S(1), tl.bottom, card.right, tl.bottom + 1 }, col.cardLine);
    if (isOutgoing) Icons::DrawConnect(mem, tl.left + Theme::S(26), (tl.top + tl.bottom) / 2, Theme::S(7), col.accentHover);
    else Icons::DrawMonitor(mem, tl.left + Theme::S(26), (tl.top + tl.bottom) / 2, Theme::S(7), col.greenHover);

    HFONT tf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT tr = { tl.left + Theme::S(42), tl.top, tl.right - Theme::S(18), tl.bottom };
    DrawTextW(mem, title, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    SelectObject(mem, oTF);
    DeleteObject(tf);

    RECT listR = HistoryListRect(card);
    if (listR.bottom <= listR.top) return;

    if (list.empty()) {
        HFONT ef = CreateFontW(-Theme::S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oEF = SelectObject(mem, ef);
        SetTextColor(mem, col.mute);
        DrawTextW(mem, str.historyEmpty, -1, &listR, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        SelectObject(mem, oEF);
        DeleteObject(ef);
        return;
    }

    int savedDc = SaveDC(mem);
    IntersectClipRect(mem, listR.left, listR.top, listR.right, listR.bottom);

    HFONT nf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT sf = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    int rowH = Theme::S(48);
    int vis = (listR.bottom - listR.top) / rowH;
    if (vis < 1) vis = 1;
    int totalCount = static_cast<int>(list.size());
    int maxS = totalCount - vis;
    if (maxS < 0) maxS = 0;
    if (scrollIdx > maxS) scrollIdx = maxS;
    if (scrollIdx < 0) scrollIdx = 0;
    bool hasScrollbar = (totalCount > vis);

    int maxVis = (listR.bottom - listR.top) / rowH + 1;
    for (int vi = 0; vi < maxVis; ++vi) {
        int idx = scrollIdx + vi;
        if (idx < 0 || idx >= totalCount) break;
        RECT rr = HistoryRowRect(listR, vi, hasScrollbar);
        if (rr.top >= listR.bottom) break;

        bool hov = (idx == hoverRow);
        if (hov) {
            Theme::FillRectColor(mem, RECT{ listR.left, rr.top, listR.right, rr.bottom }, col.hover);
        }

        const auto& e = list[idx];
        std::wstring fmtId = ConnectionHistory::FormatId(e.rawId);
        std::wstring primary = e.name.empty() ? fmtId : e.name;
        std::wstring secondary = e.name.empty() ? e.lastTime : (fmtId + L"  •  " + e.lastTime);

        RECT cb = HistoryConnectBtnRect(rr);
        RECT rb = HistoryRemoveBtnRect(rr);
        RECT ab = HistoryAutoBtnRect(rr);
        RECT rnb = HistoryRenameBtnRect(rr, isOutgoing);
        int textRight = rnb.left - Theme::S(6);

        HGDIOBJ oNF = SelectObject(mem, nf);
        SetTextColor(mem, col.text);
        RECT r1 = { rr.left + Theme::S(16), rr.top + Theme::S(6), textRight, rr.top + Theme::S(24) };
        DrawTextW(mem, primary.c_str(), -1, &r1, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        SelectObject(mem, sf);
        SetTextColor(mem, col.mute);
        RECT r2 = { rr.left + Theme::S(16), rr.top + Theme::S(24), textRight, rr.bottom - Theme::S(6) };
        DrawTextW(mem, secondary.c_str(), -1, &r2, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        SelectObject(mem, oNF);

        // Rename button
        {
            bool rnHov = hov && (hoverSub == 4);
            COLORREF rnBg = rnHov ? col.hover : col.input;
            HBRUSH rnBr = CreateSolidBrush(rnBg);
            HPEN rnPen = CreatePen(PS_SOLID, 1, col.cardLine);
            HGDIOBJ ob = SelectObject(mem, rnBr);
            HGDIOBJ op = SelectObject(mem, rnPen);
            RoundRect(mem, rnb.left, rnb.top, rnb.right + 1, rnb.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(rnBr); DeleteObject(rnPen);
            Icons::DrawEdit(mem, (rnb.left + rnb.right) / 2, (rnb.top + rnb.bottom) / 2, Theme::S(5),
                rnHov ? col.text : col.mute);
        }

        if (!isOutgoing) {
            bool autoHov = hov && (hoverSub == 3);
            COLORREF aBg = e.autoAccept
                ? (autoHov ? col.greenHover : col.green)
                : (autoHov ? col.hover : col.input);
            HBRUSH aBr = CreateSolidBrush(aBg);
            HPEN aPen = e.autoAccept ? nullPen : CreatePen(PS_SOLID, 1, col.cardLine);
            HGDIOBJ ob = SelectObject(mem, aBr);
            HGDIOBJ op = SelectObject(mem, aPen);
            RoundRect(mem, ab.left, ab.top, ab.right + 1, ab.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(aBr);
            if (!e.autoAccept) DeleteObject(aPen);
            Icons::DrawPrivacy(mem, (ab.left + ab.right) / 2, (ab.top + ab.bottom) / 2, Theme::S(6),
                e.autoAccept ? RGB(255, 255, 255) : col.mute);
        }

        // Always-visible colored Connect button
        {
            COLORREF cBg = (hov && hoverSub == 1) ? col.accentHover : col.accent;
            HBRUSH bBr = CreateSolidBrush(cBg);
            HGDIOBJ ob = SelectObject(mem, bBr);
            HGDIOBJ op = SelectObject(mem, nullPen);
            RoundRect(mem, cb.left, cb.top, cb.right + 1, cb.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(bBr);
            Icons::DrawConnect(mem, (cb.left + cb.right) / 2, (cb.top + cb.bottom) / 2, Theme::S(6), RGB(255, 255, 255));
        }

        // Always-visible colored Remove button
        {
            COLORREF rBg = (hov && hoverSub == 2) ? RGB(232, 40, 56) : col.close;
            HBRUSH rBr = CreateSolidBrush(rBg);
            HGDIOBJ ob = SelectObject(mem, rBr);
            HGDIOBJ op = SelectObject(mem, nullPen);
            RoundRect(mem, rb.left, rb.top, rb.right + 1, rb.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, ob); SelectObject(mem, op);
            DeleteObject(rBr);
            HPEN xp = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
            HGDIOBJ oxp = SelectObject(mem, xp);
            int rcx = (rb.left + rb.right) / 2, rcy = (rb.top + rb.bottom) / 2, d = Theme::S(4);
            MoveToEx(mem, rcx - d, rcy - d, nullptr); LineTo(mem, rcx + d + 1, rcy + d + 1);
            MoveToEx(mem, rcx + d, rcy - d, nullptr); LineTo(mem, rcx - d - 1, rcy + d + 1);
            SelectObject(mem, oxp);
            DeleteObject(xp);
        }
    }

    DeleteObject(nf);
    DeleteObject(sf);

    if (hasScrollbar) {
        RECT thumb = HistoryScrollThumbRect(listR, totalCount, scrollIdx);
        if (thumb.bottom > thumb.top) {
            COLORREF thumbCol = (m_dragScrollCard == cardIdx || m_hoverScrollCard == cardIdx) ? col.mute : col.cardLine;
            HBRUSH sbBr = CreateSolidBrush(thumbCol);
            HGDIOBJ oSB = SelectObject(mem, sbBr);
            HGDIOBJ oSP = SelectObject(mem, nullPen);
            int r = Theme::S(5);
            RoundRect(mem, thumb.left, thumb.top, thumb.right + 1, thumb.bottom + 1, r, r);
            SelectObject(mem, oSB); SelectObject(mem, oSP);
            DeleteObject(sbBr);
        }
    }

    RestoreDC(mem, savedDc);
}

void HomeView::PaintHistoryTooltip(HWND h, HDC mem) const {
    if (m_dragScrollCard >= 0) return;
    if (m_hoverHistCard < 0 || m_hoverHistRow < 0 || m_hoverHistSub == 0) return;

    const auto& str = Localization::Strings();
    const wchar_t* tip = nullptr;
    if (m_hoverHistSub == 1) {
        tip = str.tipConnect;
    } else if (m_hoverHistSub == 2) {
        tip = str.tipRemove;
    } else if (m_hoverHistSub == 3 && m_hoverHistCard == 1) {
        const auto& list = ConnectionHistory::Incoming();
        if (m_hoverHistRow < static_cast<int>(list.size())) {
            tip = list[m_hoverHistRow].autoAccept ? str.tipAutoAcceptOn : str.tipAutoAcceptOff;
        }
    } else if (m_hoverHistSub == 4) {
        tip = str.tipRename;
    }
    if (!tip || !tip[0]) return;

    bool isOutgoing = (m_hoverHistCard == 0);
    const auto& list = isOutgoing ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
    int totalCount = static_cast<int>(list.size());
    RECT card = isOutgoing ? Card3Rect(h) : Card4Rect(h);
    RECT listR = HistoryListRect(card);
    int rowH = Theme::S(48);
    int vis = (listR.bottom - listR.top) / rowH;
    if (vis < 1) vis = 1;
    bool hasScrollbar = (totalCount > vis);
    int scroll = isOutgoing ? m_scrollOut : m_scrollIn;
    int vi = m_hoverHistRow - scroll;
    if (vi < 0) return;

    RECT rr = HistoryRowRect(listR, vi, hasScrollbar);
    RECT btnR = (m_hoverHistSub == 1) ? HistoryConnectBtnRect(rr)
              : (m_hoverHistSub == 2) ? HistoryRemoveBtnRect(rr)
              : (m_hoverHistSub == 3) ? HistoryAutoBtnRect(rr)
              : HistoryRenameBtnRect(rr, isOutgoing);

    HFONT f = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oF = SelectObject(mem, f);
    RECT calc{ 0, 0, 0, 0 };
    DrawTextW(mem, tip, -1, &calc, DT_CALCRECT | DT_SINGLELINE);

    int padX = Theme::S(9);
    int padY = Theme::S(5);
    int tipW = (calc.right - calc.left) + padX * 2;
    int tipH = (calc.bottom - calc.top) + padY * 2;

    RECT client{};
    GetClientRect(h, &client);
    int x = (btnR.left + btnR.right) / 2 - tipW / 2;
    if (x + tipW > client.right - Theme::S(8)) x = client.right - Theme::S(8) - tipW;
    if (x < Theme::S(8)) x = Theme::S(8);

    int y = btnR.bottom + Theme::S(6);
    if (y + tipH > client.bottom - Theme::S(4)) {
        y = btnR.top - tipH - Theme::S(6);
    }

    const auto& col = Theme::Colors();
    RECT tr{ x, y, x + tipW, y + tipH };
    HBRUSH bgBr = CreateSolidBrush(col.bar);
    HPEN bdPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB = SelectObject(mem, bgBr);
    HGDIOBJ oP = SelectObject(mem, bdPen);
    RoundRect(mem, tr.left, tr.top, tr.right + 1, tr.bottom + 1, Theme::S(6), Theme::S(6));
    SelectObject(mem, oB); SelectObject(mem, oP);
    DeleteObject(bgBr); DeleteObject(bdPen);

    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    DrawTextW(mem, tip, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_CENTER);

    SelectObject(mem, oF);
    DeleteObject(f);
}

namespace {
void DrawInfoCardShell(HDC mem, const RECT& card, const wchar_t* title, bool isNews) {
    const auto& col = Theme::Colors();
    RECT sh = card;
    OffsetRect(&sh, 0, Theme::S(1));
    HBRUSH shBr = CreateSolidBrush(col.cardShadow);
    HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB0 = SelectObject(mem, shBr);
    HGDIOBJ oP0 = SelectObject(mem, nullPen);
    RoundRect(mem, sh.left, sh.top, sh.right + 1, sh.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB0); SelectObject(mem, oP0);
    DeleteObject(shBr);

    HBRUSH cardBr = CreateSolidBrush(col.card);
    HPEN cardPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB1 = SelectObject(mem, cardBr);
    HGDIOBJ oP1 = SelectObject(mem, cardPen);
    RoundRect(mem, card.left, card.top, card.right + 1, card.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB1); SelectObject(mem, oP1);
    DeleteObject(cardBr); DeleteObject(cardPen);

    RECT tl = { card.left, card.top, card.right, card.top + Theme::S(Theme::CARD_TITLE_H) };
    Theme::FillRectColor(mem, RECT{ card.left + Theme::S(1), tl.bottom, card.right, tl.bottom + 1 }, col.cardLine);
    if (isNews) Icons::DrawInfo(mem, tl.left + Theme::S(26), (tl.top + tl.bottom) / 2, Theme::S(7), col.accentHover);
    else Icons::DrawCheck(mem, tl.left + Theme::S(26), (tl.top + tl.bottom) / 2, Theme::S(7), col.greenHover);

    HFONT tf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT tr = { tl.left + Theme::S(42), tl.top, tl.right - Theme::S(18), tl.bottom };
    DrawTextW(mem, title, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    SelectObject(mem, oTF);
    DeleteObject(tf);
}
} // namespace

void HomeView::PaintNewsCard(HDC mem, const RECT& card) const {
    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    DrawInfoCardShell(mem, card, str.newsTitle, true);

    RECT body{ card.left + Theme::S(16), card.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(12),
               card.right - Theme::S(16), card.bottom - Theme::S(10) };
    if (body.bottom <= body.top) return;

    int savedDc = SaveDC(mem);
    IntersectClipRect(mem, body.left, body.top, body.right, body.bottom);

    struct NewsItem { const wchar_t* tag; const wchar_t* title; const wchar_t* desc; COLORREF dotCol; };
    bool isTr = (Localization::CurrentLanguage() == Lang::Tr);
    const NewsItem items[3] = {
        { isTr ? L"YENİ" : L"NEW",
          isTr ? L"Yüksek Hızlı USB Yönlendirme" : L"High-Speed USB Redirection",
          isTr ? L"Uzak telefon ve servis aygıtları tek tıkla aktarılır." : L"Redirect remote phones and service devices in one click.",
          col.green },
        { isTr ? L"GÜNCEL" : L"UPDATE",
          isTr ? L"Gelişmiş Gizlilik Modu" : L"Enhanced Privacy Mode",
          isTr ? L"Karşı ekran karartma ve anlık sohbet desteği." : L"Remote screen blackout with live chat support.",
          col.accent },
        { isTr ? L"İPUCU" : L"TIP",
          isTr ? L"Özel Cihaz İsimlendirme" : L"Custom Device Naming",
          isTr ? L"Geçmiş listesinde cihazlara özel ad verebilirsiniz." : L"Rename devices in history for quick identification.",
          col.accentHover }
    };

    HFONT bf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT sf = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT tf = CreateFontW(-Theme::S(9), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    int rowH = (body.bottom - body.top) / 3;
    if (rowH < Theme::S(38)) rowH = Theme::S(38);
    HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
    SetBkMode(mem, TRANSPARENT);

    for (int i = 0; i < 3; ++i) {
        int y = body.top + i * rowH;
        if (y >= body.bottom) break;

        RECT badge{ body.left, y + Theme::S(2), body.left + Theme::S(46), y + Theme::S(18) };
        HBRUSH bBr = CreateSolidBrush(items[i].dotCol);
        HGDIOBJ ob = SelectObject(mem, bBr);
        HGDIOBJ op = SelectObject(mem, nullPen);
        RoundRect(mem, badge.left, badge.top, badge.right + 1, badge.bottom + 1, Theme::S(4), Theme::S(4));
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(bBr);

        SelectObject(mem, tf);
        SetTextColor(mem, RGB(255, 255, 255));
        DrawTextW(mem, items[i].tag, -1, &badge, DT_SINGLELINE | DT_VCENTER | DT_CENTER);

        SelectObject(mem, bf);
        SetTextColor(mem, col.text);
        RECT tr{ badge.right + Theme::S(8), y, body.right, y + Theme::S(20) };
        DrawTextW(mem, items[i].title, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        SelectObject(mem, sf);
        SetTextColor(mem, col.mute);
        RECT dr{ body.left, y + Theme::S(20), body.right, y + rowH - Theme::S(2) };
        DrawTextW(mem, items[i].desc, -1, &dr, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_END_ELLIPSIS);
    }

    DeleteObject(bf);
    DeleteObject(sf);
    DeleteObject(tf);
    RestoreDC(mem, savedDc);
}

void HomeView::PaintChangelogCard(HDC mem, const RECT& card) const {
    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    DrawInfoCardShell(mem, card, str.changelogTitle, false);

    RECT body{ card.left + Theme::S(16), card.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(12),
               card.right - Theme::S(16), card.bottom - Theme::S(12) };
    if (body.bottom <= body.top) return;

    int savedDc = SaveDC(mem);
    IntersectClipRect(mem, body.left, body.top, body.right, body.bottom);

    bool isTr = (Localization::CurrentLanguage() == Lang::Tr);
    struct LogGroup {
        const wchar_t* ver;
        const wchar_t* date;
        const wchar_t* lines[3];
        int count;
    };
    const LogGroup groups[3] = {
        { L"v2.4.0", L"16.12.2026", {
            isTr ? L"• Özel bilgisayar isimlendirme ve kalıcı kayıt" : L"• Custom computer naming and persistent storage",
            isTr ? L"• Oturum sekmesinde Ad - ID gösterimi" : L"• Name - ID display on active session tab",
            isTr ? L"• Çevrimdışı anında açılış ve kırmızı durum göstergesi" : L"• Instant offline startup and red status indicator"
        }, 3 },
        { L"v2.3.2", L"15.12.2026", {
            isTr ? L"• Beyaz, Gri ve Koyu tema desteği" : L"• Light, Gray, and Dark theme support",
            isTr ? L"• Ses ve kayıt yolu tercihlerinin hatırlanması" : L"• Persistent audio and recording path settings",
            L""
        }, 2 },
        { L"v2.3.0", L"14.12.2026", {
            isTr ? L"• Tek dosya içinde gömülü USB sürücü kurulumu" : L"• Embedded single-exe USB driver installer",
            isTr ? L"• MP4 oturum video ve ses kaydı" : L"• MP4 session video & audio recording",
            L""
        }, 2 }
    };

    HFONT vf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT df = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    SetBkMode(mem, TRANSPARENT);
    HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
    int y = body.top;

    for (int g = 0; g < 3; ++g) {
        if (y >= body.bottom) break;
        RECT vPill{ body.left, y, body.left + Theme::S(52), y + Theme::S(20) };
        HBRUSH pBr = CreateSolidBrush(col.input);
        HPEN pPen = CreatePen(PS_SOLID, 1, col.cardLine);
        HGDIOBJ ob = SelectObject(mem, pBr);
        HGDIOBJ op = SelectObject(mem, pPen);
        RoundRect(mem, vPill.left, vPill.top, vPill.right + 1, vPill.bottom + 1, Theme::S(5), Theme::S(5));
        SelectObject(mem, ob); SelectObject(mem, op);
        DeleteObject(pBr); DeleteObject(pPen);

        SelectObject(mem, vf);
        SetTextColor(mem, col.accentHover);
        DrawTextW(mem, groups[g].ver, -1, &vPill, DT_SINGLELINE | DT_VCENTER | DT_CENTER);

        SelectObject(mem, df);
        SetTextColor(mem, col.mute);
        RECT dRect{ vPill.right + Theme::S(8), y, body.right, y + Theme::S(20) };
        DrawTextW(mem, groups[g].date, -1, &dRect, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        y += Theme::S(24);
        SetTextColor(mem, col.text);
        for (int l = 0; l < groups[g].count; ++l) {
            if (y >= body.bottom) break;
            RECT lr{ body.left + Theme::S(4), y, body.right, y + Theme::S(18) };
            DrawTextW(mem, groups[g].lines[l], -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            y += Theme::S(18);
        }
        y += Theme::S(8);
    }

    (void)nullPen;
    DeleteObject(vf);
    DeleteObject(df);
    RestoreDC(mem, savedDc);
}

void HomeView::PaintSystemCard(HDC mem, const RECT& card) const {
    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    DrawInfoCardShell(mem, card, str.sysInfoTitle, true);

    RECT body{ card.left + Theme::S(16), card.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(12),
               card.right - Theme::S(16), card.bottom - Theme::S(10) };
    if (body.bottom <= body.top) return;

    int savedDc = SaveDC(mem);
    IntersectClipRect(mem, body.left, body.top, body.right, body.bottom);

    wchar_t compName[64] = L"PC";
    DWORD cch = 63;
    GetComputerNameW(compName, &cch);

    bool isTr = (Localization::CurrentLanguage() == Lang::Tr);
    struct StatRow { const wchar_t* label; const wchar_t* val; COLORREF valCol; };
    const StatRow rows[4] = {
        { isTr ? L"Bu Bilgisayar" : L"This Computer", compName, col.text },
        { isTr ? L"Sunucu Durumu" : L"Server Status",
          m_serverOnline ? (isTr ? L"Çevrimiçi" : L"Online") : (isTr ? L"Çevrimdışı" : L"Offline"),
          m_serverOnline ? col.greenHover : RGB(239, 68, 68) },
        { isTr ? L"USB Motoru" : L"USB Engine",
          isTr ? L"Hazır (Gömülü)" : L"Ready (Embedded)", col.accentHover },
        { isTr ? L"Sürüm" : L"Version", L"RemoteDesk v2.4.0", col.mute }
    };

    HFONT lf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT vf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    SetBkMode(mem, TRANSPARENT);
    int rowH = (body.bottom - body.top) / 4;
    if (rowH < Theme::S(26)) rowH = Theme::S(26);
    int midX = body.left + (body.right - body.left) / 2 - Theme::S(10);

    for (int i = 0; i < 4; ++i) {
        int y = body.top + i * rowH;
        if (y >= body.bottom) break;
        if (i > 0) {
            Theme::FillRectColor(mem, RECT{ body.left, y, body.right, y + 1 }, col.cardLine);
        }
        SelectObject(mem, lf);
        SetTextColor(mem, col.mute);
        RECT lr{ body.left, y, midX, y + rowH };
        DrawTextW(mem, rows[i].label, -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        SelectObject(mem, vf);
        SetTextColor(mem, rows[i].valCol);
        RECT vr{ midX + Theme::S(6), y, body.right, y + rowH };
        DrawTextW(mem, rows[i].val, -1, &vr, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
    }

    DeleteObject(lf);
    DeleteObject(vf);
    RestoreDC(mem, savedDc);
}

void HomeView::PaintTipsCard(HDC mem, const RECT& card) const {
    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    DrawInfoCardShell(mem, card, str.tipsTitle, false);

    RECT body{ card.left + Theme::S(16), card.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(12),
               card.right - Theme::S(16), card.bottom - Theme::S(12) };
    if (body.bottom <= body.top) return;

    int savedDc = SaveDC(mem);
    IntersectClipRect(mem, body.left, body.top, body.right, body.bottom);

    bool isTr = (Localization::CurrentLanguage() == Lang::Tr);
    struct TipItem { const wchar_t* title; const wchar_t* desc; };
    const TipItem tips[4] = {
        { isTr ? L"Dosya Aktarımı (Ctrl+C / Ctrl+V)" : L"File Transfer (Ctrl+C / Ctrl+V)",
          isTr ? L"Klasör veya büyük dosyaları doğrudan kopyalayıp yapıştırın." : L"Copy and paste folders or large files directly." },
        { isTr ? L"USB Cihaz Yönlendirme" : L"USB Device Redirection",
          isTr ? L"Sağ panelden karşı bilgisayardaki USB aygıtlarını bağlayın." : L"Attach remote USB devices from the side panel." },
        { isTr ? L"Gizlilik Modu" : L"Privacy Mode",
          isTr ? L"Çalışırken karşı tarafın ekranını ve girişini kilitleyin." : L"Black out remote screen and lock local input." },
        { isTr ? L"Oturum Kaydı (MP4)" : L"Session Recording (MP4)",
          isTr ? L"Üst bardaki Kaydet butonuyla sesli video kaydı alın." : L"Record session video and audio from the top bar." }
    };

    HFONT tf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT df = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    SetBkMode(mem, TRANSPARENT);
    int y = body.top;
    for (int i = 0; i < 4; ++i) {
        if (y >= body.bottom) break;
        SelectObject(mem, tf);
        SetTextColor(mem, col.text);
        RECT tr{ body.left, y, body.right, y + Theme::S(18) };
        DrawTextW(mem, tips[i].title, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        y += Theme::S(18);

        if (y >= body.bottom) break;
        SelectObject(mem, df);
        SetTextColor(mem, col.mute);
        RECT dr{ body.left, y, body.right, y + Theme::S(18) };
        DrawTextW(mem, tips[i].desc, -1, &dr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        y += Theme::S(26);
    }

    DeleteObject(tf);
    DeleteObject(df);
    RestoreDC(mem, savedDc);
}

bool HomeView::IsClickableAt(HWND h, int x, int y) const {
    POINT p = { x, y };
    if (IsCopyEnabled() && InRect(CopyBtnRect(h), p)) return true;
    if (IsCopyEnabled() && InRect(InlineCopyRect(h), p)) return true;
    if (HasRemoteInput() && InRect(InlineClearRect(h), p)) return true;
    if (IsRemoteIdComplete() && InRect(ConnectBtnRect(h), p)) return true;

    RECT cards[2] = { Card3Rect(h), Card4Rect(h) };
    for (int c = 0; c < 2; ++c) {
        const auto& list = (c == 0) ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
        RECT listR = HistoryListRect(cards[c]);
        if (!InRect(listR, p)) continue;
        int totalCount = static_cast<int>(list.size());
        int scroll = (c == 0) ? m_scrollOut : m_scrollIn;
        int rowH = Theme::S(48);
        int vis = (listR.bottom - listR.top) / rowH;
        if (vis < 1) vis = 1;
        bool hasScrollbar = (totalCount > vis);
        if (hasScrollbar) {
            RECT thumb = HistoryScrollThumbRect(listR, totalCount, scroll);
            InflateRect(&thumb, Theme::S(3), 0);
            if (InRect(thumb, p)) return true;
        }
        int maxVis = (listR.bottom - listR.top) / rowH + 1;
        for (int vi = 0; vi < maxVis; ++vi) {
            int idx = scroll + vi;
            if (idx < 0 || idx >= totalCount) break;
            RECT rr = HistoryRowRect(listR, vi, hasScrollbar);
            if (rr.bottom > listR.bottom) break;
            if (InRect(rr, p)) return true;
        }
    }
    return false;
}

bool HomeView::OnMouseMove(HWND h, int x, int y) {
    POINT cp = { x, y };
    bool changed = false;

    if (m_dragScrollCard >= 0) {
        bool isOut = (m_dragScrollCard == 0);
        const auto& list = isOut ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
        RECT listR = HistoryListRect(isOut ? Card3Rect(h) : Card4Rect(h));
        int totalCount = static_cast<int>(list.size());
        int rowH = Theme::S(48);
        int vis = (listR.bottom - listR.top) / rowH;
        if (vis < 1) vis = 1;
        int maxS = totalCount - vis;
        if (maxS > 0) {
            int trackTop = listR.top + Theme::S(2);
            int trackBot = listR.bottom - Theme::S(2);
            int trackH = trackBot - trackTop;
            int thumbH = MulDiv(trackH, vis, totalCount);
            if (thumbH < Theme::S(22)) thumbH = Theme::S(22);
            if (thumbH > trackH) thumbH = trackH;
            int maxTop = trackH - thumbH;
            if (maxTop > 0) {
                int dy = y - m_dragScrollStartY;
                int newIdx = m_dragScrollStartIdx + MulDiv(dy, maxS, maxTop);
                if (newIdx < 0) newIdx = 0;
                if (newIdx > maxS) newIdx = maxS;
                int& scrollRef = isOut ? m_scrollOut : m_scrollIn;
                if (newIdx != scrollRef) {
                    scrollRef = newIdx;
                    changed = true;
                }
            }
        }
        return changed;
    }

    bool hc = IsCopyEnabled() && InRect(CopyBtnRect(h), cp);
    if (hc != m_hoverCopy) { m_hoverCopy = hc; changed = true; }

    bool hic = IsCopyEnabled() && InRect(InlineCopyRect(h), cp);
    if (hic != m_hoverInlineCopy) { m_hoverInlineCopy = hic; changed = true; }

    bool hcl = HasRemoteInput() && InRect(InlineClearRect(h), cp);
    if (hcl != m_hoverClear) { m_hoverClear = hcl; changed = true; }

    bool hcn = IsRemoteIdComplete() && InRect(ConnectBtnRect(h), cp);
    if (hcn != m_hoverConnect) { m_hoverConnect = hcn; changed = true; }

    int hScrollCard = -1;
    int hCard = -1, hRow = -1, hSub = 0;
    RECT cards[2] = { Card3Rect(h), Card4Rect(h) };
    for (int c = 0; c < 2; ++c) {
        const auto& list = (c == 0) ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
        RECT listR = HistoryListRect(cards[c]);
        if (!InRect(listR, cp)) continue;
        int totalCount = static_cast<int>(list.size());
        int scroll = (c == 0) ? m_scrollOut : m_scrollIn;
        int rowH = Theme::S(48);
        int vis = (listR.bottom - listR.top) / rowH;
        if (vis < 1) vis = 1;
        bool hasScrollbar = (totalCount > vis);
        if (hasScrollbar) {
            RECT thumb = HistoryScrollThumbRect(listR, totalCount, scroll);
            RECT hitThumb = thumb;
            InflateRect(&hitThumb, Theme::S(3), 0);
            if (InRect(hitThumb, cp)) {
                hScrollCard = c;
                break;
            }
        }
        int maxVis = (listR.bottom - listR.top) / rowH + 1;
        for (int vi = 0; vi < maxVis; ++vi) {
            int idx = scroll + vi;
            if (idx < 0 || idx >= totalCount) break;
            RECT rr = HistoryRowRect(listR, vi, hasScrollbar);
            if (rr.bottom > listR.bottom) break;
            if (InRect(rr, cp)) {
                hCard = c;
                hRow = idx;
                if (InRect(HistoryConnectBtnRect(rr), cp)) hSub = 1;
                else if (InRect(HistoryRemoveBtnRect(rr), cp)) hSub = 2;
                else if (c == 1 && InRect(HistoryAutoBtnRect(rr), cp)) hSub = 3;
                else if (InRect(HistoryRenameBtnRect(rr, c == 0), cp)) hSub = 4;
                break;
            }
        }
        if (hCard >= 0 || hScrollCard >= 0) break;
    }
    if (hScrollCard != m_hoverScrollCard) {
        m_hoverScrollCard = hScrollCard;
        changed = true;
    }
    if (hCard != m_hoverHistCard || hRow != m_hoverHistRow || hSub != m_hoverHistSub) {
        m_hoverHistCard = hCard;
        m_hoverHistRow = hRow;
        m_hoverHistSub = hSub;
        changed = true;
    }

    UpdateTooltip(h, nullptr);
    return changed;
}

void HomeView::OnMouseLeave() {
    if (m_editRemote) UpdateTooltip(GetParent(m_editRemote), nullptr);
    m_hoverCopy = false;
    m_hoverInlineCopy = false;
    m_hoverClear = false;
    m_hoverConnect = false;
    m_hoverScrollCard = -1;
    m_hoverHistCard = -1;
    m_hoverHistRow = -1;
    m_hoverHistSub = 0;
}

bool HomeView::OnLButtonDown(HWND h, int x, int y) {
    if (m_editRename && IsWindowVisible(m_editRename)) {
        CommitRename(h);
    }
    POINT pp = { x, y };
    if (IsCopyEnabled() && InRect(CopyBtnRect(h), pp)) {
        m_downCopy = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (IsCopyEnabled() && InRect(InlineCopyRect(h), pp)) {
        m_downInlineCopy = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (HasRemoteInput() && InRect(InlineClearRect(h), pp)) {
        m_downClear = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (IsRemoteIdComplete() && InRect(ConnectBtnRect(h), pp)) {
        m_downConnect = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT cards[2] = { Card3Rect(h), Card4Rect(h) };
    for (int c = 0; c < 2; ++c) {
        const auto& list = (c == 0) ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
        RECT listR = HistoryListRect(cards[c]);
        if (!InRect(listR, pp)) continue;
        int totalCount = static_cast<int>(list.size());
        int rowH = Theme::S(48);
        int vis = (listR.bottom - listR.top) / rowH;
        if (vis < 1) vis = 1;
        if (totalCount > vis) {
            int& scrollRef = (c == 0) ? m_scrollOut : m_scrollIn;
            RECT thumb = HistoryScrollThumbRect(listR, totalCount, scrollRef);
            RECT hitThumb = thumb;
            InflateRect(&hitThumb, Theme::S(3), 0);
            if (InRect(hitThumb, pp)) {
                m_dragScrollCard = c;
                m_dragScrollStartY = y;
                m_dragScrollStartIdx = scrollRef;
                SetCapture(h);
                InvalidateRect(h, nullptr, FALSE);
                return true;
            }
            if (pp.x >= listR.right - Theme::S(8)) {
                int maxS = totalCount - vis;
                if (pp.y < thumb.top) scrollRef -= vis;
                else if (pp.y > thumb.bottom) scrollRef += vis;
                if (scrollRef < 0) scrollRef = 0;
                if (scrollRef > maxS) scrollRef = maxS;
                InvalidateRect(h, nullptr, FALSE);
                return true;
            }
        }
    }
    if (m_hoverHistCard >= 0 && m_hoverHistRow >= 0) {
        m_downHistCard = m_hoverHistCard;
        m_downHistRow = m_hoverHistRow;
        m_downHistSub = m_hoverHistSub;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    return false;
}

void HomeView::OnLButtonUp(HWND h, int x, int y) {
    if (m_dragScrollCard >= 0) {
        m_dragScrollCard = -1;
        return;
    }
    POINT up = { x, y };
    if (IsCopyEnabled() &&
        ((m_downCopy && InRect(CopyBtnRect(h), up)) ||
         (m_downInlineCopy && InRect(InlineCopyRect(h), up)))) {
        ClipboardHelper::CopyText(h, m_myId.c_str());
        m_copied = true;
        SetTimer(h, TIMER_COPY_FEEDBACK, 1500, nullptr);
    }
    if (HasRemoteInput() && m_downClear && InRect(InlineClearRect(h), up)) {
        SetWindowTextW(m_editRemote, L"");
        SetFocus(m_editRemote);
        m_hoverClear = false;
        RECT c2 = Card2Rect(h);
        InvalidateRect(h, &c2, FALSE);
    }
    if (IsRemoteIdComplete() && m_downConnect && InRect(ConnectBtnRect(h), up)) {
        m_connectRequested = true;
    }
    if (m_downHistCard >= 0 && m_downHistRow >= 0 &&
        m_downHistCard == m_hoverHistCard && m_downHistRow == m_hoverHistRow && m_downHistSub == m_hoverHistSub) {
        bool isOutgoing = (m_downHistCard == 0);
        const auto& list = isOutgoing ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
        if (m_downHistRow < static_cast<int>(list.size())) {
            std::string rawId = list[m_downHistRow].rawId;
            if (m_downHistSub == 2) {
                const auto& str = Localization::Strings();
                if (MessageBoxW(h, str.confirmRemoveHistoryMsg, str.confirmRemoveHistoryTitle, MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    ConnectionHistory::Remove(isOutgoing, rawId);
                    m_hoverHistRow = -1;
                }
            } else if (m_downHistSub == 3 && !isOutgoing) {
                ConnectionHistory::ToggleAutoAccept(rawId);
            } else if (m_downHistSub == 4) {
                StartRename(h, isOutgoing, m_downHistRow);
            } else {
                std::wstring fmt = ConnectionHistory::FormatId(rawId);
                if (m_editRemote) {
                    SetWindowTextW(m_editRemote, fmt.c_str());
                    SendMessageW(m_editRemote, EM_SETSEL, fmt.size(), fmt.size());
                }
                if (m_downHistSub == 1) {
                    m_connectRequested = true;
                }
            }
        }
    }
    m_downCopy = false;
    m_downInlineCopy = false;
    m_downClear = false;
    m_downConnect = false;
    m_downHistCard = -1;
    m_downHistRow = -1;
    m_downHistSub = 0;
}

bool HomeView::OnLButtonDblClk(HWND h, int x, int y) {
    POINT p = { x, y };
    RECT c3 = Card3Rect(h);
    RECT listR = HistoryListRect(c3);
    if (!InRect(listR, p)) return false;

    const auto& list = ConnectionHistory::Outgoing();
    int totalCount = static_cast<int>(list.size());
    int rowH = Theme::S(48);
    int vis = (listR.bottom - listR.top) / rowH;
    if (vis < 1) vis = 1;
    bool hasScrollbar = (totalCount > vis);
    int maxVis = (listR.bottom - listR.top) / rowH + 1;

    for (int vi = 0; vi < maxVis; ++vi) {
        int idx = m_scrollOut + vi;
        if (idx < 0 || idx >= totalCount) break;
        RECT rr = HistoryRowRect(listR, vi, hasScrollbar);
        if (rr.bottom > listR.bottom) break;
        if (InRect(rr, p)) {
            if (InRect(HistoryConnectBtnRect(rr), p) ||
                InRect(HistoryRemoveBtnRect(rr), p) ||
                InRect(HistoryRenameBtnRect(rr, true), p)) {
                return false;
            }
            std::wstring fmt = ConnectionHistory::FormatId(list[idx].rawId);
            if (m_editRemote) {
                SetWindowTextW(m_editRemote, fmt.c_str());
                SendMessageW(m_editRemote, EM_SETSEL, fmt.size(), fmt.size());
            }
            m_connectRequested = true;
            return true;
        }
    }
    return false;
}

bool HomeView::OnMouseWheel(HWND h, int x, int y, short delta) {
    if (m_editRename && IsWindowVisible(m_editRename)) {
        CommitRename(h);
    }
    POINT p = { x, y };
    RECT c3 = Card3Rect(h);
    RECT c4 = Card4Rect(h);
    int rowH = Theme::S(48);
    if (InRect(c3, p)) {
        RECT lr = HistoryListRect(c3);
        int vis = (lr.bottom - lr.top) / rowH;
        if (vis < 1) vis = 1;
        int maxS = static_cast<int>(ConnectionHistory::Outgoing().size()) - vis;
        if (maxS < 0) maxS = 0;
        int prev = m_scrollOut;
        m_scrollOut += (delta > 0) ? -1 : 1;
        if (m_scrollOut < 0) m_scrollOut = 0;
        if (m_scrollOut > maxS) m_scrollOut = maxS;
        return m_scrollOut != prev;
    }
    if (InRect(c4, p)) {
        RECT lr = HistoryListRect(c4);
        int vis = (lr.bottom - lr.top) / rowH;
        if (vis < 1) vis = 1;
        int maxS = static_cast<int>(ConnectionHistory::Incoming().size()) - vis;
        if (maxS < 0) maxS = 0;
        int prev = m_scrollIn;
        m_scrollIn += (delta > 0) ? -1 : 1;
        if (m_scrollIn < 0) m_scrollIn = 0;
        if (m_scrollIn > maxS) m_scrollIn = maxS;
        return m_scrollIn != prev;
    }
    return false;
}

bool HomeView::TryGetConnectTarget(std::wstring& outFormattedId, std::string& outRawId) const {
    if (!m_editRemote || !IsRemoteIdComplete()) return false;

    wchar_t buf[32] = { 0 };
    GetWindowTextW(m_editRemote, buf, 31);
    outFormattedId = buf;
    outRawId.clear();
    for (int i = 0; buf[i]; ++i) {
        if (buf[i] >= L'0' && buf[i] <= L'9') {
            outRawId.push_back(static_cast<char>(buf[i]));
        }
    }
    return outRawId.size() == 9;
}

bool HomeView::TakeConnectRequest(std::wstring& outFormattedId, std::string& outRawId) {
    if (!m_connectRequested) return false;
    m_connectRequested = false;
    return TryGetConnectTarget(outFormattedId, outRawId);
}

void HomeView::OnTimer(HWND h, UINT_PTR timerId) {
    if (timerId == TIMER_COPY_FEEDBACK) {
        KillTimer(h, TIMER_COPY_FEEDBACK);
        m_copied = false;
        InvalidateRect(h, nullptr, FALSE);
    }
}

bool HomeView::OnCommand(HWND h, WPARAM wp, LPARAM lp) {
    if ((HWND)lp == m_editRename && HIWORD(wp) == EN_KILLFOCUS) {
        CommitRename(h);
        return true;
    }
    if ((HWND)lp == m_editRemote && (HIWORD(wp) == EN_CHANGE || HIWORD(wp) == EN_UPDATE)) {
        wchar_t buf[64] = { 0 };
        GetWindowTextW(m_editRemote, buf, 63);

        wchar_t digits[16] = { 0 };
        int n = 0;
        for (int i = 0; buf[i] && n < 9; ++i) {
            if (buf[i] >= L'0' && buf[i] <= L'9') digits[n++] = buf[i];
        }
        digits[n] = 0;

        wchar_t out[24] = { 0 };
        int k = 0;
        for (int i = 0; i < n; ++i) {
            if (i > 0 && i % 3 == 0) out[k++] = L' ';
            out[k++] = digits[i];
        }
        out[k] = 0;

        if (wcscmp(buf, out) != 0) {
            SendMessageW(m_editRemote, WM_SETTEXT, 0, (LPARAM)out);
            SendMessageW(m_editRemote, EM_SETSEL, k, k);
        }
        RECT clr = InlineClearRect(h);
        InvalidateRect(h, &clr, FALSE);
        RECT brc = ConnectBtnRect(h);
        InvalidateRect(h, &brc, FALSE);
        return true;
    }
    return false;
}

LRESULT HomeView::OnCtlColorEdit(HDC edc) {
    const auto& col = Theme::Colors();
    SetTextColor(edc, col.text);
    SetBkColor(edc, col.input);
    if (!m_editBrush || m_editBrushColor != col.input) {
        if (m_editBrush) DeleteObject(m_editBrush);
        m_editBrush = CreateSolidBrush(col.input);
        m_editBrushColor = col.input;
    }
    return (LRESULT)m_editBrush;
}

void HomeView::StartRename(HWND parent, bool isOutgoing, int rowIdx) {
    if (!m_editRename) return;
    const auto& list = isOutgoing ? ConnectionHistory::Outgoing() : ConnectionHistory::Incoming();
    if (rowIdx < 0 || rowIdx >= static_cast<int>(list.size())) return;

    int scroll = isOutgoing ? m_scrollOut : m_scrollIn;
    int vi = rowIdx - scroll;
    if (vi < 0) return;

    RECT card = isOutgoing ? Card3Rect(parent) : Card4Rect(parent);
    RECT listR = HistoryListRect(card);
    int rowH = Theme::S(48);
    int vis = (listR.bottom - listR.top) / rowH;
    if (vis < 1) vis = 1;
    bool hasScrollbar = (static_cast<int>(list.size()) > vis);
    RECT rr = HistoryRowRect(listR, vi, hasScrollbar);
    RECT rnb = HistoryRenameBtnRect(rr, isOutgoing);

    int x = rr.left + Theme::S(14);
    int y = rr.top + Theme::S(5);
    int w = (rnb.left - Theme::S(6)) - x;
    int h = Theme::S(22);
    if (w < Theme::S(60)) return;

    m_renameOutgoing = isOutgoing;
    m_renameRawId = list[rowIdx].rawId;
    const std::wstring& cur = list[rowIdx].name;

    MoveWindow(m_editRename, x, y, w, h, TRUE);
    SetWindowTextW(m_editRename, cur.c_str());
    ShowWindow(m_editRename, SW_SHOW);
    SetFocus(m_editRename);
    SendMessageW(m_editRename, EM_SETSEL, 0, -1);
}

void HomeView::CommitRename(HWND parent) {
    if (!m_editRename || !IsWindowVisible(m_editRename)) return;
    wchar_t buf[64] = { 0 };
    GetWindowTextW(m_editRename, buf, 63);
    std::string rawId = m_renameRawId;
    bool isOut = m_renameOutgoing;
    m_renameRawId.clear();
    ShowWindow(m_editRename, SW_HIDE);
    if (!rawId.empty()) {
        ConnectionHistory::Rename(isOut, rawId, buf);
    }
    if (parent) InvalidateRect(parent, nullptr, FALSE);
}

void HomeView::CancelRename(HWND parent) {
    if (!m_editRename || !IsWindowVisible(m_editRename)) return;
    m_renameRawId.clear();
    ShowWindow(m_editRename, SW_HIDE);
    if (parent) InvalidateRect(parent, nullptr, FALSE);
}
