// 7.94: MM6's screens redrawn for any screen shape - stage 1: the game menu (Escape: Resume, Controls, New, Load,
// Save, Quit; MM6's screen 1).
//
// MM6's screens are fixed 640x480 pictures with their buttons where MM6's code has them, so a wider picture alone
// cannot work. Each redrawn screen is drawn here at the window's own size and shape - new artwork in the style of
// MM6's interface (veined grey marble, gold-framed plates, gold lettering), made in code, nothing taken from the game -
// and each of its buttons is tied to MM6's own button: the mouse over a new button is handed to MM6 as the middle of
// the old one, so MM6 does exactly what it always did (and highlights, sounds, keyboard keys and the controller keep
// working). Anywhere else the mouse is handed to MM6 on a spot of the old screen with no button.
// [Display] WideMenus = 0: MM6's own screens (at 4:3, 7.91).
#include "common.h"
#include <vector>
#include <cmath>
#include <algorithm>
#include <string>

namespace {
int Ini(const char* k, int d) { return GetPrivateProfileIntA("Display", k, d, (ExeDirPath() + "MM6_DX9.ini").c_str()); }
int RdI4(uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; }

// ---- MM6's game menu (screen 1): its buttons in the 640x480 picture (measured), and the labels
struct Btn { const char* label; int mx, my; RECT r; };      // r: the new button in the window
Btn gm[6] = {{"Resume Game", 127, 180, {}}, {"Controls", 349, 180, {}}, {"New Game", 127, 232, {}},
             {"Load Game", 349, 232, {}}, {"Save Game", 127, 286, {}}, {"Quit", 349, 286, {}}};
const int NEUTRAL_X = 320, NEUTRAL_Y = 60;                  // the old screen's title: no button there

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

void Layout(int W, int H) {
    double u = H / 480.0;
    int bw = (int)(std::min(W * 0.36, 300 * u)), bh = (int)(46 * u), gap = (int)(16 * u);
    int cx = W / 2, y0 = (int)(H * 0.47);
    for (int i = 0; i < 6; i++) {
        int col = i % 2, row = i / 2;
        int l = col == 0 ? cx - gap / 2 - bw : cx + gap / 2, t = y0 + row * (bh + (int)(18 * u));
        gm[i].r = RECT{l, t, l + bw, t + bh};
    }
}
int HoverIndex() {
    POINT p = {hoverX, hoverY};
    for (int i = 0; i < 6; i++) if (PtInRect(&gm[i].r, p)) return i;
    return -1;
}
void Draw(int W, int H) {
    double u = H / 480.0; int uu = std::max(1, (int)lround(u));
    MakeBg(W, H);
    memcpy(bits, bg.data(), (size_t)W * H * 4);
    // a gold frame round the whole window
    GoldFrame(0, 0, W, H, std::max(2, (int)(3 * u)));
    // the title plate
    int tw = (int)std::min(W * 0.86, 760 * u), tl = W / 2 - tw / 2, tt = (int)(26 * u), tb = (int)(150 * u);
    Plate(tl, tt, tl + tw, tb, 1.08f, uu);
    HFONT ft = MakeFont("Georgia", (int)(62 * u), true, false), fs = MakeFont("Georgia", (int)(22 * u), true);
    { RECT r = {tl, tt + (int)(6 * u), tl + tw, tt + (int)(84 * u)}; GoldText("Might and Magic VI", r, ft, false, uu); }
    { RECT r = {tl, tt + (int)(82 * u), tl + tw, tb - (int)(8 * u)}; SetTextCharacterExtra(dc, (int)(6 * u)); GoldText("THE MANDATE OF HEAVEN", r, fs, false, uu); SetTextCharacterExtra(dc, 0); }
    DeleteObject(ft); DeleteObject(fs);
    // the buttons
    int hot = HoverIndex();
    HFONT fb = MakeFont(LabelFace(), (int)(34 * u), true);
    for (int i = 0; i < 6; i++) {
        const RECT& r = gm[i].r;
        Plate(r.left, r.top, r.right, r.bottom, i == hot ? 1.12f : 0.94f, uu);
        GoldText(gm[i].label, r, fb, i == hot, uu);
    }
    DeleteObject(fb);
    GdiFlush();
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) bits[i] |= 0xFF000000u;
}
DWORD shownAt = 0;
}

// the game menu is up and drawn wide (this frame)
static bool GameMenuUp() { return RdI4(0x4BCDD8) == 1; }
bool WideMenu_Want() {
    static int on = -1; if (on < 0) on = Ini("WideMenus", 1) ? 1 : 0;
    return on && GameMenuUp();
}
bool WideMenu_Active() { return shownAt && GetTickCount() - shownAt < 300 && GameMenuUp(); }
// the screen at the window's size (BGRA, top-down) - nullptr: not now
const uint32_t* WideMenu_Frame(int W, int H) {
    if (!WideMenu_Want() || W < 320 || H < 240 || W > 8192 || H > 8192) return nullptr;
    if (!Surface(W, H)) return nullptr;
    int hv = HoverIndex();
    if (W != lastW || H != lastH) { Layout(W, H); hv = HoverIndex(); lastHover = -2; }
    if (W != lastW || H != lastH || hv != lastHover) {
        Draw(W, H); lastW = W; lastH = H; lastHover = hv;
        static int said = 0; if (!said) { said = 1; Diag("Wide menus: the game menu drawn for the window (%dx%d) - new artwork, MM6's own buttons behind it", W, H); }
    }
    shownAt = GetTickCount();
    return bits;
}
// the window's point c -> the point of MM6's 640x480 screen to hand it (true while a wide screen is up)
bool WideMenu_Map(POINT c, double& mx, double& my) {
    if (!WideMenu_Active()) return false;
    InterlockedExchange(&hoverX, c.x); InterlockedExchange(&hoverY, c.y);
    for (int i = 0; i < 6; i++) if (PtInRect(&gm[i].r, c)) { mx = gm[i].mx; my = gm[i].my; return true; }
    mx = NEUTRAL_X; my = NEUTRAL_Y; return true;
}
