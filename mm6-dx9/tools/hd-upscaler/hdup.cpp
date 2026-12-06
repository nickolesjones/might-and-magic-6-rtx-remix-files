// MM6 HD Upscaler - smooth HD art for Might and Magic VI with the MM6 Graphics Enhancer, and the 4 GB memory switch.
//
// 1. Textures: the enhancer's Data\zz_MM6GraphicsEnhancer-Test.bitmaps.lod keeps every texture at 4x; the
//    ones nobody repainted are blocky nearest-neighbour copies. Those get a smooth cubic 4x upscale (tiles
//    wrap), a light sharpening and a fine dither back to their palette; mips are rebuilt.
// 2. Sprites: every vanilla sprite in Data\hd.sprites.lod (monsters, NPCs, items, spells, decorations) is
//    upscaled 2x with smooth outlines and listed in Data\MM6GraphicsEnhancer-HDSprites.tsv with factor 0.5,
//    so the enhancer draws it at its normal size with twice the detail. Hand-made HD sprites, the patch's
//    fixed sprites and the ones the enhancer sizes itself (trees, ship...) are left alone.
// 3. Memory: sets the Large Address Aware flag in MM6.exe (2 GB -> 4 GB on 64-bit Windows).
//
// Backups (*.orig, MM6.exe.noLAA.bak) are made once; the tool always works from them, so it can be run again.
// "MM6HDUpscaler.exe restore" puts the original files back. Modes: all (default), textures, sprites, memory;
// add --cubic for the old smooth upscale instead of the AI one (Real-ESRGAN, esr.cpp).
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <string>
#include <vector>
#include <map>
#include <thread>
#include <atomic>
#include <algorithm>
#include <zlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

static std::string g_err;
static bool ReadAll(const std::string& p, std::vector<uint8_t>& out) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    out.resize(n); bool ok = fread(out.data(), 1, n, f) == (size_t)n; fclose(f); return ok;
}
static bool WriteAll(const std::string& p, const std::vector<uint8_t>& d) {
    FILE* f = fopen(p.c_str(), "wb"); if (!f) return false;
    bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return fclose(f) == 0 && ok;
}
static bool Exists(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (f) fclose(f); return f != nullptr; }
template <class T> static T Get(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
template <class T> static void Put(uint8_t* p, T v) { memcpy(p, &v, sizeof v); }
static std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }

// ------------------------------------------------------------------ LOD
struct Entry { std::string name; uint32_t off, size; const uint8_t* rec; };
struct Lod { std::vector<uint8_t> file; uint32_t base = 0; std::vector<Entry> e; };
static bool LoadLod(const std::string& p, Lod& L) {
    if (!ReadAll(p, L.file) || L.file.size() < 0x120 || memcmp(L.file.data(), "LOD", 3)) { g_err = "not an MM6 LOD: " + p; return false; }
    L.base = Get<uint32_t>(&L.file[0x110]);
    uint32_t cnt = Get<uint32_t>(&L.file[0x11C]);
    if (L.base + (uint64_t)cnt * 32 > L.file.size()) { g_err = "damaged LOD directory: " + p; return false; }
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t* d = &L.file[L.base + i * 32];
        Entry en; en.name.assign((const char*)d, strnlen((const char*)d, 16));
        en.off = Get<uint32_t>(d + 16); en.size = Get<uint32_t>(d + 20);
        if (L.base + (uint64_t)en.off + en.size > L.file.size() || en.size < 48) { g_err = "damaged LOD entry " + en.name; return false; }
        en.rec = &L.file[L.base + en.off];
        L.e.push_back(en);
    }
    return true;
}
struct Bmp { int w = 0, h = 0; std::vector<uint8_t> px; const uint8_t* pal = nullptr; };   // level-0 pixels only
static bool DecodeBmp(const Entry& en, Bmp& b, std::vector<uint8_t>* all = nullptr) {
    const uint8_t* r = en.rec;
    uint32_t dataSize = Get<uint32_t>(r + 20), unpacked = Get<uint32_t>(r + 40);
    b.w = Get<uint16_t>(r + 24); b.h = Get<uint16_t>(r + 26);
    if (!b.w || !b.h || 48ull + dataSize + 768 > en.size) return false;
    std::vector<uint8_t> data;
    if (unpacked && unpacked != dataSize) {
        data.resize(unpacked); uLongf n = unpacked;
        if (uncompress(data.data(), &n, r + 48, dataSize) != Z_OK || n != unpacked) return false;
    } else data.assign(r + 48, r + 48 + dataSize);
    if (data.size() < (size_t)b.w * b.h) return false;
    b.px.assign(data.begin(), data.begin() + (size_t)b.w * b.h);
    b.pal = r + 48 + dataSize;
    if (all) *all = std::move(data);
    return true;
}

