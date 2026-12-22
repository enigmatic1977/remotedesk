#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

class SettingsView {
public:
    void Paint(HWND parent, HDC mem) const;
    bool IsClickableAt(HWND parent, int x, int y) const;
    bool OnMouseMove(HWND parent, int x, int y);
    void OnMouseLeave();
    bool OnLButtonDown(HWND parent, int x, int y);
    void OnLButtonUp(HWND parent, int x, int y);

private:
    RECT CardRect(HWND h) const;
    RECT TitleRect(HWND h) const;
    RECT LangBtnRect(HWND h, int index) const;  // 0 = EN, 1 = TR
    RECT ThemeBtnRect(HWND h, int index) const; // 0 = Dark, 1 = Light
    RECT RecordPathBoxRect(HWND h) const;
    RECT BrowseBtnRect(HWND h) const;
    void DrawOptionBtn(HDC mem, RECT br, const wchar_t* label, bool selected, bool hovered, bool pressed, HFONT font) const;
    static bool InRect(const RECT& r, POINT p) { return PtInRect(&r, p) != 0; }

    int m_hoverLang = -1;
    int m_downLang = -1;
    int m_hoverTheme = -1;
    int m_downTheme = -1;
    bool m_hoverBrowse = false;
    bool m_downBrowse = false;
};
