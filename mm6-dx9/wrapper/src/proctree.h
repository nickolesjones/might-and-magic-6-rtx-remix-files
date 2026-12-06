// MM6 DX9 4.92: procedural trees, grass tufts and their textures (pure code: no Direct3D; tested offline)
// Trees are made to stand in for MM6's tree pictures: the kind (conifer, broadleaf, bare) from the picture's name, the
// size, crown shape and colours from the picture itself, so a red maple stays red and a blue spruce blue.
#pragma once
#include "wlod.h"
#include <cmath>
#include <algorithm>

namespace pt {
using wl::Vtx; using wl::Image;

static inline uint32_t Hs(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }
struct Rng { uint32_t s; explicit Rng(uint32_t v) : s(v * 2654435761u + 12345) {} float f() { s = s * 1664525u + 1013904223u; return (Hs(s) & 0xFFFFFF) / 16777216.0f; } float r(float a, float b) { return a + (b - a) * f(); } };
static inline uint32_t Rgb(float r, float g, float b, int a = 255) {
    auto c = [](float v) { return (uint32_t)std::max(0, std::min(255, (int)v)); };
    return (uint32_t)a << 24 | c(r) << 16 | c(g) << 8 | c(b);
}

enum Kind { NONE = 0, CONIFER = 1, BROADLEAF = 2, BARE = 3, CHERRY = 4 };
// the kind of tree by MM6's picture name (4.93: only the height is taken from MM6 - every tree becomes a pine, a
// cherry in blossom or a full green tree; the bare ones too)
static inline Kind KindOf(const std::string& n) {
    // (4.96: regular full green trees everywhere - no pines; the red, pink and orange trees stay cherries in blossom)
    if (n == "tree03" || n == "tree04" || n == "tree34") return CHERRY;
    if (n == "fir" || n == "oak" || n == "oaknlo" || n.compare(0, 4, "tree") == 0) return BROADLEAF;
    return NONE;
}
// what is measured on the picture (fractions of its height; colours as 0xRRGGBB)
struct Shape { float aspect = 0.8f;      // width / height
               float crownBot = 0.35f;    // where the crown starts (from the ground)
               float crownW = 0.8f;       // the crown's widest (width / height)
               float trunkW = 0.04f;      // the trunk's width at the ground (width / height)
               uint32_t leaf = 0x3C6428, leaf2 = 0x5A8A3A, bark = 0x5A4636;
               bool cherry = false; };                // (7.05: set by Build - a cherry's trunk and roots)
static inline Shape Measure(const Image& im) {
    Shape s; if (im.w <= 0 || im.h <= 0) return s;
    s.aspect = im.w / (float)im.h;
    std::vector<int> wid(im.h, 0);
    double lr = 0, lg = 0, lb = 0, ln = 0, br = 0, bg = 0, bb = 0, bn = 0; double hr = 0, hg = 0, hb = 0, hn = 0;
    for (int y = 0; y < im.h; y++) {
        int a = -1, b = -1;
        for (int x = 0; x < im.w; x++) if ((im.px[(size_t)y * im.w + x] >> 24) >= 0x80) { if (a < 0) a = x; b = x; }
        wid[y] = a < 0 ? 0 : b - a + 1;
        for (int x = 0; x < im.w; x++) {
            uint32_t c = im.px[(size_t)y * im.w + x]; if ((c >> 24) < 0x80) continue;
            float r = (c >> 16) & 255, g = (c >> 8) & 255, bl = c & 255;
            if (y < im.h * 0.55f) { lr += r; lg += g; lb += bl; ln++; float l = r + g + bl; if (l > 250) { hr += r; hg += g; hb += bl; hn++; } }
            else if (y > im.h * 0.9f) { br += r; bg += g; bb += bl; bn++; }
        }
    }
    int maxW = 0; for (int w : wid) maxW = std::max(maxW, w);
    s.crownW = maxW / (float)im.h;
    // the trunk: the narrowest of the bottom 8% rows that have anything
    int tw = maxW; for (int y = (int)(im.h * 0.92f); y < im.h; y++) if (wid[y] > 0) tw = std::min(tw, wid[y]);
    s.trunkW = std::max(0.012f, std::min(0.07f, tw / (float)im.h));
    // the crown starts where the picture gets well wider than the trunk (from the bottom up)
    s.crownBot = 0.3f;
    for (int y = im.h - 1; y >= 0; y--) if (wid[y] > std::max(tw * 3, maxW / 3)) { s.crownBot = (im.h - 1 - y) / (float)im.h; break; }
    s.crownBot = std::max(0.05f, std::min(0.7f, s.crownBot));
    if (ln > 0) s.leaf = Rgb((float)(lr / ln), (float)(lg / ln), (float)(lb / ln)) & 0xFFFFFF;
    if (hn > 0) s.leaf2 = Rgb((float)(hr / hn), (float)(hg / hn), (float)(hb / hn)) & 0xFFFFFF; else s.leaf2 = s.leaf;
    if (bn > 0) s.bark = Rgb((float)(br / bn), (float)(bg / bn), (float)(bb / bn)) & 0xFFFFFF;
    return s;
}

// 4.93: the look of each kind - its own proportions and colours (not the picture's): a full green tree, a dark pine,
// a pink cherry in blossom
static inline Shape NiceShape(Kind k, uint32_t seed) {
    Rng rg(seed ^ 0xA5A5);
    Shape s;
    if (k == CONIFER) { s.crownW = rg.r(0.36f, 0.44f); s.crownBot = rg.r(0.26f, 0.38f); s.trunkW = 0.036f; s.leaf = 0x2E4A2A; s.leaf2 = 0x6E8A4C; s.bark = 0x7A5442; }
    else if (k == CHERRY) { s.crownW = rg.r(0.95f, 1.15f); s.crownBot = rg.r(0.36f, 0.44f); s.trunkW = 0.075f; s.leaf = 0xE68CB4; s.leaf2 = 0xFFD8E8; s.bark = 0x4A3632; }
    else { s.crownW = rg.r(0.82f, 1.0f); s.crownBot = rg.r(0.16f, 0.24f); s.trunkW = 0.05f; s.leaf = 0x355E22; s.leaf2 = 0x9CC05A; s.bark = 0x5E4E40; }
    s.aspect = s.crownW;
    return s;
}
// ---- textures
// bark: furrowed, running up the trunk (repeats across and along)
static inline Image BarkTex(uint32_t col) {
    Image im; im.w = 128; im.h = 256; im.px.resize(128 * 256);
    float R = (col >> 16) & 255, G = (col >> 8) & 255, B = col & 255;
    float l = (R + G + B) / 3; if (l < 40) { R += 30; G += 26; B += 22; }
    for (int y = 0; y < 256; y++) for (int x = 0; x < 128; x++) {
        float u = x / 128.0f * 6.2831853f, v = y / 256.0f * 6.2831853f, f = 0;
        for (int k = 1; k <= 5; k++) f += sinf(u * (3 * k + 1) + sinf(v * k * 2 + k) * 1.3f + k * 1.7f) / k;
        float n = 0.5f + 0.5f * sinf(u * 13 + v * 3) * sinf(v * 7 + u * 2);
        float ridge = std::max(0.0f, f) * 0.5f, k2 = 0.55f + ridge * 0.6f + n * 0.12f;
        // (4.94: dark scaly patches, as on a spruce's bark)
        float pa = sinf(u * 5 + sinf(v * 9) * 1.5f) * sinf(v * 11 + sinf(u * 4) * 1.2f) + 0.35f * sinf(u * 17 + v * 23);
        if (pa > 0.55f) k2 *= 0.55f;
        im.px[(size_t)y * 128 + x] = Rgb(R * k2, G * k2, B * k2);
    }
    return im;
}
// a conifer's branch seen from above: a twig (u along: 0 at the trunk, 1 at the tip) with needles all along both sides
static inline Image NeedleTex(uint32_t col, uint32_t col2) {
    Image im; im.w = 128; im.h = 64; im.px.assign(128 * 64, 0);
    float R = (col >> 16) & 255, G = (col >> 8) & 255, B = col & 255, R2 = (col2 >> 16) & 255, G2 = (col2 >> 8) & 255, B2 = col2 & 255;
    Rng rg(77);
    auto line = [&](float x0, float y0, float x1, float y1, uint32_t c) {
        int n = (int)(std::max(fabsf(x1 - x0), fabsf(y1 - y0)) * 2) + 1;
        for (int i = 0; i <= n; i++) { int x = (int)(x0 + (x1 - x0) * i / n), y = (int)(y0 + (y1 - y0) * i / n); if (x >= 0 && y >= 0 && x < 128 && y < 64) im.px[(size_t)y * 128 + x] = c; }
    };
    for (int i = 0; i < 1600; i++) {
        float t = rg.f(), x = 4 + t * 120, side = rg.f() < 0.5f ? -1.0f : 1.0f;
        float span = 30 * (1 - t * 0.55f) * rg.r(0.35f, 1.0f);                      // needles shorter towards the tip
        float cy = 32 + rg.r(-2, 2), ang = rg.r(0.35f, 1.0f);
        float k = rg.r(0.55f, 1.15f), m = rg.f();
        uint32_t c = Rgb((R + (R2 - R) * m) * k, (G + (G2 - G) * m) * k, (B + (B2 - B) * m) * k);
        line(x, cy, x + span * cosf(ang) * 0.6f, cy + side * span * sinf(ang), c);
    }
    line(0, 32, 127, 32, Rgb(70, 52, 38)); line(0, 33, 110, 33, Rgb(60, 44, 32));
    return im;
}
// 4.94: a spruce's hanging needle curtain: twigs hanging from the top edge, thick with short needles, thinning below
static inline Image HangTex(uint32_t col, uint32_t col2) {
    Image im; im.w = 64; im.h = 128; im.px.assign(64 * 128, 0);
    float R = (col >> 16) & 255, G = (col >> 8) & 255, B = col & 255, R2 = (col2 >> 16) & 255, G2 = (col2 >> 8) & 255, B2 = col2 & 255;
    Rng rg(55);
    auto put = [&](int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < 64 && y < 128) im.px[(size_t)y * 64 + x] = c; };
    for (int tw = 0; tw < 9; tw++) {
        float x0 = rg.r(4, 60), len = rg.r(60, 124), sway = rg.r(-6, 6);
        for (int s = 0; s < (int)len; s++) {
            float t = s / len, x = x0 + sway * t * t; int y = s;
            put((int)x, y, Rgb(70, 50, 36));
            int nn = 3;
            for (int k = 0; k < nn; k++) {
                float side = rg.f() < 0.5f ? -1.0f : 1.0f, nl = rg.r(3, 9) * (1 - t * 0.5f), ang = rg.r(0.5f, 1.2f);
                float m = rg.f(), kk = rg.r(0.6f, 1.15f) * (1.05f - 0.3f * t);
                uint32_t c = Rgb((R + (R2 - R) * m) * kk, (G + (G2 - G) * m) * kk, (B + (B2 - B) * m) * kk);
                for (int q = 0; q < (int)nl; q++) put((int)(x + side * q * sinf(ang)), y + (int)(q * cosf(ang)), c);
            }
        }
    }
    return im;
}
// a cluster of leaves (round, a bit ragged), shaded darker inside
static inline Image LeafTex(uint32_t col, uint32_t col2) {
    Image im; im.w = 128; im.h = 128; im.px.assign(128 * 128, 0);
    float R = (col >> 16) & 255, G = (col >> 8) & 255, B = col & 255, R2 = (col2 >> 16) & 255, G2 = (col2 >> 8) & 255, B2 = col2 & 255;
    Rng rg(91);
    for (int i = 0; i < 520; i++) {
        float a = rg.f() * 6.2831853f, r = powf(rg.f(), 0.6f) * 50, cx = 64 + cosf(a) * r, cy = 64 + sinf(a) * r;
        float la = rg.f() * 6.2831853f, len = rg.r(3.5f, 7.5f), wd = len * rg.r(0.4f, 0.6f);
        float out = r / 50, k = rg.r(0.6f, 1.05f) * (0.65f + 0.45f * out) * (cy < 64 ? 1.08f : 0.92f), m = rg.f() * (0.3f + 0.7f * out);
        float lr = (R + (R2 - R) * m) * k, lg = (G + (G2 - G) * m) * k, lb = (B + (B2 - B) * m) * k;
        float ca = cosf(la), sa = sinf(la);
        for (int y = (int)(cy - len) - 1; y <= (int)(cy + len) + 1; y++) for (int x = (int)(cx - len) - 1; x <= (int)(cx + len) + 1; x++) {
            if (x < 0 || y < 0 || x >= 128 || y >= 128) continue;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy, p = dx * ca + dy * sa, q = -dx * sa + dy * ca;
            float e = (p * p) / (len * len) + (q * q) / (wd * wd);
            if (e > 1) continue;
            float sh = 1.08f - 0.25f * e + (fabsf(q) < 0.6f ? 0.12f : 0);            // a lighter midrib
            im.px[(size_t)y * 128 + x] = Rgb(lr * sh, lg * sh, lb * sh);
        }
    }
    return im;
}
// cherry blossom: clusters of five-petalled pink flowers, a few young leaves among them
static inline Image BlossomTex(uint32_t col, uint32_t col2) {
    Image im; im.w = 128; im.h = 128; im.px.assign(128 * 128, 0);
    float R = (col >> 16) & 255, G = (col >> 8) & 255, B = col & 255, R2 = (col2 >> 16) & 255, G2 = (col2 >> 8) & 255, B2 = col2 & 255;
    Rng rg(131);
    auto disc = [&](float cx, float cy, float r, float cr, float cg, float cb) {
        for (int y = (int)(cy - r) - 1; y <= (int)(cy + r) + 1; y++) for (int x = (int)(cx - r) - 1; x <= (int)(cx + r) + 1; x++) {
            if (x < 0 || y < 0 || x >= 128 || y >= 128) continue;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy, e = (dx * dx + dy * dy) / (r * r); if (e > 1) continue;
            float sh = 1.06f - 0.18f * e; im.px[(size_t)y * 128 + x] = Rgb(cr * sh, cg * sh, cb * sh);
        } };
    for (int i = 0; i < 50; i++) {                                      // a few leaves underneath
        float a = rg.f() * 6.2831853f, r = sqrtf(rg.f()) * 44; disc(64 + cosf(a) * r, 64 + sinf(a) * r, rg.r(2.5f, 4.0f), 70, 110, 50);
    }
    for (int i = 0; i < 150; i++) {                                     // flowers: five petals round a darker heart
        float a = rg.f() * 6.2831853f, r = sqrtf(rg.f()) * 46, cx = 64 + cosf(a) * r, cy = 64 + sinf(a) * r, pr = rg.r(2.2f, 3.4f), rot = rg.f() * 6.28f;
        float m = rg.f(), k = rg.r(0.85f, 1.05f) * (cy < 64 ? 1.05f : 0.9f);
        float cr = (R + (R2 - R) * m) * k, cg = (G + (G2 - G) * m) * k, cb = (B + (B2 - B) * m) * k;
        for (int p = 0; p < 5; p++) { float pa = rot + p * 1.2566f; disc(cx + cosf(pa) * pr, cy + sinf(pa) * pr, pr * 0.75f, cr, cg, cb); }
        disc(cx, cy, pr * 0.45f, 200, 90, 120);
    }
    return im;
}
// a grass tuft: many thin blades fanning out from the root (bottom middle), dark at the root, light at the tips
static inline Image TuftTex(int variant) {
    Image im; im.w = 128; im.h = 128; im.px.assign(128 * 128, 0);
    static const float base[4][3] = {{20, 54, 22}, {26, 62, 24}, {30, 64, 26}, {18, 50, 26}};   // (7.35: lush green, as a real lawn)
    static const float tipc[4][3] = {{104, 172, 64}, {118, 184, 68}, {134, 182, 84}, {90, 162, 74}};
    Rng rg(300 + variant);
    int nb = 110;                                                  // (7.35: denser, finer)
    for (int i = 0; i < nb; i++) {
        float x0 = 64 + rg.r(-14, 14), lean = rg.r(-0.75f, 0.75f), h = rg.r(60, 124), bend = rg.r(-0.35f, 0.35f) + lean * 0.4f, w0 = rg.r(0.9f, 1.7f);
        bool dry = rg.f() < (variant == 2 ? 0.18f : 0.04f);
        float k = rg.r(0.8f, 1.12f);
        for (int s = 0; s < 120; s++) {
            float t = s / 119.0f, x = x0 + (lean * t + bend * t * t) * h * 0.55f, y = 127 - t * h, w = w0 * (1 - t * 0.85f);
            float cr = base[variant][0] + (tipc[variant][0] - base[variant][0]) * t, cg = base[variant][1] + (tipc[variant][1] - base[variant][1]) * t, cb = base[variant][2] + (tipc[variant][2] - base[variant][2]) * t;
            if (dry) { cr = cr * 0.6f + (160 + 40 * t) * 0.4f; cg = cg * 0.6f + (140 + 30 * t) * 0.4f; cb = cb * 0.6f + 80 * 0.4f; }
            for (int dx = (int)floorf(x - w); dx <= (int)ceilf(x + w); dx++) {
                int yy = (int)y; if (dx < 0 || dx >= 128 || yy < 0 || yy >= 128) continue;
                float e = fabsf(dx + 0.5f - x) / (w + 0.01f); if (e > 1) continue;
                float sh = k * (1.05f - 0.25f * e);
                im.px[(size_t)yy * 128 + dx] = Rgb(cr * sh, cg * sh, cb * sh);
            }
        }
    }
    return im;
}