// ------------------------------------------------------------------ smoothing
struct RGB { float r, g, b; };
// Keys cubic with a = -0.75: a bit crisper than Catmull-Rom (-0.5), so the upscale doesn't look fuzzy.
static void Cubic(float t, float* w) {
    const float a = -0.75f;
    auto k1 = [&](float x) { return ((a + 2) * x - (a + 3)) * x * x + 1; };            // |x| <= 1
    auto k2 = [&](float x) { return ((a * x - 5 * a) * x + 8 * a) * x - 4 * a; };      // 1 < |x| < 2
    w[0] = k2(t + 1); w[1] = k1(t); w[2] = k1(1 - t); w[3] = k2(2 - t);
}
// 4x cubic upscale of an indexed image; colour 0 is excluded from blending and stays hard. Tiles wrap.
static void Upscale4(const Bmp& s, std::vector<RGB>& out, std::vector<uint8_t>& hard) {
    int W = s.w * 4, H = s.h * 4;
    out.assign((size_t)W * H, RGB{0, 0, 0}); hard.assign((size_t)W * H, 0);
    std::vector<RGB> src((size_t)s.w * s.h);
    for (size_t i = 0; i < src.size(); i++) { const uint8_t* c = s.pal + 3 * s.px[i]; src[i] = RGB{(float)c[0], (float)c[1], (float)c[2]}; }
    for (int y = 0; y < H; y++) {
        float fy = (y + 0.5f) / 4 - 0.5f; int iy = (int)floorf(fy); float wy[4]; Cubic(fy - iy, wy);
        for (int x = 0; x < W; x++) {
            int sy0 = (int)((y) / 4), sx0 = x / 4;
            if (s.px[(size_t)sy0 * s.w + sx0] == 0) { hard[(size_t)y * W + x] = 1; continue; }
            float fx = (x + 0.5f) / 4 - 0.5f; int ix = (int)floorf(fx); float wx[4]; Cubic(fx - ix, wx);
            float ar = 0, ag = 0, ab = 0, ws = 0;
            for (int a = 0; a < 4; a++) {
                int ry = ((iy - 1 + a) % s.h + s.h) % s.h;
                for (int b = 0; b < 4; b++) {
                    int rx = ((ix - 1 + b) % s.w + s.w) % s.w;
                    if (s.px[(size_t)ry * s.w + rx] == 0) continue;
                    float w = wy[a] * wx[b]; const RGB& c = src[(size_t)ry * s.w + rx];
                    ar += w * c.r; ag += w * c.g; ab += w * c.b; ws += w;
                }
            }
            if (fabsf(ws) < 1e-4f) { const RGB& c = src[(size_t)sy0 * s.w + sx0]; out[(size_t)y * W + x] = c; }
            else out[(size_t)y * W + x] = RGB{ar / ws, ag / ws, ab / ws};
        }
    }
    // light unsharp mask (wraps), so the textures don't go soft
    std::vector<RGB> o2 = out;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        auto at = [&](int yy, int xx) -> const RGB& { return out[(size_t)((yy + H) % H) * W + (xx + W) % W]; };
        const RGB &c = at(y, x), &u = at(y - 1, x), &d = at(y + 1, x), &l = at(y, x - 1), &r = at(y, x + 1);
        RGB& o = o2[(size_t)y * W + x];
        o.r = c.r + 0.5f * (c.r - (c.r + u.r + d.r + l.r + r.r) / 5);
        o.g = c.g + 0.5f * (c.g - (c.g + u.g + d.g + l.g + r.g) / 5);
        o.b = c.b + 0.5f * (c.b - (c.b + u.b + d.b + l.b + r.b) / 5);
    }
    out.swap(o2);
}
// AI 4x (Real-ESRGAN compact, see esr.cpp): adds real detail instead of only smoothing. Tiles wrap (8-pixel wrapped
// border around the image), see-through colour 0 keeps its exact blocky shape and is filled with the average colour
// before the network sees it, so the key colour doesn't bleed into the edges.
#include "esr.h"
static bool g_useAI = false;
static void UpscaleAI(const Bmp& s, std::vector<RGB>& out, std::vector<uint8_t>& hard) {
    const int P = 8, w = s.w, h = s.h, pw = w + 2 * P, ph = h + 2 * P, W = w * 4, H = h * 4;
    float mr = 0, mg = 0, mb = 0; size_t n = 0;
    for (size_t i = 0; i < s.px.size(); i++) if (s.px[i]) { const uint8_t* c = s.pal + 3 * s.px[i]; mr += c[0]; mg += c[1]; mb += c[2]; n++; }
    if (n) { mr /= n; mg /= n; mb /= n; }
    std::vector<float> in((size_t)pw * ph * 3), up((size_t)pw * ph * 48);
    for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) {
        int sy = ((y - P) % h + h) % h, sx = ((x - P) % w + w) % w;
        uint8_t k = s.px[(size_t)sy * w + sx]; float* d = &in[((size_t)y * pw + x) * 3];
        if (k) { const uint8_t* c = s.pal + 3 * k; d[0] = c[0] / 255.0f; d[1] = c[1] / 255.0f; d[2] = c[2] / 255.0f; }
        else { d[0] = mr / 255.0f; d[1] = mg / 255.0f; d[2] = mb / 255.0f; }
    }
    ESR_Run(in.data(), ph, pw, up.data());
    out.assign((size_t)W * H, RGB{0, 0, 0}); hard.assign((size_t)W * H, 0);
    const int PW4 = pw * 4;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        size_t o = (size_t)y * W + x;
        if (s.px[(size_t)(y / 4) * w + x / 4] == 0) { hard[o] = 1; continue; }
        const float* c = &up[((size_t)(y + 4 * P) * PW4 + x + 4 * P) * 3];
        out[o] = RGB{std::min(255.0f, std::max(0.0f, c[0] * 255.0f)), std::min(255.0f, std::max(0.0f, c[1] * 255.0f)), std::min(255.0f, std::max(0.0f, c[2] * 255.0f))};
    }
}
// Nearest palette colour (weighted RGB, never index 0) through a lazily filled 64^3 table.
struct PalMap {
    const uint8_t* pal; std::vector<int16_t> lut;
    explicit PalMap(const uint8_t* p) : pal(p), lut(64 * 64 * 64, -1) {}
    uint8_t Map(float r, float g, float b) {
        int ri = std::min(63, std::max(0, (int)(r * 64 / 256))), gi = std::min(63, std::max(0, (int)(g * 64 / 256))), bi = std::min(63, std::max(0, (int)(b * 64 / 256)));
        int16_t& e = lut[(ri * 64 + gi) * 64 + bi];
        if (e < 0) {
            float cr = ri * 4 + 2, cg = gi * 4 + 2, cb = bi * 4 + 2, bd = 1e30f; int best = 1;
            for (int k = 1; k < 256; k++) {
                float dr = cr - pal[3 * k], dg = cg - pal[3 * k + 1], db = cb - pal[3 * k + 2];
                float d = 0.30f * dr * dr + 0.59f * dg * dg + 0.11f * db * db;
                if (d < bd) { bd = d; best = k; }
            }
            e = (int16_t)best;
        }
        return (uint8_t)e;
    }
};
static const float BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static void Quantize(const std::vector<RGB>& img, const std::vector<uint8_t>& hard, int W, int H, PalMap& pm, uint8_t* dst) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        size_t i = (size_t)y * W + x;
        if (hard[i]) { dst[i] = 0; continue; }
        float d = 0;   // no dither: a fixed pattern shimmers when textures shrink in the distance
        dst[i] = pm.Map(img[i].r + d, img[i].g + d, img[i].b + d);
    }
}
static void Half(const std::vector<RGB>& in, const std::vector<uint8_t>& hin, int W, int H, std::vector<RGB>& out, std::vector<uint8_t>& hout) {
    int w = W / 2, h = H / 2; out.assign((size_t)w * h, RGB{0, 0, 0}); hout.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float r = 0, g = 0, b = 0; int n = 0, nh = 0;
        for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
            size_t i = (size_t)(2 * y + dy) * W + 2 * x + dx;
            if (hin[i]) { nh++; continue; }
            r += in[i].r; g += in[i].g; b += in[i].b; n++;
        }
        size_t o = (size_t)y * w + x;
        if (nh > n) hout[o] = 1; else if (n) out[o] = RGB{r / n, g / n, b / n};
    }
}

