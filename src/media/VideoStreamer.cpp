#include "VideoStreamer.h"
#include "FrameCodec.h"
#include "ScreenCapture.h"
#include <algorithm>

void VideoStreamer::Start() {
    if (m_running.exchange(true)) return;
    m_thread = std::thread(&VideoStreamer::Run, this);
}

void VideoStreamer::Stop() {
    m_running.store(false);
    if (m_thread.joinable()) m_thread.join();
}

void VideoStreamer::Configure(bool active, int quality, bool usbBusy) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (quality != m_quality || active != m_active) m_refresh = true;
    if (!active) { m_ready.clear(); m_inFlight.clear(); }
    m_active = active;
    m_quality = quality;
    m_usbBusy = usbBusy;
}

void VideoStreamer::Refresh() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_refresh = true;
    m_inFlight.clear();
}

void VideoStreamer::Ack(uint32_t seq) {
    std::lock_guard<std::mutex> lock(m_mutex);
    while (!m_inFlight.empty() && m_inFlight.front() <= seq) m_inFlight.pop_front();
}

std::vector<std::vector<BYTE>> VideoStreamer::Take() {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<std::vector<BYTE>> out;
    out.swap(m_ready);
    return out;
}

void VideoStreamer::Run() {
    static const ULONG kJpeg[4] = { 35, 50, 70, 85 };
    static const int kMaxWidth[4] = { 1024, 1280, 1600, 0 };
    static const DWORD kInterval[4] = { 66, 50, 40, 33 };

    HDC screen = nullptr, mem = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBmp = nullptr;
    uint32_t* pixels = nullptr;
    std::vector<uint32_t> previous;
    int width = 0, height = 0;

    auto release = [&]() {
        if (mem) { SelectObject(mem, oldBmp); DeleteDC(mem); mem = nullptr; }
        if (dib) { DeleteObject(dib); dib = nullptr; }
    };

    DWORD wait = 30;
    while (m_running.load()) {
        Sleep(wait);
        bool refresh;
        int q;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            q = m_quality;
            // Screen traffic shares the link with USB: stay modest while a device is tunnelled
            wait = m_usbBusy ? (std::max)(kInterval[q], static_cast<DWORD>(200)) : kInterval[q];
            if (!m_active || !m_ready.empty()) { if (!m_active) wait = 50; continue; }
            if (m_inFlight.size() >= kWindow) {
                if (GetTickCount64() - m_lastPublish < 2000) { wait = 5; continue; }
                m_inFlight.clear();     // acknowledgements got lost
                m_refresh = true;
            }
            refresh = m_refresh;
            m_refresh = false;
        }

        const int srcW = GetSystemMetrics(SM_CXSCREEN), srcH = GetSystemMetrics(SM_CYSCREEN);
        if (srcW <= 0 || srcH <= 0) continue;
        int dstW = srcW, dstH = srcH;
        if (kMaxWidth[q] > 0 && srcW > kMaxWidth[q]) {
            dstW = kMaxWidth[q];
            dstH = (std::max)(1, srcH * dstW / srcW);
        }

        screen = GetDC(nullptr);
        if (!screen) continue;
        if (dstW != width || dstH != height || !dib) {
            release();
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = dstW;
            bmi.bmiHeader.biHeight = -dstH;     // top-down
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            void* bits = nullptr;
            mem = CreateCompatibleDC(screen);
            dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!mem || !dib) { ReleaseDC(nullptr, screen); release(); continue; }
            oldBmp = SelectObject(mem, dib);
            pixels = static_cast<uint32_t*>(bits);
            width = dstW;
            height = dstH;
            previous.assign(static_cast<size_t>(width) * height, 0);
            refresh = true;
        }
        BOOL ok;
        if (dstW == srcW && dstH == srcH) {
            ok = BitBlt(mem, 0, 0, dstW, dstH, screen, 0, 0, SRCCOPY);
        } else {
            SetStretchBltMode(mem, HALFTONE);
            SetBrushOrgEx(mem, 0, 0, nullptr);
            ok = StretchBlt(mem, 0, 0, dstW, dstH, screen, 0, 0, srcW, srcH, SRCCOPY);
        }
        ReleaseDC(nullptr, screen);
        GdiFlush();
        if (!ok) { if (refresh) Refresh(); continue; }   // secure desktop (UAC, lock screen)

        std::vector<FrameCodec::Rect> rects;
        if (!refresh) {
            rects = FrameCodec::ChangedRects(pixels, previous.data(), width, height);
            long long area = 0;
            for (const auto& r : rects) area += static_cast<long long>(r.w) * r.h;
            if (area * 10 > static_cast<long long>(width) * height * 6) rects = FrameCodec::Strips(width, height);
        } else {
            rects = FrameCodec::Strips(width, height);
        }
        // Nothing changed: send nothing, apart from a sign of life twice a second
        if (rects.empty() && GetTickCount64() - m_lastPublish < 500) continue;

        const uint16_t flags = refresh ? FrameCodec::kFull : 0;
        std::vector<std::vector<BYTE>> packets;
        uint32_t seq = m_seq;
        std::vector<BYTE> packet = FrameCodec::NewPacket(++seq, width, height, flags), jpeg;
        bool failed = false;
        for (const auto& r : rects) {
            if (!ScreenCapture::EncodeJpeg(pixels + static_cast<size_t>(r.y) * width + r.x, r.w, r.h, width * 4, kJpeg[q], jpeg)) {
                failed = true;
                break;
            }
            if (packet.size() > sizeof(FrameCodec::PacketHeader) && packet.size() + jpeg.size() > 48 * 1024) {
                packets.push_back(std::move(packet));
                packet = FrameCodec::NewPacket(++seq, width, height, flags);
            }
            FrameCodec::AddRect(packet, r, jpeg.data(), jpeg.size());
        }
        if (failed) { Refresh(); continue; }
        packets.push_back(std::move(packet));
        memcpy(previous.data(), pixels, previous.size() * 4);

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_active) continue;
        m_seq = seq;
        m_lastPublish = GetTickCount64();
        if (!rects.empty()) m_inFlight.push_back(seq);
        for (auto& p : packets) m_ready.push_back(std::move(p));
    }
    release();
}
