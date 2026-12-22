#include "Theme.h"

namespace {
const ThemeColors DARK_COLORS = {
    RGB(32, 33, 36),    // bar
    RGB(53, 54, 58),    // tab
    RGB(60, 62, 66),    // hover
    RGB(232, 17, 35),   // close
    RGB(232, 234, 237), // text
    RGB(24, 25, 28),    // status
    RGB(60, 62, 66),    // statusLine
    RGB(42, 44, 48),    // card
    RGB(30, 31, 35),    // cardShadow
    RGB(72, 75, 80),    // cardLine
    RGB(32, 34, 38),    // input
    RGB(18, 138, 77),   // green
    RGB(22, 158, 89),   // greenHover
    RGB(14, 110, 61),   // greenDown
    RGB(26, 115, 232),  // accent
    RGB(32, 133, 250),  // accentHover
    RGB(20, 92, 190),   // accentDown
    RGB(58, 61, 68),    // accentDisabled
    RGB(154, 160, 166)  // mute
};

const ThemeColors LIGHT_COLORS = {
    RGB(240, 242, 246), // bar
    RGB(255, 255, 255), // tab
    RGB(224, 229, 236), // hover
    RGB(232, 17, 35),   // close
    RGB(28, 30, 34),    // text
    RGB(244, 246, 249), // status
    RGB(180, 188, 200), // statusLine
    RGB(255, 255, 255), // card
    RGB(205, 212, 222), // cardShadow
    RGB(174, 183, 196), // cardLine
    RGB(248, 250, 252), // input
    RGB(18, 138, 77),   // green
    RGB(22, 158, 89),   // greenHover
    RGB(14, 110, 61),   // greenDown
    RGB(26, 115, 232),  // accent
    RGB(32, 133, 250),  // accentHover
    RGB(20, 92, 190),   // accentDown
    RGB(220, 224, 230), // accentDisabled
    RGB(88, 94, 104)    // mute
};

const ThemeColors GRAY_COLORS = {
    RGB(210, 215, 222), // bar
    RGB(228, 231, 236), // tab
    RGB(196, 202, 211), // hover
    RGB(232, 17, 35),   // close
    RGB(24, 26, 30),    // text
    RGB(214, 219, 226), // status
    RGB(152, 160, 172), // statusLine
    RGB(246, 247, 250), // card
    RGB(184, 191, 202), // cardShadow
    RGB(152, 160, 172), // cardLine
    RGB(234, 237, 242), // input
    RGB(18, 138, 77),   // green
    RGB(22, 158, 89),   // greenHover
    RGB(14, 110, 61),   // greenDown
    RGB(26, 115, 232),  // accent
    RGB(32, 133, 250),  // accentHover
    RGB(20, 92, 190),   // accentDown
    RGB(192, 198, 208), // accentDisabled
    RGB(82, 89, 100)    // mute
};
} // namespace

void Theme::SetTheme(AppTheme theme) {
    s_theme = theme;
}

AppTheme Theme::CurrentTheme() {
    return s_theme;
}

const ThemeColors& Theme::Colors() {
    if (s_theme == AppTheme::Light) return LIGHT_COLORS;
    if (s_theme == AppTheme::Gray) return GRAY_COLORS;
    return DARK_COLORS;
}
