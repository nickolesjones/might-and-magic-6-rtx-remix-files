// MM6 LOD archives, bitmaps, sprites and the geometry builder of the GPU world (gpuworld.cpp).
// Plain C++ (no Windows): the same code is tested on its own (test/worldtest.cpp) against the game's real files.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <string>
#include <vector>
#include <map>
#include <functional>
#include <algorithm>
#include <zlib.h>

namespace wl {

template <class T> static inline T Get(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
static inline std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }

// ---------------------------------------------------------------- LOD archive (the whole file in memory or mapped)
struct Lod {
    const uint8_t* data = nullptr; size_t size = 0;
    std::map<std::string, std::pair<const uint8_t*, uint32_t>> files;   // lower-case name -> record, size
    bool Open(const uint8_t* d, size_t n) {
        data = d; size = n; files.clear();
        if (!d || n < 0x120 || memcmp(d, "LOD", 3)) return false;
        uint32_t base = Get<uint32_t>(d + 0x110), cnt = Get<uint32_t>(d + 0x11C);
        if (base + (uint64_t)cnt * 32 > n) return false;
        for (uint32_t i = 0; i < cnt; i++) {
            const uint8_t* e = d + base + i * 32;
            uint32_t off = Get<uint32_t>(e + 16), sz = Get<uint32_t>(e + 20);
            if (base + (uint64_t)off + sz > n) continue;
            files[Lower(std::string((const char*)e, strnlen((const char*)e, 16)))] = {d + base + off, sz};
        }
        return true;
    }
    bool Find(const std::string& name, const uint8_t*& rec, uint32_t& sz) const {
        auto it = files.find(Lower(name));
        if (it == files.end()) return false;
        rec = it->second.first; sz = it->second.second; return true;
    }
};

// ---------------------------------------------------------------- pictures: 32-bit BGRA, top row first
struct Image { int w = 0, h = 0; std::vector<uint32_t> px; };

// a bitmap record (BITMAPS.LOD): name[16], ..., dataSize@20, w@24, h@26, unpacked@40, data@48, palette (768 RGB) after
static inline bool DecodeBitmap(const uint8_t* r, uint32_t sz, Image& img, bool key0 = false) {
    if (sz < 48) return false;
    uint32_t dataSize = Get<uint32_t>(r + 20), unpacked = Get<uint32_t>(r + 40);
    int w = Get<uint16_t>(r + 24), h = Get<uint16_t>(r + 26);
    if (!w || !h || 48ull + dataSize + 768 > sz) return false;
    std::vector<uint8_t> data;
    if (unpacked && unpacked != dataSize) {
        data.resize(unpacked); uLongf n = unpacked;
        if (uncompress(data.data(), &n, r + 48, dataSize) != Z_OK || n != unpacked) return false;
    } else data.assign(r + 48, r + 48 + dataSize);
    if (data.size() < (size_t)w * h) return false;
    const uint8_t* pal = r + 48 + dataSize;
    img.w = w; img.h = h; img.px.resize((size_t)w * h);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint8_t c = data[i]; const uint8_t* p = pal + c * 3;
        img.px[i] = (key0 && c == 0) ? 0 : (0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]);
    }
    return true;
}
// a palette record "palNNN" (BITMAPS.LOD): 768 RGB bytes at 48
static inline bool PaletteOf(const Lod& bitmaps, int pal, const uint8_t*& rgb) {
    char n[16]; snprintf(n, sizeof n, "pal%03d", pal);
    const uint8_t* r; uint32_t sz;
    if (!bitmaps.Find(n, r, sz) || sz < 48 + 768) return false;
    rgb = r + 48; return true;
}
// a sprite record (SPRITES.LOD): name[12], dataSize@12, w@16, h@18, palette@20, unpacked@28, h lines of
// {i16 left, i16 right, u32 offset} at 32, then the (zlib) pixels. Colour 0 is see-through.
static inline bool DecodeSprite(const uint8_t* r, uint32_t sz, const Lod& bitmaps, Image& img, int palOverride = 0) {
    if (sz < 32) return false;
    uint32_t dataSize = Get<uint32_t>(r + 12), unpacked = Get<uint32_t>(r + 28);
    int w = Get<int16_t>(r + 16), h = Get<int16_t>(r + 18), pal = Get<int16_t>(r + 20);
    if (w <= 0 || h <= 0 || 32ull + 8ull * h + dataSize > sz) return false;
    const uint8_t* rgb;
    if (!(palOverride > 0 && PaletteOf(bitmaps, palOverride, rgb)) && !PaletteOf(bitmaps, pal, rgb)) return false;
    const uint8_t* z = r + 32 + 8 * h;
    std::vector<uint8_t> data;
    if (unpacked && unpacked != dataSize) {
        data.resize(unpacked); uLongf n = unpacked;
        if (uncompress(data.data(), &n, z, dataSize) != Z_OK || n != unpacked) return false;
    } else data.assign(z, z + dataSize);
    img.w = w; img.h = h; img.px.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++) {
        int16_t b = Get<int16_t>(r + 32 + 8 * y), e = Get<int16_t>(r + 34 + 8 * y);
        uint32_t o = Get<uint32_t>(r + 36 + 8 * y);
        if (b < 0 || e < b || e >= w || (size_t)o + (e - b + 1) > data.size()) continue;
        for (int x = b; x <= e; x++) {
            uint8_t c = data[o + x - b];
            if (c) { const uint8_t* p = rgb + c * 3; img.px[(size_t)y * w + x] = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }
        }
    }
    return true;
}

