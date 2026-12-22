#include "SettingsView.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include "../core/SettingsStore.h"
#include "../ui/Icons.h"
#include <shlobj.h>
#include <cwchar>

RECT SettingsView::CardRect(HWND h) const {
    (void)h;
    int margin = Theme::S(24);
    int top = Theme::S(Theme::BAR_H) + margin;
    int cw = Theme::S(420);
    int ch = Theme::S(326);
    return RECT{ margin, top, margin + cw, top + ch };
}

RECT SettingsView::TitleRect(HWND h) const {
    RECT c = CardRect(h);
    return RECT{ c.left, c.top, c.right, c.top + Theme::S(Theme::CARD_TITLE_H) };
}

RECT SettingsView::LangBtnRect(HWND h, int index) const {
    RECT c = CardRect(h);
    int pad = Theme::S(18);
    int gap = Theme::S(12);
    int top = c.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(42);
    int btnH = Theme::S(Theme::BTN_H);
    int availW = (c.right - c.left) - pad * 2 - gap;
    int btnW = availW / 2;
    int left = c.left + pad + index * (btnW + gap);
    return RECT{ left, top, left + btnW, top + btnH };
}

RECT SettingsView::ThemeBtnRect(HWND h, int index) const {
    RECT c = CardRect(h);
    int pad = Theme::S(18);
    int gap = Theme::S(10);
    int top = c.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(124);
    int btnH = Theme::S(Theme::BTN_H);
    int availW = (c.right - c.left) - pad * 2 - gap * 2;
    int btnW = availW / 3;
    int left = c.left + pad + index * (btnW + gap);
    return RECT{ left, top, left + btnW, top + btnH };
}

RECT SettingsView::BrowseBtnRect(HWND h) const {
    RECT c = CardRect(h);
    int pad = Theme::S(18);
    int bw = Theme::S(86);
    int top = c.top + Theme::S(Theme::CARD_TITLE_H) + Theme::S(206);
    int btnH = Theme::S(Theme::BTN_H);
    return RECT{ c.right - pad - bw, top, c.right - pad, top + btnH };
}

RECT SettingsView::RecordPathBoxRect(HWND h) const {
    RECT c = CardRect(h);
    RECT bb = BrowseBtnRect(h);
    int pad = Theme::S(18);
    int gap = Theme::S(8);
    return RECT{ c.left + pad, bb.top, bb.left - gap, bb.bottom };
}

