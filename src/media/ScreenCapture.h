#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstddef>
#include <vector>

class ScreenCapture {
public:
    static void Init();
    static void Shutdown();

    static bool EncodeJpeg(const void* pixels32, int width, int height, int stride, ULONG quality, std::vector<BYTE>& outJpeg);
    static HBITMAP DecodeJpegToBitmap(const BYTE* data, size_t size, int& outW, int& outH);
    static void DrawBitmap(HDC dc, const RECT& targetRect, HBITMAP bmp, int imgW, int imgH, COLORREF bgColor, RECT* outDrawnRect = nullptr);
    static void DrawJpeg(HDC dc, const RECT& targetRect, const BYTE* data, size_t size, COLORREF bgColor, RECT* outDrawnRect = nullptr);
    static void DrawDimOverlay(HDC dc, const RECT& rect, BYTE alpha);

private:
    static inline ULONG_PTR s_token = 0;
};
