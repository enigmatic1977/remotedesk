#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

enum class WinBtn { None = 0, Min, Max, Close };

class Icons {
public:
    static void DrawGear(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawInfo(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawHome(HDC dc, int x, int cy, COLORREF col);
    static void DrawWindowBtn(HDC dc, const RECT& r, WinBtn b, bool maxed, COLORREF col);
    static void DrawMonitor(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawRemote(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawCopy(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawConnect(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawCheck(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawPower(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawFullscreen(HDC dc, int cx, int cy, int r, COLORREF col, bool exitMode);
    static void DrawChat(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawSidePanel(HDC dc, int cx, int cy, int r, COLORREF col, bool isOpen);
    static void DrawUsb(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawUsbState(HDC dc, int cx, int cy, int r, COLORREF col, int state); // 0=idle,1=connecting,2=connected,3=connectedHover
    static void DrawSend(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawPrivacy(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawAudio(HDC dc, int cx, int cy, int r, COLORREF col, bool muted);
    static void DrawRecord(HDC dc, int cx, int cy, int r, COLORREF col, bool recording);
    static void DrawEdit(HDC dc, int cx, int cy, int r, COLORREF col);
    static void DrawCart(HDC dc, int cx, int cy, int r, COLORREF col);
};