// Rebuilds a record: same header and palette, new pixel data (level 0 + 3 mips), compressed.
static bool Smooth(const Entry& big, const Bmp& orig, std::vector<uint8_t>& rec) {
    Bmp b; std::vector<uint8_t> data;
    if (!DecodeBmp(big, b, &data)) return false;
    if (b.w != orig.w * 4 || b.h != orig.h * 4 || memcmp(b.pal, orig.pal, 768)) return false;
    for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++)                // only untouched nearest-neighbour copies
        if (b.px[(size_t)y * b.w + x] != orig.px[(size_t)(y / 4) * orig.w + x / 4]) return false;
    std::vector<RGB> img; std::vector<uint8_t> hard;
    if (g_useAI) UpscaleAI(orig, img, hard); else Upscale4(orig, img, hard);
    PalMap pm(orig.pal);
    std::vector<uint8_t> pix(data.size(), 0);
    int W = b.w, H = b.h; size_t at = 0;
    for (int level = 0; level < 4 && W > 0 && H > 0; level++) {
        if (at + (size_t)W * H > pix.size()) break;
        Quantize(img, hard, W, H, pm, &pix[at]);
        at += (size_t)W * H;
        std::vector<RGB> ni; std::vector<uint8_t> nh; Half(img, hard, W, H, ni, nh);
        img.swap(ni); hard.swap(nh); W /= 2; H /= 2;
    }
    if (at != pix.size()) return false;                                        // unexpected layout: leave it alone
    uLongf cap = compressBound(pix.size());
    std::vector<uint8_t> z(cap);
    if (compress2(z.data(), &cap, pix.data(), pix.size(), 6) != Z_OK) return false;
    z.resize(cap);
    rec.assign(big.rec, big.rec + 48);
    Put<uint32_t>(&rec[20], (uint32_t)z.size());
    Put<uint32_t>(&rec[40], (uint32_t)pix.size());
    rec.insert(rec.end(), z.begin(), z.end());
    rec.insert(rec.end(), b.pal, b.pal + 768);
    uint32_t dataSize = Get<uint32_t>(big.rec + 20);                           // anything after the palette is kept
    size_t tail = 48 + dataSize + 768;
    if (tail < big.size) rec.insert(rec.end(), big.rec + tail, big.rec + big.size);
    return true;
}
#include "laa.h"

