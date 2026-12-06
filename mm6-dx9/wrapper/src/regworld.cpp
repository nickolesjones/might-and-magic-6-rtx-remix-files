// 7.88: MM6's own (software) 3D world at the screen's resolution and shape - the GPU world switched off.
//
// MM6 draws its world into a 640x480 buffer whose 640-pixel row is built into some 130 places of its rasterizers, so
// the buffer itself cannot grow. Instead the outdoor world is drawn several times per frame (passes): every pass
// with MM6's focal length made larger and its projection centre moved, so that one 640x480 piece of a big picture
// - the window's size and shape - lands in MM6's buffer; each piece is copied out here. The big picture keeps the
// height (vertical view) of MM6's own 3D view and widens it to the window's shape, so nothing is stretched and a
// wide screen sees more to the sides. Every pass is an ordinary MM6 render (its own code draws every pixel).
//
// MM6's interface in its buffer is kept (saved before the passes, put back after), and into its 3D view goes the
// big picture made small - picture and the "what is under the mouse" buffer - so MM6's own picking, the right-click
// information and the mouse all work: the window's point maps to the same spot of MM6's 3D view (gepresent.cpp).
// GrayFace's patch puts its own copy of the picking buffer back after the world is drawn; ours is written again
// after it (MM6DX9_RestorePick, 0x4352A5).
//
// 8.31: indoors too - every pass hands MM6's BSP renderer a whole 640x480 viewport (its per-row tables hold 480 rows)
// and this piece's projection (MM6DX9_RegBeginIn / MM6DX9_RegInCam). [Display] RegularWorldHD = 0 switches it off; RegularWorldScale (percent, default 100)
// draws the big picture smaller than the window (fewer passes, faster).
#include "common.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace {
const uint32_t VIEW_STRUCT = 0x9DE398, CLIP_LEFT = 0x9DE3A8, CLIP_TOP = 0x9DE3AC, CLIP_RIGHT = 0x9DE3B0, CLIP_BOTTOM = 0x9DE3B4;
const uint32_t CENTER_X = 0x9DE3C0, CENTER_Y = 0x9DE3C4, VIEW_MUL = 0x6296F4, VIEW_DIV = 0x6296F8, MODEL_ANGLE = 0x6296F0;
const uint32_t RENDER_FLAGS = 0x90E838, BUFFER_PTR = 0x9B108C, REFS_PTR = 0x9B1090, PITCH = 0x971074, HALF_RES = 0x52D278;
const int VIEW_FIELDS = 12;
const uint32_t CAM = 0x524720;              // indoors: the BSP renderer's camera (filled by 0x434480 from 0x437040's block)
const int32_t FULL_VIEW[10] = {0, 0, 639, 479, 0, 0, 640, 479, 640, 480};

bool Ok(uint32_t a, size_t n) { return !IsBadReadPtr((void*)(uintptr_t)a, n); }
int32_t I4(uint32_t a) { return Ok(a, 4) ? *(volatile int32_t*)(uintptr_t)a : 0; }
void W4(uint32_t a, int32_t v) { if (!IsBadWritePtr((void*)(uintptr_t)a, 4)) *(volatile int32_t*)(uintptr_t)a = v; }
double RegNow() { static LARGE_INTEGER f = {}; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / f.QuadPart; }
int Ini(const char* k, int def) { return GetPrivateProfileIntA("Display", k, def, (ExeDirPath() + "MM6_DX9.ini").c_str()); }

