// 4.87: MM6 DX9's own in-game HUD, drawn INTO the picture (not an overlay window).
// The Graphics Enhancer's New HUD is built on MM6's original one: it draws over it and hands its clicks on to MM6's old
// buttons underneath. This HUD needs neither: in the game view (the enhancer's keyed frames) the enhancer's HUD areas
// are made see-through and this one is laid into the frame itself - so it is part of the same picture RTX Remix and
// Direct3D 9 show, at the frame's resolution - and its clicks never reach MM6's old interface: they act directly
// (select a hero, open the character screen, the map, the game menu, zoom the minimap).
// The look follows the enhancer's HUD: round gold-ringed portraits with HP / SP bars along the bottom, food on the left,
// gold on the right; the minimap in a gold ring top right with a compass, zoom buttons and a clock; the menu plate top
// left. Everything is drawn here (no picture of the enhancer's is used); the faces and the area map are MM6's own.
// The data comes from the bridge script ten times a second (party, position, time, monsters near the party).
// MM6_DX9.ini [Display] OwnHud = 0 gives back the enhancer's HUD.
#include "common.h"
#include <algorithm>
#include <map>
#include <set>
#include <cmath>
#include <psapi.h>

namespace {
struct HHero { bool ok = false; std::string name, cond; int cls = 0, hp = 0, fhp = 1, sp = 0, fsp = 0, ready = 1, face = 0, expr = 0, exprT = 0; };
HHero hh[4];
int hGold, hFood, hCur, hX, hY, hDir, hOutdoor, hHour, hMin, hDay, hMonth, hYear, hSeq = -1;
bool hIngame = false, hClassic = false; DWORD hLastData = 0;
std::string hMap;
struct Dot { int x, y, hostile; };
std::vector<Dot> hMons;
struct Hire { int pic = 0; std::string name; }; std::vector<Hire> hHire;   // (8.60: the hirelings)

std::vector<std::string> Split(const std::string& l, char c) {
    std::vector<std::string> v; size_t a = 0;
    for (;;) { size_t b = l.find(c, a); v.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; }
    return v;
}
int I(const std::vector<std::string>& v, size_t k) { return k < v.size() ? atoi(v[k].c_str()) : 0; }
std::string S(const std::vector<std::string>& v, size_t k) { return k < v.size() ? v[k] : std::string(); }

bool Load() {
    std::string t; int seq;
    if (!Gfx_HudData(t, seq)) return false;
    if (seq == hSeq) return false;
    hSeq = seq; hLastData = GetTickCount();
    hMons.clear(); hHire.clear();
    for (const std::string& l : Split(t, '\n')) {
        auto v = Split(l, '\t');
        if (v.empty()) continue;
        if (v[0] == "H") {
            hIngame = I(v, 1) != 0; hGold = I(v, 2); hFood = I(v, 3); hCur = I(v, 4); hX = I(v, 5); hY = I(v, 6); hDir = I(v, 7);
            hMap = S(v, 8); hOutdoor = I(v, 9); hHour = I(v, 10); hMin = I(v, 11); hDay = I(v, 12); hMonth = I(v, 13); hYear = I(v, 14); hClassic = I(v, 15) != 0;
        } else if (v[0] == "P") {
            int i = I(v, 1); if (i < 0 || i > 3) continue;
            HHero& p = hh[i]; p.ok = true; p.name = S(v, 2); p.cls = I(v, 3); p.hp = I(v, 4); p.fhp = std::max(1, I(v, 5));
            p.sp = I(v, 6); p.fsp = I(v, 7); p.cond = S(v, 8); p.ready = I(v, 9); p.face = I(v, 10); p.expr = I(v, 11); p.exprT = I(v, 12);
        } else if (v[0] == "M") hMons.push_back({I(v, 1), I(v, 2), I(v, 3)});
        else if (v[0] == "R") hHire.push_back({I(v, 2), S(v, 3)});
    }
    return true;
}

// ---- surfaces (offscreen DIBs; drawn in units of the 480-unit-high frame)
struct HW { HDC dc = 0; HBITMAP bmp = 0; uint32_t* px = nullptr; int w = 0, h2 = 0; double ox = 0, oy = 0; };
HW wBar, wMap, wBtn, wStat, wPanel, wStatus;
double gS = 1, gWu = 640;
bool Surface(HW& w, int pw, int ph) {
    if (w.bmp && w.w == pw && w.h2 == ph) return true;
    if (w.bmp) DeleteObject(w.bmp);
    if (!w.dc) { w.dc = CreateCompatibleDC(NULL); SetGraphicsMode(w.dc, GM_ADVANCED); SetBkMode(w.dc, TRANSPARENT); }
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = pw; bi.bmiHeader.biHeight = -ph;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    w.bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&w.px, NULL, 0);
    if (!w.bmp) { w.px = nullptr; w.w = w.h2 = 0; return false; }
    SelectObject(w.dc, w.bmp);
    w.w = pw; w.h2 = ph;
    return true;
}
const int K = 8;                                           // GDI draws at 8x (integer coordinates), the transform 1/8
void Begin(HW& w) { memset(w.px, 0, (size_t)w.w * w.h2 * 4); XFORM xf = {(float)(gS / K), 0, 0, (float)(gS / K), (float)(-w.ox * gS), (float)(-w.oy * gS)}; SetWorldTransform(w.dc, &xf); }
void Opaque(HW& w) { GdiFlush(); for (size_t i = 0, n = (size_t)w.w * w.h2; i < n; i++) { uint32_t c = w.px[i] & 0xFFFFFF; w.px[i] = c ? (c | 0xFF000000u) : 0; } }