// ------------------------------------------------------------------ sprites
// Sprite record: name[12], dataSize u32@12, w i16@16, h i16@18, palette i16@20, i16@22, blank rows at the
// bottom i16@24, i16@26, unpacked size u32@28; then h line entries (int16 first, int16 last, uint32 offset;
// an empty line is -1,-1,0) and the (zlib) pixel data. Colour 0 is see-through.
struct Spr { int w = 0, h = 0, pal = 0; std::vector<uint8_t> px; };
static bool DecodeSprite(const Entry& en, Spr& s) {
    const uint8_t* r = en.rec;
    if (en.size < 32) return false;
    uint32_t dataSize = Get<uint32_t>(r + 12), unpacked = Get<uint32_t>(r + 28);
    s.w = Get<int16_t>(r + 16); s.h = Get<int16_t>(r + 18); s.pal = Get<int16_t>(r + 20);
    if (s.w <= 0 || s.h <= 0 || 32ull + 8ull * s.h + dataSize != en.size) return false;
    const uint8_t* z = r + 32 + 8 * s.h;
    std::vector<uint8_t> data;
    if (unpacked != dataSize) {
        data.resize(unpacked); uLongf n = unpacked;
        if (uncompress(data.data(), &n, z, dataSize) != Z_OK || n != unpacked) return false;
    } else data.assign(z, z + dataSize);
    s.px.assign((size_t)s.w * s.h, 0);
    for (int y = 0; y < s.h; y++) {
        int16_t b = Get<int16_t>(r + 32 + 8 * y), e = Get<int16_t>(r + 34 + 8 * y);
        uint32_t o = Get<uint32_t>(r + 36 + 8 * y);
        if (b < 0) continue;
        if (e < b || e >= s.w || (size_t)o + (e - b + 1) > data.size()) return false;
        memcpy(&s.px[(size_t)y * s.w + b], &data[o], e - b + 1);
    }
    return true;
}
static bool EncodeSprite(const Entry& old, const Spr& s, std::vector<uint8_t>& rec) {
    std::vector<uint8_t> lines((size_t)8 * s.h), data;
    int blankBottom = 0;
    for (int y = 0; y < s.h; y++) {
        const uint8_t* row = &s.px[(size_t)y * s.w];
        int b = 0, e = s.w - 1;
        while (b < s.w && !row[b]) b++;
        while (e >= b && !row[e]) e--;
        uint8_t* L = &lines[(size_t)8 * y];
        if (b >= s.w) { Put<int16_t>(L, -1); Put<int16_t>(L + 2, -1); Put<uint32_t>(L + 4, 0); blankBottom++; continue; }
        blankBottom = 0;
        Put<int16_t>(L, (int16_t)b); Put<int16_t>(L + 2, (int16_t)e); Put<uint32_t>(L + 4, (uint32_t)data.size());
        data.insert(data.end(), row + b, row + e + 1);
    }
    if (data.empty()) return false;
    uLongf cap = compressBound(data.size());
    std::vector<uint8_t> z(cap);
    if (compress2(z.data(), &cap, data.data(), data.size(), 6) != Z_OK) return false;
    z.resize(cap);
    if (z.size() == data.size()) z = data;              // equal sizes mean "not compressed" to the game
    rec.assign(old.rec, old.rec + 32);
    Put<uint32_t>(&rec[12], (uint32_t)z.size());
    Put<int16_t>(&rec[16], (int16_t)s.w); Put<int16_t>(&rec[18], (int16_t)s.h);
    Put<int16_t>(&rec[24], (int16_t)blankBottom);
    Put<uint32_t>(&rec[28], (uint32_t)data.size());
    rec.insert(rec.end(), lines.begin(), lines.end());
    rec.insert(rec.end(), z.begin(), z.end());
    return true;
}
// 2x: the outline comes from the smoothly interpolated opaque mask (round edges instead of stair steps),
// the colour from a cubic over the opaque neighbours only, then back to the sprite's palette with a fine dither.
static void UpscaleSprite2(const Spr& s, const uint8_t* pal, Spr& o) {
    const int S = 2;
    o.w = s.w * S; o.h = s.h * S; o.pal = s.pal; o.px.assign((size_t)o.w * o.h, 0);
    auto at = [&](int y, int x) { y = std::min(s.h - 1, std::max(0, y)); x = std::min(s.w - 1, std::max(0, x)); return s.px[(size_t)y * s.w + x]; };
    PalMap pm(pal);
    for (int y = 0; y < o.h; y++) {
        float fy = (y + 0.5f) / S - 0.5f; int iy = (int)floorf(fy); float ty = fy - iy, wy[4]; Cubic(ty, wy);
        for (int x = 0; x < o.w; x++) {
            float fx = (x + 0.5f) / S - 0.5f; int ix = (int)floorf(fx); float tx = fx - ix, wx[4]; Cubic(tx, wx);
            // coverage
            float bw[4] = {(1 - ty) * (1 - tx), (1 - ty) * tx, ty * (1 - tx), ty * tx};
            uint8_t q[4] = {at(iy, ix), at(iy, ix + 1), at(iy + 1, ix), at(iy + 1, ix + 1)};
            float cov = 0;
            for (int k = 0; k < 4; k++) if (q[k]) cov += bw[k];
            if (cov <= 0.5f) continue;
            float ar = 0, ag = 0, ab = 0, ws = 0;
            for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) {
                uint8_t c = at(iy - 1 + a, ix - 1 + b); if (!c) continue;
                float w = wy[a] * wx[b];
                ar += w * pal[3 * c]; ag += w * pal[3 * c + 1]; ab += w * pal[3 * c + 2]; ws += w;
            }
            if (fabsf(ws) < 0.05f) {
                ar = ag = ab = ws = 0;
                for (int k = 0; k < 4; k++) if (q[k]) { ar += bw[k] * pal[3 * q[k]]; ag += bw[k] * pal[3 * q[k] + 1]; ab += bw[k] * pal[3 * q[k] + 2]; ws += bw[k]; }
            }
            float d = 0;   // no dither: sprites are drawn shrunk to half, a dither pattern would sparkle
            o.px[(size_t)y * o.w + x] = pm.Map(ar / ws + d, ag / ws + d, ab / ws + d);
        }
    }
}

