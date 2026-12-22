#include "Icons.h"
#include "../core/Theme.h"
#include <cmath>

void Icons::DrawGear(HDC dc, int cx, int cy, int r, COLORREF col) {
    HPEN thin = CreatePen(PS_SOLID, 1, col);
    HPEN thick = CreatePen(PS_SOLID, Theme::S(2), col);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    HGDIOBJ old = SelectObject(dc, thick);
    for (int k = 0; k < 8; ++k) {
        double a = k * 3.14159265358979 / 4.0;
        MoveToEx(dc, cx + (int)(std::cos(a) * r * 0.65), cy + (int)(std::sin(a) * r * 0.65), nullptr);
        LineTo(dc, cx + (int)(std::cos(a) * r), cy + (int)(std::sin(a) * r));
    }
    SelectObject(dc, thin);
    int b = (int)(r * 0.72);
    Ellipse(dc, cx - b, cy - b, cx + b + 1, cy + b + 1);
    int in = (int)(r * 0.28);
    Ellipse(dc, cx - in, cy - in, cx + in + 1, cy + in + 1);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(thin);
    DeleteObject(thick);
}

void Icons::DrawInfo(HDC dc, int cx, int cy, int r, COLORREF col) {
    HPEN thin = CreatePen(PS_SOLID, 1, col);
    HPEN thick = CreatePen(PS_SOLID, Theme::S(2), col);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    HGDIOBJ old = SelectObject(dc, thin);
    Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    SelectObject(dc, thick);
    MoveToEx(dc, cx, cy - r / 2, nullptr); LineTo(dc, cx, cy - r / 2 + 1);
    MoveToEx(dc, cx, cy - r / 6, nullptr); LineTo(dc, cx, cy + r / 2 + 1);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(thin);
    DeleteObject(thick);
}