// ---- drawing helpers (in units)
const COLORREF GOLD = RGB(222, 178, 82), GOLD_HI = RGB(255, 226, 140), GOLD_DK = RGB(120, 84, 30), DARK = RGB(12, 12, 16), PLATE = RGB(36, 30, 24);
const COLORREF TXT = RGB(240, 236, 224), DIM = RGB(170, 160, 140);
std::map<int, HFONT> fonts;
HFONT Font(int hl, bool bold) {
    int key = hl * 2 + (bold ? 1 : 0);
    auto it = fonts.find(key);
    if (it != fonts.end()) return it->second;
    return fonts[key] = CreateFontA(-hl, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Georgia");
}
void RR(HDC dc, double l, double t, double r, double b, double rad, COLORREF fill, COLORREF border = CLR_INVALID, double bw = 1) {
    HBRUSH br = fill == CLR_INVALID ? (HBRUSH)GetStockObject(NULL_BRUSH) : CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, (int)(bw * K), border == CLR_INVALID ? (fill == CLR_INVALID ? 0 : fill) : border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, (int)(l * K), (int)(t * K), (int)(r * K), (int)(b * K), (int)(rad * K), (int)(rad * K));
    SelectObject(dc, ob); SelectObject(dc, op); if (fill != CLR_INVALID) DeleteObject(br); DeleteObject(pen);
}
void Circ(HDC dc, double cx, double cy, double r, COLORREF fill, COLORREF border = CLR_INVALID, double bw = 1) {
    HBRUSH br = fill == CLR_INVALID ? (HBRUSH)GetStockObject(NULL_BRUSH) : CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, (int)(bw * K), border == CLR_INVALID ? (fill == CLR_INVALID ? 0 : fill) : border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Ellipse(dc, (int)((cx - r) * K), (int)((cy - r) * K), (int)((cx + r) * K), (int)((cy + r) * K));
    SelectObject(dc, ob); SelectObject(dc, op); if (fill != CLR_INVALID) DeleteObject(br); DeleteObject(pen);
}
void Line(HDC dc, double x0, double y0, double x1, double y1, COLORREF c, double bw) {
    HPEN pen = CreatePen(PS_SOLID, (int)(bw * K), c); HGDIOBJ op = SelectObject(dc, pen);
    MoveToEx(dc, (int)(x0 * K), (int)(y0 * K), NULL); LineTo(dc, (int)(x1 * K), (int)(y1 * K));
    SelectObject(dc, op); DeleteObject(pen);
}
void Txt(HDC dc, double x, double y, double wdt, const std::string& s, double hu, bool bold, COLORREF c, UINT align = DT_LEFT) {
    SelectObject(dc, Font((int)(hu * K), bold));
    RECT r = {(int)(x * K), (int)(y * K), (int)((x + wdt) * K), (int)((y + hu * 1.5) * K)};
    SetTextColor(dc, RGB(8, 6, 4));                         // a dark edge so it reads over anything
    RECT r2 = r; OffsetRect(&r2, K / 2, K / 2); DrawTextA(dc, s.c_str(), -1, &r2, align | DT_SINGLELINE | DT_NOPREFIX);
    SetTextColor(dc, c); DrawTextA(dc, s.c_str(), -1, &r, align | DT_SINGLELINE | DT_NOPREFIX);
}
// a gold ring like the enhancer's frames: dark outer line, gold, highlight, dark inner line
void GoldRing(HDC dc, double cx, double cy, double r, double w) {
    Circ(dc, cx, cy, r + w * 0.5, CLR_INVALID, GOLD_DK, w * 0.5);
    Circ(dc, cx, cy, r, CLR_INVALID, GOLD, w);
    Circ(dc, cx, cy, r - w * 0.15, CLR_INVALID, GOLD_HI, w * 0.25);
    Circ(dc, cx, cy, r - w * 0.55, CLR_INVALID, GOLD_DK, w * 0.3);
}
void Gem(HDC dc, double cx, double cy, double r, COLORREF c) {
    Circ(dc, cx, cy, r, c, GOLD_DK, r * 0.3);
    Circ(dc, cx - r * 0.3, cy - r * 0.3, r * 0.3, RGB(255, 255, 255));
}
// a bar in a gold-edged pill, its value written in it
void Pill(HDC dc, double l, double t, double r, double b, int v, int full, COLORREF fillC, COLORREF edge, bool text) {
    double h = b - t;
    RR(dc, l - 1, t - 1, r + 1, b + 1, h + 2, CLR_INVALID, GOLD, 1.4);
    RR(dc, l, t, r, b, h, RGB(16, 12, 14), edge, 1.0);
    double w = full > 0 ? (r - l - 2) * std::max(0, std::min(v, full)) / (double)full : 0;
    if (w > 0.5) RR(dc, l + 1, t + 1, l + 1 + w, b - 1, h - 2, fillC);
    if (text) Txt(dc, l, t - 0.6, r - l, std::to_string(v) + "/" + std::to_string(full), h * 0.85, true, TXT, DT_CENTER);
}
// MM6's icons
struct Pic { std::vector<uint32_t> px; int w = 0, h = 0; bool ok = false; };
std::map<std::string, Pic> pics;
const Pic* GetPic(const std::string& n) {
    auto it = pics.find(n);
    if (it != pics.end()) return it->second.ok ? &it->second : nullptr;
    Pic& p = pics[n];
    p.ok = GpuWorld_IconPixels(n, p.px, p.w, p.h);
    return p.ok ? &p : nullptr;
}
// 8.62: the Enhancer's own HUD pictures (the launcher copies them into MM6_DX9_Assets\Hud on your machine): "GEOV1" =
//  u16 width, height, 4 spare bytes, u32 runs, u32 pixels, then per run u16 y, x, length and RGB565 pixels; "GEDL1" =
//  u16 width, height, frames and one RGB565 picture per frame (0 = see-through). Kept as ARGB, alpha = covered.
struct Art { std::vector<uint32_t> px; int w = 0, h = 0, frames = 1; };
static uint32_t C565(uint16_t v) { int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31; uint32_t c = (uint32_t)(r * 255 / 31) << 16 | (uint32_t)(g * 255 / 63) << 8 | (uint32_t)(b * 255 / 31); return 0xFF000000u | (c ? c : 0x010101u); }
static std::vector<uint8_t> ReadFileAll(const std::string& p) {
    std::vector<uint8_t> f; if (FILE* fp = fopen(p.c_str(), "rb")) { fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET);
        if (n > 0 && n < (16 << 20)) { f.resize(n); if (fread(f.data(), 1, n, fp) != (size_t)n) f.clear(); } fclose(fp); }
    return f;
}
const Art* GeArt(const std::string& name) {
    static std::map<std::string, Art> arts; static std::set<std::string> missing;
    auto it = arts.find(name); if (it != arts.end()) return &it->second;
    if (missing.count(name)) return nullptr;
    std::vector<uint8_t> f = ReadFileAll(ExeDirPath() + "MM6_DX9_Assets\\Hud\\" + name);
    if (f.empty()) f = ReadFileAll(ExeDirPath() + "Data\\MM6GraphicsEnhancer-" + name);
    auto u16 = [&](size_t o) -> int { return o + 2 <= f.size() ? f[o] | f[o + 1] << 8 : -1; };
    auto u32 = [&](size_t o) -> long long { return o + 4 <= f.size() ? (long long)(f[o] | f[o + 1] << 8 | f[o + 2] << 16 | (uint32_t)f[o + 3] << 24) : -1; };
    Art a; bool ok = false;
    if (f.size() > 21 && !memcmp(f.data(), "GEOV1", 5)) {
        a.w = u16(5); a.h = u16(7); long long runs = u32(13);
        if (a.w > 0 && a.h > 0 && a.w <= 2048 && a.h <= 2048 && runs >= 0 && runs < 100000) {
            a.px.assign((size_t)a.w * a.h, 0); size_t p = 21; ok = true;
            for (long long r = 0; r < runs && ok; r++) {
                int y = u16(p), x = u16(p + 2), n = u16(p + 4); p += 6;
                if (y < 0 || x < 0 || n < 0 || p + (size_t)n * 2 > f.size()) { ok = false; break; }
                for (int k = 0; k < n; k++) if (y < a.h && x + k < a.w) a.px[(size_t)y * a.w + x + k] = C565((uint16_t)u16(p + k * 2));
                p += (size_t)n * 2;
            }
        }
    } else if (f.size() > 11 && !memcmp(f.data(), "GEDL1", 5)) {
        a.w = u16(5); a.h = u16(7); a.frames = u16(9);
        if (a.w > 0 && a.h > 0 && a.frames > 0 && 11 + (size_t)a.w * a.h * 2 * a.frames <= f.size()) {
            a.px.resize((size_t)a.w * a.h * a.frames);
            for (size_t k = 0; k < a.px.size(); k++) { uint16_t v = (uint16_t)u16(11 + k * 2); a.px[k] = v ? C565(v) : 0; }
            ok = true;
        }
    }
    if (!ok) { missing.insert(name); return nullptr; }
    Diag("HUD: the Enhancer's %s (%dx%d%s)", name.c_str(), a.w, a.h, a.frames > 1 ? ", frames" : "");
    return &(arts[name] = std::move(a));
}
// one frame of a picture over a surface: (l, t) and the size in units, smoothly scaled, mixed by how much it covers
void BlitArt(HW& w, const Art* a, double l, double t, double uw, double uh, int frame = 0) {
    if (!a) return;
    frame = std::max(0, std::min(a->frames - 1, frame));
    const uint32_t* src = a->px.data() + (size_t)frame * a->w * a->h;
    int X0 = (int)floor((l - w.ox) * gS), Y0 = (int)floor((t - w.oy) * gS), X1 = (int)ceil((l + uw - w.ox) * gS), Y1 = (int)ceil((t + uh - w.oy) * gS);
    double kx = a->w / (uw * gS), ky = a->h / (uh * gS);
    for (int Y = std::max(0, Y0); Y < std::min(w.h2, Y1); Y++)
        for (int X = std::max(0, X0); X < std::min(w.w, X1); X++) {
            double acc[4] = {0, 0, 0, 0};
            for (int s = 0; s < 4; s++) {                                       // (4 samples: soft edges at any size)
                double sx = ((X + 0.25 + 0.5 * (s & 1)) - (l - w.ox) * gS) * kx, sy = ((Y + 0.25 + 0.5 * (s >> 1)) - (t - w.oy) * gS) * ky;
                int ix = (int)sx, iy = (int)sy; if (sx < 0 || sy < 0 || ix >= a->w || iy >= a->h) continue;
                uint32_t c = src[(size_t)iy * a->w + ix]; if (!(c >> 24)) continue;
                acc[0] += (c >> 16) & 255; acc[1] += (c >> 8) & 255; acc[2] += c & 255; acc[3] += 1;
            }
            if (acc[3] <= 0) continue;
            uint32_t& d = w.px[(size_t)Y * w.w + X]; double cov = acc[3] / 4;
            int r = (int)(acc[0] / acc[3] * cov + ((d >> 16) & 255) * (1 - cov)), g = (int)(acc[1] / acc[3] * cov + ((d >> 8) & 255) * (1 - cov)), b = (int)(acc[2] / acc[3] * cov + (d & 255) * (1 - cov));
            uint32_t o = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b; d = 0xFF000000u | (o ? o : 0x010101u);
        }
}
// a picture into a circle (the face in its ring), filling it
// 4.88: MM6's face icons are 59x79 portraits in a grey oval frame. 4.87 laid the icon's whole width over the circle:
// the frame and the grey corners showed as a white zigzag over every head, and the few see-through pixels inside a
// face (MM6 keys some) as black specks. Now only the face inside the oval is used (smoothly sampled), see-through
// pixels take their neighbours' colour.
static uint32_t PicAt(const Pic* p, int x, int y) {
    x = std::max(0, std::min(p->w - 1, x)); y = std::max(0, std::min(p->h - 1, y));
    uint32_t c = p->px[(size_t)y * p->w + x];
    if (c >> 24) return c;
    for (int r = 1; r <= 4; r++)                                    // a see-through pixel: the nearest opaque one
        for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
            int X = x + dx, Y = y + dy;
            if (X < 0 || Y < 0 || X >= p->w || Y >= p->h) continue;
            uint32_t d = p->px[(size_t)Y * p->w + X];
            if (d >> 24) return d;
        }
    return 0xFF202020u;
}
void BlitCircle(HW& w, const Pic* p, double cx, double cy, double r) {
    if (!p || p->w < 4 || p->h < 4) return;
    int pcx = (int)((cx - w.ox) * gS), pcy = (int)((cy - w.oy) * gS), pr = (int)(r * gS);
    if (pr < 2) return;
    bool face = p->h > p->w;                                          // a portrait: the face inside its oval
    // (6.51: more of the face - the whole head, forehead to chin, not cut off at the ring)
    double fr = face ? p->w * 0.46 : std::min(p->w, p->h) * 0.5;      // the icon's radius that fills the circle
    double fcx = (p->w - 1) * 0.5, fcy = face ? p->h * 0.47 : (p->h - 1) * 0.5;
    double k = fr / pr;
    for (int y = -pr; y <= pr; y++)
        for (int x = -pr; x <= pr; x++) {
            if (x * x + y * y > pr * pr) continue;
            int X = pcx + x, Y = pcy + y;
            if (X < 0 || Y < 0 || X >= w.w || Y >= w.h2) continue;
            double sx = fcx + x * k, sy = fcy + y * k;
            int x0 = (int)floor(sx), y0 = (int)floor(sy); double ax = sx - x0, ay = sy - y0;
            uint32_t c00 = PicAt(p, x0, y0), c10 = PicAt(p, x0 + 1, y0), c01 = PicAt(p, x0, y0 + 1), c11 = PicAt(p, x0 + 1, y0 + 1);
            uint32_t o = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8) {
                double v = ((c00 >> sh) & 255) * (1 - ax) * (1 - ay) + ((c10 >> sh) & 255) * ax * (1 - ay)
                         + ((c01 >> sh) & 255) * (1 - ax) * ay + ((c11 >> sh) & 255) * ax * ay;
                o |= (uint32_t)std::max(1, std::min(255, (int)(v + 0.5))) << sh;
            }
            w.px[(size_t)Y * w.w + X] = o;
        }
}
const char* emblems[6] = {"ic_knig", "ic_cler", "ic_sorc", "ic_palad", "ic_arch", "ic_druid"};