// ------------------------------------------------------------------ common
static int g_errors = 0;
static void Warn(const std::string& m) { fprintf(stderr, "\n  ! %s\n", m.c_str()); g_errors++; }
static std::string Dir() {
#ifdef _WIN32
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0;
    return p;
#else
    return "";
#endif
}
static void SleepMs(int ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
#endif
}
static bool BackupOnce(const std::string& f, const std::string& bak) {
    if (Exists(bak)) return true;
    std::vector<uint8_t> d;
    return ReadAll(f, d) && WriteAll(bak, d);
}
static bool CopyFileTo(const std::string& from, const std::string& to) { std::vector<uint8_t> d; return ReadAll(from, d) && WriteAll(to, d); }

// Runs fn(i) for every i on all cores, with a progress line.
template <class F> static void Parallel(size_t n, const char* what, std::atomic<size_t>& hits, F fn) {
    std::atomic<size_t> next(0), done(0);
    unsigned nt = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    std::vector<std::thread> th;
    for (unsigned k = 0; k < nt; k++) th.emplace_back([&]() { for (size_t i; (i = next++) < n; done++) fn(i); });
    while (done < n) { printf("\r  %zu / %zu checked, %zu %s", (size_t)done, n, (size_t)hits, what); fflush(stdout); SleepMs(250); }
    for (auto& t : th) t.join();
    printf("\r  %zu / %zu checked, %zu %s\n", n, n, (size_t)hits, what);
}
// Writes T with some records replaced (streamed, then renamed over target).
static bool WriteLod(const Lod& T, const std::vector<char>& changed, const std::vector<std::vector<uint8_t>>& out, const std::string& target) {
    uint32_t cnt = (uint32_t)T.e.size();
    std::vector<uint8_t> head(T.file.begin(), T.file.begin() + T.base);
    std::vector<uint8_t> dirb(T.file.begin() + T.base, T.file.begin() + T.base + (size_t)cnt * 32);
    uint64_t off = (uint64_t)cnt * 32;
    for (size_t i = 0; i < T.e.size(); i++) {
        size_t n = changed[i] ? out[i].size() : T.e[i].size;
        Put<uint32_t>(&dirb[i * 32 + 16], (uint32_t)off);
        Put<uint32_t>(&dirb[i * 32 + 20], (uint32_t)n);
        off += n;
    }
    if (off + T.base > 0x7fffffffull) { Warn("The result would be larger than 2 GB, which MM6 cannot read."); return false; }
    Put<uint32_t>(&head[0x114], (uint32_t)off);                                 // folder size
    std::string tmp = target + ".new";
    FILE* wf = fopen(tmp.c_str(), "wb");
    bool ok = wf && fwrite(head.data(), 1, head.size(), wf) == head.size() && fwrite(dirb.data(), 1, dirb.size(), wf) == dirb.size();
    for (size_t i = 0; ok && i < T.e.size(); i++) {
        const uint8_t* r = changed[i] ? out[i].data() : T.e[i].rec;
        size_t n = changed[i] ? out[i].size() : T.e[i].size;
        ok = fwrite(r, 1, n, wf) == n;
    }
    if (wf && fclose(wf) != 0) ok = false;
    if (!ok) { remove(tmp.c_str()); Warn("Could not write " + tmp + " (disk full, or the game folder needs administrator rights)."); return false; }
    remove(target.c_str());
    if (rename(tmp.c_str(), target.c_str())) { Warn("Could not replace " + target + " - is the game still running?"); return false; }
    return true;
}

