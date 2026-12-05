// 7.56 (stage 1 of standing alone): MM6 DX9's own HD pictures, made from MM6's originals, so the Graphics Enhancer's
// HD art is no longer needed. Three steps, each picture once (then kept in the texture cache):
//   1. the dithering cleaned: single pixels far from all their neighbours (MM6's 256-colour shading) replaced by the
//      middle colour round them - only those pixels, edges and detail untouched;
//   2. enlarged with Lanczos-3 (sharp, no blockiness; textures wrap round so they still tile without seams, sprites
//      are enlarged with their see-through edge premultiplied so no dark fringe appears);
//   3. sharpened (unsharp mask at the new size) so it does not look soft, and a sprite's outline made a clean,
//      narrow edge again.
// Plain C++ (no Windows), so test/upscale_view.cpp can show it on the real game files.
#pragma once
#include <stdint.h>
#include <math.h>
#include <vector>
#include <algorithm>
#include "wlod.h"

namespace up {

static inline float Lanczos3(float x) {
    x = fabsf(x); if (x < 1e-6f) return 1.0f; if (x >= 3.0f) return 0.0f;
    const float px = 3.14159265f * x;
    return 3.0f * sinf(px) * sinf(px / 3.0f) / (px * px);
}

// (1) the dithering's odd pixels replaced (opaque pixels only)
static inline void CleanDither(wl::Image& im) {
    const int W = im.w, H = im.h; if (W < 4 || H < 4) return;
    const std::vector<uint32_t> s = im.px;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        uint32_t c = s[(size_t)y * W + x]; if ((c >> 24) < 0x80) continue;
        int n = 0, close = 0; uint8_t ch[3][9];
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            uint32_t q = s[(size_t)yy * W + xx]; if ((q >> 24) < 0x80) continue;
            ch[0][n] = (uint8_t)(q >> 16); ch[1][n] = (uint8_t)(q >> 8); ch[2][n] = (uint8_t)q; n++;
            if (dx || dy) { int d = abs((int)((c >> 16) & 255) - (int)((q >> 16) & 255)) + abs((int)((c >> 8) & 255) - (int)((q >> 8) & 255)) + abs((int)(c & 255) - (int)(q & 255)); if (d < 90) close++; }
        }
        if (n < 6 || close > 1) continue;
        uint32_t o = c & 0xFF000000u;
        for (int k = 0; k < 3; k++) { std::nth_element(ch[k], ch[k] + n / 2, ch[k] + n); o |= (uint32_t)ch[k][n / 2] << (16 - 8 * k); }
        im.px[(size_t)y * W + x] = o;
    }
}

// one channel set enlarged by f along x then y (Lanczos-3); wrap = tiles round
static inline void Resample(const std::vector<float>* in, int nc, int W, int H, int f, bool wrap, std::vector<float>* out) {
    const int W2 = W * f, H2 = H * f;
    struct Tap { int i[6]; float w[6]; };
    auto taps = [&](int n, int n2) {
        std::vector<Tap> t(n2);
        for (int o = 0; o < n2; o++) {
            float c = (o + 0.5f) / f - 0.5f; int b = (int)floorf(c) - 2; float sum = 0;
            for (int k = 0; k < 6; k++) {
                int i = b + k; float w = Lanczos3(c - i);
                if (wrap) i = ((i % n) + n) % n; else i = std::max(0, std::min(n - 1, i));
                t[o].i[k] = i; t[o].w[k] = w; sum += w;
            }
            for (int k = 0; k < 6; k++) t[o].w[k] /= sum;
        }
        return t;
    };
    std::vector<Tap> tx = taps(W, W2), ty = taps(H, H2);
    std::vector<float> mid((size_t)W2 * H);
    for (int c = 0; c < nc; c++) {
        const std::vector<float>& s = in[c];
        for (int y = 0; y < H; y++) for (int x = 0; x < W2; x++) {
            const Tap& t = tx[x]; float v = 0; for (int k = 0; k < 6; k++) v += s[(size_t)y * W + t.i[k]] * t.w[k];
            mid[(size_t)y * W2 + x] = v;
        }
        out[c].assign((size_t)W2 * H2, 0.0f);
        for (int y = 0; y < H2; y++) { const Tap& t = ty[y];
            for (int x = 0; x < W2; x++) { float v = 0; for (int k = 0; k < 6; k++) v += mid[(size_t)t.i[k] * W2 + x] * t.w[k]; out[c][(size_t)y * W2 + x] = v; } }
    }
}