// ---- geometry (units of the 480-unit-high frame; the bar on the 640-unit middle, as the enhancer's)
double Margin() { return std::max(0.0, (gWu - 640) / 2); }
const double BAR_T = 416, BAR_B = 480, MAP_W = 172, MAP_H = 172, BTN_W = 120, BTN_H = 24;
double HeroX(int i) { return Margin() + 62 + i * 128; }        // the portrait's centre
const double HERO_Y = 449, HERO_R = 21;
const double HIRE_Y = 446, HIRE_R = 11;                       // (8.60: between the last hero and the gold)
double HireX(int i) { return Margin() + 562 + i * 25; }
double mapSpan = 4600;                                         // world units from the minimap's middle to its edge
double MapCX() { return gWu - 92; } const double MAP_CY = 72, MAP_R = 56;

// 6.51: the portrait's picture for its expression, as MM6 animates it - MM6's own face frame table (dpft.bin: expression,
// picture, time, total time, flags; 4 = an expression's first frame, 1 = more frames follow), its time in 1/16 s and the
// expression's time passed in 1/128 s
int FaceFrame(int expr, int timePassed) {
    static std::vector<int16_t> t; static bool tried = false; static int n = 0;
    if (!tried) {
        tried = true; std::string f;
        if (GpuWorld_IconFile("dpft.bin", f) && f.size() >= 4) {
            n = *(const int32_t*)f.data();
            if (n > 0 && (size_t)n * 10 + 4 <= f.size()) { t.resize((size_t)n * 5); memcpy(t.data(), f.data() + 4, (size_t)n * 10); } else n = 0;
        }
    }
    if (n <= 0) return 1;
    int k = -1;
    for (int i = 0; i < n; i++) if (t[i * 5] == expr && (t[i * 5 + 4] & 4)) { k = i; break; }
    if (k < 0) return 1;
    int tick = timePassed / 8, acc = 0;                                   // (1/128 s -> 1/16 s)
    for (int i = k; i < n; i++) {
        int pic = t[i * 5 + 1], dur = std::max(1, (int)t[i * 5 + 2]);
        if (tick < acc + dur || !(t[i * 5 + 4] & 1)) return pic >= 1 && pic <= 99 ? pic : 1;
        acc += dur;
    }
    return 1;
}
void DrawBar() {
    HW& w = wBar; Begin(w); HDC dc = w.dc;
    double m = Margin();
    // food (left) and gold (right): a ring each, the number on a dark plate below
    double fx = m + 20, gx = m + 620;
    for (double cx : {fx, gx}) { Circ(dc, cx, HERO_Y - 4, 15, PLATE); GoldRing(dc, cx, HERO_Y - 4, 15, 3); }
    Circ(dc, fx - 3, HERO_Y - 6, 6, RGB(150, 60, 40)); Circ(dc, fx + 4, HERO_Y - 1, 4.5, RGB(200, 40, 40));   // a ham and an apple
    for (int k = 0; k < 3; k++) Circ(dc, gx - 4 + k * 4, HERO_Y - 2 - k * 3, 5, GOLD, GOLD_DK, 0.8);       // a pile of coins
    for (double cx : {fx, gx}) { RR(dc, cx - 22, BAR_B - 22, cx + 22, BAR_B - 6, 6, DARK, GOLD, 1.5); }
    Txt(dc, fx - 22, BAR_B - 22.5, 44, std::to_string(hFood), 12, false, TXT, DT_CENTER);
    Txt(dc, gx - 22, BAR_B - 22.5, 44, std::to_string(hGold), 12, false, GOLD_HI, DT_CENTER);
    for (int i = 0; i < 4; i++) {
        const HHero& p = hh[i]; double cx = HeroX(i);
        Circ(dc, cx, HERO_Y, HERO_R, RGB(20, 18, 16));
        if (!p.ok) { GoldRing(dc, cx, HERO_Y, HERO_R, 4); continue; }
        // HP (red edge) and SP (blue edge) bars beside the portrait
        double l = cx + HERO_R + 5, r = l + 70;
        double hr = p.fhp > 0 ? (double)p.hp / p.fhp : 0;
        COLORREF hc = hr > 0.66 ? RGB(70, 190, 70) : hr > 0.33 ? RGB(230, 200, 40) : RGB(220, 50, 40);
        Pill(dc, l, HERO_Y - 15, r, HERO_Y - 3, p.hp, p.fhp, hc, RGB(170, 30, 30), true);
        Pill(dc, l, HERO_Y + 3, r, HERO_Y + 15, p.sp, p.fsp, RGB(60, 100, 230), RGB(30, 50, 170), p.fsp > 0);
        if (p.cond != "Good") Txt(dc, l, HERO_Y + 16, 80, p.cond, 7.5, false, RGB(250, 150, 120));
    }
    Opaque(w);
    // the faces (MM6's own), then the rings over them
    for (int i = 0; i < 4; i++) if (hh[i].ok) {
        const HHero& p = hh[i];
        std::string n = p.cond == "Dead" ? "dead" : p.cond == "Eradicated" ? "eradcate" : "";
        if (n.empty() && p.face >= 0 && p.face < 12) { char b[16]; snprintf(b, sizeof b, p.face < 8 ? "male%c%02d" : "girl%c%02d", p.face < 8 ? 'a' + p.face : 'a' + p.face - 8, FaceFrame(p.expr, p.exprT)); n = b; }
        const Pic* f = GetPic(n);
        if (!f) f = GetPic(emblems[std::max(0, std::min(5, p.cls / 3))]);
        BlitCircle(w, f, HeroX(i), HERO_Y, HERO_R - 2);
    }
    // 8.60: the hirelings (the Enhancer's 34_Hirelings): their portraits in small gold rings between the heroes and the gold
    for (size_t i = 0; i < hHire.size() && i < 2; i++) { char b[16]; snprintf(b, sizeof b, "npc%03d", hHire[i].pic); const Pic* f = GetPic(b); if (f) BlitCircle(w, f, HireX((int)i), HIRE_Y, HIRE_R - 1.5); }
    XFORM xf = {(float)(gS / K), 0, 0, (float)(gS / K), (float)(-w.ox * gS), (float)(-w.oy * gS)}; SetWorldTransform(dc, &xf);
    std::vector<uint32_t> keep(w.px, w.px + (size_t)w.w * w.h2);
    for (size_t i = 0; i < hHire.size() && i < 2; i++) GoldRing(dc, HireX((int)i), HIRE_Y, HIRE_R, 2.5);
    for (int i = 0; i < 4; i++) {
        double cx = HeroX(i); bool s = i == hCur;
        GoldRing(dc, cx, HERO_Y, HERO_R, s ? 5 : 4);
        if (s) Circ(dc, cx, HERO_Y, HERO_R + 3.5, CLR_INVALID, GOLD_HI, 1.2);
        if (hh[i].ok) Gem(dc, cx, HERO_Y - HERO_R - 2, 3.2, hh[i].ready ? RGB(70, 200, 80) : RGB(200, 60, 50));
        Gem(dc, cx + HERO_R + 1, HERO_Y, 2.4, RGB(60, 120, 230));
    }
    GdiFlush();
    // what GDI drew now is opaque, the rest as it was
    for (size_t k = 0, n = keep.size(); k < n; k++) { uint32_t c = w.px[k] & 0xFFFFFF; if (c != (keep[k] & 0xFFFFFF)) w.px[k] = c ? (c | 0xFF000000u) : keep[k]; else w.px[k] = keep[k]; }
}