struct St {
    bool active = false;                    // between Begin and End
    int Tw = 0, Th = 0, nx = 0, ny = 0;     // the big picture and its grid of 640x480 pieces
    int Cx = 0, Cy = 0;                     // the projection centre in the big picture
    int l = 0, t = 0, r = 0, b = 0;         // MM6's 3D view (columns l..r-1, rows t..b)
    int32_t view[VIEW_FIELDS] = {}; int32_t mul = 0, div = 0, flags = 0, angle = 0;
    uint32_t buf = 0, refs = 0; int pitch = 640;
    std::vector<uint16_t> bakC; std::vector<uint32_t> bakR;     // MM6's buffer before the passes
    std::vector<uint16_t> hdC; std::vector<uint32_t> hdR;       // the big picture
    std::vector<uint16_t> outC; int outW = 0, outH = 0; DWORD outAt = 0;   // the last finished one (shown)
    std::vector<uint32_t> pick; int pl = 0, pt = 0, pw = 0, ph = 0; uint32_t pickRef = 0; DWORD pickAt = 0;   // its picking in MM6's view
    bool dirty = false;                     // the last frame was drawn in passes (MM6's surface list is the last pass's)
    double ms = 0; LONG restored = 0;
    // 8.31 indoors: MM6's BSP renderer is handed one 640x480 piece per pass through its camera block (0x524720)
    bool indoor = false; int32_t camVp[4] = {}; int32_t focalBig = 0; int tile = 0;
} s;

std::string Why;
}

bool GePresent_WndSize(int& w, int& h);
// 8.30: the rows of passes the frame time allows (2 to start; the average of the last frames' pass time decides)
static int regRows = 2; static double regAvgMs = -1; static int regSeen = 0;
static int RegRows() { return regRows; }
static void RegTimed(double ms, int passes) {
    regAvgMs = regAvgMs < 0 ? ms : regAvgMs * 0.85 + ms * 0.15;
    if (++regSeen < 20) return;
    double perRow = regAvgMs / std::max(1, regRows);
    if (regAvgMs > 34 && regRows > 1) { regRows--; regSeen = 0; regAvgMs = -1; Diag("Regular world: %d row(s) of passes (%.0f ms for %d passes was too slow)", regRows, ms, passes); }
    else if (regAvgMs + perRow < 22 && regRows < 4) { regRows++; regSeen = 0; regAvgMs = -1; Diag("Regular world: %d rows of passes (time to spare)", regRows); }
}
bool GePresent_RegularFillWanted();

// 1: draw this outdoor frame in passes (the number of passes is returned by MM6DX9_RegBegin)
static bool RegWanted(std::string& why) {
    static int on = -1; if (on < 0) on = Ini("RegularWorldHD", 1) ? 1 : 0;
    if (!on) { why = "off ([Display] RegularWorldHD=0)"; return false; }
    if (!GePresent_RegularFillWanted()) { why = "not the regular world (GPU world on, own HUD off or RegularWorldFill=0)"; return false; }
    if (I4(0x5F811C) != -1 || I4(0x4BCDD8) != 0) { why = "not the game view"; return false; }
    { int w = I4(0x6107D4); if (w != 1 && w != 2) { why = "not indoors or outdoors"; return false; } }
    if (Ok(HALF_RES, 1) && *(volatile uint8_t*)HALF_RES) { why = "MM6's half resolution is on"; return false; }
    return true;
}

extern "C" int WINAPI MM6DX9_RegNeedFull() { bool d = s.dirty; s.dirty = false; return d ? 1 : 0; }