// ---------------------------------------------------------------- geometry
// world units (x east, y north, z up), the surface normal (RTX Remix shades with it: without normals its path-traced
// world came out black), texture repeats. Direct3D 9: D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1.
struct Vtx {
    float x, y, z, nx, ny, nz, u, v;
    Vtx() : x(0), y(0), z(0), nx(0), ny(0), nz(1), u(0), v(0) {}
    Vtx(float X, float Y, float Z, float U, float V) : x(X), y(Y), z(Z), nx(0), ny(0), nz(1), u(U), v(V) {}
};
struct Geo {
    std::map<int, std::vector<Vtx>> tris;             // texture key -> triangle list
    size_t count = 0;
    // a convex polygon as a fan, with its normal: the one given (MM6's own, facing the open side), else from the corners
    // (Newell's method); up: turned to point upwards (terrain)
    void Poly(int tex, const Vtx* p, int n, const float* given = nullptr, bool up = false) {
        if (n < 3) return;
        float nx = 0, ny = 0, nz = 0;
        if (given) { nx = given[0]; ny = given[1]; nz = given[2]; }
        else for (int i = 0; i < n; i++) {
            const Vtx& a = p[i]; const Vtx& b = p[(i + 1) % n];
            nx += (a.y - b.y) * (a.z + b.z); ny += (a.z - b.z) * (a.x + b.x); nz += (a.x - b.x) * (a.y + b.y);
        }
        float l = sqrtf(nx * nx + ny * ny + nz * nz);
        if (l > 1e-6f) { nx /= l; ny /= l; nz /= l; } else { nx = 0; ny = 0; nz = 1; }
        if (up && nz < 0) { nx = -nx; ny = -ny; nz = -nz; }
        auto& v = tris[tex];
        for (int i = 1; i + 1 < n; i++) {
            Vtx t[3] = {p[0], p[i], p[i + 1]};
            for (auto& q : t) { q.nx = nx; q.ny = ny; q.nz = nz; v.push_back(q); }
            count++;
        }
    }
    void Clear() { tris.clear(); count = 0; }
};
// size of a texture in texels (0 = unknown: the facet is left out)
typedef std::function<bool(int tex, int& w, int& h)> TexSize;

static const uint32_t FB_PORTAL = 0x1, FB_INVISIBLE = 0x2000, FB_FLIPU = 0x800000, FB_FLIPV = 0x1000000;