// ---- 8.59: indoors the minimap shows the walls MM6 has mapped (its automap outlines), each by its height against the
//  party's (the Enhancer's 60_AutomapLevels): the own floor in gold-white, drawn last; floors above in warm colours,
//  below in cool ones, fainter the farther away they are
void IndoorMap(HW& w, HDC dc, double cx, double cy, double R, double ku) {
    const uint32_t B = 0x5F7AA8;
    auto rd = [](uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? 0u : *(volatile uint32_t*)(uintptr_t)a; };
    uint32_t op = rd(B + 680), vp = rd(B + 628); int nv = (int)rd(B + 624);
    if (!op || !vp || nv <= 0 || nv > 200000 || IsBadReadPtr((void*)(uintptr_t)op, 4)) return;
    int n = *(const int32_t*)(uintptr_t)op; if (n <= 0 || n > 7000 || IsBadReadPtr((void*)(uintptr_t)(op + 4), (size_t)n * 12) || IsBadReadPtr((void*)(uintptr_t)vp, (size_t)nv * 6)) return;
    const uint8_t* o = (const uint8_t*)(uintptr_t)(op + 4); const int16_t* V = (const int16_t*)(uintptr_t)vp;
    int pz = IsBadReadPtr((void*)0x908CA0, 4) ? 0 : *(volatile int32_t*)0x908CA0;
    // (clipped to the round map)
    int dl = (int)((cx - R - w.ox) * gS), dt = (int)((cy - R - w.oy) * gS), dr = (int)((cx + R - w.ox) * gS), db = (int)((cy + R - w.oy) * gS);
    HRGN rg = CreateEllipticRgn(dl, dt, dr, db); SelectClipRgn(dc, rg);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n; i++) {
            const uint8_t* e = o + (size_t)i * 12;
            if (!(*(const uint16_t*)(e + 10) & 1)) continue;                  // (not seen yet)
            int a = *(const int16_t*)e, b = *(const int16_t*)(e + 2); if (a < 0 || b < 0 || a >= nv || b >= nv) continue;
            int z = *(const int16_t*)(e + 8), dz = z - pz; bool own = abs(dz) < 200;
            if ((pass == 1) != own) continue;
            double x0 = (V[a * 3] - hX) / ku, y0 = -(V[a * 3 + 1] - hY) / ku, x1 = (V[b * 3] - hX) / ku, y1 = -(V[b * 3 + 1] - hY) / ku;
            if (std::min(x0 * x0 + y0 * y0, x1 * x1 + y1 * y1) > (R + 30) * (R + 30)) continue;
            COLORREF c; double wdt = 1.1;
            if (own) { c = RGB(250, 236, 190); wdt = 1.4; }
            else { double f = std::max(0.25, 1.0 - (abs(dz) - 200) / 1600.0); int lv = (int)(255 * f);
                c = dz > 0 ? RGB(lv, lv * 120 / 255, lv * 60 / 255) : RGB(lv * 70 / 255, lv * 150 / 255, lv); }
            Line(dc, cx + x0, cy + y0, cx + x1, cy + y1, c, wdt);
        }
    SelectClipRgn(dc, NULL); DeleteObject(rg);
}
// ---- 8.59: the party's spells as small ivory medallions hanging at the lower left of the minimap's ring (the Enhancer's
//  62_PartyBuffs): a gold band round each one runs down with the time left; the mouse over one names it and its time
struct Buff { std::string name, glyph; COLORREF col; int64_t left; double frac; std::string kind; };
std::vector<Buff> buffs; int buffHot = -1;
std::map<std::string, int64_t> buffFull;                    // (the longest time seen left: what the band runs down from)
bool ReadBuffs() {
    auto rd8 = [](uint32_t a) -> int64_t { return IsBadReadPtr((void*)(uintptr_t)a, 8) ? 0 : *(volatile int64_t*)(uintptr_t)a; };
    int64_t now = rd8(0x908D08); if (!now) return false;
    struct Def { int idx; const char* name; const char* g; COLORREF c; const char* kind; };
    static const Def party[] = {{0, "Fire Resistance", "Fi", RGB(220, 90, 40), "fire"}, {1, "Cold Resistance", "Co", RGB(90, 160, 230), "cold"}, {2, "Electricity Resistance", "El", RGB(200, 180, 50), "elec"},
        {3, "Magic Resistance", "Ma", RGB(170, 90, 200), "magic"}, {4, "Poison Resistance", "Po", RGB(80, 170, 70), "poison"}, {5, "Feather Fall", "Fe", RGB(160, 160, 160), "feather"},
        {6, "Water Walk", "Wa", RGB(60, 130, 210), "water"}, {7, "Fly", "Fl", RGB(120, 190, 230), "fly"}, {8, "Guardian Angel", "An", RGB(230, 210, 120), "angel"},
        {10, "Wizard Eye", "Ey", RGB(120, 120, 220), "eye"}, {11, "Torch Light", "To", RGB(240, 160, 60), "torch"}};
    static const Def hero[] = {{0, "Bless", "Bl", RGB(230, 200, 90), "bless"}, {1, "Heroism", "He", RGB(220, 120, 60), "heroism"}, {2, "Haste", "Ha", RGB(90, 200, 120), "haste"},
        {3, "Shield", "Sh", RGB(120, 150, 200), "shield"}, {4, "Stoneskin", "St", RGB(150, 130, 110), "stoneskin"}};
    std::vector<Buff> nb;
    auto add = [&](const Def& d, int64_t exp) { if (exp <= now) return; int64_t left = exp - now; for (auto& b : nb) if (b.name == d.name) { b.left = std::max(b.left, left); return; } nb.push_back({d.name, d.g, d.c, left, 1, d.kind}); };
    for (const Def& d : party) add(d, rd8(0x908E34 + d.idx * 0x10));
    for (int p = 0; p < 4; p++) for (const Def& d : hero) add(d, rd8(0x908F34 + p * 0x161C + 0x1268 + d.idx * 0x10));
    for (auto& b : nb) { int64_t& f = buffFull[b.name]; if (b.left > f) f = b.left; b.frac = f > 0 ? (double)b.left / f : 1; }
    for (auto it = buffFull.begin(); it != buffFull.end();) { bool on = false; for (auto& b : nb) if (b.name == it->first) on = true; if (!on) it = buffFull.erase(it); else ++it; }
    bool ch = nb.size() != buffs.size();
    for (size_t i = 0; !ch && i < nb.size(); i++) ch = nb[i].name != buffs[i].name || (int)(nb[i].frac * 40) != (int)(buffs[i].frac * 40) || nb[i].left / 256 != buffs[i].left / 256;
    buffs.swap(nb); return ch;
}
void BuffPos(int i, double& x, double& y) { double a = (125 + i * 19) * 3.14159265 / 180; x = MapCX() + cos(a) * (MAP_R + 13); y = MAP_CY + sin(a) * (MAP_R + 13); }
std::string LeftText(int64_t t) { int64_t mins = t / 256; char b[48]; if (mins >= 60) snprintf(b, sizeof b, "%d h %02d min", (int)(mins / 60), (int)(mins % 60)); else snprintf(b, sizeof b, "%d min", (int)std::max<int64_t>(1, mins)); return b; }
HW wBuff;
void DrawBuffs() {
    HW& w = wBuff; Begin(w); HDC dc = w.dc;
    for (size_t i = 0; i < buffs.size() && i < 8; i++) {
        double x, y; BuffPos((int)i, x, y); const Buff& b = buffs[i];
        Circ(dc, x, y, 8.4, RGB(30, 24, 16));
        // the gold band: the time left, clockwise from the top
        int segs = std::max(1, (int)(b.frac * 36));
        for (int k = 0; k < segs; k++) { double a0 = -1.5707963 + k * 6.2831853 / 36, a1 = a0 + 6.2831853 / 36; Line(dc, x + cos(a0) * 7.6, y + sin(a0) * 7.6, x + cos(a1) * 7.6, y + sin(a1) * 7.6, RGB(240, 200, 90), 1.6); }
        Circ(dc, x, y, 6.2, RGB(238, 230, 206), (int)i == buffHot ? RGB(255, 240, 180) : GOLD_DK, 0.8);
        // 8.62: the Enhancer's painted medallion (Buff-<kind>-1) or its small pin picture (HudBG3-Pin-<kind>) when imported
        const Art* big = GeArt("Buff-" + b.kind + "-1.r565");
        const Art* pin = big ? nullptr : GeArt("HudBG3-Pin-" + std::string(b.kind == "eye" ? "wizardeye" : b.kind) + ".r565");
        if (big || pin) { GdiFlush(); if (big) BlitArt(w, big, x - 7.9, y - 7.9, 15.8, 15.8); else BlitArt(w, pin, x - 5, y - 5, 10, 10);
            if (big) {                                                      // (the time band on the painted rim, as the Enhancer draws it)
                for (int k = 0; k < 36; k++) { double a0 = -1.5707963 + k * 6.2831853 / 36, a1 = a0 + 6.2831853 / 36; Line(dc, x + cos(a0) * 6.9, y + sin(a0) * 6.9, x + cos(a1) * 6.9, y + sin(a1) * 6.9, k < segs ? RGB(250, 212, 96) : RGB(70, 52, 26), 1.5); }
            }
            if ((int)i == buffHot) Circ(dc, x, y, 8.1, CLR_INVALID, RGB(255, 240, 180), 0.9);
            continue; }
        Circ(dc, x, y, 4.4, CLR_INVALID, b.col, 1.0);
        Txt(dc, x - 6, y - 4.2, 12, b.glyph, 5.6, true, RGB(60, 40, 20), DT_CENTER);
    }
    GdiFlush();
    if (buffHot >= 0 && buffHot < (int)buffs.size()) {
        double x, y; BuffPos(buffHot, x, y); const Buff& b = buffs[buffHot];
        std::string t = b.name + "  -  " + LeftText(b.left);
        double tw = std::max(70.0, t.size() * 4.3 + 10), l = x - tw - 12, tp = y - 7;
        RR(dc, l, tp, l + tw, tp + 14, 4, DARK, GOLD, 1); Txt(dc, l + 5, tp + 2.5, tw - 8, t, 7, false, TXT);
    }
    Opaque(w);
}
void DrawMap() {
    HW& w = wMap; Begin(w); HDC dc = w.dc;
    double cx = MapCX(), cy = MAP_CY, R = MAP_R;
    Opaque(w);
    // the area map (MM6's picture of the outdoor map: 65536 x 65536 units), north up, the party in the middle
    const Pic* mp = nullptr;
    if (hOutdoor) { std::string n = hMap; size_t d = n.find('.'); if (d != std::string::npos) n = n.substr(0, d); mp = GetPic(n); }
    int pcx = (int)((cx - w.ox) * gS), pcy = (int)((cy - w.oy) * gS), pr = (int)(R * gS);
    double k = mapSpan / std::max(1, pr);
    for (int y = -pr; y <= pr; y++)
        for (int x = -pr; x <= pr; x++) {
            if (x * x + y * y > pr * pr) continue;
            int X = pcx + x, Y = pcy + y;
            if (X < 0 || Y < 0 || X >= w.w || Y >= w.h2) continue;
            uint32_t c = 0x0c0c10;
            if (mp) {
                double wx = hX + x * k, wy = hY - y * k;
                int mx = (int)((wx + 32768) * mp->w / 65536.0), my = (int)((32768 - wy) * mp->h / 65536.0);
                if (mx >= 0 && my >= 0 && mx < mp->w && my < mp->h) { uint32_t s = mp->px[(size_t)my * mp->w + mx]; if (s >> 24) c = s & 0xFFFFFF; }
            }
            w.px[(size_t)Y * w.w + X] = (c ? c : 0x010101) | 0xFF000000u;
        }
    std::vector<uint32_t> keep(w.px, w.px + (size_t)w.w * w.h2);
    XFORM xf = {(float)(gS / K), 0, 0, (float)(gS / K), (float)(-w.ox * gS), (float)(-w.oy * gS)}; SetWorldTransform(dc, &xf);
    double ku = mapSpan / R;
    if (!hOutdoor) IndoorMap(w, dc, cx, cy, R, ku);                          // (8.59: the Enhancer's 60_AutomapLevels)
    for (const Dot& d : hMons) {
        double dx = (d.x - hX) / ku, dy = -(d.y - hY) / ku;
        if (dx * dx + dy * dy > (R - 3) * (R - 3)) continue;
        Circ(dc, cx + dx, cy + dy, 1.6, d.hostile ? RGB(230, 60, 50) : RGB(240, 220, 90));
    }
    double a = hDir * 3.14159265 / 1024.0, ux = cos(a), uy = -sin(a);
    POINT tri[3] = {{(int)((cx + ux * 7) * K), (int)((cy + uy * 7) * K)},
                    {(int)((cx - ux * 4 - uy * 4) * K), (int)((cy - uy * 4 + ux * 4) * K)},
                    {(int)((cx - ux * 4 + uy * 4) * K), (int)((cy - uy * 4 - ux * 4) * K)}};
    HBRUSH br = CreateSolidBrush(RGB(255, 255, 255)); HPEN pen = CreatePen(PS_SOLID, K, RGB(20, 20, 20));
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen); Polygon(dc, tri, 3); SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(br); DeleteObject(pen);
    GoldRing(dc, cx, cy, R, 6);
    for (int q = 0; q < 4; q++) { double qa = q * 1.5707963; Gem(dc, cx + cos(qa) * (R + 1), cy + sin(qa) * (R + 1), 2.6, RGB(220, 200, 120)); }
    // the compass (top right): the party's facing on a small dial, N above
    double kx = gWu - 18, ky = 18;
    Circ(dc, kx, ky, 14, RGB(236, 226, 196)); GoldRing(dc, kx, ky, 14, 3);
    Txt(dc, kx - 4, ky - 13, 8, "N", 6, true, RGB(60, 40, 20), DT_CENTER);
    Line(dc, kx - ux * 9, ky - uy * 9, kx + ux * 10, ky + uy * 10, RGB(60, 40, 30), 1.4);
    Circ(dc, kx + ux * 8, ky + uy * 8, 2.4, RGB(200, 40, 30));
    // zoom +/-
    for (int z = 0; z < 2; z++) {
        double zy = 52 + z * 26;
        Circ(dc, kx, zy, 9, PLATE); GoldRing(dc, kx, zy, 9, 2.2);
        Line(dc, kx - 4.5, zy, kx + 4.5, zy, GOLD_HI, 1.6);
        if (!z) Line(dc, kx, zy - 4.5, kx, zy + 4.5, GOLD_HI, 1.6);
    }
    // the clock (bottom right of the cluster): a dial with the hour and minute hands
    double ccx = gWu - 34, ccy = 136, cr = 28;
    Circ(dc, ccx, ccy, cr, RGB(240, 232, 208)); GoldRing(dc, ccx, ccy, cr, 4);
    for (int hN = 1; hN <= 12; hN++) {
        double ha = hN * 3.14159265 / 6 - 1.5707963;
        Txt(dc, ccx + cos(ha) * (cr - 8) - 5, ccy + sin(ha) * (cr - 8) - 5, 10, std::to_string(hN), 6, false, RGB(70, 50, 30), DT_CENTER);
    }
    {   // 8.59: the day / night window (the Enhancer's 68_ClockDial): a half round with a gold rim between the 12 and the knob,
        //  the sun (05:00 - 21:00, highest at noon) or the moon crossing a sky coloured by the hour
        double wr = cr * 0.42, wy = ccy - 2.5, hr = hHour + hMin / 60.0;
        if (const Art* dial = GeArt("ClockDial.bin")) {                     // (8.62: the Enhancer's painted window, one per 15 minutes)
            double k = cr / 27.0; GdiFlush();
            BlitArt(w, dial, ccx - 10 * k, ccy - 14 * k, dial->w * k, dial->h * k, ((hHour % 24) * 60 + hMin) / 15 % dial->frames);
            goto handsAfterWindow;
        }
        COLORREF sky = hr < 4.5 || hr >= 21.5 ? RGB(18, 24, 60) : hr < 6 ? RGB(200, 120, 90) : hr < 8 ? RGB(150, 190, 230) : hr < 18 ? RGB(110, 170, 235) : hr < 20 ? RGB(230, 140, 80) : RGB(90, 60, 110);
        { POINT pts[26]; for (int q = 0; q <= 24; q++) { double a = 3.14159265 + q * 3.14159265 / 24; pts[q] = {(int)((ccx + cos(a) * wr) * K), (int)((wy + sin(a) * wr) * K)}; } pts[25] = pts[0];
          HBRUSH br = CreateSolidBrush(sky); HPEN pn = CreatePen(PS_SOLID, (int)(1.2 * K), GOLD); HGDIOBJ ob = SelectObject(dc, br), opn = SelectObject(dc, pn);
          Polygon(dc, pts, 25); SelectObject(dc, ob); SelectObject(dc, opn); DeleteObject(br); DeleteObject(pn); }
        bool sun = hr >= 5 && hr < 21; double f = sun ? (hr - 5) / 16 : (hr >= 21 ? (hr - 21) : (hr + 3)) / 8;
        double a = 3.14159265 + f * 3.14159265, bx = ccx + cos(a) * wr * 0.66, by = wy + sin(a) * wr * 0.66;
        if (sun) Circ(dc, bx, by, 2.6, RGB(255, 214, 80), RGB(230, 150, 40), 0.6);
        else { Circ(dc, bx, by, 2.4, RGB(235, 235, 215)); Circ(dc, bx + 1.1, by - 0.6, 2.0, sky); for (int q = 0; q < 4; q++) Circ(dc, ccx - wr * 0.6 + q * wr * 0.4, wy - wr * (0.3 + 0.25 * (q & 1)), 0.45, RGB(240, 240, 255)); }
    }