// (3) unsharp mask: v + amount * (v - blur(v)), blur = [1 4 6 4 1] / 16 each way
static inline void Sharpen(std::vector<float>& v, int W, int H, float amount, bool wrap) {
    std::vector<float> t(v.size()), b(v.size());
    auto at = [&](const std::vector<float>& s, int x, int y) {
        if (wrap) { x = ((x % W) + W) % W; y = ((y % H) + H) % H; } else { x = std::max(0, std::min(W - 1, x)); y = std::max(0, std::min(H - 1, y)); }
        return s[(size_t)y * W + x];
    };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) t[(size_t)y * W + x] = (at(v, x - 2, y) + 4 * at(v, x - 1, y) + 6 * at(v, x, y) + 4 * at(v, x + 1, y) + at(v, x + 2, y)) / 16.0f;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) b[(size_t)y * W + x] = (at(t, x, y - 2) + 4 * at(t, x, y - 1) + 6 * at(t, x, y) + 4 * at(t, x, y + 1) + at(t, x, y + 2)) / 16.0f;
    for (size_t i = 0; i < v.size(); i++) v[i] += amount * (v[i] - b[i]);
}

// a picture enlarged f times (2 or 4). sprite = has a see-through edge (not tiled)
static inline bool Upscale(const wl::Image& src, wl::Image& out, int f, bool sprite) {
    if (src.w < 2 || src.h < 2 || (f != 2 && f != 4)) return false;
    wl::Image im = src;
    if (sprite) for (auto& c : im.px) c = (c >> 24) < 0x80 ? 0 : (c | 0xFF000000u);
    CleanDither(im);
    const int W = im.w, H = im.h; const size_t N = (size_t)W * H;
    std::vector<float> ch[4];
    for (int k = 0; k < 4; k++) ch[k].resize(N);
    for (size_t i = 0; i < N; i++) {
        uint32_t c = im.px[i]; float a = sprite ? ((c >> 24) ? 1.0f : 0.0f) : 1.0f;
        ch[0][i] = ((c >> 16) & 255) * a; ch[1][i] = ((c >> 8) & 255) * a; ch[2][i] = (c & 255) * a; ch[3][i] = a;   // (premultiplied)
    }
    std::vector<float> o[4];
    Resample(ch, sprite ? 4 : 3, W, H, f, !sprite, o);
    const int W2 = W * f, H2 = H * f;
    for (int k = 0; k < 3; k++) Sharpen(o[k], W2, H2, 0.55f, !sprite);
    out.w = W2; out.h = H2; out.px.resize((size_t)W2 * H2);
    for (size_t i = 0; i < out.px.size(); i++) {
        float a = sprite ? o[3][i] : 1.0f, r = o[0][i], g = o[1][i], b = o[2][i];
        if (sprite) {
            if (a > 0.02f) { r /= a; g /= a; b /= a; } else r = g = b = 0;
            float e = std::max(0.0f, std::min(1.0f, (a - 0.35f) / 0.3f)); a = e * e * (3 - 2 * e);   // (a clean, narrow outline)
        }
        auto cl = [](float v) { return (uint32_t)std::max(0.0f, std::min(255.0f, v + 0.5f)); };
        out.px[i] = cl(a * 255.0f) << 24 | cl(r) << 16 | cl(g) << 8 | cl(b);
    }
    return true;
}

}  // namespace up
