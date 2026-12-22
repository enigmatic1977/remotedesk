#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

enum class AppTheme {
    Dark = 0,
    Light = 1,
    Gray = 2
};

struct ThemeColors {
    COLORREF bar;
    COLORREF tab;
    COLORREF hover;
    COLORREF close;
    COLORREF text;
    COLORREF status;
    COLORREF statusLine;
    COLORREF card;
    COLORREF cardShadow;
    COLORREF cardLine;
    COLORREF input;
    COLORREF green;
    COLORREF greenHover;
    COLORREF greenDown;
    COLORREF accent;
    COLORREF accentHover;
    COLORREF accentDown;
    COLORREF accentDisabled;
    COLORREF mute;
};

class Theme {
public:
    static inline int Dpi = 96;
    static int S(int v) { return MulDiv(v, Dpi, 96); }

    // Title bar & window metrics (96 DPI)
    static constexpr int BAR_H = 38;
    static constexpr int BTN_W = 46;
    static constexpr int TAB_X = 8;
    static constexpr int TAB_W = 150;
    static constexpr int RESIZE_B = 6;
    static constexpr int STATUSBAR_H = 26;

    // Card metrics (96 DPI)
    static constexpr int CARD_W = 316;
    static constexpr int CARD_H = 192;
    static constexpr int CARD_R = 12;
    static constexpr int CARD_TITLE_H = 44;
    static constexpr int INPUT_H = 44;
    static constexpr int BTN_H = 40;

    static void SetTheme(AppTheme theme);
    static AppTheme CurrentTheme();
    static const ThemeColors& Colors();

    static void FillRectColor(HDC dc, const RECT& r, COLORREF c) {
        HBRUSH br = CreateSolidBrush(c);
        FillRect(dc, &r, br);
        DeleteObject(br);
    }

    static bool IsMax(HWND h) {
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        GetWindowPlacement(h, &wp);
        return wp.showCmd == SW_SHOWMAXIMIZED;
    }

private:
    static inline AppTheme s_theme = AppTheme::Dark;
};