handsAfterWindow:
    double mA = hMin / 60.0 * 6.2831853 - 1.5707963, hA = ((hHour % 12) + hMin / 60.0) / 12.0 * 6.2831853 - 1.5707963;
    Line(dc, ccx, ccy, ccx + cos(hA) * (cr * 0.45), ccy + sin(hA) * (cr * 0.45), RGB(40, 30, 20), 2.2);
    Line(dc, ccx, ccy, ccx + cos(mA) * (cr * 0.7), ccy + sin(mA) * (cr * 0.7), RGB(40, 30, 20), 1.4);
    Circ(dc, ccx, ccy, 2.4, GOLD, GOLD_DK, 0.8);
    GdiFlush();
    for (size_t q = 0, n = keep.size(); q < n; q++) { uint32_t c = w.px[q] & 0xFFFFFF; if (c != (keep[q] & 0xFFFFFF)) w.px[q] = c ? (c | 0xFF000000u) : keep[q]; else w.px[q] = keep[q]; }
}
void DrawBtn() {
    HW& w = wBtn; Begin(w); HDC dc = w.dc;
    RR(dc, -10, -10, BTN_W - 6, BTN_H - 2, 10, PLATE, GOLD, 2.2);
    RR(dc, -10, -10, BTN_W - 8.5, BTN_H - 4.5, 8, CLR_INVALID, GOLD_DK, 0.8);
    for (double sx : {14.0, BTN_W - 28.0}) Line(dc, sx, 10, sx + 14, 10, GOLD, 1.2);
    double cx = BTN_W / 2 - 3, cy = 10.5;
    Circ(dc, cx, cy, 9, RGB(24, 44, 90)); GoldRing(dc, cx, cy, 9, 2.4);
    POINT tri[3] = {{(int)((cx - 4) * K), (int)((cy - 2) * K)}, {(int)((cx + 4) * K), (int)((cy - 2) * K)}, {(int)(cx * K), (int)((cy + 3) * K)}};
    HBRUSH br = CreateSolidBrush(GOLD_HI); HGDIOBJ ob = SelectObject(dc, br); HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
    Polygon(dc, tri, 3); SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(br);
    Opaque(w);
}