// 6.69: the original tree's own leaves - a round patch cut out of the crown of MM6's (the enhancer's) picture,
// with the picture's own see-through gaps and a ragged round edge: every leaf card of the 3D crown shows the tree's
// real foliage (its colour - red, orange, green - and its leaf pattern) instead of generic painted leaves
static inline bool CrownLeafTex(const Image& im, float crownBot, Image& out) {
    if (im.w < 8 || im.h < 8) return false;
    int y1 = (int)(im.h * (1.0f - crownBot)), x0 = im.w, x1 = -1, ya = im.h, yb = -1;
    for (int y = 0; y < y1; y++) for (int x = 0; x < im.w; x++) if ((im.px[(size_t)y * im.w + x] >> 24) >= 0x80) { x0 = std::min(x0, x); x1 = std::max(x1, x); ya = std::min(ya, y); yb = std::max(yb, y); }
    if (x1 < x0 || yb < ya) return false;
    float cx = (x0 + x1) * 0.5f, cy = ya + (yb - ya) * 0.45f, side = std::max(6.0f, std::min(x1 - x0, yb - ya) * 0.42f);
    const int N = 128; out.w = out.h = N; out.px.assign((size_t)N * N, 0);
    int solid = 0;
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = (x + 0.5f) / N - 0.5f, v = (y + 0.5f) / N - 0.5f;
        float sx = cx + u * side * 2, sy = cy + v * side * 2;
        int ix = (int)floorf(sx), iy = (int)floorf(sy); float fx = sx - ix, fy = sy - iy;
        auto P = [&](int xx, int yy) { xx = std::max(0, std::min(im.w - 1, xx)); yy = std::max(0, std::min(im.h - 1, yy)); return im.px[(size_t)yy * im.w + xx]; };
        uint32_t c00 = P(ix, iy), c10 = P(ix + 1, iy), c01 = P(ix, iy + 1), c11 = P(ix + 1, iy + 1);
        float w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
        float a = ((c00 >> 24) * w00 + (c10 >> 24) * w10 + (c01 >> 24) * w01 + (c11 >> 24) * w11);
        auto ch = [&](int sh2) { return ((c00 >> sh2) & 255) * w00 + ((c10 >> sh2) & 255) * w10 + ((c01 >> sh2) & 255) * w01 + ((c11 >> sh2) & 255) * w11; };
        float r = sqrtf(u * u + v * v), ang = atan2f(v, u);
        float edge = 0.44f + 0.05f * sinf(ang * 7 + 1.3f) + 0.03f * sinf(ang * 13 + 0.4f);   // (a ragged round clump)
        if (a < 128 || r > edge) continue;
        // (6.85: small gaps between the leaves - sunlight comes through the crown in specks)
        { uint32_t hh = (uint32_t)(x / 5) * 73856093u ^ (uint32_t)(y / 5) * 19349663u; hh ^= hh >> 13; hh *= 0x5bd1e995u; hh ^= hh >> 15;
          if ((hh & 255) < 46 && r > edge * 0.25f) continue; }
        float sh = 1.12f - 0.18f * (r / edge);                           // (a touch darker inside the clump)
        out.px[(size_t)y * N + x] = Rgb(ch(16) * sh, ch(8) * sh, ch(0) * sh); solid++;
    }
    return solid > N * N / 6;
}
// 6.69: bark with depth - deep dark fissures wandering up the trunk between raised plates of wood, the plates
// lit on their edges, split across now and then, the wood's colour varying along them
static inline Image DeepBarkTex(uint32_t col) {
    Image im; im.w = 128; im.h = 256; im.px.resize(128 * 256);
    float R = (col >> 16) & 255, G = (col >> 8) & 255, B = col & 255;
    float l = (R + G + B) / 3; if (l < 24) { R += 20; G += 16; B += 12; }
    // (6.70: the plates are the original tree's trunk colour itself - the furrows darker than it, the lit edges lighter)
    R /= 0.86f; G /= 0.86f; B /= 0.86f;
    const int NF = 9;                                                    // fissures across (the texture wraps around the trunk)
    float fx[NF], ph[NF]; for (int i = 0; i < NF; i++) { fx[i] = (i + 0.5f + (float)((Hs(i * 77 + 5) & 255) / 255.0 - 0.5) * 0.5f) / NF; ph[i] = (Hs(i * 31 + 9) & 1023) / 1023.0f * 6.28f; }
    for (int y = 0; y < 256; y++) for (int x = 0; x < 128; x++) {
        float u = x / 128.0f, v = y / 256.0f;
        float best = 1, second = 1;
        for (int i = 0; i < NF; i++) {
            float c = fx[i] + 0.035f * sinf(v * 6.2831853f * 2 + ph[i]) + 0.018f * sinf(v * 6.2831853f * 5 + ph[i] * 2);
            float d = fabsf(u - c); d = std::min(d, 1 - d);
            if (d < best) { second = best; best = d; } else if (d < second) second = d;
        }
        float plateW = (best + second), t = best / std::max(1e-3f, plateW * 0.5f);   // 0 in the fissure .. 1 mid-plate
        float depth = t < 0.32f ? 0.16f + 0.56f * powf(t / 0.32f, 1.6f) : 0.72f + 0.28f * std::min(1.0f, (t - 0.32f) / 0.45f);   // (wide, deep, dark furrows)
        float lit = (t > 0.32f && t < 0.5f) ? 1.15f : 1.0f;              // (the plate's lit edge)
        float cross = sinf(v * 6.2831853f * 9 + floorf(u * NF) * 2.1f); if (cross > 0.93f) depth *= 0.6f;   // (splits across the plates)
        float grain = 0.88f + 0.12f * sinf(v * 6.2831853f * 40 + sinf(u * 30) * 2) * sinf(u * 6.2831853f * 11);
        float k = depth * lit * grain;
        im.px[(size_t)y * 128 + x] = Rgb(R * k, G * k, B * k);
    }
    return im;
}
// ---- meshes (local units: the tree 1 high, standing on 0,0,0; x y across, z up)
// 7.05 / 7.06: bark by the kind of tree, made to look like real wood. Each is a height field (built from wrapping
//  fractal noise, so it tiles round the trunk and up it), lit from above as real bark is - the ridges lit, the cracks
//  and furrows in shadow - with the colour varying over it as real bark does, all in the original tree's trunk colour:
//  furrowed (broadleaf: interlacing ridges and deep furrows, as an oak), scaly (pines: irregular plates in layers with
//  deep cracks between, warm red-brown inside the cracks), smooth (cherry: smooth sheen, scattered horizontal
//  lenticels, patches of the thin outer bark peeling to coppery bark below), peeling (dead trees: silver-grey
//  weathered wood with long grain and checks, ragged leftover patches of dark bark).
namespace bk {
static inline float Lat(int x, int y, int px, int py, uint32_t sd) { x = ((x % px) + px) % px; y = ((y % py) + py) % py; return (Hs((uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663) ^ sd) & 0xFFFF) / 65535.0f; }
static inline float VNoise(float u, float v, int px, int py, uint32_t sd) {   // u, v in 0..1, px, py cells (wraps)
    float x = u * px, y = v * py; int ix = (int)floorf(x), iy = (int)floorf(y); float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = Lat(ix, iy, px, py, sd), b = Lat(ix + 1, iy, px, py, sd), c = Lat(ix, iy + 1, px, py, sd), d = Lat(ix + 1, iy + 1, px, py, sd);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
static inline float Fbm(float u, float v, int px, int py, uint32_t sd, int oct = 5) {
    float s = 0, w = 0.5f, t = 0;
    for (int o = 0; o < oct; o++) { s += w * VNoise(u, v, px, py, sd + o * 1013); t += w; w *= 0.5f; px *= 2; py *= 2; }
    return s / t;
}
static inline float Smooth(float a, float b, float x) { float t = std::max(0.0f, std::min(1.0f, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
// shade a height field into a picture: h (0 deep .. 1 high), tint per pixel (multiplies the colour)
static inline Image Shade(int W, int H, const std::vector<float>& h, const std::vector<float>& tr, const std::vector<float>& tg, const std::vector<float>& tb, float relief) {
    Image im; im.w = W; im.h = H; im.px.resize((size_t)W * H);
    const float Lx = -0.45f, Ly = 0.55f, Lz = 0.70f;                       // (light from above, a little to one side)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        auto at = [&](int xx, int yy) { xx = (xx + W) % W; yy = (yy + H) % H; return h[(size_t)yy * W + xx]; };
        float gx = (at(x + 1, y) - at(x - 1, y)) * relief, gy = (at(x, y - 1) - at(x, y + 1)) * relief;
        float nl = 1.0f / sqrtf(gx * gx + gy * gy + 1), nx = -gx * nl, ny = -gy * nl, nz = nl;
        float dif = std::max(0.0f, nx * Lx + ny * Ly + nz * Lz);
        float hh = h[(size_t)y * W + x];
        float ao = 0.42f + 0.58f * Smooth(0.0f, 0.55f, hh);                 // (deep in the cracks: dark)
        float k = (0.38f + 0.78f * dif) * ao;
        size_t i = (size_t)y * W + x;
        im.px[i] = Rgb(std::min(255.0f, tr[i] * k), std::min(255.0f, tg[i] * k), std::min(255.0f, tb[i] * k));
    }
    return im;
}
static inline void Base(uint32_t col, float& R, float& G, float& B) { R = (col >> 16) & 255; G = (col >> 8) & 255; B = col & 255; if ((R + G + B) / 3 < 28) { R += 24; G += 17; B += 11; } }
}
static inline Image FurrowedBarkTex(uint32_t col) {
    const int W = 256, H = 512; float R, G, B; bk::Base(col, R, G, B); R *= 1.12f; G *= 1.12f; B *= 1.10f;
    std::vector<float> h((size_t)W * H), tr(h.size()), tg(h.size()), tb(h.size());
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float u = x / (float)W, v = y / (float)H;
        float wu = u + 0.06f * (bk::Fbm(u, v, 4, 8, 11, 3) - 0.5f);          // (the ridges wander and join)
        float n = bk::Fbm(wu, v, 6, 2, 21, 4);                              // (stretched up the trunk)
        float ridge = bk::Smooth(0.04f, 0.42f, fabsf(n * 2 - 1) + 0.04f * (bk::Fbm(u, v, 16, 32, 23, 2) - 0.5f));   // (furrows along the noise's middle line: long, splitting and joining)    // (ridged: plates with deep furrows)
        float splits = bk::Fbm(u, v, 14, 10, 31, 2); float cut = bk::Smooth(0.72f, 0.80f, splits) * bk::Smooth(0.35f, 0.7f, ridge);
        float det = bk::Fbm(u, v, 32, 64, 41, 3);
        float hh = std::max(0.0f, std::min(1.0f, ridge * 0.85f + det * 0.2f - cut * 0.35f));
        size_t i = (size_t)y * W + x; h[i] = hh;
        float var = 0.82f + 0.36f * bk::Fbm(u, v, 3, 6, 51, 3);              // (patches lighter and darker)
        float moss = bk::Smooth(0.62f, 0.75f, bk::Fbm(u, v, 4, 6, 61, 4)) * (1 - hh) * 0.35f;   // (a little green in the furrows)
        tr[i] = R * var * (1 - moss * 0.45f); tg[i] = G * var * (1 + moss * 0.25f); tb[i] = B * var * (1 - moss * 0.4f);
    }
    return bk::Shade(W, H, h, tr, tg, tb, 14.0f);
}
static inline Image ScalyBarkTex(uint32_t col) {
    const int W = 256, H = 512; float R, G, B; bk::Base(col, R, G, B); R *= 1.18f; G *= 1.04f; B *= 0.94f;
    std::vector<float> h((size_t)W * H), tr(h.size()), tg(h.size()), tb(h.size());
    const int NC = 150; float cx[NC], cy[NC], sh[NC], tl[NC];
    for (int i = 0; i < NC; i++) { cx[i] = (Hs(i * 13 + 7) & 4095) / 4096.0f; cy[i] = (Hs(i * 29 + 3) & 4095) / 4096.0f; sh[i] = (Hs(i * 53 + 1) & 255) / 255.0f; tl[i] = ((Hs(i * 91 + 5) & 255) / 255.0f - 0.5f) * 0.6f; }
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float u = x / (float)W, v = y / (float)H;
        float wu = u + 0.03f * (bk::Fbm(u, v, 6, 12, 71, 3) - 0.5f), wv = v + 0.02f * (bk::Fbm(u, v, 6, 12, 72, 3) - 0.5f);
        float b1 = 9, b2 = 9; int bi = 0; float ddy = 0;
        for (int i = 0; i < NC; i++) {
            float dx = wu - cx[i]; dx -= floorf(dx + 0.5f); float dy = wv - cy[i]; dy -= floorf(dy + 0.5f);
            float d = sqrtf(dx * dx + dy * dy * 0.30f);                       // (plates longer than wide)
            if (d < b1) { b2 = b1; b1 = d; bi = i; ddy = dy; } else if (d < b2) b2 = d;
        }
        float edge = b2 - b1;
        float cw = 0.010f + 0.022f * bk::Fbm(u, v, 8, 16, 75, 3); float crack = bk::Smooth(0.0f, cw, edge); crack = sqrtf(crack);
        float slope = 0.5f + ddy * 3.5f + tl[bi];                         // (each plate a tilted scale, its top edge raised)
        float flake = bk::Fbm(u, v, 24, 48, 81, 3);
        float hh = std::max(0.0f, std::min(1.0f, crack * (0.45f + 0.25f * std::max(0.0f, std::min(1.0f, slope)) + 0.25f * flake)));
        size_t i = (size_t)y * W + x; h[i] = hh;
        float var = 0.78f + 0.42f * sh[bi];
        float inner = 1 - crack;                                         // (warm red-brown in the cracks, grey-brown on the plates)
        float grey = 0.12f * bk::Fbm(u, v, 8, 16, 91, 3);
        tr[i] = R * var * (1 - grey) * (1 + 0.25f * inner); tg[i] = G * var * (1 - grey * 0.6f) * (1 - 0.05f * inner); tb[i] = B * var * (1 - grey * 0.3f) * (1 - 0.15f * inner);
        float l = (tr[i] + tg[i] + tb[i]) / 3; tr[i] += (l - tr[i]) * grey; tg[i] += (l - tg[i]) * grey; tb[i] += (l - tb[i]) * grey;
    }
    return bk::Shade(W, H, h, tr, tg, tb, 7.0f);
}
static inline Image SmoothBarkTex(uint32_t col) {
    const int W = 256, H = 512; float R, G, B; bk::Base(col, R, G, B); R *= 1.10f; G *= 0.92f; B *= 0.92f;
    std::vector<float> h((size_t)W * H), tr(h.size()), tg(h.size()), tb(h.size());
    const int NL = 170; float lx[NL], ly[NL], lw[NL];                  // lenticels: scattered short horizontal slits
    for (int i = 0; i < NL; i++) { lx[i] = (Hs(i * 17 + 2) & 4095) / 4096.0f; ly[i] = (Hs(i * 37 + 9) & 4095) / 4096.0f; lw[i] = 0.025f + 0.045f * ((Hs(i * 59 + 4) & 255) / 255.0f); }
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float u = x / (float)W, v = y / (float)H;
        float hh = 0.72f + 0.12f * bk::Fbm(u, v, 6, 6, 101, 4) + 0.05f * bk::Fbm(u, v, 3, 40, 102, 2);   // (smooth, with faint rings)
        float len = 0;
        for (int i = 0; i < NL; i++) {
            float dx = u - lx[i]; dx -= floorf(dx + 0.5f); float dy = v - ly[i]; dy -= floorf(dy + 0.5f);
            if (fabsf(dy) > 0.006f || fabsf(dx) > lw[i]) continue;
            float e = (dx / lw[i]) * (dx / lw[i]) + (dy / 0.0035f) * (dy / 0.0035f);
            if (e < 1) len = std::max(len, (1 - e) * (0.4f + 0.6f * ((Hs(i * 7 + 1) & 255) / 255.0f)));
        }
        hh -= len * 0.3f;
        // peeling: patches where the thin outer layer has come away, curling at a ragged edge
        float pn = bk::Fbm(u, v, 2, 24, 111, 5);                              // (stretched round the trunk: strips)
        float peel = bk::Smooth(0.60f, 0.63f, pn), rim = bk::Smooth(0.57f, 0.60f, pn) * (1 - peel);
        hh = hh * (1 - peel * 0.25f) + rim * 0.25f;
        size_t i = (size_t)y * W + x; h[i] = std::max(0.0f, std::min(1.0f, hh));
        float var = 0.9f + 0.2f * bk::Fbm(u, v, 4, 8, 121, 3);
        float sheen = 1 + 0.12f * powf(std::max(0.0f, sinf(u * 6.2831853f + 0.8f)), 6);   // (a soft glossy highlight)
        float r = R * var * sheen, g = G * var * sheen, b2 = B * var * sheen;
        if (peel > 0) { float c = peel; r = r * (1 - c) + c * std::min(255.0f, R * 1.18f + 12); g = g * (1 - c) + c * std::min(255.0f, G * 1.06f + 6); b2 = b2 * (1 - c) + c * B * 0.92f; }   // (coppery under-bark)
        if (len > 0) { r *= 1 - 0.35f * len; g *= 1 - 0.32f * len; b2 *= 1 - 0.28f * len; }
        tr[i] = r; tg[i] = g; tb[i] = b2;
    }
    return bk::Shade(W, H, h, tr, tg, tb, 5.0f);
}
static inline Image PeelingBarkTex(uint32_t col) {
    const int W = 256, H = 512; float R, G, B; bk::Base(col, R, G, B);
    std::vector<float> h((size_t)W * H), tr(h.size()), tg(h.size()), tb(h.size());
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float u = x / (float)W, v = y / (float)H;
        float wu = u + 0.04f * (bk::Fbm(u, v, 3, 4, 131, 3) - 0.5f);
        float grain = bk::Fbm(wu, v, 40, 3, 141, 3);                       // (long fibres of the bare wood)
        float check = bk::Fbm(wu, v, 10, 2, 151, 2); float cut = bk::Smooth(0.70f, 0.74f, check) * (1 - bk::Smooth(0.74f, 0.78f, check));
        float bark = bk::Smooth(0.50f, 0.53f, bk::Fbm(u, v, 4, 6, 161, 5));  // (ragged patches of the old bark still on)
        float edge = bk::Smooth(0.47f, 0.50f, bk::Fbm(u, v, 4, 6, 161, 5)) * (1 - bark);
        float hw = 0.45f + 0.35f * grain - cut * 0.4f;
        float hb = 0.80f + 0.2f * (1 - fabsf(bk::Fbm(u, v, 12, 8, 171, 3) * 2 - 1));
        float hh = hw * (1 - bark) + hb * bark + edge * 0.15f;
        size_t i = (size_t)y * W + x; h[i] = std::max(0.0f, std::min(1.0f, hh));
        float wv = 0.85f + 0.3f * grain;                                    // (weathered silver-grey wood, a little warm)
        float wr = 138 * wv, wg = 132 * wv, wb = 122 * wv;
        float lum = (R + G + B) / 3, br = (R * 0.5f + lum * 0.5f) * 0.8f, bg = (G * 0.5f + lum * 0.5f) * 0.8f, bb = (B * 0.5f + lum * 0.5f) * 0.8f;
        float lich = bk::Smooth(0.70f, 0.80f, bk::Fbm(u, v, 5, 10, 181, 4)) * bark * 0.5f;   // (pale lichen on the old bark)
        tr[i] = wr * (1 - bark) + (br * (1 - lich) + 140 * lich) * bark;
        tg[i] = wg * (1 - bark) + (bg * (1 - lich) + 142 * lich) * bark;
        tb[i] = wb * (1 - bark) + (bb * (1 - lich) + 118 * lich) * bark;
    }
    return bk::Shade(W, H, h, tr, tg, tb, 7.0f);
}
struct Mesh { std::vector<Vtx> bark, foliage, hang; };   // (4.94 hang: a spruce's hanging needle curtains, their own texture)
static inline void Quad(std::vector<Vtx>& o, const float* a, const float* b, const float* c, const float* d, const float* n, float u0, float v0, float u1, float v1) {
    Vtx A(a[0], a[1], a[2], u0, v0), B(b[0], b[1], b[2], u1, v0), C(c[0], c[1], c[2], u1, v1), D(d[0], d[1], d[2], u0, v1);
    for (Vtx* q : {&A, &B, &C, &D}) { q->nx = n[0]; q->ny = n[1]; q->nz = n[2]; }
    o.push_back(A); o.push_back(B); o.push_back(C); o.push_back(A); o.push_back(C); o.push_back(D);
}
// a tapering tube from p0 (radius r0) to p1 (radius r1); bark repeats around and along
// 7.09: every piece of wood closed - each tube ends in a rounded cap at both ends (a dome of two rings), so where
//  pieces meet at an angle (a bending trunk or root, a branch leaving the trunk) the joint is filled, round, as wood
//  grows - no chopped gaps or open, hollow ends showing - and a branch's tip or a broken stub is closed off
static inline void Tube(std::vector<Vtx>& o, const float* p0, const float* p1, float r0, float r1, int sides, float vScale) {
    float ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2], L = sqrtf(ax * ax + ay * ay + az * az);
    if (L < 1e-5f) return;
    ax /= L; ay /= L; az /= L;
    float ux = 0, uy = 0, uz = 1; if (fabsf(az) > 0.9f) { ux = 1; uz = 0; }
    float bx = ay * uz - az * uy, by = az * ux - ax * uz, bz = ax * uy - ay * ux, bl = sqrtf(bx * bx + by * by + bz * bz); bx /= bl; by /= bl; bz /= bl;
    float cx = ay * bz - az * by, cy = az * bx - ax * bz, cz = ax * by - ay * bx;
    // rings along the axis: the back dome, the tube, the front dome. ring: (offset along the axis from its end, radius
    //  factor, the normal's lean along the axis)
    struct Ring { float c[3]; float r, lean; float v; };
    Ring rs[6]; int nr = 0;
    auto ring = [&](const float* e, float off, float rf, float lean, float v) { Ring& q = rs[nr++]; q.c[0] = e[0] + ax * off; q.c[1] = e[1] + ay * off; q.c[2] = e[2] + az * off; q.r = rf; q.lean = lean; q.v = v; };
    ring(p0, -r0 * 0.95f, 0.0f, -1.0f, -r0 * vScale);                  // (the back dome's point)
    ring(p0, -r0 * 0.62f, r0 * 0.78f, -0.62f, -r0 * 0.6f * vScale);
    ring(p0, 0, r0, 0, 0);
    ring(p1, 0, r1, 0, L * vScale);
    ring(p1, r1 * 0.62f, r1 * 0.78f, 0.62f, (L + r1 * 0.6f) * vScale);
    ring(p1, r1 * 0.95f, 0.0f, 1.0f, (L + r1) * vScale);               // (the front dome's point)
    for (int k = 0; k + 1 < nr; k++) {
        const Ring& A0 = rs[k]; const Ring& A1 = rs[k + 1];
        for (int s = 0; s < sides; s++) {
            float a0 = 6.2831853f * s / sides, a1 = 6.2831853f * (s + 1) / sides;
            float n0[3] = {cosf(a0) * bx + sinf(a0) * cx, cosf(a0) * by + sinf(a0) * cy, cosf(a0) * bz + sinf(a0) * cz};
            float n1[3] = {cosf(a1) * bx + sinf(a1) * cx, cosf(a1) * by + sinf(a1) * cy, cosf(a1) * bz + sinf(a1) * cz};
            auto mk = [&](const Ring& R, const float* n, float u) {
                Vtx v(R.c[0] + n[0] * R.r, R.c[1] + n[1] * R.r, R.c[2] + n[2] * R.r, u, R.v);
                float side = sqrtf(std::max(0.0f, 1 - R.lean * R.lean));
                v.nx = n[0] * side + ax * R.lean; v.ny = n[1] * side + ay * R.lean; v.nz = n[2] * side + az * R.lean;
                return v;
            };
            Vtx A = mk(A0, n0, (float)s / sides), B = mk(A0, n1, (float)(s + 1) / sides), C = mk(A1, n1, (float)(s + 1) / sides), D = mk(A1, n0, (float)s / sides);
            if (A0.r > 0) { o.push_back(A); o.push_back(B); o.push_back(C); }
            if (A1.r > 0 || A0.r > 0) { o.push_back(A); o.push_back(C); o.push_back(D); }
        }
    }
}
// 6.69: the foot of a tree - the trunk flaring out at the ground and roots reaching into it
// 7.05: by kind - broadleaf (style 0): a broad buttressed foot and thick surface roots snaking out over the ground;
//  conifer (1): a narrow flare, many thin shallow roots; cherry (2): a small smooth flare, few roots; dead tree (3):
//  the roots laid bare - long, gnarled, lying on the ground
// 7.09: the roots sit where a real tree's do - each grows out of the trunk's foot just above the ground (from inside
//  the trunk, so there is no gap where it leaves it), arches down to the ground within a trunk's width, then runs
//  out along the ground half sunk in it (a dead tree's lie mostly on top), getting thinner, and dives into the
//  ground at its end. The flare is the trunk widening smoothly into them, a trunk's width high - not a step.
static inline void RootFlare(std::vector<Vtx>& o, float r0, uint32_t seed, int style = 0) {
    Rng rg(seed ^ 0x5EED);
    const float flare[4] = {2.0f, 1.45f, 1.35f, 1.7f};
    {   // the flare: three rings (wide at the ground, curving up into the trunk)
        float z0[3] = {0, 0, -0.03f}, z1[3] = {0, 0, r0 * 0.7f}, z2[3] = {0, 0, r0 * 2.6f};
        Tube(o, z0, z1, r0 * flare[style], r0 * (1 + (flare[style] - 1) * 0.45f), 14, 3.0f);
        Tube(o, z1, z2, r0 * (1 + (flare[style] - 1) * 0.45f), r0 * 1.02f, 14, 3.0f);
    }
    int n = style == 1 ? 8 + (int)(rg.f() * 3) : style == 2 ? 3 + (int)(rg.f() * 2) : 5 + (int)(rg.f() * 2);
    for (int i = 0; i < n; i++) {
        float a = 6.2831853f * i / n + rg.r(-0.3f, 0.3f);
        float len = r0 * (style == 1 ? rg.r(2.0f, 3.0f) : style == 2 ? rg.r(1.6f, 2.2f) : style == 3 ? rg.r(3.0f, 4.2f) : rg.r(2.6f, 3.8f));
        float th = (style == 1 ? 0.38f : style == 2 ? 0.45f : 0.62f) * rg.r(0.8f, 1.15f);
        float sink = style == 3 ? 0.15f : 0.5f;                       // (how much of the root is in the ground)
        // the path: from inside the trunk, out and down to the ground, then along it
        const int NP = 7; float P[NP][3], Rr[NP]; float ang = a;
        for (int k = 0; k < NP; k++) {
            float t = k / (float)(NP - 1);
            if (k > 1) ang += rg.r(-0.16f, 0.16f);
            float rad = k == 0 ? r0 * 0.3f : k == 1 ? r0 * 1.05f : r0 * 1.05f + (len - r0 * 1.05f) * (k - 1) / (float)(NP - 2);
            float rr = r0 * th * (k == 0 ? 1.5f : k == 1 ? 1.2f : 1.0f - 0.82f * powf((k - 1) / (float)(NP - 2), 0.8f));
            float z = k == 0 ? r0 * 1.7f : k == 1 ? r0 * 0.75f : rr * (0.5f - sink) * 2.0f;
            if (k == NP - 1) z = -rr * 1.4f;                             // (into the ground at its end)
            if (style == 3 && k > 1 && k < NP - 1) z += r0 * 0.12f * sinf(t * 9.0f + a);   // (a dead tree's: gnarled, over the ground)
            P[k][0] = cosf(ang) * rad; P[k][1] = sinf(ang) * rad; P[k][2] = z; Rr[k] = rr;
        }
        for (int k = 0; k + 1 < NP; k++) Tube(o, P[k], P[k + 1], Rr[k], Rr[k + 1], 7, 3.0f);
    }
}
// 7.05: knots and burls on a trunk - a few rounded bulges where old branches were
static inline void Knots(std::vector<Vtx>& o, const float* p0, const float* p1, float r, uint32_t seed, int n) {
    Rng rg(seed ^ 0xC0FFEE);
    for (int i = 0; i < n; i++) {
        float t = rg.r(0.15f, 0.85f), a = rg.f() * 6.2831853f, c[3] = {p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t, p0[2] + (p1[2] - p0[2]) * t};
        float k = r * rg.r(0.35f, 0.55f), out = r * 0.75f;
        float b0[3] = {c[0] + cosf(a) * out * 0.6f, c[1] + sinf(a) * out * 0.6f, c[2] - k * 0.5f}, b1[3] = {c[0] + cosf(a) * out, c[1] + sinf(a) * out, c[2] + k * 0.4f};
        Tube(o, b0, b1, k * 0.9f, k * 0.35f, 6, 3.0f);
    }
}
// 4.94: a tall northern spruce (as in Skyrim's forests): a long straight trunk bare below (a few dead stubs), the
// crown in the upper half - narrow, layers of branches reaching out and drooping at their tips, curtains of needle
// sprays hanging from them
static inline void Conifer(const Shape& sh, uint32_t seed, Mesh& m) {
    Rng rg(seed);
    float R = std::max(0.10f, sh.crownW * 0.5f), r0 = std::max(0.012f, sh.trunkW * 0.5f), bot = std::min(0.6f, sh.crownBot);
    float lean[2] = {rg.r(-0.012f, 0.012f), rg.r(-0.012f, 0.012f)};
    // the trunk in four pieces (a slight curve), tapering to the tip
    RootFlare(m.bark, r0, seed, 1);                                  // (6.69; 7.05: a conifer's shallow roots)
    float prev[3] = {0, 0, -0.02f}; float pr = r0;
    for (int k = 1; k <= 4; k++) {
        float t = k / 4.0f, p[3] = {lean[0] * t * t * 4, lean[1] * t * t * 4, t * 1.0f}, rr = r0 * (1 - t * 0.9f);
        Tube(m.bark, prev, p, pr, rr, 10, 2.5f);
        prev[0] = p[0]; prev[1] = p[1]; prev[2] = p[2]; pr = rr;
    }
    auto trunkAt = [&](float z, float* o) { o[0] = lean[0] * z * z * 4; o[1] = lean[1] * z * z * 4; o[2] = z; };
    // dead stubs on the bare trunk
    for (int i = 0; i < 7; i++) {
        float z = rg.r(0.12f, bot), a = rg.f() * 6.2831853f, c[3]; trunkAt(z, c);
        float l = rg.r(0.02f, 0.06f), e[3] = {c[0] + cosf(a) * l, c[1] + sinf(a) * l, c[2] - l * 0.3f};
        Tube(m.bark, c, e, r0 * 0.18f, r0 * 0.03f, 4, 2.0f);
    }
    int whorls = 30;
    for (int w = 0; w < whorls; w++) {
        float t = w / (float)(whorls - 1), z = bot + (0.99f - bot) * t;
        float L = R * (0.18f + 0.82f * powf(1 - t, 0.8f)) * rg.r(0.8f, 1.15f);
        if (t < 0.12f) L *= 0.75f + 2.0f * t;                                // the lowest layer a little shorter
        int nb = 5 + (int)(rg.f() * 3); float off = rg.f() * 6.2831853f;
        for (int b = 0; b < nb; b++) {
            float a = off + 6.2831853f * b / nb + rg.r(-0.25f, 0.25f), dx = cosf(a), dy = sinf(a), px = -dy, py = dx;
            float root[3]; trunkAt(z, root);
            // the branch: out and slightly up, then drooping (three points)
            float up = rg.r(0.02f, 0.12f), droop = rg.r(0.25f, 0.45f) * L;
            float mid[3] = {root[0] + dx * L * 0.55f, root[1] + dy * L * 0.55f, root[2] + L * up};
            float tip[3] = {root[0] + dx * L, root[1] + dy * L, root[2] + L * up - droop};
            Tube(m.bark, root, mid, r0 * 0.12f * (1 - t * 0.6f), r0 * 0.05f, 4, 2.0f);
            float n[3] = {dx * 0.55f, dy * 0.55f, 0.83f};
            // flat sprays along the branch (seen from above and below), drooping with it
            auto spray = [&](const float* p0, const float* p1, float wd) {
                float A[3] = {p0[0] - px * wd * 0.4f, p0[1] - py * wd * 0.4f, p0[2]}, B[3] = {p1[0] - px * wd, p1[1] - py * wd, p1[2] - wd * 0.15f};
                float C[3] = {p1[0] + px * wd, p1[1] + py * wd, p1[2] - wd * 0.15f}, D[3] = {p0[0] + px * wd * 0.4f, p0[1] + py * wd * 0.4f, p0[2]};
                Vtx a(A[0], A[1], A[2], 0, 0.3f), b(B[0], B[1], B[2], 1, 0), c(C[0], C[1], C[2], 1, 1), d(D[0], D[1], D[2], 0, 0.7f);
                for (Vtx* q : {&a, &b, &c, &d}) { q->nx = n[0]; q->ny = n[1]; q->nz = n[2]; }
                m.foliage.push_back(a); m.foliage.push_back(b); m.foliage.push_back(c); m.foliage.push_back(a); m.foliage.push_back(c); m.foliage.push_back(d);
            };
            spray(root, mid, L * 0.28f);
            spray(mid, tip, L * 0.34f);
            // curtains hanging from the branch (vertical cards, the needle sprays' twigs hanging down)
            for (int c = 0; c < 2; c++) {
                float f = c == 0 ? 0.45f : 0.85f, hx = root[0] + (tip[0] - root[0]) * f, hy = root[1] + (tip[1] - root[1]) * f;
                float hz = (c == 0 ? mid[2] : root[2] + (tip[2] - root[2]) * f + droop * 0.1f);
                float hl = L * rg.r(0.22f, 0.36f), hw = L * 0.22f;
                Vtx a(hx - px * hw, hy - py * hw, hz, 0, 0), b(hx + px * hw, hy + py * hw, hz, 1, 0);
                Vtx cc(hx + px * hw + dx * hl * 0.25f, hy + py * hw + dy * hl * 0.25f, hz - hl, 1, 1), d(hx - px * hw + dx * hl * 0.25f, hy - py * hw + dy * hl * 0.25f, hz - hl, 0, 1);
                for (Vtx* q : {&a, &b, &cc, &d}) { q->nx = dx * 0.8f; q->ny = dy * 0.8f; q->nz = 0.6f; }
                m.hang.push_back(a); m.hang.push_back(b); m.hang.push_back(cc); m.hang.push_back(a); m.hang.push_back(cc); m.hang.push_back(d);
            }
        }
    }
    // the very top: a short spike of needles
    float top[3]; trunkAt(1.0f, top);
    for (int k = 0; k < 2; k++) {
        float a = k * 1.5707963f, ux = cosf(a), uy = sinf(a), w = R * 0.12f;
        Vtx A(top[0] - ux * w, top[1] - uy * w, top[2] + 0.03f, 0, 0), B(top[0] + ux * w, top[1] + uy * w, top[2] + 0.03f, 1, 0), C(top[0] + ux * w, top[1] + uy * w, top[2] - 0.08f, 1, 1), D(top[0] - ux * w, top[1] - uy * w, top[2] - 0.08f, 0, 1);
        for (Vtx* q : {&A, &B, &C, &D}) { q->nx = 0; q->ny = 0; q->nz = 1; }
        m.hang.push_back(A); m.hang.push_back(B); m.hang.push_back(C); m.hang.push_back(A); m.hang.push_back(C); m.hang.push_back(D);
    }
}
static inline void Broadleaf(const Shape& sh, uint32_t seed, Mesh& m) {
    Rng rg(seed);
    float R = std::max(0.15f, sh.crownW * 0.5f), r0 = std::max(0.024f, sh.trunkW * 0.6f);
    float bot = std::max(0.12f, std::min(0.6f, sh.crownBot)), cz = (bot + 1) * 0.5f, Rz = (1 - bot) * 0.5f;
    float fork = bot + (cz - bot) * 0.25f;
    float lean[2] = {rg.r(-0.03f, 0.03f), rg.r(-0.03f, 0.03f)};
    float p0[3] = {0, 0, -0.02f}, p1[3] = {lean[0], lean[1], fork};
    const bool cherry = sh.cherry;
    RootFlare(m.bark, r0, seed, cherry ? 2 : 0);                     // (6.69; 7.05: by kind)
    if (cherry) {
        // 7.05: a cherry's trunk - slender, twisting a little as it goes up (three pieces, each turned aside)
        float prev[3] = {p0[0], p0[1], p0[2]}; float pr = r0 * 1.05f;
        for (int k = 1; k <= 3; k++) {
            float t = k / 3.0f, tw = rg.r(-0.25f, 0.25f) * r0;
            float q[3] = {p1[0] * t + tw, p1[1] * t - tw, p0[2] + (p1[2] - p0[2]) * t};
            float rr = r0 * (1.05f - 0.3f * t);
            Tube(m.bark, prev, q, pr, rr, 12, 3.0f);
            prev[0] = q[0]; prev[1] = q[1]; prev[2] = q[2]; pr = rr;
        }
    } else {
        Tube(m.bark, p0, p1, r0 * 1.15f, r0 * 0.8f, 12, 3.0f);
        Knots(m.bark, p0, p1, r0, seed, 3);                              // (7.05: an old broadleaf's knots and burls)
    }
    // main limbs: up and out into the crown, each with a few side branches
    int nl = 4 + (int)(rg.f() * 3);
    std::vector<float> ends;
    for (int l = 0; l < nl; l++) {
        float a = 6.2831853f * l / nl + rg.r(-0.4f, 0.4f), rr = R * rg.r(0.35f, 0.6f);
        float e[3] = {cosf(a) * rr, sinf(a) * rr, cz + Rz * rg.r(-0.45f, 0.3f)};
        Tube(m.bark, p1, e, r0 * 0.6f, r0 * 0.25f, 6, 3.0f);
        for (int s = 0; s < 3; s++) {
            float t = rg.r(0.4f, 0.9f), sp[3] = {p1[0] + (e[0] - p1[0]) * t, p1[1] + (e[1] - p1[1]) * t, p1[2] + (e[2] - p1[2]) * t};
            float a2 = a + rg.r(-1.2f, 1.2f), r2 = R * rg.r(0.55f, 0.85f);
            float se[3] = {cosf(a2) * r2, sinf(a2) * r2, cz + Rz * rg.r(-0.4f, 0.6f)};
            Tube(m.bark, sp, se, r0 * 0.25f, r0 * 0.08f, 5, 3.0f);
        }
        ends.insert(ends.end(), {e[0], e[1], e[2]});
    }
    // the crown (4.96: fluffy): a few hundred small leaf clusters filling lumps around the limbs' ends and the crown's
    // body, each two cards turned every which way (no crosses lined up: 4.93's three square cards a cluster read as
    // cubes), shaded as one soft round mass (normals from the crown's middle)
    std::vector<float> lobes = ends;
    for (int l = 0; l < 6; l++) { float a = rg.f() * 6.2831853f, rr = R * rg.r(0.1f, 0.55f); lobes.insert(lobes.end(), {cosf(a) * rr, sinf(a) * rr, cz + Rz * rg.r(-0.4f, 0.7f)}); }
    int nLobes = (int)(lobes.size() / 3);
    int total = 240;                                                     // (6.85: 300 -> 240: more gaps for the light to come through)
    for (int c = 0; c < total; c++) {
        int L = (int)(rg.f() * nLobes) * 3;
        float lx = lobes[L], ly = lobes[L + 1], lz = lobes[L + 2], lr = std::max(R, Rz) * rg.r(0.38f, 0.55f);
        float u = rg.r(-0.75f, 1), a = rg.f() * 6.2831853f, s2 = sqrtf(1 - u * u), rad = powf(rg.f(), 0.33f);
        float x = lx + s2 * cosf(a) * lr * rad, y = ly + s2 * sinf(a) * lr * rad, z = lz + u * lr * rad * 0.8f;
        float ex = x / R, ey = y / R, ez = (z - cz) / Rz, e = sqrtf(ex * ex + ey * ey + ez * ez);
        if (e > 1.0f) { x /= e; y /= e; z = cz + (z - cz) / e; }
        float sz = std::max(R, Rz) * rg.r(0.12f, 0.2f);
        float ox = x, oy = y, oz = (z - cz) * 1.2f, nl2 = sqrtf(ox * ox + oy * oy + oz * oz) + 1e-4f, n[3] = {ox / nl2, oy / nl2, oz / nl2 * 0.7f + 0.3f};
        for (int k = 0; k < 2; k++) {
            // a random plane through the cluster's middle
            float p1 = rg.f() * 6.2831853f, p2 = rg.r(-1.2f, 1.2f);
            float ax = cosf(p1), ay = sinf(p1), az2 = 0;
            float bx = -sinf(p1) * sinf(p2), by = cosf(p1) * sinf(p2), bz = cosf(p2);
            float A[3] = {x - ax * sz - bx * sz, y - ay * sz - by * sz, z - az2 * sz - bz * sz}, B[3] = {x + ax * sz - bx * sz, y + ay * sz - by * sz, z + az2 * sz - bz * sz};
            float C[3] = {x + ax * sz + bx * sz, y + ay * sz + by * sz, z + az2 * sz + bz * sz}, D[3] = {x - ax * sz + bx * sz, y - ay * sz + by * sz, z - az2 * sz + bz * sz};
            Quad(m.foliage, A, B, C, D, n, 0, 1, 1, 0);
        }
    }
    // twigs reaching into the lumps (seen through the gaps)
    for (int l = 0; l < nLobes; l++) {
        float e[3] = {lobes[l * 3], lobes[l * 3 + 1], lobes[l * 3 + 2]};
        float s0[3] = {e[0] * 0.3f, e[1] * 0.3f, fork + (e[2] - fork) * 0.3f};
        Tube(m.bark, s0, e, r0 * 0.22f, r0 * 0.06f, 5, 3.0f);
    }
}
static inline void Bare(const Shape& sh, uint32_t seed, Mesh& m) {
    Rng rg(seed);
    float R = std::max(0.12f, sh.crownW * 0.5f), r0 = std::max(0.02f, sh.trunkW * 0.5f);
    float p0[3] = {0, 0, -0.02f}, top[3] = {rg.r(-0.04f, 0.04f), rg.r(-0.04f, 0.04f), 1.0f};
    RootFlare(m.bark, r0, seed, 3);                                  // (6.69; 7.05: the roots laid bare)
    {   // 7.05: a gnarled, leaning trunk in four kinked pieces, knots, and two broken-off thick branch stubs
        float prev[3] = {p0[0], p0[1], p0[2]}; float pr = r0;
        for (int k = 1; k <= 4; k++) {
            float t = k / 4.0f, j = k < 4 ? r0 * 0.35f : 0.0f;
            float q[3] = {top[0] * t + rg.r(-j, j), top[1] * t + rg.r(-j, j), t};
            float rr = r0 * (1 - 0.88f * t);
            Tube(m.bark, prev, q, pr, rr, 8, 3.0f);
            prev[0] = q[0]; prev[1] = q[1]; prev[2] = q[2]; pr = rr;
        }
        Knots(m.bark, p0, top, r0, seed, 4);
        for (int b = 0; b < 2; b++) {
            float t = rg.r(0.3f, 0.6f), a = rg.f() * 6.2831853f, sp[3] = {top[0] * t, top[1] * t, t};
            float l = r0 * rg.r(1.5f, 2.6f), e[3] = {sp[0] + cosf(a) * l, sp[1] + sinf(a) * l, sp[2] + l * 0.4f};
            Tube(m.bark, sp, e, r0 * 0.45f * (1 - t), r0 * 0.38f * (1 - t), 6, 3.0f);   // (blunt: broken off)
        }
    }
    if (false)
    Tube(m.bark, p0, top, r0, r0 * 0.12f, 8, 3.0f);
    for (int b = 0; b < 16; b++) {
        float t = rg.r(0.25f, 0.92f), a = rg.f() * 6.2831853f;
        float sp[3] = {top[0] * t, top[1] * t, t};
        float len = R * (1.1f - t * 0.7f) * rg.r(0.6f, 1.0f);
        float e[3] = {sp[0] + cosf(a) * len, sp[1] + sinf(a) * len, sp[2] + len * rg.r(0.1f, 0.9f)};
        float rb = r0 * (1 - t) * 0.6f + 0.004f;
        Tube(m.bark, sp, e, rb, rb * 0.25f, 5, 3.0f);
        for (int s = 0; s < 3; s++) {
            float t2 = rg.r(0.3f, 0.9f), q[3] = {sp[0] + (e[0] - sp[0]) * t2, sp[1] + (e[1] - sp[1]) * t2, sp[2] + (e[2] - sp[2]) * t2};
            float a2 = a + rg.r(-1.0f, 1.0f), l2 = len * rg.r(0.25f, 0.5f);
            float e2[3] = {q[0] + cosf(a2) * l2, q[1] + sinf(a2) * l2, q[2] + l2 * rg.r(0.2f, 0.9f)};
            Tube(m.bark, q, e2, rb * 0.35f, 0.002f, 4, 3.0f);
        }
    }
}
static inline void Build(Kind k, const Shape& sh, uint32_t seed, Mesh& m) {
    m.bark.clear(); m.foliage.clear(); m.hang.clear();
    Shape s2 = sh; s2.cherry = k == CHERRY;
    if (k == CONIFER) Conifer(s2, seed, m); else if (k == BROADLEAF || k == CHERRY) Broadleaf(s2, seed, m); else if (k == BARE) Bare(s2, seed, m);
}
}  // namespace pt

namespace pt {
// 7.05: the bark picture for a kind of tree
static inline Image BarkFor(Kind k, uint32_t col) {
    return k == CONIFER ? ScalyBarkTex(col) : k == CHERRY ? SmoothBarkTex(col) : k == BARE ? PeelingBarkTex(col) : FurrowedBarkTex(col);
}
}
