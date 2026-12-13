// 7.94: MM6's screens redrawn for any screen shape - the game menu (Escape: MM6's screen 1); 7.96: Load and Save
// (screens 12 and 11).
//
// MM6's screens are fixed 640x480 pictures with their buttons where MM6's code has them, so a wider picture alone
// cannot work. Each redrawn screen is drawn here at the window's own size and shape - new artwork in the style of
// MM6's interface (veined grey marble, gold-framed plates, gold lettering), made in code, nothing taken from the game -
// and each of its buttons is tied to MM6's own button: the mouse over a new button is handed to MM6 as the middle of
// the old one, so MM6 does exactly what it always did (and highlights, sounds, keyboard keys and the controller keep
// working). Anywhere else the mouse is handed to MM6 on a spot of the old screen with no button.
// [Display] WideMenus = 0: MM6's own screens (at 4:3, 7.91).
#include "common.h"
#include <wincodec.h>
#include "geart.h"
#include <vector>
#include <cmath>
#include <algorithm>
#include <string>
#include <map>

bool SaveDel_Asking(std::string& name); void SaveDel_Answer(bool del);   // (8.34, companion.cpp)
namespace {
int Ini(const char* k, int d) { return GetPrivateProfileIntA("Display", k, d, (ExeDirPath() + "MM6_DX9.ini").c_str()); }
int RdI4(uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; }

// ---- MM6's game menu (screen 1): its buttons in the 640x480 picture (measured), and the labels
struct Btn { const char* label; int mx, my; RECT r; };      // r: the new button in the window
Btn gm[6] = {{"Resume Game", 127, 180, {}}, {"Controls", 349, 180, {}}, {"New Game", 127, 232, {}},
             {"Load Game", 349, 232, {}}, {"Save Game", 127, 286, {}}, {"Quit", 349, 286, {}}};
const int NEUTRAL_X = 320, NEUTRAL_Y = 60;
RECT gmSet = {};                                            // (8.53: Settings - MM6 DX9's own, opens its settings screen)                  // the old screen's title: no button there

volatile LONG hoverX = -1, hoverY = -1;
int lastW = 0, lastH = 0, lastHover = -2;
std::vector<uint32_t> px;                                   // the drawn screen (BGRA, top-down)
std::vector<uint32_t> bg; int bgW = 0, bgH = 0;             // the marble wall, kept per size

// ---- marble (made in code)
float Hash(int x, int y, int s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xFFFFFF) / 16777215.0f; }
float Noise(float x, float y, int s) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y); float fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = Hash(x0, y0, s), b = Hash(x0 + 1, y0, s), c = Hash(x0, y0 + 1, s), d = Hash(x0 + 1, y0 + 1, s);
    return a * (1 - fx) * (1 - fy) + b * fx * (1 - fy) + c * (1 - fx) * fy + d * fx * fy;
}
float Fbm(float x, float y, int s) { float t = 0, amp = 1, tot = 0, sc = 1.0f / 128; for (int i = 0; i < 5; i++) { t += amp * Noise(x * sc, y * sc, s + i); tot += amp; amp *= 0.5f; sc *= 2; } return t / tot; }
float Marble(float x, float y, int s) {
    float t = Fbm(x, y, s);
    float v = sinf(x * 0.012f + y * 0.021f + t * 14.0f), v2 = sinf(x * 0.03f - y * 0.008f + Fbm(x + 999, y, s + 50) * 20.0f);
    float vein = 1 - powf(fabsf(v), 0.22f), vein2 = 1 - powf(fabsf(v2), 0.12f);
    return (0.86f + 0.18f * t) * (1 - 0.38f * vein) * (1 - 0.18f * vein2);
}
// the marble wall at the window's size: worked out at a quarter of it, then smoothed up (a second at most, once per size)
void MakeBg(int W, int H) {
    if (bgW == W && bgH == H && !bg.empty()) return;
    int w4 = std::max(8, W / 3), h4 = std::max(8, H / 3);
    float k = 480.0f / h4;                                  // (pattern in 480-row units: the same look at any size)
    std::vector<float> m((size_t)w4 * h4);
    for (int y = 0; y < h4; y++) for (int x = 0; x < w4; x++) m[(size_t)y * w4 + x] = Marble(x * k * 2.2f, y * k * 2.2f, 1);
    bg.resize((size_t)W * H);
    for (int y = 0; y < H; y++) {
        float fy = (y + 0.5f) * h4 / H - 0.5f; int y0 = std::max(0, std::min(h4 - 2, (int)floorf(fy))); float ty = std::max(0.0f, std::min(1.0f, fy - y0));
        for (int x = 0; x < W; x++) {
            float fx = (x + 0.5f) * w4 / W - 0.5f; int x0 = std::max(0, std::min(w4 - 2, (int)floorf(fx))); float tx = std::max(0.0f, std::min(1.0f, fx - x0));
            const float* r0 = &m[(size_t)y0 * w4 + x0]; const float* r1 = r0 + w4;
            float v = (r0[0] * (1 - tx) + r0[1] * tx) * (1 - ty) + (r1[0] * (1 - tx) + r1[1] * tx) * ty;
            // (a soft darkening towards the window's edges)
            float ex = (x + 0.5f) / W - 0.5f, ey = (y + 0.5f) / H - 0.5f, vig = 1.0f - 0.55f * (ex * ex + ey * ey);
            float r = 200 * v * vig, g = 197 * v * vig, b = 190 * v * vig;
            bg[(size_t)y * W + x] = 0xFF000000u | (uint32_t)std::min(255.0f, r) << 16 | (uint32_t)std::min(255.0f, g) << 8 | (uint32_t)std::min(255.0f, b);
        }
    }
    bgW = W; bgH = H;
}

// ---- GDI on the screen's pixels
HDC dc = 0; HBITMAP bmp = 0; uint32_t* bits = nullptr; int bmW = 0, bmH = 0;
bool Surface(int W, int H) {
    if (bmp && bmW == W && bmH == H) return true;
    if (bmp) DeleteObject(bmp);
    if (!dc) { dc = CreateCompatibleDC(NULL); SetBkMode(dc, TRANSPARENT); }
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    if (!bmp) { bits = nullptr; bmW = bmH = 0; return false; }
    SelectObject(dc, bmp); bmW = W; bmH = H; return true;
}
std::string fontFace;
HFONT MakeFont(const char* face, int h, bool bold, bool italic = false) {
    return CreateFontA(-h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, italic, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, face);
}
int CALLBACK FontEnum(const LOGFONTA*, const TEXTMETRICA*, DWORD, LPARAM l) { *(bool*)l = true; return 0; }
bool HasFont(const char* face) { bool f = false; LOGFONTA lf = {}; lf.lfCharSet = DEFAULT_CHARSET; strncpy(lf.lfFaceName, face, LF_FACESIZE - 1); HDC s = GetDC(NULL); EnumFontFamiliesExA(s, &lf, (FONTENUMPROCA)FontEnum, (LPARAM)&f, 0); ReleaseDC(NULL, s); return f; }
const char* LabelFace() {                                   // (MM6's buttons have black-letter lettering: the nearest font there is)
    static std::string f;
    if (f.empty()) { const char* c[] = {"Old English Text MT", "Blackadder ITC", "Monotype Corsiva", "Georgia"}; for (const char* n : c) if (HasFont(n)) { f = n; break; } if (f.empty()) f = "Georgia"; }
    return f.c_str();
}
void Fill(int l, int t, int r, int b, COLORREF c) { HBRUSH br = CreateSolidBrush(c); RECT rc = {l, t, r, b}; FillRect(dc, &rc, br); DeleteObject(br); }
void Frame(int l, int t, int r, int b, COLORREF c, int w) { for (int i = 0; i < w; i++) { HBRUSH br = CreateSolidBrush(c); RECT rc = {l + i, t + i, r - i, b - i}; FrameRect(dc, &rc, br); DeleteObject(br); } }
// a gold frame: dark line, gold, light gold, gold, dark line
void GoldFrame(int l, int t, int r, int b, int u) {
    int w = std::max(1, u);
    Frame(l, t, r, b, RGB(70, 48, 16), w);
    Frame(l + w, t + w, r - w, b - w, RGB(196, 150, 60), w);
    Frame(l + 2 * w, t + 2 * w, r - 2 * w, b - 2 * w, RGB(255, 228, 140), std::max(1, w / 2));
    Frame(l + 2 * w + std::max(1, w / 2), t + 2 * w + std::max(1, w / 2), r - 2 * w - std::max(1, w / 2), b - 2 * w - std::max(1, w / 2), RGB(160, 112, 40), w);
    Frame(l + 3 * w + std::max(1, w / 2), t + 3 * w + std::max(1, w / 2), r - 3 * w - std::max(1, w / 2), b - 3 * w - std::max(1, w / 2), RGB(40, 30, 14), std::max(1, w / 2));
}
// a plate: the marble behind it lightened or darkened, inside a gold frame
void Plate(int l, int t, int r, int b, float shade, int u) {
    GdiFlush();
    for (int y = std::max(0, t); y < std::min(bmH, b); y++) for (int x = std::max(0, l); x < std::min(bmW, r); x++) {
        uint32_t c = bits[(size_t)y * bmW + x];
        int R = (int)(((c >> 16) & 255) * shade), G = (int)(((c >> 8) & 255) * shade), B = (int)((c & 255) * shade);
        bits[(size_t)y * bmW + x] = (uint32_t)std::min(255, R) << 16 | (uint32_t)std::min(255, G) << 8 | (uint32_t)std::min(255, B);
    }
    GoldFrame(l, t, r, b, u);
}
// gold lettering: a dark edge, a deep gold body, a light top
void GoldText(const std::string& s, RECT r, HFONT f, bool hot, int u) {
    SelectObject(dc, f);
    UINT fl = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    SetTextColor(dc, RGB(20, 12, 4));
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { RECT q = r; OffsetRect(&q, dx * std::max(1, u / 2) + u / 2, dy * std::max(1, u / 2) + u / 2); DrawTextA(dc, s.c_str(), -1, &q, fl); }
    SetTextColor(dc, hot ? RGB(220, 70, 40) : RGB(176, 124, 34)); DrawTextA(dc, s.c_str(), -1, &r, fl);
    RECT q = r; OffsetRect(&q, 0, -std::max(1, u / 3));
    SetTextColor(dc, hot ? RGB(255, 140, 90) : RGB(255, 222, 120)); DrawTextA(dc, s.c_str(), -1, &q, fl);
}


// ---- from companion.cpp: MM6's action queue and its live buttons
}
bool Mm6Queue(int action, int param); bool Mm6ButtonByAction(int action, int param, RECT& r); int Mm6CountButtons(int action); bool Mm6FreeSpot(int& x, int& y); int Mm6RightButtons(std::vector<RECT>& out);
namespace {
// =============================== 8.66: MM6's title screen and its new game screen drawn anew at the window's size
// Any resolution and any shape: the picture is made for the window - not MM6's 640x480 screen enlarged with something
// beside it. Behind: the Enhancer's 16:9 painting of the screen when it was imported (MM6_DX9_Assets\Menus), as tall
// as the window, its painted sides reaching the window's edge (drawn out smoothly past 16:9, cut past 4:3 narrower);
// without it MM6's own screen in the middle and its edges carried on outwards. The buttons are new, drawn at the
// window's resolution (sharp at any size) over the painted ones, each handing the click to MM6's own button.
// Title: MainMenuCode 0. The new game screen is told by its picture (the painting's file ends with MM6's 640x480
// screen it was painted from; a few hundred points are compared with MM6's screen).
extern "C" const char g_marker[];   // (9.47: MM6 DX9's revision, main.cpp)
namespace ttl {
struct Art { std::vector<uint32_t> px; std::vector<uint16_t> ref; bool ok = false, tried = false; };
Art art[2];
const char* names[2] = {"Title16x9.bin", "Segue16x9.bin"};
bool Load(int i) {
    Art& A = art[i]; if (A.tried) return A.ok; A.tried = true;
    std::string a = ExeDirPath() + "MM6_DX9_Assets\\Menus\\" + names[i], b = GeData(std::string("MM6GraphicsEnhancer-") + names[i]);
    FILE* f = fopen(a.c_str(), "rb"); if (!f) f = fopen(b.c_str(), "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> d; if (n > 0 && n < (32 << 20)) { d.resize(n); if (fread(d.data(), 1, n, f) != (size_t)n) d.clear(); } fclose(f);
    const size_t PX = 1920u * 1080u * 4u, REF = 640u * 480u * 2u;
    if (d.size() < 16 + PX + REF || memcmp(d.data(), "MM6TTL", 6) || *(uint32_t*)&d[8] != 1920 || *(uint32_t*)&d[12] != 1080) return false;
    size_t off = d.size() - REF - PX; if (off < 16) return false;
    A.px.resize(1920u * 1080u); for (size_t k = 0; k < A.px.size(); k++) { const uint8_t* q = &d[off + k * 4]; A.px[k] = 0xFF000000u | (uint32_t)q[2] << 16 | (uint32_t)q[1] << 8 | q[0]; }
    A.ref.resize(640 * 480); memcpy(A.ref.data(), &d[d.size() - REF], REF);
    A.ok = true; Diag("Title screens: the Enhancer's painting %s", names[i]); return true;
}
// MM6's 640x480 screen as it is shown (8.69: the buffer the frame is read from, 0x9B108C / pitch 0x971074 - 0x971068's
//  could still hold the title screen while the new game screen was up)
const uint16_t* Mm6Screen(int& pitch) {
    if (IsBadReadPtr((void*)(uintptr_t)0x9B108C, 4) || IsBadReadPtr((void*)(uintptr_t)0x971074, 4)) return nullptr;
    uint32_t buf = *(volatile uint32_t*)0x9B108C; int pt = *(volatile int32_t*)0x971074;
    if (!buf || pt < 640 || pt > 4096 || IsBadReadPtr((void*)(uintptr_t)buf, (size_t)pt * 2 * 480)) return nullptr;
    pitch = pt; return (const uint16_t*)(uintptr_t)buf;
}
// -1 none, 0 title, 1 new game screen (checked 5 times a second)
int Kind() {
    static DWORD at = 0; static int was = -1;
    DWORD now = GetTickCount(); if (now - at < 200) return was; at = now;
    int mmc = RdI4(0x5F811C), raw = RdI4(0x4BCDD8);
    int k = -1;
    if (mmc != -1 && mmc != INT32_MIN && raw != 11 && raw != 12 && raw != 21 && raw != 2 && raw != 104) {
        if (mmc == 0) k = 0;
        else if (Load(1)) { int mp; if (const uint16_t* scr = Mm6Screen(mp)) { int good = 0, tot = 0;
            for (int y = 4; y < 480; y += 8) for (int x = 4; x < 640; x += 8) {
                if (!(y < 90 || x < 80 || x > 560)) continue;       // (8.69: only the frame round it - the logo banner and the marble: the middle scrolls MM6's story)
                if (y >= 428 && ((x >= 70 && x <= 294) || (x >= 347 && x <= 569))) continue;   // (and not the buttons' words)
                uint16_t a = scr[(size_t)y * mp + x], b = art[1].ref[(size_t)y * 640 + x]; tot++;
                if (abs((a >> 11) - (b >> 11)) <= 2 && abs(((a >> 5) & 63) - ((b >> 5) & 63)) <= 4 && abs((a & 31) - (b & 31)) <= 2) good++; }
            if (good * 100 >= tot * 70) k = 1; } }
    }
    if (k != was) Diag("Title screens: %s", k == 0 ? "MM6's title screen - drawn for the window" : k == 1 ? "MM6's new game screen - drawn for the window" : "left");
    was = k; return k;
}
}
// 9.48: MM6's loading screen (its progress object 0x52D0A8: +0x0C 1 = the full loading picture, +0x34 that picture's
//  pixels while it is up - cleared when loading ends, +0x0A the steps in all, +0x0B the steps done; MM6.exe 0x438C30 /
//  0x438D20 / 0x438D40). The picture itself: 16-bit, +0x24 / +0x26 its width and height.
bool LoadingUp(int& cur, int& max) {
    static int on = -1; if (on < 0) on = Ini("WideMenus", 1) && Ini("NewLoadScreen", 1) ? 1 : 0;
    if (!on || IsBadReadPtr((void*)(uintptr_t)0x52D0A8, 0x40)) return false;
    const volatile uint8_t* o = (const volatile uint8_t*)(uintptr_t)0x52D0A8;
    if (*(const volatile int32_t*)(o + 0x0C) != 1 || !*(const volatile uint32_t*)(o + 0x34)) return false;
    max = o[0x0A]; cur = o[0x0B]; if (max <= 0) max = 20; cur = std::max(0, std::min(max, cur));
    return true;
}
const uint16_t* LoadingPic(int& w, int& h) {
    const volatile uint8_t* o = (const volatile uint8_t*)(uintptr_t)0x52D0A8;
    w = *(const volatile int16_t*)(o + 0x24); h = *(const volatile int16_t*)(o + 0x26);
    uint32_t px = *(const volatile uint32_t*)(o + 0x34);
    if (w != 640 || h != 480 || !px || IsBadReadPtr((void*)(uintptr_t)px, 640u * 480u * 2u)) return nullptr;
    return (const uint16_t*)(uintptr_t)px;
}
// 9.52: a credits page of MM6 DX9's own, opened by the ART CREDITS button at the top right of the title screen when
//  a title picture of MM6 DX9's is in use: it names who made that picture (Title.txt beside it, its lines as they
//  are) and MM6 Enhanced's build. A click, Enter, Space or Esc closes it.
bool LoadOwnTitle();
DWORD crStart = 0;
bool crOpen = false;
bool CreditsPage() {
    if (!crOpen) return false;
    if (RdI4(0x5F811C) != 0 || !LoadOwnTitle()) { crOpen = false; return false; }      // (only over the title screen)
    if (GetTickCount() - crStart > 400 && ((GetAsyncKeyState(VK_RETURN) & 0x8000) || (GetAsyncKeyState(VK_SPACE) & 0x8000) || (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) { crOpen = false; return false; }
    return true;
}
int Screen() { { int c, m; if (LoadingUp(c, m)) return 902; } if (CreditsPage()) return 903; int s = RdI4(0x4BCDD8); static int on = -1; if (on < 0) on = Ini("WideMenus", 1) && Ini("WideTitle", 1) ? 1 : 0; if (on) { int t = ttl::Kind(); if (t >= 0) return 900 + t; } return s; }

// =============================== the game menu (screen 1)
void LayoutGM(int W, int H) {
    double u = H / 480.0;
    int bw = (int)(std::min(W * 0.36, 300 * u)), bh = (int)(46 * u), gap = (int)(16 * u);
    int cx = W / 2, y0 = (int)(H * 0.40);
    for (int i = 0; i < 6; i++) {
        int col = i % 2, row = i / 2;
        int l = col == 0 ? cx - gap / 2 - bw : cx + gap / 2, t = y0 + row * (bh + (int)(18 * u));
        gm[i].r = RECT{l, t, l + bw, t + bh};
    }
    { int t = y0 + 3 * (bh + (int)(18 * u)); gmSet = RECT{cx - bw / 2, t, cx + bw / 2, t + bh}; }
}
int HoverGM() { POINT p = {hoverX, hoverY}; for (int i = 0; i < 6; i++) if (PtInRect(&gm[i].r, p)) return i; if (PtInRect(&gmSet, p)) return 6; return -1; }
void TitlePlate(int W, double u, int uu, const char* big, const char* small, int top, int bottom) {
    int tw = (int)std::min(W * 0.86, 760 * u), tl = W / 2 - tw / 2;
    Plate(tl, top, tl + tw, bottom, 1.08f, uu);
    int bigH = small ? (int)((bottom - top) * 0.48) : (int)((bottom - top) * 0.62);
    HFONT ft = MakeFont("Georgia", bigH, true);
    { RECT r = {tl, top + (int)(4 * u), tl + tw, small ? top + (int)((bottom - top) * 0.64) : bottom}; GoldText(big, r, ft, false, uu); }
    DeleteObject(ft);
    if (small) {
        HFONT fs = MakeFont("Georgia", (int)((bottom - top) * 0.17), true);
        RECT r = {tl, top + (int)((bottom - top) * 0.62), tl + tw, bottom - (int)(6 * u)}; SetTextCharacterExtra(dc, (int)(6 * u)); GoldText(small, r, fs, false, uu); SetTextCharacterExtra(dc, 0);
        DeleteObject(fs);
    }
}
void DrawGM(int W, int H) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    TitlePlate(W, u, uu, "Might and Magic VI", "THE MANDATE OF HEAVEN", (int)(26 * u), (int)(150 * u));
    int hot = HoverGM();
    HFONT fb = MakeFont(LabelFace(), (int)(34 * u), true);
    for (int i = 0; i < 6; i++) { const RECT& r = gm[i].r; Plate(r.left, r.top, r.right, r.bottom, i == hot ? 1.12f : 0.94f, uu); GoldText(gm[i].label, r, fb, i == hot, uu); }
    { const RECT& r = gmSet; Plate(r.left, r.top, r.right, r.bottom, hot == 6 ? 1.12f : 0.94f, uu); GoldText("Settings", r, fb, hot == 6, uu); }
    DeleteObject(fb);
}

// =============================== 8.66: the title screen and the new game screen, drawn for the window (see ttl above)
struct TtlBtn { RECT src; RECT r; const char* label; bool oval; };      // src: MM6's button (640x480), r: the new one
std::vector<TtlBtn> ttlB; std::vector<uint32_t> ttlBg; int ttlW = 0, ttlH = 0, ttlKind = -1; uint64_t ttlSrcKey = 0;
double ttlCoreL = 0, ttlOy = 0, ttlSc = 1, ttlK640 = 1, ttlSrcCoreL = 0;   // window x of the 4:3 core's left; top; scale; source px per 640 px; core's left in the source
int HoverTT() { POINT p = {hoverX, hoverY}; for (size_t i = 0; i < ttlB.size(); i++) if (PtInRect(&ttlB[i].r, p)) return (int)i; return -1; }
static uint32_t Lerp4(uint32_t a, uint32_t b, uint32_t c, uint32_t d, float fx, float fy) {
    uint32_t o = 0xFF000000u;
    for (int sh = 0; sh < 24; sh += 8) {
        float v = ((a >> sh) & 255) * (1 - fx) * (1 - fy) + ((b >> sh) & 255) * fx * (1 - fy) + ((c >> sh) & 255) * (1 - fx) * fy + ((d >> sh) & 255) * fx * fy;
        o |= (uint32_t)std::min(255, (int)(v + 0.5f)) << sh;
    }
    return o;
}
// the background for the window: src (sw x sh) with its 4:3 core [cl, cr) - as tall as the window, the core in the middle
static void TtlBackdrop(int W, int H, const uint32_t* src, int sw, int sh, double cL, double cR) {
        const int LW = 80, LH = 60; std::vector<float> sm(LW * LH * 3), t2(sm.size());
        for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) { float r = 0, g = 0, b = 0; int n = 0;
            for (int j = y * sh / LH; j < (y + 1) * sh / LH; j++) for (int i = x * sw / LW; i < (x + 1) * sw / LW; i++) { uint32_t c = src[(size_t)j * sw + i]; r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; n++; }
            float* o = &sm[(y * LW + x) * 3]; if (n) { o[0] = r / n; o[1] = g / n; o[2] = b / n; } }
        for (int pass = 0; pass < 4; pass++) { for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) for (int c = 0; c < 3; c++) { float a = 0; int n = 0;
                for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) { int X2 = std::max(0, std::min(LW - 1, x + dx)), Y2 = std::max(0, std::min(LH - 1, y + dy)); a += sm[(Y2 * LW + X2) * 3 + c]; n++; }
                t2[(y * LW + x) * 3 + c] = a / n; } sm.swap(t2); }
        double bs = std::max((double)W / LW, (double)H / LH), bx = (W - LW * bs) / 2, by = (H - LH * bs) / 2;
        for (int Y = 0; Y < H; Y++) { double fy = (Y + 0.5 - by) / bs - 0.5; int y0 = std::max(0, std::min(LH - 1, (int)floor(fy))), y1 = std::min(LH - 1, y0 + 1); double ay = std::max(0.0, std::min(1.0, fy - floor(fy)));
            for (int X = 0; X < W; X++) { if (X + 0.5 >= cL && X + 0.5 < cR) continue;
                double fx = (X + 0.5 - bx) / bs - 0.5; int x0 = std::max(0, std::min(LW - 1, (int)floor(fx))), x1 = std::min(LW - 1, x0 + 1); double ax = std::max(0.0, std::min(1.0, fx - floor(fx)));
                double edge = X + 0.5 < cL ? cL - (X + 0.5) : (X + 0.5) - cR;         // (distance from the picture)
                double k = 0.42 * (0.55 + 0.45 * std::min(1.0, edge / (H * 0.08)));       // (darker right at the picture: its shadow)
                uint32_t o = 0xFF000000u;
                for (int c = 0; c < 3; c++) { double v = sm[(y0 * LW + x0) * 3 + c] * (1 - ax) * (1 - ay) + sm[(y0 * LW + x1) * 3 + c] * ax * (1 - ay) + sm[(y1 * LW + x0) * 3 + c] * (1 - ax) * ay + sm[(y1 * LW + x1) * 3 + c] * ax * ay;
                    o |= (uint32_t)std::min(255.0, v * k) << (16 - 8 * c); }
                ttlBg[(size_t)Y * W + X] = o; } }
    }

