#pragma once
// BGRA <-> NV12, BT.709 limited range. Width and height must be even.
#include <cstddef>
#include <cstdint>

namespace ColorConvert {
inline uint8_t Clamp(int v) { return v < 0 ? 0 : (v > 255 ? 255 : static_cast<uint8_t>(v)); }

inline void BgraToNv12(const uint32_t* src, int width, int height, uint8_t* dst) {
    uint8_t* uv = dst + static_cast<size_t>(width) * height;
    for (int y = 0; y < height; y += 2) {
        const uint32_t* r0 = src + static_cast<size_t>(y) * width;
        const uint32_t* r1 = r0 + width;
        uint8_t* y0 = dst + static_cast<size_t>(y) * width;
        uint8_t* y1 = y0 + width;
        uint8_t* c = uv + static_cast<size_t>(y / 2) * width;
        for (int x = 0; x < width; x += 2) {
            const uint32_t p[4] = { r0[x], r0[x + 1], r1[x], r1[x + 1] };
            uint8_t* out[4] = { y0 + x, y0 + x + 1, y1 + x, y1 + x + 1 };
            int sr = 0, sg = 0, sb = 0;
            for (int i = 0; i < 4; ++i) {
                const int r = (p[i] >> 16) & 255, g = (p[i] >> 8) & 255, b = p[i] & 255;
                *out[i] = static_cast<uint8_t>(((47 * r + 157 * g + 16 * b + 128) >> 8) + 16);
                sr += r; sg += g; sb += b;
            }
            sr /= 4; sg /= 4; sb /= 4;
            c[x] = Clamp(((-26 * sr - 86 * sg + 112 * sb + 128) >> 8) + 128);
            c[x + 1] = Clamp(((112 * sr - 102 * sg - 10 * sb + 128) >> 8) + 128);
        }
    }
}

// stride: bytes per line of the NV12 planes; lines: height of the luma plane including padding
inline void Nv12ToBgra(const uint8_t* src, int stride, int lines, int width, int height, uint32_t* dst) {
    const uint8_t* uv = src + static_cast<size_t>(stride) * lines;
    for (int y = 0; y < height; ++y) {
        const uint8_t* l = src + static_cast<size_t>(y) * stride;
        const uint8_t* c = uv + static_cast<size_t>(y / 2) * stride;
        uint32_t* out = dst + static_cast<size_t>(y) * width;
        for (int x = 0; x < width; ++x) {
            const int yy = 298 * (l[x] - 16) + 128;
            const int u = c[x & ~1] - 128, v = c[(x & ~1) + 1] - 128;
            out[x] = 0xFF000000u | (Clamp((yy + 459 * v) >> 8) << 16) |
                     (Clamp((yy - 55 * u - 136 * v) >> 8) << 8) | Clamp((yy + 541 * u) >> 8);
        }
    }
}
} // namespace ColorConvert