static int g_streakFixed = 0;   // 5.95: faces whose streaked texture positions were made again
static inline void FixStreakUV(Vtx* p, int n, const float* given, int tw, int th, uint32_t bits);
// One outdoor model's facets (MM6 ModelFacet, 0x134 bytes each - the same in the .odm file and in memory) with the
// model's vertices (i32 x, y, z, absolute). texOf: the facet's texture key (in the game its BitmapId).
static inline void AddModel(Geo& g, const uint8_t* facets, int nf, const uint8_t* verts, int nv, const TexSize& size,
                     const std::function<int(int facet, const uint8_t* f)>& texOf) {
    for (int i = 0; i < nf; i++) {
        const uint8_t* f = facets + (size_t)i * 0x134;
        uint32_t bits = Get<uint32_t>(f + 0x1C);
        int n = f[0x12E];
        if ((bits & (FB_INVISIBLE | FB_PORTAL)) || n < 3 || n > 20) continue;
        int tex = texOf(i, f), tw, th;
        if (tex < 0 || !size(tex, tw, th) || tw <= 0 || th <= 0) continue;
        int bu = Get<int16_t>(f + 0x112), bv = Get<int16_t>(f + 0x114);
        Vtx p[20]; bool ok = true;
        for (int k = 0; k < n; k++) {
            int vi = Get<int16_t>(f + 0x20 + 2 * k);
            if (vi < 0 || vi >= nv) { ok = false; break; }
            const uint8_t* q = verts + (size_t)vi * 12;
            float u = (float)(Get<int16_t>(f + 0x48 + 2 * k) + bu) / tw, v = (float)(Get<int16_t>(f + 0x70 + 2 * k) + bv) / th;
            if (bits & FB_FLIPU) u = -u;
            if (bits & FB_FLIPV) v = -v;
            p[k] = Vtx((float)Get<int32_t>(q), (float)Get<int32_t>(q + 4), (float)Get<int32_t>(q + 8), u, v);
        }
        float nrm[3] = {Get<int32_t>(f) / 65536.0f, Get<int32_t>(f + 4) / 65536.0f, Get<int32_t>(f + 8) / 65536.0f};
        if (ok) FixStreakUV(p, n, nrm, tw, th, bits);
        if (ok) g.Poly(tex, p, n, (nrm[0] || nrm[1] || nrm[2]) ? nrm : nullptr);
    }
}

