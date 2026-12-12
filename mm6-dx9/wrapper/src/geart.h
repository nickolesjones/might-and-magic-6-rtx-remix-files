// 8.64: the Graphics Enhancer's painted interface pictures, read from MM6_DX9_Assets\Hud (where the launcher copies them
//  from the Enhancer's Data folder, on the player's machine) or from Data\MM6GraphicsEnhancer-<name>. Three formats:
//   "GEOV1"  u16 width, height, 4 spare bytes, u32 runs, u32 pixels; per run u16 y, x, length + RGB565 pixels
//   "GEDL1"  u16 width, height, frames; one RGB565 picture per frame (0 = see-through)
//   "KIC1"   u16 width, height; RGBA
//  All become ARGB (alpha kept: 255 solid, 0 see-through, between for soft edges).
#pragma once
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

std::string ExeDirPath();

namespace geart {
struct Pic { std::vector<uint32_t> px; int w = 0, h = 0, frames = 1; };
inline uint32_t C565(uint16_t v) {
    int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    uint32_t c = (uint32_t)(r * 255 / 31) << 16 | (uint32_t)(g * 255 / 63) << 8 | (uint32_t)(b * 255 / 31);
    return 0xFF000000u | (c ? c : 0x010101u);
}
inline std::vector<uint8_t> ReadAll(const std::string& p) {
    std::vector<uint8_t> f;
    if (FILE* fp = fopen(p.c_str(), "rb")) {
        fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET);
        if (n > 0 && n < (16 << 20)) { f.resize(n); if (fread(f.data(), 1, n, fp) != (size_t)n) f.clear(); }
        fclose(fp);
    }
    return f;
}
// name: the Enhancer's name without its "MM6GraphicsEnhancer-" (e.g. "Spell-fire001.kic")
inline bool Load(const std::string& name, Pic& a) {
    std::vector<uint8_t> f; { std::string o = OwnData("Hud", name); if (!o.empty()) f = ReadAll(o); }   // (8.99: MM6 DX9's own first)
    if (f.empty()) f = ReadAll(ExeDirPath() + "MM6_DX9_Assets\\Hud\\" + name);
    if (f.empty()) f = ReadAll(GeData("MM6GraphicsEnhancer-" + name));
    auto u16 = [&](size_t o) -> int { return o + 2 <= f.size() ? f[o] | f[o + 1] << 8 : -1; };
    auto u32 = [&](size_t o) -> long long { return o + 4 <= f.size() ? (long long)(f[o] | f[o + 1] << 8 | f[o + 2] << 16 | (uint32_t)f[o + 3] << 24) : -1; };
    a = Pic();
    if (f.size() > 21 && !memcmp(f.data(), "GEOV1", 5)) {
        a.w = u16(5); a.h = u16(7); long long runs = u32(13);
        if (a.w <= 0 || a.h <= 0 || a.w > 2048 || a.h > 2048 || runs < 0 || runs > 100000) return false;
        a.px.assign((size_t)a.w * a.h, 0); size_t p = 21;
        for (long long r = 0; r < runs; r++) {
            int y = u16(p), x = u16(p + 2), n = u16(p + 4); p += 6;
            if (y < 0 || x < 0 || n < 0 || p + (size_t)n * 2 > f.size()) return false;
            for (int k = 0; k < n; k++) if (y < a.h && x + k < a.w) a.px[(size_t)y * a.w + x + k] = C565((uint16_t)u16(p + k * 2));
            p += (size_t)n * 2;
        }
        return true;
    }
    if (f.size() > 11 && !memcmp(f.data(), "GEDL1", 5)) {
        a.w = u16(5); a.h = u16(7); a.frames = u16(9);
        if (a.w <= 0 || a.h <= 0 || a.frames <= 0 || 11 + (size_t)a.w * a.h * 2 * a.frames > f.size()) return false;
        a.px.resize((size_t)a.w * a.h * a.frames);
        for (size_t k = 0; k < a.px.size(); k++) { uint16_t v = (uint16_t)u16(11 + k * 2); a.px[k] = v ? C565(v) : 0; }
        return true;
    }
    if (f.size() > 8 && !memcmp(f.data(), "KIC1", 4)) {
        a.w = u16(4); a.h = u16(6);
        if (a.w <= 0 || a.h <= 0 || a.w > 2048 || a.h > 2048 || 8 + (size_t)a.w * a.h * 4 > f.size()) return false;
        a.px.resize((size_t)a.w * a.h);
        for (size_t k = 0; k < a.px.size(); k++) { const uint8_t* s = &f[8 + k * 4]; a.px[k] = (uint32_t)s[3] << 24 | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2]; }
        return true;
    }
    return false;
}
}
