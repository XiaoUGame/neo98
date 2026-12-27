// SPDX-License-Identifier: GPL-2.0-or-later
// CPU readback of Metal BGRA pixels into the guest's unchanged pixel layout.
#pragma once
#include "../src/gpu_backend.h"
#include <cstddef>
#include <cstring>
namespace HostSurfacePixels
{
inline void PackChannel(unsigned mask, unsigned (&out)[256])
{
    unsigned shift = 0, bits = 0;
    if (mask) {
        while (!(mask & 1)) { mask >>= 1; ++shift; }
        while (mask & 1) { mask >>= 1; ++bits; }
    }
    for (unsigned v8 = 0; v8 < 256; ++v8) {
        const unsigned value = !bits ? 0 : bits >= 8 ? v8 << (bits - 8) :
                               (v8 * ((1u << bits) - 1) + 127) / 255;
        out[v8] = value << shift;
    }
}
// The ordered dither of a 16-bit card (D3DRENDERSTATE_DITHERENABLE): a 4x4
// Bayer threshold replaces the rounding of each colour channel narrower than
// eight bits, so a gradient keeps its slope instead of falling into bands of
// 32 or 64 steps. Alpha is not dithered.
struct DitherChannel
{
    unsigned shift = 0, bits = 0, levels = 0;
    explicit DitherChannel(unsigned mask)
    {
        if (!mask) return;
        while (!(mask & 1)) { mask >>= 1; ++shift; }
        while (mask & 1) { mask >>= 1; ++bits; }
        levels = (1u << bits) - 1;
    }
    // floor(v * levels / 255 + (2t + 1) / 32), t in 0..15: never above levels.
    // An intensity the channel holds exactly stays: a picture that was 16-bit
    // before must come back unchanged, however often it makes the round trip.
    unsigned Of(unsigned v8, unsigned threshold) const
    {
        if (!bits) return 0;
        if (bits >= 8) return (v8 << (bits - 8)) << shift;
        const unsigned nearest = (v8 * levels + 127) / 255;
        if ((nearest * 255 + levels / 2) / levels == v8) return nearest << shift;
        return ((32 * v8 * levels + 255 * (2 * threshold + 1)) / (32 * 255)) << shift;
    }
};
// `rgba`: red is the lowest byte of a pixel (Vulkan), not blue (Metal).
inline void FromBgraDithered(const Gpu::Surface &s, const unsigned *in, bool rgba = false)
{
    const unsigned red_at = rgba ? 0 : 16, blue_at = rgba ? 16 : 0;
    static constexpr unsigned char Bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const unsigned bytes = s.bit_count / 8;
    const DitherChannel red(s.r_mask), green(s.g_mask), blue(s.b_mask);
    unsigned alpha[256];
    PackChannel(s.a_mask, alpha);
    // The divisions once per intensity and threshold, not per pixel.
    unsigned short reds[16][256], greens[16][256], blues[16][256];
    for (unsigned t = 0; t < 16; ++t)
        for (unsigned v = 0; v < 256; ++v) {
            reds[t][v] = (unsigned short)red.Of(v, t);
            greens[t][v] = (unsigned short)green.Of(v, t);
            blues[t][v] = (unsigned short)blue.Of(v, t);
        }
    for (int y = 0; y < s.height; ++y) {
        unsigned char *row = s.bits + size_t(y) * size_t(s.pitch);
        const unsigned *src = in + size_t(y) * size_t(s.width);
        for (int x = 0; x < s.width; ++x) {
            const unsigned p = src[x], t = Bayer[y & 3][x & 3];
            const unsigned pixel = blues[t][(p >> blue_at) & 255] | greens[t][(p >> 8) & 255] |
                                   reds[t][(p >> red_at) & 255] | alpha[p >> 24];
            if (bytes == 1) row[x] = (unsigned char)pixel;
            else { row[x * 2] = pixel & 255; row[x * 2 + 1] = (pixel >> 8) & 255; }
        }
    }
}
// `dither` asks for the card's dither; it only changes surfaces of 8 and 16
// bits, whose channels are narrower than the GPU's eight.
inline void FromBgra(const Gpu::Surface &s, const unsigned *in, bool dither = false)
{
    const unsigned bytes = s.bit_count / 8;
    if (dither && (bytes == 1 || bytes == 2) && !s.indexed) { FromBgraDithered(s, in); return; }
    if (bytes == 4 && s.r_mask == 0xff0000 && s.g_mask == 0xff00 && s.b_mask == 0xff) {
        for (int y = 0; y < s.height; ++y)
            std::memcpy(s.bits + size_t(y) * size_t(s.pitch), in + size_t(y) * size_t(s.width), size_t(s.width) * 4);
        return;
    }
    // Masks and quantization stay constant across the picture. Move their
    // shifts and rounding out of the per-pixel loop without dropping bits.
    unsigned red[256], green[256], blue[256], alpha[256];
    PackChannel(s.r_mask, red); PackChannel(s.g_mask, green);
    PackChannel(s.b_mask, blue); PackChannel(s.a_mask, alpha);
    for (int y = 0; y < s.height; ++y) {
        unsigned char *row = s.bits + size_t(y) * size_t(s.pitch);
        const unsigned *src = in + size_t(y) * size_t(s.width);
        for (int x = 0; x < s.width; ++x) {
            const unsigned p = src[x];
            const unsigned pixel = blue[p & 255] | green[(p >> 8) & 255] | red[(p >> 16) & 255] | alpha[p >> 24];
            switch (bytes) {
            case 1: row[x] = (unsigned char)pixel; break;
            case 2: row[x * 2] = pixel & 255; row[x * 2 + 1] = (pixel >> 8) & 255; break;
            case 3: row[x * 3] = pixel & 255; row[x * 3 + 1] = (pixel >> 8) & 255; row[x * 3 + 2] = (pixel >> 16) & 255; break;
            default: row[x * 4] = pixel & 255; row[x * 4 + 1] = (pixel >> 8) & 255; row[x * 4 + 2] = (pixel >> 16) & 255; row[x * 4 + 3] = pixel >> 24; break;
            }
        }
    }
}
} // namespace HostSurfacePixels