void GpuWorld_FixSpriteScales();
extern "C" int WINAPI MM6DX9_RegBegin() {
    if (s.active) return 0;
    GpuWorld_FixSpriteScales();
    std::string why;
    if (!RegWanted(why)) { Why = why; return 0; }
    if (I4(0x6107D4) != 2) { Why = "indoors (drawn through MM6DX9_RegBeginIn)"; return 0; }
    int W = 0, H = 0;
    if (!GePresent_WndSize(W, H) || W < 320 || H < 240) { Why = "no window size yet"; return 0; }
    int l = I4(CLIP_LEFT), t = I4(CLIP_TOP), r = I4(CLIP_RIGHT), b = I4(CLIP_BOTTOM);
    if (l < 0 || t < 0 || r > 640 || b > 479 || r - l < 100 || b - t < 100) { Why = "MM6's view rectangle not sane"; return 0; }
    int32_t mul = I4(VIEW_MUL), div = I4(VIEW_DIV), cy = I4(CENTER_Y);
    if (mul <= 0 || mul > 20000) { Why = "MM6's focal length not sane"; return 0; }
    static int scale = -1; if (scale < 0) scale = std::max(25, std::min(100, Ini("RegularWorldScale", 100)));
    int vh = b - t + 1;
    int Tw = W * scale / 100, Th = H * scale / 100;
    // 8.30: as many passes as the frame rate allows - every pass is a whole MM6 render; 2560x1440 took 12 (12 frames a
    //  second). The picture is a whole number of rows of passes high (480, 960, 1440...), as wide as the window's shape
    //  wants; the number of rows follows the time the passes take (fewer under ~30 frames a second, more when quick).
    //  [Display] RegularWorldPasses = 0 (default) chooses; 1..4 fixes the rows.
    {
        static int fixedRows = -1; if (fixedRows < 0) fixedRows = std::max(0, std::min(4, Ini("RegularWorldPasses", 0)));
        int maxRows = std::max(1, (Th + 479) / 480);
        int rows = fixedRows ? std::min(fixedRows, maxRows) : std::min(RegRows(), maxRows);
        Th = std::min(Th, rows * 480); Tw = std::min(Tw, (int)((long long)Th * W / H));
    }
    // (at most 16 passes - past that the picture is made smaller)
    while ((Tw + 639) / 640 * ((Th + 479) / 480) > 16) { Tw = Tw * 9 / 10; Th = Th * 9 / 10; }
    double F = Th / (double)vh;
    int32_t mulF = (int32_t)std::floor(mul * F);
    if (mulF <= mul) { Why = "the window is not larger than MM6's view"; return 0; }
    F = mulF / (double)mul;
    uint32_t buf = (uint32_t)I4(BUFFER_PTR), refs = (uint32_t)I4(REFS_PTR); int pitch = I4(PITCH);
    if (!buf || !refs || pitch < 640 || pitch > 4096 || !Ok(buf, (size_t)pitch * 2 * 480) || !Ok(refs, (size_t)pitch * 4 * 480)) { Why = "MM6's buffers not readable"; return 0; }
    s.Tw = Tw; s.Th = Th; s.nx = (Tw + 639) / 640; s.ny = (Th + 479) / 480; s.indoor = false;
    s.Cx = Tw / 2; s.Cy = (int)std::floor(F * (cy - t + 0.5) + 0.5);
    s.l = l; s.t = t; s.r = r; s.b = b; s.buf = buf; s.refs = refs; s.pitch = pitch;
    for (int i = 0; i < VIEW_FIELDS; i++) s.view[i] = I4(VIEW_STRUCT + i * 4);
    s.mul = mul; s.div = div; s.flags = I4(RENDER_FLAGS); s.angle = I4(MODEL_ANGLE);
    s.bakC.resize((size_t)640 * 480); s.bakR.resize((size_t)640 * 480);
    for (int y = 0; y < 480; y++) {
        memcpy(&s.bakC[(size_t)y * 640], (const uint16_t*)(uintptr_t)buf + (size_t)y * pitch, 640 * 2);
        memcpy(&s.bakR[(size_t)y * 640], (const uint32_t*)(uintptr_t)refs + (size_t)y * pitch, 640 * 4);
    }
    s.hdC.assign((size_t)Tw * Th, 0); s.hdR.assign((size_t)Tw * Th, 0);
    for (int i = 0; i < 10; i++) W4(VIEW_STRUCT + i * 4, FULL_VIEW[i]);
    W4(VIEW_MUL, mulF); W4(VIEW_DIV, (int32_t)(0x10000 / mulF));
    W4(RENDER_FLAGS, s.flags | 2);                           // (every pass a new projection: MM6's full path)
    // the buildings' side culling angle: wide enough for the wider view (MM6's own sprite cone is 45 degrees each way)
    double halfDeg = std::atan((Tw * 0.5) / mulF) * 57.29578;
    if (s.angle >= 1 && s.angle <= 90) W4(MODEL_ANGLE, std::min(89, std::max<int>(s.angle, (int)std::ceil(halfDeg) + 12)));
    s.active = true; s.ms = RegNow();
    return s.nx * s.ny;
}