// 9.49: the player's own title picture - MM6_DX9_Title.png (or .jpg / .bmp) in the game's folder, or
//  MM6_DX9_Assets\Menus\Title.png - used instead of MM6's title screen behind the new buttons. Read with Windows'
//  own image decoder (WIC), any size; shown whole, filling the window's height.
struct OwnTitle { std::vector<uint32_t> px; int w = 0, h = 0; bool tried = false; std::string from; };
OwnTitle ownTtl;
// a small PNG reader (8-bit RGB / RGBA, not interlaced) on zlib - the picture carried in ddraw.dll is such a PNG
#include <zlib.h>
static bool DecodePng(const uint8_t* d, size_t n, std::vector<uint32_t>& out, int& W, int& H) {
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (n < 33 || memcmp(d, sig, 8)) return false;
    auto be = [](const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; };
    size_t o = 8; int w = 0, h = 0, ct = -1, bd = 0, il = 0; std::vector<uint8_t> z;
    while (o + 12 <= n) {
        uint32_t len = be(d + o); const uint8_t* t = d + o + 4; if (o + 12 + len > n) return false;
        if (!memcmp(t, "IHDR", 4) && len >= 13) { w = (int)be(t + 4); h = (int)be(t + 8); bd = t[12]; ct = t[13]; il = t[16]; }
        else if (!memcmp(t, "IDAT", 4)) z.insert(z.end(), t + 4, t + 4 + len);
        else if (!memcmp(t, "IEND", 4)) break;
        o += 12 + len;
    }
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || bd != 8 || il || (ct != 2 && ct != 6)) return false;
    int bpp = ct == 6 ? 4 : 3; size_t stride = (size_t)w * bpp;
    std::vector<uint8_t> raw((stride + 1) * h); uLongf rl = (uLongf)raw.size();
    if (uncompress(raw.data(), &rl, z.data(), (uLong)z.size()) != Z_OK || rl != raw.size()) return false;
    std::vector<uint8_t> prev(stride, 0), cur(stride); out.resize((size_t)w * h);
    for (int y = 0; y < h; y++) {
        const uint8_t* r = &raw[(size_t)y * (stride + 1)]; int f = r[0]; r++;
        for (size_t i = 0; i < stride; i++) {
            int a = i >= (size_t)bpp ? cur[i - bpp] : 0, b = prev[i], c = i >= (size_t)bpp ? prev[i - bpp] : 0, v = r[i];
            if (f == 1) v += a; else if (f == 2) v += b; else if (f == 3) v += (a + b) / 2;
            else if (f == 4) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); v += (pa <= pb && pa <= pc) ? a : pb <= pc ? b : c; }
            cur[i] = (uint8_t)v;
        }
        for (int x = 0; x < w; x++) { const uint8_t* q = &cur[(size_t)x * bpp]; out[(size_t)y * w + x] = 0xFF000000u | (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2]; }
        prev.swap(cur);
    }
    W = w; H = h; return true;
}
static bool ResData(int id, const uint8_t*& p, size_t& n) {
    HMODULE m = NULL; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&ResData, &m);
    HRSRC r = m ? FindResourceA(m, MAKEINTRESOURCEA(id), MAKEINTRESOURCEA(10)) : NULL; HGLOBAL g = r ? LoadResource(m, r) : NULL;
    if (!g) return false; p = (const uint8_t*)LockResource(g); n = SizeofResource(m, r); return p && n;
}
std::string ownTtlText;
bool LoadOwnTitle() {
    if (ownTtl.tried) return !ownTtl.px.empty(); ownTtl.tried = true;
    static int on = -1; if (on < 0) on = Ini("OwnTitlePicture", 1); if (!on) { Diag("Title screen: MM6's own (OwnTitlePicture = 0)"); return false; }
    // 9.54: a picture of the player's own as MM6_DX9_MyTitle.* (the old MM6_DX9_Title.png copies are the 640x480 one
    //  the picture in ddraw.dll replaces - no longer looked for)
    const char* names[] = {"MM6_DX9_MyTitle.png", "MM6_DX9_MyTitle.jpg", "MM6_DX9_MyTitle.jpeg", "MM6_DX9_MyTitle.bmp"};
    for (auto nm : names) {
        std::string path = ExeDirPath() + nm; if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        // first the PNG reader of MM6 DX9's own, then Windows' decoder (JPEG, BMP, other PNGs)
        FILE* f = fopen(path.c_str(), "rb"); std::vector<uint8_t> d;
        if (f) { fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 0 && n < (64 << 20)) { d.resize(n); if (fread(d.data(), 1, n, f) != (size_t)n) d.clear(); } fclose(f); }
        if (!d.empty() && DecodePng(d.data(), d.size(), ownTtl.px, ownTtl.w, ownTtl.h)) { ownTtl.from = path; Diag("Title screen: %s (%dx%d)", path.c_str(), ownTtl.w, ownTtl.h); return true; }
        HRESULT ci = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        IWICImagingFactory* fac = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr;
        wchar_t wp[MAX_PATH * 2]; MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wp, MAX_PATH * 2);
        UINT w = 0, h = 0; bool ok = false; HRESULT hr;
        if (SUCCEEDED(hr = CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&fac)) &&
            SUCCEEDED(hr = fac->CreateDecoderFromFilename(wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
            SUCCEEDED(hr = dec->GetFrame(0, &fr)) && SUCCEEDED(hr = fac->CreateFormatConverter(&cv)) &&
            SUCCEEDED(hr = cv->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
            SUCCEEDED(hr = cv->GetSize(&w, &h)) && w >= 64 && h >= 48 && w <= 8192 && h <= 8192) {
            ownTtl.px.resize((size_t)w * h);
            ok = SUCCEEDED(hr = cv->CopyPixels(NULL, w * 4, w * h * 4, (BYTE*)ownTtl.px.data()));
            for (auto& c : ownTtl.px) c |= 0xFF000000u;
        }
        if (cv) cv->Release(); if (fr) fr->Release(); if (dec) dec->Release(); if (fac) fac->Release();
        if (SUCCEEDED(ci)) CoUninitialize();
        if (ok) { ownTtl.w = (int)w; ownTtl.h = (int)h; ownTtl.from = path; Diag("Title screen: %s (%ux%u, Windows' decoder)", path.c_str(), w, h); return true; }
        ownTtl.px.clear(); Diag("Title screen: %s could not be read (0x%08lX) - the next one is tried", path.c_str(), (unsigned long)hr);
    }
    // 9.53: the picture carried inside ddraw.dll itself (resource 202, its makers 203) - nothing to copy
    const uint8_t* p; size_t n;
    if (ResData(202, p, n) && DecodePng(p, n, ownTtl.px, ownTtl.w, ownTtl.h)) {
        ownTtl.from = "(in ddraw.dll)"; if (ResData(203, p, n)) ownTtlText.assign((const char*)p, n);
        Diag("Title screen: MM6 DX9's title picture, carried in ddraw.dll (%dx%d)", ownTtl.w, ownTtl.h); return true;
    }
    Diag("Title screen: no title picture found or readable - MM6's own"); return false;
}
double ttlKx = 1, ttlKy = 1; double ttlCropT = 24, ttlCropB = 28;   // (9.49: an own picture is not cut)                                  // (9.46: window px per MM6 px, across and down)
void TtlCompose(int W, int H, const uint32_t* src, int sw, int sh, int cl, int cr) {
    ttlBg.assign((size_t)W * H, 0xFF101010u);
    double coreW = cr - cl, sc = (double)H / sh;
    if (coreW * sc > W) sc = W / coreW;                      // (narrower than 4:3: the core as wide as the window)
    double oy = (H - sh * sc) * 0.5, cL = (W - coreW * sc) * 0.5, cR = cL + coreW * sc;
    ttlCoreL = cL; ttlOy = oy; ttlSc = sc; ttlSrcCoreL = cl; ttlK640 = coreW / 640.0; ttlKx = ttlKy = ttlK640 * sc;
    // 9.46: MM6's own title picture made for a wide window: no copies at the sides - the picture itself fills the
    //  window. A little of its sky at the top and of the snow at the bottom is left out (24 and 28 of its 480 rows, the
    //  logo and the figures stay whole), and it is drawn a little wider (16:9: x1.19, hardly seen on a painting); only a
    //  window wider than that gets the soft backdrop at its far sides.
    if (cl == 0 && sw - cr == 0 && W > sw * (double)H / sh + 0.5) {
        const double cropT = ttlCropT * sh / 480.0, cropB = ttlCropB * sh / 480.0, visH = sh - cropT - cropB, sy = H / visH;
        double sx = std::min(W / (double)sw, sy * 1.25);      // (at most a quarter wider than tall)
        double cL2 = (W - sw * sx) * 0.5;
        ttlCoreL = cL2; ttlOy = -cropT * sy; ttlSc = 1; ttlK640 = 1; ttlKx = sx; ttlKy = sy;
        if (cL2 > 0.5) { cL = cL2; cR = W - cL2; }            // (the backdrop below takes the rest)
        else { cL = 0; cR = W; }
        for (int Y = 0; Y < H; Y++) {
            double vy = cropT + (Y + 0.5) / sy - 0.5;
            int y0 = std::max(0, std::min(sh - 1, (int)floor(vy))), y1 = std::min(sh - 1, y0 + 1); float fy = (float)std::max(0.0, std::min(1.0, vy - floor(vy)));
            uint32_t* o = &ttlBg[(size_t)Y * W]; const uint32_t* r0 = src + (size_t)y0 * sw; const uint32_t* r1 = src + (size_t)y1 * sw;
            for (int X = std::max(0, (int)floor(cL)); X < std::min(W, (int)ceil(cR)); X++) {
                float u = (float)std::max(0.0, std::min(sw - 1.001, (X + 0.5 - cL2) / sx - 0.5)); int x0 = (int)u, x1 = std::min(sw - 1, x0 + 1); float fx = u - x0;
                o[X] = Lerp4(r0[x0], r0[x1], r1[x0], r1[x1], fx, fy);
            }
        }
        if (cL2 > 0.5) TtlBackdrop(W, H, src, sw, sh, cL2, W - cL2);   // (wider still: the soft backdrop at the far sides)
        return;
    }
    // where each window column comes from in the picture (-1: nothing there)
    std::vector<float> ux(W); std::vector<float> lv(W, 1.0f);
    double sideW = cL, bandL = cl * sc, bandR = (sw - cr) * sc;
    auto curve = [](double g) { double lo = 1e-4, hi = 1e7; for (int it = 0; it < 80; it++) { double m = sqrt(lo * hi); if (m / log(1 + m) < g) lo = m; else hi = m; } return sqrt(lo * hi); };
    double cA = sideW > bandL + 0.5 && cl > 0 ? curve(sideW / bandL) : 0, cB = sideW > bandR + 0.5 && sw - cr > 0 ? curve(sideW / bandR) : 0;
    for (int X = 0; X < W; X++) {
        double x = X + 0.5;
        if (x >= cL && x < cR) { ux[X] = (float)(cl + (x - cL) / sc); continue; }
        if (x < cL) {
            double d = cL - x;                                  // (out from the core's edge)
            if (cl > 0 && cA == 0) ux[X] = (float)(cl - d / sc);                                   // (the painting as it is)
            else if (cl > 0) { double t = d / sideW; ux[X] = (float)(cl - cl * log(1 + cA * t) / log(1 + cA)); }   // (drawn out to the edge)
            else ux[X] = -1;   // (9.45: no painting: the soft backdrop below - MM6's edge mirrored over and over read as a broken picture)
        } else {
            double d = x - cR;
            if (sw - cr > 0 && cB == 0) ux[X] = (float)(cr + d / sc);
            else if (sw - cr > 0) { double t = d / sideW; ux[X] = (float)(cr + (sw - cr) * log(1 + cB * t) / log(1 + cB)); }
            else ux[X] = -1;
        }
    }
    // 9.45: past the picture's sides (no painting for them): the same picture behind it, filling the window, heavily
    //  blurred and darkened, with a soft shadow along the picture's edges - as modern games show a 4:3 picture wide
    if (cl == 0 && sw - cr == 0 && cL > 0.5) TtlBackdrop(W, H, src, sw, sh, cL, cR);
    for (int Y = 0; Y < H; Y++) {
        double vy = (Y + 0.5 - oy) / sc - 0.5; if (vy < -0.5 || vy > sh - 0.5) continue;
        int y0 = std::max(0, std::min(sh - 1, (int)floor(vy))), y1 = std::min(sh - 1, y0 + 1); float fy = (float)std::max(0.0, std::min(1.0, vy - floor(vy)));
        uint32_t* o = &ttlBg[(size_t)Y * W]; const uint32_t* r0 = src + (size_t)y0 * sw; const uint32_t* r1 = src + (size_t)y1 * sw;
        for (int X = 0; X < W; X++) {
            if (ux[X] < 0) continue;                              // (9.45: the backdrop there)
            float u = std::max(0.0f, std::min((float)sw - 1.001f, ux[X] - 0.5f)); int x0 = (int)u, x1 = std::min(sw - 1, x0 + 1); float fx = u - x0;
            uint32_t c = Lerp4(r0[x0], r0[x1], r1[x0], r1[x1], fx, fy);
            if (lv[X] < 1) { float k = lv[X]; c = 0xFF000000u | (uint32_t)(((c >> 16) & 255) * k) << 16 | (uint32_t)(((c >> 8) & 255) * k) << 8 | (uint32_t)((c & 255) * k); }
            o[X] = c;
        }
    }
    if (oy > 0.5) { MakeBg(W, H); for (int Y = 0; Y < H; Y++) if (Y + 0.5 < oy || Y + 0.5 > oy + sh * sc) memcpy(&ttlBg[(size_t)Y * W], &bg[(size_t)Y * W], (size_t)W * 4); }   // (taller than the picture: marble above and below)
}
RECT TtlRect(RECT s, int grow) {                             // MM6's 640x480 rectangle -> the window (a little larger)
    double kx = ttlKx, ky = ttlKy;                            // (9.46: across and down apart - the wide title is drawn a little wider)
    return RECT{(LONG)lround(ttlCoreL + (s.left - grow) * kx), (LONG)lround(ttlOy + (s.top - grow) * ky), (LONG)lround(ttlCoreL + (s.right + grow) * kx), (LONG)lround(ttlOy + (s.bottom + grow) * ky)};
}
// a title button: a polished oval of steel with a crimson glow, a gold rim - drawn at the window's resolution
void TtlOval(RECT r, bool hot) {
    GdiFlush();
    double cx = (r.left + r.right) * 0.5, cy = (r.top + r.bottom) * 0.5, a = (r.right - r.left) * 0.5, b = (r.bottom - r.top) * 0.5;
    for (int Y = std::max(0, (int)r.top - 2); Y < std::min(bmH, (int)r.bottom + 2); Y++)
        for (int X = std::max(0, (int)r.left - 2); X < std::min(bmW, (int)r.right + 2); X++) {
            double nx = (X + 0.5 - cx) / a, ny = (Y + 0.5 - cy) / b, e = sqrt(nx * nx + ny * ny);
            double cov = std::max(0.0, std::min(1.0, (1 - e) * b + 0.5)); if (cov <= 0) continue;
            // the shadow under it, the steel, the crimson glow in the middle, the light from the upper left, the gold rim
            double glow = exp(-(nx * nx * 2.6 + ny * ny * 3.2)) * (hot ? 1.0 : 0.82);
            double hl = std::max(0.0, 1 - ((nx + 0.48) * (nx + 0.48) * 3.5 + (ny + 0.42) * (ny + 0.42) * 7)) * 0.75;
            double sh = 1 - 0.38 * std::max(0.0, ny) - 0.12 * std::max(0.0, nx);
            double R = 100 + 105 * glow, G = 116 - 88 * glow, B = 132 - 104 * glow;
            R += (238 - R) * hl; G += (232 - G) * hl; B += (224 - B) * hl;
            R *= sh; G *= sh; B *= sh;
            double rim = std::max(0.0, std::min(1.0, (e - (1 - 3.2 / b)) * b / 2.2));
            double gl = 0.55 + 0.45 * std::max(0.0, -ny);
            R += (222 * gl - R) * rim; G += (170 * gl - G) * rim; B += (70 * gl - B) * rim;
            if (hot) { R *= 1.12; G *= 1.08; B *= 1.05; }
            uint32_t& d = bits[(size_t)Y * bmW + X];
            int dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
            int oR = (int)(R * cov + dr * (1 - cov)), oG = (int)(G * cov + dg * (1 - cov)), oB = (int)(B * cov + db * (1 - cov));
            d = (uint32_t)std::min(255, std::max(0, oR)) << 16 | (uint32_t)std::min(255, std::max(0, oG)) << 8 | (uint32_t)std::min(255, std::max(0, oB));
        }
}
// 8.69: MM6's new game screen (its story, Create Party / Quick Start) built anew, in a modern way: the title painting
//  over the whole window, softened and darkened like a film's backdrop; the game's name on a plate at the top; MM6's
//  own story (icons.lod intro.STR) in a dark glass panel with a gold hairline, in a clear book face at the window's
//  resolution, scrolling slowly up and fading at the panel's edges (the mouse wheel scrolls it too); the two buttons
//  as glass plates with a gold edge that glow under the mouse - each clicks MM6's own.
std::vector<uint32_t> stBg; int stW = 0, stH = 0;
std::vector<uint8_t> stText; int stTW = 0, stTH = 0;      // the story, white on black (its brightness = its ink)
DWORD stT0 = 0; volatile LONG stWheel = 0; RECT stPanel = {};
double StoryScroll() {
    double u = stH / 480.0, sp = 9.0 * u;                    // (pixels a second)
    double t = (GetTickCount() - stT0) / 1000.0 - 2.0; if (t < 0) t = 0;
    double mx = std::max(0.0, (double)stTH - (stPanel.bottom - stPanel.top) * 0.55);
    return std::max(0.0, std::min(mx, t * sp + stWheel));
}
void StoryLayout(int W, int H) {
    double u = H / 480.0;
    // the backdrop: the title painting covering the window, softened (worked out small, smoothed, enlarged) and darkened
    stBg.assign((size_t)W * H, 0xFF0C0A08u);
    if (ttl::Load(0)) {
        const int SW = 1920, SH = 1080, LW = 240, LH = 135; static std::vector<float> sm; sm.assign(LW * LH * 3, 0);
        const uint32_t* P = ttl::art[0].px.data();
        for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) { float r = 0, g = 0, b = 0;
            for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) { uint32_t c = P[(size_t)(y * 8 + j) * SW + x * 8 + i]; r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; }
            float* o = &sm[(y * LW + x) * 3]; o[0] = r / 64; o[1] = g / 64; o[2] = b / 64; }
        std::vector<float> t2(sm.size());
        for (int pass = 0; pass < 3; pass++) { for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) for (int c = 0; c < 3; c++) { float a = 0; int n = 0;
                for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) { int X = std::max(0, std::min(LW - 1, x + dx)), Y = std::max(0, std::min(LH - 1, y + dy)); a += sm[(Y * LW + X) * 3 + c]; n++; }
                t2[(y * LW + x) * 3 + c] = a / n; } sm.swap(t2); }
        double sc = std::max((double)W / LW, (double)H / LH), ox = (W - LW * sc) / 2, oy = (H - LH * sc) / 2;
        for (int Y = 0; Y < H; Y++) { double fy = (Y + 0.5 - oy) / sc - 0.5; int y0 = std::max(0, std::min(LH - 1, (int)floor(fy))), y1 = std::min(LH - 1, y0 + 1); double ay = std::max(0.0, std::min(1.0, fy - floor(fy)));
            for (int X = 0; X < W; X++) { double fx = (X + 0.5 - ox) / sc - 0.5; int x0 = std::max(0, std::min(LW - 1, (int)floor(fx))), x1 = std::min(LW - 1, x0 + 1); double ax = std::max(0.0, std::min(1.0, fx - floor(fx)));
                double nx = (X - W * 0.5) / (W * 0.5), ny = (Y - H * 0.5) / (H * 0.5), vig = 0.42 * (1 - 0.35 * (nx * nx + ny * ny) * 0.5);   // (darker towards the corners)
                uint32_t o = 0xFF000000u;
                for (int c = 0; c < 3; c++) { double v = sm[(y0 * LW + x0) * 3 + c] * (1 - ax) * (1 - ay) + sm[(y0 * LW + x1) * 3 + c] * ax * (1 - ay) + sm[(y1 * LW + x0) * 3 + c] * (1 - ax) * ay + sm[(y1 * LW + x1) * 3 + c] * ax * ay;
                    o |= (uint32_t)std::min(255.0, v * vig) << (16 - 8 * c); }
                stBg[(size_t)Y * W + X] = o; } }
    } else { MakeBg(W, H); for (size_t i = 0; i < stBg.size(); i++) { uint32_t c = bg[i]; stBg[i] = 0xFF000000u | (((c >> 16) & 255) * 45 / 100) << 16 | (((c >> 8) & 255) * 45 / 100) << 8 | ((c & 255) * 45 / 100); } }
    // the panel and the buttons
    int pw = (int)std::min(W - 60 * u, 470 * u), pl = W / 2 - pw / 2;
    stPanel = RECT{pl, (int)(112 * u), pl + pw, (int)(402 * u)};
    ttlB.clear();
    int bw = (int)std::min(W * 0.4, 205 * u), gap = (int)(24 * u), bt = (int)(420 * u), bb = (int)(458 * u);
    TtlBtn b; b.oval = false;
    b.src = RECT{72, 432, 292, 474}; b.r = RECT{W / 2 - gap / 2 - bw, bt, W / 2 - gap / 2, bb}; b.label = "Create Party"; ttlB.push_back(b);
    b.src = RECT{349, 432, 567, 474}; b.r = RECT{W / 2 + gap / 2, bt, W / 2 + gap / 2 + bw, bb}; b.label = "Quick Start"; ttlB.push_back(b);
    // the story, set once for the panel's width
    std::string raw; GpuWorld_IconFile("intro.STR", raw);
    std::string txt; for (unsigned char c : raw) { if (c == 0x92 || c == 0x91) txt += '\''; else if (c == 0x93 || c == 0x94) txt += '"'; else if (c == 0x96 || c == 0x97) txt += "-"; else if (c >= 32 && c < 127) txt += (char)c; else if (c == '\n' || c == '\r' || c == '\t') txt += ' '; }
    std::vector<std::string> paras; { std::string cur; int sp = 0; for (char c : txt) { if (c == ' ') { sp++; continue; } if (sp >= 3 && !cur.empty()) { paras.push_back(cur); cur.clear(); } else if (sp && !cur.empty()) cur += ' '; sp = 0; cur += c; } if (!cur.empty()) paras.push_back(cur); }
    for (auto& q : paras) { size_t k; while ((k = q.find("--")) != std::string::npos) q.replace(k, 2, " - "); }
    if (paras.empty()) paras.push_back("Might and Magic VI");
    int iw = pw - (int)(56 * u); stTW = iw;
    HDC tdc = CreateCompatibleDC(NULL); HFONT f = MakeFont(HasFont("Palatino Linotype") ? "Palatino Linotype" : "Georgia", (int)(17 * u), false); SelectObject(tdc, f);
    std::vector<int> hs; int tot = (int)(150 * u);               // (a lead-in: the story starts low in the panel)
    for (auto& q : paras) { RECT r = {0, 0, iw, 0}; DrawTextA(tdc, q.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_CENTER | DT_NOPREFIX); hs.push_back(r.bottom); tot += r.bottom + (int)(16 * u); }
    tot += (int)(60 * u); stTH = tot;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = iw; bi.bmiHeader.biHeight = -tot; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    uint32_t* tp = nullptr; HBITMAP tb = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&tp, NULL, 0);
    stText.assign((size_t)iw * tot, 0);
    if (tb && tp) { HGDIOBJ ob = SelectObject(tdc, tb); memset(tp, 0, (size_t)iw * tot * 4); SetBkMode(tdc, TRANSPARENT); SetTextColor(tdc, RGB(255, 255, 255));
        int y = (int)(150 * u); for (size_t i = 0; i < paras.size(); i++) { RECT r = {0, y, iw, y + hs[i] + 4}; DrawTextA(tdc, paras[i].c_str(), -1, &r, DT_WORDBREAK | DT_CENTER | DT_NOPREFIX); y += hs[i] + (int)(16 * u); }
        GdiFlush(); for (size_t i = 0; i < stText.size(); i++) { uint32_t c = tp[i]; stText[i] = (uint8_t)std::max({(c >> 16) & 255, (c >> 8) & 255, c & 255}); }
        SelectObject(tdc, ob); DeleteObject(tb); }
    DeleteObject(f); DeleteDC(tdc);
    stW = W; stH = H;
}
void DrawStory(int W, int H) {
    if (W != stW || H != stH || stBg.empty()) StoryLayout(W, H);
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    memcpy(bits, stBg.data(), (size_t)W * H * 4);
    TitlePlate(W, u, uu, "Might and Magic VI", "THE MANDATE OF HEAVEN", (int)(18 * u), (int)(96 * u));
    GdiFlush();
    // the glass panel: darker, a soft edge, a gold hairline and a fainter inner line
    const RECT& P = stPanel;
    for (int y = std::max(0, (int)P.top); y < std::min(H, (int)P.bottom); y++) for (int x = std::max(0, (int)P.left); x < std::min(W, (int)P.right); x++) {
        uint32_t& c = bits[(size_t)y * W + x]; c = (((c >> 16) & 255) * 40 / 100) << 16 | (((c >> 8) & 255) * 40 / 100) << 8 | ((c & 255) * 40 / 100) | 0x00060504u; }
    Frame(P.left, P.top, P.right, P.bottom, RGB(200, 160, 80), std::max(1, uu / 2 + 1));
    Frame(P.left + 4 * uu, P.top + 4 * uu, P.right - 4 * uu, P.bottom - 4 * uu, RGB(90, 72, 40), 1);
    GdiFlush();
    // the story, scrolling: cream ink with a soft dark edge, fading out at the top and the bottom of the panel
    int il = P.left + (P.right - P.left - stTW) / 2, it = P.top + (int)(10 * u), ib = P.bottom - (int)(10 * u), vh = ib - it;
    int sc = (int)StoryScroll(), fade = (int)(34 * u);
    for (int y = 0; y < vh; y++) {
        int sy = y + sc; if (sy < 0 || sy >= stTH) continue;
        double fa = std::min(1.0, std::min((double)y / fade, (double)(vh - 1 - y) / fade)); if (fa <= 0) continue;
        uint32_t* row = &bits[(size_t)(it + y) * W]; const uint8_t* tr = &stText[(size_t)sy * stTW];
        for (int x = 0; x < stTW; x++) { int a = tr[x]; if (!a) continue; double k = a / 255.0 * fa; uint32_t& c = row[il + x];
            int R = (int)(((c >> 16) & 255) * (1 - k) + 240 * k), G = (int)(((c >> 8) & 255) * (1 - k) + 228 * k), B = (int)((c & 255) * (1 - k) + 200 * k);
            c = (uint32_t)R << 16 | (uint32_t)G << 8 | (uint32_t)B; }
    }
    // the buttons: glass plates with a gold edge, a glow under the mouse
    int hot = HoverTT();
    for (size_t i = 0; i < ttlB.size(); i++) {
        const RECT& r = ttlB[i].r; bool h = (int)i == hot;
        for (int y = std::max(0, (int)r.top); y < std::min(H, (int)r.bottom); y++) { double vy = (double)(y - r.top) / std::max(1L, r.bottom - r.top);
            for (int x = std::max(0, (int)r.left); x < std::min(W, (int)r.right); x++) { uint32_t& c = bits[(size_t)y * W + x];
                double k = h ? 0.62 : 0.42, lift = (h ? 34 : 18) * (1 - vy);
                int R = (int)(((c >> 16) & 255) * k + lift + (h ? 26 : 8)), G = (int)(((c >> 8) & 255) * k + lift * 0.85 + (h ? 18 : 6)), B = (int)((c & 255) * k + lift * 0.6 + (h ? 6 : 4));
                c = (uint32_t)std::min(255, R) << 16 | (uint32_t)std::min(255, G) << 8 | (uint32_t)std::min(255, B); } }
        Frame(r.left, r.top, r.right, r.bottom, h ? RGB(255, 222, 130) : RGB(196, 150, 64), std::max(1, uu / 2 + 1));
        HFONT f = MakeFont("Georgia", (int)((r.bottom - r.top) * 0.46), true); GoldText(ttlB[i].label, r, f, h, uu); DeleteObject(f);
    }
}
static inline void AddPx(uint32_t& d, float r, float g, float b) {
    int R = std::min(255, (int)((d >> 16) & 255) + (int)r), G = std::min(255, (int)((d >> 8) & 255) + (int)g), B = std::min(255, (int)(d & 255) + (int)b);
    d = 0xFF000000u | (uint32_t)R << 16 | (uint32_t)G << 8 | (uint32_t)B;
}
static inline void MixPx(uint32_t& d, uint32_t c, float a) {
    if (a <= 0) return; if (a > 1) a = 1;
    int R = (int)(((d >> 16) & 255) * (1 - a) + ((c >> 16) & 255) * a), G = (int)(((d >> 8) & 255) * (1 - a) + ((c >> 8) & 255) * a), B = (int)((d & 255) * (1 - a) + (c & 255) * a);
    d = 0xFF000000u | (uint32_t)R << 16 | (uint32_t)G << 8 | (uint32_t)B;
}

// 9.50: the buttons built into the player's own title picture: carved dark stone plaques with a bevel, a gold rim
//  and an inner gold line, a soft shadow on the picture, a little of the picture showing through the stone; under the
//  mouse a fire glow wakes inside (the picture's fireball). A gold rail joins them, a gold diamond at each end.
void StonePlaque(RECT rc, bool hot, int seed) {
    GdiFlush();
    int l = rc.left, t = rc.top, r = rc.right, b = rc.bottom, h = b - t; double rad = h * 0.28, pad = h * 0.6;
    double rimW = std::max(1.5, h * 0.06), mx = (l + r) * 0.5, my = (t + b) * 0.5;
    for (int Y = std::max(0, (int)(t - pad)); Y < std::min(bmH, (int)(b + pad)); Y++) for (int X = std::max(0, (int)(l - pad)); X < std::min(bmW, (int)(r + pad)); X++) {
        double px = X + 0.5, py = Y + 0.5;
        double cx = std::max(l + rad, std::min(r - rad, px)), cy = std::max(t + rad, std::min(b - rad, py));
        double d = std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy)) - rad;
        double cy2 = std::max(t + rad, std::min(b - rad, py - h * 0.08)), ds = std::sqrt((px - cx) * (px - cx) + (py - h * 0.08 - cy2) * (py - h * 0.08 - cy2)) - rad;
        uint32_t& o = bits[(size_t)Y * bmW + X];
        if (ds > 0 && d > 0) MixPx(o, 0xFF000000u, (float)(std::max(0.0, 1 - ds / (h * 0.45)) * 0.6));
        float in = (float)std::max(0.0, std::min(1.0, 0.5 - d));
        if (in > 0) {
            double gy = (py - t) / h, n = 0.6 * Noise((float)(px / 9.0), (float)(py / 9.0), 40 + seed) + 0.4 * Noise((float)(px / 3.5), (float)(py / 3.5), 50 + seed);
            double k = (0.85 + 0.3 * n) * (1.25 - 0.5 * gy);
            double R = 30 * k, G = 25 * k, B = 22 * k;
            if (hot) { double gx2 = (px - mx) / (r - l) * 2, gy2 = (py - my) / h * 2, g = std::exp(-(gx2 * gx2 + gy2 * gy2) * 1.2) * 0.9; R += 150 * g; G += 60 * g; B += 15 * g; }
            R = ((o >> 16) & 255) * 0.18 + R * 0.82; G = ((o >> 8) & 255) * 0.18 + G * 0.82; B = (o & 255) * 0.18 + B * 0.82;
            MixPx(o, 0xFF000000u | (uint32_t)std::min(255.0, R) << 16 | (uint32_t)std::min(255.0, G) << 8 | (uint32_t)std::min(255.0, B), in);
            if (gy < 0.5) { double hl = std::max(0.0, 1 - std::fabs(d + h * 0.09) / (h * 0.06)) * 0.14; AddPx(o, (float)(255 * hl), (float)(230 * hl), (float)(170 * hl)); }
            double rk2 = std::max(0.0, 1 - std::fabs(d + rimW * 2.2) / (rimW * 0.5)) * 0.55;
            if (rk2 > 0) MixPx(o, 0xFF966E32u, (float)rk2);
        }
        double rk = std::max(0.0, 1 - std::fabs(d) / rimW) * 0.95;
        if (rk > 0) { double s2 = py < my ? 1.0 : 0.7; int gr = hot ? 255 : 232, gg = hot ? 212 : 188, gb = hot ? 120 : 98;
            MixPx(o, 0xFF000000u | (uint32_t)(gr * s2) << 16 | (uint32_t)(gg * s2) << 8 | (uint32_t)(gb * s2), (float)rk); }
    }
}
void GoldRail(int x0, int x1, double cy, int bh) {
    GdiFlush();
    for (int Y = std::max(0, (int)(cy - 3)); Y < std::min(bmH, (int)(cy + 4)); Y++) { double a = std::max(0.0, 1 - std::fabs(Y + 0.5 - cy) / 2.2);
        for (int X = std::max(0, x0); X < std::min(bmW, x1); X++) { double f = std::min(1.0, std::min(X - x0, x1 - X) / (bh * 1.5)) * a * 0.85; MixPx(bits[(size_t)Y * bmW + X], 0xFFD6AA58u, (float)f); } }
    for (double ex : {x0 + bh * 0.3, x1 - bh * 0.3}) { double s = bh * 0.16;
        for (int Y = (int)(cy - s - 1); Y <= (int)(cy + s + 1); Y++) for (int X = (int)(ex - s - 1); X <= (int)(ex + s + 1); X++) {
            if (X < 0 || Y < 0 || X >= bmW || Y >= bmH) continue; double dd = std::fabs(X + 0.5 - ex) + std::fabs(Y + 0.5 - cy);
            double a = std::max(0.0, std::min(1.0, s - dd + 0.5)); if (a > 0) MixPx(bits[(size_t)Y * bmW + X], 0xFFE8BC62u, (float)a); } }
}
void DrawTT(int W, int H, int kind, const uint16_t* fr) {
    if (kind == 1) { if (ttlKind != 1) { stT0 = GetTickCount(); InterlockedExchange(&stWheel, 0); } ttlKind = 1; DrawStory(W, H); return; }
    // the background, made once per window size (or per MM6 picture without the painting)
    // 9.45: the Enhancer's 16:9 title painting is not used (its sides are mirrored copies of the picture - an "M" and a
    //  "T" left of the logo, the riders and the gems twice on the right): MM6's own title in the middle, the soft
    //  backdrop beside it. [Display] TitlePainting = 1: the painting as before
    static int usePaint = -1; if (usePaint < 0) usePaint = GetPrivateProfileIntA("Display", "TitlePainting", 0, (ExeDirPath() + "MM6_DX9.ini").c_str());
    bool own = kind == 0 && LoadOwnTitle();
    bool painted = !own && usePaint && ttl::Load(kind);
    uint64_t sk = own ? 2 : painted ? 1 : 0;
    std::vector<uint32_t> live;
    if (!painted && !own) {
        int mp = 640; const uint16_t* scr = fr; if (!scr) scr = ttl::Mm6Screen(mp);
        if (scr) { live.resize(640 * 480); sk = 1469598103934665603ull;
            for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) { uint16_t v = scr[(size_t)y * mp + x]; live[(size_t)y * 640 + x] = 0xFF000000u | (uint32_t)((v >> 11) * 255 / 31) << 16 | (uint32_t)(((v >> 5) & 63) * 255 / 63) << 8 | (uint32_t)((v & 31) * 255 / 31);
                if ((x & 7) == 0 && (y & 7) == 0) sk = (sk ^ v) * 1099511628211ull; }
            // (MM6's own buttons are covered by the new ones - leave them out of the key: hovering changes them)
        }
    }
    if (W != ttlW || H != ttlH || kind != ttlKind || sk != ttlSrcKey || ttlBg.empty()) {
        if (own) { ttlCropT = ttlCropB = 0; TtlCompose(W, H, ownTtl.px.data(), ownTtl.w, ownTtl.h, 0, ownTtl.w); ttlCropT = 24; ttlCropB = 28;
            for (int Y = (int)(H * 0.70); Y < H; Y++) { double k = 1.0 - 0.5 * std::pow(std::max(0.0, (Y - H * 0.70) / (H * 0.30)), 1.3);   // (9.54: max - the first row was NaN, a black line)   // (the ground under the buttons a little darker)
                for (int X = 0; X < W; X++) { uint32_t& c = ttlBg[(size_t)Y * W + X]; c = 0xFF000000u | (uint32_t)(((c >> 16) & 255) * k) << 16 | (uint32_t)(((c >> 8) & 255) * k) << 8 | (uint32_t)((c & 255) * k); } } }
        else if (painted) TtlCompose(W, H, ttl::art[kind].px.data(), 1920, 1080, 240, 1680);
        else if (!live.empty()) TtlCompose(W, H, live.data(), 640, 480, 0, 640);
        else { MakeBg(W, H); ttlBg = bg; }
        ttlW = W; ttlH = H; ttlKind = kind; ttlSrcKey = sk;
        ttlB.clear();
        if (kind == 0) { const char* L[4] = {"NEW", "LOAD", "CREDITS", "EXIT"}; int ys[4] = {9, 72, 135, 197};
            for (int i = 0; i < 4; i++) { TtlBtn b; b.src = RECT{484, ys[i], 614, ys[i] + 42}; b.r = TtlRect(b.src, 3); b.label = L[i]; b.oval = true; ttlB.push_back(b); }
            if (own) {   // (9.49: an own picture has no buttons painted on it - the four in a row near the bottom, clear of its middle)
                int bh = std::max(24, (int)(H * 0.066)), bw = (int)(bh * 3.5), gap = (int)(bh * 0.55), tot = 4 * bw + 3 * gap, x0 = (W - tot) / 2, y0 = (int)(H * 0.86) - bh / 2;
                static const char* L2[4] = {"NEW GAME", "LOAD GAME", "CREDITS", "EXIT"};
                for (int i = 0; i < 4; i++) { ttlB[i].r = RECT{x0 + i * (bw + gap), y0, x0 + i * (bw + gap) + bw, y0 + bh}; ttlB[i].label = L2[i]; ttlB[i].oval = false; }
                if (Ini("CreditsPage", 1)) { TtlBtn c; c.src = RECT{-1, -1, -1, -1}; int ch = (int)(bh * 0.78), cw = (int)(ch * 4.0), m = (int)(H * 0.03);   // (9.52: ART CREDITS, top right - MM6 DX9's own page)
                    c.r = RECT{W - m - cw, m, W - m, m + ch}; c.label = "ART CREDITS"; c.oval = false; ttlB.push_back(c); }
            } }
        else { TtlBtn b; b.src = RECT{72, 432, 292, 474}; b.r = TtlRect(b.src, 2); b.label = "Create Party"; b.oval = false; ttlB.push_back(b);
            b.src = RECT{349, 432, 567, 474}; b.r = TtlRect(b.src, 2); b.label = "Quick Start"; ttlB.push_back(b); }
    }
    memcpy(bits, ttlBg.data(), (size_t)W * H * 4);
    int hot = HoverTT();
    if (own && ttlB.size() >= 4) {
        int bh = ttlB[0].r.bottom - ttlB[0].r.top;
        GoldRail((int)(ttlB[0].r.left - bh * 1.2), (int)(ttlB[3].r.right + bh * 1.2), (ttlB[0].r.top + ttlB[0].r.bottom) * 0.5, bh);
        for (int i = 0; i < 4; i++) {
            const TtlBtn& b = ttlB[i]; StonePlaque(b.r, i == hot, i);
            int uu = std::max(1, bh / 40); HFONT f = MakeFont(HasFont("Palatino Linotype") ? "Palatino Linotype" : "Georgia", (int)(bh * 0.42), true);
            GoldText(b.label, b.r, f, i == hot, uu); DeleteObject(f);
        }
        if (ttlB.size() == 5) { const TtlBtn& b = ttlB[4]; int ch = b.r.bottom - b.r.top; StonePlaque(b.r, hot == 4, 4);
            HFONT f = MakeFont(HasFont("Palatino Linotype") ? "Palatino Linotype" : "Georgia", (int)(ch * 0.40), true); GoldText(b.label, b.r, f, hot == 4, std::max(1, ch / 40)); DeleteObject(f); }
    } else
    for (size_t i = 0; i < ttlB.size(); i++) {
        const TtlBtn& b = ttlB[i]; RECT r = b.r; int h = r.bottom - r.top, uu = std::max(1, h / 40);
        if (b.oval) {
            TtlOval(r, (int)i == hot);
            HFONT f = MakeFont("Times New Roman", (int)(h * 0.56), true);
            RECT tr = r; OffsetRect(&tr, 0, -h / 40); GoldText(b.label, tr, f, (int)i == hot, uu); DeleteObject(f);
        } else {
            GdiFlush(); MakeBg(W, H);
            for (int y = std::max(0, (int)r.top); y < std::min(H, (int)r.bottom); y++) memcpy(&bits[(size_t)y * W + std::max(0, (int)r.left)], &bg[(size_t)y * W + std::max(0, (int)r.left)], (size_t)std::max(0, (int)std::min((LONG)W, r.right) - std::max(0, (int)r.left)) * 4);
            Plate(r.left, r.top, r.right, r.bottom, (int)i == hot ? 1.16f : 1.02f, uu);
            HFONT f = MakeFont(LabelFace(), (int)(h * 0.62), true); GoldText(b.label, r, f, (int)i == hot, uu); DeleteObject(f);
        }
    }
    if (kind == 0 && own) {                                   // (9.51: on the player's picture - bottom left, on the ground)
        int fh = std::max(12, (int)(H / 30.0)), uu2 = std::max(1, H / 700);
        HFONT f = MakeFont(HasFont("Palatino Linotype") ? "Palatino Linotype" : "Georgia", fh, true, true);
        const char* v = strstr(g_marker, " v"); std::string txt = std::string("MM6 Enhanced") + (v ? v : "");
        SelectObject(dc, f); SIZE sz; GetTextExtentPoint32A(dc, txt.c_str(), (int)txt.size(), &sz);
        int x = (int)std::max((double)fh, ttlCoreL + ownTtl.w * ttlKx * 0.045);   // (9.54: by the picture's own size)
        int yc = (int)std::min((double)(H - fh), ttlOy + ownTtl.h * ttlKy * 0.955);
        RECT r = {x, yc - fh, x + sz.cx + fh / 2, yc + fh};
        GoldText(txt, r, f, false, uu2); DeleteObject(f);
    } else if (kind == 0) {                                   // (9.46: MM6 DX9's revision, bottom right of the title screen)
        int fh = std::max(12, H / 42), uu2 = std::max(1, H / 900);
        HFONT f = MakeFont("Georgia", fh, true);
        RECT r = {W - fh * 14, H - fh * 2, W - fh, H - fh / 2};
        const char* v = strstr(g_marker, " v"); GoldText(std::string("MM6 DX9") + (v ? v : ""), r, f, false, uu2); DeleteObject(f);
    }
}


// =============================== 9.48: the loading screen, made anew for the window
// The same idea as MM6's own: its loading picture, and a fireball crossing it as the game loads. Here the picture fills
// the window (as the title: a little sky and ground left out, a little wider), darkened toward the bottom, and the
// fireball is the head of a load bar: a dark glass channel with a gold rim that fills with fire - deep crimson behind,
// orange, then white-hot at the burning ball that leads it, embers drifting off it. "Loading" above it in MM6's
// lettering, the share done at its right, MM6 DX9's revision at the bottom right. [Display] NewLoadScreen = 0: MM6's own.
std::vector<uint32_t> ldBg; int ldW = 0, ldH = 0; uint64_t ldKey = 0;

