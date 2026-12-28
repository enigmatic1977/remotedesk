#include "VideoStreamer.h"
#include "FrameCodec.h"
#include "ScreenCapture.h"
#include "DesktopGrabber.h"
#include "H264Codec.h"
#include "ColorConvert.h"
#include "VideoPacket.h"
#include "../core/SessionLog.h"
#include <algorithm>
#include <string>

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

void VideoStreamer::SetH264(bool enable) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (enable != m_wantH264) { m_wantH264 = enable; m_refresh = true; m_inFlight.clear(); }
}

void VideoStreamer::Run() {
    // per quality level: width limit, H.264 bitrate ceiling, JPEG quality
    static const int kMaxWidth[4] = { 1280, 1600, 1920, 0 };
    static const int kBitrate[4] = { 1500000, 3000000, 6000000, 12000000 };
    static const ULONG kJpeg[4] = { 35, 50, 70, 85 };

    DesktopGrabber grabber;
    H264Encoder encoder;
    bool encoderBroken = false;
    std::vector<uint32_t> scaled, previous;     // previous: last picture sent as JPEG
    std::vector<uint8_t> nv12;
    int width = 0, height = 0, bitrate = 0, quality = -1, sharpen = 0;
    ULONGLONG adapted = 0, seenCongestion = 0;
    bool needKey = true;
    std::string mode;

    DWORD wait = 30;
    while (m_running.load()) {
        Sleep(wait);
        bool refresh, h264, usb;
        int q;
        ULONGLONG congested;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            q = m_quality;
            usb = m_usbBusy;
            h264 = m_wantH264 && !encoderBroken;
            // Screen traffic shares the link with USB: stay modest while a device is tunnelled
            const DWORD interval = usb ? (h264 ? 100 : 200) : (h264 ? 33 : 50);
            wait = interval;
            if (!m_active || !m_ready.empty()) { wait = m_active ? 4 : 50; continue; }
            // H.264 frames are small and may be further ahead than JPEG updates
            if (m_inFlight.size() >= (h264 ? 8u : 3u)) {
                ++m_congested;
                if (GetTickCount64() - m_lastPublish < 2000) { wait = 4; continue; }
                m_inFlight.clear();     // acknowledgements got lost
                m_refresh = true;
            }
            refresh = m_refresh;
            m_refresh = false;
            congested = m_congested;
        }

        const DesktopGrabber::Result grabbed = grabber.Grab();
        if (grabbed == DesktopGrabber::Result::Failed) { if (refresh) Refresh(); continue; }   // secure desktop

        int dstW = grabber.Width(), dstH = grabber.Height();
        if (kMaxWidth[q] > 0 && dstW > kMaxWidth[q]) {
            dstH = dstH * kMaxWidth[q] / dstW;
            dstW = kMaxWidth[q];
        }
        dstW &= ~1;
        dstH &= ~1;
        if (dstW < 2 || dstH < 2) continue;
        const bool resized = dstW != width || dstH != height;
        const bool changed = grabbed == DesktopGrabber::Result::Changed || resized || refresh;
        width = dstW;
        height = dstH;
        if (changed) {
            sharpen = 8;    // a few more frames after the last change make the still picture crisp
            if (width == grabber.Width() && height == grabber.Height()) {
                scaled.assign(grabber.Pixels(), grabber.Pixels() + static_cast<size_t>(width) * height);
            } else {
                scaled.resize(static_cast<size_t>(width) * height);
                BITMAPINFO src{}, dst{};
                src.bmiHeader = { sizeof(BITMAPINFOHEADER), grabber.Width(), -grabber.Height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
                dst.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
                HDC screen = GetDC(nullptr);
                HDC mem = CreateCompatibleDC(screen);
                void* bits = nullptr;
                HBITMAP dib = CreateDIBSection(screen, &dst, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (mem && dib) {
                    HGDIOBJ old = SelectObject(mem, dib);
                    SetStretchBltMode(mem, HALFTONE);
                    SetBrushOrgEx(mem, 0, 0, nullptr);
                    StretchDIBits(mem, 0, 0, width, height, 0, 0, grabber.Width(), grabber.Height(),
                                  grabber.Pixels(), &src, DIB_RGB_COLORS, SRCCOPY);
                    GdiFlush();
                    memcpy(scaled.data(), bits, scaled.size() * 4);
                    SelectObject(mem, old);
                }
                if (dib) DeleteObject(dib);
                if (mem) DeleteDC(mem);
                ReleaseDC(nullptr, screen);
            }
        }

        const ULONGLONG now = GetTickCount64();
        std::vector<std::vector<BYTE>> packets;
        uint32_t seq = m_seq;
        bool carriesPicture = false;

        if (h264) {
            const int ceiling = usb ? (std::min)(kBitrate[q], 1500000) : kBitrate[q];
            if (resized || q != quality || encoder.Width() != width || encoder.Height() != height) {
                bitrate = ceiling;
                quality = q;
                if (!encoder.Open(width, height, 30, bitrate)) {
                    SessionLog::Write("video: no H.264 encoder on this PC, using JPEG");
                    encoderBroken = true;
                    Refresh();
                    continue;
                }
                needKey = true;
            }
            // follow the link: back off when frames pile up, recover slowly
            if (now - adapted >= 1000) {
                bitrate = congested != seenCongestion ? bitrate * 7 / 10 : bitrate * 11 / 10;
                bitrate = (std::max)(300000, (std::min)(ceiling, bitrate));
                encoder.SetBitrate(bitrate);
                seenCongestion = congested;
                adapted = now;
            }
            if (refresh) needKey = true;
            std::vector<std::vector<BYTE>> units;
            if (changed || needKey || sharpen > 0) {
                if (!changed && sharpen > 0) --sharpen;
                nv12.resize(static_cast<size_t>(width) * height * 3 / 2);
                ColorConvert::BgraToNv12(scaled.data(), width, height, nv12.data());
                if (!encoder.Encode(nv12.data(), needKey, units)) {
                    SessionLog::Write("video: H.264 encoder failed, using JPEG");
                    encoderBroken = true;
                    Refresh();
                    continue;
                }
                needKey = false;
            }
            if (units.empty() && now - m_lastPublish >= 500) units.emplace_back();   // sign of life
            for (const auto& u : units) {
                VideoHeader vh{ { 'R', 'D', 'V', '1' }, ++seq, static_cast<uint16_t>(width), static_cast<uint16_t>(height),
                                static_cast<uint16_t>(H264Encoder::IsKeyFrame(u) ? kVideoKey : 0), 0 };
                std::vector<BYTE> p(sizeof(vh) + u.size());
                memcpy(p.data(), &vh, sizeof(vh));
                if (!u.empty()) { memcpy(p.data() + sizeof(vh), u.data(), u.size()); carriesPicture = true; }
                packets.push_back(std::move(p));
            }
            previous.clear();
        } else {
            encoder.Close();
            quality = -1;
            std::vector<FrameCodec::Rect> rects;
            const bool full = refresh || resized || previous.size() != scaled.size();
            if (full) {
                rects = FrameCodec::Strips(width, height);
            } else if (changed) {
                rects = FrameCodec::ChangedRects(scaled.data(), previous.data(), width, height);
                long long area = 0;
                for (const auto& r : rects) area += static_cast<long long>(r.w) * r.h;
                if (area * 10 > static_cast<long long>(width) * height * 6) rects = FrameCodec::Strips(width, height);
            }
            if (rects.empty() && now - m_lastPublish < 500) continue;
            const uint16_t flags = full ? FrameCodec::kFull : 0;
            std::vector<BYTE> packet = FrameCodec::NewPacket(++seq, width, height, flags), jpeg;
            bool failed = false;
            for (const auto& r : rects) {
                if (!ScreenCapture::EncodeJpeg(scaled.data() + static_cast<size_t>(r.y) * width + r.x, r.w, r.h, width * 4, kJpeg[q], jpeg)) {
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
            previous = scaled;
            carriesPicture = !rects.empty();
        }

        const std::string nowMode = std::string(h264 ? "H.264" : "JPEG") + " / " + (grabber.UsingDxgi() ? "DXGI" : "GDI");
        if (nowMode != mode) { mode = nowMode; SessionLog::Write("video: sending " + mode); }
        if (packets.empty()) continue;

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_active) continue;
        m_seq = seq;
        m_lastPublish = GetTickCount64();
        if (carriesPicture) m_inFlight.push_back(seq);
        for (auto& p : packets) m_ready.push_back(std::move(p));
    }
}