void SettingsView::DrawOptionBtn(HDC mem, RECT br, const wchar_t* label, bool selected, bool hovered, bool pressed, HFONT font) const {
    const auto& col = Theme::Colors();
    if (pressed) OffsetRect(&br, 0, Theme::S(1));

    COLORREF bg = selected
        ? (pressed ? col.accentDown : (hovered ? col.accentHover : col.accent))
        : (pressed ? col.bar : (hovered ? col.hover : col.input));
    COLORREF border = selected ? bg : col.cardLine;
    COLORREF fg = selected ? RGB(255, 255, 255) : col.text;

    HBRUSH bBr = CreateSolidBrush(bg);
    HPEN bPen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(mem, bBr);
    HGDIOBJ op = SelectObject(mem, bPen);
    RoundRect(mem, br.left, br.top, br.right + 1, br.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, ob); SelectObject(mem, op);
    DeleteObject(bBr); DeleteObject(bPen);

    HGDIOBJ of = SelectObject(mem, font);
    SetTextColor(mem, fg);
    if (selected) {
        SIZE sz{};
        GetTextExtentPoint32W(mem, label, (int)wcslen(label), &sz);
        int iconSz = Theme::S(12), gap = Theme::S(6);
        int startX = br.left + ((br.right - br.left) - (iconSz + gap + sz.cx)) / 2;
        int cy = (br.top + br.bottom) / 2;
        Icons::DrawCheck(mem, startX + iconSz / 2, cy, Theme::S(5), fg);
        RECT tr = { startX + iconSz + gap, br.top, br.right, br.bottom };
        DrawTextW(mem, label, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    } else {
        DrawTextW(mem, label, -1, &br, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    SelectObject(mem, of);
}

void SettingsView::Paint(HWND h, HDC mem) const {
    const auto& str = Localization::Strings();
    const auto& col = Theme::Colors();
    RECT card = CardRect(h);

    // Shadow
    RECT sh = card;
    OffsetRect(&sh, 0, Theme::S(1));
    HBRUSH shBr = CreateSolidBrush(col.cardShadow);
    HPEN shPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB0 = SelectObject(mem, shBr);
    HGDIOBJ oP0 = SelectObject(mem, shPen);
    RoundRect(mem, sh.left, sh.top, sh.right + 1, sh.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB0); SelectObject(mem, oP0);
    DeleteObject(shBr);

    // Card background + border
    HBRUSH cardBr = CreateSolidBrush(col.card);
    HPEN cardPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB1 = SelectObject(mem, cardBr);
    HGDIOBJ oP1 = SelectObject(mem, cardPen);
    RoundRect(mem, card.left, card.top, card.right + 1, card.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB1); SelectObject(mem, oP1);
    DeleteObject(cardBr); DeleteObject(cardPen);

    // Title + divider line
    RECT tl = TitleRect(h);
    Theme::FillRectColor(mem, RECT{ card.left + Theme::S(1), tl.bottom, card.right, tl.bottom + 1 }, col.cardLine);

    Icons::DrawGear(mem, tl.left + Theme::S(26), (tl.top + tl.bottom) / 2, Theme::S(7), col.accentHover);
    HFONT tf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oTF = SelectObject(mem, tf);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT tr = tl; tr.left += Theme::S(42); tr.right -= Theme::S(18);
    DrawTextW(mem, str.settingsTitle, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oTF);
    DeleteObject(tf);

    HFONT lf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT bf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    // Language section
    HGDIOBJ oLF = SelectObject(mem, lf);
    SetTextColor(mem, col.mute);
    RECT lr = { card.left + Theme::S(18), tl.bottom + Theme::S(14), card.right - Theme::S(18), tl.bottom + Theme::S(36) };
    DrawTextW(mem, str.languageLabel, -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oLF);

    const wchar_t* langLabels[2] = { str.langEnglish, str.langTurkish };
    int activeLang = (Localization::CurrentLanguage() == Lang::Tr) ? 1 : 0;
    for (int i = 0; i < 2; ++i) {
        DrawOptionBtn(mem, LangBtnRect(h, i), langLabels[i], i == activeLang, m_hoverLang == i, m_downLang == i && m_hoverLang == i, bf);
    }

    // Theme section
    oLF = SelectObject(mem, lf);
    SetTextColor(mem, col.mute);
    RECT thr = { card.left + Theme::S(18), tl.bottom + Theme::S(96), card.right - Theme::S(18), tl.bottom + Theme::S(118) };
    DrawTextW(mem, str.themeLabel, -1, &thr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oLF);

    const wchar_t* themeLabels[3] = { str.themeDark, str.themeLight, str.themeGray };
    int activeTheme = static_cast<int>(Theme::CurrentTheme());
    for (int i = 0; i < 3; ++i) {
        DrawOptionBtn(mem, ThemeBtnRect(h, i), themeLabels[i], i == activeTheme, m_hoverTheme == i, m_downTheme == i && m_hoverTheme == i, bf);
    }

    // Recording Path section
    oLF = SelectObject(mem, lf);
    SetTextColor(mem, col.mute);
    RECT rpr = { card.left + Theme::S(18), tl.bottom + Theme::S(178), card.right - Theme::S(18), tl.bottom + Theme::S(200) };
    DrawTextW(mem, str.recordPathLabel, -1, &rpr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SelectObject(mem, oLF);

    RECT pb = RecordPathBoxRect(h);
    HBRUSH pBr = CreateSolidBrush(col.input);
    HPEN pPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ opB = SelectObject(mem, pBr);
    HGDIOBJ opP = SelectObject(mem, pPen);
    RoundRect(mem, pb.left, pb.top, pb.right + 1, pb.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, opB); SelectObject(mem, opP);
    DeleteObject(pBr); DeleteObject(pPen);

    std::wstring recPath = SettingsStore::EffectiveRecordPath();
    oLF = SelectObject(mem, lf);
    SetTextColor(mem, col.text);
    RECT ptr = { pb.left + Theme::S(10), pb.top, pb.right - Theme::S(10), pb.bottom };
    DrawTextW(mem, recPath.c_str(), -1, &ptr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_PATH_ELLIPSIS);
    SelectObject(mem, oLF);

    DrawOptionBtn(mem, BrowseBtnRect(h), str.btnBrowse, false, m_hoverBrowse, m_downBrowse && m_hoverBrowse, bf);

    DeleteObject(lf);
    DeleteObject(bf);
}

bool SettingsView::IsClickableAt(HWND h, int x, int y) const {
    POINT p = { x, y };
    return InRect(LangBtnRect(h, 0), p) || InRect(LangBtnRect(h, 1), p)
        || InRect(ThemeBtnRect(h, 0), p) || InRect(ThemeBtnRect(h, 1), p) || InRect(ThemeBtnRect(h, 2), p)
        || InRect(BrowseBtnRect(h), p);
}

bool SettingsView::OnMouseMove(HWND h, int x, int y) {
    POINT p = { x, y };
    int hovL = -1;
    if (InRect(LangBtnRect(h, 0), p)) hovL = 0;
    else if (InRect(LangBtnRect(h, 1), p)) hovL = 1;

    int hovT = -1;
    if (InRect(ThemeBtnRect(h, 0), p)) hovT = 0;
    else if (InRect(ThemeBtnRect(h, 1), p)) hovT = 1;
    else if (InRect(ThemeBtnRect(h, 2), p)) hovT = 2;

    bool hovB = InRect(BrowseBtnRect(h), p);

    bool changed = (hovL != m_hoverLang) || (hovT != m_hoverTheme) || (hovB != m_hoverBrowse);
    m_hoverLang = hovL;
    m_hoverTheme = hovT;
    m_hoverBrowse = hovB;
    return changed;
}

void SettingsView::OnMouseLeave() {
    m_hoverLang = -1;
    m_hoverTheme = -1;
    m_hoverBrowse = false;
}

bool SettingsView::OnLButtonDown(HWND h, int x, int y) {
    POINT p = { x, y };
    for (int i = 0; i < 2; ++i) {
        if (InRect(LangBtnRect(h, i), p)) {
            m_downLang = i;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (InRect(ThemeBtnRect(h, i), p)) {
            m_downTheme = i;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
    }
    if (InRect(BrowseBtnRect(h), p)) {
        m_downBrowse = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    return false;
}

void SettingsView::OnLButtonUp(HWND h, int x, int y) {
    POINT p = { x, y };
    if (m_downLang >= 0 && InRect(LangBtnRect(h, m_downLang), p)) {
        Lang next = (m_downLang == 1) ? Lang::Tr : Lang::En;
        Localization::SetLanguage(next);
        SettingsStore::SaveLanguage(next);
    }
    if (m_downTheme >= 0 && InRect(ThemeBtnRect(h, m_downTheme), p)) {
        AppTheme next = (m_downTheme == 1) ? AppTheme::Light : (m_downTheme == 2 ? AppTheme::Gray : AppTheme::Dark);
        Theme::SetTheme(next);
        SettingsStore::SaveTheme(next);
    }
    if (m_downBrowse && InRect(BrowseBtnRect(h), p)) {
        BROWSEINFOW bi{};
        bi.hwndOwner = h;
        bi.lpszTitle = Localization::Strings().recordPathLabel;
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (pidl) {
            wchar_t chosen[MAX_PATH] = { 0 };
            if (SHGetPathFromIDListW(pidl, chosen) && chosen[0]) {
                SettingsStore::SaveRecordPath(chosen);
            }
            CoTaskMemFree(pidl);
        }
    }
    m_downLang = -1;
    m_downTheme = -1;
    m_downBrowse = false;
}
