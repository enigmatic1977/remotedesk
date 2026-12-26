#include "ScreenCapture.h"
#include <objidl.h>
#include <gdiplus.h>
#include <cstring>

namespace {
bool GetJpegEncoderClsid(CLSID* outClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;

    std::vector<BYTE> buf(size);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok) return false;

    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, L"image/jpeg") == 0) {
            *outClsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}
} // namespace

void ScreenCapture::Init() {
    if (s_token != 0) return;
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&s_token, &input, nullptr);
}

void ScreenCapture::Shutdown() {
    if (s_token != 0) {
        Gdiplus::GdiplusShutdown(s_token);
        s_token = 0;
    }
}

bool ScreenCapture::EncodeJpeg(const void* pixels, int width, int height, int stride, ULONG quality, std::vector<BYTE>& outJpeg) {
    outJpeg.clear();
    CLSID clsid{};
    if (!pixels || width <= 0 || height <= 0 || !GetJpegEncoderClsid(&clsid)) return false;
    Gdiplus::Bitmap image(width, height, stride, PixelFormat32bppRGB,
                          static_cast<BYTE*>(const_cast<void*>(pixels)));
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) return false;

    Gdiplus::EncoderParameters params{};
    params.Count = 1;
    params.Parameter[0].Guid = Gdiplus::EncoderQuality;
    params.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    params.Parameter[0].NumberOfValues = 1;
    params.Parameter[0].Value = &quality;

    bool ok = image.Save(stream, &clsid, &params) == Gdiplus::Ok;
    if (ok) {
        STATSTG st{};
        ok = SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart > 0 && st.cbSize.QuadPart < 16 * 1024 * 1024;
        if (ok) {
            outJpeg.resize(static_cast<size_t>(st.cbSize.QuadPart));
            LARGE_INTEGER zero{};
            stream->Seek(zero, STREAM_SEEK_SET, nullptr);
            ULONG got = 0;
            ok = SUCCEEDED(stream->Read(outJpeg.data(), static_cast<ULONG>(outJpeg.size()), &got)) && got == outJpeg.size();
        }
    }
    stream->Release();
    return ok;
}

HBITMAP ScreenCapture::DecodeJpegToBitmap(const BYTE* data, size_t size, int& outW, int& outH) {
    outW = 0;
    outH = 0;
    if (!data || size == 0) return nullptr;

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hMem) return nullptr;
    void* p = GlobalLock(hMem);
    if (p) {
        memcpy(p, data, size);
        GlobalUnlock(hMem);
    }

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &stream)) || !stream) {
        GlobalFree(hMem);
        return nullptr;
    }

    HBITMAP result = nullptr;
    {
        Gdiplus::Bitmap bmp(stream);
        if (bmp.GetLastStatus() == Gdiplus::Ok && bmp.GetWidth() > 0 && bmp.GetHeight() > 0) {
            outW = static_cast<int>(bmp.GetWidth());
            outH = static_cast<int>(bmp.GetHeight());
            Gdiplus::Color bg(255, 0, 0, 0);
            if (bmp.GetHBITMAP(bg, &result) != Gdiplus::Ok) {
                result = nullptr;
                outW = 0;
                outH = 0;
            }
        }
    }
    stream->Release();
    return result;
}

void ScreenCapture::DrawBitmap(HDC dc, const RECT& targetRect, HBITMAP bmp, int imgW, int imgH, COLORREF bgColor, RECT* outDrawnRect) {
    int areaW = targetRect.right - targetRect.left;
    int areaH = targetRect.bottom - targetRect.top;
    if (areaW <= 0 || areaH <= 0) return;

    HBRUSH bgBr = CreateSolidBrush(bgColor);
    FillRect(dc, &targetRect, bgBr);
    DeleteObject(bgBr);

    if (!bmp || imgW <= 0 || imgH <= 0) return;

    double scaleX = static_cast<double>(areaW) / imgW;
    double scaleY = static_cast<double>(areaH) / imgH;
    double scale = (scaleX < scaleY) ? scaleX : scaleY;

    int drawW = static_cast<int>(imgW * scale);
    int drawH = static_cast<int>(imgH * scale);
    int drawX = targetRect.left + (areaW - drawW) / 2;
    int drawY = targetRect.top + (areaH - drawH) / 2;

    HDC srcDc = CreateCompatibleDC(dc);
    HGDIOBJ oldBmp = SelectObject(srcDc, bmp);

    if (drawW == imgW && drawH == imgH) {
        BitBlt(dc, drawX, drawY, drawW, drawH, srcDc, 0, 0, SRCCOPY);
    } else {
        SetStretchBltMode(dc, HALFTONE);    // smooth text when the picture is scaled
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchBlt(dc, drawX, drawY, drawW, drawH, srcDc, 0, 0, imgW, imgH, SRCCOPY);
    }

    SelectObject(srcDc, oldBmp);
    DeleteDC(srcDc);

    if (outDrawnRect) {
        *outDrawnRect = RECT{ drawX, drawY, drawX + drawW, drawY + drawH };
    }
}

void ScreenCapture::DrawJpeg(HDC dc, const RECT& targetRect, const BYTE* data, size_t size, COLORREF bgColor, RECT* outDrawnRect) {
    if (!data || size == 0) return;

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hMem) return;
    void* p = GlobalLock(hMem);
    if (p) {
        memcpy(p, data, size);
        GlobalUnlock(hMem);
    }

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &stream)) || !stream) {
        GlobalFree(hMem);
        return;
    }

    Gdiplus::Bitmap bmp(stream);
    if (bmp.GetLastStatus() == Gdiplus::Ok && bmp.GetWidth() > 0 && bmp.GetHeight() > 0) {
        int areaW = targetRect.right - targetRect.left;
        int areaH = targetRect.bottom - targetRect.top;
        int imgW = static_cast<int>(bmp.GetWidth());
        int imgH = static_cast<int>(bmp.GetHeight());

        double scaleX = static_cast<double>(areaW) / imgW;
        double scaleY = static_cast<double>(areaH) / imgH;
        double scale = (scaleX < scaleY) ? scaleX : scaleY;

        int drawW = static_cast<int>(imgW * scale);
        int drawH = static_cast<int>(imgH * scale);
        int drawX = targetRect.left + (areaW - drawW) / 2;
        int drawY = targetRect.top + (areaH - drawH) / 2;

        Gdiplus::Graphics g(dc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        Gdiplus::SolidBrush bg(Gdiplus::Color(255, GetRValue(bgColor), GetGValue(bgColor), GetBValue(bgColor)));
        g.FillRectangle(&bg, targetRect.left, targetRect.top, areaW, areaH);
        g.DrawImage(&bmp, drawX, drawY, drawW, drawH);
        if (outDrawnRect) {
            *outDrawnRect = RECT{ drawX, drawY, drawX + drawW, drawY + drawH };
        }
    }

    stream->Release();
}

void ScreenCapture::DrawDimOverlay(HDC dc, const RECT& rect, BYTE alpha) {
    int w = rect.right - rect.left;
    int h = rect.bottom - rect.top;
    if (w <= 0 || h <= 0) return;
    Gdiplus::Graphics g(dc);
    Gdiplus::SolidBrush brush(Gdiplus::Color(alpha, 12, 14, 18));
    g.FillRectangle(&brush, rect.left, rect.top, w, h);
}