// 7.97: MM6's right-hand panel (its books and round buttons - quests, notes, maps, calendar, spells, rest, quick
//  reference...) as plates under the minimap, each named with MM6's own hint and doing MM6's own action
std::vector<Mm6PanelBtn> panel; int panelHot = -1;
const double PNL_W = 104, PNL_H = 19, PNL_GAP = 4, PNL_T = 182;
double PanelL() { return gWu - PNL_W - 6; }
void DrawPanel() {
    HW& w = wPanel; Begin(w); HDC dc = w.dc;
    for (size_t i = 0; i < panel.size(); i++) {
        double t = PNL_T + i * (PNL_H + PNL_GAP), l = PanelL();
        RR(dc, l, t, l + PNL_W, t + PNL_H, 8, (int)i == panelHot ? RGB(70, 54, 30) : PLATE, GOLD, 1.6);
        RR(dc, l + 1.6, t + 1.6, l + PNL_W - 1.6, t + PNL_H - 1.6, 6, CLR_INVALID, GOLD_DK, 0.6);
        Txt(dc, l + 4, t + 2.2, PNL_W - 8, panel[i].hint, 10.5, true, (int)i == panelHot ? GOLD_HI : TXT, DT_CENTER);
    }
    Opaque(w);
}
// 7.97: MM6's status line (what is under the mouse, its messages) over the portraits
std::string statusText; DWORD statusMsgAt = 0; std::string statusLastMsg;
const double STS_W = 420, STS_T = 392, STS_H = 18;
void DrawStatus() {
    HW& w = wStatus; Begin(w); HDC dc = w.dc;
    if (!statusText.empty()) {
        double l = Margin() + 320 - STS_W / 2;
        RR(dc, l, STS_T, l + STS_W, STS_T + STS_H, 8, RGB(18, 14, 10), GOLD, 1.4);
        Txt(dc, l + 6, STS_T + 2, STS_W - 12, statusText, 10.5, false, TXT, DT_CENTER);
    }
    Opaque(w);
}
std::string ReadStatus() {
    auto rd = [](uint32_t a) { char b[201] = {}; if (!IsBadReadPtr((void*)(uintptr_t)a, 200)) memcpy(b, (const void*)(uintptr_t)a, 200); for (char& c : b) if (c && (unsigned char)c < 32) c = ' '; return std::string(b); };
    std::string msg = rd(0x55BC04), hover = rd(0x55BC04 + 200);
    DWORD now = GetTickCount();
    if (msg != statusLastMsg) { statusLastMsg = msg; statusMsgAt = msg.empty() ? 0 : now; }
    if (!msg.empty() && statusMsgAt && now - statusMsgAt < 2500) return msg;
    return hover;
}

// ---- the layer the frame gets (frame pixels), swapped in under a lock
struct Layer { std::vector<uint32_t> px; int x = 0, y = 0, w = 0, h = 0, ver = 0; };
CRITICAL_SECTION lcs; bool lcsInit = false;
Layer layers[8]; int layerW = 0, layerH = 0;
volatile bool g_shown = false;
volatile int frameW = 0, frameH = 0;                     // the keyed frames' size (from Hud_MaskRow)
void Publish(int idx, const HW& w, int x, int y) {
    Layer L; L.x = x; L.y = y; L.w = w.w; L.h = w.h2; L.px.assign(w.px, w.px + (size_t)w.w * w.h2);
    EnterCriticalSection(&lcs); layers[idx].px.swap(L.px); layers[idx].x = x; layers[idx].y = y; layers[idx].w = L.w; layers[idx].h = L.h; layers[idx].ver++; LeaveCriticalSection(&lcs);
}
volatile LONG pendingAct = 0;                              // a click's action, carried out on the companion thread
volatile LONG pendingArg = 0;
}  // namespace


// ---- 7.24: in-game statistics (the game menu's Experimental page: Off / Compact / Full; [Display] Stats)
// Compact: frames a second and the frame time. Full: also the worst frame, the mode and picture size, what the 3D
// world draws (triangles, sprites, textures), the game's memory, the processor's threads, the map, the party's place
// and facing, the game time and the monsters near. A gold-edged plate under the menu button, every half second.
static volatile LONG stFrames = 0; static volatile LONG stWorstUs = 0; static LARGE_INTEGER stQf, stLast;
void Stat_Frame() {
    LARGE_INTEGER n; QueryPerformanceCounter(&n);
    if (!stQf.QuadPart) QueryPerformanceFrequency(&stQf);
    if (stLast.QuadPart) { LONG us = (LONG)((n.QuadPart - stLast.QuadPart) * 1000000 / stQf.QuadPart); if (us > stWorstUs) InterlockedExchange(&stWorstUs, us); }
    stLast = n; InterlockedIncrement(&stFrames);
}
static int stMode = -1;
int Stats_Mode() { if (stMode < 0) stMode = std::max(0, std::min(2, (int)GetPrivateProfileIntA("Display", "Stats", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()))); return stMode; }
void Stats_Step(int dir) {
    int m = (Stats_Mode() + (dir < 0 ? 2 : 1)) % 3; stMode = m;
    char b[8]; snprintf(b, sizeof b, "%d", m); WritePrivateProfileStringA("Display", "Stats", b, (ExeDirPath() + "MM6_DX9.ini").c_str());
}
namespace {
std::vector<std::string> stLines; DWORD stAt = 0; LONG stF0 = 0; double stFps = 0, stMs = 0, stWorst = 0;
bool StatsUpdate() {
    DWORD now = GetTickCount();
    if (stAt && now - stAt < 500) return false;
    LONG f = stFrames; double dt = stAt ? (now - stAt) / 1000.0 : 0;
    if (dt > 0) { stFps = (f - stF0) / dt; stMs = stFps > 0 ? 1000.0 / stFps : 0; }
    stWorst = InterlockedExchange(&stWorstUs, 0) / 1000.0;
    stAt = now; stF0 = f;
    stLines.clear();
    char b[160];
    snprintf(b, sizeof b, "%.0f FPS   %.1f ms", stFps, stMs); stLines.push_back(b);
    if (Stats_Mode() >= 2) {
        snprintf(b, sizeof b, "worst frame  %.1f ms", stWorst); stLines.push_back(b);
        snprintf(b, sizeof b, "%s  %dx%d", g_cfg.dx9Output == 2 ? "RTX Remix" : "Direct3D 9", (int)frameW, (int)frameH); stLines.push_back(b);
        snprintf(b, sizeof b, "world  %d tris  %d sprites", g_diag.tris, g_diag.sprites); stLines.push_back(b);
        snprintf(b, sizeof b, "textures  %d", g_diag.textures); stLines.push_back(b);
        PROCESS_MEMORY_COUNTERS pm = {}; pm.cb = sizeof pm;
        typedef BOOL(WINAPI * Gpm)(HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD);
        static Gpm gpm = (Gpm)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
        if (gpm && gpm(GetCurrentProcess(), &pm, sizeof pm)) { snprintf(b, sizeof b, "memory  %lu MB", (unsigned long)(pm.WorkingSetSize >> 20)); stLines.push_back(b); }
        SYSTEM_INFO si; GetSystemInfo(&si); snprintf(b, sizeof b, "CPU threads  %lu", (unsigned long)si.dwNumberOfProcessors); stLines.push_back(b);
        if (!hMap.empty()) { snprintf(b, sizeof b, "map  %s", hMap.c_str()); stLines.push_back(b); }
        static const char* dirs[8] = {"E", "NE", "N", "NW", "W", "SW", "S", "SE"};
        snprintf(b, sizeof b, "at  %d, %d  facing %s", hX, hY, dirs[((hDir + 128) / 256) & 7]); stLines.push_back(b);
        snprintf(b, sizeof b, "time  %02d:%02d  day %d  month %d", hHour, hMin, hDay, hMonth); stLines.push_back(b);
        snprintf(b, sizeof b, "monsters near  %d", (int)hMons.size()); stLines.push_back(b);
    }
    return true;
}
void DrawStats() {
    HW& w = wStat; Begin(w); HDC dc = w.dc;
    double lh = 12, hgt = 8 + lh * stLines.size();
    RR(dc, 2, 2, 186, 2 + hgt, 6, RGB(20, 17, 14), GOLD, 1.4);
    double y = 5;
    for (size_t i = 0; i < stLines.size(); i++) { Txt(dc, 9, y, 174, stLines[i], 8.6, i == 0, i == 0 ? GOLD_HI : TXT); y += lh; }
    Opaque(w);
}
}  // namespace

bool Hud_Shown() { return g_shown; }
void Menu_OpenCharFromHud(int hero) {
    Gfx_Command(3, hero, 0, 0, 0, nullptr);
    Pad_TapKey(BC_RAWKEY | GF_Key("InventoryKey", 'I'));
}