// 5.95: some outdoor facets carry texture positions that do not change along one direction of the face (all corners the
// same v, say) - the picture smeared into long streaks across the wall. The stored positions are checked against the
// corners (a plane fit: texels per world unit along the face); where one direction is (nearly) flat or both run the same
// way, that direction is made again at right angles to the good one (1 texel a unit, MM6's own scale; walls: v down).
static inline void FixStreakUV(Vtx* p, int n, const float* given, int tw, int th, uint32_t bits) {
    if (n < 3) return;
    float N[3] = {given[0], given[1], given[2]};
    float nl = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]);
    if (nl < 1e-4f) {
        N[0] = N[1] = N[2] = 0;
        for (int i = 0; i < n; i++) { const Vtx& a = p[i]; const Vtx& b = p[(i + 1) % n];
            N[0] += (a.y - b.y) * (a.z + b.z); N[1] += (a.z - b.z) * (a.x + b.x); N[2] += (a.x - b.x) * (a.y + b.y); }
        nl = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]); if (nl < 1e-4f) return;
    }
    for (int k = 0; k < 3; k++) N[k] /= nl;
    auto cross = [](const float* a, const float* b, float* o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; };
    auto norm = [](float* a) { float l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); if (l < 1e-6f) return false; a[0] /= l; a[1] /= l; a[2] /= l; return true; };
    // a basis in the face's plane
    float e1[3], e2[3], up[3] = {0, 0, 1};
    if (fabsf(N[2]) > 0.9f) { e1[0] = 1; e1[1] = 0; e1[2] = 0; } else cross(up, N, e1);
    if (!norm(e1)) return;
    cross(N, e1, e2); norm(e2);
    // the face's size: too small to judge - left alone
    float smin = 1e30f, smax = -1e30f, tmin = 1e30f, tmax = -1e30f;
    std::vector<float> S(n), T(n), U(n), V(n);
    for (int i = 0; i < n; i++) {
        S[i] = p[i].x * e1[0] + p[i].y * e1[1] + p[i].z * e1[2]; T[i] = p[i].x * e2[0] + p[i].y * e2[1] + p[i].z * e2[2];
        U[i] = p[i].u * tw; V[i] = p[i].v * th;
        if (bits & FB_FLIPU) U[i] = -U[i];
        if (bits & FB_FLIPV) V[i] = -V[i];
        smin = std::min(smin, S[i]); smax = std::max(smax, S[i]); tmin = std::min(tmin, T[i]); tmax = std::max(tmax, T[i]);
    }
    if (smax - smin < 24 || tmax - tmin < 24) return;
    // least squares: value = A s + B t + C
    auto fit = [&](const std::vector<float>& val, float& A, float& B, float& C) {
        double ss = 0, st = 0, tt = 0, s1 = 0, t1 = 0, vs = 0, vt = 0, v1 = 0; double m = n;
        for (int i = 0; i < n; i++) { ss += S[i] * S[i]; st += S[i] * T[i]; tt += T[i] * T[i]; s1 += S[i]; t1 += T[i]; vs += val[i] * S[i]; vt += val[i] * T[i]; v1 += val[i]; }
        double a11 = ss - s1 * s1 / m, a12 = st - s1 * t1 / m, a22 = tt - t1 * t1 / m, b1 = vs - s1 * v1 / m, b2 = vt - t1 * v1 / m;
        double det = a11 * a22 - a12 * a12; if (fabs(det) < 1e-9) return false;
        A = (float)((b1 * a22 - b2 * a12) / det); B = (float)((a11 * b2 - a12 * b1) / det); C = (float)((v1 - A * s1 - B * t1) / m);
        return true;
    };
    float Au, Bu, Cu, Av, Bv, Cv;
    if (!fit(U, Au, Bu, Cu) || !fit(V, Av, Bv, Cv)) return;
    float gu = sqrtf(Au * Au + Bu * Bu), gv = sqrtf(Av * Av + Bv * Bv);
    float cosUV = (gu > 1e-4f && gv > 1e-4f) ? fabsf(Au * Av + Bu * Bv) / (gu * gv) : 1.0f;
    bool uBad = gu < 0.2f, vBad = gv < 0.2f;   // (6.07: back from 6.06's 0.45 - it remade faces whose texture is scaled on purpose: tearing)
    if (!uBad && !vBad && cosUV > 0.9f) { if (gu <= gv) uBad = true; else vBad = true; }   // both along one line
    if (!uBad && !vBad) return;
    float ud[3], vd[3];
    if (uBad && vBad) {
        if (fabsf(N[2]) > 0.9f) { ud[0] = 1; ud[1] = 0; ud[2] = 0; } else { ud[0] = -N[1]; ud[1] = N[0]; ud[2] = 0; }
        if (!norm(ud)) return;
        cross(ud, N, vd); norm(vd);
        if (fabsf(N[2]) > 0.9f) { vd[0] = 0; vd[1] = -1; vd[2] = 0; }
    } else if (vBad) {
        for (int k = 0; k < 3; k++) ud[k] = (Au * e1[k] + Bu * e2[k]) / gu;
        cross(ud, N, vd); norm(vd);
        if (vd[2] > 0.05f) for (int k = 0; k < 3; k++) vd[k] = -vd[k];   // (the picture's top up)
    } else {
        for (int k = 0; k < 3; k++) vd[k] = (Av * e1[k] + Bv * e2[k]) / gv;
        cross(N, vd, ud); norm(ud);
    }
    for (int i = 0; i < n; i++) {
        float u = U[i], v = V[i];
        float du = p[i].x * ud[0] + p[i].y * ud[1] + p[i].z * ud[2], dv = p[i].x * vd[0] + p[i].y * vd[1] + p[i].z * vd[2];
        float du0 = p[0].x * ud[0] + p[0].y * ud[1] + p[0].z * ud[2], dv0 = p[0].x * vd[0] + p[0].y * vd[1] + p[0].z * vd[2];
        if (uBad) u = U[0] + (du - du0);
        if (vBad) v = V[0] + (dv - dv0);
        p[i].u = u / tw; p[i].v = v / th;
    }
    g_streakFixed++;
}

// The terrain: 128 x 128 heights (x 32 units) and tiles; cell (x, y) spans world x (x-64)*512 .. +512,
// y (64-y)*512 .. -512. tileTex: the texture key of a tile byte (-1 = nothing drawn there).
static inline void AddTerrain(Geo& g, const uint8_t* height, const uint8_t* tiles, const std::function<int(int raw)>& tileTex) {
    auto H = [&](int x, int y) { return (float)height[y * 128 + x] * 32; };
    for (int y = 0; y < 127; y++)
        for (int x = 0; x < 127; x++) {
            int tex = tileTex(tiles[y * 128 + x]);
            if (tex < 0) continue;
            float x0 = (float)(x - 64) * 512, x1 = x0 + 512, y0 = (float)(64 - y) * 512, y1 = y0 - 512;
            Vtx q[4] = {Vtx(x0, y0, H(x, y), 0, 0), Vtx(x1, y0, H(x + 1, y), 1, 0), Vtx(x1, y1, H(x + 1, y + 1), 1, 1), Vtx(x0, y1, H(x, y + 1), 0, 1)};
            g.Poly(tex, q, 4, nullptr, true);
        }
}

