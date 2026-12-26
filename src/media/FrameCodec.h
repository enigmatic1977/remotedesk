#pragma once
// Screen stream packet: header, then per rectangle {RectHeader, JPEG}. Only changed areas travel.
// A packet with no rectangles is a heartbeat ("nothing changed").
#include <cstdint>
#include <cstring>
#include <vector>

namespace FrameCodec {
constexpr int kTile = 64;
constexpr int kMaxStrip = 256;      // tall areas are cut up so that packets stay small
constexpr uint16_t kFull = 1;       // part of a complete refresh

#pragma pack(push, 1)
struct PacketHeader { char magic[4]; uint32_t seq; uint16_t width, height, flags, rects; };
struct RectHeader { uint16_t x, y, w, h; uint32_t length; };
#pragma pack(pop)

struct Rect { int x, y, w, h; };

// Changed tiles of two 32 bpp top-down images, merged into rectangles
inline std::vector<Rect> ChangedRects(const uint32_t* cur, const uint32_t* prev, int width, int height) {
    std::vector<Rect> out;
    for (int y = 0; y < height; y += kTile) {
        const int th = height - y < kTile ? height - y : kTile;
        int runStart = -1;
        for (int x = 0; x < width + kTile; x += kTile) {
            bool changed = false;
            if (x < width) {
                const int tw = width - x < kTile ? width - x : kTile;
                for (int row = y; row < y + th && !changed; ++row) {
                    const size_t off = static_cast<size_t>(row) * width + x;
                    changed = memcmp(cur + off, prev + off, static_cast<size_t>(tw) * 4) != 0;
                }
            }
            if (changed) {
                if (runStart < 0) runStart = x;
            } else if (runStart >= 0) {
                const int end = x < width ? x : width;
                bool merged = false;
                for (auto& r : out) {
                    if (r.x == runStart && r.w == end - runStart && r.y + r.h == y && r.h + th <= kMaxStrip) {
                        r.h += th;
                        merged = true;
                        break;
                    }
                }
                if (!merged) out.push_back({ runStart, y, end - runStart, th });
                runStart = -1;
            }
        }
    }
    return out;
}

inline std::vector<Rect> Strips(int width, int height) {
    std::vector<Rect> out;
    for (int y = 0; y < height; y += kMaxStrip) out.push_back({ 0, y, width, height - y < kMaxStrip ? height - y : kMaxStrip });
    return out;
}

inline std::vector<uint8_t> NewPacket(uint32_t seq, int width, int height, uint16_t flags) {
    PacketHeader h{ { 'R', 'D', 'T', '1' }, seq, static_cast<uint16_t>(width), static_cast<uint16_t>(height), flags, 0 };
    std::vector<uint8_t> p(sizeof(h));
    memcpy(p.data(), &h, sizeof(h));
    return p;
}

inline void AddRect(std::vector<uint8_t>& packet, const Rect& r, const uint8_t* jpeg, size_t len) {
    RectHeader rh{ static_cast<uint16_t>(r.x), static_cast<uint16_t>(r.y), static_cast<uint16_t>(r.w),
                   static_cast<uint16_t>(r.h), static_cast<uint32_t>(len) };
    const uint8_t* b = reinterpret_cast<const uint8_t*>(&rh);
    packet.insert(packet.end(), b, b + sizeof(rh));
    packet.insert(packet.end(), jpeg, jpeg + len);
    PacketHeader h;
    memcpy(&h, packet.data(), sizeof(h));
    ++h.rects;
    memcpy(packet.data(), &h, sizeof(h));
}

// Validates a received packet; calls fn(rectHeader, jpegPointer) for every rectangle
template <class Fn>
bool Parse(const std::vector<uint8_t>& p, PacketHeader& h, Fn fn) {
    if (p.size() < sizeof(h)) return false;
    memcpy(&h, p.data(), sizeof(h));
    if (memcmp(h.magic, "RDT1", 4) != 0 || !h.width || !h.height || h.width > 16384 || h.height > 16384) return false;
    size_t off = sizeof(h);
    for (int i = 0; i < h.rects; ++i) {
        RectHeader r;
        if (p.size() - off < sizeof(r)) return false;
        memcpy(&r, p.data() + off, sizeof(r));
        off += sizeof(r);
        if (r.length > p.size() - off || r.x + r.w > h.width || r.y + r.h > h.height) return false;
        fn(r, p.data() + off);
        off += r.length;
    }
    return true;
}
} // namespace FrameCodec