extern "C" int WINAPI MM6DX9_RegPass(int i) {
    if (!s.active || i < 0 || i >= s.nx * s.ny) return 0;
    if (s.indoor) { s.tile = i; return 1; }
    int tx = i % s.nx, ty = i / s.nx;
    W4(CENTER_X, s.Cx - tx * 640); W4(CENTER_Y, s.Cy - ty * 480);
    for (int k = 0; k < 10; k++) W4(VIEW_STRUCT + k * 4, FULL_VIEW[k]);
    W4(VIEW_MUL, (int32_t)std::floor(s.mul * (s.Th / (double)(s.b - s.t + 1))));
    return 1;
}

extern "C" int WINAPI MM6DX9_RegTile(int i) {
    if (!s.active || i < 0 || i >= s.nx * s.ny) return 0;
    int tx = i % s.nx, ty = i / s.nx, x0 = tx * 640, y0 = ty * 480;
    int w = std::min(640, s.Tw - x0), h = std::min(480, s.Th - y0);
    uint32_t buf = (uint32_t)I4(BUFFER_PTR), refs = (uint32_t)I4(REFS_PTR);
    if (buf != s.buf || refs != s.refs || w <= 0 || h <= 0) return 0;
    for (int y = 0; y < h; y++) {
        memcpy(&s.hdC[(size_t)(y0 + y) * s.Tw + x0], (const uint16_t*)(uintptr_t)buf + (size_t)y * s.pitch, (size_t)w * 2);
        memcpy(&s.hdR[(size_t)(y0 + y) * s.Tw + x0], (const uint32_t*)(uintptr_t)refs + (size_t)y * s.pitch, (size_t)w * 4);
    }
    return 1;
}

extern "C" int WINAPI MM6DX9_RegEnd(int ok) {
    if (!s.active) return 0;
    s.active = false;
    if (s.indoor) {
        // (0x434480 works out the next frame's centre and size from this camera's last viewport: MM6's own one back)
        for (int k = 0; k < 4; k++) W4(CAM + 0x44 + k * 4, s.camVp[k]);
    } else {
        for (int i = 0; i < VIEW_FIELDS; i++) W4(VIEW_STRUCT + i * 4, s.view[i]);
        W4(VIEW_MUL, s.mul); W4(VIEW_DIV, s.div); W4(RENDER_FLAGS, s.flags);
        if (s.angle >= 1 && s.angle <= 90) W4(MODEL_ANGLE, s.angle);
    }
    uint32_t buf = s.buf, refs = s.refs; int pitch = s.pitch;
    for (int y = 0; y < 480; y++) {
        memcpy((uint16_t*)(uintptr_t)buf + (size_t)y * pitch, &s.bakC[(size_t)y * 640], 640 * 2);
        memcpy((uint32_t*)(uintptr_t)refs + (size_t)y * pitch, &s.bakR[(size_t)y * 640], 640 * 4);
    }
    s.dirty = true;
    if (!ok) return 0;
    // MM6's 3D view gets the big picture made small (picture and picking) - its mouse maps the window onto that view
    int vw = s.r - s.l, vh = s.b - s.t + 1;
    s.pick.resize((size_t)vw * vh); s.pl = s.l; s.pt = s.t; s.pw = vw; s.ph = vh;
    for (int y = 0; y < vh; y++) {
        int sy = std::min(s.Th - 1, (int)((y + 0.5) * s.Th / vh));
        uint16_t* oc = (uint16_t*)(uintptr_t)buf + (size_t)(s.t + y) * pitch + s.l;
        uint32_t* orr = (uint32_t*)(uintptr_t)refs + (size_t)(s.t + y) * pitch + s.l;
        for (int x = 0; x < vw; x++) {
            int sx = std::min(s.Tw - 1, (int)((x + 0.5) * s.Tw / vw));
            size_t k = (size_t)sy * s.Tw + sx;
            oc[x] = s.hdC[k]; orr[x] = s.hdR[k]; s.pick[(size_t)y * vw + x] = s.hdR[k];
        }
    }
    s.pickRef = refs; s.pickAt = GetTickCount();
    s.outC.swap(s.hdC); s.outW = s.Tw; s.outH = s.Th; s.outAt = GetTickCount();
    double ms = RegNow() - s.ms;
    RegTimed(ms, s.nx * s.ny);
    static DWORD said = 0;
    if (GetTickCount() - said > 10000) { said = GetTickCount(); Diag(s.indoor ? "Regular world in full resolution (indoors): %dx%d drawn by MM6 in %d passes of 640x480, %.0f ms (MM6's view %d,%d - %d,%d)" : "Regular world in full resolution (outdoors): %dx%d drawn by MM6 in %d passes of 640x480, %.0f ms (MM6's view %d,%d - %d,%d)", s.Tw, s.Th, s.nx * s.ny, ms, s.l, s.t, s.r, s.b); }
    return 1;
}