// the game view's frame: is this HUD on (also: the enhancer's HUD areas see-through)
// 4.88: the frame's HUD areas are this HUD's whenever it is on and has been drawn once - every keyed game-view frame
// (menus are not masked: they come here only as game views). 4.87 also asked for fresh data and the game's screen 0:
// for a moment after a menu closed, while loading, or when the bridge's data came late, the enhancer's own HUD showed.
// Those moments now keep the last HUD drawn.
static volatile bool g_want = false;
static bool HudInFrame() { return g_want && layerW > 0; }
bool Hud_Active() { return g_want; }
static volatile bool g_winMode = false;
void Hud_WindowMode(bool on) { g_winMode = on; }
// 4.98: a layer for the window overlay (copied when its version changed); false when there is nothing to draw
bool Hud_Layer(int i, std::vector<uint32_t>& px, int& x, int& y, int& w, int& h, int& ver, int& refW, int& refH) {
    if (!lcsInit || i < 0 || i > 7 || !HudInFrame()) return false;
    EnterCriticalSection(&lcs);
    const Layer& L = layers[i];
    bool ok = !L.px.empty() && layerW > 0;
    if (ok) { if (L.ver != ver) { px = L.px; ver = L.ver; } x = L.x; y = L.y; w = L.w; h = L.h; refW = layerW; refH = layerH; }
    LeaveCriticalSection(&lcs);
    return ok;
}
// keyed frames of the enhancer: where its HUD lies, see-through (the world shows); this HUD is laid in after
// 4.89: MM6's original HUD in the frame, told by the frame itself too (the world's see-through box is MM6's 3D view,
// 8,8 - 468,352 of the 4:3 frame): the old HUD is cleared even before the bridge's first data
static int rbX0 = 1 << 30, rbX1 = -1, rbY1 = -1; static volatile bool frameClassic = false;
void Hud_MaskRow(uint32_t* row, int y, int W, int H) {
    if (H < 100) return;
    double s = H / 480.0, wu = W / s, m = std::max(0.0, (wu - 640) / 2);
    if (y == 0) {
        frameW = W; frameH = H;
        if (rbX1 >= 0) {
            double l = rbX0 / s - m, r = rbX1 / s - m, b = rbY1 / s;
            frameClassic = l > 2 && l < 20 && r > 420 && r < 480 && b > 300 && b < 365;
        }
        rbX0 = 1 << 30; rbX1 = -1; rbY1 = -1;
    }
    { int a = -1, b = -1;
      for (int x = 0; x < W; x++) if ((row[x] >> 24) == 0) { a = x; break; }                 // (the world itself: fully see-through)
      if (a >= 0) { for (int x = W - 1; x >= a; x--) if ((row[x] >> 24) == 0) { b = x; break; }
                    rbX0 = std::min(rbX0, a); rbX1 = std::max(rbX1, b); rbY1 = y; } }
    const bool classic = hClassic || frameClassic;
    if (!g_want || (layerW <= 0 && !classic)) return;
    double v = y / s;
    // (4.93: only the solid pixels go - the weather laid over the world there stays: 4.89 - 4.92 cut it away too, lighter
    //  blocks in the rain where the old HUD had been)
    auto cut = [&](double l, double r) { int a = std::max(0, (int)(l * s)), b = std::min(W, (int)(r * s + 1)); for (int x = a; x < b; x++) if ((row[x] >> 24) == 0xFF) row[x] = 0; };
    if (classic) {
        // 4.89: MM6's original HUD (the enhancer's New HUD off): all of it goes - everything but MM6's 3D view (8,8 -
        // 468,352 of the 4:3 frame) is cleared, the world is drawn behind the whole picture, this HUD over it
        if (v < 8 || v >= 352) cut(0, wu);
        else { cut(0, m + 8); cut(m + 468, wu); }
    } else {
        if (v >= BAR_T - 6) cut(m - 4, m + 644);
        if (v < MAP_H + 4) cut(wu - MAP_W - 4, wu);
        if (v < BTN_H + 4) cut(0, BTN_W + 4);
    }
    // this HUD, row y (4.98: not when it is drawn over the window on its own)
    if (!lcsInit || g_winMode) return;
    EnterCriticalSection(&lcs);
    if (layerW == W && layerH == H)
        for (const Layer& L : layers) {
            if (y < L.y || y >= L.y + L.h || L.px.empty()) continue;
            const uint32_t* s2 = &L.px[(size_t)(y - L.y) * L.w];
            for (int x = 0; x < L.w; x++) { int X = L.x + x; if (X < 0 || X >= W) continue; uint32_t c = s2[x]; if (c >> 24) row[X] = c; }
        }
    LeaveCriticalSection(&lcs);
}

// clicks in the game window (its procedure, before GrayFace / the enhancer / MM6): on this HUD they act here and go no
// further - MM6's old interface never gets them
bool Hud_Mouse(HWND h, UINT m, LPARAM l) {
    if (!HudInFrame() || !g_shown || m < WM_LBUTTONDOWN || m > WM_MBUTTONDBLCLK) return false;
    // 5.54: only in the game view. On every other screen (chests, houses, character pages ...) this HUD is not shown,
    // but its places still took the clicks: the bottom band (the chest window's Loot All / Close), the map corner (the
    // chest grid's top right cells) - they never reached the game
    if (Gfx_Screen() > 0) return false;
    RECT c; if (!GetClientRect(h, &c) || c.bottom < 100) return false;
    double s = c.bottom / 480.0, u = (short)LOWORD(l) / s, v = (short)HIWORD(l) / s, wu = c.right / s, m0 = std::max(0.0, (wu - 640) / 2);
    bool down = m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK;
    auto in = [&](double cx, double cy, double r) { return (u - cx) * (u - cx) + (v - cy) * (v - cy) <= r * r; };
    int act = 0, arg = 0;
    if (v >= BAR_T - 6 && u >= m0 - 4 && u <= m0 + 644) {
        for (int i = 0; i < 4; i++) if (in(m0 + 62 + i * 128, HERO_Y, HERO_R + 3) || (u > m0 + 62 + i * 128 + HERO_R && u < m0 + 62 + i * 128 + HERO_R + 80 && v > HERO_Y - 17 && v < HERO_Y + 17)) { act = 1; arg = i; }
    } else if ([&]() { for (size_t i = 0; i < buffs.size() && i < 8; i++) { double sg = gWu; gWu = wu; double x, y; BuffPos((int)i, x, y); gWu = sg; if (in(x, y, 9)) return true; } return false; }()) { act = -1;   // (8.59: a spell medallion - only its name)
    } else if (v < MAP_H + 4 && u >= wu - MAP_W - 4) {
        double kx = wu - 18;
        if (in(kx, 52, 11)) act = 3; else if (in(kx, 78, 11)) act = 4;
        else if (in(wu - 92, MAP_CY, MAP_R + 4)) act = 2;
        else act = -1;                                     // on the cluster: nothing, but not through to MM6
    } else if (v < BTN_H + 4 && u < BTN_W + 4) act = 5;
    else if (u >= wu - PNL_W - 6 && u < wu - 6 && v >= PNL_T && v < PNL_T + panel.size() * (PNL_H + PNL_GAP)) {   // (7.97)
        int k = (int)((v - PNL_T) / (PNL_H + PNL_GAP));
        if (k >= 0 && k < (int)panel.size() && v - PNL_T - k * (PNL_H + PNL_GAP) < PNL_H) { act = 6; arg = k; } else act = -1;
    }
    else if (!GePresent_NoGeFull() && (hClassic || frameClassic) && !(v >= 8 && v < 352 && u >= m0 + 8 && u < m0 + 468)) act = -1;   // (4.89: MM6's hidden old buttons: not clicked)
    else return false;
    if (down && act > 0) { InterlockedExchange(&pendingArg, arg); InterlockedExchange(&pendingAct, act); }
    return true;                                           // (every button message on the HUD stays here)
}

