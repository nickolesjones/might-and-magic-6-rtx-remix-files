// 8.45: standing alone - the night of MM6's own (regular) world without the Graphics Enhancer's Night System.
//
// MM6 darkens its world through palette shade rows: for every palette a block of 32 rows of 256 RGB565 colours, row 0
// the palette itself, each further row darker (built by 0x47C440 - thiscall BuildRows(slot) - into the palette
// manager at this + 0x9600 + slot * 0x4000). By night the renderer reads the dark rows: everything beyond the party's
// light is 12.9 % bright and truncated to 565, so a grass tile keeps a handful of its colours and the truncation
// leaves a green cast. Here those rows are rewritten instead: each colour towards a moonlit version of itself
// (slightly desaturated, a cool tint, the dark tones lifted, rounded instead of truncated), blended in with MM6's own
// darkness (dusk 20:00-21:00, dawn 05:00-06:00), so the day and indoor maps keep MM6's untouched rows. Every MM6
// drawer (ground, buildings, sprites, monsters) reads the rows: no cost per frame.
//
// The bridge script hooks BuildRows: each block MM6 builds is handed here (MM6DX9_NightCapture) and kept as the
// original; MM6DX9_NightTick (every frame) writes the night in or the originals back when the darkness changes.
// A block is only written while it still holds what was last written there or MM6's original (else MM6 rebuilt or
// freed it: forgotten). Only with MM6's own world on the screen (the GPU world / RTX Remix has a night of its own).
// [Display] NightLook = 0 MM6's original night, 1 dark, 2 medium (default), 3 bright.
#include "common.h"
#include <map>
#include <vector>
#include <cmath>
#include <algorithm>

namespace {
const int ROWS = 32, COLS = 256, BLOCK = ROWS * COLS;     // u16 entries
struct Blk { uint32_t addr = 0; std::vector<uint16_t> orig, last; };
std::map<uint64_t, Blk> blocks;
CRITICAL_SECTION cs; bool csInit = false;
int appliedQ = 0;                                        // darkness written (of 64); 0 = originals
int look = -1;
struct Look { float bright, toe; };
const Look LOOKS[3] = {{0.19f, 1.5f}, {0.22f, 1.3f}, {0.20f, 0.8f}};
const float DESAT = 0.3f; const int FULL_ROW = 20;

int LookMode() {
    look = std::max(0, std::min(3, DxIni("NightLook", 2)));      // (8.53: switched in Settings at once)
    return look;
}
bool Ok(uint32_t a, size_t n) { return a && !IsBadWritePtr((void*)(uintptr_t)a, n); }
int32_t I4(uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? 0 : *(volatile int32_t*)(uintptr_t)a; }
inline void Unpack(uint16_t c, float& r, float& g, float& b) { r = ((c >> 11) & 31) / 31.0f; g = ((c >> 5) & 63) / 63.0f; b = (c & 31) / 31.0f; }
inline uint16_t Pack(float r, float g, float b) {
    auto cl = [](float v) { return v < 0 ? 0.0f : v > 1 ? 1.0f : v; };
    return (uint16_t)(((int)lroundf(cl(r) * 31) << 11) | ((int)lroundf(cl(g) * 63) << 5) | (int)lroundf(cl(b) * 31));
}
inline float Lum(float r, float g, float b) { return 0.299f * r + 0.587f * g + 0.114f * b; }

// the rows of one block for darkness q (of 64)
void Make(const std::vector<uint16_t>& o, int q, std::vector<uint16_t>& out) {
    out = o;
    if (q <= 0) return;
    const Look& L = LOOKS[std::max(1, std::min(3, LookMode())) - 1];
    float tint[3] = {0.88f, 0.97f, 1.15f}; float tl = Lum(tint[0], tint[1], tint[2]); for (float& t : tint) t /= tl;
    float k = q / 64.0f;
    for (int j = 0; j < COLS; j++) {
        float br, bg, bb; Unpack(o[j], br, bg, bb);                     // (row 0: the colour itself)
        float l = Lum(br, bg, bb);
        float m[3] = {br + (l - br) * DESAT, bg + (l - bg) * DESAT, bb + (l - bb) * DESAT};
        for (int c = 0; c < 3; c++) m[c] = L.bright * powf(std::min(1.0f, std::max(0.0f, m[c] * tint[c])), L.toe);
        float fr, fg, fb; Unpack(o[FULL_ROW * COLS + j], fr, fg, fb); float lFull = std::max(1e-4f, Lum(fr, fg, fb));
        for (int r = 1; r < ROWS; r++) {
            float orr, og, ob; Unpack(o[r * COLS + j], orr, og, ob);
            float w = std::min(1.0f, std::max(0.0f, (r - 4) / (float)(FULL_ROW - 4)));
            // (past the full row MM6 keeps getting darker with distance: the moonlit colour follows that falloff)
            float f = r > FULL_ROW ? std::min(1.0f, Lum(orr, og, ob) / lFull) : 1.0f;
            float t[3] = {orr + (m[0] * f - orr) * w, og + (m[1] * f - og) * w, ob + (m[2] * f - ob) * w};
            out[r * COLS + j] = Pack(orr + (t[0] - orr) * k, og + (t[1] - og) * k, ob + (t[2] - ob) * k);
        }
    }
}
uint16_t* Rows(uint32_t addr) { return (uint16_t*)(uintptr_t)addr; }
// write one block (only while it holds what is known to be there)
bool Write(Blk& b, int q) {
    if (!Ok(b.addr, BLOCK * 2)) return false;
    uint16_t* p = Rows(b.addr);
    bool known = memcmp(p, b.last.data(), BLOCK * 2) == 0 || memcmp(p, b.orig.data(), BLOCK * 2) == 0;
    if (!known) return false;
    Make(b.orig, q, b.last);
    memcpy(p, b.last.data(), BLOCK * 2);
    return true;
}
// MM6's darkness by the clock (night 21:00-04:59, dawn 05:00-05:59, dusk 20:00-20:59)
float Darkness() {
    int h = I4(0x908D20), m = std::max(0, std::min(59, I4(0x908D24)));
    if (h < 0 || h > 23) return 0;
    if (h < 5 || h >= 21) return 1;
    if (h < 6) return 1 - m / 60.0f;
    if (h < 20) return 0;
    return m / 60.0f;
}
}