std::vector<uint32_t> crBg; int crW = 0, crH = 0;
std::vector<std::string> CreditLines() {
    std::vector<std::string> v;
    std::string tp = ownTtl.from; size_t dot = tp.find_last_of('.'); if (dot != std::string::npos) tp = tp.substr(0, dot) + ".txt";
    FILE* f = ownTtl.from[0] == '(' ? nullptr : fopen(tp.c_str(), "rb"); if (!f && ownTtl.from[0] != '(') f = fopen((ExeDirPath() + "MM6_DX9_Assets\\Menus\\Title.txt").c_str(), "rb");
    if (f) { char ln[512]; while (fgets(ln, sizeof ln, f)) { std::string t = ln; while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back(); v.push_back(t); } fclose(f); }
    if (v.empty() && !ownTtlText.empty()) { size_t a = 0; while (a < ownTtlText.size()) { size_t b = ownTtlText.find('\n', a); if (b == std::string::npos) b = ownTtlText.size(); std::string t = ownTtlText.substr(a, b - a); while (!t.empty() && (t.back() == '\r' || t.back() == '\n')) t.pop_back(); v.push_back(t); a = b + 1; } }
    while (!v.empty() && v.back().empty()) v.pop_back();
    if (v.empty()) v = {"MMGNEXT v5.0", "for Alice"};
    return v;
}
void DrawCR(int W, int H) {
    if (W != crW || H != crH || crBg.empty()) {
        ttlBg.assign((size_t)W * H, 0xFF101010u);
        TtlBackdrop(W, H, ownTtl.px.data(), ownTtl.w, ownTtl.h, 0, 0);      // (the title picture, soft and dark, over the whole window)
        crBg.swap(ttlBg); ttlBg.clear(); ttlW = 0; crW = W; crH = H;
    }
    memcpy(bits, crBg.data(), (size_t)W * H * 4);
    std::vector<std::string> who = CreditLines();
    double u = H / 1080.0;
    int pw = (int)std::min(W * 0.8, 980 * u), ph = (int)((430 + 46 * who.size()) * u), pl = (W - pw) / 2, pt = (H - ph) / 2;
    // a dark glass panel with a gold rim
    GdiFlush();
    for (int Y = std::max(0, pt); Y < std::min(H, pt + ph); Y++) for (int X = std::max(0, pl); X < std::min(W, pl + pw); X++) MixPx(bits[(size_t)Y * W + X], 0xFF0C0A08u, 0.72f);
    GoldFrame(pl, pt, pl + pw, pt + ph, std::max(1, (int)(3 * u)));
    const char* face = HasFont("Palatino Linotype") ? "Palatino Linotype" : "Georgia";
    int uu = std::max(1, (int)(2 * u)), y = pt + (int)(40 * u);
    auto line = [&](const std::string& t, int h, bool bold, bool it, bool gold, COLORREF c) {
        HFONT f = MakeFont(face, h, bold, it); RECT r = {pl + (int)(30 * u), y, pl + pw - (int)(30 * u), y + (int)(h * 1.35)};
        if (gold) GoldText(t, r, f, false, uu); else { SelectObject(dc, f); SetTextColor(dc, c); DrawTextA(dc, t.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); }
        DeleteObject(f); y += (int)(h * 1.35);
    };
    line("CREDITS", (int)(64 * u), true, false, true, 0);
    y += (int)(18 * u);
    line("Title picture", (int)(30 * u), false, true, false, RGB(200, 186, 150));
    for (auto& w2 : who) line(w2, (int)(40 * u), true, false, true, 0);
    y += (int)(26 * u);
    const char* v = strstr(g_marker, " v");
    line(std::string("MM6 Enhanced") + (v ? v : ""), (int)(34 * u), true, true, true, 0);
    line("Might and Magic VI: The Mandate of Heaven - New World Computing", (int)(24 * u), false, false, false, RGB(176, 166, 140));
    y += (int)(22 * u);
    line("Click, Enter, Space or Esc: back to the title", (int)(22 * u), false, true, false, RGB(140, 132, 112));
}
void DrawLD(int W, int H, const uint16_t* fr) {
    int cur = 0, mx = 20; LoadingUp(cur, mx);
    double f = (double)cur / mx;
    // the picture: MM6's loading picture itself (not the screen - that has MM6's own fireball on it)
    int pw, ph; const uint16_t* pic = LoadingPic(pw, ph); int pp = 640;
    if (!pic) { pic = fr; if (!pic) pic = ttl::Mm6Screen(pp); }
    uint64_t key = (uint64_t)W << 32 | (uint64_t)H << 8;
    if (pic) for (int y = 0; y < 480; y += 16) for (int x = 0; x < 640; x += 16) key = (key ^ pic[(size_t)y * pp + x]) * 1099511628211ull;
    if (W != ldW || H != ldH || key != ldKey || ldBg.empty()) {
        if (pic) {
            std::vector<uint32_t> src(640 * 480);
            for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) { uint16_t v = pic[(size_t)y * pp + x]; src[(size_t)y * 640 + x] = 0xFF000000u | (uint32_t)((v >> 11) * 255 / 31) << 16 | (uint32_t)(((v >> 5) & 63) * 255 / 63) << 8 | (uint32_t)((v & 31) * 255 / 31); }
            TtlCompose(W, H, src.data(), 640, 480, 0, 640);
            ldBg.swap(ttlBg); ttlBg.clear(); ttlW = 0;               // (the title makes its own again)
        } else { MakeBg(W, H); ldBg = bg; }
        // darker toward the bottom (the bar's ground) and a soft vignette
        for (int Y = 0; Y < H; Y++) { double t = (double)Y / H; double k = t < 0.62 ? 1.0 : 1.0 - 0.62 * std::pow((t - 0.62) / 0.38, 1.4);
            for (int X = 0; X < W; X++) { double dx = (X + 0.5) / W - 0.5; double v = k * (1.0 - 0.35 * dx * dx * 2.2); uint32_t& c = ldBg[(size_t)Y * W + X];
                c = 0xFF000000u | (uint32_t)(((c >> 16) & 255) * v) << 16 | (uint32_t)(((c >> 8) & 255) * v) << 8 | (uint32_t)((c & 255) * v); } }
        ldW = W; ldH = H; ldKey = key;
    }
    memcpy(bits, ldBg.data(), (size_t)W * H * 4);
    // the bar: a capsule, bw x bh, its middle at (W/2, by)
    double bw = std::min(W * 0.62, H * 1.30), bh = std::max(10.0, H / 46.0), bx0 = (W - bw) / 2, by = H * 0.875, rad = bh / 2;
    double fillX = bx0 + rad + (bw - 2 * rad) * f;                // (the fireball's middle)
    int l = (int)(bx0 - bh * 3), r = (int)(bx0 + bw + bh * 3), t = (int)(by - bh * 3), b = (int)(by + bh * 3);
    double tsec = GetTickCount() / 1000.0;
    for (int Y = std::max(0, t); Y < std::min(H, b); Y++) for (int X = std::max(0, l); X < std::min(W, r); X++) {
        double px = X + 0.5, py = Y + 0.5;
        double cx = std::max(bx0 + rad, std::min(bx0 + bw - rad, px)), d = std::sqrt((px - cx) * (px - cx) + (py - by) * (py - by)) - rad;   // (signed: <0 inside)
        uint32_t& o = bits[(size_t)Y * W + X];
        if (d > 0 && d < bh * 1.2) MixPx(o, 0xFF000000u, (float)(0.55 * (1 - d / (bh * 1.2))));   // (its shadow)
        double rimW = std::max(1.2, bh * 0.16);
        if (d <= 0.5) {
            // inside: dark glass, then the fire up to the ball
            double gy = (py - (by - rad)) / (2 * rad);                       // 0 top .. 1 bottom
            uint32_t glass = 0xFF000000u | (uint32_t)(14 + 10 * (1 - gy)) << 16 | (uint32_t)(11 + 8 * (1 - gy)) << 8 | (uint32_t)(9 + 6 * (1 - gy));
            float a = (float)std::min(1.0, 0.5 - d);
            MixPx(o, glass, a * 0.92f);
            if (px <= fillX) {
                double u = (px - bx0) / std::max(1.0, fillX - bx0);           // 0 at the start .. 1 at the ball
                double n = Fbm((float)(px * 0.9 - tsec * 60), (float)(py * 2.4), 7);   // (flame grain)
                double heat = std::min(1.0, std::max(0.0, 0.25 + 0.75 * std::pow(u, 1.6) + (n - 0.5) * 0.35));
                double band = 1.0 - std::fabs(gy - 0.45) * 1.1;                   // (hotter along the middle)
                heat *= 0.65 + 0.35 * band;
                double R = 120 + 135 * std::min(1.0, heat * 1.6), G = 10 + 230 * std::pow(heat, 1.7), B = 4 + 200 * std::pow(heat, 4.0);
                MixPx(o, 0xFF000000u | (uint32_t)std::min(255.0, R) << 16 | (uint32_t)std::min(255.0, G) << 8 | (uint32_t)std::min(255.0, B), a * (float)(0.88 + 0.12 * band));
            }
            // a glass sheen along the top
            if (gy < 0.32) AddPx(o, (float)(26 * (1 - gy / 0.32) * a), (float)(22 * (1 - gy / 0.32) * a), (float)(16 * (1 - gy / 0.32) * a));
        }
        // the gold rim
        double rd = std::fabs(d - rimW * 0.15);
        if (rd < rimW) { double k = 1 - rd / rimW; double sh = (py < by) ? 1.0 : 0.72;
            MixPx(o, 0xFF000000u | (uint32_t)(int)(230 * sh) << 16 | (uint32_t)(int)(186 * sh) << 8 | (uint32_t)(int)(96 * sh), (float)(k * 0.95)); }
    }
    // the fireball at the head, its glow and its embers (added light)
    if (cur > 0) {
        double R0 = bh * 1.05, G0 = bh * 4.2;
        int fl = (int)(fillX - G0), frr = (int)(fillX + G0), ft = (int)(by - G0), fb = (int)(by + G0);
        for (int Y = std::max(0, ft); Y < std::min(H, fb); Y++) for (int X = std::max(0, fl); X < std::min(W, frr); X++) {
            double dx = X + 0.5 - fillX, dy = Y + 0.5 - by; double dd = std::sqrt(dx * dx * (dx < 0 ? 0.55 : 1.0) + dy * dy);   // (drawn out a little behind it)
            uint32_t& o = bits[(size_t)Y * W + X];
            if (dd < R0) { double k = 1 - dd / R0; AddPx(o, (float)(255 * std::min(1.0, k * 2.2)), (float)(230 * std::min(1.0, k * 1.8)), (float)(170 * k * k)); }
            double g = std::exp(-(dd * dd) / (G0 * G0 * 0.18)); AddPx(o, (float)(200 * g), (float)(80 * g), (float)(18 * g));
        }
        for (int e = 0; e < 14; e++) {                              // (embers: thrown back and up off the ball)
            double h1 = Hash(e, cur, 31), h2 = Hash(e, cur, 57), h3 = Hash(e, cur, 91);
            double ex = fillX - (0.3 + h1 * 2.6) * bh * 2.2, ey = by - (h2 - 0.35) * bh * 3.2, er = std::max(1.0, bh * (0.10 + 0.14 * h3));
            if (ex < bx0) continue;
            for (int Y = (int)(ey - er * 3); Y <= (int)(ey + er * 3); Y++) for (int X = (int)(ex - er * 3); X <= (int)(ex + er * 3); X++) {
                if (X < 0 || Y < 0 || X >= W || Y >= H) continue; double dd = std::hypot(X + 0.5 - ex, Y + 0.5 - ey) / er;
                if (dd < 3) { double k = std::exp(-dd * dd * 0.7) * (0.55 + 0.45 * h3); AddPx(bits[(size_t)Y * W + X], (float)(255 * k), (float)(150 * k), (float)(40 * k)); } }
        }
    }
    // the words: "Loading" above the bar's left end, the share done above its right end
    int fh = std::max(14, (int)(bh * 1.9)), uu = std::max(1, H / 700);
    HFONT ft = MakeFont(LabelFace(), fh, true);
    SelectObject(dc, ft); SIZE sz; GetTextExtentPoint32A(dc, "Loading", 7, &sz);
    RECT lr = {(LONG)bx0, (LONG)(by - rad - bh * 0.6 - fh * 1.25), (LONG)bx0 + sz.cx + fh, (LONG)(by - rad - bh * 0.6)};
    GoldText("Loading", lr, ft, false, uu); DeleteObject(ft);
    char pc[16]; sprintf(pc, "%d%%", (int)lround(f * 100));
    HFONT fp = MakeFont("Georgia", (int)(fh * 0.8), true); SelectObject(dc, fp); GetTextExtentPoint32A(dc, pc, (int)strlen(pc), &sz);
    RECT pr = {(LONG)(bx0 + bw) - sz.cx - fh / 2, lr.top, (LONG)(bx0 + bw), lr.bottom};
    GoldText(pc, pr, fp, false, uu); DeleteObject(fp);
    {   // the revision, as on the title screen
        int rh = std::max(12, H / 42), u2 = std::max(1, H / 900);
        HFONT fr2 = MakeFont("Georgia", rh, true);
        RECT rr = {W - rh * 14, H - rh * 2, W - rh, H - rh / 2};
        const char* v = strstr(g_marker, " v"); GoldText(std::string("MM6 DX9") + (v ? v : ""), rr, fr2, false, u2); DeleteObject(fr2);
    }
}

// =============================== 8.34: Options (MM6 screen 2) and the party's quick reference (104)
// Options: drawn here from MM6's own settings (sound 0x6107E3, voices 0x6107E4, music 0x6107E5 - 0..9; walk sound
// 0x6107E8, show damage 0x6107EC; graphics detail 0x6107F0 - 0 high, 1 medium, 2 low; turn rate 0x6107F4 - 0x80 16x,
// 0x40 32x, 0 smooth); every control clicks the spot of MM6's own button for it (0x42D583 makes them: detail 0x83 at
// y 211, turn 0xB8 at y 261, walk sound 0xB9 y 293, damage 0xBB y 312, sound 0x6F / music 0x70 / voices 0xBA: arrows
// at x 262 and 438, the ten steps x 278..437, at y 161 / 212 / 262; Resume 0x71 at 261,292 194x37).
struct OpC { RECT r = {}; int mx = 0, my = 0; int kind = 0; int row = 0, idx = 0; };   // kind 0 button 1 choice 2 toggle 3 arrow 4 step
std::vector<OpC> opC; RECT opBoxL[4], opBoxR[3], opResume, opControls;
uint8_t RdU1(uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 1) ? 0 : *(volatile uint8_t*)(uintptr_t)a; }
void LayoutOP(int W, int H) {
    double u = H / 480.0; opC.clear();
    int top = (int)(150 * u), colW = (int)std::min(W * 0.40, 330 * u), gap = (int)(26 * u);
    int lx = W / 2 - gap / 2 - colW, rx = W / 2 + gap / 2;
    int boxH = (int)(64 * u), vg = (int)(14 * u);
    for (int i = 0; i < 4; i++) opBoxL[i] = RECT{lx, top + i * (boxH + vg), lx + colW, top + i * (boxH + vg) + boxH};
    for (int i = 0; i < 3; i++) opBoxR[i] = RECT{rx, top + i * (boxH + vg), rx + colW, top + i * (boxH + vg) + boxH};
    opControls = opBoxL[0];
    OpC c; c.r = opControls; c.mx = 130; c.my = 160; c.kind = 0; c.row = 0; opC.push_back(c);
    // detail and turn: three choices under a caption
    for (int row = 0; row < 2; row++) {
        RECT b = opBoxL[1 + row]; int ct = b.top + (b.bottom - b.top) / 2 + (int)(2 * u), cw = (b.right - b.left - (int)(16 * u)) / 3;
        for (int i = 0; i < 3; i++) { OpC q; q.r = RECT{b.left + (int)(8 * u) + i * cw, ct, b.left + (int)(8 * u) + (i + 1) * cw - (int)(4 * u), b.bottom - (int)(6 * u)};
            q.mx = 20 + 37 + i * 75; q.my = row == 0 ? 220 : 269; q.kind = 1; q.row = 1 + row; q.idx = i; opC.push_back(q); }
    }
    { RECT b = opBoxL[3]; int hh = (b.bottom - b.top) / 2;
      OpC q; q.r = RECT{b.left, b.top, b.right, b.top + hh}; q.mx = 130; q.my = 300; q.kind = 2; q.row = 3; q.idx = 0; opC.push_back(q);
      q.r = RECT{b.left, b.top + hh, b.right, b.bottom}; q.my = 319; q.idx = 1; opC.push_back(q); }
    static const int vy[3] = {169, 220, 270};
    for (int row = 0; row < 3; row++) {
        RECT b = opBoxR[row]; int ct = b.top + (b.bottom - b.top) / 2 + (int)(2 * u), bt = b.bottom - (int)(6 * u), aw = (int)(24 * u);
        OpC q; q.kind = 3; q.row = 4 + row; q.my = vy[row];
        q.r = RECT{b.left + (int)(8 * u), ct, b.left + (int)(8 * u) + aw, bt}; q.mx = 270; q.idx = 0; opC.push_back(q);
        q.r = RECT{b.right - (int)(8 * u) - aw, ct, b.right - (int)(8 * u), bt}; q.mx = 446; q.idx = 1; opC.push_back(q);
        int sl = b.left + (int)(14 * u) + aw, sr = b.right - (int)(14 * u) - aw, sw = (sr - sl) / 10;
        for (int i = 0; i < 10; i++) { OpC t; t.kind = 4; t.row = 4 + row; t.idx = i; t.my = vy[row]; t.mx = 278 + i * 16 + 8; t.r = RECT{sl + i * sw, ct, sl + (i + 1) * sw - (int)(2 * u), bt}; opC.push_back(t); }
    }
    opResume = RECT{rx, opBoxL[3].top, rx + colW, opBoxL[3].bottom};
    OpC q; q.r = opResume; q.mx = 358; q.my = 310; q.kind = 0; q.row = 9; opC.push_back(q);
}
int HoverOP() { POINT p = {hoverX, hoverY}; for (size_t i = 0; i < opC.size(); i++) if (PtInRect(&opC[i].r, p)) return (int)i; return -1; }
uint64_t KeyOP() {
    uint64_t k = (uint64_t)(HoverOP() + 2);
    k = k * 31 + RdU1(0x6107E3); k = k * 31 + RdU1(0x6107E4); k = k * 31 + RdU1(0x6107E5); k = k * 31 + (RdI4(0x6107E8) != 0);
    k = k * 31 + (RdI4(0x6107EC) != 0); k = k * 31 + RdU1(0x6107F0); k = k * 1031 + (uint32_t)RdI4(0x6107F4); return k;
}
void DrawOP(int W, int H) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    TitlePlate(W, u, uu, "Options", nullptr, (int)(26 * u), (int)(120 * u));
    int hot = HoverOP();
    HFONT fb = MakeFont(LabelFace(), (int)(34 * u), true), fc = MakeFont("Georgia", (int)(19 * u), true), fs = MakeFont("Georgia", (int)(17 * u), true);
    static const char* capL[3] = {"", "Graphics Detail", "Turn Rate"};
    static const char* capR[3] = {"Sound Volume", "Music Volume", "Voice Volume"};
    static const char* ch[2][3] = {{"Low", "Medium", "High"}, {"16x", "32x", "Smooth"}};
    for (int i = 1; i < 3; i++) { RECT b = opBoxL[i]; Plate(b.left, b.top, b.right, b.bottom, 0.8f, uu); RECT cr = {b.left, b.top + (int)(4 * u), b.right, b.top + (b.bottom - b.top) / 2}; GoldText(capL[i], cr, fc, false, uu); }
    { RECT b = opBoxL[3]; Plate(b.left, b.top, b.right, b.bottom, 0.8f, uu); }
    for (int i = 0; i < 3; i++) { RECT b = opBoxR[i]; Plate(b.left, b.top, b.right, b.bottom, 0.8f, uu); RECT cr = {b.left, b.top + (int)(4 * u), b.right, b.top + (b.bottom - b.top) / 2}; GoldText(capR[i], cr, fc, false, uu); }
    int detail = RdU1(0x6107F0), turn = RdI4(0x6107F4);
    int vol[3] = {RdU1(0x6107E3), RdU1(0x6107E5), RdU1(0x6107E4)};
    bool tog[2] = {RdI4(0x6107E8) != 0, RdI4(0x6107EC) != 0};
    for (size_t i = 0; i < opC.size(); i++) {
        const OpC& c = opC[i]; bool h = (int)i == hot; const RECT& r = c.r;
        if (c.kind == 0) { Plate(r.left, r.top, r.right, r.bottom, h ? 1.12f : 0.94f, uu); GoldText(c.row == 0 ? "Controls" : "Resume Game", r, fb, h, uu); }
        else if (c.kind == 1) {
            bool on = c.row == 1 ? (detail == 2 - c.idx) : (turn == (c.idx == 0 ? 0x80 : c.idx == 1 ? 0x40 : 0));
            if (on) Fill(r.left, r.top, r.right, r.bottom, RGB(96, 70, 26)); else if (h) Fill(r.left, r.top, r.right, r.bottom, RGB(60, 48, 30));
            GoldText(ch[c.row - 1][c.idx], r, fs, on || h, uu);
        } else if (c.kind == 2) {
            int bx = (int)(20 * u); RECT box = {r.left + (int)(10 * u), (r.top + r.bottom) / 2 - bx / 2, r.left + (int)(10 * u) + bx, (r.top + r.bottom) / 2 + bx / 2};
            if (h) Fill(r.left + 2, r.top + 2, r.right - 2, r.bottom - 2, RGB(60, 48, 30));
            Fill(box.left, box.top, box.right, box.bottom, RGB(24, 20, 14)); GoldFrame(box.left, box.top, box.right, box.bottom, 1);
            if (tog[c.idx]) { RECT ck = box; GoldText("x", ck, fc, true, uu); }
            RECT tr = {box.right + (int)(10 * u), r.top, r.right, r.bottom};
            SelectObject(dc, fs); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, h ? RGB(255, 232, 150) : RGB(236, 210, 150));
            DrawTextA(dc, c.idx == 0 ? "Walk Sound" : "Show Damage", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else if (c.kind == 3) { Plate(r.left, r.top, r.right, r.bottom, h ? 1.15f : 0.9f, uu); GoldText(c.idx == 0 ? "<" : ">", r, fs, h, uu); }
        else if (c.kind == 4) {
            int v = vol[c.row - 4]; bool lit = c.idx < v || (v > 0 && c.idx == v - 1) || (c.idx == 0 && v >= 1);
            lit = c.idx < v; int hh = (r.bottom - r.top) * (3 + c.idx) / 12;
            Fill(r.left, r.bottom - hh, r.right, r.bottom, lit ? (h ? RGB(255, 220, 120) : RGB(214, 170, 70)) : (h ? RGB(110, 96, 70) : RGB(58, 50, 38)));
        }
    }
    DeleteObject(fb); DeleteObject(fc); DeleteObject(fs);
}
// Quick reference: MM6's own words for it (caught from its text functions by the bridge script, with their places)
// laid out as a table - the row names, a column per hero, the reputation and fame line under it.
RECT qrBack; RECT cpBox; bool kcShown = false;

// =============================== Load (12) and Save (11)
// MM6's list in memory: count 0x5FB9B4, headers 0x5FB9B8 (100 each: name, then the place), files 0x5F883C (280 each),
// good flags 0x610444, the top row shown 0x6A5F68, the chosen one 0x6A5F6C. A row is chosen with action 165 (its
// row on MM6's page); choosing the chosen one again loads it (Load) or starts typing its name (Save) - MM6's own code.
RECT lsList, lsPrev, lsOk, lsBack, lsUp, lsDown, lsDel, lsName, lsAskBox, lsAskYes, lsAskNo; int lsRowH = 30, lsRows = 10, lsTop = 0, lsLastSel = -1;
std::vector<uint32_t> prevPx; int prevW = 0, prevH = 0, prevIdx = -2; std::string prevFile;
// (8.35: on Save MM6 keeps all 40 slots by their number - save000..save039, the empty ones too - and 0x5FB9B4 counts
//  only the saved ones (0x44E1C0): the list there is always the 40 slots, so empty slots are there to save into)
int LsCount() { if (RdI4(0x4BCDD8) == 11) return 40; int n = RdI4(0x5FB9B4); return n < 0 || n > 1000 ? 0 : n; }
std::string LsName(int i) {
    uint32_t a = 0x5FB9B8 + i * 100; if (IsBadReadPtr((void*)(uintptr_t)a, 100)) return "";
    char b[21] = {}; memcpy(b, (const void*)(uintptr_t)a, 20); return b;
}
std::string LsPlace(int i) {
    uint32_t a = 0x5FB9B8 + i * 100 + 20; if (IsBadReadPtr((void*)(uintptr_t)a, 20)) return "";
    char b[21] = {}; memcpy(b, (const void*)(uintptr_t)a, 20); for (char& c : b) if (c && (unsigned char)c < 32) c = 0; return b;
}
std::string LsFile(int i) {
    uint32_t a = 0x5F883C + i * 280; if (IsBadReadPtr((void*)(uintptr_t)a, 280)) return "";
    char b[281] = {}; memcpy(b, (const void*)(uintptr_t)a, 279); return b;
}
bool Typing() { return !IsBadReadPtr((void*)0x5F6E00, 0x180) && *(volatile int32_t*)0x5F6F74 != 0 && Screen() == 11; }
std::string TypedText() { char b[256] = {}; int n = *(volatile uint8_t*)0x5F6F71; memcpy(b, (const void*)0x5F6E70, std::min(n, 250)); return b; }