// MM6's tile byte -> index in dtile.bin, with the map's 4 tileset offsets (Map.Tilesets[i].Offset)
static inline int TileIndex(int raw, const int16_t offs[4]) {
    if (raw >= 198) return offs[3] + raw - 198;
    if (raw >= 90) { int slot = (raw - 90) / 36; return offs[slot] + raw - 90 - slot * 36; }
    return raw;
}

// ---------------------------------------------------------------- camera (MM6's software projection, as matrices)
// yaw / pitch in radians (MM6: 2048 units a turn, 0 = east, counter-clockwise; pitch up positive), eye in world units.
// The picture: w x h pixels, focal length f in pixels, projection centre (cx, cy) from the top left.
struct Mat { float m[4][4]; };
// 4.88: a sprite's solid shape from where its picture is solid (mask: mw x mh cells, a cell = mcu of the width, mcv of
// the height): the outline puffed front and back by the distance from the edge, three slices 60 degrees apart. Local
// units: x across (-0.5 .. 0.5 widths), y depth (widths), z up (0 .. 1 heights); triangle list into v.
static inline void SolidSprite(const std::vector<uint8_t>& mask, int mw_, int mh_, float mcu, float mcv, std::vector<Vtx>& v, int slices = 3) {
    const int mw = mw_, mh = mh_;
    auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < mw && y < mh && mask[(size_t)y * mw + x]; };
    // distance of every solid cell from the outline (chamfer 3-4, in cells)
    std::vector<int> dist((size_t)mw * mh, 0);
    for (int y = 0; y < mh; y++) for (int x = 0; x < mw; x++) dist[(size_t)y * mw + x] = filled(x, y) ? 1 << 20 : 0;
    auto D = [&](int x, int y) { return (x < 0 || y < 0 || x >= mw || y >= mh) ? 0 : dist[(size_t)y * mw + x]; };
    for (int y = 0; y < mh; y++) for (int x = 0; x < mw; x++) { int& v = dist[(size_t)y * mw + x]; if (!v) continue;
        v = std::min({v, D(x - 1, y) + 3, D(x, y - 1) + 3, D(x - 1, y - 1) + 4, D(x + 1, y - 1) + 4}); }
    for (int y = mh - 1; y >= 0; y--) for (int x = mw - 1; x >= 0; x--) { int& v = dist[(size_t)y * mw + x]; if (!v) continue;
        v = std::min({v, D(x + 1, y) + 3, D(x, y + 1) + 3, D(x + 1, y + 1) + 4, D(x - 1, y + 1) + 4}); }
    float dmax = 0; for (int v : dist) dmax = std::max(dmax, v / 3.0f);
    if (dmax <= 0) return;
    // depth at every cell corner (in widths of the picture): none on the outline, rounded inside
    const float cap = 0.30f * mw;
    std::vector<float> dep((size_t)(mw + 1) * (mh + 1), 0);
    for (int y = 0; y <= mh; y++) for (int x = 0; x <= mw; x++) {
        if (!filled(x - 1, y - 1) || !filled(x, y - 1) || !filled(x - 1, y) || !filled(x, y)) continue;
        float c = (D(x - 1, y - 1) + D(x, y - 1) + D(x - 1, y) + D(x, y)) / 12.0f - 0.5f;
        if (c <= 0) continue;
        float r = std::min(std::sqrt(c * dmax), c * 1.3f);
        dep[(size_t)y * (mw + 1) + x] = std::min(r, cap) * mcu;            // cells -> widths
    }
    // 6.78: sprites that face the eye (monsters, people): their body's depth softened (three passes, the outline kept at
    //  none) - no faceted steps and hard creases in the light over a monster any more, a smooth rounded body
    if (slices == 1) {
        const int W1 = mw + 1;
        for (int pass = 0; pass < 3; pass++) {
            std::vector<float> t = dep;
            for (int y = 1; y < mh; y++) for (int x = 1; x < mw; x++) {
                size_t i = (size_t)y * W1 + x;
                if (dep[i] <= 0) continue;
                float s = dep[i] * 4, wsum = 4;
                const int ox[8] = {-1, 1, 0, 0, -1, 1, -1, 1}, oy[8] = {0, 0, -1, 1, -1, -1, 1, 1};
                for (int k = 0; k < 8; k++) { float wk = k < 4 ? 2.0f : 1.0f; s += dep[(size_t)(y + oy[k]) * W1 + x + ox[k]] * wk; wsum += wk; }
                t[i] = s / wsum;
            }
            dep.swap(t);
        }
    }
    auto Dp = [&](int x, int y) { x = std::max(0, std::min(mw, x)); y = std::max(0, std::min(mh, y)); return dep[(size_t)y * (mw + 1) + x]; };
    float sx = mcu, sz = mcv;                                          // a cell in widths / heights
        static const float angs[3] = {0.0f, 1.0471976f, 2.0943951f};
    for (int ai = 0; ai < std::max(1, std::min(3, slices)); ai++) {   // (5.82: one slice for sprites that face the eye)
        float a = angs[ai];
        float ca = cosf(a), sa = sinf(a);
        auto P = [&](int x, int y, int side) {
            float u = std::min(1.0f, x * sx), vv = std::min(1.0f, y * sz);
            float lx = u - 0.5f, lz = 1.0f - vv, ly = -side * Dp(x, y);       // front (side 1) towards -y: the picture as it is
            float gx = (Dp(x + 1, y) - Dp(x - 1, y)) / (2 * sx), gz = -(Dp(x, y + 1) - Dp(x, y - 1)) / (2 * sz);
            float nx = side * gx, ny = -side * 1.0f, nz = side * gz;             // the surface's normal
            float nl = sqrtf(nx * nx + ny * ny + nz * nz); nx /= nl; ny /= nl; nz /= nl;
            Vtx o(lx * ca - ly * sa, lx * sa + ly * ca, lz, u, vv);
            o.nx = nx * ca - ny * sa; o.ny = nx * sa + ny * ca; o.nz = nz;
            return o;
        };
        for (int y = 0; y < mh; y++) for (int x = 0; x < mw; x++) {
            if (!filled(x, y)) continue;
            for (int side : {1, -1}) {
                Vtx p0 = P(x, y, side), p1 = P(x + 1, y, side), p2 = P(x + 1, y + 1, side), p3 = P(x, y + 1, side);
                v.push_back(p0); v.push_back(p1); v.push_back(p2); v.push_back(p0); v.push_back(p2); v.push_back(p3);
            }
        }
    }
}
static inline Mat ViewMatrix(float ex, float ey, float ez, float yaw, float pitch) {
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float fx = cy * cp, fy = sy * cp, fz = sp;             // forward
    float rx = sy, ry = -cy, rz = 0;                       // right
    float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;   // up = right x forward
    Mat v = {{{rx, ux, fx, 0}, {ry, uy, fy, 0}, {rz, uz, fz, 0},
              {-(ex * rx + ey * ry + ez * rz), -(ex * ux + ey * uy + ez * uz), -(ex * fx + ey * fy + ez * fz), 1}}};
    return v;
}
static inline Mat ProjMatrix(float f, float cx, float cy, float w, float h, float zn, float zf) {
    Mat p = {};
    p.m[0][0] = 2 * f / w; p.m[1][1] = 2 * f / h;
    p.m[2][0] = 2 * cx / w - 1; p.m[2][1] = 1 - 2 * cy / h;
    p.m[2][2] = zf / (zf - zn); p.m[2][3] = 1; p.m[3][2] = -zn * zf / (zf - zn);
    return p;
}
// a world point to picture pixels with those matrices (row vectors, as Direct3D 9); false behind the eye
static inline bool Project(const Mat& v, const Mat& p, float w, float h, float x, float y, float z, float& sx, float& sy, float& depth) {
    float c[4] = {x, y, z, 1}, e[4] = {}, k[4] = {};
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) e[j] += c[i] * v.m[i][j];
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) k[j] += e[i] * p.m[i][j];
    if (k[3] <= 1e-3f) return false;
    sx = (k[0] / k[3] + 1) * 0.5f * w; sy = (1 - k[1] / k[3]) * 0.5f * h; depth = k[3];
    return true;
}

} // namespace wl