void Hud_Tick() {
    if (!lcsInit) { InitializeCriticalSection(&lcs); lcsInit = true; }
    bool GePresent_RegularFillWanted();
    bool want = g_companion && g_cfg.ownHud && g_cfg.dx9Output != 0 && (GpuWorld_Enabled() || GePresent_RegularFillWanted());   // (7.87: MM6's own world over the window too)
    Gfx_HudWant(want ? 1 : 0);
    g_want = want;
    if (!want) { g_shown = false; return; }
    // a click's action
    if (LONG act = InterlockedExchange(&pendingAct, 0)) {
        int arg = pendingArg;
        if (act == 1) { if (arg == hCur) Menu_OpenCharFromHud(arg); else { Gfx_Command(3, arg, 0, 0, 0, nullptr); hCur = arg; hSeq = -1; } }
        else if (act == 2) Pad_TapKey('M');
        else if (act == 3) mapSpan = std::max(1500.0, mapSpan / 1.4);
        else if (act == 4) mapSpan = std::min(16000.0, mapSpan * 1.4);
        else if (act == 5) Pad_TapKey(BC_RAWKEY | VK_ESCAPE);
        else if (act == 6 && arg >= 0 && arg < (int)panel.size()) {   // (7.97: MM6's own action of that button)
            bool q = Mm6Queue(panel[arg].action, panel[arg].param);
            Diag("Own HUD: \"%s\" - MM6's action %d (%d) %s", panel[arg].hint.c_str(), panel[arg].action, panel[arg].param, q ? "queued" : "not queued (queue full)");
        }
    }
    static DWORD last = 0; DWORD now = GetTickCount();
    if (now - last < 50) return;
    last = now;
    static double lastSpan = 0;
    bool changed = Load() || lastSpan != mapSpan;
    lastSpan = mapSpan;
    g_shown = (!GePresent_NoGe() || GePresent_NoGeFull()) && Gfx_Alive() && hIngame && now - hLastData < 2000 && Gfx_Screen() == 0;
    { static DWORD lastD = 0;                                 // 4.89: why the HUD is (not) drawn, in the render log
      if (now - lastD > 10000) { lastD = now; Diag("Own HUD: %s (bridge %s, in game %d, data %lu ms old, screen %d, frame %dx%d, %s HUD under it)", g_shown ? "drawn" : "not drawn",
          Gfx_Alive() ? "ready" : "not ready", (int)hIngame, hLastData ? (unsigned long)(now - hLastData) : 0ul, Gfx_Screen(), (int)frameW, (int)frameH, hClassic ? "MM6's original" : "the enhancer's New"); } }
    if (!g_shown) return;
    int W = frameW, H = frameH;
    // 4.98: RTX output - the HUD is laid out for the whole window (any shape) and drawn over it on its own
    if (g_winMode) { RECT rc; if (g_hwnd && GetClientRect(g_hwnd, &rc) && rc.right >= 320 && rc.bottom >= 240) { W = rc.right; H = rc.bottom; } }
    if (W < 320 || H < 240) { g_shown = false; return; }
    static int lw = 0, lh = 0; static bool lastPad = false;
    bool geo = W != lw || H != lh, pad = Pad_InUse();
    if (geo) { lw = W; lh = H; for (auto& f : fonts) DeleteObject(f.second); fonts.clear(); }
    {   // 7.24: the statistics plate (layer 3)
        bool on = Stats_Mode() > 0, upd = on && StatsUpdate();
        static bool wasOn = false;
        if (on && (upd || geo)) {
            double s0 = H / 480.0; gS = s0; gWu = W / s0;
            wStat.ox = 0; wStat.oy = 0;   // (7.39: the plate itself from its top - it was pushed down a second time and cut off)
            int hh2 = (int)((14 + 12 * stLines.size()) * s0 + 1);
            if (Surface(wStat, (int)(190 * s0 + 1), hh2)) { DrawStats(); Publish(3, wStat, 0, (int)((BTN_H + 6) * s0)); }
        } else if (!on && wasOn) { EnterCriticalSection(&lcs); layers[3].px.clear(); layers[3].ver++; LeaveCriticalSection(&lcs); }
        wasOn = on;
    }
    {   // 7.97: the panel's buttons (MM6's, as they are now), the hover over them, and the status line
        std::vector<Mm6PanelBtn> pb; Mm6PanelButtons(pb);
        bool pc = pb.size() != panel.size(); for (size_t i = 0; !pc && i < pb.size(); i++) pc = pb[i].hint != panel[i].hint || pb[i].action != panel[i].action;
        if (pc) { panel.swap(pb); changed = true; static int said = 0; if (said++ < 3) { std::string l; for (auto& b : panel) l += (l.empty() ? "" : ", ") + b.hint; Diag("Own HUD: MM6's right-hand panel buttons - %s", l.empty() ? "(none found)" : l.c_str()); } }
        int hot = -1; POINT cp; RECT rc;
        if (g_hwnd && GetCursorPos(&cp) && ScreenToClient(g_hwnd, &cp) && GetClientRect(g_hwnd, &rc) && rc.bottom > 0) {
            double s1 = rc.bottom / 480.0, u = cp.x / s1, v = cp.y / s1, wu1 = rc.right / s1;
            if (u >= wu1 - PNL_W - 6 && u < wu1 - 6 && v >= PNL_T) { int k = (int)((v - PNL_T) / (PNL_H + PNL_GAP)); if (k >= 0 && k < (int)panel.size()) hot = k; }
        }
        if (hot != panelHot) { panelHot = hot; changed = true; }
        std::string st = ReadStatus(); if (st != statusText) { statusText = st; changed = true; }
    }
    {   // 8.59: the spell medallions (layer 7) and the one under the mouse
        bool bc = ReadBuffs();
        int hot = -1; POINT cp; RECT rc;
        if (g_hwnd && GetCursorPos(&cp) && ScreenToClient(g_hwnd, &cp) && GetClientRect(g_hwnd, &rc) && rc.bottom > 0) {
            double s1 = rc.bottom / 480.0, u = cp.x / s1, v = cp.y / s1; double sgW = gWu; gWu = rc.right / s1;
            for (size_t i = 0; i < buffs.size() && i < 8; i++) { double x, y; BuffPos((int)i, x, y); if ((u - x) * (u - x) + (v - y) * (v - y) < 81) hot = (int)i; }
            gWu = sgW;
        }
        if (hot != buffHot) { buffHot = hot; bc = true; }
        if (bc || geo) {
            double s0 = H / 480.0; gS = s0; gWu = W / s0;
            if (buffs.empty()) { EnterCriticalSection(&lcs); layers[7].px.clear(); layers[7].ver++; LeaveCriticalSection(&lcs); }
            else { wBuff.ox = gWu - MAP_W - 190; wBuff.oy = 0;
                   if (Surface(wBuff, (int)((MAP_W + 190) * s0 + 1), (int)((MAP_H + 34) * s0 + 1))) { DrawBuffs(); Publish(7, wBuff, (int)(wBuff.ox * s0), (int)(wBuff.oy * s0)); } }
        }
    }
    if (!changed && !geo && pad == lastPad) return;
    lastPad = pad;
    double s = H / 480.0, wu = W / s, m = std::max(0.0, (wu - 640) / 2);
    gS = s; gWu = wu;
    wBar.ox = m - 4; wBar.oy = BAR_T - 6;
    if (Surface(wBar, (int)(648 * s + 1), (int)((BAR_B - BAR_T + 6) * s + 1))) { DrawBar(); Publish(0, wBar, (int)((m - 4) * s), (int)((BAR_T - 6) * s)); }
    wMap.ox = wu - MAP_W - 4; wMap.oy = 0;
    if (Surface(wMap, (int)((MAP_W + 4) * s + 1), (int)((MAP_H + 4) * s + 1))) { DrawMap(); Publish(1, wMap, W - wMap.w, 0); }
    wBtn.ox = 0; wBtn.oy = 0;
    if (Surface(wBtn, (int)((BTN_W + 4) * s + 1), (int)((BTN_H + 4) * s + 1))) { DrawBtn(); Publish(2, wBtn, 0, 0); }
    wPanel.ox = wu - PNL_W - 8; wPanel.oy = PNL_T - 2;
    if (!panel.empty() && Surface(wPanel, (int)((PNL_W + 6) * s + 1), (int)((panel.size() * (PNL_H + PNL_GAP) + 4) * s + 1))) { DrawPanel(); Publish(4, wPanel, (int)((wu - PNL_W - 8) * s), (int)((PNL_T - 2) * s)); }
    else if (panel.empty()) { EnterCriticalSection(&lcs); layers[4].px.clear(); layers[4].ver++; LeaveCriticalSection(&lcs); }
    wStatus.ox = m + 320 - STS_W / 2 - 2; wStatus.oy = STS_T - 2;
    if (Surface(wStatus, (int)((STS_W + 4) * s + 1), (int)((STS_H + 4) * s + 1))) { DrawStatus(); Publish(5, wStatus, (int)((m + 320 - STS_W / 2 - 2) * s), (int)((STS_T - 2) * s)); }
    EnterCriticalSection(&lcs); layerW = W; layerH = H; LeaveCriticalSection(&lcs);
}
// 8.28: the crosshair (layer 6) - while the mouse / the controller looks around (the cursor hidden, kept on the middle),
//  a small cross in the middle of the window, as in Morrowind: thin pale lines with a gap, a dark edge round them
static HW wCross;
void Hud_Crosshair(bool on) {
    static int was = -1, lw = 0, lh = 0;
    if (!lcsInit) return;
    RECT rc; int W = 0, H = 0; if (g_hwnd && GetClientRect(g_hwnd, &rc)) { W = rc.right; H = rc.bottom; }
    if (!on || W < 320 || H < 240) { if (was != 0) { was = 0; EnterCriticalSection(&lcs); layers[6].px.clear(); layers[6].ver++; LeaveCriticalSection(&lcs); } return; }
    if (was == 1 && lw == W && lh == H) return;
    was = 1; lw = W; lh = H;
    double s0 = H / 480.0; gS = s0;
    const double R = 9;                                    // (units: 480 high)
    wCross.ox = 0; wCross.oy = 0;
    if (!Surface(wCross, (int)(2 * R * s0 + 3), (int)(2 * R * s0 + 3))) return;
    Begin(wCross); HDC dc = wCross.dc;
    double c = R + 0.5, g = 2.2, e = R - 0.5;
    for (int pass = 0; pass < 2; pass++) {                 // (a dark edge, then the pale cross over it)
        COLORREF col = pass == 0 ? RGB(14, 12, 10) : RGB(236, 228, 206); double bw = pass == 0 ? 2.6 : 1.1;
        Line(dc, c - e, c, c - g, c, col, bw); Line(dc, c + g, c, c + e, c, col, bw);
        Line(dc, c, c - e, c, c - g, col, bw); Line(dc, c, c + g, c, c + e, col, bw);
    }
    Opaque(wCross);
    Publish(6, wCross, (W - wCross.w) / 2, (H - wCross.h2) / 2);
}

// (8.60, gpuworld.cpp) the map's file name as the bridge gives it (lower case)
std::string Hud_MapName() { std::string n = hMap; for (char& c : n) c = (char)tolower((unsigned char)c); return n; }