// ------------------------------------------------------------------ textures (4x, from the enhancer's nearest-neighbour copies)
static std::string g_summary;
static void DoTextures(const std::string& dir) {
    std::string target = dir + "Data/zz_MM6GraphicsEnhancer-Test.bitmaps.lod", backup = target + ".orig";
    std::string origLod = dir + "Data/BITMAPS.LOD";
    printf("\n[1/3] Textures (walls, floors, terrain)%s\n", g_useAI ? " - AI detail upscale, this takes a while" : "");
    if (!Exists(target)) { Warn("Skipped: Data\\zz_MM6GraphicsEnhancer-Test.bitmaps.lod not found (MM6 Graphics Enhancer not installed)."); return; }
    if (!Exists(origLod)) { Warn("Skipped: Data\\BITMAPS.LOD not found."); return; }
    if (!BackupOnce(target, backup)) { Warn("Could not write a backup next to " + target + " (run as administrator, or move the game out of Program Files)."); return; }
    Lod T, O;
    if (!LoadLod(backup, T) || !LoadLod(origLod, O)) { Warn(g_err); return; }
    std::map<std::string, size_t> orig;
    for (size_t i = 0; i < O.e.size(); i++) orig[Lower(O.e[i].name)] = i;
    std::vector<std::vector<uint8_t>> out(T.e.size());
    std::vector<char> changed(T.e.size(), 0);
    std::atomic<size_t> hits(0);
    Parallel(T.e.size(), "smoothed", hits, [&](size_t i) {
        auto it = orig.find(Lower(T.e[i].name));
        if (it == orig.end()) return;
        Bmp ob;
        if (DecodeBmp(O.e[it->second], ob) && Smooth(T.e[i], ob, out[i])) { changed[i] = 1; hits++; }
    });
    if (WriteLod(T, changed, out, target)) g_summary += "  Textures: " + std::to_string((size_t)hits) + (g_useAI ? " AI-upscaled at 4x\n" : " smoothed at 4x\n");
}

