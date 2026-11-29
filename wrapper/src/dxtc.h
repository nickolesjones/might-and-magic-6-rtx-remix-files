// 5.14: a small DXT1 / DXT5 (S3TC, BC1 / BC3) encoder for the GPU world's big textures: 4 bits (DXT1, no see-through
// texels) or 8 bits (DXT5) a texel instead of 32 - the managed copy in the 32-bit game's memory and the card's copy are
// 8x / 4x smaller. Bounding-box endpoints along the colours' main direction, inset; nearest-colour indices.
#pragma once
#include <stdint.h>
#include <string.h>
#include <vector>
#include <algorithm>

namespace dxtc {

static inline uint16_t To565(int r, int g, int b) {
    return (uint16_t)(((r * 31 + 127) / 255) << 11 | ((g * 63 + 127) / 255) << 5 | ((b * 31 + 127) / 255));
}
static inline void From565(uint16_t c, int& r, int& g, int& b) {
    r = (c >> 11) & 31; g = (c >> 5) & 63; b = c & 31;
    r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
}

// 16 texels (ARGB, row by row) -> 8 bytes of colour block. fourColour: always the 4-colour mode (DXT5 / DXT1 opaque)
static inline void ColourBlock(const uint32_t px[16], uint8_t out[8]) {
    int mn[3] = {255, 255, 255}, mx[3] = {0, 0, 0}, mean[3] = {0, 0, 0};
    for (int i = 0; i < 16; i++) for (int c = 0; c < 3; c++) { int v = (px[i] >> (16 - 8 * c)) & 255; mn[c] = std::min(mn[c], v); mx[c] = std::max(mx[c], v); mean[c] += v; }
    for (int c = 0; c < 3; c++) mean[c] = (mean[c] + 8) / 16;
    // the main direction's sign: channels running against the widest one swap their ends
    int wide = 0; for (int c = 1; c < 3; c++) if (mx[c] - mn[c] > mx[wide] - mn[wide]) wide = c;
    for (int c = 0; c < 3; c++) if (c != wide) {
        long cov = 0; for (int i = 0; i < 16; i++) { int a = ((px[i] >> (16 - 8 * wide)) & 255) - mean[wide], b = ((px[i] >> (16 - 8 * c)) & 255) - mean[c]; cov += (long)a * b; }
        if (cov < 0) std::swap(mn[c], mx[c]);
    }
    for (int c = 0; c < 3; c++) { int in = (mx[c] - mn[c]) / 16; mx[c] -= in; mn[c] += in; }
    uint16_t c0 = To565(mx[0], mx[1], mx[2]), c1 = To565(mn[0], mn[1], mn[2]);
    bool swapped = false;
    if (c0 < c1) { std::swap(c0, c1); swapped = true; }
    (void)swapped;
    uint32_t idx = 0;
    if (c0 != c1) {
        int pal[4][3]; From565(c0, pal[0][0], pal[0][1], pal[0][2]); From565(c1, pal[1][0], pal[1][1], pal[1][2]);
        for (int c = 0; c < 3; c++) { pal[2][c] = (2 * pal[0][c] + pal[1][c]) / 3; pal[3][c] = (pal[0][c] + 2 * pal[1][c]) / 3; }
        for (int i = 0; i < 16; i++) {
            int r = (px[i] >> 16) & 255, g = (px[i] >> 8) & 255, b = px[i] & 255, best = 0, bd = 1 << 30;
            for (int k = 0; k < 4; k++) { int dr = r - pal[k][0], dg = g - pal[k][1], db = b - pal[k][2], d = dr * dr * 3 + dg * dg * 4 + db * db * 2; if (d < bd) { bd = d; best = k; } }
            idx |= (uint32_t)best << (2 * i);
        }
    }
    out[0] = c0 & 255; out[1] = c0 >> 8; out[2] = c1 & 255; out[3] = c1 >> 8;
    out[4] = idx & 255; out[5] = (idx >> 8) & 255; out[6] = (idx >> 16) & 255; out[7] = idx >> 24;
}
static inline void AlphaBlock(const uint32_t px[16], uint8_t out[8]) {
    int a0 = 0, a1 = 255;
    for (int i = 0; i < 16; i++) { int a = px[i] >> 24; a0 = std::max(a0, a); a1 = std::min(a1, a); }
    out[0] = (uint8_t)a0; out[1] = (uint8_t)a1;
    uint64_t bits = 0;
    if (a0 != a1) {
        int pal[8] = {a0, a1}; for (int k = 1; k < 7; k++) pal[k + 1] = ((7 - k) * a0 + k * a1) / 7;
        for (int i = 0; i < 16; i++) {
            int a = px[i] >> 24, best = 0, bd = 1 << 30;
            for (int k = 0; k < 8; k++) { int d = abs(a - pal[k]); if (d < bd) { bd = d; best = k; } }
            bits |= (uint64_t)best << (3 * i);
        }
    }
    for (int k = 0; k < 6; k++) out[2 + k] = (uint8_t)(bits >> (8 * k));
}
// a level (w x h texels, any size) -> its blocks (rows of 4 x 4, edge texels repeated)
static inline void Compress(const uint32_t* px, int w, int h, bool dxt5, std::vector<uint8_t>& out) {
    int bw = (w + 3) / 4, bh = (h + 3) / 4, bs = dxt5 ? 16 : 8;
    size_t base = out.size(); out.resize(base + (size_t)bw * bh * bs);
    uint8_t* o = out.data() + base;
    for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
        uint32_t blk[16];
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) blk[y * 4 + x] = px[(size_t)std::min(h - 1, by * 4 + y) * w + std::min(w - 1, bx * 4 + x)];
        if (dxt5) { AlphaBlock(blk, o); ColourBlock(blk, o + 8); o += 16; }
        else { ColourBlock(blk, o); o += 8; }
    }
}
// the next smaller level (2 x 2 average)
static inline void Half(const std::vector<uint32_t>& src, int w, int h, std::vector<uint32_t>& dst, int& w2, int& h2) {
    w2 = std::max(1, w / 2); h2 = std::max(1, h / 2); dst.resize((size_t)w2 * h2);
    for (int y = 0; y < h2; y++) for (int x = 0; x < w2; x++) {
        int xs[2] = {std::min(w - 1, x * 2), std::min(w - 1, x * 2 + 1)}, ys[2] = {std::min(h - 1, y * 2), std::min(h - 1, y * 2 + 1)};
        uint32_t s[4] = {0, 0, 0, 0};
        for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) { uint32_t c = src[(size_t)ys[j] * w + xs[i]]; for (int k = 0; k < 4; k++) s[k] += (c >> (8 * k)) & 255; }
        dst[(size_t)y * w2 + x] = ((s[3] + 2) / 4) << 24 | ((s[2] + 2) / 4) << 16 | ((s[1] + 2) / 4) << 8 | ((s[0] + 2) / 4);
    }
}
static inline size_t LevelBytes(int w, int h, bool dxt5) { return (size_t)((w + 3) / 4) * ((h + 3) / 4) * (dxt5 ? 16 : 8); }

}  // namespace dxtc