// ---- 8.31: indoors. 0x437040 fills a block on its stack (+0x1C field of view in degrees, +0x20 buffer, +0x24 pitch,
// +0x28 rows, +0x2C..+0x38 viewport x1 y1 x2 y2, +0x3C horizon fraction, +0x40 picking buffer) and calls the BSP
// renderer 0x4346E0, whose first step (0x433040 -> 0x434480) turns it into the camera at 0x524720: focal length +0x30
// (16.16) and its inverse +0x34, height/width +0x5C/+0x60, projection centre +0x64/+0x68. The Lua hook gives every pass
// the viewport 0,0,639,479; right after 0x434480 (0x433051) MM6DX9_RegInCam puts the big picture's focal length and
// this piece's centre in - everything after (portals, walls, sprites) works from those, as MM6's own frame does.
static double RdD(uint32_t a, double def) { if (!Ok(a, 8)) return def; double v = *(volatile double*)(uintptr_t)a; return (v > 0 && v < 10) ? v : def; }
extern "C" int WINAPI MM6DX9_RegBeginIn(uint32_t block) {
    if (s.active || !block || !Ok(block, 0x44)) return 0;
    GpuWorld_FixSpriteScales();
    std::string why;
    if (!RegWanted(why)) { Why = why; return 0; }
    if (I4(0x6107D4) != 1) { Why = "outdoors (drawn through MM6DX9_RegBegin)"; return 0; }
    int W = 0, H = 0;
    if (!GePresent_WndSize(W, H) || W < 320 || H < 240) { Why = "no window size yet"; return 0; }
    int fov = I4(block + 0x1C), x1 = I4(block + 0x2C), y1 = I4(block + 0x30), x2 = I4(block + 0x34), y2 = I4(block + 0x38);
    int32_t frac = I4(block + 0x3C);
    if (fov < 10 || fov > 170 || x1 < 0 || y1 < 0 || x2 > 639 || y2 > 479 || x2 - x1 < 100 || y2 - y1 < 100) { Why = "MM6's indoor view block not sane"; return 0; }
    if (I4(block + 0x24) != 640 || I4(block + 0x28) != 480) { Why = "MM6's indoor buffer not 640x480"; return 0; }
    int vw = x2 - x1 + 1, vh = y2 - y1 + 1;
    // MM6's own focal length: (w * 0.5) / tan((fov >> 1) * k) + 0.5 (0x434480's constants)
    double c5 = RdD(0x4B93D0, 0.5), kr = RdD(0x4B93E8, 3.14159265358979 / 180);
    double f = vw * c5 / std::tan((fov >> 1) * kr) + c5;
    if (f < 50 || f > 5000) { Why = "MM6's indoor focal length not sane"; return 0; }
    int cyRel = (y2 - (int)(((int64_t)vh * frac) >> 16)) - y1;
    static int scale = -1; if (scale < 0) scale = std::max(25, std::min(100, Ini("RegularWorldScale", 100)));
    int Tw = W * scale / 100, Th = H * scale / 100;
    {
        static int fixedRows = -1; if (fixedRows < 0) fixedRows = std::max(0, std::min(4, Ini("RegularWorldPasses", 0)));
        int maxRows = std::max(1, (Th + 479) / 480);
        int rows = fixedRows ? std::min(fixedRows, maxRows) : std::min(RegRows(), maxRows);
        Th = std::min(Th, rows * 480); Tw = std::min(Tw, (int)((long long)Th * W / H));
    }
    while ((Tw + 639) / 640 * ((Th + 479) / 480) > 16) { Tw = Tw * 9 / 10; Th = Th * 9 / 10; }
    double F = Th / (double)vh;
    int32_t fBig = (int32_t)std::floor(f * F);
    if (fBig <= (int)f) { Why = "the window is not larger than MM6's view"; return 0; }
    uint32_t buf = (uint32_t)I4(block + 0x20), refs = (uint32_t)I4(block + 0x40); int pitch = 640;
    if (!buf || !refs || !Ok(buf, (size_t)pitch * 2 * 480) || !Ok(refs, (size_t)pitch * 4 * 480)) { Why = "MM6's buffers not readable"; return 0; }
    s.Tw = Tw; s.Th = Th; s.nx = (Tw + 639) / 640; s.ny = (Th + 479) / 480; s.indoor = true; s.tile = 0;
    s.Cx = Tw / 2; s.Cy = (int)std::floor(F * (cyRel + 0.5) + 0.5); s.focalBig = fBig;
    s.l = x1; s.t = y1; s.r = x2 + 1; s.b = y2; s.buf = buf; s.refs = refs; s.pitch = pitch;
    for (int k = 0; k < 4; k++) s.camVp[k] = I4(CAM + 0x44 + k * 4);
    s.bakC.resize((size_t)640 * 480); s.bakR.resize((size_t)640 * 480);
    for (int y = 0; y < 480; y++) {
        memcpy(&s.bakC[(size_t)y * 640], (const uint16_t*)(uintptr_t)buf + (size_t)y * pitch, 640 * 2);
        memcpy(&s.bakR[(size_t)y * 640], (const uint32_t*)(uintptr_t)refs + (size_t)y * pitch, 640 * 4);
    }
    s.hdC.assign((size_t)Tw * Th, 0); s.hdR.assign((size_t)Tw * Th, 0);
    s.active = true; s.ms = RegNow();
    return s.nx * s.ny;
}
// right after 0x434480 filled the camera (0x433051): this pass's projection
extern "C" int WINAPI MM6DX9_RegInCam() {
    if (!s.active || !s.indoor) return 0;
    int tx = s.tile % s.nx, ty = s.tile / s.nx;
    int32_t f16 = s.focalBig << 16;
    W4(CAM + 0x30, f16);
    W4(CAM + 0x34, (int32_t)(((int64_t)0x10000 << 16) / f16));
    W4(CAM + 0x5C, 480); W4(CAM + 0x60, 640);
    W4(CAM + 0x64, s.Cx - tx * 640); W4(CAM + 0x68, s.Cy - ty * 480);
    return 1;
}