// ------------------------------------------------------------------ sprites (2x)
static const char* TSV_MARK = "# --- MM6 HD Upscaler: 2x sprites, shown at their original size (remove these lines to undo) ---";
static bool SpecialName(const std::string& n) {
    // sprites the enhancer sizes itself (trees with the F9 proportions, ship, HD swaps): left alone
    static const char* parts[] = {"tre", "stump", "stmp", "shp", "bouy", "cmpfyr", "brzier", "swrdst", "rok", "horshoe", "flower", "kamin"};
    for (const char* p : parts) if (n.find(p) != std::string::npos) return true;
    return false;
}
static void DoSprites(const std::string& dir) {
    std::string target = dir + "Data/hd.sprites.lod", backup = target + ".orig";
    std::string tsv = dir + "Data/MM6GraphicsEnhancer-HDSprites.tsv", tsvBak = tsv + ".orig";
    printf("\n[2/3] Sprites (monsters, people, items, effects, decorations)\n");
    if (!Exists(target) || !Exists(tsv)) { Warn("Skipped: needs the MM6 Graphics Enhancer (Data\\hd.sprites.lod and Data\\MM6GraphicsEnhancer-HDSprites.tsv)."); return; }
    if (!Exists(dir + "Data/SPRITES.LOD") || !Exists(dir + "Data/BITMAPS.LOD")) { Warn("Skipped: Data\\SPRITES.LOD or Data\\BITMAPS.LOD not found."); return; }
    if (!BackupOnce(target, backup) || !BackupOnce(tsv, tsvBak)) { Warn("Could not write a backup next to " + target + " (run as administrator, or move the game out of Program Files)."); return; }
    Lod H, S, B, P;
    if (!LoadLod(backup, H) || !LoadLod(dir + "Data/SPRITES.LOD", S) || !LoadLod(dir + "Data/BITMAPS.LOD", B)) { Warn(g_err); return; }
    bool hasPatch = Exists(dir + "Data/00 patch.sprites.lod") && LoadLod(dir + "Data/00 patch.sprites.lod", P);
    std::map<std::string, const Entry*> sd, pals;
    for (auto& e : S.e) sd[Lower(e.name)] = &e;
    for (auto& e : B.e) if (Lower(e.name).compare(0, 3, "pal") == 0 && e.size >= 48 + 768) pals[Lower(e.name)] = &e;
    std::map<std::string, int> skip;                                          // already HD / patched / listed
    if (hasPatch) for (auto& e : P.e) skip[Lower(e.name)] = 1;
    std::vector<uint8_t> tsvData;
    if (!ReadAll(tsvBak, tsvData)) { Warn("Could not read " + tsvBak); return; }
    std::string tsvText(tsvData.begin(), tsvData.end());
    for (size_t p = 0; p < tsvText.size();) {
        size_t e = tsvText.find('\n', p); if (e == std::string::npos) e = tsvText.size();
        std::string line = tsvText.substr(p, e - p); p = e + 1;
        if (line.empty() || line[0] == '#') continue;
        skip[Lower(line.substr(0, line.find_first_of("\t\r")))] = 1;
    }
    // The game's sprite frame table (dsft.bin in icons.lod) decides which names the enhancer can resize:
    // a one-image frame uses the image of the same name; walking / standing animations use 8 views,
    // name0..name7. A name is listed with factor 0.5 only if ALL its images are upscaled, and an image is
    // upscaled only if every name that uses it is listed - so nothing ends up drawn at double size.
    Lod I;
    std::vector<std::pair<std::string, bool>> sft;                           // sprite name, one image
    {
        if (!LoadLod(dir + "Data/icons.lod", I)) { Warn("Skipped: " + g_err); return; }
        const Entry* ds = nullptr;
        for (auto& e : I.e) if (Lower(e.name) == "dsft.bin") ds = &e;
        std::vector<uint8_t> d;
        if (ds) {
            uint32_t dataSize = Get<uint32_t>(ds->rec + 20), unpacked = Get<uint32_t>(ds->rec + 40);
            if (48ull + dataSize <= ds->size) {
                if (unpacked && unpacked != dataSize) { d.resize(unpacked); uLongf n = unpacked; if (uncompress(d.data(), &n, ds->rec + 48, dataSize) != Z_OK || n != unpacked) d.clear(); }
                else d.assign(ds->rec + 48, ds->rec + 48 + dataSize);
            }
        }
        int32_t nf = d.size() >= 8 ? Get<int32_t>(&d[0]) : 0;
        if (nf <= 0 || 8ull + (uint64_t)nf * 56 > d.size()) { Warn("Skipped: could not read the sprite frame table (dsft.bin in Data\\icons.lod)."); return; }
        std::map<std::string, bool> seen;
        for (int32_t i = 0; i < nf; i++) {
            const uint8_t* f = &d[8 + (size_t)i * 56];
            std::string n = Lower(std::string((const char*)f + 12, strnlen((const char*)f + 12, 12)));
            bool one = (Get<uint16_t>(f + 44) & 0x10) != 0;
            if (n.empty() || seen.count(n)) continue;
            seen[n] = true; sft.push_back({n, one});
        }
    }
    std::map<std::string, size_t> idx;
    for (size_t i = 0; i < H.e.size(); i++) idx[Lower(H.e[i].name)] = i;
    auto vanilla = [&](size_t i) {
        const Entry& e = H.e[i]; std::string n = Lower(e.name);
        if (skip.count(n) || SpecialName(n)) return false;
        auto it = sd.find(n);
        return it != sd.end() && it->second->size == e.size && !memcmp(it->second->rec, e.rec, e.size);
    };
    std::vector<std::vector<size_t>> imgs(sft.size());
    std::vector<char> nameOk(sft.size(), 0), use(H.e.size(), 0), bad(H.e.size(), 0);
    for (size_t k = 0; k < sft.size(); k++) {
        const std::string& n = sft[k].first;
        if (sft[k].second) { auto it = idx.find(n); if (it != idx.end()) imgs[k].push_back(it->second); }
        else for (int v = 0; v < 8; v++) { auto it = idx.find(n + char('0' + v)); if (it != idx.end()) imgs[k].push_back(it->second); }
        bool ok = !imgs[k].empty() && !skip.count(n) && !SpecialName(n);
        for (size_t j : imgs[k]) if (!vanilla(j)) ok = false;
        nameOk[k] = ok;
    }
    // drop names that share an image with a name that can't be resized, until nothing changes
    for (bool again = true; again;) {
        again = false;
        for (size_t k = 0; k < sft.size(); k++) if (!nameOk[k]) for (size_t j : imgs[k]) bad[j] = 1;
        for (size_t k = 0; k < sft.size(); k++) if (nameOk[k]) for (size_t j : imgs[k]) if (bad[j]) { nameOk[k] = 0; again = true; break; }
    }
    for (size_t k = 0; k < sft.size(); k++) if (nameOk[k]) for (size_t j : imgs[k]) use[j] = 1;

    std::vector<std::vector<uint8_t>> out(H.e.size());
    std::vector<char> changed(H.e.size(), 0);
    std::atomic<size_t> hits(0);
    Parallel(H.e.size(), "upscaled", hits, [&](size_t i) {
        if (!use[i]) return;
        const Entry& e = H.e[i];
        Spr s, o;
        if (!DecodeSprite(e, s)) return;
        char pn[16]; snprintf(pn, sizeof pn, "pal%03d", s.pal);
        auto pit = pals.find(pn); if (pit == pals.end()) return;
        UpscaleSprite2(s, pit->second->rec + 48, o);
        if (o.w > 4096 || o.h > 4096) return;
        if (EncodeSprite(e, o, out[i])) { changed[i] = 1; hits++; }
    });
    // an image that failed takes its names (and their other images) back to normal size
    for (bool again = true; again;) {
        again = false;
        for (size_t k = 0; k < sft.size(); k++) if (nameOk[k]) {
            bool all = true; for (size_t j : imgs[k]) if (!changed[j]) all = false;
            if (!all) { nameOk[k] = 0; for (size_t j : imgs[k]) if (changed[j]) { changed[j] = 0; again = true; } }
        }
    }
    size_t nImg = 0, nNames = 0;
    for (size_t i = 0; i < H.e.size(); i++) nImg += changed[i] != 0;
    if (!WriteLod(H, changed, out, target)) return;
    // the enhancer shows listed sprites at size x factor: 0.5 keeps the 2x ones at their normal size
    std::string add = tsvText;
    if (!add.empty() && add.back() != '\n') add += "\n";
    add += TSV_MARK; add += "\n";
    for (size_t k = 0; k < sft.size(); k++) if (nameOk[k]) { add += sft[k].first + "\t0.5\n"; nNames++; }
    if (!WriteAll(tsv, std::vector<uint8_t>(add.begin(), add.end()))) {
        CopyFileTo(backup, target);                                           // never leave big sprites without their scale list
        Warn("Could not update " + tsv + "; sprites were left unchanged."); return;
    }
    g_summary += "  Sprites:  " + std::to_string(nImg) + " images upscaled at 2x (" + std::to_string(nNames) + " sprite frames kept at normal size)\n";
}