// the saved game's picture (image.pcx in its file - a LOD archive)
bool ReadFileAll(const std::string& p, std::vector<uint8_t>& d) {
    HANDLE f = CreateFileA(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD sz = GetFileSize(f, NULL), rd = 0;
    bool ok = sz != INVALID_FILE_SIZE && sz < 64u * 1024 * 1024;
    if (ok) { d.resize(sz); ok = ReadFile(f, d.data(), sz, &rd, NULL) && rd == sz; }
    CloseHandle(f); return ok;
}
template <class T> T G(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
bool LodFind(const std::vector<uint8_t>& d, const char* name, const uint8_t*& r, uint32_t& n) {
    if (d.size() < 0x120 || memcmp(d.data(), "LOD", 3)) return false;
    uint32_t base = G<uint32_t>(&d[0x110]), cnt = G<uint32_t>(&d[0x11C]);
    if (cnt > 100000 || base + (uint64_t)cnt * 32 > d.size()) return false;
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t* e = &d[base + (size_t)i * 32];
        if (_strnicmp((const char*)e, name, 16)) continue;
        uint32_t off = G<uint32_t>(e + 16), sz = G<uint32_t>(e + 20);
        if (base + (uint64_t)off + sz > d.size()) return false;
        r = &d[base + off]; n = sz; return true;
    }
    return false;
}
bool Pcx(const uint8_t* p, uint32_t n, std::vector<uint32_t>& out, int& w, int& h) {
    if (n < 128 || p[0] != 10 || p[2] != 1 || p[3] != 8) return false;
    w = G<uint16_t>(p + 8) - G<uint16_t>(p + 4) + 1; h = G<uint16_t>(p + 10) - G<uint16_t>(p + 6) + 1;
    int planes = p[65], bpl = G<uint16_t>(p + 66);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || (planes != 1 && planes != 3) || bpl < w) return false;
    std::vector<uint8_t> raw((size_t)bpl * planes * h);
    size_t k = 128, o = 0;
    while (o < raw.size() && k < n) { uint8_t c = p[k++]; if ((c & 0xC0) == 0xC0) { int cnt = c & 0x3F; if (k >= n) break; uint8_t v = p[k++]; while (cnt-- && o < raw.size()) raw[o++] = v; } else raw[o++] = c; }
    out.resize((size_t)w * h);
    if (planes == 3) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const uint8_t* L = &raw[(size_t)y * bpl * 3]; out[(size_t)y * w + x] = 0xFF000000u | L[x] << 16 | L[bpl + x] << 8 | L[2 * bpl + x]; } }
    else {
        if (n < 769 || p[n - 769] != 12) return false;
        const uint8_t* pal = p + n - 768;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint8_t i = raw[(size_t)y * bpl + x]; out[(size_t)y * w + x] = 0xFF000000u | pal[i * 3] << 16 | pal[i * 3 + 1] << 8 | pal[i * 3 + 2]; }
    }
    return true;
}
void LoadPreview(int idx) {
    std::string f = idx >= 0 ? LsFile(idx) : "";
    if (idx == prevIdx && f == prevFile) return;
    prevIdx = idx; prevFile = f; prevPx.clear(); prevW = prevH = 0;
    if (f.empty()) return;
    std::vector<std::string> paths = {f, ExeDirPath() + f, ExeDirPath() + "Saves\\" + f};
    std::vector<uint8_t> d;
    for (auto& p : paths) if (ReadFileAll(p, d)) break;
    const uint8_t* r; uint32_t n;
    if (!d.empty() && LodFind(d, "image.pcx", r, n)) Pcx(r, n, prevPx, prevW, prevH);
}
void LayoutLS(int W, int H) {
    double u = H / 480.0;
    int top = (int)(96 * u), bot = H - (int)(96 * u);
    lsList = RECT{(int)(W * 0.05), top, (int)(W * 0.47), bot};
    int pw = (int)(W * 0.42), ph = std::min(bot - top - (int)(70 * u), pw * 3 / 4); pw = ph * 4 / 3;
    int pl = (int)(W * 0.73) - pw / 2;
    lsPrev = RECT{pl, top, pl + pw, top + ph};
    lsRowH = std::max(12, (int)(26 * u));
    lsRows = std::max(3, (int)((lsList.bottom - lsList.top - 20 * u) / lsRowH));
    int bw = (int)(170 * u), bh = (int)(44 * u), by = H - (int)(76 * u);
    lsOk = RECT{W / 2 - bw - (int)(14 * u), by, W / 2 - (int)(14 * u), by + bh};
    lsBack = RECT{W / 2 + (int)(14 * u), by, W / 2 + (int)(14 * u) + bw, by + bh};
    lsDel = RECT{}; lsName = RECT{};
    if (Screen() == 11) {                                   // (8.36: Save, Name, Back)
        int g = (int)(28 * u), x0 = W / 2 - (3 * bw + 2 * g) / 2;
        lsOk = RECT{x0, by, x0 + bw, by + bh}; lsName = RECT{x0 + bw + g, by, x0 + 2 * bw + g, by + bh}; lsBack = RECT{x0 + 2 * (bw + g), by, x0 + 3 * bw + 2 * g, by + bh};
    }
    if (Screen() == 12) {                                   // (8.34: Load, Delete, Back - one row, the same plates)
        int g = (int)(28 * u), x0 = W / 2 - (3 * bw + 2 * g) / 2;
        lsOk = RECT{x0, by, x0 + bw, by + bh}; lsDel = RECT{x0 + bw + g, by, x0 + 2 * bw + g, by + bh}; lsBack = RECT{x0 + 2 * (bw + g), by, x0 + 3 * bw + 2 * g, by + bh};
    }
    { int aw2 = (int)(330 * u), ah2 = (int)(150 * u); lsAskBox = RECT{W / 2 - aw2 / 2, H / 2 - ah2 / 2, W / 2 + aw2 / 2, H / 2 + ah2 / 2};
      int qb = (int)(120 * u), qh = (int)(38 * u), qy = lsAskBox.bottom - qh - (int)(16 * u);
      lsAskYes = RECT{W / 2 - qb - (int)(10 * u), qy, W / 2 - (int)(10 * u), qy + qh}; lsAskNo = RECT{W / 2 + (int)(10 * u), qy, W / 2 + (int)(10 * u) + qb, qy + qh}; }
    int aw = (int)(30 * u);
    lsUp = RECT{lsList.right + (int)(6 * u), lsList.top, lsList.right + (int)(6 * u) + aw, lsList.top + aw};
    lsDown = RECT{lsUp.left, lsList.bottom - aw, lsUp.right, lsList.bottom};
}
int RowAt(POINT p) {
    double u = bmH / 480.0;
    if (!PtInRect(&lsList, p)) return -1;
    int r = (int)((p.y - lsList.top - 10 * u) / lsRowH);
    if (r < 0 || r >= lsRows) return -1;
    int i = lsTop + r; return i < LsCount() ? i : -1;
}
void FollowSel() {
    int n = LsCount(), sel = RdI4(0x6A5F6C);
    if (sel != lsLastSel && sel >= 0 && sel < n) { if (sel < lsTop) lsTop = sel; if (sel >= lsTop + lsRows) lsTop = sel - lsRows + 1; lsLastSel = sel; }
    lsTop = std::max(0, std::min(lsTop, std::max(0, n - lsRows)));
}
void DrawLS(int W, int H, bool save) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    TitlePlate(W, u, uu, save ? "Save Game" : "Load Game", nullptr, (int)(18 * u), (int)(80 * u));
    // the list
    Plate(lsList.left, lsList.top, lsList.right, lsList.bottom, 0.62f, uu);
    int n = LsCount(), sel = RdI4(0x6A5F6C); POINT hp = {hoverX, hoverY}; int hov = RowAt(hp);
    HFONT fr = MakeFont("Georgia", (int)(lsRowH * 0.7), true);
    SelectObject(dc, fr);
    for (int r = 0; r < lsRows; r++) {
        int i = lsTop + r; if (i >= n) break;
        RECT rr = {lsList.left + (int)(10 * u), lsList.top + (int)(10 * u) + r * lsRowH, lsList.right - (int)(10 * u), lsList.top + (int)(10 * u) + (r + 1) * lsRowH};
        if (i == sel) Fill(rr.left, rr.top, rr.right, rr.bottom, RGB(96, 70, 26));
        else if (i == hov) Fill(rr.left, rr.top, rr.right, rr.bottom, RGB(60, 48, 30));
        std::string nm = (i == sel && Typing()) ? TypedText() + "_" : LsName(i);
        if (nm.empty()) nm = "Empty";
        RECT tr = rr; tr.left += (int)(8 * u);
        SetTextColor(dc, RGB(10, 8, 4)); RECT sr = tr; OffsetRect(&sr, uu, uu); DrawTextA(dc, nm.c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SetTextColor(dc, i == sel ? RGB(255, 232, 150) : RGB(236, 226, 200)); DrawTextA(dc, nm.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    DeleteObject(fr);
    // scroll arrows
    HFONT fa = MakeFont("Georgia", (int)(22 * u), true);
    Plate(lsUp.left, lsUp.top, lsUp.right, lsUp.bottom, PtInRect(&lsUp, hp) ? 1.12f : 0.9f, uu); GoldText("\x5E", lsUp, fa, false, uu);
    Plate(lsDown.left, lsDown.top, lsDown.right, lsDown.bottom, PtInRect(&lsDown, hp) ? 1.12f : 0.9f, uu); GoldText("v", lsDown, fa, false, uu);
    DeleteObject(fa);
    // the picture and the details
    Plate(lsPrev.left - (int)(6 * u), lsPrev.top - (int)(6 * u), lsPrev.right + (int)(6 * u), lsPrev.bottom + (int)(6 * u), 0.5f, uu);
    LoadPreview(sel >= 0 && sel < n ? sel : -1);
    GdiFlush();
    if (!prevPx.empty()) {
        BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = prevW; bi.bmiHeader.biHeight = -prevH; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
        StretchDIBits(dc, lsPrev.left, lsPrev.top, lsPrev.right - lsPrev.left, lsPrev.bottom - lsPrev.top, 0, 0, prevW, prevH, prevPx.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    }
    if (sel >= 0 && sel < n) {
        HFONT fi = MakeFont("Georgia", (int)(20 * u), true);
        RECT r1 = {lsPrev.left, lsPrev.bottom + (int)(12 * u), lsPrev.right, lsPrev.bottom + (int)(40 * u)};
        GoldText(LsName(sel).empty() ? "Empty" : LsName(sel), r1, fi, false, uu);
        RECT r2 = {lsPrev.left, r1.bottom, lsPrev.right, r1.bottom + (int)(28 * u)};
        GoldText(LsPlace(sel), r2, fi, false, uu);
        DeleteObject(fi);
    }
    // the buttons
    HFONT fb = MakeFont(LabelFace(), (int)(30 * u), true);
    Plate(lsOk.left, lsOk.top, lsOk.right, lsOk.bottom, PtInRect(&lsOk, hp) ? 1.12f : 0.94f, uu); GoldText(save ? "Save" : "Load", lsOk, fb, PtInRect(&lsOk, hp), uu);
    Plate(lsBack.left, lsBack.top, lsBack.right, lsBack.bottom, PtInRect(&lsBack, hp) ? 1.12f : 0.94f, uu); GoldText("Back", lsBack, fb, PtInRect(&lsBack, hp), uu);
    if (save && lsName.right > lsName.left) {           // (8.36: naming the chosen slot - MM6's own typing, started for it)
        bool can = sel >= 0 && sel < n;
        Plate(lsName.left, lsName.top, lsName.right, lsName.bottom, !can ? 0.7f : PtInRect(&lsName, hp) ? 1.12f : 0.94f, uu); GoldText(Typing() ? "Typing..." : "Name", lsName, fb, can && PtInRect(&lsName, hp), uu);
        HFONT fk = MakeFont("Georgia", (int)(15 * u), true);
        RECT kr = {lsList.left, lsList.top - (int)(17 * u), lsList.right, lsList.top - (int)(1 * u)};
        GoldText(Typing() ? "Type the name - Enter saves, Esc stops" : "Choose a slot, then Name (or click it again) to name it", kr, fk, false, uu); DeleteObject(fk);
    }
    bool canDel = !save && lsDel.right > lsDel.left && n > 0 && sel >= 0 && sel < n;
    if (lsDel.right > lsDel.left && !save) {
        Plate(lsDel.left, lsDel.top, lsDel.right, lsDel.bottom, !canDel ? 0.7f : PtInRect(&lsDel, hp) ? 1.12f : 0.94f, uu); GoldText("Delete", lsDel, fb, canDel && PtInRect(&lsDel, hp), uu);
        // (9.43: no "(Del)" under it - just the marble button)
    }
    DeleteObject(fb);
    std::string askName;
    if (!save && SaveDel_Asking(askName)) {               // (8.34: the question on the screen itself, no window of its own)
        GdiFlush(); for (size_t i = 0, nn = (size_t)W * H; i < nn; i++) { uint32_t c = bits[i]; bits[i] = (c >> 1) & 0x7F7F7F; }   // (the screen dimmed under it)
        Plate(lsAskBox.left, lsAskBox.top, lsAskBox.right, lsAskBox.bottom, 1.0f, uu);
        HFONT f1 = MakeFont(LabelFace(), (int)(26 * u), true), f2 = MakeFont("Georgia", (int)(18 * u), true), f3 = MakeFont("Georgia", (int)(14 * u), false);
        RECT t1 = {lsAskBox.left, lsAskBox.top + (int)(12 * u), lsAskBox.right, lsAskBox.top + (int)(44 * u)}; GoldText("Delete this saved game?", t1, f1, false, uu);
        RECT t2 = {lsAskBox.left + (int)(12 * u), t1.bottom, lsAskBox.right - (int)(12 * u), t1.bottom + (int)(26 * u)}; GoldText("\"" + askName + "\"", t2, f2, true, uu);
        RECT t3 = {lsAskBox.left, t2.bottom, lsAskBox.right, t2.bottom + (int)(20 * u)}; GoldText("It goes to the Recycle Bin.", t3, f3, false, uu);
        bool pad = Pad_InUse();
        Plate(lsAskYes.left, lsAskYes.top, lsAskYes.right, lsAskYes.bottom, PtInRect(&lsAskYes, hp) ? 1.12f : 0.94f, uu); GoldText(pad ? "Delete (A)" : "Delete", lsAskYes, f2, PtInRect(&lsAskYes, hp), uu);
        Plate(lsAskNo.left, lsAskNo.top, lsAskNo.right, lsAskNo.bottom, PtInRect(&lsAskNo, hp) ? 1.12f : 0.94f, uu); GoldText(pad ? "Keep (B)" : "Keep", lsAskNo, f2, PtInRect(&lsAskNo, hp), uu);
        DeleteObject(f1); DeleteObject(f2); DeleteObject(f3);
    }
}
// a row of the list clicked: MM6's page moved so the row is on it, then MM6 chooses it (as a click on that row)
void ChooseRow(int i) {
    int n = LsCount(); if (i < 0 || i >= n) return;
    int page = std::max(1, Mm6CountButtons(165));
    int top = RdI4(0x6A5F68);
    if (i < top || i >= top + page) { top = std::max(0, std::min(i, n - page)); *(volatile int32_t*)0x6A5F68 = top; }
    Mm6Queue(165, i - top);
    Diag("Wide menus: %s - row %d chosen (\"%s\"; MM6's page from %d, its row %d)", Screen() == 11 ? "Save" : "Load", i, LsName(i).c_str(), top, i - top);
}
// =============================== MM6's interface screens (character pages, houses and shops, conversations, chests)
// They are MM6's own screen in two parts: the top (0,0 - 640,352: the page / the house's picture and its right-hand
// panel - together almost exactly the shape of a 16:9 window) and the bottom band (the portraits and the status
// line). The top fills the window's width as far as its height allows, the band is laid under it, both scaled the
// same both ways, the rest new marble; every point maps back to the same spot of MM6's screen, so everything - the
// inventory and dragging items, the shop's shelves, the topics - is MM6's own and works as it does.
RECT spTop, spBot; double spK1 = 1, spK2 = 1;
const int SP_SPLIT = 352;
bool SplitScreen(int s) { return s == 4 || s == 7 || s == 10 || s == 13 || s == 15; }
// 8.05: houses, shops and conversations (13, 4) laid out anew: the house's picture (MM6's view - the shop's shelves, the
//  person's face, their words) large on the left, MM6's right-hand panel taken apart - every button of it (the people,
//  the topics, Exit) on its own gold-framed marble plate down the right, as large as fits - and the portraits band
//  under them. Each part maps back to its own spot of MM6's screen, so MM6 does what it always does.
static std::vector<uint16_t> gameSnap; static DWORD gameSnapAt = 0; static bool gameSnapLit = false;   // (8.33)
bool HouseScreen(int s) { return s == 13 || s == 4 || s == 5 || s == 18 || s == 3 || s == 8 || s == 19 || s == 22; }   // (8.32: MM6's messages)   // (8.22: Rest, MM6's questions)
RECT hsContent, hsBand; double hsKc = 1, hsKb = 1;
struct HsPlate { RECT src, dst; bool click = true; std::string text; bool piece = true; POINT mp = {-1, -1}; bool leave = false; bool esc = false; std::string icon; int cmd = -1; bool dim = false; }; std::vector<HsPlate> hsPlates; SRWLOCK hsLock = SRWLOCK_INIT;
void LayoutHouse(int W, int H, const std::vector<RECT>& btn) {
    double u = H / 480.0;
    int hb = (int)(H * 0.16), ht = H - hb - (int)(8 * u), m = (int)(10 * u);
    hsKc = std::min((ht - 2 * m) / 344.0, (W * 0.68) / 460.0);
    hsContent = RECT{m, m, m + (int)(460 * hsKc), m + (int)(344 * hsKc)};
    hsKb = std::min(W / 640.0, hb / 128.0);
    int bw = (int)(640 * hsKb), bh = (int)(128 * hsKb);
    hsBand = RECT{(W - bw) / 2, H - bh - (int)(4 * u), (W - bw) / 2 + bw, H - (int)(4 * u)};
    std::vector<HsPlate> plates;
    int colL = hsContent.right + 3 * m, colR = W - m, colW = colR - colL, top = m, bot = hsBand.top - m;
    if (colW < 40) { AcquireSRWLockExclusive(&hsLock); hsPlates.swap(plates); ReleaseSRWLockExclusive(&hsLock); return; }
    // the panel's head (the person's face and name - the name is no button) as one plate, then every button below it
    std::vector<RECT> parts;
    int split = 352; for (auto& r : btn) if (r.right - r.left >= 90) split = std::min<int>(split, r.top);
    if (split > 24 && split < 352) parts.push_back(RECT{468, 0, 640, split - 2});
    for (auto& r : btn) if (r.top >= split - 4 || split >= 352) parts.push_back(r);
    if (parts.empty()) parts.push_back(RECT{468, 0, 640, 352});
    const std::vector<RECT>& btn2 = parts;
    int maxW = 1, sumH = 0; for (auto& r : btn2) { maxW = std::max<int>(maxW, r.right - r.left); sumH += r.bottom - r.top; }
    int pad = (int)(8 * u), gap = (int)(6 * u);
    double k = std::min((colW - 2.0 * pad) / maxW, (bot - top - (double)btn2.size() * (2 * pad + gap)) / std::max(1, sumH));
    k = std::max(0.5, std::min(k, hsKc * 1.6));
    int y = top;
    for (auto& r : btn2) {
        int w = (int)((r.right - r.left) * k), h = (int)((r.bottom - r.top) * k);
        int pl = colL + (colW - w) / 2 - pad;
        { HsPlate hp; hp.src = r; hp.dst = RECT{pl, y, pl + w + 2 * pad, y + h + 2 * pad}; plates.push_back(hp); }
        y += h + 2 * pad + gap;
    }
    AcquireSRWLockExclusive(&hsLock); hsPlates.swap(plates); ReleaseSRWLockExclusive(&hsLock);
}
// MM6's 640x480 frame, the source rectangle s scaled into d (bilinear)
void PieceRect(const uint16_t* fr, RECT s, RECT d) {
    int dw = d.right - d.left, dh = d.bottom - d.top, sw = s.right - s.left, sh = s.bottom - s.top;
    if (dw <= 0 || dh <= 0 || sw <= 1 || sh <= 1) return;
    for (int y = 0; y < dh; y++) {
        int Y = d.top + y; if (Y < 0 || Y >= bmH) continue;
        double sy = s.top + (y + 0.5) * sh / dh - 0.5; if (sy < s.top) sy = s.top;
        int j = std::min((int)s.bottom - 2, (int)sy); int fy = (int)((sy - j) * 256);
        const uint16_t* r0 = fr + (size_t)j * 640; const uint16_t* r1 = r0 + 640;
        uint32_t* o = bits + (size_t)Y * bmW;
        for (int x = 0; x < dw; x++) {
            int X = d.left + x; if (X < 0 || X >= bmW) continue;
            double sx = s.left + (x + 0.5) * sw / dw - 0.5; if (sx < s.left) sx = s.left;
            int i = std::min((int)s.right - 2, (int)sx); int f = (int)((sx - i) * 256);
            uint32_t a = 0, b = 0, c = 0, e = 0;
            auto C = [](uint16_t v) { uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, bb = v & 31; return ((r << 3) | (r >> 2)) << 16 | ((g << 2) | (g >> 4)) << 8 | ((bb << 3) | (bb >> 2)); };
            a = C(r0[i]); b = C(r0[i + 1]); c = C(r1[i]); e = C(r1[i + 1]);
            uint32_t out = 0xFF000000u;
            for (int kk = 0; kk < 24; kk += 8) {
                int va = (a >> kk) & 255, vb = (b >> kk) & 255, vc = (c >> kk) & 255, ve = (e >> kk) & 255;
                int t = va * (256 - f) + vb * f, bo = vc * (256 - f) + ve * f;
                out |= (uint32_t)((t * (256 - fy) + bo * fy) >> 16) << kk;
            }
            o[X] = (out & 0xFFFFFF) ? out : 0xFF010101u;
        }
    }
}
void DrawHouse(int W, int H, const uint16_t* fr) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    GoldFrame(hsContent.left - 4 * uu, hsContent.top - 4 * uu, hsContent.right + 4 * uu, hsContent.bottom + 4 * uu, uu);
    GoldFrame(hsBand.left - 3 * uu, hsBand.top - 3 * uu, hsBand.right + 3 * uu, hsBand.bottom + 3 * uu, uu);
    POINT hp = {hoverX, hoverY};
    for (auto& p : hsPlates) Plate(p.dst.left, p.dst.top, p.dst.right, p.dst.bottom, PtInRect(&p.dst, hp) ? 1.15f : 0.7f, uu);
    GdiFlush();
    PieceRect(fr, RECT{8, 8, 468, 352}, hsContent);
    PieceRect(fr, RECT{0, 352, 640, 480}, hsBand);
    int pad = (int)(8 * u);
    for (auto& p : hsPlates) PieceRect(fr, p.src, RECT{p.dst.left + pad, p.dst.top + pad, p.dst.right - pad, p.dst.bottom - pad});
}
// ---- 8.07: the right-hand panel drawn anew from MM6's own data (the bridge script: MM6DX9_HouseBuf) - MM6's own
// words (captions with their prices, names, titles, messages: caught from its text functions with their places) on
// new gold-framed plates, the person's portrait from MM6's icons.lod, and every plate tied to MM6's own button under
// it. A button without words (a person's face, a picture button) stays MM6's own piece on its plate.
struct HsText { int x = 0, y = 0, h = 12; std::string s; };
// one row of the redrawn panel: MM6's words with the spot of MM6's screen to click, or a button without words
// (a face to choose: MM6's own piece) or MM6's exit button (drawn as "Leave")
struct HsItem { std::string text; RECT src = {}; POINT mp = {-1, -1}; int kind = 0; int pic = 0; std::string icon; int cmd = -1; bool dim = false; };   // 0 words, 1 piece, 2 leave
struct HsHero { std::string name, cond; int face = 0, hp = 0, fhp = 0, sp = 0, fsp = 0; bool cur = false; };
struct HsPerson { int pic = 0; std::string name, alt; };
struct HsGood { int slot = 0, value = 0, equip = -1; std::string pic, name; };
struct HsBag { int x = 0, y = 0, w = 1, h = 1, value = 0; bool broken = false, ident = true; std::string pic, name; };
struct HsRaw { int a = 0, p = 0, layer = 0; RECT r = {}; };
struct HsSpell { int slot = 0, id = 0, cost = 0; bool known = false; std::string name; };
struct HsData { int sbPage = -1, sbQuick = 0; int sbCount[9] = {}; std::vector<HsSpell> spells; int infoPage = -1; std::vector<std::string> quests, notes; std::string mapName; std::string hName, oName, oTitle; int oPic = 0; int hour = -1, minute = 0, day = 0, month = 0, year = 0; std::vector<HsRaw> raw; std::vector<HsText> qr; std::vector<HsGood> goods; std::vector<HsBag> bag; int house = -1; std::string speech; int speechTop = 9999; int screen = -1, hscreen = -9, pic = 0, gold = 0, food = 0; std::vector<HsItem> items; std::vector<HsText> free; std::vector<HsHero> party; std::vector<HsPerson> people; };
HsData hsD; int hsSeq = -1; DWORD hsAt = 0; RECT scPlace = {};
std::vector<std::string> SplitT(const std::string& s, char c) { std::vector<std::string> o; size_t a = 0; for (;;) { size_t b = s.find(c, a); o.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; } return o; }
std::string Trim(std::string s) { while (!s.empty() && (s.back() == ' ' || s.back() == '\n')) s.pop_back(); size_t i = 0; while (i < s.size() && (s[i] == ' ' || s[i] == '\n')) i++; return s.substr(i); }
long Area(const RECT& r) { return (long)(r.right - r.left) * (r.bottom - r.top); }
// 8.38: nobody chosen yet - the house's owner's face: the person with the owner's name (the town hall's Janice is one
//  of its people, not MM6's shop keeper), the owner picture, else the first person
int OwnerFacePic() {
    if (!hsD.oName.empty()) for (auto& q : hsD.people) if (q.name == hsD.oName) return q.pic;
    if (hsD.oPic > 0) return hsD.oPic;
    return hsD.people.empty() ? 0 : hsD.people[0].pic;
}
// 8.37: the words MM6 writes on or just under a face button (the person's name)
static std::string FaceName(const std::vector<HsText>& t, const RECT& b) {
    std::string best; int bestD = 9999;
    for (auto& x : t) {
        int cy = x.y + x.h / 2, cx = x.x + 10;
        if (cx < b.left - 50 || cx > b.right + 12) continue;   // (MM6 centres the names: their x is left of the face)
        if (cy < b.top + (b.bottom - b.top) / 2 || cy > b.bottom + 18) continue;
        int dd = abs(cy - b.bottom); if (dd < bestD && x.s.size() >= 2 && x.s.size() <= 40) { bestD = dd; best = x.s; }
    }
    return best;
}
bool HsRead() {
    std::string t; int seq;
    if (Gfx_HouseData(t, seq) && seq != hsSeq) {
        hsSeq = seq; hsAt = GetTickCount();
        HsData d; std::vector<HsText> texts, speech, msgT; std::vector<RECT> btn;
        for (auto& line : SplitT(t, '\n')) {
            auto f = SplitT(line, '\t');
            if (f[0] == "S" && f.size() >= 5) { d.screen = atoi(f[1].c_str()); d.hscreen = atoi(f[2].c_str()); d.pic = atoi(f[3].c_str()); d.house = f.size() >= 6 ? atoi(f[5].c_str()) : -1; }
            else if (f[0] == "Y" && f.size() >= 10) { HsHero h; h.name = f[2]; h.face = atoi(f[3].c_str()); h.hp = atoi(f[4].c_str()); h.fhp = atoi(f[5].c_str()); h.sp = atoi(f[6].c_str()); h.fsp = atoi(f[7].c_str()); h.cond = f[8]; h.cur = atoi(f[9].c_str()) != 0; d.party.push_back(h); }
            else if (f[0] == "V" && f.size() >= 5) { HsGood g; g.slot = atoi(f[1].c_str()); g.pic = f[2]; g.name = f[3]; g.value = atoi(f[4].c_str()); g.equip = f.size() >= 6 ? atoi(f[5].c_str()) : -1; d.goods.push_back(g); }
            else if (f[0] == "W" && f.size() >= 10) { HsBag b; b.x = atoi(f[1].c_str()); b.y = atoi(f[2].c_str()); b.w = std::max(1, atoi(f[3].c_str())); b.h = std::max(1, atoi(f[4].c_str())); b.pic = f[5]; b.name = f[6]; b.broken = f[7] == "1"; b.ident = f[8] == "1"; b.value = atoi(f[9].c_str()); d.bag.push_back(b); }
            else if (f[0] == "Z" && f.size() >= 3) { d.sbPage = atoi(f[1].c_str()); d.sbQuick = atoi(f[2].c_str()); }
            else if (f[0] == "P2" && f.size() >= 3) { int sc = atoi(f[1].c_str()); if (sc >= 0 && sc < 9) d.sbCount[sc] = atoi(f[2].c_str()); }
            else if (f[0] == "L" && f.size() >= 6) { HsSpell sp; sp.slot = atoi(f[1].c_str()); sp.id = atoi(f[2].c_str()); sp.name = f[3]; sp.cost = atoi(f[4].c_str()); sp.known = f[5] == "1"; d.spells.push_back(sp); }
            else if (f[0] == "X" && f.size() >= 2) d.infoPage = atoi(f[1].c_str());
            else if (f[0] == "K" && f.size() >= 2) d.quests.push_back(f[1]);
            else if (f[0] == "U" && f.size() >= 2) d.notes.push_back(f[1]);
            else if (f[0] == "M" && f.size() >= 2) d.mapName = f[1];
            else if (f[0] == "Q" && f.size() >= 4) { d.hName = f[1]; d.oName = f[2]; d.oTitle = f[3]; if (f.size() >= 5) d.oPic = atoi(f[4].c_str()); }
            else if (f[0] == "R" && f.size() >= 6) { d.hour = atoi(f[1].c_str()); d.minute = atoi(f[2].c_str()); d.day = atoi(f[3].c_str()); d.month = atoi(f[4].c_str()); d.year = atoi(f[5].c_str()); }
            else if (f[0] == "G" && f.size() >= 3) { d.gold = atoi(f[1].c_str()); d.food = atoi(f[2].c_str()); }
            else if (f[0] == "N" && f.size() >= 3) { HsPerson q; q.pic = atoi(f[1].c_str()); q.name = f[2]; if (f.size() >= 4) q.alt = f[3]; d.people.push_back(q); }
            else if (f[0] == "B" && f.size() >= 9) {
                int x = atoi(f[4].c_str()), y = atoi(f[5].c_str()), w = atoi(f[6].c_str()), h = atoi(f[7].c_str()), sh = atoi(f[8].c_str());
                if (w <= 0) continue;
                RECT r = sh == 2 ? RECT{x - w, y - w, x + w, y + w} : RECT{x, y, x + w, y + h};
                { HsRaw rw; rw.a = atoi(f[2].c_str()); rw.p = atoi(f[3].c_str()); rw.layer = atoi(f[1].c_str()); rw.r = r; d.raw.push_back(rw); }
                int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
                if (cx < 468 || cx >= 640 || cy < 0 || cy >= 352 || r.right - r.left >= 200 || r.bottom - r.top >= 360) continue;
                r.left = std::max<LONG>(468, r.left); r.top = std::max<LONG>(0, r.top); r.right = std::min<LONG>(640, r.right); r.bottom = std::min<LONG>(352, r.bottom);
                bool dup = false; for (auto& o : btn) if (EqualRect(&o, &r)) dup = true;
                if (!dup && btn.size() < 32) btn.push_back(r);
            } else if (f[0] == "T" && f.size() >= 9) {
                HsText x; x.x = atoi(f[2].c_str()); x.y = atoi(f[3].c_str()); x.h = std::max(6, atoi(f[4].c_str()));
                int dx = atoi(f[6].c_str());
                std::string s; for (size_t i = 8; i < f.size(); i++) { if (i > 8) s += ' '; s += f[i]; }
                s = s.substr(0, s.find('\0'));
                if ((d.screen == 21 || d.screen == 2) && !Trim(s).empty() && x.y >= 0 && x.y < 480) { HsText q = x; q.s = Trim(s); d.qr.push_back(q); continue; }   // (8.41: Create Party - every line, the whole page)
                if (Trim(s).empty() || x.y < 0 || x.y >= 352) continue;
                if (d.screen == 104) {                             // (8.34: the quick reference - every line with its place)
                    auto ls = SplitT(s, '\v'); int k2 = 0;
                    for (auto& l : ls) { std::string t2 = Trim(l); if (!t2.empty()) { HsText q = x; q.s = t2; q.y = x.y + k2 * std::max(8, x.h - 3); d.qr.push_back(q); } k2++; }
                    continue;
                }
                if (d.screen == 19 || d.screen == 22) {           // (8.32: a message - every line kept with its place)
                    std::string t2 = s; for (char& c : t2) if (c == '\v') c = ' '; t2 = Trim(t2);
                    if (!t2.empty()) { HsText q = x; q.s = t2; msgT.push_back(q); }
                    continue;
                }
                bool scene = x.x < 462 && dx < 462;
                // 8.12: MM6 writes a list of topics in ONE call, blank lines between them (the tavern's four came out as
                //  one row): each part between blank lines is a topic of its own, at its own line of MM6's screen
                std::vector<std::string> parts; std::vector<int> lineAt; { std::string cur; int ln = 0, start = 0;
                    auto flush = [&]() { std::string t2 = cur; for (char& c : t2) if (c == '\v') c = ' '; t2 = Trim(t2); if (!t2.empty()) { parts.push_back(t2); lineAt.push_back(start); } cur.clear(); };
                    size_t i = 0; std::vector<std::string> ls = SplitT(s, '\v');
                    for (auto& l : ls) { if (Trim(l).empty()) { flush(); start = ln + 1; } else { if (cur.empty()) start = ln; else cur += '\v'; cur += l; } ln++; (void)i; }
                    flush(); }
                if (scene) {                                   // (8.11: words over the scene - what the person says - go to the panel)
                    if (x.y >= 8 && x.x >= 0) { HsText q = x; q.s.clear(); for (auto& pp : parts) { if (!q.s.empty()) q.s += "\n\n"; q.s += pp; } speech.push_back(q); }
                    continue;
                }
                for (size_t i = 0; i < parts.size(); i++) { HsText q = x; q.s = parts[i]; q.y = x.y + lineAt[i] * std::max(8, x.h - 3); q.x = x.x; texts.push_back(q); }
            }
        }
        std::sort(speech.begin(), speech.end(), [](const HsText& a, const HsText& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
        for (auto& x : speech) { if (!d.speech.empty()) d.speech += " "; d.speech += x.s; d.speechTop = std::min(d.speechTop, x.y); }
        // 8.22: Rest (5) and MM6's "Enter ...?" (18) built from MM6's own buttons by their actions - MM6's words where it
        //  writes them, the rest of the page drawn here
        bool generic = d.screen == 5 || d.screen == 18 || d.screen == 3 || d.screen == 8 || d.screen == 19 || d.screen == 22;
        if (d.screen == 19 || d.screen == 22) {            // (8.32: MM6's messages - its words on the panel, its buttons as rows)
            d.speech.clear(); d.free.clear();
            std::vector<bool> used(msgT.size(), false);
            int top = 0; for (auto& rw : d.raw) top = std::max(top, rw.layer);   // (the message's own dialog: the last one opened)
            for (auto& rw : d.raw) {
                if (rw.layer != top) continue;
                LONG bw = rw.r.right - rw.r.left, bh = rw.r.bottom - rw.r.top;
                if (bw <= 0 || bh <= 0 || bw >= 400 || bh >= 300) continue;      // (an area over the whole screen: a click anywhere)
                std::string lab;
                for (size_t i = 0; i < msgT.size(); i++) {
                    POINT c = {msgT[i].x + 4, msgT[i].y + msgT[i].h / 2};
                    if (!used[i] && PtInRect(&rw.r, c)) { if (!lab.empty()) lab += " "; lab += msgT[i].s; used[i] = true; }
                }
                bool dup = false; for (auto& it : d.items) if (EqualRect(&it.src, &rw.r)) dup = true;
                if (dup) continue;
                HsItem it; it.src = rw.r; it.mp = POINT{(rw.r.left + rw.r.right) / 2, (rw.r.top + rw.r.bottom) / 2};
                it.text = lab.empty() ? "OK" : lab;
                d.items.push_back(it);
            }
            std::vector<HsText> rest; for (size_t i = 0; i < msgT.size(); i++) if (!used[i]) rest.push_back(msgT[i]);
            std::sort(rest.begin(), rest.end(), [](const HsText& a2, const HsText& b2) { return a2.y != b2.y ? a2.y < b2.y : a2.x < b2.x; });
            HsText t1; t1.s = d.screen == 22 ? "Game" : "Message";
            size_t from = 0;
            if (rest.size() >= 2 && rest[0].s.size() <= 40) { t1.s = rest[0].s; from = 1; }
            d.free.push_back(t1);
            for (size_t i = from; i < rest.size(); i++) { if (!d.speech.empty()) d.speech += (rest[i].y - rest[i - 1].y > rest[i].h * 2 ? "\n\n" : " "); d.speech += rest[i].s; }
            if (d.speech.empty() && from == 0 && !rest.empty()) d.speech = rest[0].s;
        }
        if (d.screen == 8) {                               // (8.26: the spell book - the schools, MM6's own cast / quick spell buttons)
            static const char* schools[9] = {"Fire", "Air", "Water", "Earth", "Spirit", "Mind", "Body", "Light", "Dark"};
            static const char* pre[9] = {"FIRE", "AIR", "WTR", "EARTH", "SPRT", "MIND", "BODY", "LITE", "DARK"};
            d.speech.clear(); d.free.clear(); HsText t1; t1.s = d.sbPage >= 0 && d.sbPage < 9 ? std::string(schools[d.sbPage]) + " Magic" : "Spell Book"; d.free.push_back(t1);
            for (int sc = 0; sc < 9; sc++) if (d.sbCount[sc] > 0 || sc == d.sbPage) {
                HsItem it; it.text = std::string(schools[sc]) + (sc == d.sbPage ? "  (open)" : ""); it.icon = "ge:Journal-School-" + std::to_string(sc + 1) + ".r565|" + std::string(pre[sc]) + "000"; it.cmd = sc; it.dim = sc == d.sbPage; d.items.push_back(it); }   // (8.64: the Enhancer's school medallion, else MM6's)
            for (auto& rw : d.raw) if (rw.a == 88 && rw.p == 2) { HsItem it; it.text = "Set as Quick Spell"; it.src = rw.r; it.mp = POINT{(rw.r.left + rw.r.right) / 2, (rw.r.top + rw.r.bottom) / 2}; d.items.push_back(it); }
            for (auto& rw : d.raw) if (rw.a == 88 && rw.p == 0) { HsItem it; it.text = "Cast Spell"; it.src = rw.r; it.mp = POINT{(rw.r.left + rw.r.right) / 2, (rw.r.top + rw.r.bottom) / 2}; d.items.push_back(it); }
            for (auto& rw : d.raw) if (rw.a == 113) { HsItem it; it.kind = 2; it.text = "Leave"; it.src = rw.r; it.mp = POINT{(rw.r.left + rw.r.right) / 2, (rw.r.top + rw.r.bottom) / 2}; d.items.push_back(it); break; }
        }
        if (d.screen == 3) {                               // (8.26: MM6's Info screen - quests, auto notes, map, calendar)
            d.speech.clear(); d.free.clear(); HsText t1;
            t1.s = d.infoPage == 200 ? "Current Quests" : d.infoPage == 201 ? "Auto Notes" : d.infoPage == 202 ? (d.mapName.empty() ? std::string("Map") : d.mapName) : d.infoPage == 203 ? "Calendar" : d.infoPage == 224 ? "History" : "Notes";
            d.free.push_back(t1);
            for (auto& rw : d.raw) if (rw.a == 113) { HsItem it; it.kind = 2; it.text = "Leave"; it.src = rw.r; it.mp = POINT{(rw.r.left + rw.r.right) / 2, (rw.r.top + rw.r.bottom) / 2}; d.items.push_back(it); break; }
        }
        auto rawCentre = [](const HsRaw& r) { return POINT{(r.r.left + r.r.right) / 2, (r.r.top + r.r.bottom) / 2}; };
        if (d.screen == 5) {
            d.free.clear(); d.speech.clear(); HsText t1; t1.s = "Rest"; d.free.push_back(t1);
            static const struct { int a; const char* l; } acts[] = {{97, "Rest & Heal 8 Hours"}, {109, "Wait until Dawn"}, {96, "Wait 1 Hour"}, {95, "Wait 5 Minutes"}};
            for (auto& ac : acts) for (auto& rw : d.raw) if (rw.a == ac.a) { HsItem it; it.text = ac.l; it.src = rw.r; it.mp = rawCentre(rw); d.items.push_back(it); break; }
            for (auto& rw : d.raw) if (rw.a == 167) { HsItem it; it.kind = 2; it.text = "Leave"; it.src = rw.r; it.mp = rawCentre(rw); d.items.push_back(it); break; }
        } else if (d.screen == 18) {
            std::vector<HsText> right; for (auto& x : texts) right.push_back(x);
            std::sort(right.begin(), right.end(), [](const HsText& a2, const HsText& b2) { return a2.y < b2.y; });
            d.free.clear(); std::string place;
            if (!right.empty()) { d.free.push_back(right[0]); place = right[0].s; }
            for (size_t i = 1; i < right.size(); i++) { if (!d.speech.empty()) d.speech += " "; d.speech += right[i].s; }
            for (auto& rw : d.raw) if (rw.a == 411 && rw.p == 0) { HsItem it; it.text = place.empty() ? "Enter" : "Enter " + place; it.src = rw.r; it.mp = rawCentre(rw); d.items.push_back(it); break; }
            for (auto& rw : d.raw) if (rw.a == 412) { HsItem it; it.kind = 2; it.text = "Leave"; it.src = rw.r; it.mp = rawCentre(rw); d.items.push_back(it); break; }
            for (auto& rw : d.raw) if (rw.a == 411 && rw.p == 1 && rw.r.right - rw.r.left < 200) { scPlace = rw.r; break; }
        }
        if (!generic) {
        // 8.12: the buttons that are not only an area around others, top to bottom; the lowest one with no words on its
        //  line is MM6's exit; the people's faces come first, then one button per topic in order (MM6's own order)
        std::vector<int> nonc;
        for (size_t i = 0; i < btn.size(); i++) {
            bool holds = false;
            for (size_t j = 0; j < btn.size(); j++) if (j != i) { POINT c = {(btn[j].left + btn[j].right) / 2, (btn[j].top + btn[j].bottom) / 2}; if (PtInRect(&btn[i], c) && Area(btn[j]) < Area(btn[i])) holds = true; }
            if (!holds) nonc.push_back((int)i);
        }
        std::sort(nonc.begin(), nonc.end(), [&](int a, int b) { return btn[a].top != btn[b].top ? btn[a].top < btn[b].top : btn[a].left < btn[b].left; });
        std::sort(texts.begin(), texts.end(), [](const HsText& a, const HsText& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
        const std::vector<HsText> allT = texts;             // (8.37: every word of the panel, for the names at the faces)
        // the head's words: above every button (the place, the person); the rest are topics
        int firstTop = nonc.empty() ? 352 : btn[nonc[0]].top;
        std::vector<HsText> topics;
        for (auto& x : texts) {
            bool inAny = false; int cy = x.y + x.h / 2;
            // (8.38: a name MM6 writes under a person's face is that face's label - neither the head nor a topic; the
            //  town hall's clerk Janice, also the house's owner by name, went to the head and Frank Fairchild was shown twice)
            { bool label = false;
              for (auto& b : btn) if (b.bottom - b.top >= 50 && b.right - b.left <= 110 && x.x + 10 >= b.left - 50 && x.x + 10 <= b.right + 12 && cy >= b.bottom - 6 && cy <= b.bottom + 18) label = true;
              if (label) continue; }
            for (auto& b : btn) if (cy >= b.top - 2 && cy <= b.bottom + 2) inAny = true;
            // (8.23: the house's name and its owner's name / title are the head's, wherever MM6 writes them)
            auto low = [](std::string a) { for (char& c : a) c = (char)tolower((unsigned char)c); return a; };
            std::string lx = low(x.s);
            bool head = (!d.hName.empty() && lx == low(d.hName)) || (!d.oName.empty() && lx == low(d.oName)) || (!d.oTitle.empty() && lx == low(d.oTitle)) ||
                        (!d.oName.empty() && !d.oTitle.empty() && lx.find(low(d.oName)) != std::string::npos && lx.find(low(d.oTitle)) != std::string::npos);
            if (head || (cy < firstTop - 2 && !inAny)) d.free.push_back(x); else topics.push_back(x);   // (8.13: below the first button it is a topic, even between MM6's buttons - Fill Packs went to the head)
        }
        // (8.24: words of one MM6 button are one row - a stable's "Travel Cost 25 gold" and "2 days to Castle Ironfist")
        {
            std::vector<HsText> merged; int lastB = -2;
            for (auto& x : topics) {
                int cy = x.y + x.h / 2, best = -1;
                for (size_t i = 0; i < btn.size(); i++) if (cy >= btn[i].top - 2 && cy <= btn[i].bottom + 2 && (best < 0 || Area(btn[i]) < Area(btn[best]))) best = (int)i;
                bool holder = false;   // (a button holding others - the area round the topics - joins nothing)
                if (best >= 0) for (size_t j = 0; j < btn.size(); j++) if ((int)j != best) { POINT c2 = {(btn[j].left + btn[j].right) / 2, (btn[j].top + btn[j].bottom) / 2}; if (PtInRect(&btn[best], c2)) holder = true; }
                if (best >= 0 && !holder && best == lastB && !merged.empty()) merged.back().s += ", " + x.s;
                else merged.push_back(x);
                lastB = holder ? -2 : best;
            }
            topics.swap(merged);
        }
        int exitI = -1;
        if (!nonc.empty()) {
            int last = nonc.back(); bool worded = false;
            for (auto& x : topics) { int cy = x.y + x.h / 2; if (cy >= btn[last].top - 2 && cy <= btn[last].bottom + 2) worded = true; }
            if (!worded && btn[last].top >= 200) { exitI = last; nonc.pop_back(); }
        }
        int nFaces = (int)nonc.size() - (int)topics.size();
        if (nFaces >= 0 && nFaces <= (int)d.people.size() + 1) {
            for (int i = 0; i < (int)nonc.size(); i++) {
                const RECT& b = btn[nonc[i]];
                HsItem it; it.src = b; it.mp = POINT{(b.left + b.right) / 2, (b.top + b.bottom) / 2};
                if (i < nFaces) { it.kind = 1; if (i < (int)d.people.size()) { it.text = d.people[i].name; it.pic = d.people[i].pic; }
                    // (8.37: the name MM6 itself writes at this face wins - the town hall showed Frank Fairchild twice and
                    //  not Janice the clerk; the portrait goes with that name)
                    std::string mmName = FaceName(allT, b);
                    if (!mmName.empty()) {
                        auto low = [](std::string x) { for (char& c : x) c = (char)tolower((unsigned char)c); return x; };
                        std::string ln = low(mmName); int pic2 = 0;
                        for (auto& q : d.people) { std::string n1 = low(q.name), n2 = low(q.alt); if ((!n1.empty() && (ln == n1 || ln.find(n1) != std::string::npos || n1.find(ln) != std::string::npos)) || (!n2.empty() && ln.find(n2) != std::string::npos)) { pic2 = q.pic; break; } }
                        if (low(it.text) != ln) {
                            bool owner = !d.oName.empty() && (ln == low(d.oName) || ln.find(low(d.oName)) != std::string::npos);
                            it.text = mmName; it.pic = pic2 ? pic2 : owner && d.oPic > 0 ? d.oPic : 0;   // (no portrait rather than someone else's)
                        }
                    }
                    if (it.text.empty()) it.text = "Talk"; }
                else { it.kind = 0; it.text = topics[i - nFaces].s; }
                d.items.push_back(it);
            }
        } else {                                          // (counts differ: each topic clicks the spot of its own line)
            for (int i = 0; i < (int)nonc.size() && i < (int)d.people.size(); i++) { const RECT& b = btn[nonc[i]]; if (b.top >= (topics.empty() ? 352 : topics[0].y)) break; HsItem it; it.src = b; it.kind = 1; it.mp = POINT{(b.left + b.right) / 2, (b.top + b.bottom) / 2}; it.text = d.people[i].name; it.pic = d.people[i].pic; d.items.push_back(it); }
            for (auto& x : topics) {
                int cy = x.y + x.h / 2, best = -1;
                for (size_t i = 0; i < btn.size(); i++) if (cy >= btn[i].top - 2 && cy <= btn[i].bottom + 2 && (best < 0 || Area(btn[i]) < Area(btn[best]))) best = (int)i;
                HsItem it; it.text = x.s; it.src = best >= 0 ? btn[best] : RECT{468, cy - 5, 640, cy + 5};
                it.mp = POINT{best >= 0 ? (btn[best].left + btn[best].right) / 2 : 554, cy};
                d.items.push_back(it);
            }
        }
        // (8.19: a row that is a person's name - MM6 writes the names under its faces - gets that person's portrait;
        //  the owner by name or by title ("Innkeep"))
        for (auto& it : d.items) if (it.kind == 0 && !it.pic) {
            for (auto& q : d.people) {
                std::string a = it.text, n1 = q.name, n2 = q.alt;
                auto low = [](std::string x) { for (char& c : x) c = (char)tolower((unsigned char)c); return x; };
                a = low(a); n1 = low(n1); n2 = low(n2);
                if ((!n1.empty() && (a == n1 || a.find(n1) != std::string::npos)) || (!n2.empty() && (a == n2 || a.find(n2) != std::string::npos))) { it.pic = q.pic; break; }
            }
        }
        // (8.24: only one person here - the owner, already in the head: no row of their own)
        if (d.people.size() <= 1) d.items.erase(std::remove_if(d.items.begin(), d.items.end(), [&](const HsItem& it) { return it.kind == 1 && !d.people.empty() && it.pic > 0 && it.pic == d.people[0].pic; }), d.items.end());
        // (8.23: MM6's house topics are its buttons with action 405, the topic in the parameter: a row with no words
        //  of MM6's own - Heal when nobody needs it, a picture button - gets the topic's name)
        for (auto& it : d.items) {
            for (auto& rw : d.raw) if (rw.a == 405 && EqualRect(&rw.r, &it.src)) {
                static const struct { int p; const char* l; } names[] = {{2, "Buy"}, {3, "Sell"}, {4, "Identify"}, {5, "Repair"}, {6, "Buy Special"}, {7, "Deposit"}, {8, "Withdraw"},
                    {10, "Heal"}, {11, "Donate"}, {15, "Rent Room"}, {16, "Fill Packs"}, {17, "Train"}, {18, "Buy Spells"}, {25, "Have a Drink"}, {26, "Tip"}};
                const char* l = nullptr; for (auto& nm : names) if (nm.p == rw.p) l = nm.l;
                if (!l && rw.p >= 36 && rw.p < 70) l = "Learn Skills";
                if (l && (it.kind == 1 || it.text.empty() || it.text == "Talk")) { it.kind = 0; it.pic = 0; it.text = l; }
                break;
            }
        }
        if (exitI >= 0) { HsItem it; it.src = btn[exitI]; it.kind = 2; it.text = "Leave"; it.mp = POINT{(btn[exitI].left + btn[exitI].right) / 2, (btn[exitI].top + btn[exitI].bottom) / 2}; d.items.push_back(it); }
        d.free.erase(std::remove_if(d.free.begin(), d.free.end(), [&](const HsText& x) { for (auto& q : d.people) if (!q.name.empty() && x.s == q.name) return true; return false; }), d.free.end());
        }
        hsD.items.swap(d.items); hsD.free.swap(d.free); hsD.party.swap(d.party); hsD.people.swap(d.people); hsD.gold = d.gold; hsD.food = d.food; hsD.speech.swap(d.speech); hsD.speechTop = d.speechTop; hsD.screen = d.screen; hsD.hscreen = d.hscreen; hsD.pic = d.pic; hsD.house = d.house; hsD.hName = d.hName; hsD.oName = d.oName; hsD.oTitle = d.oTitle; hsD.oPic = d.oPic; hsD.infoPage = d.infoPage; hsD.sbPage = d.sbPage; hsD.sbQuick = d.sbQuick; for (int i = 0; i < 9; i++) hsD.sbCount[i] = d.sbCount[i]; hsD.spells.swap(d.spells); hsD.quests.swap(d.quests); hsD.notes.swap(d.notes); hsD.mapName = d.mapName; hsD.goods.swap(d.goods); hsD.bag.swap(d.bag); hsD.raw.swap(d.raw); hsD.qr.swap(d.qr); hsD.hour = d.hour; hsD.minute = d.minute; hsD.day = d.day; hsD.month = d.month; hsD.year = d.year;
    }
    // (8.16: the words of THIS place and THIS page of it only - 8.15 showed the last house's people and faces for a
    //  moment in the next one; until the new words arrive, the panel is empty)
    if (hsD.screen != Screen() || GetTickCount() - hsAt >= 6000) return false;
    if (hsD.items.empty()) return false;   // (8.17: words without MM6's buttons yet - the topics went into the head; wait)
    if (hsD.screen == 13) {
        int hp = RdI4(0x4D50C4), house = (hp != INT32_MIN && hp != 0 && !IsBadReadPtr((void*)(uintptr_t)(hp + 0x1C), 2)) ? *(volatile int16_t*)(uintptr_t)(hp + 0x1C) : -1;
        if (hsD.house != house || hsD.hscreen != RdI4(0x9DDD8C)) return false;
    }
    return true;
}
// the portrait (MM6's icons.lod: NPC%03d), kept by number
std::vector<uint32_t> ptPx; int ptW = 0, ptH = 0, ptPic = -1;
bool Portrait(int pic) {
    if (pic != ptPic) { ptPic = pic; ptW = ptH = 0; ptPx.clear(); char n[16]; sprintf(n, "NPC%03d", pic); if (pic <= 0 || !GpuWorld_IconPixels(n, ptPx, ptW, ptH)) ptW = ptH = 0; }
    return ptW > 0 && ptH > 0 && (int)ptPx.size() >= ptW * ptH;
}
void BlitPx(const std::vector<uint32_t>& p, int w, int h, RECT d) {
    int dw = d.right - d.left, dh = d.bottom - d.top; if (dw <= 0 || dh <= 0) return;
    for (int y = 0; y < dh; y++) { int Y = d.top + y; if (Y < 0 || Y >= bmH) continue; double sy = (y + 0.5) * h / dh - 0.5; int j = std::max(0, std::min(h - 2, (int)sy)); int fy = (int)(std::max(0.0, sy - j) * 256);
        for (int x = 0; x < dw; x++) { int X = d.left + x; if (X < 0 || X >= bmW) continue; double sx = (x + 0.5) * w / dw - 0.5; int i = std::max(0, std::min(w - 2, (int)sx)); int fx = (int)(std::max(0.0, sx - i) * 256);
            uint32_t a = p[(size_t)j * w + i], b = p[(size_t)j * w + i + 1], c = p[(size_t)(j + 1) * w + i], e = p[(size_t)(j + 1) * w + i + 1], o = 0xFF000000u;
            for (int k = 0; k < 24; k += 8) { int t0 = ((a >> k) & 255) * (256 - fx) + ((b >> k) & 255) * fx, t1 = ((c >> k) & 255) * (256 - fx) + ((e >> k) & 255) * fx; o |= (uint32_t)((t0 * (256 - fy) + t1 * fy) >> 16) << k; }
            bits[(size_t)Y * bmW + X] = o; } }
}
// ---- 8.09: drawn in the character screen's style (menu.cpp): black glass, a thin gold frame with gold corner pieces,
// gold italic titles in Palatino, pale rows in dark rounded boxes, the row under the mouse lit and framed in gold
const COLORREF H_GOLD = RGB(214, 176, 96), H_GOLD_DIM = RGB(122, 100, 58), H_GLASS = RGB(8, 7, 6), H_GLASS2 = RGB(16, 14, 12);
const COLORREF H_SEL = RGB(66, 56, 38), H_TEXT = RGB(232, 222, 196), H_DIM = RGB(160, 148, 122), H_EDGE = RGB(70, 58, 38);
void HRRect(int l, int t, int r, int b, int rad, COLORREF fill, COLORREF border, int bw) {
    HBRUSH br = CreateSolidBrush(fill); HPEN pen = CreatePen(PS_SOLID, std::max(1, bw), border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, l, t, r, b, rad, rad);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(br); DeleteObject(pen);
}
void HGlass(int l, int t, int r, int b, double k) {
    int c = std::max(4, (int)(5 * k * 2));
    HRRect(l, t, r, b, 0, H_GLASS, H_GOLD_DIM, std::max(2, (int)(2 * k * 2)));
    HRRect(l + c, t + c, r - c, b - c, 0, H_GLASS, H_EDGE, std::max(1, (int)(k * 2)));
    for (int q = 0; q < 4; q++) { int cx = (q & 1) ? r - c / 2 - 1 : l + c / 2 + 1, cy = (q & 2) ? b - c / 2 - 1 : t + c / 2 + 1; HRRect(cx - c, cy - c, cx + c, cy + c, 0, H_GOLD, H_GOLD, 1); }
}
HFONT PFont(int h, bool italic, bool bold = false) { return CreateFontA(-h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, italic, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Palatino Linotype"); }
void HText(const std::string& s, RECT r, HFONT f, COLORREF c, UINT fl) { SelectObject(dc, f); SetTextColor(dc, c); DrawTextA(dc, s.c_str(), -1, &r, fl | DT_NOPREFIX); }
int TextH(const std::string& s, HFONT f, int w) { SelectObject(dc, f); RECT r = {0, 0, std::max(10, w), 0}; DrawTextA(dc, s.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX); return r.bottom; }
RECT hsPortrait = {}, hsColumn = {}; std::string hsTitle, hsSub; double hsFontK = 1; int hsHeadB = 0;
RECT hsCards[4] = {}; RECT hsMoney = {}; RECT hsSpeech = {}; int hsSpeechH = 0; volatile LONG hsSpeechScroll = 0; std::string hsSpeechWas;
// icons from MM6's icons.lod (faces, portraits), kept by name
struct HIcon { std::vector<uint32_t> px; int w = 0, h = 0; };
std::map<std::string, HIcon> hIcons;
const HIcon* IconPx(const std::string& n) {
    auto it = hIcons.find(n); if (it != hIcons.end()) return it->second.w ? &it->second : nullptr;
    HIcon& ic = hIcons[n];
    if (n.compare(0, 3, "ge:") == 0) {                     // (8.64: one of the Enhancer's painted pictures, geart.h)
        geart::Pic a; if (!geart::Load(n.substr(3), a)) { ic.w = ic.h = 0; return nullptr; }
        ic.w = a.w; ic.h = a.h; ic.px.assign(a.px.begin(), a.px.begin() + (size_t)a.w * a.h); return &ic;
    }
    if (n.empty() || !GpuWorld_IconPixels(n, ic.px, ic.w, ic.h) || (int)ic.px.size() < ic.w * ic.h) { ic.w = ic.h = 0; return nullptr; }
    return &ic;
}
std::string NpcPic(int pic) { char n[16]; sprintf(n, "NPC%03d", pic); return pic > 0 ? n : ""; }
std::string HeroFace(const HsHero& h) {
    if (h.cond == "Dead") return "dead"; if (h.cond == "Eradicated") return "eradcate";
    if (h.face < 0 || h.face >= 12) return "";
    char n[16]; snprintf(n, sizeof n, h.face < 8 ? "male%c01" : "girl%c01", h.face < 8 ? 'a' + h.face : 'a' + h.face - 8); return n;
}
// ---- 8.11: the scene upscaled and denoised: an edge-keeping smoothing of MM6's 460x344 picture (its film's block noise
// and dithering softened, edges kept), then a Catmull-Rom (bicubic) enlargement to the window - redone only when the
// picture changes
std::vector<uint16_t> scClean, scPend; DWORD scPendAt = 0; std::string scKey;
// 8.15: the enlargement runs on a thread of its own - on the game's thread it held each frame up long enough (tens of
// milliseconds whenever the film moved) for MM6's sound to break up in the tavern. The game's thread only hands over
// the picture and shows the newest finished one.
std::vector<uint32_t> scOut; int scW = 0, scH = 0; SRWLOCK scLock = SRWLOCK_INIT;
std::vector<uint8_t> scOutThumb, scJobThumb;
std::vector<uint16_t> scJob; int scJobW = 0, scJobH = 0; volatile LONG scBusy = 0; HANDLE scEvent = NULL; uint64_t scSent = 0;
void SceneCompute(const std::vector<uint16_t>& src, int dw, int dh, std::vector<uint32_t>& out) {
    const int SW = 460, SH = 344;
    static float lut[766]; static bool lutOk = false;
    if (!lutOk) { for (int i = 0; i < 766; i++) lut[i] = expf(-(i / 46.0f) * (i / 46.0f)); lutOk = true; }
    std::vector<uint8_t> rgb((size_t)SW * SH * 3);
    for (int i = 0; i < SW * SH; i++) { uint16_t v = src[i]; uint8_t* o = &rgb[(size_t)i * 3];
        int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31; o[0] = (uint8_t)((r << 3) | (r >> 2)); o[1] = (uint8_t)((g << 2) | (g >> 4)); o[2] = (uint8_t)((b << 3) | (b >> 2)); }
    std::vector<float> den((size_t)SW * SH * 3);
    static const float sw[3][3] = {{0.45f, 0.7f, 0.45f}, {0.7f, 1.0f, 0.7f}, {0.45f, 0.7f, 0.45f}};
    for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++) {
        const uint8_t* c = &rgb[((size_t)y * SW + x) * 3]; float a0 = 0, a1 = 0, a2 = 0, wt = 0;
        for (int j = -1; j <= 1; j++) { int yy = std::max(0, std::min(SH - 1, y + j));
            for (int i = -1; i <= 1; i++) { int xx = std::max(0, std::min(SW - 1, x + i)); const uint8_t* q = &rgb[((size_t)yy * SW + xx) * 3];
                float w = sw[j + 1][i + 1] * lut[abs(q[0] - c[0]) + abs(q[1] - c[1]) + abs(q[2] - c[2])];
                a0 += q[0] * w; a1 += q[1] * w; a2 += q[2] * w; wt += w; } }
        float* o = &den[((size_t)y * SW + x) * 3]; o[0] = a0 / wt; o[1] = a1 / wt; o[2] = a2 / wt;
    }
    auto cr = [](float t, float* w) { float t2 = t * t, t3 = t2 * t; w[0] = -0.5f * t3 + t2 - 0.5f * t; w[1] = 1.5f * t3 - 2.5f * t2 + 1; w[2] = -1.5f * t3 + 2 * t2 + 0.5f * t; w[3] = 0.5f * t3 - 0.5f * t2; };
    std::vector<int> xi((size_t)dw * 4); std::vector<float> xw((size_t)dw * 4);
    for (int x = 0; x < dw; x++) { float sx = (x + 0.5f) * SW / dw - 0.5f; int i = (int)floorf(sx); cr(sx - i, &xw[(size_t)x * 4]); for (int k = 0; k < 4; k++) xi[(size_t)x * 4 + k] = std::max(0, std::min(SW - 1, i - 1 + k)); }
    std::vector<float> tmp((size_t)dw * SH * 3);
    for (int y = 0; y < SH; y++) { const float* row = &den[(size_t)y * SW * 3]; float* o = &tmp[(size_t)y * dw * 3];
        for (int x = 0; x < dw; x++) { const int* ii = &xi[(size_t)x * 4]; const float* ww = &xw[(size_t)x * 4]; float a = 0, b = 0, c = 0;
            for (int k = 0; k < 4; k++) { const float* q = row + ii[k] * 3; a += q[0] * ww[k]; b += q[1] * ww[k]; c += q[2] * ww[k]; }
            o[x * 3] = a; o[x * 3 + 1] = b; o[x * 3 + 2] = c; } }
    out.assign((size_t)dw * dh, 0);
    for (int y = 0; y < dh; y++) { float sy = (y + 0.5f) * SH / dh - 0.5f; int j = (int)floorf(sy); float w[4]; cr(sy - j, w);
        const float* r4[4]; for (int k = 0; k < 4; k++) r4[k] = &tmp[(size_t)std::max(0, std::min(SH - 1, j - 1 + k)) * dw * 3];
        uint32_t* o = &out[(size_t)y * dw];
        for (int x = 0; x < dw; x++) { float a = 0, b = 0, c = 0; for (int k = 0; k < 4; k++) { a += r4[k][x * 3] * w[k]; b += r4[k][x * 3 + 1] * w[k]; c += r4[k][x * 3 + 2] * w[k]; }
            auto cl = [](float v) { return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f); };
            o[x] = 0xFF000000u | cl(a) << 16 | cl(b) << 8 | cl(c); if (!(o[x] & 0xFFFFFF)) o[x] = 0xFF010101u; } }
}
DWORD WINAPI SceneThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<uint16_t> job; std::vector<uint32_t> out;
    for (;;) {
        WaitForSingleObject(scEvent, INFINITE);
        int dw = scJobW, dh = scJobH; job = scJob;          // (scBusy is set: the game's thread leaves scJob alone)
        SceneCompute(job, dw, dh, out);
        std::vector<uint8_t> th = scJobThumb;
        AcquireSRWLockExclusive(&scLock); scOut.swap(out); scW = dw; scH = dh; scOutThumb.swap(th); ReleaseSRWLockExclusive(&scLock);
        InterlockedExchange(&scBusy, 0);
    }
    return 0;
}
// hand the picture over (if it changed and the thread is free), show the newest finished one - or a plain
// enlargement until there is one
void PieceSrc(const uint16_t* src, int pitch, RECT d) {
    const int SW = 460, SH = 344; int dw = d.right - d.left, dh = d.bottom - d.top;
    auto C = [](uint16_t v) { uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31; return ((r << 3) | (r >> 2)) << 16 | ((g << 2) | (g >> 4)) << 8 | ((b << 3) | (b >> 2)); };
    for (int y = 0; y < dh; y++) { int Y = d.top + y; if (Y < 0 || Y >= bmH) continue; double sy = (y + 0.5) * SH / dh - 0.5; int j = std::max(0, std::min(SH - 2, (int)sy)); int fy = (int)(std::max(0.0, sy - j) * 256);
        for (int x = 0; x < dw; x++) { int X = d.left + x; if (X < 0 || X >= bmW) continue; double sx = (x + 0.5) * SW / dw - 0.5; int i = std::max(0, std::min(SW - 2, (int)sx)); int f = (int)(std::max(0.0, sx - i) * 256);
            uint32_t a = C(src[(size_t)j * pitch + i]), b = C(src[(size_t)j * pitch + i + 1]), c = C(src[(size_t)(j + 1) * pitch + i]), e = C(src[(size_t)(j + 1) * pitch + i + 1]), o = 0xFF000000u;
            for (int k = 0; k < 24; k += 8) { int t0 = ((a >> k) & 255) * (256 - f) + ((b >> k) & 255) * f, t1 = ((c >> k) & 255) * (256 - f) + ((e >> k) & 255) * f; o |= (uint32_t)((t0 * (256 - fy) + t1 * fy) >> 16) << k; }
            bits[(size_t)Y * bmW + X] = (o & 0xFFFFFF) ? o : 0xFF010101u; } }
}
void SceneHQ(const uint16_t* src, int pitch, RECT d, const uint16_t* fr) {
    (void)fr;
    const int SW = 460, SH = 344;
    int dw = d.right - d.left, dh = d.bottom - d.top; if (dw <= 0 || dh <= 0) return;
    if (!scEvent) { scEvent = CreateEventA(NULL, FALSE, FALSE, NULL); HANDLE t = CreateThread(NULL, 0, SceneThread, NULL, 0, NULL); if (t) CloseHandle(t); }
    uint64_t h = 1469598103934665603ull ^ (uint64_t)dw * 31 ^ (uint64_t)dh * 131;
    for (int y = 0; y < SH; y += 2) for (int x = 0; x < SW; x += 3) h = (h ^ src[(size_t)y * pitch + x]) * 1099511628211ull;
    // (8.16: a small sample of the picture: when the finished enlargement is of another picture - the shop's shelves
    //  after its forge, another hero's pack in Sell - the plain enlargement of this one shows until it is ready;
    //  8.15 showed the old picture a moment: the "glitching")
    std::vector<uint8_t> th; th.reserve(46 * 34 * 3);
    for (int y = 5; y < SH; y += 10) for (int x = 5; x < SW; x += 10) { uint16_t v = src[(size_t)y * pitch + x]; th.push_back((uint8_t)(((v >> 11) & 31) << 3)); th.push_back((uint8_t)(((v >> 5) & 63) << 2)); th.push_back((uint8_t)((v & 31) << 3)); }
    if (h != scSent && scEvent && InterlockedCompareExchange(&scBusy, 1, 0) == 0) {
        scJob.resize((size_t)SW * SH); for (int y = 0; y < SH; y++) memcpy(&scJob[(size_t)y * SW], src + (size_t)y * pitch, SW * 2);
        scJobThumb = th; scJobW = dw; scJobH = dh; scSent = h; SetEvent(scEvent);
    }
    AcquireSRWLockShared(&scLock);
    bool ok = scW == dw && scH == dh && (int)scOut.size() >= dw * dh && scOutThumb.size() == th.size();
    if (ok) { long diff = 0; for (size_t i = 0; i < th.size(); i++) diff += abs((int)th[i] - (int)scOutThumb[i]); if (diff > (long)th.size() * 6) ok = false; }
    if (ok) for (int y = 0; y < dh; y++) { int Y = d.top + y; if (Y < 0 || Y >= bmH) continue; int x0 = std::max(0, -(int)d.left), x1 = std::min(dw, bmW - (int)d.left); if (x1 > x0) memcpy(bits + (size_t)Y * bmW + d.left + x0, &scOut[(size_t)y * dw + x0], (size_t)(x1 - x0) * 4); }
    ReleaseSRWLockShared(&scLock);
    if (!ok) PieceSrc(src, pitch, d);
}
// ---- 8.18: the shop's pages drawn by MM6 DX9 itself - no picture of MM6's left: the goods of Buy as cards (from
// the game's own shop lists), the hero's pack of Sell / Identify / Repair as a 14 x 9 grid (from the hero's items).
// A card is tied to the spot MM6 put that item on its shelf (MM6's picking buffer 0x9B1090 holds slot + 1 under each
// shelf item - read every frame), a grid cell to MM6's own cell (32 pixels from 15, 18): MM6 does the buying,
// selling, identifying and repairing, and shows its price - which comes to the panel.
bool OwnBuy() { return hsD.screen == 13 && (hsD.hscreen == 2 || hsD.hscreen == 6); }
bool OwnBag() { return hsD.screen == 13 && (hsD.hscreen == 3 || hsD.hscreen == 4 || hsD.hscreen == 5); }
bool OwnRest() { return hsD.screen == 5; }
bool OwnEntrance() { return hsD.screen == 18; }
bool OwnInfoList() { return hsD.screen == 3 && (hsD.infoPage == 200 || hsD.infoPage == 201); }
volatile LONG hsListScroll = 0; int hsListH = 0; int hsListPage = -1;
bool OwnBook() { return hsD.screen == 8; }
bool OwnContent() { return OwnBuy() || OwnBag() || OwnRest() || OwnEntrance() || OwnInfoList() || OwnBook(); }
POINT shelfAt[12]; bool shelfOk[12];
void ShelfSpots() {
    for (int i = 0; i < 12; i++) shelfOk[i] = false;
    int buf = RdI4(0x9B1090); if (buf == INT32_MIN || buf == 0) return;
    long sx[12] = {}, sy[12] = {}, n[12] = {};
    for (int y = 8; y < 352; y += 2) {
        int row = RdI4(0x4CA718 + y * 4); if (row == INT32_MIN || row < 0) continue;
        const int32_t* r = (const int32_t*)(uintptr_t)(buf + (uint32_t)row * 4);
        if (IsBadReadPtr(r + 8, 460 * 4)) continue;
        for (int x = 8; x < 468; x += 2) { int v = r[x]; if (v >= 1 && v <= 12) { sx[v - 1] += x; sy[v - 1] += y; n[v - 1]++; } }
    }
    for (int i = 0; i < 12; i++) if (n[i] > 4) { shelfAt[i] = POINT{(LONG)(sx[i] / n[i]), (LONG)(sy[i] / n[i])}; shelfOk[i] = true; }
}
struct HsCard { RECT r; int slot; int how = 0; int gi = 0; }; std::vector<HsCard> hsCardsBuy;   // how: 0 lying on the table, 1 on a stand, 2 on a shelf
int hsShop = 0; RECT hsTable = {}; std::vector<int> hsShelfY; std::vector<int> hsStandX; int hsStandTop = 0, hsStandBot = 0;   // 0 table, 1 stands and shelf, 2 shelves
RECT hsGrid = {}; int hsCell = 0; std::vector<RECT> hsBookCards;
void LayoutOwn(double k) {
    hsCardsBuy.clear(); hsGrid = RECT{}; hsCell = 0;
    RECT c = hsContent; int m = (int)(16 * k);
    if (OwnBuy()) {
        // 8.20: laid out as the shop itself: weapons lying on a long table; body armour and cloaks on stands, helmets,
        //  shields and the small things on a shelf above; anything else on shelves
        int n = (int)hsD.goods.size(); hsShelfY.clear(); hsStandX.clear();
        auto isWeapon = [](int e) { return e == 0 || e == 1 || e == 2 || e == 12; };
        auto isStand = [](int e) { return e == 3 || e == 7; };
        bool allW = n > 0, anyA = false; for (auto& g : hsD.goods) { if (!isWeapon(g.equip)) allW = false; if (isStand(g.equip)) anyA = true; }
        hsShop = allW ? 0 : anyA ? 1 : 2;
        int W2 = c.right - c.left, H2 = c.bottom - c.top;
        if (hsShop == 0) {
            hsTable = RECT{c.left + W2 / 20, c.top + (int)(H2 * 0.30), c.right - W2 / 20, c.top + (int)(H2 * 0.86)};
            int cols = std::max(1, std::min(n, n <= 4 ? 4 : n <= 8 ? 4 : 6)), rows = std::max(1, (n + cols - 1) / cols);
            int tw = hsTable.right - hsTable.left - 2 * m, th = hsTable.bottom - hsTable.top - 2 * m;
            int sw = tw / cols, sh = th / rows;
            for (int i = 0; i < n; i++) { int cx = i % cols, cy = i / cols; RECT r = {hsTable.left + m + cx * sw + m / 2, hsTable.top + m + cy * sh + m / 2, hsTable.left + m + (cx + 1) * sw - m / 2, hsTable.top + m + (cy + 1) * sh - m / 2}; hsCardsBuy.push_back({r, hsD.goods[i].slot, 0, i}); }
        } else {
            std::vector<int> st, sm; for (int i = 0; i < n; i++) (hsShop == 1 && isStand(hsD.goods[i].equip) ? st : sm).push_back(i);
            int shelves = hsShop == 1 ? (sm.size() > 5 ? 2 : sm.empty() ? 0 : 1) : std::max(1, std::min(3, ((int)sm.size() + 3) / 4));
            int shelfH = hsShop == 1 ? (int)(H2 * 0.20) : (H2 - 2 * m) / std::max(1, shelves);
            int per = shelves ? ((int)sm.size() + shelves - 1) / shelves : 0;
            for (int sIdx = 0; sIdx < shelves; sIdx++) {
                int boardY = c.top + m + (sIdx + 1) * shelfH; hsShelfY.push_back(boardY);
                int cnt = std::min(per, (int)sm.size() - sIdx * per); if (cnt <= 0) continue;
                int sw = (W2 - 2 * m) / std::max(cnt, 3);
                int x0 = c.left + m + (W2 - 2 * m - sw * cnt) / 2;
                for (int j = 0; j < cnt; j++) { int gi = sm[sIdx * per + j]; RECT r = {x0 + j * sw + m / 3, boardY - shelfH + m, x0 + (j + 1) * sw - m / 3, boardY - 2}; hsCardsBuy.push_back({r, hsD.goods[gi].slot, 2, gi}); }
            }
            if (!st.empty()) {
                hsStandTop = c.top + m + shelves * shelfH + m * 2; hsStandBot = c.bottom - m;
                int cnt = (int)st.size(), sw = (W2 - 2 * m) / std::max(cnt, 3), x0 = c.left + m + (W2 - 2 * m - sw * cnt) / 2;
                for (int j = 0; j < cnt; j++) { int cx = x0 + j * sw + sw / 2; hsStandX.push_back(cx); RECT r = {x0 + j * sw + m / 2, hsStandTop, x0 + (j + 1) * sw - m / 2, hsStandTop + (hsStandBot - hsStandTop) * 62 / 100}; hsCardsBuy.push_back({r, hsD.goods[st[j]].slot, 1, st[j]}); }
            }
        }
    } else if (OwnBook()) {
        hsBookCards.clear(); int cols = 4, rows = 3, W2 = c.right - c.left, H2 = c.bottom - c.top, mm = (int)(30 * k);
        int cw = (W2 - mm * (cols + 1)) / cols, ch = (H2 - mm * (rows + 1)) / rows;
        for (int i = 0; i < 11; i++) { int cx = i % cols, cy = i / cols; RECT r = {c.left + mm + cx * (cw + mm), c.top + mm + cy * (ch + mm), 0, 0}; r.right = r.left + cw; r.bottom = r.top + ch; hsBookCards.push_back(r); }
    } else if (OwnBag()) {
        hsCell = std::min<int>((c.right - c.left - 2 * m) / 14, (c.bottom - c.top - 2 * m) / 9);
        int gw = hsCell * 14, gh = hsCell * 9; hsGrid = RECT{c.left + (c.right - c.left - gw) / 2, c.top + (c.bottom - c.top - gh) / 2, 0, 0}; hsGrid.right = hsGrid.left + gw; hsGrid.bottom = hsGrid.top + gh;
    }
}
// ---- 8.20: the shop's furniture, drawn in code: a wall of dark planks, a long table (weapons), a shelf and wooden
// stands (armour), shelves (the rest); every item where it would be in the shop, a soft shadow under it
uint32_t WoodPx(int x, int y, int seed, int r0, int g0, int b0, bool horiz) {
    float u = horiz ? x * 0.004f : y * 0.004f, v = horiz ? y * 0.09f : x * 0.09f;
    float grain = 0.5f + 0.5f * sinf(v * 3.1f + Fbm(u * 900.0f, v * 40.0f, seed) * 7.0f);
    float n = Fbm((float)x, (float)y, seed + 7);
    float f = 0.70f + 0.22f * grain + 0.20f * (n - 0.5f);
    auto cl = [](float a) { return (uint32_t)std::max(0.0f, std::min(255.0f, a)); };
    return 0xFF000000u | cl(r0 * f) << 16 | cl(g0 * f) << 8 | cl(b0 * f);
}
void WoodRect(RECT r, int seed, int r0, int g0, int b0, bool horiz, int plank = 0) {
    for (int y = std::max<LONG>(0, r.top); y < std::min<LONG>(bmH, r.bottom); y++) for (int x = std::max<LONG>(0, r.left); x < std::min<LONG>(bmW, r.right); x++) {
        uint32_t c = WoodPx(x, y, seed, r0, g0, b0, horiz);
        if (plank > 0 && ((horiz ? (y - r.top) : (x - r.left)) % plank) < 2) c = 0xFF000000u | ((c >> 1) & 0x7F7F7F);
        bits[(size_t)y * bmW + x] = c;
    }
}
void Shade(RECT r, float f) {   // darken / lighten a rectangle
    for (int y = std::max<LONG>(0, r.top); y < std::min<LONG>(bmH, r.bottom); y++) for (int x = std::max<LONG>(0, r.left); x < std::min<LONG>(bmW, r.right); x++) {
        uint32_t c = bits[(size_t)y * bmW + x]; int R = std::min(255, (int)(((c >> 16) & 255) * f)), G = std::min(255, (int)(((c >> 8) & 255) * f)), B = std::min(255, (int)((c & 255) * f));
        bits[(size_t)y * bmW + x] = 0xFF000000u | R << 16 | G << 8 | B;
    }
}
void ShadowEllipse(int cx, int cy, int rx, int ry) {
    for (int y = cy - ry; y <= cy + ry; y++) { if (y < 0 || y >= bmH) continue; for (int x = cx - rx; x <= cx + rx; x++) { if (x < 0 || x >= bmW) continue;
        float dx = (x - cx) / (float)rx, dy = (y - cy) / (float)ry, d = dx * dx + dy * dy; if (d >= 1) continue;
        float f = 0.55f + 0.45f * d; uint32_t c = bits[(size_t)y * bmW + x];
        bits[(size_t)y * bmW + x] = 0xFF000000u | (uint32_t)(((c >> 16) & 255) * f) << 16 | (uint32_t)(((c >> 8) & 255) * f) << 8 | (uint32_t)((c & 255) * f); } }
}
std::vector<uint32_t> artBuf; uint64_t artKey = 0;
void ShopArt(double k) {
    GdiFlush();
    RECT c = hsContent; int W2 = c.right - c.left, H2 = c.bottom - c.top;
    // (drawn once per layout and kept - the wood's noise is slow; the hover only redraws the panel round it)
    uint64_t key = 1469598103934665603ull; auto mx = [&](long long v) { key = (key ^ (uint64_t)v) * 1099511628211ull; };
    mx(hsShop); mx(c.left); mx(c.top); mx(W2); mx(H2); mx(hsTable.top); mx(hsTable.bottom); for (int y : hsShelfY) mx(y); for (int x : hsStandX) mx(x); mx(hsStandTop); mx(hsStandBot);
    if (key == artKey && (int)artBuf.size() == W2 * H2) { for (int y = 0; y < H2; y++) if (c.top + y >= 0 && c.top + y < bmH) memcpy(bits + (size_t)(c.top + y) * bmW + c.left, &artBuf[(size_t)y * W2], (size_t)W2 * 4); return; }
    (void)k;
    WoodRect(c, 11, 92, 60, 36, false, std::max(8, W2 / 9));          // the wall: upright planks
    Shade(c, 0.62f);
    Shade(RECT{c.left, c.top, c.right, c.top + H2 / 8}, 0.75f);        // (darker up under the ceiling)
    if (hsShop == 0) {
        RECT t = hsTable; int edge = std::max(6, H2 / 22);
        int legW = std::max(8, W2 / 40);
        for (int lx : {t.left + legW, t.right - 2 * legW}) WoodRect(RECT{lx, t.bottom + edge, lx + legW, c.bottom}, 23, 70, 44, 26, false);
        WoodRect(t, 17, 150, 104, 62, true, std::max<int>(10, (t.bottom - t.top) / 6));   // the table's top
        WoodRect(RECT{t.left, t.bottom, t.right, t.bottom + edge}, 19, 104, 68, 40, true);   // its front edge
        Shade(RECT{t.left, t.bottom + edge, t.right, t.bottom + edge + edge / 2}, 0.5f);
    } else {
        int boardH = std::max(8, H2 / 40);
        for (int y : hsShelfY) {
            WoodRect(RECT{c.left + W2 / 30, y, c.right - W2 / 30, y + boardH}, 29, 140, 96, 56, true);
            Shade(RECT{c.left + W2 / 30, y + boardH, c.right - W2 / 30, y + boardH + boardH}, 0.55f);
            for (int bx : {c.left + W2 / 20, c.right - W2 / 20 - boardH}) WoodRect(RECT{bx, y + boardH, bx + boardH, y + boardH * 3}, 31, 100, 66, 38, false);   // brackets
        }
        int pw = std::max(6, W2 / 70);
        for (int sx : hsStandX) {
            int top = hsStandTop, bot = hsStandBot, shoulder = top + (bot - top) / 12;
            WoodRect(RECT{sx - pw / 2, shoulder, sx + pw / 2 + 1, bot - pw * 2}, 37, 110, 74, 42, false);      // the post
            WoodRect(RECT{sx - W2 / 16, shoulder, sx + W2 / 16, shoulder + pw}, 41, 120, 80, 46, true);       // the shoulders
            WoodRect(RECT{sx - W2 / 22, bot - pw * 2, sx + W2 / 22, bot}, 43, 96, 64, 36, true);              // the foot
            ShadowEllipse(sx, bot + pw / 2, W2 / 18, std::max(3, pw / 2));
        }
    }
    artBuf.resize((size_t)W2 * H2); for (int y = 0; y < H2; y++) if (c.top + y >= 0 && c.top + y < bmH) memcpy(&artBuf[(size_t)y * W2], bits + (size_t)(c.top + y) * bmW + c.left, (size_t)W2 * 4);
    artKey = key;
}
// an item where it sits: lying (turned on its side) on the table, hanging on its stand, standing on the shelf
void ShopIcon(const HIcon* ic, RECT r, int how, double k) {
    if (!ic) return;
    int bw = r.right - r.left, bh = r.bottom - r.top; if (bw <= 0 || bh <= 0) return;
    bool turn = how == 0 && ic->h > ic->w;                  // (long things lie along the table)
    int iw = turn ? ic->h : ic->w, ih = turn ? ic->w : ic->h;
    double kk = std::min({(double)bw / iw, (double)bh / ih, 3.0 * k * 2}); int dw = std::max(1, (int)(iw * kk)), dh = std::max(1, (int)(ih * kk));
    int l = r.left + (bw - dw) / 2, t = how == 2 ? r.bottom - dh : how == 1 ? r.top : r.top + (bh - dh) / 2;
    if (how == 0) ShadowEllipse(l + dw / 2 + (int)(6 * k), t + dh / 2 + (int)(8 * k), dw / 2, std::max(4, dh / 2));
    if (how == 2) ShadowEllipse(l + dw / 2, r.bottom, dw / 2, std::max(3, dh / 14));
    for (int y = 0; y < dh; y++) { int Y = t + y; if (Y < 0 || Y >= bmH) continue;
        for (int x = 0; x < dw; x++) { int X = l + x; if (X < 0 || X >= bmW) continue;
            int u = std::min(iw - 1, (int)((x + 0.5) * iw / dw)), v = std::min(ih - 1, (int)((y + 0.5) * ih / dh));
            int sx = turn ? v : u, sy = turn ? (ic->h - 1 - u) : v;
            uint32_t c = ic->px[(size_t)sy * ic->w + sx]; if ((c >> 24) >= 128) bits[(size_t)Y * bmW + X] = c | 0xFF000000u; } }
}
// the spot of MM6's screen for a point of the redrawn shop page (false: not on a card or cell)
bool OwnContentMap(POINT p, double& mx, double& my) {
    if (OwnBuy()) { for (auto& cd : hsCardsBuy) if (PtInRect(&cd.r, p)) { if (cd.slot >= 0 && cd.slot < 12 && shelfOk[cd.slot]) { mx = shelfAt[cd.slot].x; my = shelfAt[cd.slot].y; return true; } return false; } return false; }
    if (OwnBook()) {
        for (size_t i = 0; i < hsBookCards.size(); i++) if (PtInRect(&hsBookCards[i], p)) {
            bool known = false; for (auto& sp : hsD.spells) if (sp.slot == (int)i) known = sp.known;
            if (!known) return false;
            for (auto& rw : hsD.raw) if (rw.a == 86 && rw.p == (int)i) { mx = (rw.r.left + rw.r.right) / 2; my = (rw.r.top + rw.r.bottom) / 2; return true; }
            return false;
        }
        return false;
    }
    if (OwnBag() && hsCell > 0 && PtInRect(&hsGrid, p)) { int cx = (p.x - hsGrid.left) / hsCell, cy = (p.y - hsGrid.top) / hsCell; mx = 15 + 32 * cx + 16; my = 18 + 32 * cy + 16; return true; }
    return false;
}
int OwnHot() {
    POINT p = {hoverX, hoverY};
    if (OwnBuy()) { for (size_t i = 0; i < hsCardsBuy.size(); i++) if (PtInRect(&hsCardsBuy[i].r, p)) return (int)i; return -1; }
    if (OwnBook()) { for (size_t i = 0; i < hsBookCards.size(); i++) if (PtInRect(&hsBookCards[i], p)) return 200 + (int)i; return -1; }
    if (OwnBag() && hsCell > 0 && PtInRect(&hsGrid, p)) return 100 + ((p.y - hsGrid.top) / hsCell) * 14 + (p.x - hsGrid.left) / hsCell;
    return -1;
}
// an icon with its see-through parts left out, fitted into r keeping its shape
void BlitIcon(const HIcon* ic, RECT r) {
    if (!ic) return; int bw = r.right - r.left, bh = r.bottom - r.top; if (bw <= 0 || bh <= 0) return;
    double kk = std::min((double)bw / ic->w, (double)bh / ic->h); int dw = std::max(1, (int)(ic->w * kk)), dh = std::max(1, (int)(ic->h * kk));
    int l = r.left + (bw - dw) / 2, t = r.top + (bh - dh) / 2;
    for (int y = 0; y < dh; y++) { int Y = t + y; if (Y < 0 || Y >= bmH) continue; int sy = std::min(ic->h - 1, (int)((y + 0.5) * ic->h / dh));
        for (int x = 0; x < dw; x++) { int X = l + x; if (X < 0 || X >= bmW) continue; uint32_t c = ic->px[(size_t)sy * ic->w + std::min(ic->w - 1, (int)((x + 0.5) * ic->w / dw))]; uint32_t a = c >> 24;
            if (a >= 250) bits[(size_t)Y * bmW + X] = c | 0xFF000000u;
            else if (a >= 8) { uint32_t& d = bits[(size_t)Y * bmW + X]; uint32_t o = 0xFF000000u;   // (8.64: soft edges - the Enhancer's pictures)
                for (int sh = 0; sh < 24; sh += 8) o |= ((((c >> sh) & 255) * a + ((d >> sh) & 255) * (255 - a)) / 255) << sh; d = o; } } }
}
// ---- 8.10: houses, shops and conversations built anew, nothing of MM6's panel or party band left: the scene large,
// the party as the character screen's cards under it, the column of the place's words, topics and people on the right
void LayoutHouseNew(int W, int H) {
    double k = H / 960.0;
    int m = (int)(34 * k), gap = (int)(14 * k);
    int cardH = (int)(150 * k);
    int sceneMaxW = (int)(W * 0.60), sceneMaxH = H - 2 * m - cardH - gap * 2;
    hsKc = std::min(sceneMaxW / 460.0, sceneMaxH / 344.0);
    int sw = (int)(460 * hsKc), sh = (int)(344 * hsKc);
    hsContent = RECT{m, m, m + sw, m + sh};
    hsBand = RECT{0, 0, 0, 0};
    int cy = H - m - cardH, cw = (sw - 3 * gap) / 4;
    for (int i = 0; i < 4; i++) hsCards[i] = RECT{m + i * (cw + gap), cy, m + i * (cw + gap) + cw, cy + cardH};
    int colL = hsContent.right + (int)(46 * k), colR = W - m, top = m, bot = H - m;
    hsColumn = RECT{colL, top, colR, bot};
    int colW = colR - colL, pad = (int)(22 * k);
    hsTitle.clear(); hsSub.clear();
    for (size_t i = 0; i < hsD.free.size(); i++) { if (i == 0) hsTitle = hsD.free[i].s; else { if (!hsSub.empty()) hsSub += "\n"; hsSub += hsD.free[i].s; } }
    bool face = (hsD.screen == 13 || hsD.screen == 4) && Portrait(hsD.pic > 0 ? hsD.pic : OwnerFacePic());   // (8.25: no portrait on Rest / questions)   // (8.14: choosing whom to talk to: the owner's face)
    std::vector<HsPlate> plates;
    for (double fk = 1.0; fk >= 0.5; fk -= 0.07) {
        plates.clear(); hsFontK = fk;
        HFONT ft = PFont((int)(44 * k * fk), true), fs = PFont((int)(23 * k * fk), false), fr = PFont((int)(27 * k * fk), false);
        int y = top;
        int ph = face ? (int)(160 * k * fk) : 0, pw = face ? ph * ptW / std::max(1, ptH) : 0;
        hsPortrait = face ? RECT{colL, y, colL + pw, y + ph} : RECT{};
        int tx = colL + (face ? pw + (int)(26 * k) : 0), tw = colR - tx;
        int th = hsTitle.empty() ? 0 : TextH(hsTitle, ft, tw), sh2 = hsSub.empty() ? 0 : TextH(hsSub, fs, tw);
        y += std::max(ph, th + (sh2 ? (int)(8 * k) + sh2 : 0));
        hsHeadB = y + (int)(18 * k);
        y = hsHeadB + (int)(26 * k);
        hsSpeech = RECT{};
        int rowMin = (int)(30 * k * fk), rp = (int)(14 * k * fk), facePx = (int)(70 * k * fk);
        HsPlate leaveP; bool hasLeave = false;
        for (auto& it : hsD.items) {
            HsPlate p; p.src = it.src; p.mp = it.mp; p.text = it.text; p.piece = false; p.leave = it.kind == 2; p.icon = it.icon; p.cmd = it.cmd; p.dim = it.dim;
            bool fc = it.kind == 1 || it.pic > 0 || !it.icon.empty();
            int inner = colW - 2 * pad - (fc ? facePx + (int)(18 * k) : 0);
            int h = std::max(TextH(p.text, fr, inner), fc ? facePx : rowMin) + 2 * rp;
            p.dst = RECT{colL, y, colR, y + h};
            p.click = true; p.src.left = it.pic;                // (src.left: the person's portrait for a face row)
            if (p.leave) { leaveP = p; hasLeave = true; continue; }
            plates.push_back(p); y = p.dst.bottom + gap;
        }
        int moneyH = (int)(34 * k * fk);
        int lb = bot;
        if (!hasLeave) {                                // (8.17: a page with no exit of MM6's own found: "Back" - Escape, as in MM6)
            leaveP = HsPlate(); leaveP.text = "Back"; leaveP.leave = true; leaveP.esc = true; leaveP.piece = false; leaveP.click = true;
            int h = std::max(TextH("Back", fr, colW - 2 * pad), rowMin) + 2 * rp; leaveP.dst = RECT{colL, bot - h, colR, bot}; hasLeave = true;
        }
        if (hasLeave) { int h = leaveP.dst.bottom - leaveP.dst.top; leaveP.dst = RECT{colL, bot - h, colR, bot}; lb = leaveP.dst.top - gap; plates.push_back(leaveP); }
        hsMoney = RECT{colL, lb - moneyH, colR, lb};
        // (8.25: what the person says sits below the topics, to the gold line - no box like a button; scrolled with the
        //  mouse wheel when it is longer)
        if (!hsD.speech.empty()) {
            int top = y + gap, bottom = hsMoney.top - gap;
            if (bottom - top < (int)(90 * k)) { top = y + gap; bottom = top + (int)(90 * k); }
            hsSpeech = RECT{colL, top, colR, bottom};
            HFONT fq = PFont((int)(25 * k * fk), true);
            hsSpeechH = TextH(hsD.speech, fq, colW - 2 * pad);
            DeleteObject(fq);
            y = hsSpeech.bottom;
        }
        DeleteObject(ft); DeleteObject(fs); DeleteObject(fr);
        if (y <= hsMoney.top) break;
    }
    AcquireSRWLockExclusive(&hsLock); hsPlates.swap(plates); ReleaseSRWLockExclusive(&hsLock);
    LayoutOwn(k);
}
void HBar(int l, int t, int r, int b, int v, int full, COLORREF c, double k) {
    HRRect(l, t, r, b, (int)(6 * k), RGB(26, 23, 19), RGB(90, 80, 62), 1);
    if (full > 0 && v > 0) { int w = (int)((r - l - 4) * std::min(1.0, (double)v / full)); if (w > 0) HRRect(l + 2, t + 2, l + 2 + w, b - 2, (int)(4 * k), c, c, 1); }
}
void DrawHouseNew(int W, int H, const uint16_t* fr, bool panel = true) {
    double k = H / 960.0; int k1 = std::max(1, (int)lround(k * 2));
    if (panel) {
    HGlass(0, 0, W, H, k);
    HRRect(hsContent.left - 4 * k1, hsContent.top - 4 * k1, hsContent.right + 4 * k1, hsContent.bottom + 4 * k1, 0, H_GLASS, H_GOLD_DIM, k1);
    POINT hp = {hoverX, hoverY};
    double fk = hsFontK;
    HFONT ft = PFont((int)(44 * k * fk), true), fs = PFont((int)(23 * k * fk), false), fr2 = PFont((int)(27 * k * fk), false), fTab = PFont((int)(26 * k), false), fSm = PFont((int)(20 * k), false);
    int colL = hsColumn.left, colR = hsColumn.right;
    struct Pic { const HIcon* ic; RECT r; }; std::vector<Pic> pics;
    // head
    if (hsPortrait.right > hsPortrait.left) HRRect(hsPortrait.left - 3 * k1, hsPortrait.top - 3 * k1, hsPortrait.right + 3 * k1, hsPortrait.bottom + 3 * k1, (int)(16 * k), H_SEL, H_GOLD, k1);
    int tx = hsPortrait.right > hsPortrait.left ? hsPortrait.right + (int)(26 * k) : colL;
    int y = hsColumn.top;
    if (!hsTitle.empty()) { int th = TextH(hsTitle, ft, colR - tx); HText(hsTitle, RECT{tx, y, colR, y + th}, ft, H_GOLD, DT_WORDBREAK); y += th + (int)(8 * k); }
    if (!hsSub.empty()) { int sh = TextH(hsSub, fs, colR - tx); HText(hsSub, RECT{tx, y, colR, y + sh}, fs, H_DIM, DT_WORDBREAK); }
    HRRect(colL, hsHeadB, colR, hsHeadB + std::max(2, (int)(2 * k)), 2, H_GOLD_DIM, H_GOLD_DIM, 1);
    if (hsSpeech.bottom > hsSpeech.top) {
        if (hsD.speech != hsSpeechWas) { hsSpeechWas = hsD.speech; hsSpeechScroll = 0; }
        HRRect(hsSpeech.left, hsSpeech.top, hsSpeech.right, hsSpeech.top + std::max(1, k1 / 2), 0, H_GOLD_DIM, H_GOLD_DIM, 1);   // (a thin rule above it)
        HFONT fq = PFont((int)(25 * k * fk), true);
        int qp = (int)(22 * k), viewH = hsSpeech.bottom - hsSpeech.top - (int)(14 * k);
        int maxS = std::max(0, hsSpeechH - viewH); if (hsSpeechScroll > maxS) hsSpeechScroll = maxS; if (hsSpeechScroll < 0) hsSpeechScroll = 0;
        HRGN clip = CreateRectRgn(hsSpeech.left, hsSpeech.top + (int)(10 * k), hsSpeech.right, hsSpeech.bottom); SelectClipRgn(dc, clip);
        int ty = hsSpeech.top + (int)(14 * k) - hsSpeechScroll;
        HText(hsD.speech, RECT{hsSpeech.left + qp, ty, hsSpeech.right - qp, ty + hsSpeechH + 4}, fq, RGB(226, 214, 186), DT_WORDBREAK);
        SelectClipRgn(dc, NULL); DeleteObject(clip);
        if (maxS > 0) {                                   // (where in it: a thin gold bar on the right)
            int bh = std::max((int)(20 * k), viewH * viewH / std::max(1, hsSpeechH)), by = hsSpeech.top + (int)(14 * k) + (viewH - bh) * hsSpeechScroll / maxS;
            HRRect(hsSpeech.right - (int)(6 * k), by, hsSpeech.right - (int)(2 * k), by + bh, 2, H_GOLD_DIM, H_GOLD_DIM, 1);
        }
        DeleteObject(fq);
    }
    // rows
    int pad = (int)(22 * k), facePx = (int)(70 * k * fk);
    for (auto& p : hsPlates) {
        bool hot = PtInRect(&p.dst, hp);
        HRRect(p.dst.left, p.dst.top, p.dst.right, p.dst.bottom, (int)(18 * k), hot ? H_SEL : H_GLASS2, hot ? H_GOLD : H_EDGE, hot ? std::max(2, k1) : 1);
        RECT r = {p.dst.left + pad, p.dst.top, p.dst.right - pad, p.dst.bottom};
        int pic = p.src.left;
        auto IconAlt = [](const std::string& n) -> const HIcon* { size_t b = n.find('|'); if (b == std::string::npos) return IconPx(n); const HIcon* a = IconPx(n.substr(0, b)); return a ? a : IconPx(n.substr(b + 1)); };   // (8.64: "first|else")
        if (!p.icon.empty()) if (const HIcon* ic = IconAlt(p.icon)) {   // (8.26: a school's emblem on its row)
            int fh = facePx, fw = fh * ic->w / std::max(1, ic->h);
            RECT fr3 = {r.left, (p.dst.top + p.dst.bottom - fh) / 2, r.left + fw, (p.dst.top + p.dst.bottom + fh) / 2};
            HRRect(fr3.left - k1, fr3.top - k1, fr3.right + k1, fr3.bottom + k1, 0, H_GLASS, hot ? H_GOLD : H_GOLD_DIM, k1);
            pics.push_back({ic, fr3}); r.left = fr3.right + (int)(18 * k);
        }
        bool isFace = !p.leave && pic > 0 && p.mp.x >= 0 && IconPx(NpcPic(pic));
        if (isFace) {
            const HIcon* ic = IconPx(NpcPic(pic)); int fh = facePx, fw = fh * ic->w / std::max(1, ic->h);
            RECT fr3 = {r.left, (p.dst.top + p.dst.bottom - fh) / 2, r.left + fw, (p.dst.top + p.dst.bottom + fh) / 2};
            HRRect(fr3.left - k1, fr3.top - k1, fr3.right + k1, fr3.bottom + k1, 0, H_GLASS, hot ? H_GOLD : H_GOLD_DIM, k1);
            pics.push_back({ic, fr3}); r.left = fr3.right + (int)(18 * k);
        }
        int th = TextH(p.text, fr2, r.right - r.left);
        RECT q = {r.left, r.top + ((r.bottom - r.top) - th) / 2, r.right, r.top + ((r.bottom - r.top) - th) / 2 + th};
        HText(p.text, q, fr2, hot ? RGB(255, 248, 230) : p.leave || p.dim ? H_DIM : H_TEXT, DT_WORDBREAK | (p.leave ? DT_CENTER : DT_LEFT));
    }
    // gold and food
    if (!hsD.party.empty()) {
        HText("Gold", hsMoney, fs, H_DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT g = hsMoney; g.left += (int)(70 * k * fk); HText(std::to_string(hsD.gold), g, fs, H_GOLD, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT f2 = hsMoney; f2.right -= (int)(70 * k * fk); HText("Food", f2, fs, H_DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        HText(std::to_string(hsD.food), hsMoney, fs, H_GOLD, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    // the party: the character screen's cards (a click chooses who acts, as MM6's portraits did)
    for (int i = 0; i < 4 && i < (int)hsD.party.size(); i++) {
        const HsHero& h = hsD.party[i]; const RECT& c = hsCards[i];
        bool hot = PtInRect(&c, hp), s2 = h.cur;
        HRRect(c.left, c.top, c.right, c.bottom, (int)(18 * k), s2 ? H_SEL : hot ? RGB(34, 30, 24) : H_GLASS2, s2 ? H_GOLD : hot ? H_GOLD_DIM : H_EDGE, s2 ? std::max(2, k1) : 1);
        int ix = c.left + (int)(12 * k), iy = c.top + (int)(10 * k), ih = (int)(70 * k), iw = ih * 52 / 68;
        const HIcon* ic = IconPx(HeroFace(h)); if (ic) { iw = ih * ic->w / std::max(1, ic->h); pics.push_back({ic, RECT{ix, iy, ix + iw, iy + ih}}); }
        int nx = ix + iw + (int)(12 * k);
        HText(h.name, RECT{nx, iy, c.right - (int)(10 * k), iy + (int)(34 * k)}, fTab, s2 ? RGB(255, 248, 230) : H_TEXT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        HText(h.cond, RECT{nx, iy + (int)(36 * k), c.right - (int)(10 * k), iy + (int)(64 * k)}, fSm, h.cond == "Good" ? H_DIM : RGB(240, 140, 110), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        int bl = c.left + (int)(14 * k), br = c.right - (int)(14 * k), bt = c.top + (int)(90 * k);
        HBar(bl, bt, br, bt + (int)(16 * k), h.hp, h.fhp, h.hp * 4 < h.fhp ? RGB(210, 70, 60) : RGB(90, 190, 100), k);
        HBar(bl, bt + (int)(24 * k), br, bt + (int)(40 * k), h.sp, h.fsp, RGB(80, 130, 230), k);
    }
    std::vector<std::pair<const HIcon*, RECT>> items2;
    struct ShopIc { const HIcon* ic; RECT r; int how; }; std::vector<ShopIc> shopIcons;
    if (OwnContent()) {                                     // (8.18: the shop's page itself)
        HRRect(hsContent.left, hsContent.top, hsContent.right, hsContent.bottom, 0, H_GLASS2, H_GLASS2, 1);
        int hot = OwnHot();
        if (OwnRest()) {                                    // (8.25: MM6's rest picture anew - sky by the hour, sun / moon, mountains, the time)
            GdiFlush();
            RECT c = hsContent; int W2 = c.right - c.left, H2 = c.bottom - c.top;
            double hr = hsD.hour < 0 ? 12 : hsD.hour + hsD.minute / 60.0;
            auto mixc = [](const int* a, const int* b, double t, int* o) { for (int i = 0; i < 3; i++) o[i] = (int)(a[i] + (b[i] - a[i]) * t); };
            // sky colours (top, horizon) for night, dawn / dusk, day - and the light on the land
            static const int nT[3] = {6, 8, 26}, nH[3] = {20, 26, 58}, wT[3] = {58, 64, 120}, wH[3] = {236, 132, 64}, dT[3] = {44, 98, 186}, dH[3] = {150, 196, 236};
            double sunUp = sin((hr - 6.0) / 14.0 * 3.14159);           // >0 between 6 and 20
            double dayK = std::max(0.0, std::min(1.0, sunUp * 2.2));   // 0 night .. 1 full day
            double warm = std::max(0.0, 1.0 - fabs(sunUp) * 4.0) * ((hr > 4 && hr < 8) || (hr > 18 && hr < 22) ? 1.0 : 0.0);
            int top[3], hor[3], tt[3], hh[3];
            mixc(nT, dT, dayK, tt); mixc(nH, dH, dayK, hh); mixc(tt, wT, warm, top); mixc(hh, wH, warm, hor);
            int horizonY = c.top + H2 * 62 / 100;
            for (int y = c.top; y < c.bottom && y < bmH; y++) { double t = std::min(1.0, std::max(0.0, (double)(y - c.top) / (horizonY - c.top))); int col[3]; mixc(top, hor, t * t, col);
                uint32_t v = 0xFF000000u | col[0] << 16 | col[1] << 8 | col[2]; uint32_t* row = bits + (size_t)y * bmW; for (int x = c.left; x < c.right && x < bmW; x++) row[x] = v; }
            if (dayK < 0.6) { int n = (int)(220 * (1 - dayK / 0.6)); for (int i = 0; i < n; i++) { int x = c.left + (int)(Hash(i, 3, 7) * W2), y = c.top + (int)(Hash(i, 5, 9) * (horizonY - c.top)); if (x < bmW && y < bmH) { int br = 140 + (int)(Hash(i, 8, 2) * 115); bits[(size_t)y * bmW + x] = 0xFF000000u | br << 16 | br << 8 | std::min(255, br + 20); } } }
            // the sun by day, the moon by night, on an arc from the left to the right
            bool sun = hr >= 5.5 && hr < 20.5; double f = sun ? (hr - 5.5) / 15.0 : (hr >= 20.5 ? (hr - 20.5) / 9.0 : (hr + 3.5) / 9.0);
            int cx = c.left + (int)(W2 * (0.06 + 0.88 * f)), cy = horizonY + (int)(H2 * 0.06) - (int)(H2 * 0.5 * sin(f * 3.14159)), rr = (int)(H2 * (sun ? 0.055 : 0.045));
            for (int y = -rr * 4; y <= rr * 4; y++) for (int x = -rr * 4; x <= rr * 4; x++) { int X = cx + x, Y = cy + y; if (X < c.left || X >= c.right || Y < c.top || Y >= c.bottom || X >= bmW || Y >= bmH) continue;
                double d2 = sqrt((double)x * x + y * y); uint32_t& p = bits[(size_t)Y * bmW + X];
                double al = d2 <= rr ? 1.0 : std::max(0.0, (sun ? 0.45 : 0.25) * (1 - (d2 - rr) / (rr * 3.0)));
                int cr = sun ? 255 : 232, cg = sun ? (int)(236 - 90 * warm) : 232, cb = sun ? (int)(150 - 100 * warm) : 244;
                p = 0xFF000000u | (uint32_t)(((p >> 16) & 255) * (1 - al) + cr * al) << 16 | (uint32_t)(((p >> 8) & 255) * (1 - al) + cg * al) << 8 | (uint32_t)((p & 255) * (1 - al) + cb * al); }
            // three ranges of mountains, the far ones pale with the air, the near ones dark - lit by the hour (their shapes
            //  and shading worked out once per size: the time changes every frame while resting)
            static std::vector<int> mTop[3]; static std::vector<uint8_t> mShade; static int mW = 0, mH = 0;
            if (mW != W2 || mH != H2) {
                mW = W2; mH = H2; mShade.assign((size_t)W2 * H2, 0);
                for (int layer = 0; layer < 3; layer++) { mTop[layer].assign(W2, 0); double base = 0.50 + layer * 0.10, amp = 0.20 - layer * 0.05;
                    for (int x = 0; x < W2; x++) { double u = (double)x / W2; double ridge = Fbm((float)(u * 900 + layer * 300), (float)(layer * 50), 61 + layer * 13); double peaks = fabs(sin(u * (7 + layer * 5) + layer)) * 0.35; mTop[layer][x] = (int)(H2 * (base - amp * (ridge * 0.9 + peaks))); } }
                for (int y = 0; y < H2; y++) for (int x = 0; x < W2; x++) mShade[(size_t)y * W2 + x] = (uint8_t)(std::min(1.0f, 0.85f + 0.25f * Fbm((float)x * 2, (float)y * 2, 66)) * 255);
            }
            for (int layer = 0; layer < 3; layer++) {
                int farC[3] = {(int)(hor[0] * 0.75 + 40 * dayK), (int)(hor[1] * 0.75 + 40 * dayK), (int)(hor[2] * 0.80 + 50 * dayK)};
                int nearC[3] = {(int)(18 + 40 * dayK), (int)(24 + 56 * dayK), (int)(22 + 30 * dayK)};
                int col[3]; mixc(farC, nearC, layer / 2.0, col);
                for (int x = 0; x < W2 && c.left + x < bmW; x++) for (int y = std::max(0, mTop[layer][x]); y < H2 && c.top + y < bmH; y++) {
                    int sh = mShade[(size_t)y * W2 + x];
                    bits[(size_t)(c.top + y) * bmW + c.left + x] = 0xFF000000u | (uint32_t)(col[0] * sh / 255) << 16 | (uint32_t)(col[1] * sh / 255) << 8 | (uint32_t)(col[2] * sh / 255); }
            }
            char tb[64]; int h12 = hsD.hour % 12 == 0 ? 12 : hsD.hour % 12;
            if (hsD.hour >= 0) {
                snprintf(tb, sizeof tb, "%d:%02d %s", h12, hsD.minute, hsD.hour < 12 ? "am" : "pm");
                HFONT big = PFont((int)(88 * k), true);
                RECT tr = {c.left + (int)(40 * k), c.top + (int)(24 * k), c.left + W2 / 2, c.top + (int)(130 * k)};
                RECT sh2 = tr; OffsetRect(&sh2, k1 * 2, k1 * 2); HText(tb, sh2, big, RGB(10, 8, 6), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                HText(tb, tr, big, RGB(255, 236, 190), DT_LEFT | DT_VCENTER | DT_SINGLELINE); DeleteObject(big);
                static const char* months[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
                snprintf(tb, sizeof tb, "%s %d, %d", months[std::max(1, std::min(12, hsD.month)) - 1], hsD.day, hsD.year);
                RECT dr = {c.left + (int)(44 * k), c.top + (int)(130 * k), c.right, c.top + (int)(170 * k)};
                RECT sh3 = dr; OffsetRect(&sh3, k1, k1); HText(tb, sh3, fs, RGB(10, 8, 6), DT_LEFT | DT_SINGLELINE);
                HText(tb, dr, fs, RGB(240, 230, 205), DT_LEFT | DT_SINGLELINE);
            }
        } else if (OwnInfoList()) {                         // (8.26: the quests / auto notes as a parchment page, scrolled with the wheel)
            if (hsD.infoPage != hsListPage) { hsListPage = hsD.infoPage; hsListScroll = 0; }
            GdiFlush();
            RECT c = hsContent; int W2 = c.right - c.left, H2 = c.bottom - c.top;
            static std::vector<uint32_t> parch; static int pW = 0, pH = 0;   // (the parchment made once per size)
            if (pW != W2 || pH != H2) { pW = W2; pH = H2; parch.resize((size_t)W2 * H2);
                for (int y = 0; y < H2; y++) for (int x = 0; x < W2; x++) {
                    float n = Fbm((float)x * 0.6f, (float)y * 0.6f, 77); float ex = std::min({x, y, W2 - 1 - x, H2 - 1 - y}) / (float)(H2 * 0.08f); float edge = std::min(1.0f, ex);
                    float f = (0.80f + 0.25f * n) * (0.55f + 0.45f * edge);
                    parch[(size_t)y * W2 + x] = 0xFF000000u | (uint32_t)std::min(255.0f, 226 * f) << 16 | (uint32_t)std::min(255.0f, 206 * f) << 8 | (uint32_t)std::min(255.0f, 160 * f); } }
            for (int y = 0; y < H2 && c.top + y < bmH; y++) memcpy(bits + (size_t)(c.top + y) * bmW + c.left, &parch[(size_t)y * W2], (size_t)std::min(W2, bmW - (int)c.left) * 4);
            const std::vector<std::string>& L = hsD.infoPage == 200 ? hsD.quests : hsD.notes;
            HFONT fq = PFont((int)(27 * k), false);
            int px = (int)(70 * k), py = (int)(40 * k), w = W2 - 2 * px;
            std::vector<int> hs; int tot = 0; for (auto& e : L) { int h = TextH(e, fq, w); hs.push_back(h); tot += h + (int)(22 * k); }
            hsListH = tot; int viewH = H2 - 2 * py; int maxS = std::max(0, tot - viewH);
            if (hsListScroll > maxS) hsListScroll = maxS; if (hsListScroll < 0) hsListScroll = 0;
            HRGN clip = CreateRectRgn(c.left, c.top + py / 2, c.right, c.bottom - py / 2); SelectClipRgn(dc, clip);
            int y = c.top + py - hsListScroll;
            if (L.empty()) HText(hsD.infoPage == 200 ? "No quests at the moment." : "No notes yet.", RECT{c.left, c.top, c.right, c.bottom}, fq, RGB(90, 62, 30), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            for (size_t i = 0; i < L.size(); i++) {
                HRRect(c.left + px - (int)(30 * k), y + (int)(12 * k), c.left + px - (int)(18 * k), y + (int)(24 * k), 3, RGB(150, 104, 40), RGB(110, 70, 24), 1);   // (a small gold mark)
                HText(L[i], RECT{c.left + px, y, c.left + px + w, y + hs[i] + 4}, fq, RGB(52, 34, 16), DT_WORDBREAK);
                y += hs[i] + (int)(22 * k);
            }
            SelectClipRgn(dc, NULL); DeleteObject(clip); DeleteObject(fq);
            if (maxS > 0) { int bh = std::max((int)(30 * k), viewH * viewH / std::max(1, tot)), by = c.top + py + (viewH - bh) * hsListScroll / maxS; HRRect(c.right - (int)(20 * k), by, c.right - (int)(12 * k), by + bh, 3, RGB(130, 92, 40), RGB(130, 92, 40), 1); }
        } else if (OwnBook()) {                             // (8.26: the open book - the school's eleven spells on parchment)
            GdiFlush();
            RECT c = hsContent; int W2 = c.right - c.left, H2 = c.bottom - c.top;
            static std::vector<uint32_t> bk; static int bW = 0, bH = 0;
            if (bW != W2 || bH != H2) { bW = W2; bH = H2; bk.resize((size_t)W2 * H2);
                for (int y = 0; y < H2; y++) for (int x = 0; x < W2; x++) {
                    float n = Fbm((float)x * 0.6f, (float)y * 0.6f, 91); float ex = std::min({x, y, W2 - 1 - x, H2 - 1 - y}) / (float)(H2 * 0.06f); float edge = std::min(1.0f, ex);
                    float fold = 1.0f - 0.35f * std::max(0.0f, 1.0f - fabsf(x - W2 * 0.5f) / (W2 * 0.04f));   // (the book's fold)
                    float f = (0.82f + 0.22f * n) * (0.6f + 0.4f * edge) * fold;
                    bk[(size_t)y * W2 + x] = 0xFF000000u | (uint32_t)std::min(255.0f, 232 * f) << 16 | (uint32_t)std::min(255.0f, 220 * f) << 8 | (uint32_t)std::min(255.0f, 186 * f); } }
            for (int y = 0; y < H2 && c.top + y < bmH; y++) memcpy(bits + (size_t)(c.top + y) * bmW + c.left, &bk[(size_t)y * W2], (size_t)std::min(W2, bmW - (int)c.left) * 4);
            static const char* pre[9] = {"FIRE", "AIR", "WTR", "EARTH", "SPRT", "MIND", "BODY", "LITE", "DARK"};
            int pg = std::max(0, std::min(8, hsD.sbPage));
            HFONT fn = PFont((int)(24 * k), false), fc2 = PFont((int)(19 * k), true);
            for (size_t i = 0; i < hsBookCards.size(); i++) {
                const RECT& r = hsBookCards[i]; bool h2 = hot == 200 + (int)i;
                const HsSpell* sp = nullptr; for (auto& q : hsD.spells) if (q.slot == (int)i) sp = &q;
                bool known = sp && sp->known;
                if (h2 && known) Frame(r.left - 3, r.top - 3, r.right + 3, r.bottom + 3, RGB(150, 104, 40), std::max(2, k1));
                int nameH = (int)(64 * k);
                RECT ir = {r.left + (int)(10 * k), r.top + (int)(6 * k), r.right - (int)(10 * k), r.bottom - nameH};
                if (known) { char nm[16]; snprintf(nm, sizeof nm, "%s%03d", pre[pg], (int)i + 1);
                    std::string ge = std::string("ge:Spell-") + nm + ".kic"; for (size_t q = 9; q < ge.size(); q++) ge[q] = (char)tolower((unsigned char)ge[q]);
                    const HIcon* sic = IconPx(ge); items2.push_back({sic ? sic : IconPx(nm), ir}); }   // (8.64: the Enhancer's redrawn spell pictures)
                else ShadowEllipse((ir.left + ir.right) / 2, (ir.top + ir.bottom) / 2, (ir.right - ir.left) / 3, (ir.bottom - ir.top) / 3);
                if (known) {
                    HText(sp->name, RECT{r.left, r.bottom - nameH, r.right, r.bottom - nameH / 2 + (int)(4 * k)}, fn, h2 ? RGB(120, 50, 10) : RGB(56, 36, 16), DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                    char cb[32]; snprintf(cb, sizeof cb, "%d spell points%s", sp->cost, hsD.sbQuick == sp->id ? "  \xB7  quick spell" : "");
                    HText(cb, RECT{r.left, r.bottom - nameH / 2, r.right, r.bottom}, fc2, RGB(110, 76, 36), DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
            }
            DeleteObject(fn); DeleteObject(fc2);
        } else if (OwnEntrance()) {                         // (8.22: the place's own picture from MM6's question, large)
            HRRect(hsContent.left, hsContent.top, hsContent.right, hsContent.bottom, 0, RGB(12, 10, 8), RGB(12, 10, 8), 1);
            GdiFlush();
            if (fr && scPlace.right - scPlace.left > 8) {
                int pw = scPlace.right - scPlace.left, ph = scPlace.bottom - scPlace.top; int H2 = hsContent.bottom - hsContent.top, W2 = hsContent.right - hsContent.left;
                double kk = std::min(H2 * 0.8 / ph, W2 * 0.8 / pw); int dw = (int)(pw * kk), dh = (int)(ph * kk);
                RECT d = {hsContent.left + (W2 - dw) / 2, hsContent.top + (H2 - dh) / 2, 0, 0}; d.right = d.left + dw; d.bottom = d.top + dh;
                PieceRect(fr, scPlace, d);
                Frame(d.left - 3 * k1, d.top - 3 * k1, d.right + 3 * k1, d.bottom + 3 * k1, H_GOLD_DIM, k1);
            }
        }
        if (OwnBuy()) {
            ShopArt(k);                                     // (8.20: the shop's furniture, drawn in code)
            if (hsCardsBuy.empty()) HText("Nothing left for sale.", hsContent, fs, RGB(230, 210, 170), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            for (size_t i = 0; i < hsCardsBuy.size(); i++) {
                const HsCard& cd = hsCardsBuy[i]; bool h2 = (int)i == hot; const HsGood& g = hsD.goods[cd.gi];
                if (h2) Frame(cd.r.left - 3, cd.r.top - 3, cd.r.right + 3, cd.r.bottom + 3, H_GOLD, std::max(2, k1));
                shopIcons.push_back({IconPx(g.pic), cd.r, cd.how});
            }
            if (hot >= 0 && hot < (int)hsCardsBuy.size()) {
                const HsGood& g = hsD.goods[hsCardsBuy[hot].gi]; RECT tr = {hsContent.left, hsContent.bottom - (int)(44 * k), hsContent.right, hsContent.bottom - (int)(8 * k)};
                HRRect(hsContent.left + (int)(120 * k), tr.top, hsContent.right - (int)(120 * k), tr.bottom, (int)(14 * k), RGB(16, 13, 9), H_GOLD_DIM, 1);
                HText(g.name, tr, fs, H_GOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        } else if (hsCell > 0) {
            for (int y = 0; y < 9; y++) for (int x = 0; x < 14; x++) {
                RECT r = {hsGrid.left + x * hsCell, hsGrid.top + y * hsCell, hsGrid.left + (x + 1) * hsCell, hsGrid.top + (y + 1) * hsCell};
                HRRect(r.left, r.top, r.right + 1, r.bottom + 1, 0, RGB(20, 18, 15), RGB(52, 44, 30), 1);
            }
            int hc = hot >= 100 ? hot - 100 : -1;
            for (auto& b : hsD.bag) {
                RECT r = {hsGrid.left + b.x * hsCell, hsGrid.top + b.y * hsCell, hsGrid.left + (b.x + b.w) * hsCell, hsGrid.top + (b.y + b.h) * hsCell};
                bool h2 = hc >= 0 && (hc % 14) >= b.x && (hc % 14) < b.x + b.w && (hc / 14) >= b.y && (hc / 14) < b.y + b.h;
                HRRect(r.left + 2, r.top + 2, r.right - 1, r.bottom - 1, (int)(10 * k), h2 ? H_SEL : RGB(30, 26, 20), b.broken ? RGB(200, 70, 60) : h2 ? H_GOLD : !b.ident ? RGB(110, 90, 150) : H_EDGE, h2 || b.broken ? std::max(2, k1) : 1);
                items2.push_back({IconPx(b.pic), RECT{r.left + 4, r.top + 4, r.right - 4, r.bottom - 4}});
            }
            if (hc >= 0) {                                  // (the item under the mouse, by name, under the grid)
                for (auto& b : hsD.bag) if ((hc % 14) >= b.x && (hc % 14) < b.x + b.w && (hc / 14) >= b.y && (hc / 14) < b.y + b.h) {
                    std::string t = b.name + (b.broken ? "  (broken)" : "") + (!b.ident ? "  (not identified)" : "");
                    HText(t, RECT{hsContent.left, hsGrid.bottom + (int)(4 * k), hsContent.right, hsContent.bottom}, fSm, H_GOLD, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
            }
        }
    }
    DeleteObject(ft); DeleteObject(fs); DeleteObject(fr2); DeleteObject(fTab); DeleteObject(fSm);
    GdiFlush();
    if (hsPortrait.right > hsPortrait.left) BlitPx(ptPx, ptW, ptH, hsPortrait);
    for (auto& q : pics) BlitPx(q.ic->px, q.ic->w, q.ic->h, q.r);
    for (auto& q : items2) BlitIcon(q.first, q.second);
    for (auto& q : shopIcons) ShopIcon(q.ic, q.r, q.how, k);
    // (8.24: pure black is the see-through colour where the frame goes over the world - a portrait's black let the
    //  world through: black is made the darkest grey instead)
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] = (bits[i] & 0xFFFFFFu) ? bits[i] | 0xFF000000u : 0xFF010101u;
    }
    if (!OwnContent() && (hsD.screen == 19 || hsD.screen == 22 || Screen() == 19 || Screen() == 22)) {
        // (8.33: a message - the world as it was before MM6 put its grey box over it; never MM6's frame with the box)
        DWORD age = GetTickCount() - gameSnapAt;
        if (!gameSnap.empty() && gameSnapLit && age < 120000) SceneHQ(gameSnap.data(), 460, hsContent, fr);
        else { HRRect(hsContent.left, hsContent.top, hsContent.right, hsContent.bottom, 0, RGB(14, 12, 10), RGB(14, 12, 10), 1); GdiFlush(); }
    } else
    if (!OwnContent()) {   // (8.11: the scene - the house's film or picture - denoised and upscaled; behind what the person says, the last
        //  clear picture of this place, since the words are in the panel now)
        bool shop = hsD.hscreen >= 2 && hsD.hscreen <= 8;
        std::string key = hsTitle;
        if (key != scKey) { scKey = key; scClean.clear(); scPend.clear(); }
        const uint16_t* src = fr + 8 * 640 + 8; int pitch = 640;
        // (8.13: a picture becomes the clear one only after 0.4 s with no words - MM6 draws its grey box a moment before
        //  the words reach the panel, and 8.12 kept that frame, box and all)
        DWORD now = GetTickCount();
        if (hsD.speech.empty() || shop) {
            if (!scPend.empty() && now - scPendAt >= 400) scClean.swap(scPend);
            if (scPend.empty() || now - scPendAt >= 400) { scPend.resize(460 * 344); for (int y2 = 0; y2 < 344; y2++) memcpy(&scPend[(size_t)y2 * 460], fr + (size_t)(8 + y2) * 640 + 8, 460 * 2); scPendAt = now; }
        } else {
            scPend.clear();
            if (!scClean.empty()) { src = scClean.data(); pitch = 460; }
            else if (hsD.speechTop < 352) {
                // (8.25: no clear picture of this place yet - talking in the street: the picture above MM6's grey box,
                //  enlarged to fill, no box)
                static std::vector<uint16_t> crop; crop.resize(460 * 344);
                int boxTop = std::max(80, std::min(351, hsD.speechTop - 14)), hs2 = boxTop - 8, ws2 = std::max(40, hs2 * 460 / 344), x0 = 8 + (460 - ws2) / 2;
                for (int y = 0; y < 344; y++) { int sy = 8 + y * hs2 / 344; const uint16_t* r = fr + (size_t)sy * 640;
                    for (int x = 0; x < 460; x++) crop[(size_t)y * 460 + x] = r[x0 + x * ws2 / 460]; }
                src = crop.data(); pitch = 460;
            }
        }
        SceneHQ(src, pitch, hsContent, fr);
    }
}
// a click on a party card: MM6's own choose-a-hero action (110, 1..4)
bool HouseCardClick(POINT c) { for (int i = 0; i < 4 && i < (int)hsD.party.size(); i++) if (PtInRect(&hsCards[i], c)) { Mm6Queue(110, i + 1); return true; } return false; }
void LayoutSplit(int W, int H) {
    double botShare = 0.16;                                     // the band's share of the height
    int hb = (int)(H * botShare), ht = H - hb;
    spK1 = std::min(W / 640.0, ht / (double)SP_SPLIT);
    int tw = (int)(640 * spK1), th = (int)(SP_SPLIT * spK1);
    spTop = RECT{(W - tw) / 2, 0, (W - tw) / 2 + tw, th};
    spK2 = std::min(W / 640.0, (H - th) / (double)(480 - SP_SPLIT));
    int bw = (int)(640 * spK2), bh = (int)((480 - SP_SPLIT) * spK2);
    spBot = RECT{(W - bw) / 2, th + (H - th - bh) / 2, (W - bw) / 2 + bw, th + (H - th - bh) / 2 + bh};
}
// bilinear from MM6's 640x480 565 frame: source rows sy0..sy1, into the destination rectangle
inline uint32_t C565(uint16_t c) { uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31; return 0xFF000000u | ((r << 3) | (r >> 2)) << 16 | ((g << 2) | (g >> 4)) << 8 | ((b << 3) | (b >> 2)); }
void Piece(const uint16_t* fr, int sy0, int sy1, const RECT& d) {
    int dw = d.right - d.left, dh = d.bottom - d.top, sh = sy1 - sy0;
    if (dw <= 0 || dh <= 0) return;
    std::vector<int> x0(dw), fx(dw);
    for (int x = 0; x < dw; x++) { double sx = (x + 0.5) * 640.0 / dw - 0.5; if (sx < 0) sx = 0; int i = std::min(638, (int)sx); x0[x] = i; fx[x] = (int)((sx - i) * 256); }
    for (int y = 0; y < dh; y++) {
        int Y = d.top + y; if (Y < 0 || Y >= bmH) continue;
        double sy = sy0 + (y + 0.5) * sh / (double)dh - 0.5; if (sy < sy0) sy = sy0;
        int j = std::min(sy1 - 2, (int)sy); int fy = (int)((sy - j) * 256); if (j < 0) j = 0;
        const uint16_t* r0 = fr + (size_t)j * 640; const uint16_t* r1 = r0 + 640;
        uint32_t* o = bits + (size_t)Y * bmW + d.left;
        for (int x = 0; x < dw; x++) {
            int X = d.left + x; if (X < 0 || X >= bmW) continue;
            uint32_t a = C565(r0[x0[x]]), b = C565(r0[x0[x] + 1]), c = C565(r1[x0[x]]), e = C565(r1[x0[x] + 1]);
            int f = fx[x], g = fy; uint32_t out = 0xFF000000u;
            for (int k = 0; k < 24; k += 8) {
                int va = (a >> k) & 255, vb = (b >> k) & 255, vc = (c >> k) & 255, ve = (e >> k) & 255;
                int top = va * (256 - f) + vb * f, bot = vc * (256 - f) + ve * f;
                out |= (uint32_t)((top * (256 - g) + bot * g) >> 16) << k;
            }
            o[x] = out;
        }
    }
}
void DrawSplit(int W, int H, const uint16_t* fr) {
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    int fw = std::max(2, (int)(3 * (H / 480.0)));
    GoldFrame(0, 0, W, H, fw);
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    if (spTop.left > 4) GoldFrame(spTop.left - 3 * uu, spTop.top, spTop.right + 3 * uu, spTop.bottom + 3 * uu, uu);
    GoldFrame(spBot.left - 3 * uu, spBot.top - 3 * uu, spBot.right + 3 * uu, spBot.bottom + 3 * uu, uu);
    GdiFlush();
    Piece(fr, 0, SP_SPLIT, spTop);
    Piece(fr, SP_SPLIT, 480, spBot);
}
void DrawQR(int W, int H) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    TitlePlate(W, u, uu, "The Party", nullptr, (int)(18 * u), (int)(84 * u));
    // rows of MM6's words by their line, columns by MM6's: the row names, then one per hero
    std::vector<HsText> t = hsD.screen == 104 ? hsD.qr : std::vector<HsText>();
    std::sort(t.begin(), t.end(), [](const HsText& a, const HsText& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    std::vector<std::vector<HsText>> rows; std::vector<HsText> foot;
    for (auto& x : t) {
        if (x.s.find("Reputation") != std::string::npos || x.s.find("Fame") != std::string::npos || x.y >= 310) { foot.push_back(x); continue; }
        if (rows.empty() || x.y - rows.back()[0].y > 5) rows.push_back({});
        rows.back().push_back(x);
    }
    int tl = (int)(W * 0.06), tr = W - tl, tt = (int)(98 * u), fh = (int)(40 * u), bb = H - (int)(70 * u), tb = bb - fh - (int)(12 * u);
    Plate(tl, tt, tr, tb, 0.62f, uu);
    int labW = (int)((tr - tl) * 0.18), colW = (tr - tl - labW - (int)(20 * u)) / 4;
    int n = (int)rows.size(); int rh = n > 0 ? std::min((int)(34 * u), (tb - tt - (int)(16 * u)) / n) : (int)(30 * u);
    HFONT fh1 = MakeFont("Georgia", (int)(rh * 0.70), true), fv = MakeFont("Georgia", (int)(rh * 0.62), false), fl = MakeFont("Georgia", (int)(rh * 0.62), true);
    SetBkMode(dc, TRANSPARENT);
    for (int c = 1; c < 5; c++) { int x0 = tl + (int)(10 * u) + labW + (c - 1) * colW; Fill(x0 - 1, tt + (int)(8 * u), x0 + 1, tb - (int)(8 * u), RGB(120, 96, 50)); }
    for (int r = 0; r < n; r++) {
        int y0 = tt + (int)(8 * u) + r * rh;
        if (r == 0) Fill(tl + (int)(6 * u), y0 + rh - 1, tr - (int)(6 * u), y0 + rh + 1, RGB(150, 118, 54));
        else if (r % 2 == 0) Fill(tl + (int)(6 * u), y0, tr - (int)(6 * u), y0 + rh, RGB(70, 60, 46));
        for (auto& x : rows[r]) {
            int col = x.x < 80 ? 0 : std::min(4, 1 + (x.x - 80) / 94);
            RECT cr = col == 0 ? RECT{tl + (int)(16 * u), y0, tl + (int)(10 * u) + labW, y0 + rh} : RECT{tl + (int)(18 * u) + labW + (col - 1) * colW, y0, tl + (int)(6 * u) + labW + col * colW, y0 + rh};
            std::string lab = rows[r][0].s;
            bool hp = lab == "HP" && col > 0;
            SelectObject(dc, r == 0 ? fh1 : col == 0 ? fl : fv);
            RECT sr = cr; OffsetRect(&sr, uu, uu); SetTextColor(dc, RGB(10, 8, 4)); DrawTextA(dc, x.s.c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SetTextColor(dc, r == 0 && col > 0 ? RGB(255, 222, 120) : col == 0 ? RGB(236, 210, 150) : hp ? RGB(250, 214, 90) : RGB(240, 232, 214));
            DrawTextA(dc, x.s.c_str(), -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }
    if (n == 0) { RECT cr = {tl, tt, tr, tb}; GoldText("...", cr, fh1, false, uu); }
    // the reputation and fame line, and Back
    int bw = (int)(150 * u);
    RECT fr2 = {tl, tb + (int)(12 * u), tr - bw - (int)(16 * u), bb};
    Plate(fr2.left, fr2.top, fr2.right, fr2.bottom, 0.8f, uu);
    std::sort(foot.begin(), foot.end(), [](const HsText& a, const HsText& b) { return a.x < b.x; });
    for (size_t i = 0; i < foot.size() && i < 2; i++) {
        RECT cr = {fr2.left + (int)(16 * u), fr2.top, fr2.right - (int)(16 * u), fr2.bottom};
        SelectObject(dc, fl); SetTextColor(dc, RGB(240, 224, 180));
        DrawTextA(dc, foot[i].s.c_str(), -1, &cr, (i == 0 ? DT_LEFT : DT_RIGHT) | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    qrBack = RECT{tr - bw, fr2.top, tr, fr2.bottom};
    POINT hp = {hoverX, hoverY}; bool h = PtInRect(&qrBack, hp);
    HFONT fb = MakeFont(LabelFace(), (int)(28 * u), true);
    Plate(qrBack.left, qrBack.top, qrBack.right, qrBack.bottom, h ? 1.12f : 0.94f, uu); GoldText("Back", qrBack, fb, h, uu);
    DeleteObject(fb); DeleteObject(fh1); DeleteObject(fv); DeleteObject(fl);
}
// ---- 8.41: Create Party (MM6 screen 21), drawn anew. MM6's own page holds (from its words and buttons, as MM6 writes
//  them): per hero a column (choose: action 118, x 5 + 158 i), the face arrows (171 / 172 at y 31), the name (60, y 120),
//  the class (written at y 97), seven statistics (rows of 16 from y 162, x 23 + 158 i - MM6 writes "Might" then a
//  3-digit tab and the value), four skills (72..75, y 308 + 16 k); under them the classes (65, param = class), the
//  available skills (64, param 0..8), Bonus Pts, - (63) and + (62) at y 392, OK (66 at 511,438).
struct CpC { RECT r = {}; int mx = 0, my = 0; int kind = 0; int hero = -1, idx = -1; std::string label; };
std::vector<CpC> cpC; int cpStat = -1;
int HoverCP() { POINT p = {hoverX, hoverY}; int best = -1; LONG area = LONG_MAX;
    for (size_t i = 0; i < cpC.size(); i++) if (PtInRect(&cpC[i].r, p)) { LONG a = (cpC[i].r.right - cpC[i].r.left) * (cpC[i].r.bottom - cpC[i].r.top); if (a < area) { area = a; best = (int)i; } }
    return best; }
void CpClicked(POINT c) { int i = HoverCP(); (void)c; if (i >= 0 && cpC[i].kind == 3) cpStat = cpC[i].hero * 7 + cpC[i].idx; }
static std::string CpDigitsTail(const std::string& t, size_t from) {   // "Might 49313" -> "13" (MM6's 3-digit tab dropped)
    std::string d; for (size_t i = from; i < t.size(); i++) if (isdigit((unsigned char)t[i])) d += t[i]; else if (!d.empty()) break;
    return d.size() > 3 ? d.substr(3) : d;
}
void DrawCP(int W, int H) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    TitlePlate(W, u, uu, "Create Party", nullptr, (int)(10 * u), (int)(58 * u));
    cpC.clear();
    std::vector<HsText> t = hsD.screen == 21 ? hsD.qr : std::vector<HsText>();
    struct Hero { std::string name, cls, stat[7], statName[7], skill[4]; int face = -1; bool cur = false; } hero[4];
    static const char* sn[7] = {"Might", "Intellect", "Personality", "Endurance", "Accuracy", "Speed", "Luck"};
    for (int i = 0; i < 7; i++) for (int h = 0; h < 4; h++) hero[h].statName[i] = sn[i];
    std::string bonus; std::vector<std::pair<RECT, std::string>> bottom;
    for (auto& x : t) {
        if (x.y < 390) {
            int c = x.x < 163 ? 0 : x.x < 321 ? 1 : x.x < 479 ? 2 : 3;
            if (x.y >= 90 && x.y < 110) hero[c].cls = x.s;
            else if (x.y >= 115 && x.y < 140) hero[c].name = x.s;
            else if (x.y >= 155 && x.y < 275) { int r = (x.y - 160 + 8) / 16; if (r >= 0 && r < 7) { size_t sp = x.s.find(' '); hero[c].statName[r] = x.s.substr(0, sp); hero[c].stat[r] = CpDigitsTail(x.s, sp == std::string::npos ? x.s.size() : sp); } }
            else if (x.y >= 300 && x.y < 375) { int k = (x.y - 308 + 8) / 16; if (k >= 0 && k < 4) { std::string v = Trim(x.s); size_t j = 0; while (j < v.size() && j < 3 && isdigit((unsigned char)v[j])) j++; hero[c].skill[k] = Trim(v.substr(j)); } }
        } else {
            if (x.x >= 500 && x.y >= 404 && x.y < 430) { bool num = !x.s.empty(); for (char ch : x.s) if (!isdigit((unsigned char)ch)) num = false; if (num) bonus = x.s; }
            bottom.push_back({RECT{x.x, x.y, x.x + 8, x.y + x.h}, x.s});
        }
    }
    for (int h = 0; h < 4 && h < (int)hsD.party.size(); h++) { hero[h].face = hsD.party[h].face; hero[h].cur = hsD.party[h].cur; if (hero[h].name.empty()) hero[h].name = hsD.party[h].name; }
    // the words MM6 writes on a bottom button (a class, an available skill)
    // (8.42: each of MM6's words goes to ONE button - the one its middle is in; MM6 centres them, so the middle is
    //  about half the word's width right of where it starts; 8.41 gave a button its neighbours' words too)
    std::vector<HsRaw> bBtns; for (auto& rw : hsD.raw) if (rw.a == 64 || rw.a == 65) bBtns.push_back(rw);
    std::vector<int> owner(bottom.size(), -1);
    for (size_t i = 0; i < bottom.size(); i++) {
        int cx = bottom[i].first.left + (int)(bottom[i].second.size() * 7) / 2, cy = bottom[i].first.top + 8; int best = -1, bd = 1 << 30;
        for (size_t j = 0; j < bBtns.size(); j++) { const RECT& r = bBtns[j].r; if (cy < r.top - 2 || cy > r.bottom + 2) continue;
            int d2 = cx < r.left ? r.left - cx : cx > r.right ? cx - r.right : 0; if (d2 < bd) { bd = d2; best = (int)j; } }
        if (best >= 0 && bd <= 12) owner[i] = best;
    }
    auto wordsIn = [&](const RECT& b) { std::string w; for (size_t i = 0; i < bottom.size(); i++) if (owner[i] >= 0 && EqualRect(&bBtns[owner[i]].r, &b)) { if (!w.empty()) w += " "; w += bottom[i].second; } return w; };
    POINT hp = {hoverX, hoverY};
    // the four heroes
    int top = (int)(66 * u), cardsB = (int)(H - 122 * u), gap = (int)(12 * u), m = (int)(W * 0.04);
    int cw = (W - 2 * m - 3 * gap) / 4;
    // (8.42: everything in a card sized from the card's height - 8.41's rows ran out under it into the bottom panels)
    double ck = (cardsB - top) / (300.0 * u);   // (300 units: portrait 62, name 24, class 20, 7 rows of 14.5, skills 16 + 4 rows)
    auto cu = [&](double v) { return (int)(v * u * ck); };
    HFONT fName = MakeFont(LabelFace(), cu(21), true), fCls = MakeFont("Georgia", cu(15), true), fRow = MakeFont("Georgia", cu(13), false), fRowB = MakeFont("Georgia", cu(13), true), fCap = MakeFont("Georgia", cu(12), true);
    std::vector<std::pair<const HIcon*, RECT>> pics;
    SetBkMode(dc, TRANSPARENT);
    auto txt = [&](const std::string& s2, RECT r, HFONT f, COLORREF col, UINT fl) { SelectObject(dc, f); RECT sr = r; OffsetRect(&sr, uu, uu); SetTextColor(dc, RGB(8, 6, 3)); DrawTextA(dc, s2.c_str(), -1, &sr, fl | DT_NOPREFIX); SetTextColor(dc, col); DrawTextA(dc, s2.c_str(), -1, &r, fl | DT_NOPREFIX); };
    for (int h = 0; h < 4; h++) {
        int x0 = m + h * (cw + gap); RECT card = {x0, top, x0 + cw, cardsB};
        CpC sel; sel.r = card; sel.kind = 0; sel.hero = h; sel.mx = 5 + 158 * h + 20; sel.my = 290; cpC.push_back(sel);
        bool cur = hero[h].cur;
        Plate(card.left, card.top, card.right, card.bottom, cur ? 0.78f : 0.6f, uu);
        if (cur) GoldFrame(card.left - 2 * uu, card.top - 2 * uu, card.right + 2 * uu, card.bottom + 2 * uu, std::max(2, uu));
        int ph = cu(62), pw = ph * 52 / 68, px = x0 + cw / 2 - pw / 2, py = top + cu(7);
        HsHero hh; hh.face = hero[h].face; hh.cond = "Good";
        const HIcon* ic = IconPx(HeroFace(hh)); if (ic) { pw = ph * ic->w / std::max(1, ic->h); px = x0 + cw / 2 - pw / 2; pics.push_back({ic, RECT{px, py, px + pw, py + ph}}); }
        Fill(px - 2 * uu, py - 2 * uu, px + pw + 2 * uu, py + ph + 2 * uu, RGB(20, 16, 10)); GoldFrame(px - 2 * uu, py - 2 * uu, px + pw + 2 * uu, py + ph + 2 * uu, 1);
        int aw = cu(22), ah = cu(32), ay = py + ph / 2 - ah / 2;
        CpC al; al.r = RECT{px - aw - (int)(10 * u), ay, px - (int)(10 * u), ay + ah}; al.kind = 1; al.hero = h; al.mx = 86 + 159 * h + 16 - (h >= 2 ? 1 : 0); al.my = 39; al.label = "<"; cpC.push_back(al);
        CpC ar = al; ar.r = RECT{px + pw + (int)(10 * u), ay, px + pw + (int)(10 * u) + aw, ay + ah}; ar.mx = al.mx + 32; ar.label = ">"; cpC.push_back(ar);
        int y = py + ph + cu(4);
        CpC nm; nm.r = RECT{x0 + (int)(8 * u), y, x0 + cw - (int)(8 * u), y + cu(24)}; nm.kind = 2; nm.hero = h; nm.mx = 8 + 158 * h + 72; nm.my = 132; nm.label = hero[h].name; cpC.push_back(nm);
        y += cu(24);
        txt(hero[h].cls, RECT{x0, y, x0 + cw, y + cu(18)}, fCls, RGB(230, 196, 120), DT_CENTER | DT_SINGLELINE);
        y += cu(20);
        int rh = cu(14.5);
        for (int r = 0; r < 7; r++) {
            CpC st; st.r = RECT{x0 + (int)(10 * u), y, x0 + cw - (int)(10 * u), y + rh}; st.kind = 3; st.hero = h; st.idx = r; st.mx = 23 + 158 * h + 60; st.my = 162 + 16 * r + 6; st.label = hero[h].statName[r] + "\t" + hero[h].stat[r]; cpC.push_back(st);
            y += rh;
        }
        y += cu(3);
        txt("Skills", RECT{x0, y, x0 + cw, y + cu(14)}, fCap, RGB(214, 180, 110), DT_CENTER | DT_SINGLELINE);
        y += cu(15);
        for (int k = 0; k < 4; k++) {
            CpC sk; sk.r = RECT{x0 + (int)(10 * u), y, x0 + cw - (int)(10 * u), y + rh}; sk.kind = 4; sk.hero = h; sk.idx = k; sk.mx = 8 + 158 * h + 75; sk.my = 308 + 16 * k + 8; sk.label = hero[h].skill[k]; cpC.push_back(sk);
            y += rh;
        }
    }
    // the bottom: classes, available skills, bonus points, OK
    int bt = cardsB + (int)(8 * u), bb = H - (int)(10 * u);
    int clW = (int)(W * 0.26), skW = (int)(W * 0.40), rest = W - 2 * m - clW - skW - 2 * gap;
    RECT pCl = {m, bt, m + clW, bb}, pSk = {pCl.right + gap, bt, pCl.right + gap + skW, bb}, pBo = {pSk.right + gap, bt, pSk.right + gap + rest, bb};
    Plate(pCl.left, pCl.top, pCl.right, pCl.bottom, 0.6f, uu); Plate(pSk.left, pSk.top, pSk.right, pSk.bottom, 0.6f, uu); Plate(pBo.left, pBo.top, pBo.right, pBo.bottom, 0.6f, uu);
    int capH = (int)(18 * u);
    txt("Class", RECT{pCl.left, pCl.top + (int)(4 * u), pCl.right, pCl.top + capH}, fCap, RGB(214, 180, 110), DT_CENTER | DT_SINGLELINE);
    txt("Available Skills", RECT{pSk.left, pSk.top + (int)(4 * u), pSk.right, pSk.top + capH}, fCap, RGB(214, 180, 110), DT_CENTER | DT_SINGLELINE);
    std::string curCls; for (int h = 0; h < 4; h++) if (hero[h].cur) curCls = hero[h].cls;
    {   int n = 0; std::vector<HsRaw> cls; for (auto& rw : hsD.raw) if (rw.a == 65) cls.push_back(rw);
        int gw = (pCl.right - pCl.left - (int)(16 * u)) / 2, gh = (pCl.bottom - pCl.top - capH - (int)(14 * u)) / 3;
        for (auto& rw : cls) { int col = rw.r.left < 100 ? 0 : 1, row = std::min(2, std::max(0, (int)(rw.r.top - 417) / 16));
            CpC c; c.r = RECT{pCl.left + (int)(8 * u) + col * gw, pCl.top + capH + (int)(6 * u) + row * gh, pCl.left + (int)(8 * u) + (col + 1) * gw - (int)(4 * u), pCl.top + capH + (int)(6 * u) + (row + 1) * gh - (int)(4 * u)};
            c.kind = 5; c.mx = (rw.r.left + rw.r.right) / 2; c.my = (rw.r.top + rw.r.bottom) / 2; c.label = wordsIn(rw.r); c.idx = c.label == curCls ? 1 : 0; cpC.push_back(c); n++; }
        (void)n; }
    {   std::vector<HsRaw> sk; for (auto& rw : hsD.raw) if (rw.a == 64) sk.push_back(rw);
        int gw = (pSk.right - pSk.left - (int)(16 * u)) / 3, gh = (pSk.bottom - pSk.top - capH - (int)(14 * u)) / 3;
        for (auto& rw : sk) { int col = std::min(2, std::max(0, (int)(rw.r.left - 230) / 80)), row = std::min(2, std::max(0, (int)(rw.r.top - 417) / 16));
            CpC c; c.r = RECT{pSk.left + (int)(8 * u) + col * gw, pSk.top + capH + (int)(6 * u) + row * gh, pSk.left + (int)(8 * u) + (col + 1) * gw - (int)(4 * u), pSk.top + capH + (int)(6 * u) + (row + 1) * gh - (int)(4 * u)};
            c.kind = 6; c.mx = (rw.r.left + rw.r.right) / 2; c.my = (rw.r.top + rw.r.bottom) / 2; c.label = wordsIn(rw.r); cpC.push_back(c); }
    }
    {   int pw2 = pBo.right - pBo.left, bh2 = (pBo.bottom - pBo.top);
        txt("Bonus Points", RECT{pBo.left, pBo.top + (int)(4 * u), pBo.right, pBo.top + capH}, fCap, RGB(214, 180, 110), DT_CENTER | DT_SINGLELINE);
        int rowT = pBo.top + capH + (int)(4 * u), rowH = (int)(bh2 * 0.36);
        int bw2 = (int)(rowH * 0.9);
        CpC mi; mi.r = RECT{pBo.left + (int)(10 * u), rowT, pBo.left + (int)(10 * u) + bw2, rowT + rowH}; mi.kind = 7; mi.mx = 492; mi.my = 409; mi.label = "-"; cpC.push_back(mi);
        CpC pl; pl.r = RECT{pBo.right - (int)(10 * u) - bw2, rowT, pBo.right - (int)(10 * u), rowT + rowH}; pl.kind = 7; pl.mx = 591; pl.my = 409; pl.label = "+"; cpC.push_back(pl);
        HFONT fb2 = MakeFont(LabelFace(), (int)(rowH * 0.8), true);
        txt(bonus.empty() ? "-" : bonus, RECT{mi.r.right, rowT, pl.r.left, rowT + rowH}, fb2, RGB(255, 226, 130), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        DeleteObject(fb2);
        CpC ok; ok.r = RECT{pBo.left + (int)(10 * u), rowT + rowH + (int)(8 * u), pBo.right - (int)(10 * u), pBo.bottom - (int)(8 * u)}; ok.kind = 8; ok.mx = 542; ok.my = 452; ok.label = "OK"; cpC.push_back(ok);
        (void)pw2;
    }
    // the controls
    int hot = HoverCP();
    HFONT fBtn = MakeFont(LabelFace(), (int)(30 * u), true), fArr = MakeFont("Georgia", (int)(26 * u), true);
    for (size_t i = 0; i < cpC.size(); i++) {
        const CpC& c = cpC[i]; bool h2 = (int)i == hot; const RECT& r = c.r;
        switch (c.kind) {
        case 1: Plate(r.left, r.top, r.right, r.bottom, h2 ? 1.15f : 0.9f, uu); GoldText(c.label, r, fArr, h2, uu); break;
        case 2: if (h2) Fill(r.left, r.top, r.right, r.bottom, RGB(60, 48, 30)); txt(c.label, r, fName, h2 ? RGB(255, 236, 170) : RGB(246, 230, 196), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS); break;
        case 3: { bool s2 = cpStat == c.hero * 7 + c.idx; if (s2) Fill(r.left, r.top, r.right, r.bottom, RGB(96, 70, 26)); else if (h2) Fill(r.left, r.top, r.right, r.bottom, RGB(60, 48, 30));
            size_t tb = c.label.find('\t'); txt(c.label.substr(0, tb), r, fRow, RGB(226, 214, 190), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            txt(tb == std::string::npos ? "" : c.label.substr(tb + 1), r, fRowB, s2 || h2 ? RGB(255, 226, 130) : RGB(240, 210, 140), DT_RIGHT | DT_VCENTER | DT_SINGLELINE); break; }
        case 4: { bool none = c.label.empty() || c.label == "None"; if (h2) Fill(r.left, r.top, r.right, r.bottom, RGB(60, 48, 30));
            txt(none ? "(choose a skill)" : c.label, r, fRow, none ? RGB(150, 136, 112) : RGB(236, 222, 196), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS); break; }
        case 5: case 6: { bool on = c.kind == 5 && c.idx == 1; if (on) Fill(r.left, r.top, r.right, r.bottom, RGB(96, 70, 26)); else if (h2) Fill(r.left, r.top, r.right, r.bottom, RGB(60, 48, 30));
            txt(c.label, r, fRowB, on || h2 ? RGB(255, 232, 150) : RGB(236, 214, 170), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS); break; }
        case 7: Plate(r.left, r.top, r.right, r.bottom, h2 ? 1.15f : 0.9f, uu); GoldText(c.label, r, fArr, h2, uu); break;
        case 8: Plate(r.left, r.top, r.right, r.bottom, h2 ? 1.12f : 0.94f, uu); GoldText("OK", r, fBtn, h2, uu); break;
        default: break;
        }
    }
    DeleteObject(fName); DeleteObject(fCls); DeleteObject(fRow); DeleteObject(fRowB); DeleteObject(fCap); DeleteObject(fBtn); DeleteObject(fArr);
    GdiFlush();
    for (auto& q : pics) BlitPx(q.first->px, q.first->w, q.first->h, q.second);
}
// ---- 8.43: MM6's keyboard controls page (screen 2 with its dialog 8, opened by Options' Controls - action 128):
//  MM6's own words and buttons (from the bridge script) laid out on marble at the window's size, each in its place on
//  MM6's page, scaled up as one; every button clicks MM6's own (choose an action, press its key - MM6's own setting).
bool KeyConfigUp() {
    if (Screen() != 2) return false;
    int cnt = RdI4(0x4D46BC); if (cnt == INT32_MIN || cnt < 0 || cnt > 20) return false;
    for (int k = 1; k <= cnt; k++) { int idx = RdI4(0x4CB5F8 + k * 4) - 1; if (idx < 1 || idx >= 20) continue; if (RdI4(0x4D48F8 + idx * 0x54 + 0x18) == 8) return true; }
    return false;
}
RECT kcBox; double kcK = 1;
struct KcB { RECT r; RECT src; }; std::vector<KcB> kcBtn;
int HoverKC() { POINT p = {hoverX, hoverY}; int best = -1; LONG area = LONG_MAX;
    for (size_t i = 0; i < kcBtn.size(); i++) if (PtInRect(&kcBtn[i].r, p)) { LONG a = (kcBtn[i].r.right - kcBtn[i].r.left) * (kcBtn[i].r.bottom - kcBtn[i].r.top); if (a < area) { area = a; best = (int)i; } }
    return best; }
void DrawKC(int W, int H) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    // MM6's page (640x480) scaled as one into the window, the shape kept, centred
    kcK = std::min((W - 40 * u) / 640.0, (H - 30 * u) / 480.0);
    int bw = (int)(640 * kcK), bh = (int)(480 * kcK);
    kcBox = RECT{(W - bw) / 2, (H - bh) / 2, (W - bw) / 2 + bw, (H - bh) / 2 + bh};
    Plate(kcBox.left, kcBox.top, kcBox.right, kcBox.bottom, 0.62f, uu);
    auto M = [&](RECT r) { return RECT{kcBox.left + (LONG)(r.left * kcK), kcBox.top + (LONG)(r.top * kcK), kcBox.left + (LONG)(r.right * kcK), kcBox.top + (LONG)(r.bottom * kcK)}; };
    kcBtn.clear();
    int top = 0; for (auto& rw : hsD.raw) top = std::max(top, rw.layer);
    if (hsD.screen == 2) for (auto& rw : hsD.raw) {
        LONG w = rw.r.right - rw.r.left, h = rw.r.bottom - rw.r.top;
        if (rw.layer != top || w <= 0 || h <= 0 || w >= 600 || h >= 400) continue;
        bool dup = false; for (auto& b : kcBtn) if (EqualRect(&b.src, &rw.r)) dup = true; if (dup) continue;
        KcB b; b.src = rw.r; b.r = M(rw.r); kcBtn.push_back(b);
    }
    int hot = HoverKC();
    for (size_t i = 0; i < kcBtn.size(); i++) { const RECT& r = kcBtn[i].r; bool h2 = (int)i == hot;
        HRRect(r.left, r.top, r.right, r.bottom, (int)(6 * kcK), h2 ? RGB(96, 70, 26) : RGB(40, 34, 26), h2 ? RGB(220, 180, 90) : RGB(120, 96, 50), 1); }
    GdiFlush();
    SetBkMode(dc, TRANSPARENT);
    std::vector<HsText> t = hsD.screen == 2 ? hsD.qr : std::vector<HsText>();
    for (auto& x : t) {
        int fh = std::max(10, (int)(x.h * kcK * 0.95));
        HFONT f = MakeFont(x.h >= 24 ? LabelFace() : "Georgia", fh, true);
        SelectObject(dc, f);
        RECT r = {kcBox.left + (LONG)(x.x * kcK), kcBox.top + (LONG)(x.y * kcK), kcBox.right, kcBox.top + (LONG)(x.y * kcK) + fh + 4};
        bool inHot = false; if (hot >= 0) { POINT c = {kcBox.left + (LONG)((x.x + 6) * kcK), kcBox.top + (LONG)((x.y + x.h / 2) * kcK)}; inHot = PtInRect(&kcBtn[hot].r, c) != 0; }
        RECT sr = r; OffsetRect(&sr, uu, uu); SetTextColor(dc, RGB(8, 6, 3)); DrawTextA(dc, x.s.c_str(), -1, &sr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        SetTextColor(dc, inHot ? RGB(255, 236, 160) : x.h >= 24 ? RGB(240, 200, 110) : RGB(238, 226, 200)); DrawTextA(dc, x.s.c_str(), -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        DeleteObject(f);
    }
    if (t.empty()) { HFONT f = MakeFont("Georgia", (int)(22 * u), true); GoldText("Controls", kcBox, f, false, uu); DeleteObject(f); }
}
DWORD shownAt = 0; int shownScreen = -1; uint64_t lastKey = 0;
}
// 8.33: the game view's 3D picture, kept while the game view is up - shown behind MM6's messages instead of MM6's frame
//  with its grey box
void WideMenu_NoteGame(const uint16_t* f, int w, int h) {
    if (!f || w != 640 || h < 352) return;
    DWORD now = GetTickCount(); if (now - gameSnapAt < 100) return;
    gameSnap.resize(460 * 344); int lit = 0;
    for (int y = 0; y < 344; y++) { memcpy(&gameSnap[(size_t)y * 460], f + (size_t)(8 + y) * 640 + 8, 460 * 2);
        if ((y & 15) == 0) for (int x = 0; x < 460; x += 23) { uint16_t c = gameSnap[(size_t)y * 460 + x]; if (c && c != 0xF81F) lit++; } }
    gameSnapLit = lit > 20; gameSnapAt = now;
}

static bool Wanted(int s) { return s == 900 || s == 901 || s == 902 || s == 903 || s == 1 || s == 2 || s == 21 || s == 104 || s == 11 || s == 12 || SplitScreen(s) || HouseScreen(s); }
// 8.17: MM6 shows the game view for a frame or two between a house's pages and when it opens one (its screen 0 while
//  the house is still up): the last redrawn picture stays for up to 0.25 s instead of the world flashing through
bool WideMenu_Hold() {
    return shownAt && HouseScreen(shownScreen) && Screen() == 0 && GetTickCount() - shownAt < 250 && RdI4(0x4D50C4) != 0 && RdI4(0x4D50C4) != INT32_MIN && bits && lastW > 0;
}
const uint32_t* WideMenu_Held(int W, int H) { return WideMenu_Hold() && W == lastW && H == lastH ? bits : nullptr; }
bool WideMenu_Want() {
    static int on = -1; if (on < 0) on = Ini("WideMenus", 1) ? 1 : 0;
    return on && Wanted(Screen());
}
bool WideMenu_Active();
bool WideMenu_LoadUp() { return WideMenu_Active() && shownScreen == 12; }   // (8.34)
bool WideMenu_Active() { return shownAt && GetTickCount() - shownAt < 300 && Wanted(Screen()) && Screen() == shownScreen; }
// the screen at the window's size (BGRA, top-down) - nullptr: not now
const uint32_t* WideMenu_Frame(int W, int H, const uint16_t* fr) {
    if (!WideMenu_Want() || W < 320 || H < 240 || W > 8192 || H > 8192) return nullptr;
    if (!Surface(W, H)) return nullptr;
    int s = Screen();
    if (HouseScreen(s)) { void HouseRing_Apply(); HouseRing_Apply(); }
    if (HouseScreen(s)) {   // (8.05: houses, shops, conversations laid out anew, recomposed every frame)
        if (!fr) return (shownScreen == s && lastW == W && lastH == H && bits) ? bits : nullptr;   // (8.16: no MM6 frame this time - the last picture, not MM6's own screen for a moment)
        if (HsRead()) {     // (8.07: MM6's words and buttons from the bridge script - the panel drawn anew)
            // (8.15: laid out only when the words change, the panel drawn only when they or the mouse's row change -
            //  every frame only the scene; 8.14 redrew the whole window each frame)
            uint64_t dk = 1469598103934665603ull; auto mix = [&](const std::string& t) { for (char c : t) dk = (dk ^ (uint8_t)c) * 1099511628211ull; dk = (dk ^ 0xFF) * 1099511628211ull; };
            auto mixi = [&](long long v) { dk = (dk ^ (uint64_t)v) * 1099511628211ull; };
            mixi(W); mixi(H); mixi(hsD.hour * 60 + hsD.minute); mixi(hsD.day); mixi(hsD.pic); mixi(hsD.gold); mixi(hsD.food); mixi(hsD.hscreen); mix(hsD.speech);
            for (auto& x : hsD.free) mix(x.s);
            for (auto& it : hsD.items) { mix(it.text); mixi(it.kind); mixi(it.pic); }
            for (auto& p : hsD.people) mixi(p.pic);
            for (auto& h : hsD.party) { mix(h.name); mix(h.cond); mixi(h.face); mixi(h.hp); mixi(h.fhp); mixi(h.sp); mixi(h.fsp); mixi(h.cur); }
            static uint64_t lastDk = 0, lastPk = 0;
            bool relaid = dk != lastDk || s != shownScreen; if (relaid) { LayoutHouseNew(W, H); lastDk = dk; }
            if (OwnBuy()) ShelfSpots();
            for (auto& g : hsD.goods) { mix(g.pic); mix(g.name); } for (auto& b : hsD.bag) { mix(b.pic); mixi(b.x * 100 + b.y); mixi(b.broken * 2 + b.ident); }
            POINT hp = {hoverX, hoverY}; int hot = -1, ci = 0;
            for (auto& p : hsPlates) { if (PtInRect(&p.dst, hp)) hot = ci; ci++; }
            for (int i = 0; i < 4; i++) if (PtInRect(&hsCards[i], hp)) hot = 1000 + i;
            mixi(hsD.sbPage); mixi(hsD.sbQuick); for (auto& sp : hsD.spells) { mix(sp.name); mixi(sp.known); }
            for (auto& q : hsD.quests) mix(q); for (auto& q : hsD.notes) mix(q); mixi(hsD.infoPage);
            uint64_t pk = dk ^ ((uint64_t)(hsListScroll + 5) * 0xD6E8FEB86659FD93ull) ^ ((uint64_t)(hsSpeechScroll + 3) * 0x94D049BB133111EBull) ^ ((uint64_t)(hot + 2) * 0x9E3779B97F4A7C15ull) ^ ((uint64_t)(OwnHot() + 7) * 0xC2B2AE3D27D4EB4Full);
            bool panel = relaid || pk != lastPk || bits == nullptr; lastPk = pk;
            DrawHouseNew(W, H, fr, panel);
            static int said2[32] = {}; if (s < 32 && !said2[s]) { int nt = 0; for (auto& b : hsD.items) nt += b.kind == 0; said2[s] = 1; Diag("Wide menus: MM6's screen %d drawn anew - %d buttons (%d with MM6's words on new plates), portrait %d%s, %d other lines", s, (int)hsD.items.size(), nt, hsD.pic, ptW ? "" : " (not in icons.lod)", (int)hsD.free.size()); }
        } else {            // (8.12: no words yet - the same screen, the scene and an empty panel; MM6's own layout never)
            HsData keep; keep.screen = s; hsD = keep;
            LayoutHouseNew(W, H);
            DrawHouseNew(W, H, fr);
        }
        shownAt = GetTickCount(); shownScreen = s; lastKey = ~0ull; lastW = W; lastH = H;
        return bits;
    }
    if (s == 21) {               // (8.41: Create Party drawn anew from MM6's own words and buttons)
        HsRead();
        if (W != lastW || H != lastH || s != shownScreen) { lastW = W; lastH = H; lastKey = ~0ull; }
        uint64_t key = 1469598103934665603ull;
        if (hsD.screen == 21) { for (auto& x : hsD.qr) { for (char c : x.s) key = (key ^ (uint8_t)c) * 1099511628211ull; key = (key ^ (uint64_t)(x.x * 1000 + x.y)) * 1099511628211ull; }
            for (auto& h : hsD.party) key = (key ^ (uint64_t)(h.face * 7 + h.cur)) * 1099511628211ull; }
        key ^= (uint64_t)(HoverCP() + 3) * 0x9E3779B97F4A7C15ull ^ (uint64_t)(cpStat + 5) * 0xC2B2AE3D27D4EB4Full;
        if (key != lastKey) {
            DrawCP(W, H);
            GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
            lastKey = key;
            static int said = 0; if (!said && hsD.screen == 21) { said = 1; Diag("Wide menus: Create Party drawn anew (%d lines, %d buttons of MM6's)", (int)hsD.qr.size(), (int)hsD.raw.size()); }
        }
        shownAt = GetTickCount(); shownScreen = s;
        return bits;
    }
    if (s == 2 && KeyConfigUp()) {   // (8.43: the keyboard controls page)
        HsRead();
        if (W != lastW || H != lastH || s != shownScreen || !kcShown) { lastW = W; lastH = H; lastKey = ~0ull; }
        uint64_t key = 1469598103934665603ull;
        if (hsD.screen == 2) { for (auto& x : hsD.qr) { for (char c : x.s) key = (key ^ (uint8_t)c) * 1099511628211ull; key = (key ^ (uint64_t)(x.x * 1000 + x.y)) * 1099511628211ull; } key ^= hsD.raw.size() * 0x51ull; }
        key ^= (uint64_t)(HoverKC() + 3) * 0x9E3779B97F4A7C15ull;
        if (key != lastKey) { DrawKC(W, H); GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u; lastKey = key; }
        kcShown = true; shownAt = GetTickCount(); shownScreen = s;
        return bits;
    }
    if (s == 2 && kcShown) { kcShown = false; lastKey = ~0ull; LayoutOP(W, H); }
    if (s == 2 || s == 104) {   // (8.34: Options and the party's quick reference, drawn anew)
        if (W != lastW || H != lastH || s != shownScreen) { if (s == 2) LayoutOP(W, H); lastW = W; lastH = H; lastKey = ~0ull; }
        uint64_t key;
        if (s == 2) key = KeyOP();
        else {
            HsRead();
            uint64_t dk = 1469598103934665603ull; if (hsD.screen == 104) for (auto& x : hsD.qr) { for (char c : x.s) dk = (dk ^ (uint8_t)c) * 1099511628211ull; dk = (dk ^ (uint64_t)(x.x * 1000 + x.y)) * 1099511628211ull; }
            POINT hp = {hoverX, hoverY}; key = dk ^ (PtInRect(&qrBack, hp) ? 0x5555ull : 0);
        }
        if (key != lastKey) {
            if (s == 2) DrawOP(W, H); else DrawQR(W, H);
            GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
            lastKey = key;
            static int said[2] = {}; if (!said[s == 2]) { said[s == 2] = 1; Diag("Wide menus: %s drawn for the window (%dx%d)", s == 2 ? "Options" : "the quick reference", W, H); }
        }
        shownAt = GetTickCount(); shownScreen = s;
        return bits;
    }
    if (SplitScreen(s)) {   // (7.98: MM6's own screen in two parts, recomposed every frame)
        if (!fr) return nullptr;
        if (W != lastW || H != lastH || s != shownScreen) { LayoutSplit(W, H); LayoutGM(W, H); LayoutLS(W, H); lastW = W; lastH = H; lastKey = ~0ull; }
        DrawSplit(W, H, fr);
        static int said[32] = {}; if (s < 32 && !said[s]) { said[s] = 1; Diag("Wide menus: MM6's screen %d over the window - its top %ldx%ld, its bottom band %ldx%ld (scaled %.2f / %.2f)", s, spTop.right - spTop.left, spTop.bottom - spTop.top, spBot.right - spBot.left, spBot.bottom - spBot.top, spK1, spK2); }
        shownAt = GetTickCount(); shownScreen = s; lastKey = ~0ull;
        return bits;
    }
    if (s == 903) {                                          // (9.52: MM6 DX9's credits page)
        static uint64_t ck = 0; uint64_t key = (uint64_t)W << 32 | (uint64_t)H;
        if (key != ck || shownScreen != 903 || lastW != W || lastH != H) { DrawCR(W, H); GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u; ck = key; }
        lastKey = ~0ull; lastW = W; lastH = H; shownAt = GetTickCount(); shownScreen = s;
        static int said = 0; if (!said) { said = 1; Diag("Wide menus: MM6 DX9's credits page (the title picture's makers) before MM6's credits"); }
        return bits;
    }
    if (s == 902) {                                          // (9.48: the loading screen, drawn anew at every step MM6 shows)
        DrawLD(W, H, fr);
        GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
        lastKey = ~0ull; lastW = W; lastH = H;
        static int said = 0; if (!said) { said = 1; Diag("Wide menus: MM6's loading screen drawn for the window (%dx%d) - its picture wide, a fire load bar, the revision", W, H); }
        shownAt = GetTickCount(); shownScreen = s;
        return bits;
    }
    if (s == 900 || s == 901) {                              // (8.66: the title / new game screen for the window)
        uint64_t key = (uint64_t)(HoverTT() + 2) | (uint64_t)W << 8 | (uint64_t)H << 24 | (uint64_t)s << 40 | (s == 901 && stH ? (uint64_t)(int)StoryScroll() << 44 : 0);
        if (key != lastKey || s != shownScreen || W != lastW || H != lastH || fr) {   /* (9.45: MM6's own picture is used now - follow it) */
            DrawTT(W, H, s - 900, fr);
            GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
            lastKey = key; lastW = W; lastH = H;
            static int said[2] = {}; if (!said[s - 900]) { said[s - 900] = 1; Diag("Wide menus: MM6's %s drawn for the window (%dx%d)%s", s == 900 ? "title screen" : "new game screen", W, H, " - MM6's own picture in the middle, a soft backdrop beside it, new buttons"); }
        }
        shownAt = GetTickCount(); shownScreen = s;
        return bits;
    }
    bool resized = W != lastW || H != lastH || s != shownScreen;
    if (resized) { LayoutGM(W, H); LayoutLS(W, H); lastW = W; lastH = H; lastKey = ~0ull; if (s != shownScreen) { lsTop = 0; lsLastSel = -1; } }
    uint64_t key;
    if (s == 1) key = (uint64_t)(HoverGM() + 2);
    else {
        FollowSel();
        POINT hp = {hoverX, hoverY}; int hz = RowAt(hp) + 2;
        int bz = PtInRect(&lsOk, hp) ? 1 : PtInRect(&lsBack, hp) ? 2 : PtInRect(&lsUp, hp) ? 3 : PtInRect(&lsDown, hp) ? 4 : PtInRect(&lsDel, hp) ? 5 : PtInRect(&lsName, hp) ? 6 : 0;
        { std::string an; if (SaveDel_Asking(an)) bz += 8 + (PtInRect(&lsAskYes, hp) ? 16 : PtInRect(&lsAskNo, hp) ? 32 : 0); }
        if (Pad_InUse()) bz += 64;
        std::string t = Typing() ? TypedText() : std::string();
        uint64_t th = 1469598103934665603ull; for (char c : t) th = (th ^ (uint8_t)c) * 1099511628211ull;
        key = (uint64_t)hz | (uint64_t)bz << 12 | (uint64_t)(RdI4(0x6A5F6C) & 0xFFF) << 16 | (uint64_t)(lsTop & 0xFFF) << 28 | (uint64_t)(LsCount() & 0xFFF) << 40 | (Typing() ? 1ull << 52 : 0) | (th & 0x7FF) << 53;
    }
    if (key != lastKey) {
        if (s == 1) DrawGM(W, H); else DrawLS(W, H, s == 11);
        GdiFlush(); for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
        lastKey = key;
        static int said[16] = {}; if (s < 16 && !said[s]) { said[s] = 1; Diag("Wide menus: %s drawn for the window (%dx%d) - new artwork, MM6's own buttons and data behind it", s == 1 ? "the game menu" : s == 11 ? "Save Game" : "Load Game", W, H); }
    }
    shownAt = GetTickCount(); shownScreen = s;
    return bits;
}
// the window's point c -> the point of MM6's 640x480 screen to hand it (true while a wide screen is up)
bool WideMenu_Map(POINT c, double& mx, double& my) {
    if (!WideMenu_Active()) return false;
    InterlockedExchange(&hoverX, c.x); InterlockedExchange(&hoverY, c.y);
    int fx, fy; Mm6FreeSpot(fx, fy);
    mx = fx; my = fy;
    if (shownScreen == 902 || shownScreen == 903) return true;                  // (9.48: loading - nothing to click)
    if (shownScreen == 900 || shownScreen == 901) {      // (8.66: a new button - MM6's own under it; elsewhere a spot with none)
        int i = HoverTT(); if (i >= 0 && ttlB[i].src.left < 0) i = -1;   // (9.52: MM6 DX9's own button - no MM6 button under it)
        if (i >= 0) { mx = (ttlB[i].src.left + ttlB[i].src.right) / 2; my = (ttlB[i].src.top + ttlB[i].src.bottom) / 2; } else { mx = 320; my = 300; }
        return true;
    }
    if (shownScreen == 1) { for (int i = 0; i < 6; i++) if (PtInRect(&gm[i].r, c)) { mx = gm[i].mx; my = gm[i].my; } return true; }   // (Settings: the title spot - no MM6 button)
    if (shownScreen == 2 && kcShown) {                    // (8.43: the keyboard page - MM6's own spot, scaled back)
        double k = kcK > 0 ? kcK : 1; mx = (c.x - kcBox.left + 0.5) / k; my = (c.y - kcBox.top + 0.5) / k;
        mx = std::max(0.0, std::min(639.0, mx)); my = std::max(0.0, std::min(479.0, my));
        return true;
    }
    if (shownScreen == 2) { int i = HoverOP(); if (i >= 0) { mx = opC[i].mx; my = opC[i].my; } return true; }   // (8.34)
    if (shownScreen == 104) return true;
    if (shownScreen == 21) {                               // (8.41: each control clicks MM6's own button for it)
        int i = HoverCP(); if (i >= 0) { mx = cpC[i].mx; my = cpC[i].my; }
        return true;
    }
    if (HouseScreen(shownScreen)) {
        bool hit = false;
        if (PtInRect(&hsContent, c) && OwnContent()) { double ax, ay; if (OwnContentMap(c, ax, ay)) { mx = ax; my = ay; } hit = true; }   // (8.18: a card / a cell - or no button)
        else if (PtInRect(&hsContent, c)) { mx = 8 + (c.x - hsContent.left + 0.5) / hsKc; my = 8 + (c.y - hsContent.top + 0.5) / hsKc; hit = true; }
        else if (PtInRect(&hsBand, c)) { mx = (c.x - hsBand.left + 0.5) / hsKb; my = 352 + (c.y - hsBand.top + 0.5) / hsKb; hit = true; }
        else {
            AcquireSRWLockShared(&hsLock);
            for (auto& p : hsPlates) if (p.click && PtInRect(&p.dst, c)) {
                if (p.mp.x >= 0) { mx = p.mp.x; my = p.mp.y; hit = true; break; }   // (8.09: the spot of MM6's own caption)
                double fx = (c.x - p.dst.left + 0.5) / std::max(1L, p.dst.right - p.dst.left), fy = (c.y - p.dst.top + 0.5) / std::max(1L, p.dst.bottom - p.dst.top);
                mx = p.src.left + fx * (p.src.right - p.src.left); my = p.src.top + fy * (p.src.bottom - p.src.top); hit = true; break;
            }
            ReleaseSRWLockShared(&hsLock);
        }
        (void)hit;
        mx = std::max(0.0, std::min(639.0, mx)); my = std::max(0.0, std::min(479.0, my));
        return true;
    }
    if (SplitScreen(shownScreen)) {
        if (PtInRect(&spTop, c)) { mx = (c.x - spTop.left + 0.5) / spK1; my = (c.y - spTop.top + 0.5) / spK1; }
        else if (PtInRect(&spBot, c)) { mx = (c.x - spBot.left + 0.5) / spK2; my = SP_SPLIT + (c.y - spBot.top + 0.5) / spK2; }
        mx = std::max(0.0, std::min(639.0, mx)); my = std::max(0.0, std::min(479.0, my));
        return true;
    }
    RECT r;
    if (PtInRect(&lsOk, c) && Mm6ButtonByAction(164, -1, r)) { mx = (r.left + r.right) / 2; my = (r.top + r.bottom) / 2; }
    else if (PtInRect(&lsBack, c) && Mm6ButtonByAction(166, -1, r)) { mx = (r.left + r.right) / 2; my = (r.top + r.bottom) / 2; }
    return true;
}
// a click (button down) on a redrawn screen that is handled here (true: not passed on)
void Menu_OpenWideSettings();
bool WideMenu_Click(POINT c, bool down) {
    if (WideMenu_Active() && shownScreen == 903) { if (down && GetTickCount() - crStart > 300) crOpen = false; return true; }   // (9.52: back to the title)
    if (WideMenu_Active() && shownScreen == 900) { int i = HoverTT(); if (i >= 0 && i < (int)ttlB.size() && ttlB[i].src.left < 0) { if (down) { crOpen = true; crStart = GetTickCount(); } return true; } }
    if (WideMenu_Active() && shownScreen == 1 && PtInRect(&gmSet, c)) { if (down) Menu_OpenWideSettings(); return true; }   // (8.53)
    if (WideMenu_Active() && HouseScreen(shownScreen)) { int cmd = -1; AcquireSRWLockShared(&hsLock); for (auto& p : hsPlates) if (p.cmd >= 0 && PtInRect(&p.dst, c)) cmd = p.cmd; ReleaseSRWLockShared(&hsLock); if (cmd >= 0) { if (down) Gfx_Command(16, 0, cmd, 0, 0, nullptr); return true; } }   // (8.26: a school of the spell book)
    if (WideMenu_Active() && HouseScreen(shownScreen)) { bool e = false; AcquireSRWLockShared(&hsLock); for (auto& p : hsPlates) if (p.esc && PtInRect(&p.dst, c)) e = true; ReleaseSRWLockShared(&hsLock); if (e) { if (down) Pad_TapKey(BC_RAWKEY | VK_ESCAPE); return true; } }
    if (WideMenu_Active() && HouseScreen(shownScreen) && hsD.screen == shownScreen && !hsD.party.empty()) { bool h = false; for (auto& r : hsCards) if (PtInRect(&r, c)) h = true; if (h) { if (down) HouseCardClick(c); return true; } }
    if (WideMenu_Active() && shownScreen == 21) { if (down) CpClicked(c); return false; }   // (8.41: remember the statistic chosen; MM6 gets the click)
    if (WideMenu_Active() && shownScreen == 104) { if (PtInRect(&qrBack, c)) { if (down) Pad_TapKey(BC_RAWKEY | VK_ESCAPE); } return true; }   // (8.34)
    if (!WideMenu_Active() || shownScreen == 1 || shownScreen == 2 || shownScreen == 21 || shownScreen >= 900 || SplitScreen(shownScreen)) return false;
    if (shownScreen == 12) {                               // (8.34: deleting a saved game, on this screen)
        std::string an;
        if (SaveDel_Asking(an)) { if (down) { if (PtInRect(&lsAskYes, c)) SaveDel_Answer(true); else if (PtInRect(&lsAskNo, c)) SaveDel_Answer(false); } return true; }
        if (PtInRect(&lsDel, c)) { if (down) SaveDel_Open("mouse"); return true; }
    }
    if (shownScreen == 11 && PtInRect(&lsName, c)) {         // (8.36: start typing the chosen slot's name)
        if (down && !Typing()) { int sel = RdI4(0x6A5F6C); if (sel >= 0 && sel < LsCount()) ChooseRow(sel); }
        return true;
    }
    if (PtInRect(&lsUp, c)) { if (down) lsTop = std::max(0, lsTop - std::max(1, lsRows - 1)); return true; }
    if (PtInRect(&lsDown, c)) { if (down) lsTop = std::min(std::max(0, LsCount() - lsRows), lsTop + std::max(1, lsRows - 1)); return true; }
    int i = RowAt(c);
    if (i >= 0) { if (down) ChooseRow(i); return true; }
    return false;
}
bool WideMenu_Wheel(int delta) {
    if (WideMenu_Active() && shownScreen == 901) { InterlockedExchangeAdd(&stWheel, delta > 0 ? -(LONG)(40 * bmH / 480) : (LONG)(40 * bmH / 480)); return true; }   // (8.69: the story scrolls)
    if (WideMenu_Active() && HouseScreen(shownScreen)) {   // (8.25: the person's words scroll)
        if (OwnInfoList()) { POINT p = {hoverX, hoverY}; if (PtInRect(&hsContent, p)) { InterlockedExchangeAdd(&hsListScroll, delta > 0 ? -(LONG)(80 * bmH / 960) : (LONG)(80 * bmH / 960)); return true; } }
        if (hsSpeech.bottom > hsSpeech.top) { POINT p = {hoverX, hoverY}; if (PtInRect(&hsSpeech, p) || true) { InterlockedExchangeAdd(&hsSpeechScroll, delta > 0 ? -(LONG)(60 * bmH / 960) : (LONG)(60 * bmH / 960)); return true; } }
        return false;
    }
    if (!WideMenu_Active() || shownScreen == 1 || shownScreen == 2 || shownScreen == 21 || shownScreen == 104 || shownScreen >= 900 || SplitScreen(shownScreen)) return false;
    lsTop = std::max(0, std::min(std::max(0, LsCount() - lsRows), lsTop - (delta > 0 ? 3 : -3)));
    return true;
}

// 7.99: the redrawn character screen (menu.cpp, drawn with straight alpha) over the marble wall at the window's size
const uint32_t* WideMenu_Compose(const std::vector<uint32_t>& src, int W, int H) {
    if ((int)src.size() < W * H || !Surface(W, H)) return nullptr;
    MakeBg(W, H);
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) {
        uint32_t c = src[i], a = c >> 24, b = bg[i];
        if (a >= 255) { bits[i] = c | 0xFF000000u; continue; }
        if (a == 0) { bits[i] = b; continue; }
        uint32_t o = 0xFF000000u;
        for (int k = 0; k < 24; k += 8) o |= ((((c >> k) & 255) * a + ((b >> k) & 255) * (255 - a)) / 255) << k;
        bits[i] = o;
    }
    lastKey = ~0ull;
    return bits;
}

// 8.00: the marble wall with a word (while a redrawn screen gets its data)
const uint32_t* WideMenu_Waiting(int W, int H, const char* text) {
    if (!Surface(W, H)) return nullptr;
    MakeBg(W, H); memcpy(bits, bg.data(), (size_t)W * H * 4);
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    HFONT f = MakeFont("Georgia", (int)(24 * u), true);
    RECT r = {0, H / 2 - (int)(20 * u), W, H / 2 + (int)(20 * u)}; GoldText(text, r, f, false, uu);
    DeleteObject(f); GdiFlush();
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
    lastKey = ~0ull;
    return bits;
}

// 8.53: the marble wall for MM6 DX9's settings screen (menu.cpp), the same as these screens'
// 8.78: the settings' backdrop in the new look - the new game screen's (the title painting, softened and darkened)
bool WideMenu_ModernBg(uint32_t* dst, int W, int H) {   // (8.80: its own picture - drawn on the menu's thread, nothing shared with the game's screens)
    if (!dst || W < 8 || H < 8) return false;
    static std::vector<uint32_t> cache; static int cW = 0, cH = 0;
    if (cW != W || cH != H || cache.size() != (size_t)W * H) {
        if (!ttl::art[0].tried) ttl::Load(0);
        if (!ttl::art[0].ok || ttl::art[0].px.size() < 1920u * 1080u) return false;
        const int SW = 1920, LW = 240, LH = 135; std::vector<float> sm(LW * LH * 3, 0), t2(LW * LH * 3);
        const uint32_t* P = ttl::art[0].px.data();
        for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) { float r = 0, g = 0, b = 0;
            for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) { uint32_t c = P[(size_t)(y * 8 + j) * SW + x * 8 + i]; r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; }
            float* o = &sm[(y * LW + x) * 3]; o[0] = r / 64; o[1] = g / 64; o[2] = b / 64; }
        for (int pass = 0; pass < 3; pass++) { for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) for (int c = 0; c < 3; c++) { float a = 0; int n = 0;
                for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) { int X = std::max(0, std::min(LW - 1, x + dx)), Y = std::max(0, std::min(LH - 1, y + dy)); a += sm[(Y * LW + X) * 3 + c]; n++; }
                t2[(y * LW + x) * 3 + c] = a / n; } sm.swap(t2); }
        cache.assign((size_t)W * H, 0xFF0C0A08u);
        double sc = std::max((double)W / LW, (double)H / LH), ox = (W - LW * sc) / 2, oy = (H - LH * sc) / 2;
        for (int Y = 0; Y < H; Y++) { double fy = (Y + 0.5 - oy) / sc - 0.5; int y0 = std::max(0, std::min(LH - 1, (int)floor(fy))), y1 = std::min(LH - 1, y0 + 1); double ay = std::max(0.0, std::min(1.0, fy - floor(fy)));
            for (int X = 0; X < W; X++) { double fx = (X + 0.5 - ox) / sc - 0.5; int x0 = std::max(0, std::min(LW - 1, (int)floor(fx))), x1 = std::min(LW - 1, x0 + 1); double ax = std::max(0.0, std::min(1.0, fx - floor(fx)));
                double nx = (X - W * 0.5) / (W * 0.5), ny = (Y - H * 0.5) / (H * 0.5), vig = 0.42 * (1 - 0.35 * (nx * nx + ny * ny) * 0.5);
                uint32_t o = 0xFF000000u;
                for (int c = 0; c < 3; c++) { double v = sm[(y0 * LW + x0) * 3 + c] * (1 - ax) * (1 - ay) + sm[(y0 * LW + x1) * 3 + c] * ax * (1 - ay) + sm[(y1 * LW + x0) * 3 + c] * (1 - ax) * ay + sm[(y1 * LW + x1) * 3 + c] * ax * ay;
                    o |= (uint32_t)std::min(255.0, v * vig) << (16 - 8 * c); }
                cache[(size_t)Y * W + X] = o; } }
        cW = W; cH = H;
    }
    memcpy(dst, cache.data(), (size_t)W * H * 4); return true;
}
bool WideMenu_Marble(uint32_t* dst, int W, int H) { if (!dst || W < 8 || H < 8) return false; MakeBg(W, H); memcpy(dst, bg.data(), (size_t)W * H * 4); return true; }