// the last big picture (16-bit 565, w x h), when it is fresh
bool RegWorld_Image(const uint16_t** px, int* w, int* h) {
    if (s.outC.empty() || !s.outAt || GetTickCount() - s.outAt > 300) return false;
    *px = s.outC.data(); *w = s.outW; *h = s.outH; return true;
}
// MM6's 3D view rectangle the picture belongs to (for the mouse)
bool RegWorld_View(RECT& v) { if (!s.pw) return false; v = RECT{s.pl, s.pt, s.pl + s.pw, s.pt + s.ph}; return true; }

// after GrayFace put its old copy of the picking buffer back
int RegWorld_RestorePick() {
    if (s.pick.empty() || !s.pickAt || GetTickCount() - s.pickAt > 300) return 0;
    uint32_t refs = (uint32_t)I4(REFS_PTR); int pitch = I4(PITCH);
    if (refs != s.pickRef || pitch < 640 || !Ok(refs, (size_t)pitch * 4 * 480)) return 0;
    for (int y = 0; y < s.ph; y++) memcpy((uint32_t*)(uintptr_t)refs + (size_t)(s.pt + y) * pitch + s.pl, &s.pick[(size_t)y * s.pw], (size_t)s.pw * 4);
    InterlockedIncrement(&s.restored);
    return 1;
}

void RegWorld_Note() {
    static DWORD at = 0; if (GetTickCount() - at < 10000) return; at = GetTickCount();
    if (!GePresent_RegularFillWanted()) return;
    if (!Why.empty() && (!s.outAt || GetTickCount() - s.outAt > 1000)) Diag("Regular world in full resolution: not drawn - %s", Why.c_str());
}