void Icons::DrawHome(HDC dc, int x, int cy, COLORREF col) {
    int s = Theme::S(7);
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    MoveToEx(dc, x - 1, cy, nullptr);
    LineTo(dc, x + s, cy - s + 1);
    LineTo(dc, x + 2 * s + 1, cy);
    Rectangle(dc, x + Theme::S(2), cy, x + 2 * s - Theme::S(1) + 1, cy + s);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawWindowBtn(HDC dc, const RECT& r, WinBtn b, bool maxed, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    int h = Theme::S(5);
    if (b == WinBtn::Min) {
        MoveToEx(dc, cx - h, cy, nullptr); LineTo(dc, cx + h + 1, cy);
    } else if (b == WinBtn::Max) {
        if (!maxed) {
            Rectangle(dc, cx - h, cy - h, cx + h + 1, cy + h + 1);
        } else {
            int o = Theme::S(2);
            Rectangle(dc, cx - h, cy - h + o, cx + h - o + 1, cy + h + 1);
            MoveToEx(dc, cx - h + o, cy - h + o, nullptr);
            LineTo(dc, cx - h + o, cy - h);
            LineTo(dc, cx + h + 1, cy - h);
            LineTo(dc, cx + h + 1, cy + h - o + 1);
            LineTo(dc, cx + h - o + 1, cy + h - o + 1);
        }
    } else if (b == WinBtn::Close) {
        MoveToEx(dc, cx - h, cy - h, nullptr); LineTo(dc, cx + h + 1, cy + h + 1);
        MoveToEx(dc, cx + h, cy - h, nullptr); LineTo(dc, cx - h - 1, cy + h + 1);
    }
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawMonitor(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    int top = cy - (r * 3) / 4;
    int bot = cy + r / 3;
    Rectangle(dc, cx - r, top, cx + r + 1, bot + 1);
    MoveToEx(dc, cx, bot + 1, nullptr);
    LineTo(dc, cx, cy + (r * 3) / 4);
    MoveToEx(dc, cx - r / 2, cy + (r * 3) / 4, nullptr);
    LineTo(dc, cx + r / 2 + 1, cy + (r * 3) / 4);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawRemote(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    Ellipse(dc, cx - r / 2, cy - r, cx + r / 2 + 1, cy + r + 1);
    MoveToEx(dc, cx - r, cy, nullptr);
    LineTo(dc, cx + r + 1, cy);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawCopy(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    int o = r / 3;
    Rectangle(dc, cx - o, cy - o, cx + r + 1, cy + r + 1);
    MoveToEx(dc, cx - o, cy + o, nullptr);
    LineTo(dc, cx - r, cy + o);
    LineTo(dc, cx - r, cy - r);
    LineTo(dc, cx + o, cy - r);
    LineTo(dc, cx + o, cy - o);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawConnect(HDC dc, int cx, int cy, int r, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, Theme::S(2) < 2 ? 2 : Theme::S(2), col);
    HGDIOBJ old = SelectObject(dc, pen);
    int aw = (r * 2) / 3;
    MoveToEx(dc, cx - r, cy, nullptr);
    LineTo(dc, cx + r, cy);
    MoveToEx(dc, cx + r - aw, cy - aw, nullptr);
    LineTo(dc, cx + r, cy);
    LineTo(dc, cx + r - aw, cy + aw);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawCheck(HDC dc, int cx, int cy, int r, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, Theme::S(2) < 2 ? 2 : Theme::S(2), col);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, cx - r + Theme::S(1), cy, nullptr);
    LineTo(dc, cx - r / 4, cy + r / 2 + Theme::S(1));
    LineTo(dc, cx + r, cy - r / 2 - Theme::S(1));
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawPower(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(2) < 2 ? 2 : Theme::S(2);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    int x1 = cx + static_cast<int>(r * 0.55);
    int y1 = cy - static_cast<int>(r * 0.83);
    int x2 = cx - static_cast<int>(r * 0.55);
    int y2 = y1;
    Arc(dc, cx - r, cy - r, cx + r + 1, cy + r + 1, x2, y2, x1, y1);
    MoveToEx(dc, cx, cy - r - Theme::S(1), nullptr);
    LineTo(dc, cx, cy);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawFullscreen(HDC dc, int cx, int cy, int r, COLORREF col, bool exitMode) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    int arm = r / 2 + 1;
    if (!exitMode) {
        MoveToEx(dc, cx - r, cy - r + arm, nullptr); LineTo(dc, cx - r, cy - r); LineTo(dc, cx - r + arm, cy - r);
        MoveToEx(dc, cx + r - arm, cy - r, nullptr); LineTo(dc, cx + r, cy - r); LineTo(dc, cx + r, cy - r + arm);
        MoveToEx(dc, cx - r, cy + r - arm, nullptr); LineTo(dc, cx - r, cy + r); LineTo(dc, cx - r + arm, cy + r);
        MoveToEx(dc, cx + r - arm, cy + r, nullptr); LineTo(dc, cx + r, cy + r); LineTo(dc, cx + r, cy + r - arm);
    } else {
        int in = r / 3;
        MoveToEx(dc, cx - r, cy - in, nullptr); LineTo(dc, cx - in, cy - in); LineTo(dc, cx - in, cy - r);
        MoveToEx(dc, cx + in, cy - r, nullptr); LineTo(dc, cx + in, cy - in); LineTo(dc, cx + r, cy - in);
        MoveToEx(dc, cx - r, cy + in, nullptr); LineTo(dc, cx - in, cy + in); LineTo(dc, cx - in, cy + r);
        MoveToEx(dc, cx + in, cy + r, nullptr); LineTo(dc, cx + in, cy + in); LineTo(dc, cx + r, cy + in);
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawChat(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    int left = cx - r;
    int top = cy - (r * 3) / 4;
    int right = cx + r;
    int bot = cy + r / 2;
    RoundRect(dc, left, top, right + 1, bot + 1, Theme::S(4), Theme::S(4));
    MoveToEx(dc, left + r / 2, bot, nullptr);
    LineTo(dc, left + r / 4, bot + r / 2);
    LineTo(dc, left + r, bot);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawSidePanel(HDC dc, int cx, int cy, int r, COLORREF col, bool isOpen) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    int left = cx - r;
    int top = cy - (r * 3) / 4;
    int right = cx + r;
    int bot = cy + (r * 3) / 4;
    RoundRect(dc, left, top, right + 1, bot + 1, Theme::S(3), Theme::S(3));
    int splitX = right - (r * 2) / 3;
    if (isOpen) {
        HBRUSH fillBr = CreateSolidBrush(col);
        RECT side = { splitX, top + 1, right, bot };
        FillRect(dc, &side, fillBr);
        DeleteObject(fillBr);
    } else {
        MoveToEx(dc, splitX, top, nullptr);
        LineTo(dc, splitX, bot + 1);
    }
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawUsb(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HBRUSH br = CreateSolidBrush(col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, br);
    // Main vertical stem
    MoveToEx(dc, cx, cy + r, nullptr);
    LineTo(dc, cx, cy - r + 1);
    // Top triangle arrow
    MoveToEx(dc, cx - r / 3, cy - r / 2, nullptr);
    LineTo(dc, cx, cy - r);
    LineTo(dc, cx + r / 3 + 1, cy - r / 2 + 1);
    // Left branch (circle)
    MoveToEx(dc, cx, cy + r / 3, nullptr);
    LineTo(dc, cx - r / 2, cy - r / 6);
    LineTo(dc, cx - r / 2, cy - r / 2);
    Ellipse(dc, cx - r / 2 - 1, cy - r / 2 - 2, cx - r / 2 + 2, cy - r / 2 + 1);
    // Right branch (square)
    MoveToEx(dc, cx, cy, nullptr);
    LineTo(dc, cx + r / 2, cy - r / 3);
    LineTo(dc, cx + r / 2, cy - r / 2);
    Rectangle(dc, cx + r / 2 - 1, cy - r / 2 - 2, cx + r / 2 + 2, cy - r / 2 + 1);
    // Bottom base dot
    Ellipse(dc, cx - 2, cy + r - 2, cx + 3, cy + r + 2);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(br);
    DeleteObject(pen);
}

void Icons::DrawUsbState(HDC dc, int cx, int cy, int r, COLORREF col, int state) {
    int pw = Theme::S(2) < 1 ? 1 : Theme::S(2);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));

    if (state == 1) {
        // Connecting: animated 3-dot / spinning arc
        ULONGLONG t = (GetTickCount64() / 180) % 4;
        int d = r - 1;
        POINT pts[4] = { {cx, cy - d}, {cx + d, cy}, {cx, cy + d}, {cx - d, cy} };
        for (int i = 0; i < 4; ++i) {
            int dotR = (i == static_cast<int>(t)) ? Theme::S(2) + 1 : Theme::S(1);
            HBRUSH b = CreateSolidBrush(col);
            HGDIOBJ ob = SelectObject(dc, b);
            Ellipse(dc, pts[i].x - dotR, pts[i].y - dotR, pts[i].x + dotR + 1, pts[i].y + dotR + 1);
            SelectObject(dc, ob);
            DeleteObject(b);
        }
    } else if (state == 2) {
        // Connected: crisp checkmark
        MoveToEx(dc, cx - r + 1, cy, nullptr);
        LineTo(dc, cx - r / 4, cy + r / 2 + 1);
        LineTo(dc, cx + r - 1, cy - r / 2);
    } else if (state == 3) {
        // Connected + Hover: disconnect X
        int d = r - 2;
        MoveToEx(dc, cx - d, cy - d, nullptr);
        LineTo(dc, cx + d + 1, cy + d + 1);
        MoveToEx(dc, cx + d, cy - d, nullptr);
        LineTo(dc, cx - d - 1, cy + d + 1);
    } else {
        // Disconnected (idle): plug icon (prongs + body + cord)
        int pr = r / 2;
        MoveToEx(dc, cx - pr + 1, cy - r + 1, nullptr);
        LineTo(dc, cx - pr + 1, cy - 2);
        MoveToEx(dc, cx + pr - 1, cy - r + 1, nullptr);
        LineTo(dc, cx + pr - 1, cy - 2);
        Rectangle(dc, cx - r + 2, cy - 2, cx + r - 1, cy + r / 2 + 1);
        MoveToEx(dc, cx, cy + r / 2 + 1, nullptr);
        LineTo(dc, cx, cy + r);
    }

    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void Icons::DrawSend(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HGDIOBJ old = SelectObject(dc, pen);
    POINT poly[4] = {
        { cx - r, cy - r + 1 },
        { cx + r, cy },
        { cx - r, cy + r - 1 },
        { cx - r + r / 2, cy }
    };
    HBRUSH np = (HBRUSH)GetStockObject(NULL_BRUSH);
    HGDIOBJ oldBr = SelectObject(dc, np);
    Polygon(dc, poly, 4);
    MoveToEx(dc, cx - r + r / 2, cy, nullptr);
    LineTo(dc, cx + r, cy);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}


void Icons::DrawPrivacy(HDC dc, int cx, int cy, int r, COLORREF col) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HBRUSH np = (HBRUSH)GetStockObject(NULL_BRUSH);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, np);
    POINT shield[6] = {
        { cx, cy - r },
        { cx + r - 1, cy - r / 2 },
        { cx + r - 2, cy + r / 4 },
        { cx, cy + r },
        { cx - r + 2, cy + r / 4 },
        { cx - r + 1, cy - r / 2 }
    };
    Polygon(dc, shield, 6);
    Ellipse(dc, cx - r / 3, cy - r / 3, cx + r / 3 + 1, cy + r / 3 + 1);
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void Icons::DrawAudio(HDC dc, int cx, int cy, int r, COLORREF col, bool muted) {
    int pw = Theme::S(1) < 1 ? 1 : Theme::S(1);
    HPEN pen = CreatePen(PS_SOLID, pw, col);
    HBRUSH br = CreateSolidBrush(col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, br);
    POINT spk[6] = {
        { cx - r + 1, cy - r / 3 },
        { cx - r / 3, cy - r / 3 },
        { cx + 1, cy - r + 1 },
        { cx + 1, cy + r - 1 },
        { cx - r / 3, cy + r / 3 },
        { cx - r + 1, cy + r / 3 }
    };
    Polygon(dc, spk, 6);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    if (!muted) {
        Arc(dc, cx - r / 3, cy - r / 2, cx + r / 2 + 2, cy + r / 2, cx + 2, cy + r / 2, cx + 2, cy - r / 2);
        Arc(dc, cx - r / 4, cy - r + 1, cx + r, cy + r - 1, cx + r / 2, cy + r - 1, cx + r / 2, cy - r + 1);
    } else {
        MoveToEx(dc, cx + 3, cy - r / 2, nullptr);
        LineTo(dc, cx + r, cy + r / 2 + 1);
        MoveToEx(dc, cx + r, cy - r / 2, nullptr);
        LineTo(dc, cx + 3, cy + r / 2 + 1);
    }
    SelectObject(dc, oldBr);
    SelectObject(dc, old);
    DeleteObject(br);
    DeleteObject(pen);
}

void Icons::DrawRecord(HDC dc, int cx, int cy, int r, COLORREF col, bool recording) {
    HBRUSH br = CreateSolidBrush(col);
    HPEN np = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oldBr = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, np);
    if (recording) {
        int s = (r * 3) / 4;
        if (s < 3) s = 3;
        Rectangle(dc, cx - s, cy - s, cx + s + 1, cy + s + 1);
    } else {
        Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    }
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(br);
}

void Icons::DrawEdit(HDC dc, int cx, int cy, int r, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    // Pencil body rotated 45 deg: tip at bottom-left, eraser at top-right
    int x0 = cx - r, y0 = cy + r;
    int x1 = cx + r, y1 = cy - r;
    int off = (r >= 5) ? 2 : 1;
    // Tip triangle + body outline
    POINT pts[5] = {
        { x0, y0 },
        { x0 + off, y0 - off * 2 },
        { x1 - off, y1 - off },
        { x1 + off, y1 + off },
        { x0 + off * 2, y0 - off }
    };
    Polygon(dc, pts, 5);
    // Eraser separator line near top-right
    MoveToEx(dc, x1 - off * 2, y1, nullptr);
    LineTo(dc, x1, y1 + off * 2);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void Icons::DrawCart(HDC dc, int cx, int cy, int r, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HBRUSH br = CreateSolidBrush(col);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));

    int left = cx - r;
    int right = cx + r;
    int top = cy - r + 2;
    int bot = cy + r - 2;
    int midY = cy + r / 4;

    // Handle + left stem + basket + bottom rail
    MoveToEx(dc, left, top, nullptr);
    LineTo(dc, left + r / 3, top);
    LineTo(dc, left + r / 2 + 1, midY);
    LineTo(dc, right - 1, midY);
    LineTo(dc, right, top + 2);
    LineTo(dc, left + r / 3 + 1, top + 2);

    // Lower tray bar
    MoveToEx(dc, left + r / 2 + 1, midY, nullptr);
    LineTo(dc, left + r / 2, bot - 2);
    LineTo(dc, right - 1, bot - 2);

    // Two wheels
    SelectObject(dc, br);
    int w1x = left + r / 2 + 2;
    int w2x = right - 2;
    int wy = bot;
    Ellipse(dc, w1x - 2, wy - 2, w1x + 2, wy + 2);
    Ellipse(dc, w2x - 2, wy - 2, w2x + 2, wy + 2);

    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}