// ------------------------------------------------------------------ memory
static void DoMemory(const std::string& dir) {
    printf("\n[3/3] Memory limit (MM6.exe: 2 GB -> 4 GB)\n");
    std::string exe = dir + "MM6.exe", err;
    if (!Exists(exe)) { Warn("Skipped: MM6.exe not found."); return; }
    int was = LAA_Get(exe);
    int r = LAA_Set(exe, true, err);
    if (r == 1) { Warn("No write access to MM6.exe - run this tool as administrator (or just start the game with launch.exe, which does it)."); return; }
    if (r == 2) { Warn(err); return; }
    g_summary += was == 1 ? "  Memory:   MM6.exe already uses 4 GB\n" : "  Memory:   MM6.exe now uses up to 4 GB (backup: MM6.exe.noLAA.bak)\n";
    printf("  done\n");
}

static void DoRestore(const std::string& dir) {
    struct { const char* f; } files[] = {{"Data/zz_MM6GraphicsEnhancer-Test.bitmaps.lod"}, {"Data/hd.sprites.lod"}, {"Data/MM6GraphicsEnhancer-HDSprites.tsv"}};
    for (auto& x : files) {
        std::string f = dir + x.f, b = f + ".orig";
        if (!Exists(b)) continue;
        if (CopyFileTo(b, f)) g_summary += std::string("  restored ") + x.f + "\n";
        else Warn(std::string("Could not restore ") + x.f + " - is the game running?");
    }
    if (g_summary.empty()) g_summary = "  Nothing to restore (no backups found).\n";
}

int main(int argc, char** argv) {
    std::string mode = argc > 1 ? argv[1] : "all";
    std::string dir = argc > 2 && strncmp(argv[2], "--", 2) ? std::string(argv[2]) : Dir();
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += "/";
    printf("MM6 HD Upscaler\n===============\n");
    if (!Exists(dir + "MM6.exe") && !Exists(dir + "mm6.exe")) {
        std::string m = "Put this tool in your Might and Magic VI folder (next to MM6.exe) and run it from there.";
        fprintf(stderr, "%s\n", m.c_str());
#ifdef _WIN32
        MessageBoxA(NULL, m.c_str(), "MM6 HD Upscaler", MB_ICONERROR);
#endif
        return 1;
    }
    bool cubic = argc > 3 && !strcmp(argv[3], "--cubic");
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--cubic")) cubic = true;
    if (mode == "--cubic") mode = "all";
    if (!cubic) {
        bool avx2 = false;
        g_useAI = ESR_Init(&avx2);
        printf("Texture upscaler: %s\n", g_useAI ? (avx2 ? "AI (Real-ESRGAN), AVX2" : "AI (Real-ESRGAN), no AVX2 - slower") : "cubic (AI model failed to load)");
    }
    if (mode == "restore") DoRestore(dir);
    else {
        if (mode == "all" || mode == "textures") DoTextures(dir);
        if (mode == "all" || mode == "sprites") DoSprites(dir);
        if (mode == "all" || mode == "memory") DoMemory(dir);
    }
    std::string msg = (g_summary.empty() ? std::string("Nothing was changed.\n") : "Done:\n" + g_summary);
    if (g_errors) msg += "\nSome steps were skipped - see the messages above.\n";
    if (mode != "restore") msg += "\nIn the game, keep HD textures and the Graphics Enhancer on.\nUndo: \"MM6HDUpscaler.exe restore\".";
    printf("\n%s\n", msg.c_str());
#ifdef _WIN32
    MessageBoxA(NULL, msg.c_str(), "MM6 HD Upscaler", g_errors ? MB_ICONWARNING : MB_ICONINFORMATION);
#endif
    return g_errors && g_summary.empty() ? 1 : 0;
}
