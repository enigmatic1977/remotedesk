#include "StatusBar.h"
#include "../core/Theme.h"
#include <cmath>

COLORREF StatusBar::LerpColor(COLORREF a, COLORREF b, double t) {
    int r = static_cast<int>(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t);
    int g = static_cast<int>(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t);
    int bl = static_cast<int>(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t);
    return RGB(r, g, bl);
}

void StatusBar::Tick() {
    m_phase = (m_phase + 1) % 30;
}

void StatusBar::Paint(HDC mem, int width, int height, ServerState state, const std::wstring& sessionText) const {
    const auto& col = Theme::Colors();

    RECT sb = { 0, height - Theme::S(Theme::STATUSBAR_H), width, height };
    Theme::FillRectColor(mem, sb, col.status);
    RECT sbLine = { 0, sb.top, width, sb.top + 1 };
    Theme::FillRectColor(mem, sbLine, col.statusLine);

    int cy = (sb.top + sb.bottom) / 2;
    int cx = Theme::S(18);
    int dotR = Theme::S(4);

    COLORREF dotCol = (state == ServerState::Online) ? RGB(34, 197, 94) : RGB(239, 68, 68);
    double t = m_phase / 29.0;
    double fade = 1.0 - t;
    int pulseR = dotR + static_cast<int>(std::round(t * Theme::S(5)));
    COLORREF ringCol = LerpColor(col.status, dotCol, fade * 0.75);

    HPEN ringPen = CreatePen(PS_SOLID, 1, ringCol);
    HGDIOBJ oldPen = SelectObject(mem, ringPen);
    HGDIOBJ oldBr = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Ellipse(mem, cx - pulseR, cy - pulseR, cx + pulseR + 1, cy + pulseR + 1);
    SelectObject(mem, oldBr);
    SelectObject(mem, oldPen);
    DeleteObject(ringPen);

    HBRUSH dotBr = CreateSolidBrush(dotCol);
    HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
    oldBr = SelectObject(mem, dotBr);
    oldPen = SelectObject(mem, nullPen);
    Ellipse(mem, cx - dotR, cy - dotR, cx + dotR + 1, cy + dotR + 1);
    SelectObject(mem, oldBr);
    SelectObject(mem, oldPen);
    DeleteObject(dotBr);

    if (!sessionText.empty()) {
        HFONT font = CreateFontW(-Theme::S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oF = SelectObject(mem, font);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, col.mute);
        RECT tr = { cx + Theme::S(14), sb.top, width - Theme::S(12), sb.bottom };
        DrawTextW(mem, sessionText.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        SelectObject(mem, oF);
        DeleteObject(font);
    }
}