bool GpuWorld_Enabled();
extern "C" int WINAPI MM6DX9_NightCapture(uint32_t mgr, int slot) {
    if (slot < 0 || slot > 255) return 0;
    uint32_t a = mgr + 0x9600 + (uint32_t)slot * 0x4000;
    if (!Ok(a, BLOCK * 2)) return 0;
    if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
    EnterCriticalSection(&cs);
    Blk& b = blocks[((uint64_t)mgr << 16) | (uint32_t)slot];
    b.addr = a; b.orig.assign(Rows(a), Rows(a) + BLOCK); b.last = b.orig;
    if (appliedQ > 0) Write(b, appliedQ);                 // (built by night: the night goes straight in)
    LeaveCriticalSection(&cs);
    static int said = 0; if (said < 3) { said++; Diag("Night: MM6's shade rows of palette %d (manager 0x%08X) captured", slot, mgr); }
    return 1;
}
extern "C" int WINAPI MM6DX9_NightTick() {
    if (!csInit) return 0;
    int q = 0;
    bool own = LookMode() > 0 && !GpuWorld_Enabled() && I4(0x6107D4) == 2 && I4(0x5F811C) == -1;
    if (own) q = (int)lroundf(Darkness() * 64);
    static int lastLook = -1; if (LookMode() != lastLook) { if (lastLook >= 0 && appliedQ > 0) appliedQ = -1; lastLook = LookMode(); }   // (a new look: written again)
    if (q == appliedQ) return 0;
    EnterCriticalSection(&cs);
    int n = 0;
    for (auto it = blocks.begin(); it != blocks.end();) { if (Write(it->second, q)) { n++; ++it; } else it = blocks.erase(it); }
    appliedQ = q;
    LeaveCriticalSection(&cs);
    static DWORD said = 0; if (GetTickCount() - said > 20000) { said = GetTickCount(); Diag("Night: darkness %d/64 written into %d palettes (look %d)", q, n, LookMode()); }
    return n;
}
