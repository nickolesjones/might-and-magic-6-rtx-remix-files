#include <vector>
// Companion mode, "Graphics output" Direct3D 9 / RTX Remix: Direct3D 9 does all the drawing.
// GrayFace's DirectDraw output already goes through DxWrapper into Direct3D 9 (companion.cpp). The Graphics Enhancer
// shows its Full HD frames itself, with GDI from MM6GraphicsEnhancer-FullHDNative.dll (StretchDIBits /
// SetDIBitsToDevice for the frame, PatBlt for the bars; its OpenGL renderer is kept off in this mode). Those three
// calls are taken over here: the pixels go into a Direct3D 9 texture, are drawn into a window-sized canvas (so
// partial updates add up like on a window) and presented with Direct3D 9 - the d3d9.dll next to MM6.exe when there
// is one (RTX Remix), else Windows' own. Anything not understood is passed on to GDI unchanged.
#include "common.h"
#include <math.h>
#include <algorithm>

typedef BOOL (WINAPI *PatBlt_t)(HDC, int, int, int, int, DWORD);
typedef int (WINAPI *SetDIBitsToDevice_t)(HDC, int, int, DWORD, DWORD, int, int, UINT, UINT, const VOID*, const BITMAPINFO*, UINT);
typedef int (WINAPI *StretchDIBits_t)(HDC, int, int, int, int, int, int, int, int, const VOID*, const BITMAPINFO*, UINT, DWORD);
static PatBlt_t realPatBlt;
static SetDIBitsToDevice_t realSetDIBits;
static StretchDIBits_t realStretchDIBits;

static CRITICAL_SECTION cs;
static bool csInit = false, hooked = false, failed = false;
static IDirect3D9* d3d;
static IDirect3DDevice9* dev;
static IDirect3DTexture9* canvas;          // window-sized render target: what the window shows
static IDirect3DTexture9* upload;          // the last source rectangle
static int upW, upH; static D3DFORMAT upFmt;
static HWND devWnd; static int bbW, bbH;
static float g_bbKX = 1, g_bbKY = 1;                                  // (8.74: DxWrapper's picture made the monitor's size: its own draws scaled)
static void FixPP(HWND w, D3DPRESENT_PARAMETERS* pp);
static D3DPRESENT_PARAMETERS pp;
static DWORD lastFrame;

static D3DFORMAT DibFormat(const BITMAPINFO* bmi);
// ---- RTX Remix (Graphics output 2): Remix captures one Direct3D 9 device - DxWrapper's, which shows GrayFace's
// frames. A second device of our own for the enhancer's frames made Remix show one picture frozen (at 640x480 after a
// window / full screen switch). So in this mode the enhancer's frames are drawn into DxWrapper's device: its
// CreateDevice is caught through the vtable of Remix's IDirect3D9 (shared by every object of that DLL), and the frames
// come on the game thread (the bridge script turns the enhancer's blitter thread off, FHD_SetAsync(0)), the same
// thread DxWrapper uses. Its render states are kept with a state block around each frame.
typedef HRESULT (STDMETHODCALLTYPE *CreateDevice_t)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
typedef ULONG (STDMETHODCALLTYPE *Release_t)(IDirect3DDevice9*);
static CreateDevice_t realCreateDevice;

static Release_t realDevRelease;
static IDirect3DDevice9* sharedDev;          // DxWrapper's device (Remix's), nullptr until made / after it is gone
static IDirect3DDevice9* DevOfShared() { return sharedDev; }
typedef HRESULT (STDMETHODCALLTYPE *Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
static Present_t realPresent; static bool ownPresent = false;
// 7.58: without the Graphics Enhancer (stage 1 of standing alone). Its frames no longer come; MM6's own 640x480 frame is
//  shown by DxWrapper. In the game view that frame now goes our way instead: MM6's screen picture (its 16-bit buffer)
//  with its 3D view (MM6's view rectangle) made the key colour, through BlitShared as an enhancer frame was - the
//  GPU world drawn under it, the interface over it - and DxWrapper's own drawing of the frame is left out (its draws
//  dropped while this is on, its Present not passed on). The enhancer, when it is there, keeps its way: this only
//  starts when none of its frames came for 1.5 s. [Display] NoEnhancerWorld = 0 switches it off.
static bool MemOk(uint32_t a, size_t n);
static DWORD lastGeFrame = 0; static bool inOwnDraw = false; static volatile bool noGeActive = false; static bool noGeFrameNow = false;
static bool BlitShared(const void* bits, const BITMAPINFO* bmi, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, HWND wnd);
static bool wideOpaqueNow = false;   // (8.24)
// 7.59: is the Graphics Enhancer installed at all (its loader script there, not renamed .lua.off by launch.exe)
static bool GeInstalled() {
    static int g = -1;
    if (g < 0) g = GetFileAttributesA((ExeDirPath() + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
    return g == 1;
}
// 7.59: MM6 DX9 shows MM6's frames itself (RTX mode, no enhancer frames): DxWrapper's own picture of them did not show
//  in RTX Remix (a plain blue-grey screen: its one textured quad was not taken as the interface)
static bool remixMode = false;            // DxWrapper's device taken (RTX Remix's, or Windows' Direct3D 9 without the enhancer, 7.77)
// 7.87: MM6's own (regular) 3D world - the GPU world switched off - over the whole window at the right proportions. MM6
//  draws its world into a 4:3 box of its 640x480 frame; stretched over a 16:9 screen, people and buildings came out
//  a third too wide. Now its 3D view is scaled the same both ways to cover the window (a little of its top and bottom
//  left out instead of everything pulled sideways), MM6 DX9's own HUD over it as in RTX mode, and the mouse mapped to
//  the same spot of MM6's view. [Display] RegularWorldFill = 0: MM6's own interface, stretched, as before.
static bool RegularFillWanted() {
    static int cfg = -1; if (cfg < 0) cfg = GetPrivateProfileIntA("Display", "RegularWorldFill", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    return cfg == 1 && g_cfg.dx9Output != 0 && g_cfg.ownHud && g_companion && !GpuWorld_Enabled();
}
bool GePresent_RegularFillWanted() { return RegularFillWanted(); }
static RECT regBox = {0, 0, 0, 0}; static DWORD regAt = 0;
bool RegWorld_Image(const uint16_t** px, int* w, int* h); bool RegWorld_View(RECT& v);
static HWND noGeWndFwd();
bool GePresent_WndSize(int& w, int& h) { HWND h0 = noGeWndFwd(); RECT c; if (!h0 || !GetClientRect(h0, &c)) return false; w = c.right; h = c.bottom; return w > 0 && h > 0; }   // where MM6's whole 640x480 frame would lie for that view
static bool NoGeRoute() {
    static int on = -1; if (on < 0) on = GetPrivateProfileIntA("Display", "NoEnhancerWorld", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    // 8.16: a redrawn screen (houses, shops, the game menu, Load / Save) is always MM6 DX9's own - for a moment while a
    //  house opened MM6's own 4:3 house screen went through over the world (old faces, the huge ring)
    { bool WideMenu_Want(); bool WideMenu_Hold(); if (on && remixMode && g_cfg.dx9Output != 0 && !GeInstalled() && (WideMenu_Want() || WideMenu_Hold())) return true; }
    if (!on || !remixMode || g_cfg.dx9Output == 0 || !(GpuWorld_Enabled() || RegularFillWanted())) return false;   // (7.77: the regular Direct3D 9 mode too)
    if (lastGeFrame && GetTickCount() - lastGeFrame < 1500) return false;
    return true;
}
static bool InGameView() {
    const uint32_t WHERE = 0x6107D4, MAIN_MENU_CODE = 0x5F811C, SCREEN = 0x4BCDD8;
    if (IsBadReadPtr((void*)(uintptr_t)WHERE, 4) || IsBadReadPtr((void*)(uintptr_t)MAIN_MENU_CODE, 4) || IsBadReadPtr((void*)(uintptr_t)SCREEN, 4)) return false;
    int where = *(const int32_t*)(uintptr_t)WHERE, mm = *(const int32_t*)(uintptr_t)MAIN_MENU_CODE, scr = *(const int32_t*)(uintptr_t)SCREEN;
    return (where == 1 || where == 2) && mm == -1 && scr == 0;
}
// 7.60: where MM6's 640x480 frame goes in the window - the box GrayFace takes the mouse for (7.59 stretched it over the
//  whole window while GrayFace took the mouse in the 4:3 middle: clicks landed beside the buttons). Measured: the
//  cursor's place in the window against MM6's own mouse (0x6A6120 x, 0x6A6124 y) - the whole window or the 4:3 middle,
//  whichever puts MM6's mouse under the cursor; until it is known, Stretch (whole window) or the 4:3 middle.
static int noGeBoxMode = -1; static DWORD noGeShownAt = 0; static HWND noGeWnd = 0;
static HWND noGeWndFwd() { return noGeWnd ? noGeWnd : devWnd; }
// 7.75: without the enhancer, the game view over the whole window - the world centred on the screen, MM6's 640x480
//  interface not shown, MM6 DX9's own HUD over it. MM6's 3D view sits left of the middle of its frame; RTX Remix takes
//  no off-centre camera, so the camera had to be turned (7.61) and everything upright leaned and swam towards one side
//  when turning or looking up and down - the "drunk" look. With the world filling the screen its centre is the
//  screen's centre: no turn, nothing leans. [Display] FullView = 0: MM6's own interface as before.
static DWORD noGeFullAt = 0; static bool noGeFullNow = false; static bool regFrameNow = false;
static bool NoGeFullWanted() {
    static int cfg = -1; if (cfg < 0) cfg = GetPrivateProfileIntA("Display", "FullView", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    return cfg == 1 && g_cfg.dx9Output != 0 && g_cfg.ownHud && GpuWorld_Enabled();
}
bool GePresent_NoGeFull() { return noGeFullAt && GetTickCount() - noGeFullAt < 400; }
bool CompanionS2COut(POINT& p);   // 7.80: the point MM6 DX9 last handed GrayFace (client), while it moves the mouse
static void NoGeBox(HWND wnd, const RECT& c, RECT& box) {
    int W = c.right, H = c.bottom, bw = std::min(W, H * 4 / 3), bh = bw * 3 / 4, bl = (W - bw) / 2, bt = (H - bh) / 2;
    POINT p; int mx = -1, my = -1;
    if (MemOk(0x6A6120, 8)) { mx = *(const int32_t*)(uintptr_t)0x6A6120; my = *(const int32_t*)(uintptr_t)0x6A6124; }
    // (GrayFace's own box is measured against the point GrayFace was given - MM6 DX9 moves the cursor's point when its
    //  picture is not where GrayFace's is)
    bool got = CompanionS2COut(p) || (GetCursorPos(&p) && ScreenToClient(wnd, &p));
    if (got && p.x > 0 && p.y > 0 && p.x < W - 1 && p.y < H - 1 && mx > 4 && mx < 635 && my > 4 && my < 475) {
        int fx = (int)(p.x * 640LL / W), fy = (int)(p.y * 480LL / H);
        int qx = bw > 0 ? (int)((p.x - bl) * 640LL / bw) : -999, qy = bh > 0 ? (int)((p.y - bt) * 480LL / bh) : -999;
        int ef = std::abs(fx - mx) + std::abs(fy - my), eq = std::abs(qx - mx) + std::abs(qy - my);
        int m = ef <= 4 && eq > 10 ? 1 : eq <= 4 && ef > 10 ? 0 : -1;
        if (m >= 0 && m != noGeBoxMode) {
            noGeBoxMode = m;
            Diag("No Enhancer: GrayFace takes the mouse %s - MM6's frame shown there (cursor %ld,%ld, MM6's mouse %d,%d)", m ? "over the whole window" : "in the 4:3 middle of the window", p.x, p.y, mx, my);
        }
    }
    // (7.78: until measured - without the enhancer GrayFace's picture fills the screen unless StretchNoEnhancer = 0)
    static int stNoGe = -1; if (stNoGe < 0) stNoGe = GetPrivateProfileIntA("Display", "StretchNoEnhancer", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    bool full = noGeBoxMode >= 0 ? noGeBoxMode == 1 : stNoGe == 1;
    box = full ? c : RECT{bl, bt, bl + bw, bt + bh};
}
// 7.80: where MM6's 640x480 picture is SHOWN - the whole window ([Display] StretchNoEnhancer = 1, the default) whatever
//  GrayFace does with the mouse (it keeps menus, character pages and houses at 4:3 even with its stretch on); the mouse
//  is moved from here into GrayFace's box (companion.cpp)
// 7.91: MM6's own screens (anything but the game view) at their own 4:3 shape, as tall as the window - stretched over a
//  wide window their text, faces and pictures came out a third too wide. [Display] MenuAspect = 0: stretched as before.
static int MenuSidesMode() { static int v = -1; if (v < 0) v = std::max(0, std::min(3, (int)GetPrivateProfileIntA("Display", "MenuSides", 3, (ExeDirPath() + "MM6_DX9.ini").c_str()))); return v; }
static bool MenuSides() { return MenuSidesMode() != 0; }
static bool noGeMenuShape = false;           // set by NoGeFrame for the frame being shown
const uint32_t* WideMenu_Frame(int W, int H, const uint16_t* fr);
static void NoGeShowBox(HWND wnd, const RECT& c, RECT& show, RECT& gf) {
    NoGeBox(wnd, c, gf);
    static int fill = -1; if (fill < 0) fill = GetPrivateProfileIntA("Display", "StretchNoEnhancer", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    static int asp = -1; if (asp < 0) asp = GetPrivateProfileIntA("Display", "MenuAspect", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    show = fill ? c : gf;
    if (asp && noGeMenuShape) {
        int W = c.right, H = c.bottom, bw = std::min(W, H * 4 / 3), bh = bw * 3 / 4;
        show = RECT{(W - bw) / 2, (H - bh) / 2, (W - bw) / 2 + bw, (H - bh) / 2 + bh};
    }
}
bool GePresent_GfBox(RECT& r) {
    if (!noGeShownAt || GetTickCount() - noGeShownAt > 400 || !noGeWnd) return false;
    RECT c; if (!GetClientRect(noGeWnd, &c) || c.right <= 0) return false;
    NoGeBox(noGeWnd, c, r); return true;
}
bool GePresent_NoGe() { return noGeActive; }   // 7.74: MM6's own frame shown (no enhancer) - the own HUD is not drawn over it
bool GePresent_NoGeBox(RECT& r) {
    if (!noGeShownAt || GetTickCount() - noGeShownAt > 400 || !noGeWnd) return false;
    if (regAt && GetTickCount() - regAt < 400) { r = regBox; return r.right > r.left; }   // (7.87)
    RECT c; if (!GetClientRect(noGeWnd, &c) || c.right <= 0) return false;
    RECT gf; NoGeShowBox(noGeWnd, c, r, gf); return true;
}
static bool NoGeFrame(HWND wnd, bool keyView) {
    const uint32_t BUFFER_PTR = 0x9B108C, SCREEN_PITCH = 0x971074, VIEW = 0x9DE398;
    if (IsBadReadPtr((void*)(uintptr_t)BUFFER_PTR, 4) || IsBadReadPtr((void*)(uintptr_t)SCREEN_PITCH, 4)) return false;
    uint32_t buf = *(const uint32_t*)(uintptr_t)BUFFER_PTR; int pitch = *(const int32_t*)(uintptr_t)SCREEN_PITCH;
    const int W = 640, H = 480;
    if (!buf || pitch < W || pitch > 4096 || IsBadReadPtr((void*)(uintptr_t)buf, (size_t)pitch * 2 * H)) return false;
    static std::vector<uint16_t> fr; fr.resize((size_t)W * H);
    for (int y = 0; y < H; y++) memcpy(&fr[(size_t)y * W], (const uint16_t*)(uintptr_t)buf + (size_t)y * pitch, W * 2);
    // MM6's 3D view (x1 y1 x2 y2) - the key colour there, the interface round it stays
    int x1 = 8, y1 = 8, x2 = 467, y2 = 351;
    if (!IsBadReadPtr((void*)(uintptr_t)VIEW, 16)) {
        const int32_t* v = (const int32_t*)(uintptr_t)VIEW;
        if (v[0] >= 0 && v[1] >= 0 && v[2] > v[0] + 100 && v[3] > v[1] + 100 && v[2] < W && v[3] < H) { x1 = v[0]; y1 = v[1]; x2 = v[2]; y2 = v[3]; }
    }
    // 7.87: MM6's own world (the GPU world off): its 3D view over the whole window, scaled the same both ways
    if (!GpuWorld_Enabled()) {
        { void GpuWorld_FixSpriteScales(); GpuWorld_FixSpriteScales(); }   // (7.89)
    }
    noGeMenuShape = !keyView;                                   // (7.91)
    // 7.94: MM6's screens redrawn for the window's shape (widemenu.cpp) - the whole window, MM6's buttons behind it
    bool WideChar_Active();
    bool WideMenu_Hold(); const uint32_t* WideMenu_Held(int W, int H);
    { void WideMenu_NoteGame(const uint16_t* f, int w, int h); if (keyView && W == 640 && !GpuWorld_Enabled() && !WideMenu_Hold()) WideMenu_NoteGame(fr.data(), W, H); }   // (8.33: the world behind MM6's messages)
    if (!keyView || WideChar_Active() || WideMenu_Hold()) {   // (8.03: the character screen is up over the game view too - MM6's own was left)
        RECT c; GetClientRect(wnd, &c);
        const uint32_t* wp = nullptr;
        {   // 7.99: the redrawn character screen first
            bool WideChar_Copy(std::vector<uint32_t>& out, int& w, int& h); const uint32_t* WideMenu_Compose(const std::vector<uint32_t>& src, int W, int H);
            static std::vector<uint32_t> cp; int cw = 0, ch = 0;
            if (WideChar_Copy(cp, cw, ch) && cw == c.right && ch == c.bottom) wp = WideMenu_Compose(cp, cw, ch);
        }
        // (8.00: MM6's character screen is never shown while the redrawn one is on - until it is ready, the marble
        //  wall with a word; then the redrawn screen)
        bool Menu_CharSuppressed(); const uint32_t* WideMenu_Waiting(int W, int H, const char* text);
        if (!wp && g_cfg.charNew && MemOk(0x4BCDD8, 4) && (*(const int32_t*)(uintptr_t)0x4BCDD8 == 7 || *(const int32_t*)(uintptr_t)0x4BCDD8 == 10) && !Menu_CharSuppressed() && c.right > 0 && c.bottom > 0)
            wp = WideMenu_Waiting((int)c.right, (int)c.bottom, *(const int32_t*)(uintptr_t)0x4BCDD8 == 10 ? "Opening the chest..." : "Opening the character screen...");
        if (!wp && c.right > 0 && c.bottom > 0) wp = WideMenu_Held((int)c.right, (int)c.bottom);   // (8.17)
        if (!wp && c.right > 0 && c.bottom > 0) wp = WideMenu_Frame((int)c.right, (int)c.bottom, fr.data());
        if (wp) {
            noGeMenuShape = false; regAt = 0;
            struct { BITMAPINFOHEADER h; DWORD m[3]; } wb = {};
            wb.h.biSize = sizeof(BITMAPINFOHEADER); wb.h.biWidth = c.right; wb.h.biHeight = -c.bottom; wb.h.biPlanes = 1; wb.h.biBitCount = 32; wb.h.biCompression = BI_RGB;
            if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
            EnterCriticalSection(&cs);
            noGeFrameNow = true; wideOpaqueNow = true;
            bool ok = BlitShared(wp, (const BITMAPINFO*)&wb, 0, 0, c.right, c.bottom, 0, 0, c.right, c.bottom, wnd);
            if (ok) { noGeShownAt = GetTickCount(); noGeWnd = wnd; }
            noGeFrameNow = false; wideOpaqueNow = false;
            LeaveCriticalSection(&cs);
            if (ok) { g_diag.shownRemix++; Stat_Frame(); return true; }
        }
    }
    if (!GpuWorld_Enabled() && keyView) {
        RECT c; GetClientRect(wnd, &c); if (c.right <= 0 || c.bottom <= 0) return false;
        RECT box, gfBox; NoGeShowBox(wnd, c, box, gfBox);
        const bool fill = !(GetAsyncKeyState(VK_RBUTTON) & 0x8000);   // (right button held: MM6's frame as it is, for its information boxes)
        int sx = 0, sy = 0, sw = W, sh = H, dx = box.left, dy = box.top, dw = box.right - box.left, dh = box.bottom - box.top;
        // 7.88: outdoors MM6 drew the world at the window's size in passes (regworld.cpp): that picture, whole
        const uint16_t* hpx = nullptr; int hw = 0, hh = 0; RECT hv;
        if (fill && RegWorld_Image(&hpx, &hw, &hh) && RegWorld_View(hv)) {
            double kx = c.right / (double)(hv.right - hv.left), ky = c.bottom / (double)(hv.bottom - hv.top);
            regBox = RECT{(LONG)(-hv.left * kx), (LONG)(-hv.top * ky), (LONG)((640 - hv.left) * kx), (LONG)((480 - hv.top) * ky)};
            regAt = GetTickCount(); noGeFullAt = regAt;
            GpuWorld_SetFullView(false, 1.0f, gfBox, (int)c.right, (int)c.bottom);
            struct { BITMAPINFOHEADER h; DWORD m[3]; } hb = {};
            hb.h.biSize = sizeof(BITMAPINFOHEADER); hb.h.biWidth = hw; hb.h.biHeight = -hh; hb.h.biPlanes = 1; hb.h.biBitCount = 16; hb.h.biCompression = BI_BITFIELDS;
            hb.m[0] = 0xF800; hb.m[1] = 0x07E0; hb.m[2] = 0x001F;
            { static int said = 0; if (!said) { said = 1; Diag("Regular world: MM6's world drawn at %dx%d shown over the whole window (%ldx%ld)", hw, hh, c.right, c.bottom); } }
            if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
            EnterCriticalSection(&cs);
            noGeFrameNow = true; noGeFullNow = true; regFrameNow = true;
            bool ok = BlitShared(hpx, (const BITMAPINFO*)&hb, 0, 0, hw, hh, 0, 0, c.right, c.bottom, wnd);
            if (ok) { noGeShownAt = GetTickCount(); noGeWnd = wnd; }
            noGeFrameNow = false; noGeFullNow = false; regFrameNow = false;
            LeaveCriticalSection(&cs);
            if (ok) { g_diag.shownRemix++; Stat_Frame(); return true; }
        }
        if (fill) {
            int vw = x2 - x1 + 1, vh = y2 - y1 + 1;
            double k = std::max(c.right / (double)vw, c.bottom / (double)vh);
            sw = std::max(16, std::min(vw, (int)(c.right / k + 0.5))); sh = std::max(16, std::min(vh, (int)(c.bottom / k + 0.5)));
            sx = x1 + (vw - sw) / 2; sy = y1 + (vh - sh) / 2;
            dx = 0; dy = 0; dw = c.right; dh = c.bottom;
            double kx = c.right / (double)sw, ky = c.bottom / (double)sh;
            regBox = RECT{(LONG)(-sx * kx), (LONG)(-sy * ky), (LONG)((640 - sx) * kx), (LONG)((480 - sy) * ky)};
            regAt = GetTickCount(); noGeFullAt = regAt;
        } else { regAt = 0; noGeFullAt = 0; }
        GpuWorld_SetFullView(false, 1.0f, gfBox, (int)c.right, (int)c.bottom);
        { static int lastF = -1; if (lastF != (int)fill) { lastF = fill; Diag("Regular world (GPU world off): %s", fill ? "MM6's own 3D view over the whole window at its own proportions (part of its top and bottom left out), MM6 DX9's own HUD over it ([Display] RegularWorldFill=1)" : "MM6's frame as it is while the right button is held"); } }
        { static DWORD n = 0; if (fill && GetTickCount() - n > 10000) { n = GetTickCount(); Diag("Regular world: MM6's view %d,%d - %d,%d, shown part %d,%d %dx%d -> window %ldx%ld (x%.2f)", x1, y1, x2, y2, sx, sy, sw, sh, c.right, c.bottom, c.right / (double)sw); } }
        struct { BITMAPINFOHEADER h; DWORD m[3]; } bi = {};
        bi.h.biSize = sizeof(BITMAPINFOHEADER); bi.h.biWidth = W; bi.h.biHeight = -H; bi.h.biPlanes = 1; bi.h.biBitCount = 16; bi.h.biCompression = BI_BITFIELDS;
        bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
        if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
        EnterCriticalSection(&cs);
        noGeFrameNow = true; noGeFullNow = fill; regFrameNow = fill;
        bool ok = BlitShared(fr.data(), (const BITMAPINFO*)&bi, sx, sy, sw, sh, dx, dy, dw, dh, wnd);
        if (ok) { noGeShownAt = GetTickCount(); noGeWnd = wnd; }
        noGeFrameNow = false; noGeFullNow = false; regFrameNow = false;
        LeaveCriticalSection(&cs);
        if (ok) (g_diag.shownRemix++, Stat_Frame());
        return ok;
    }
    regAt = 0;
    // (MM6's right-click information boxes are drawn into its own frame in the game view: while the right button is
    //  held MM6's frame is shown as before, so they can be read)
    const bool full = keyView && NoGeFullWanted() && !(GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    if (full) for (auto& px : fr) px = 0xF81F;                                     // (7.75: the whole frame - the world everywhere)
    else if (keyView) for (int y = y1; y <= y2; y++) for (int x = x1; x <= x2; x++) fr[(size_t)y * W + x] = 0xF81F;
    else {                                                  // (7.59: a menu, the title, a loading picture: as it is -
        int lit = 0;                                        //  an all-black buffer = MM6 not drawing into it: DxWrapper's)
        for (int i = 0; i < 256 && !lit; i++) if (fr[(size_t)((i * 7919) % (W * H))]) lit = 1;
        for (int y = 0; y < H && !lit; y += 15) for (int x = 0; x < W; x += 9) if (fr[(size_t)y * W + x]) { lit = 1; break; }
        if (!lit) return false;
    }
    struct { BITMAPINFOHEADER h; DWORD m[3]; } bi = {};
    bi.h.biSize = sizeof(BITMAPINFOHEADER); bi.h.biWidth = W; bi.h.biHeight = -H; bi.h.biPlanes = 1; bi.h.biBitCount = 16; bi.h.biCompression = BI_BITFIELDS;
    bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
    RECT c; GetClientRect(wnd, &c); if (c.right <= 0 || c.bottom <= 0) return false;
    RECT box, gfBox; NoGeShowBox(wnd, c, box, gfBox);
    // (7.75: the frame's pixels are not square when GrayFace stretches 640x480 over a wide window - the world in full
    //  view is drawn with square pixels: its width scaled by this)
    GpuWorld_SetFullView(full, box.right > box.left && box.bottom > box.top ? ((box.bottom - box.top) / 480.0f) / ((box.right - box.left) / 640.0f) : 1.0f, gfBox, (int)c.right, (int)c.bottom);
    if (keyView) GpuWorld_KeyNoGE(W, H);
    if (full) noGeFullAt = GetTickCount(); else if (keyView) noGeFullAt = 0;
    if (keyView && !full) { static DWORD whyAt = 0; if (GetTickCount() - whyAt > 10000) { whyAt = GetTickCount();
        static int cfgF = -1; if (cfgF < 0) cfgF = GetPrivateProfileIntA("Display", "FullView", 1, (ExeDirPath() + "MM6_DX9.ini").c_str());
        Diag("No Enhancer: game view in MM6's own interface, not over the whole window - FullView %d, RTX %d, own HUD %d, GPU world %d, right button %d", cfgF, g_cfg.dx9Output == 2, g_cfg.ownHud, (int)GpuWorld_Enabled(), (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 1 : 0); } }
    { static int lastFull = -1; if (keyView && lastFull != (int)full) { lastFull = full; Diag("No Enhancer: game view %s", full ? "over the whole window - the world centred on the screen, MM6 DX9's own HUD over it ([Display] FullView=1)" : "in MM6's own interface ([Display] FullView=0)"); } }
    static DWORD lastNote = 0, lastNote2 = 0;
    if (keyView && GetTickCount() - lastNote > 10000) { lastNote = GetTickCount(); Diag("No Enhancer: MM6's own frame with the GPU world in its 3D view (%d,%d - %d,%d of 640x480), shown into RTX Remix (window %ldx%ld)", x1, y1, x2, y2, c.right, c.bottom); }
    if (!keyView && GetTickCount() - lastNote2 > 10000) { lastNote2 = GetTickCount(); Diag("No Enhancer: MM6's own frame (menu / title / loading, screen %d) shown into RTX Remix by MM6 DX9 (window %ldx%ld)", MemOk(0x4BCDD8, 4) ? *(const int32_t*)(uintptr_t)0x4BCDD8 : -9, c.right, c.bottom); }
    if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
    EnterCriticalSection(&cs);
    noGeFrameNow = true; noGeFullNow = full;
    bool ok = BlitShared(fr.data(), (const BITMAPINFO*)&bi, 0, 0, W, H, box.left, box.top, box.right - box.left, box.bottom - box.top, wnd);
    if (ok) { noGeShownAt = GetTickCount(); noGeWnd = wnd; }
    noGeFrameNow = false; noGeFullNow = false;
    LeaveCriticalSection(&cs);
    if (ok) (g_diag.shownRemix++, Stat_Frame());
    else { static DWORD lf = 0; if (GetTickCount() - lf > 10000) { lf = GetTickCount(); Diag("No Enhancer: MM6 DX9 could not show the frame (%s) - DxWrapper's went out", keyView ? "game view" : "menu"); } }
    return ok;
}
typedef HRESULT (STDMETHODCALLTYPE *DrawP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawPUP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIPUP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);
typedef HRESULT (STDMETHODCALLTYPE *StretchRect_t)(IDirect3DDevice9*, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE);
static DrawP_t realDP; static DrawIP_t realDIP; static DrawPUP_t realDPUP; static DrawIPUP_t realDIPUP; static StretchRect_t realSR;
static IDirect3DDevice9* DevOfShared();
static inline bool DropForeign(IDirect3DDevice9* d) { return noGeActive && !inOwnDraw && d == DevOfShared(); }
static void NoteForeignDraw(IDirect3DDevice9* d, const char* what);
static HRESULT STDMETHODCALLTYPE Hk_DP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT a, UINT b) { NoteForeignDraw(d, "DrawPrimitive"); return DropForeign(d) ? D3D_OK : realDP(d, t, a, b); }
static HRESULT STDMETHODCALLTYPE Hk_DIP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, INT a, UINT b, UINT c, UINT e, UINT f) { NoteForeignDraw(d, "DrawIndexedPrimitive"); return DropForeign(d) ? D3D_OK : realDIP(d, t, a, b, c, e, f); }
// 7.59: how DxWrapper draws MM6's frame (once, for the render log): RTX Remix takes only plain screen-space quads as
//  the interface
static void NoteForeignDraw(IDirect3DDevice9* d, const char* what) {
    static bool said = false; if (said || inOwnDraw || d != DevOfShared()) return; said = true;
    DWORD fvf = 0; d->GetFVF(&fvf); IDirect3DVertexShader9* vs = nullptr; IDirect3DPixelShader9* ps = nullptr; d->GetVertexShader(&vs); d->GetPixelShader(&ps);
    Diag("DxWrapper draws MM6's frame with %s: FVF 0x%lX%s, vertex shader %s, pixel shader %s", what, (unsigned long)fvf, (fvf & D3DFVF_XYZRHW) ? " (screen space)" : "", vs ? "yes" : "no", ps ? "yes" : "no");
    if (vs) vs->Release(); if (ps) ps->Release();
}
static HRESULT STDMETHODCALLTYPE Hk_DPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT n, const void* v, UINT s) {
    NoteForeignDraw(d, "DrawPrimitiveUP");
    if (DropForeign(d)) return D3D_OK;
    if (d == sharedDev && (g_bbKX != 1 || g_bbKY != 1) && v && s >= 16 && n > 0 && n < 4096) {   // (8.74: DxWrapper's picture made the monitor's size)
        DWORD fvf = 0; d->GetFVF(&fvf);
        if ((fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW) {
            UINT nv = t == D3DPT_TRIANGLELIST ? n * 3 : t == D3DPT_TRIANGLESTRIP || t == D3DPT_TRIANGLEFAN ? n + 2 : t == D3DPT_LINELIST ? n * 2 : t == D3DPT_LINESTRIP ? n + 1 : n;
            std::vector<uint8_t> c((const uint8_t*)v, (const uint8_t*)v + (size_t)nv * s);
            for (UINT i = 0; i < nv; i++) { float* p = (float*)&c[(size_t)i * s]; p[0] = (p[0] + 0.5f) * g_bbKX - 0.5f; p[1] = (p[1] + 0.5f) * g_bbKY - 0.5f; }
            return realDPUP(d, t, n, c.data(), s);
        }
    }
    return realDPUP(d, t, n, v, s);
}
static HRESULT STDMETHODCALLTYPE Hk_DIPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT a, UINT b, UINT c, const void* i, D3DFORMAT f, const void* v, UINT s) { return DropForeign(d) ? D3D_OK : realDIPUP(d, t, a, b, c, i, f, v, s); }
static HRESULT STDMETHODCALLTYPE Hk_SR(IDirect3DDevice9* d, IDirect3DSurface9* a, const RECT* b, IDirect3DSurface9* c, const RECT* e, D3DTEXTUREFILTERTYPE f) {
    if (DropForeign(d)) return D3D_OK;
    if (d == sharedDev && e && (g_bbKX != 1 || g_bbKY != 1)) {          // (8.74: its rectangle into the back buffer scaled too)
        D3DSURFACE_DESC sd; if (c && SUCCEEDED(c->GetDesc(&sd)) && (e->right > (LONG)sd.Width || e->bottom > (LONG)sd.Height)) {
            RECT r = {(LONG)(e->left * g_bbKX), (LONG)(e->top * g_bbKY), (LONG)(e->right * g_bbKX + 0.5f), (LONG)(e->bottom * g_bbKY + 0.5f)};
            return realSR(d, a, b, c, &r, f);
        }
    }
    return realSR(d, a, b, c, e, f);
}
static bool RouteNoGe(HWND w);
static HRESULT STDMETHODCALLTYPE Hk_Present(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) {
    if (!ownPresent && RouteNoGe(w)) return D3D_OK;
    if (!ownPresent) g_diag.grayFace++;               // DxWrapper showing MM6's / GrayFace's own frame
    HRESULT hr = realPresent(d, a, b, w, r);
    if (FAILED(hr)) Diag_Fail(DR_GDI, hr == D3DERR_DEVICELOST ? "RTX Remix device lost on Present" : "Present into RTX Remix failed");
    return hr;
}
// 7.77: the regular Direct3D 9 mode - DxWrapper may present through Direct3D 9Ex
typedef HRESULT (STDMETHODCALLTYPE *PresentEx_t)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
static PresentEx_t realPresentEx;
static HRESULT STDMETHODCALLTYPE Hk_PresentEx(IDirect3DDevice9Ex* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) {
    if (!ownPresent && RouteNoGe(w)) return D3D_OK;
    if (!ownPresent) g_diag.grayFace++;
    return realPresentEx(d, a, b, w, r, f);
}
static bool RouteNoGe(HWND w) {
    {
        bool route = NoGeRoute(), view = route && InGameView();
        HWND wnd = w ? w : devWnd ? devWnd : GetActiveWindow();
        // 7.60: every frame MM6 DX9 shows instead of DxWrapper's has DxWrapper's own draw dropped (from the next frame
        //  on): its screen-space quad, drawn first, started RTX Remix's interface layer before the world was drawn - the
        //  world under a menu came out flat (not path-traced)
        bool mine = false;
        if (route && (view || !GeInstalled()) && wnd) {   // (7.91: MM6's own screens too - shown at their own shape)
            bool was = noGeActive;
            mine = NoGeFrame(wnd, view);
            noGeActive = mine;
            if (mine) return true;
            if (was) { /* (DxWrapper's draws were dropped: what it drew is gone, MM6 DX9 could not show its own) */ }
        } else noGeActive = false;
    }
    return false;
}
typedef HRESULT (STDMETHODCALLTYPE *Reset_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
static Reset_t realReset;
static IDirect3DTexture9* sharedTex;         // the frame: dynamic (default pool, refilled every frame - as RTX Remix
static bool sharedDynamic = false;           // expects it); let go before DxWrapper resets the device (Hk_Reset)
static int shW, shH; static D3DFORMAT shFmt;
// 4.79: a smooth change between the game view and a menu (or between screens): the last picture of the old one fades
// out over the new one (prevTex, ~0.25 s)
static IDirect3DTexture9* prevTex; static bool prevDynamic = false, prevAlpha = false; static DWORD fadeAt = 0;
static void ReleasePrev() { if (prevTex) { IDirect3DTexture9* t = prevTex; prevTex = nullptr; t->Release(); } }
// 5.97: RTX - the painted sky laid under the interface (managed: kept over a device reset)
static IDirect3DTexture9* skyTex; static int skyTW = 0, skyTH = 0; static unsigned skyTSerial = 0;
static void ReleaseSkyTex() { if (skyTex) { IDirect3DTexture9* t = skyTex; skyTex = nullptr; skyTW = skyTH = 0; t->Release(); } }
// 7.93: new artwork for the sides beside MM6's 4:3 screens - made here, not taken from the game: a grey veined
//  marble wall with a fluted marble pillar (capital and base, gold bands) and a gold trim along the screen's edge, in
//  the style of MM6's own interface. Drawn once for the side's size (left side; the right side is its mirror).
static IDirect3DTexture9* artTex = nullptr; static int artW = 0, artH = 0;
static IDirect3DTexture9* blurTex = nullptr; static IDirect3DDevice9* blurDev = nullptr; static unsigned blurTexSer = 0;   // (8.68)
namespace art {
static float Hash(int x, int y, int s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xFFFFFF) / 16777215.0f; }
static float Noise(float x, float y, int s) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y); float fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = Hash(x0, y0, s), b = Hash(x0 + 1, y0, s), c = Hash(x0, y0 + 1, s), d = Hash(x0 + 1, y0 + 1, s);
    return a * (1 - fx) * (1 - fy) + b * fx * (1 - fy) + c * (1 - fx) * fy + d * fx * fy;
}
static float Fbm(float x, float y, int s) { float t = 0, amp = 1, tot = 0, sc = 1.0f / 128; for (int i = 0; i < 6; i++) { t += amp * Noise(x * sc, y * sc, s + i); tot += amp; amp *= 0.5f; sc *= 2; } return t / tot; }
// marble at (x, y): 0..1 brightness factor (veins dark)
static float Marble(float x, float y, int s) {
    float t = Fbm(x, y, s);
    float v = sinf(x * 0.012f + y * 0.021f + t * 14.0f), v2 = sinf(x * 0.03f - y * 0.008f + Fbm(x, y, s + 50) * 20.0f);
    float vein = 1 - powf(fabsf(v), 0.22f), vein2 = 1 - powf(fabsf(v2), 0.12f);
    return (0.86f + 0.18f * t) * (1 - 0.38f * vein) * (1 - 0.18f * vein2);
}
}
// 8.64: the Enhancer's 16:9 pictures of MM6's title screen and its "new game" screen (Title16x9.bin, Segue16x9.bin):
//  each is MM6's 640x480 screen painted on to the sides (the 4:3 screen sits in its middle 1440 x 1080). Beside MM6's
//  own screen the painted sides are shown instead of the made ones. Which screen MM6 shows is told by its picture: each
//  file ends with the 640x480 screen it was painted from, and a few hundred points of MM6's screen are compared with it
//  (MM6's buttons may be in another language - most points are the painting around them).
//  Format "MM6TTL0n": u32 width, height, a few u32 of layout, the BGRX picture, then the 640x480 RGB565 screen.
namespace wide169 {
struct Pic { std::vector<uint32_t> px; std::vector<uint16_t> ref; bool ok = false, tried = false; };
static Pic pics[2]; static const char* names[2] = {"Title16x9.bin", "Segue16x9.bin"};
static IDirect3DTexture9* tex = nullptr; static IDirect3DDevice9* texDev = nullptr; static int texFor = -1;
static bool Load(int i) {
    Pic& P = pics[i]; if (P.tried) return P.ok; P.tried = true;
    std::string a = ExeDirPath() + "MM6_DX9_Assets\\Menus\\" + names[i], b = ExeDirPath() + "Data\\MM6GraphicsEnhancer-" + names[i];
    FILE* f = fopen(a.c_str(), "rb"); if (!f) f = fopen(b.c_str(), "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> d; if (n > 0 && n < (32 << 20)) { d.resize(n); if (fread(d.data(), 1, n, f) != (size_t)n) d.clear(); } fclose(f);
    const size_t PX = 1920u * 1080u * 4u, REF = 640u * 480u * 2u;
    if (d.size() < 16 + PX + REF || memcmp(d.data(), "MM6TTL", 6) || *(uint32_t*)&d[8] != 1920 || *(uint32_t*)&d[12] != 1080) { Diag("Menus: %s not readable", names[i]); return false; }
    size_t off = d.size() - REF - PX; if (off < 16) return false;
    P.px.resize(1920u * 1080u); for (size_t k = 0; k < P.px.size(); k++) { const uint8_t* q = &d[off + k * 4]; P.px[k] = 0xFF000000u | (uint32_t)q[2] << 16 | (uint32_t)q[1] << 8 | q[0]; }
    P.ref.resize(640 * 480); memcpy(P.ref.data(), &d[d.size() - REF], REF);
    P.ok = true; Diag("Menus: the Enhancer's 16:9 %s", names[i]); return true;
}
// which of the two MM6 shows now (-1: neither); checked 4 times a second, only on MM6's main menu
static int Which() {
    static DWORD at = 0; static int was = -1;
    DWORD now = GetTickCount(); if (now - at < 250) return was; at = now; was = -1;
    if (!MemOk(0x5F811C, 4) || *(volatile int32_t*)0x5F811C == -1) return -1;
    const uint32_t SCR = 0x971068; if (!MemOk(SCR, 0x40028)) return -1;
    int mw = *(int32_t*)(SCR + 4), mh = *(int32_t*)(SCR + 8), mp = *(int32_t*)(SCR + 0xC); uint32_t mbuf = *(uint32_t*)(SCR + 0x40024);
    if (mp >= 1280) mp /= 2;
    if (mw != 640 || mh != 480 || mp < 640 || mp > 4096 || !mbuf || !MemOk(mbuf, (size_t)mp * 2 * 480)) return -1;
    const uint16_t* scr = (const uint16_t*)(uintptr_t)mbuf;
    for (int i = 0; i < 2; i++) {
        if (!Load(i)) continue;
        int good = 0, tot = 0;
        for (int y = 12; y < 480; y += 24) for (int x = 10; x < 640; x += 20) {
            uint16_t a = scr[(size_t)y * mp + x], b = pics[i].ref[(size_t)y * 640 + x]; tot++;
            if (abs((a >> 11) - (b >> 11)) <= 2 && abs(((a >> 5) & 63) - ((b >> 5) & 63)) <= 4 && abs((a & 31) - (b & 31)) <= 2) good++;
        }
        if (good * 100 >= tot * 70) { was = i; break; }
    }
    static int said = -2; if (was != said) { said = was; if (was >= 0) Diag("Menus: MM6's %s screen - the Enhancer's painted sides beside it", was ? "new game" : "title"); }
    return was;
}
static IDirect3DTexture9* Tex(IDirect3DDevice9* d, int i) {
    if (tex && texDev == d && texFor == i) return tex;
    if (tex && texDev == d) tex->Release();
    tex = nullptr; texDev = d; texFor = -1;
    if (!Load(i) || FAILED(d->CreateTexture(1920, 1080, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &tex, NULL))) { tex = nullptr; return nullptr; }
    D3DLOCKED_RECT lr; if (FAILED(tex->LockRect(0, &lr, NULL, 0))) { tex->Release(); tex = nullptr; return nullptr; }
    for (int y = 0; y < 1080; y++) memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, &pics[i].px[(size_t)y * 1920], 1920 * 4);
    tex->UnlockRect(0); texFor = i; return tex;
}
}
static void MakeArt(IDirect3DDevice9* d, int W, int H) {
    if (artTex && artW == W && artH == H) return;
    if (artTex) { artTex->Release(); artTex = nullptr; }
    artW = artH = 0;
    if (W < 8 || H < 8 || W > 4096 || H > 4096) return;
    if (FAILED(d->CreateTexture(W, H, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &artTex, NULL))) { artTex = nullptr; return; }
    D3DLOCKED_RECT lr; if (FAILED(artTex->LockRect(0, &lr, NULL, 0))) { artTex->Release(); artTex = nullptr; return; }
    const float k = H / 1440.0f;                                   // (designed at 1440 rows; scales with the window)
    const float cx = W * 0.5f, pw = std::min(W * 0.52f, 170.0f * k), top = 150 * k, bot = H - 150 * k;
    auto px = [&](int x, int y) -> uint32_t {
        float fx = x / k, fy = y / k;                              // (pattern in design units: the same look at any size)
        float r, g, b;
        float m = art::Marble(fx, fy, 1);
        r = 206 * m; g = 203 * m; b = 196 * m;
        float u = (x - cx) / (pw * 0.5f);
        auto block = [&](float y0, float y1, float wid) {
            if (y < y0 || y >= y1 || fabsf(x - cx) > wid * 0.5f) return false;
            float t = (y - y0) / (y1 - y0), sh = 0.75f + 0.35f * sinf(t * 3.14159f);
            float mm = art::Marble(fx, fy, 3);
            r = 214 * mm * sh; g = 210 * mm * sh; b = 202 * mm * sh; return true;
        };
        auto gold = [&](float y0, float y1, float wid) {
            if (y < y0 || y >= y1 || fabsf(x - cx) > wid * 0.5f) return false;
            float t = (y - y0) / (y1 - y0), sh = 0.55f + 0.55f * sinf(t * 3.14159f);
            r = 255 * sh + 40; g = 215 * sh + 20; b = 90 * sh; return true;
        };
        bool done = block(top - 110 * k, top - 40 * k, pw * 1.45f) || gold(top - 40 * k, top - 28 * k, pw * 1.24f) || block(top - 28 * k, top, pw * 1.2f)
                 || block(bot, bot + 28 * k, pw * 1.2f) || gold(bot + 28 * k, bot + 40 * k, pw * 1.24f) || block(bot + 40 * k, bot + 110 * k, pw * 1.45f);
        if (!done && y >= top && y < bot && fabsf(u) <= 1) {        // the fluted shaft
            float cyl = sqrtf(std::max(0.0f, 1 - u * u)), light = 0.55f + 0.6f * cyl - 0.12f * u;
            float flute = 0.82f + 0.18f * fabsf(cosf(u * 3.14159f * 3.5f));
            float mm = art::Marble(fx, fy, 9);
            r = 222 * mm * light * flute; g = 219 * mm * light * flute; b = 212 * mm * light * flute;
        }
        // the gold trim along the screen's edge (this panel's right side) and a shadow next to the screen
        float gx = W - 14 * k;
        if (x >= gx && x < gx + 10 * k) { float t = (x - gx) / (10 * k), sh = 0.5f + 0.6f * sinf(t * 3.14159f); r = 255 * sh; g = 210 * sh; b = 80 * sh; }
        if (x >= W - 4 * k) { r *= 0.4f; g *= 0.4f; b *= 0.4f; }
        float vig = 0.55f + 0.45f * x / (float)std::max(1, W - 1);  // (darker towards the window's edge)
        r *= vig; g *= vig; b *= vig;
        auto c8 = [](float v) { return (uint32_t)std::max(0.0f, std::min(255.0f, v)); };
        return 0xFF000000u | c8(r) << 16 | c8(g) << 8 | c8(b);
    };
    for (int y = 0; y < H; y++) { uint32_t* row = (uint32_t*)((uint8_t*)lr.pBits + (size_t)y * lr.Pitch); for (int x = 0; x < W; x++) row[x] = px(x, y); }
    artTex->UnlockRect(0);
    artW = W; artH = H;
    Diag("Menus: new side artwork made (%dx%d, marble with a pillar)", W, H);
}
static void LogOnce(const char* m) { Diag_Fail(DR_GDI, m); static std::string last; if (last != m) { last = m; Log("%s", m); } }
// The GPU world gives DxWrapper's device a depth buffer (DdrawOverrideStencilFormat). Direct3D then starts with depth
// testing on, and DxWrapper's own 2D picture (MM6's 640x480 frames - Full HD off, menus) was tested against a depth
// buffer nobody cleared: a black screen in RTX mode. Depth testing is off on that device except while the world draws.
int g_remixBBW = 0, g_remixBBH = 0, g_remixWindowed = 0;
static void NoDepthTest(IDirect3DDevice9* d) { if (d) { d->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); } }
static HRESULT STDMETHODCALLTYPE Hk_Reset(IDirect3DDevice9* d, D3DPRESENT_PARAMETERS* pp) {
    if (d == sharedDev && sharedTex && sharedDynamic) {     // default-pool resources must be gone before a reset
        IDirect3DTexture9* t = sharedTex; sharedTex = nullptr; shW = shH = 0; t->Release();
    }
    if (d == sharedDev) ReleasePrev();
    if (d == sharedDev) GpuWorld_ReleaseShot();
    if (d == sharedDev) FixPP(devWnd, pp);
    HRESULT hr = realReset(d, pp);
    if (SUCCEEDED(hr) && d == sharedDev) {
        NoDepthTest(d);
        if (pp) { g_remixBBW = (int)pp->BackBufferWidth; g_remixBBH = (int)pp->BackBufferHeight; g_remixWindowed = pp->Windowed ? 1 : 0; }
    }
    return hr;
}
static bool PatchSlot(void** slot, void* fn, void** old) {
    DWORD op; if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &op)) return false;
    if (old) *old = *slot;
    *slot = fn; VirtualProtect(slot, sizeof(void*), op, &op); FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
    return true;
}
static IDirect3DTexture9* hudTex[8];
static IDirect3DTexture9* g_rvTex = nullptr; static IDirect3DDevice9* g_rvDev = nullptr;   // (8.56: RTX mode's regular picture)
// 8.71: every texture of ours made on DxWrapper's device - each holds a reference to it. 8.56 - 8.68 added the menus'
//  side art, the painted title sides, the soft picture beside films and the regular picture without counting them: the
//  device's last release never came down to ours, nothing was let go of, and DxWrapper went on with a device still alive
//  (Windows' d3d9.dll crashed writing at 0000000F when the window lost focus or the graphics output was switched)
static int ExtraRefs(IDirect3DDevice9* d) {
    int n = 0; for (auto& t : hudTex) if (t) n++;
    if (artTex) n++; if (wide169::tex && wide169::texDev == d) n++; if (blurTex && blurDev == d) n++; if (g_rvTex && g_rvDev == d) n++;
    return n;
}
static void DropExtras(IDirect3DDevice9* d, bool release) {
    auto drop = [&](IDirect3DTexture9*& t) { if (t) { IDirect3DTexture9* x = t; t = nullptr; if (release) x->Release(); } };
    for (auto& t : hudTex) drop(t);
    drop(artTex); artW = artH = 0;
    if (wide169::texDev == d) { drop(wide169::tex); wide169::texFor = -1; }
    if (blurDev == d) { drop(blurTex); blurTexSer = 0; }
    if (g_rvDev == d) drop(g_rvTex);
}
// 8.72: our textures let go of on DxWrapper's device (regular Direct3D 9 output), guarded: should Windows' d3d9.dll fault
//  on one (MM6_DX9_crash.log: d3d9.dll writing at 0000000F inside ReleaseAll), the rest are forgotten and the game goes
//  on - DxWrapper makes a new device and everything is made again on it - instead of the game closing.
static volatile DWORD g_guardTid = 0; static void* g_guardBuf[5]; static void* g_guardSeh = nullptr; static IDirect3DDevice9* g_guardDev = nullptr;
static LONG CALLBACK GuardVeh(PEXCEPTION_POINTERS e) {
    if (!g_guardTid || g_guardTid != GetCurrentThreadId() || e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    g_guardTid = 0;
    ((NT_TIB*)NtCurrentTeb())->ExceptionList = (struct _EXCEPTION_REGISTRATION_RECORD*)g_guardSeh;   // (the frames under us are left)
    __builtin_longjmp(g_guardBuf, 1);
}
static void DropAllOurs(IDirect3DDevice9* d) {
    DropExtras(d, true);
    if (sharedTex) { IDirect3DTexture9* t = sharedTex; sharedTex = nullptr; shW = shH = 0; t->Release(); }
    ReleasePrev(); ReleaseSkyTex();
    GpuWorld_ReleaseFor(d);
}
static void __attribute__((noinline)) GuardedDropAll(IDirect3DDevice9* d) {
    static PVOID veh = nullptr; if (!veh) veh = AddVectoredExceptionHandler(1, GuardVeh);
    g_guardDev = d; g_guardSeh = (void*)((NT_TIB*)NtCurrentTeb())->ExceptionList;
    if (__builtin_setjmp(g_guardBuf) == 0) {
        g_guardTid = GetCurrentThreadId();
        DropAllOurs(g_guardDev);
        g_guardTid = 0;
        return;
    }
    g_guardTid = 0;
    extern bool g_gwForget;
    IDirect3DDevice9* dd = g_guardDev;
    Log("Direct3D 9: Windows' d3d9.dll faulted letting go of one of our textures - the rest are forgotten, the game goes on");
    g_gwForget = true;
    sharedTex = nullptr; shW = shH = 0; prevTex = nullptr; skyTex = nullptr; skyTW = skyTH = 0;
    DropExtras(dd, false); GpuWorld_ReleaseFor(dd);
    g_gwForget = false;
}
static int HeldOn(IDirect3DDevice9* d) {
    bool ours = d && d == sharedDev;
    return (ours && sharedTex ? 1 : 0) + (ours && prevTex ? 1 : 0) + (ours && skyTex ? 1 : 0) + (ours ? GpuWorld_HeldRefs(d) + ExtraRefs(d) : 0);
}
// 8.72: the window's focus / size changing (DxWrapper lets go of its device and makes a new one then, from its window
//  procedure): in the regular Direct3D 9 output our textures are let go of first, here on the game's own thread with
//  the device whole - not from inside DxWrapper's last Release of it, where Windows' d3d9.dll crashed
static volatile UINT g_wndMsg = 0;
void GePresent_WindowMessage(UINT m, WPARAM w) {
    g_wndMsg = m;
    if (remixMode && g_cfg.dx9Output == 2) return;                    // (RTX Remix: forgotten when it lets go, as before)
    bool change = m == WM_ACTIVATEAPP || (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || (m == WM_SIZE && w == SIZE_MINIMIZED) || m == WM_DISPLAYCHANGE;
    if (!change || !sharedDev) return;
    // (8.79: a focus message while the game still has the front window - our own menu or overlay - changes nothing:
    //  DxWrapper keeps its device then. Only a real switch away lets go of the textures.)
    if (m == WM_ACTIVATEAPP || m == WM_ACTIVATE) { HWND f = GetForegroundWindow(); DWORD pid = 0; if (f) GetWindowThreadProcessId(f, &pid);
        if ((m == WM_ACTIVATEAPP && w) || (f && pid == GetCurrentProcessId())) return; }
    int held = HeldOn(sharedDev);
    if (!held) return;
    Log("Direct3D 9: the window %s - our %d textures let go of now (made again when drawn), before DxWrapper may let go of its device",
        m == WM_ACTIVATEAPP ? (w ? "comes back" : "goes to the background") : m == WM_ACTIVATE ? "loses focus" : m == WM_SIZE ? "is minimised" : "changes display mode", held);
    GuardedDropAll(sharedDev);
}
// 8.74: Windows' d3d9.dll's own destruction of DxWrapper's device faulted after all our textures had gone
//  (MM6_DX9_crash.log v8.73, Alt-Tab: inside the device's last Release). Guarded like our textures: should it fault, the
//  device is left (not destroyed) and the game goes on - DxWrapper makes its new device.
static ULONG __attribute__((noinline)) GuardedRelease(IDirect3DDevice9* d) {
    static PVOID veh = nullptr; if (!veh) veh = AddVectoredExceptionHandler(1, GuardVeh);
    g_guardDev = d; g_guardSeh = (void*)((NT_TIB*)NtCurrentTeb())->ExceptionList;
    static volatile ULONG res; res = 0;
    if (__builtin_setjmp(g_guardBuf) == 0) {
        g_guardTid = GetCurrentThreadId();
        res = realDevRelease(g_guardDev);
        g_guardTid = 0;
        return res;
    }
    g_guardTid = 0;
    Log("Direct3D 9: Windows' d3d9.dll faulted destroying DxWrapper's device - it is left, the game goes on");
    return 0;
}
// 8.74: DxWrapper's back buffer at "native resolution" was the whole Windows desktop - three 2560x1440 monitors made
//  it 7680x1440 (render log), for a game window on one of them: the picture squeezed into the window, RTX Remix
//  (which shows its back buffer 1:1) broken, things not where they belong on screen. A windowed back buffer larger
//  than the monitor the game is on is made that monitor's size; DxWrapper's own screen-space draws are scaled to it.
static void FixPP(HWND w, D3DPRESENT_PARAMETERS* pp) {
    g_bbKX = g_bbKY = 1;
    if (!pp || !pp->Windowed || !pp->BackBufferWidth || !pp->BackBufferHeight) return;
    HWND hw = pp->hDeviceWindow ? pp->hDeviceWindow : w;
    HMONITOR mon = hw ? MonitorFromWindow(hw, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof mi}; if (!mon || !GetMonitorInfoA(mon, &mi)) return;
    int mw = mi.rcMonitor.right - mi.rcMonitor.left, mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
    if (!DxIni("FitPictureToMonitor", 0)) return;                    // (8.75: off - 8.74 squeezed the HUD into a third of the screen)
    if (mw < 640 || mh < 480 || ((int)pp->BackBufferWidth <= mw && (int)pp->BackBufferHeight <= mh)) return;
    Log("Direct3D 9: DxWrapper asked for a %ux%u picture (the whole desktop) - made %dx%d, the monitor the game is on", pp->BackBufferWidth, pp->BackBufferHeight, mw, mh);
    g_bbKX = (float)mw / pp->BackBufferWidth; g_bbKY = (float)mh / pp->BackBufferHeight;
    pp->BackBufferWidth = mw; pp->BackBufferHeight = mh;
}
static ULONG STDMETHODCALLTYPE Hk_DevRelease(IDirect3DDevice9* d) {
    static int depth = 0;                                 // (only the game thread draws into this device)
    if (depth) return realDevRelease(d);                // our own releases below come back through here: pass on
    bool ours = d == sharedDev;
    int held = (ours && sharedTex ? 1 : 0) + (ours && prevTex ? 1 : 0) + (ours && skyTex ? 1 : 0) + (ours ? GpuWorld_HeldRefs(d) + ExtraRefs(d) : 0);
    if (held) {
        depth++;                                          // our textures hold references: drop them first on the last release
        ULONG n = d->AddRef(); realDevRelease(d);        // n = references + 1
        if ((int)n <= held + 2) {                        // DxWrapper's last one + ours
            extern volatile bool g_windowGoing; extern bool g_gwForget;
            if (g_windowGoing) {                         // 5.11: the game is closing - forget ours, release nothing into a device being torn down
                Log("RTX Remix: the game is closing - our %d textures are left to Windows (not released into a device going away)", held);
                g_gwForget = true; sharedTex = nullptr; shW = shH = 0; prevTex = nullptr; skyTex = nullptr;
                DropExtras(d, false);
                GpuWorld_ReleaseFor(d);
                depth--;
                return realDevRelease(d);
            }
            // 6.07: with RTX Remix's bridge, releasing our textures here crashed inside its d3d9.dll (a null call -
            // MM6_DX9_crash.log, the window losing focus): they are let go of without being released (forgotten, as
            // when the game closes); DxWrapper makes a new device and everything is made anew on it
            // 8.71: only with RTX Remix's bridge (Graphics output RTX). In the regular Direct3D 9 mode the device is
            //  Windows' own d3d9.dll: our textures forgotten kept it alive (each holds a reference to it), DxWrapper went
            //  on with a device it thought gone and Windows' d3d9.dll crashed (writing at 0000000F - MM6_DX9_crash.log,
            //  the window losing focus / the graphics output switched). There they are released first, as before 6.07.
            if (remixMode && g_cfg.dx9Output == 2) {
                Log("RTX Remix: DxWrapper lets go of its device - our %d textures are forgotten (not released into RTX Remix's bridge)", held);
                g_gwForget = true; sharedTex = nullptr; shW = shH = 0; prevTex = nullptr; skyTex = nullptr; skyTW = skyTH = 0;
                DropExtras(d, false);
                GpuWorld_ReleaseFor(d);
                g_gwForget = false;
                depth--;
                return realDevRelease(d);
            }
            Log("%s: DxWrapper lets go of its device (window message 0x%X) - our %d textures go first", g_cfg.dx9Output == 2 ? "RTX Remix" : "Direct3D 9", g_wndMsg, held);
            GuardedDropAll(d);
        }
        depth--;
    }
    ULONG r = (ours && !(remixMode && g_cfg.dx9Output == 2)) ? GuardedRelease(d) : realDevRelease(d);
    if (ours && r == 0) { sharedDev = nullptr; Log("RTX Remix: DxWrapper's device released"); }
    return r;
}
volatile bool g_privateDeviceCreate = false;   // the private Full HD device (gpuworld.cpp): not DxWrapper's - not taken
static void TakeDevice(IDirect3DDevice9** out, D3DPRESENT_PARAMETERS* pp);
static HRESULT STDMETHODCALLTYPE Hk_CreateDevice(IDirect3D9* o, UINT a, D3DDEVTYPE t, HWND w, DWORD fl, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    if (g_privateDeviceCreate) return realCreateDevice(o, a, t, w, fl, pp, out);
    FixPP(w, pp);
    HRESULT hr = realCreateDevice(o, a, t, w, fl | D3DCREATE_MULTITHREADED, pp, out);
    if (SUCCEEDED(hr)) TakeDevice(out, pp);
    return hr;
}
typedef HRESULT (STDMETHODCALLTYPE *CreateDeviceEx_t)(IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*, IDirect3DDevice9Ex**);
static CreateDeviceEx_t realCreateDeviceEx; static CreateDevice_t realCreateDevice2;
static HRESULT STDMETHODCALLTYPE Hk_CreateDevice2(IDirect3D9* o, UINT a, D3DDEVTYPE t, HWND w, DWORD fl, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    if (g_privateDeviceCreate) return realCreateDevice2(o, a, t, w, fl, pp, out);
    FixPP(w, pp);
    HRESULT hr = realCreateDevice2(o, a, t, w, fl | D3DCREATE_MULTITHREADED, pp, out);
    if (SUCCEEDED(hr)) TakeDevice(out, pp);
    return hr;
}
static HRESULT STDMETHODCALLTYPE Hk_CreateDeviceEx(IDirect3D9Ex* o, UINT a, D3DDEVTYPE t, HWND w, DWORD fl, D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* dm, IDirect3DDevice9Ex** out) {
    if (g_privateDeviceCreate) return realCreateDeviceEx(o, a, t, w, fl, pp, dm, out);
    FixPP(w, pp);
    HRESULT hr = realCreateDeviceEx(o, a, t, w, fl | D3DCREATE_MULTITHREADED, pp, dm, out);
    if (SUCCEEDED(hr)) TakeDevice((IDirect3DDevice9**)out, pp);
    return hr;
}
static void TakeDevice(IDirect3DDevice9** out, D3DPRESENT_PARAMETERS* pp) {
    if (out && *out) {
        if (sharedTex) { IDirect3DTexture9* t = sharedTex; sharedTex = nullptr; shW = shH = 0; t->Release(); }
        ReleasePrev(); ReleaseSkyTex();
        sharedDev = *out;
        void** vt = *(void***)sharedDev;
        if (!realDevRelease) PatchSlot(&vt[2], (void*)Hk_DevRelease, (void**)&realDevRelease);
        if (!realReset) PatchSlot(&vt[16], (void*)Hk_Reset, (void**)&realReset);
        if (!realPresent) PatchSlot(&vt[17], (void*)Hk_Present, (void**)&realPresent);
        if (!realSR) PatchSlot(&vt[34], (void*)Hk_SR, (void**)&realSR);                 // (7.58: DxWrapper's own drawing of the
        if (!realDP) PatchSlot(&vt[81], (void*)Hk_DP, (void**)&realDP);                 //  frame, left out while MM6 DX9 shows
        if (!realDIP) PatchSlot(&vt[82], (void*)Hk_DIP, (void**)&realDIP);              //  it without the enhancer)
        if (!realDPUP) PatchSlot(&vt[83], (void*)Hk_DPUP, (void**)&realDPUP);
        if (!realDIPUP) PatchSlot(&vt[84], (void*)Hk_DIPUP, (void**)&realDIPUP);
        NoDepthTest(sharedDev);
        if (pp) { g_remixBBW = (int)pp->BackBufferWidth; g_remixBBH = (int)pp->BackBufferHeight; g_remixWindowed = pp->Windowed ? 1 : 0; }
        Diag("RTX Remix device made by DxWrapper: back buffer %ux%u %s", pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, pp && pp->Windowed ? "windowed" : "full screen");
        Log("RTX Remix: DxWrapper's device %p, back buffer %ux%u %s - the enhancer's frames go into it", sharedDev,
            pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, pp && pp->Windowed ? "windowed" : "full screen");
        IDirect3DDevice9Ex* ex = nullptr;
        if (!realPresentEx && SUCCEEDED(sharedDev->QueryInterface(__uuidof(IDirect3DDevice9Ex), (void**)&ex)) && ex) {
            void** vx = *(void***)ex;
            PatchSlot(&vx[121], (void*)Hk_PresentEx, (void**)&realPresentEx);
            ex->Release();
        }
    }
}
void GePresent_HookRemix(HMODULE m) {
    if (realCreateDevice || !m) return;
    typedef IDirect3D9* (WINAPI *Create9)(UINT);
    Create9 f = (Create9)GetProcAddress(m, "Direct3DCreate9");
    IDirect3D9* o = f ? f(D3D_SDK_VERSION) : nullptr;
    if (!o) { Log("RTX Remix: no Direct3D 9 object to hook"); return; }
    void** vt = *(void***)o;
    if (PatchSlot(&vt[16], (void*)Hk_CreateDevice, (void**)&realCreateDevice)) remixMode = true;
    o->Release();
    // (7.77: Windows' Direct3D 9 - DxWrapper may make its device through Direct3D 9Ex)
    typedef HRESULT (WINAPI *Create9Ex)(UINT, IDirect3D9Ex**);
    if (Create9Ex fx = g_cfg.dx9Output != 2 ? (Create9Ex)GetProcAddress(m, "Direct3DCreate9Ex") : nullptr) {
        IDirect3D9Ex* ox = nullptr;
        if (SUCCEEDED(fx(D3D_SDK_VERSION, &ox)) && ox) {
            void** vx = *(void***)ox;
            if (vx[16] != (void*)Hk_CreateDevice) PatchSlot(&vx[16], (void*)Hk_CreateDevice2, (void**)&realCreateDevice2);
            PatchSlot(&vx[20], (void*)Hk_CreateDeviceEx, (void**)&realCreateDeviceEx);
            ox->Release();
        }
    }
    Log("RTX Remix: CreateDevice %s", remixMode ? "hooked" : "NOT hooked");
}
static bool MemOk(uint32_t a, size_t n);
void GpuWorld_KeyToBlackRow(const void* src, int bpp, uint32_t* d, int n);
static bool movieFrame = false;              // a movie frame of our own is going through BlitShared (never keyed)
// one frame of the enhancer into DxWrapper's back buffer, then presented (dst in window client pixels)
// 4.98: MM6 DX9's HUD over the whole window (laid out for its shape, not the enhancer's frame): its three pieces as
// textures, drawn screen-space over the world and the frame
bool Hud_Layer(int i, std::vector<uint32_t>& px, int& x, int& y, int& w, int& h, int& ver, int& refW, int& refH);
void Hud_WindowMode(bool on);
static int hudTexVer[8] = {-1, -1, -1, -1, -1, -1, -1, -1}, hudTexW[8], hudTexH[8]; static IDirect3DDevice9* hudDev;
static std::vector<uint32_t> hudPx[8]; static int hudVer[8] = {-2, -2, -2, -2, -2, -2, -2, -2};
static void DrawHudOverlay(IDirect3DDevice9* d, int bbW, int bbH) {
    if (hudDev != d) { for (auto& t : hudTex) if (t) { t->Release(); t = nullptr; } hudDev = d; for (int i = 0; i < 8; i++) { hudTexVer[i] = -1; hudVer[i] = -2; } }
    for (int i = 0; i < 8; i++) {
        int x, y, w, h, rw, rh;
        if (!Hud_Layer(i, hudPx[i], x, y, w, h, hudVer[i], rw, rh) || w <= 0 || h <= 0 || rw <= 0 || rh <= 0) continue;
        if (!hudTex[i] || hudTexW[i] != w || hudTexH[i] != h) {
            if (hudTex[i]) { hudTex[i]->Release(); hudTex[i] = nullptr; }
            if (FAILED(d->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &hudTex[i], NULL))) { hudTex[i] = nullptr; continue; }
            hudTexW[i] = w; hudTexH[i] = h; hudTexVer[i] = -1;
        }
        if (hudTexVer[i] != hudVer[i] && hudPx[i].size() >= (size_t)w * h) {
            D3DLOCKED_RECT lr;
            if (SUCCEEDED(hudTex[i]->LockRect(0, &lr, NULL, 0))) {
                for (int r = 0; r < h; r++) memcpy((uint8_t*)lr.pBits + (size_t)r * lr.Pitch, &hudPx[i][(size_t)r * w], (size_t)w * 4);
                hudTex[i]->UnlockRect(0); hudTexVer[i] = hudVer[i];
            }
        }
        float kx = (float)bbW / rw, ky = (float)bbH / rh;
        float x0 = x * kx - 0.5f, y0 = y * ky - 0.5f, x1 = (x + w) * kx - 0.5f, y1 = (y + h) * ky - 0.5f;
        struct V { float x, y, z, rhw, u, v; } q[4] = {{x0, y0, 0, 1, 0, 0}, {x1, y0, 0, 1, 1, 0}, {x0, y1, 0, 1, 0, 1}, {x1, y1, 0, 1, 1, 1}};
        d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1); d->SetTexture(0, hudTex[i]);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        D3DTEXTUREFILTERTYPE f = (kx > 0.999f && kx < 1.001f) ? D3DTEXF_POINT : D3DTEXF_LINEAR;
        d->SetSamplerState(0, D3DSAMP_MINFILTER, f); d->SetSamplerState(0, D3DSAMP_MAGFILTER, f);
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
    }
}
// 8.68: a picture of MM6's own shown at 4:3 (the credits, the films, a loading picture...): beside it, the same picture
//  enlarged over the whole window, soft and darker - so every window shape is filled by the picture itself, not bars.
//  Made here from each such frame at 48 x 36 (averaged, softened twice), laid in by the sides' drawing below.
static const int BLW = 48, BLH = 36;
static uint32_t blurPx[BLW * BLH]; static volatile unsigned blurSer = 0;
static void BlurNote(const void* bits, const BITMAPINFO* bmi, int sx, int sy, int sw, int sh, size_t pitch) {
    const BITMAPINFOHEADER& h = bmi->bmiHeader; int H = abs(h.biHeight), bpp = h.biBitCount / 8;
    if ((bpp != 2 && bpp != 4) || sw < 64 || sh < 48) return;
    static float acc[BLW * BLH * 3], tmp[BLW * BLH * 3];
    for (int cy = 0; cy < BLH; cy++) for (int cx = 0; cx < BLW; cx++) {
        float r = 0, g = 0, b = 0; int n = 0;
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {
            int x = sx + (int)((cx + (i + 0.5f) / 4) * sw / BLW), y = sy + (int)((cy + (j + 0.5f) / 4) * sh / BLH);
            int mem = h.biHeight > 0 ? H - 1 - y : y; const uint8_t* row = (const uint8_t*)bits + (size_t)mem * pitch;
            if (bpp == 2) { uint16_t v = ((const uint16_t*)row)[x]; r += ((v >> 11) & 31) * 8.226f; g += ((v >> 5) & 63) * 4.048f; b += (v & 31) * 8.226f; }
            else { uint32_t v = ((const uint32_t*)row)[x]; r += (v >> 16) & 255; g += (v >> 8) & 255; b += v & 255; }
            n++;
        }
        float* a = &acc[(cy * BLW + cx) * 3]; a[0] = r / n; a[1] = g / n; a[2] = b / n;
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < BLH; y++) for (int x = 0; x < BLW; x++) for (int c = 0; c < 3; c++) {
            float t = 0; int n = 0;
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int X = std::max(0, std::min(BLW - 1, x + dx)), Y = std::max(0, std::min(BLH - 1, y + dy)); t += acc[(Y * BLW + X) * 3 + c]; n++; }
            tmp[(y * BLW + x) * 3 + c] = t / n;
        }
        memcpy(acc, tmp, sizeof acc);
    }
    for (int k = 0; k < BLW * BLH; k++) blurPx[k] = 0xFF000000u | (uint32_t)std::min(255.0f, acc[k * 3]) << 16 | (uint32_t)std::min(255.0f, acc[k * 3 + 1]) << 8 | (uint32_t)std::min(255.0f, acc[k * 3 + 2]);
    blurSer++;
}
static bool BlitShared(const void* bits, const BITMAPINFO* bmi, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, HWND wnd) {
    struct OwnG { bool was; OwnG() : was(inOwnDraw) { inOwnDraw = true; } ~OwnG() { inOwnDraw = was; } } ownG;
    Hud_WindowMode(true);
    IDirect3DDevice9* d = sharedDev;
    D3DFORMAT fmt = DibFormat(bmi);
    if (!d) { LogOnce("RTX: no RTX Remix device caught yet - the Full HD frame goes out by GDI"); return false; }
    if (!fmt) { LogOnce("RTX: Full HD frame in a pixel format not handled - GDI"); return false; }
    if (!d || !fmt || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return false;
    if (d->TestCooperativeLevel() != D3D_OK) { LogOnce("RTX: device lost/not reset - frame skipped"); return true; }   // (DxWrapper resets it; GDI would only blank the window)
    const BITMAPINFOHEADER& h = bmi->bmiHeader;
    int W = h.biWidth, H = abs(h.biHeight), bpp = h.biBitCount / 8;
    if (sx < 0 || sy < 0 || sx + sw > W || sy + sh > H) return false;
    size_t pitch = ((size_t)W * h.biBitCount + 31) / 32 * 4;
    bool keyed = !movieFrame && !wideOpaqueNow && (fmt == D3DFMT_R5G6B5 || fmt == D3DFMT_X8R8G8B8) && GpuWorld_TakeKeyed(W, H);
    // 4.61: a frame without the world key (a menu, the character screen, a paused screen) while in a map: its darkened
    // key colour (the world as the enhancer shows it behind menus) becomes see-through, RTX Remix's world drawn under it
    bool menuKey = false;
    // 8.24: a redrawn screen of MM6 DX9's own (houses, shops, rest, the character screen, chests, the game menu...) is
    //  solid - the menus' see-through key (purple / magenta) is not looked for in it: the purple of a portrait's
    //  background, of a gown, let the world through
    if (!keyed && !movieFrame && !wideOpaqueNow && g_cfg.rtxMenuWorld && GpuWorld_Enabled() && (fmt == D3DFMT_R5G6B5 || fmt == D3DFMT_X8R8G8B8)) {
        const uint32_t WHERE = 0x6107D4, MAIN_MENU_CODE = 0x5F811C;    // 1 indoor, 2 outdoor; -1 = in the game
        int where = MemOk(WHERE, 4) ? *(const int32_t*)(uintptr_t)WHERE : 0;
        menuKey = (where == 1 || where == 2) && MemOk(MAIN_MENU_CODE, 4) && *(const int32_t*)(uintptr_t)MAIN_MENU_CODE == -1;
        if (menuKey) keyed = true;
        // 4.99: a game view whose world is still the plain key colour but came without this frame's key note (the
        // enhancer showed the frame again, or keyed it a frame early): taken for a menu, it went out as it was - all
        // magenta, the enhancer's HUD on it. Plain key colour over a good part of the frame = a game view.
        if (menuKey) {
            int n = 0, k = 0, bpp2 = h.biBitCount / 8;
            for (int yy = 0; yy < 24; yy++) {
                int row = sy + sh * (2 * yy + 1) / 48, mem = h.biHeight > 0 ? H - 1 - row : row;
                const uint8_t* r = (const uint8_t*)bits + (size_t)mem * pitch;
                for (int xx = 0; xx < 32; xx++) {
                    int x = sx + sw * (2 * xx + 1) / 64; n++;
                    if (bpp2 == 2) { if (((const uint16_t*)r)[x] == 0xF81F) k++; }
                    else { uint32_t c = ((const uint32_t*)r)[x] & 0xFFFFFF; if ((c >> 16) >= 0xF0 && ((c >> 8) & 255) <= 0x10 && (c & 255) >= 0xF0) k++; }
                }
            }
            if (k * 4 >= n) {
                menuKey = false;
                static DWORD lastNote = 0; if (GetTickCount() - lastNote > 10000) { lastNote = GetTickCount(); Diag("RTX: a game view came without its key note (%d%% plain key colour) - drawn as a game view", k * 100 / n); }
            }
        }
    }
    // 5.09: a game view frame while MM6 shows a dialog over it (leaving a map, a house's door...): handled as a menu -
    // its darkened world see-through to the 3D world, no HUD of MM6 DX9's over it (the dark purple showed, the HUD drawn
    // into it, pieces of the frame cut out)
    if (keyed && !menuKey && Gfx_Screen() > 0) {
        const uint32_t MAIN_MENU_CODE = 0x5F811C;
        if (MemOk(MAIN_MENU_CODE, 4) && *(const int32_t*)(uintptr_t)MAIN_MENU_CODE == -1 && g_cfg.rtxMenuWorld) menuKey = true;
    }
    if (keyed) fmt = D3DFMT_A8R8G8B8;
    if (!keyed && !wideOpaqueNow) BlurNote(bits, bmi, sx, sy, sw, sh, pitch);   // (8.68)
    // 4.79: the kind of picture (game view with the world / a menu over the world / a picture alone) or MM6's screen
    // changed: the last frame stays as prevTex and fades out over the new ones
    {
        static int lastKind = -1, lastScr = -99;
        int kind = movieFrame ? -1 : (keyed && !menuKey) ? 1 : menuKey ? 2 : 3, scr = Gfx_Screen();
        bool change = kind >= 0 && lastKind >= 0 && (kind != lastKind || (scr != lastScr && scr >= 0 && lastScr >= 0));
        if (kind >= 0) { lastKind = kind; lastScr = scr; }
        if (change && g_cfg.smoothMenus && sharedTex) {
            ReleasePrev();
            prevTex = sharedTex; prevDynamic = sharedDynamic; prevAlpha = shFmt == D3DFMT_A8R8G8B8;
            sharedTex = nullptr; shW = shH = 0;
            fadeAt = GetTickCount();
        }
        if (prevTex && GetTickCount() - fadeAt > 400) ReleasePrev();
    }
    if (!sharedTex || shW != sw || shH != sh || shFmt != fmt) {
        if (sharedTex) { sharedTex->Release(); sharedTex = nullptr; }
        sharedDynamic = SUCCEEDED(d->CreateTexture(sw, sh, 1, D3DUSAGE_DYNAMIC, fmt, D3DPOOL_DEFAULT, &sharedTex, NULL));
        if (!sharedDynamic && FAILED(d->CreateTexture(sw, sh, 1, 0, fmt, D3DPOOL_MANAGED, &sharedTex, NULL))) {
            sharedTex = nullptr; LogOnce("RTX: no texture for the Full HD frame (CreateTexture failed)"); return false;
        }
        Log("RTX: Full HD frame %dx%d (%s) -> RTX Remix's device, %s texture", sw, sh, keyed ? "with the GPU world" : "as a picture", sharedDynamic ? "dynamic" : "managed");
        shW = sw; shH = sh; shFmt = fmt;
    }
    D3DLOCKED_RECT lr;
    if (FAILED(sharedTex->LockRect(0, &lr, NULL, sharedDynamic ? D3DLOCK_DISCARD : 0))) { LogOnce("RTX: the frame texture could not be locked"); return false; }
    // keyed: where the world shows through (see-through pixels) - its bounding box, so the interface around it can be
    // drawn as solid pieces (4.24: RTX Remix did not show the one alpha-blended frame over its world: no HUD)
    int hx0 = sw, hy0 = sh, hx1 = -1, hy1 = -1;
    // 6.52: not keyed while in the game (not the main menu), not a movie: the key colour left in it goes black
    const bool unkeyBlack = !keyed && !movieFrame && !wideOpaqueNow && (fmt == D3DFMT_R5G6B5 || fmt == D3DFMT_X8R8G8B8) && MemOk(0x5F811C, 4) && *(const int32_t*)(uintptr_t)0x5F811C == -1;
    static std::vector<uint32_t> rowBuf;
    if (keyed && (int)rowBuf.size() < sw) rowBuf.resize(sw);
    const bool skyOver = keyed && sx == 0 && sw == W && (GpuWorld_SkyPrepare(sw, sh) || true);   // 5.95 / 5.97 (6.01: menus too; the last one kept a moment)
    // 4.26: the interface as solid rectangles (runs of solid pixels, joined over rows while they stay the same): RTX
    // Remix showed neither an alpha-blended nor an alpha-tested frame over its world - the New HUD's party portraits,
    // minimap and clock float over the world, so they were missing. Solid geometry it shows.
    struct Run { int a, b, y0; };
    static std::vector<Run> open, next; static std::vector<RECT> rects;
    open.clear(); rects.clear();
    for (int y = 0; y < sh; y++) {
        int row = sy + y, mem = h.biHeight > 0 ? H - 1 - row : row;
        const uint8_t* src = (const uint8_t*)bits + (size_t)mem * pitch + (size_t)sx * bpp;
        if (keyed) {
            if (menuKey) GpuWorld_MenuKeyRow(src, bpp, rowBuf.data(), sw);
            else GpuWorld_ConvertRow(src, bpp, rowBuf.data(), sw);
            if (sx == 0 && sw == W && !menuKey && !noGeFrameNow) Hud_MaskRow(rowBuf.data(), row, W, H);   // (4.87: game view frames only; 7.60: not MM6's own frame - its interface stays)
            int a = -1, b = -1;
            for (int x = 0; x < sw; x++) if ((rowBuf[x] >> 24) != 0xFF) { a = x; break; }
            if (a >= 0) {
                for (int x = sw - 1; x >= a; x--) if ((rowBuf[x] >> 24) != 0xFF) { b = x; break; }
                if (a < hx0) hx0 = a; if (b > hx1) hx1 = b; if (y < hy0) hy0 = y; hy1 = y;
            }
            // (4.57: the solid-run rectangles of 4.26 are no longer built - unused since 4.27, a pass over every pixel)
            memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, rowBuf.data(), (size_t)sw * 4);
        }
        else if (unkeyBlack) {                                              // (6.52: no purple flash)
            if ((int)rowBuf.size() < sw) rowBuf.resize(sw);
            GpuWorld_KeyToBlackRow(src, bpp, rowBuf.data(), sw);
            uint8_t* dstRow = (uint8_t*)lr.pBits + (size_t)y * lr.Pitch;
            if (fmt == D3DFMT_R5G6B5) { uint16_t* o = (uint16_t*)dstRow; for (int x = 0; x < sw; x++) { uint32_t c = rowBuf[x]; o[x] = (uint16_t)(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31)); } }
            else memcpy(dstRow, rowBuf.data(), (size_t)sw * 4);
        }
        else memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, src, (size_t)sw * bpp);
    }
    sharedTex->UnlockRect(0);
    // 4.28: one picture of what the interface layer holds (see-through = magenta), 15 s into the world, for checking
    // what the enhancer gives (MM6_DX9_hud.bmp next to MM6.exe)
    static DWORD firstKeyed = 0; static bool dumped = true;   // (8.22: no longer written)
    if (keyed && !dumped) {
        if (!firstKeyed) firstKeyed = GetTickCount();
        else if (GetTickCount() - firstKeyed > 15000) {
            dumped = true;
            std::string fn = ExeDirPath() + "MM6_DX9_hud.bmp";
            if (FILE* f = fopen(fn.c_str(), "wb")) {
                int rowB = (sw * 3 + 3) & ~3; uint32_t img = (uint32_t)rowB * sh;
                uint8_t hd[54] = {'B', 'M'}; uint32_t fsz = 54 + img;
                memcpy(hd + 2, &fsz, 4); uint32_t off = 54; memcpy(hd + 10, &off, 4); uint32_t hs = 40; memcpy(hd + 14, &hs, 4);
                int32_t bw = sw, bh = sh; memcpy(hd + 18, &bw, 4); memcpy(hd + 22, &bh, 4); uint16_t pl = 1, bc = 24; memcpy(hd + 26, &pl, 2); memcpy(hd + 28, &bc, 2);
                memcpy(hd + 34, &img, 4);
                fwrite(hd, 1, 54, f);
                std::vector<uint8_t> row(rowB);
                for (int y = sh - 1; y >= 0; y--) {
                    int r0 = sy + y, mem = h.biHeight > 0 ? H - 1 - r0 : r0;
                    const uint8_t* src = (const uint8_t*)bits + (size_t)mem * pitch + (size_t)sx * bpp;
                    GpuWorld_ConvertRow(src, bpp, rowBuf.data(), sw);
                    for (int x = 0; x < sw; x++) { uint32_t c = rowBuf[x]; if (!(c >> 24)) c = 0xFF00FF; row[x * 3] = c & 255; row[x * 3 + 1] = (c >> 8) & 255; row[x * 3 + 2] = (c >> 16) & 255; }
                    fwrite(row.data(), 1, rowB, f);
                }
                fclose(f);
                Diag("RTX: the interface layer of one frame saved as MM6_DX9_hud.bmp (magenta = where the world shows through)");
            }
        }
    }
    IDirect3DSurface9 *bb = nullptr, *oldRt = nullptr;
    if (FAILED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) return false;
    D3DSURFACE_DESC bd; bb->GetDesc(&bd);
    RECT c; GetClientRect(wnd, &c);
    float kx = c.right > 0 ? (float)bd.Width / c.right : 1, ky = c.bottom > 0 ? (float)bd.Height / c.bottom : 1;
    IDirect3DStateBlock9* sb = nullptr;
    d->CreateStateBlock(D3DSBT_ALL, &sb);
    d->GetRenderTarget(0, &oldRt);
    d->SetRenderTarget(0, bb);
    float x0 = dx * kx - 0.5f, y0 = dy * ky - 0.5f, x1 = (dx + dw) * kx - 0.5f, y1 = (dy + dh) * ky - 0.5f;
    struct V { float x, y, z, rhw, u, v; } q[4] = {{x0, y0, 0, 1, 0, 0}, {x1, y0, 0, 1, 1, 0}, {x0, y1, 0, 1, 0, 1}, {x1, y1, 0, 1, 1, 1}};
    // GPU world first (real 3D geometry: what RTX Remix captures), then the frame's interface over it
    // (4.79: a menu frame with nothing see-through still has the world under it - without it RTX Remix's picture had
    //  no world for that frame: a flash while a menu opens)
    // 4.98: the world over the whole window (any screen shape): the projection goes on past the frame's sides
    bool worldDrawn = false;
    if (keyed && sx == 0 && sy == 0 && sw == W && sh == H && dw > 0 && dh > 0) {
        float fpx = (float)W / (dw * kx), fpy = (float)H / (dh * ky);           // frame pixels per back buffer pixel
        GpuWorld_SetExtend(dx * kx * fpx, dy * ky * fpy, ((float)bd.Width - (dx + dw) * kx) * fpx, ((float)bd.Height - (dy + dh) * ky) * fpy);
        worldDrawn = GpuWorld_Draw(d, 0, 0, (int)bd.Width, (int)bd.Height, W, H);
        GpuWorld_SetExtend(0, 0, 0, 0);
        if (!worldDrawn) keyed = false;
    } else if (keyed && !GpuWorld_Draw(d, (int)(dx * kx), (int)(dy * ky), (int)(dw * kx), (int)(dh * ky), W, H)) keyed = false;
    if (!keyed) {                                                           // (a picture alone: the bars black, and the sky's place taken first)
        D3DRECT all = {0, 0, (LONG)bd.Width, (LONG)bd.Height};
        d->Clear(1, &all, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 0, 0), 1.0f, 0);
        if (SUCCEEDED(d->BeginScene())) { GpuWorld_SkyFirst(d); d->EndScene(); }
    }
    if (menuKey && keyed) {
        static DWORD lastMk = 0;
        if (GetTickCount() - lastMk > 5000) { lastMk = GetTickCount(); Diag("RTX: menu over the path-traced world (see-through box %d,%d - %d,%d of %dx%d)", hx0, hy0, hx1 + 1, hy1 + 1, sw, sh); }
    }
    if (keyed && !menuKey && hx1 >= 0) {                                  // the world's box on the back buffer: kept for the menus
        float fx0 = x0 + 0.5f, fy0 = y0 + 0.5f, fw = x1 - x0, fh = y1 - y0;
        GpuWorld_Snapshot(d, bb, (int)(fx0 + fw * hx0 / sw), (int)(fy0 + fh * hy0 / sh), (int)(fx0 + fw * (hx1 + 1) / sw), (int)(fy0 + fh * (hy1 + 1) / sh));
    }
    D3DVIEWPORT9 vp = {0, 0, bd.Width, bd.Height, 0.0f, 1.0f}; d->SetViewport(&vp);
    bool inScene = SUCCEEDED(d->BeginScene());
    d->SetVertexShader(NULL); d->SetPixelShader(NULL);
    // the frame (interface over the GPU world) as an orthographic draw: RTX Remix lays orthographic draws over its
    // path-traced picture as interface (rtx.orthographicIsUI, written into rtx.conf by launch.exe). Pre-transformed
    // (XYZRHW) quads it took for part of the scene once there is real 3D in the frame: everything came out black.
    struct VO { float x, y, z, u, v; } qo[4] = {{x0, y0, 0.5f, 0, 0}, {x1, y0, 0.5f, 1, 0}, {x0, y1, 0.5f, 0, 1}, {x1, y1, 0.5f, 1, 1}};
    {
        D3DMATRIX I = {}, O = {};
        I._11 = I._22 = I._33 = I._44 = 1;
        O._11 = 2.0f / bd.Width; O._22 = -2.0f / bd.Height; O._33 = 1; O._44 = 1;
        O._41 = -1.0f; O._42 = 1.0f;                            // pixels (top left 0,0) -> clip space
        d->SetTransform(D3DTS_WORLD, &I); d->SetTransform(D3DTS_VIEW, &I); d->SetTransform(D3DTS_PROJECTION, &O);
    }
    d->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1);
    d->SetTexture(0, sharedTex);
    d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, keyed ? TRUE : FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetRenderState(D3DRS_STENCILENABLE, FALSE); d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    D3DTEXTUREFILTERTYPE f = ((int)bd.Width == sw && (int)bd.Height == sh) ? D3DTEXF_POINT : D3DTEXF_LINEAR;
    d->SetSamplerState(0, D3DSAMP_MINFILTER, f); d->SetSamplerState(0, D3DSAMP_MAGFILTER, f); d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    // 7.91: MM6's own screens (menus, houses, character pages...) are shown at their own 4:3 shape, as tall as the
    //  window: the sides beside them get the same screen stretched and darkened, not bare black bars
    // 7.92: MenuSides = 2 (the default): the screen's own edge - its stone pillars and marble - carried on outwards,
    //  mirrored strip by strip and a little darker each time, so a wide window is filled in the screen's own style (made
    //  from the picture the game shows, nothing added); 1: the screen stretched and darkened; 0: black
    if (!keyed && noGeFrameNow && !regFrameNow && MenuSides() && (x0 > 2 || y0 > 2)) {
        float bw = (float)bd.Width - 0.5f, bh = (float)bd.Height - 0.5f;
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        int sideW = (int)(x0 + 0.5f);
        // 8.68: on MM6's main menu side (the films, the credits, loading pictures - MainMenuCode not -1) and for the
        //  films: the picture itself, enlarged to cover the window, soft and darker, under the sharp 4:3 one.
        //  [Display] BlurredSides = 0: the made sides as before
        bool blurFill = (movieFrame || (MemOk(0x5F811C, 4) && *(volatile int32_t*)0x5F811C != -1)) && blurSer && DxIni("BlurredSides", 1);
        if (blurFill) {
            if (!blurTex || blurDev != d) { blurTex = nullptr; blurDev = d; if (FAILED(d->CreateTexture(BLW, BLH, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &blurTex, NULL))) blurTex = nullptr; blurTexSer = 0; }
            if (blurTex && blurTexSer != blurSer) { D3DLOCKED_RECT lr; if (SUCCEEDED(blurTex->LockRect(0, &lr, NULL, 0))) { for (int y = 0; y < BLH; y++) memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, &blurPx[y * BLW], BLW * 4); blurTex->UnlockRect(0); blurTexSer = blurSer; } }
            if (!blurTex) blurFill = false;
        }
        if (blurFill) {
            float W2 = (float)bd.Width, H2 = (float)bd.Height, pw = x1 - x0, ph = y1 - y0;
            float sc = std::max(W2 / std::max(1.0f, pw), H2 / std::max(1.0f, ph));       // (cover: the window filled, the rest cut)
            float uw = 1.0f / sc * (W2 / std::max(1.0f, pw)), vh = 1.0f / sc * (H2 / std::max(1.0f, ph));
            float u0 = 0.5f - uw * 0.5f, v0 = 0.5f - vh * 0.5f;
            d->SetTexture(0, blurTex); d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 120, 116, 112));
            VO qb[4] = {{-0.5f, -0.5f, 0.5f, u0, v0}, {bw, -0.5f, 0.5f, u0 + uw, v0}, {-0.5f, bh, 0.5f, u0, v0 + vh}, {bw, bh, 0.5f, u0 + uw, v0 + vh}};
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qb, sizeof(VO));
            d->SetTexture(0, sharedTex);
        } else {
        if (MenuSidesMode() == 3 && x0 > 2) MakeArt(d, sideW, (int)bd.Height);
        if (MenuSidesMode() == 3 && x0 > 2 && artTex) {
            d->SetTexture(0, artTex);
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 255, 255, 255));
            VO ql[4] = {{-0.5f, -0.5f, 0.5f, 0, 0}, {x0, -0.5f, 0.5f, 1, 0}, {-0.5f, bh, 0.5f, 0, 1}, {x0, bh, 0.5f, 1, 1}};
            VO qr[4] = {{x1, -0.5f, 0.5f, 1, 0}, {bw, -0.5f, 0.5f, 0, 0}, {x1, bh, 0.5f, 1, 1}, {bw, bh, 0.5f, 0, 1}};
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, ql, sizeof(VO));
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qr, sizeof(VO));
            d->SetTexture(0, sharedTex);
        } else if (MenuSidesMode() >= 2 && x0 > 2 && sw >= 64) {
            const float S = 24.0f;                                      // frame columns per strip
            float k = (x1 - x0) / (float)sw, ws = S * k, us = S / sw;
            for (int side = 0; side < 2; side++)
                for (int i = 0; i < 64; i++) {
                    float a = side == 0 ? x0 - (i + 1) * ws : x1 + i * ws, b = a + ws;   // the strip's screen span
                    if (side == 0 ? b < -1 : a > bw + 1) break;
                    bool mir = (i % 2) == 0;                            // (next to the screen: its edge mirrored)
                    float uA, uB;                                       // u at a (left) and b (right)
                    if (side == 0) { uA = mir ? us : 0; uB = mir ? 0 : us; }
                    else { uA = mir ? 1.0f : 1.0f - us; uB = mir ? 1.0f - us : 1.0f; }
                    int lv = std::max(110, 235 - 28 * i);
                    d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, lv, lv, lv));
                    VO qs[4] = {{a, y0, 0.5f, uA, 0}, {b, y0, 0.5f, uB, 0}, {a, y1, 0.5f, uA, 1}, {b, y1, 0.5f, uB, 1}};
                    d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qs, sizeof(VO));
                }
        } else {
            VO qb[4] = {{-0.5f, -0.5f, 0.5f, 0, 0}, {bw, -0.5f, 0.5f, 1, 0}, {-0.5f, bh, 0.5f, 0, 1}, {bw, bh, 0.5f, 1, 1}};
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 70, 70, 70));
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qb, sizeof(VO));
        }
        }   // (8.68: the made sides)
        // 8.64: MM6's title / new game screen - the Enhancer's painted sides over the made ones (the middle is MM6's screen)
        if (x0 > 2 && DxIni("PaintedMenuSides", 1)) { int wi = wide169::Which(); if (wi >= 0) if (IDirect3DTexture9* wt = wide169::Tex(d, wi)) {
            float k = (y1 - y0) / 1080.0f, xc = (x0 + x1) * 0.5f, l = xc - 960 * k, r = xc + 960 * k;
            d->SetTexture(0, wt); d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 255, 255, 255));
            // 8.65: any window shape. Up to 16:9 (16:10, 5:4...) the painting as it is, cut at the window's edge round MM6's
            //  screen in the middle. Wider (21:9, 32:9...) each side's painted band (its 240 columns beside MM6's screen)
            //  reaches the window's edge: next to MM6's screen at its own scale, drawn out more and more towards the edge
            //  (a smooth curve, no seams, nothing mirrored or repeated).
            float sw2 = x0, g = sw2 / (240 * k);
            if (g <= 1.001f) {
                VO qw[4] = {{l, y0, 0.5f, 0, 0}, {r, y0, 0.5f, 1, 0}, {l, y1, 0.5f, 0, 1}, {r, y1, 0.5f, 1, 1}};
                d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qw, sizeof(VO));
            } else {
                // src(t) = 240 ln(1 + c t) / ln(1 + c): at MM6's edge one column per column (its slope there is g), always
                //  rising, drawn out more towards the window's edge; c found by halving
                const int N = 32; float c = 1;
                { float lo = 1e-4f, hi = 1e7f; for (int it = 0; it < 80; it++) { float m = sqrtf(lo * hi); if (m / logf(1 + m) < g) lo = m; else hi = m; } c = sqrtf(lo * hi); }
                auto src = [&](float t) { return 240.0f * logf(1 + c * t) / logf(1 + c); };   // (columns out from MM6's edge)
                for (int side = 0; side < 2; side++)
                    for (int n = 0; n < N; n++) {
                        float t0 = (float)n / N, t1 = (float)(n + 1) / N;
                        float sA = side == 0 ? x0 - t0 * sw2 : x1 + t0 * sw2, sB = side == 0 ? x0 - t1 * sw2 : x1 + t1 * sw2;
                        float uA = side == 0 ? (240 - src(t0)) / 1920.0f : (1680 + src(t0)) / 1920.0f, uB = side == 0 ? (240 - src(t1)) / 1920.0f : (1680 + src(t1)) / 1920.0f;
                        float xa = std::min(sA, sB), xb = std::max(sA, sB), ua = sA < sB ? uA : uB, ub = sA < sB ? uB : uA;
                        VO qs[4] = {{xa, y0, 0.5f, ua, 0}, {xb, y0, 0.5f, ub, 0}, {xa, y1, 0.5f, ua, 1}, {xb, y1, 0.5f, ub, 1}};
                        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qs, sizeof(VO));
                    }
            }
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 255, 255, 255));
            d->SetTexture(0, sharedTex);
        } }
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, f); d->SetSamplerState(0, D3DSAMP_MAGFILTER, f);
    }
    if (!keyed || (hx1 < 0 && !menuKey)) d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qo, sizeof(VO));
    else {
        // 4.27: the interface over the world as a pre-transformed (screen space, XYZRHW) draw, alpha-blended. The render
        // log of 4.26 showed 402 solid orthographic rectangles going to RTX Remix and none on screen: with 3D in the frame
        // Remix does not lay orthographic draws over its picture. Screen-space draws are what games' own interfaces use
        // and what Remix rasterizes over the path-traced world. (Before 4.16 a screen-space frame "made everything black"
        // - that was the world having no light, fixed since.)
        d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        // 8.56: Select / Back in RTX mode - the regular picture (the world drawn on the graphics card without ray tracing)
        //  over RTX Remix's whole world box, the interface over it
        bool GpuWorld_RegularImage(int fw, int fh, const uint32_t** px, int* w, int* h, unsigned* serial);
        const uint32_t* rpx; int rvw, rvh; unsigned rser; bool regPic = false;
        if (GpuWorld_RegularImage((int)(x1 - x0 + 1), (int)(y1 - y0 + 1), &rpx, &rvw, &rvh, &rser)) {
            IDirect3DTexture9*& rvTex = g_rvTex; static int rtw = 0, rth = 0; IDirect3DDevice9*& rvDev = g_rvDev;
            if (rvDev != d || rtw != rvw || rth != rvh) { if (rvTex && rvDev == d) rvTex->Release(); rvTex = nullptr; rvDev = d; rtw = rth = 0;
                if (SUCCEEDED(d->CreateTexture(rvw, rvh, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &rvTex, NULL))) { rtw = rvw; rth = rvh; } else rvTex = nullptr; }
            D3DLOCKED_RECT rl;
            if (rvTex && SUCCEEDED(rvTex->LockRect(0, &rl, NULL, 0))) {
                for (int yy = 0; yy < rvh; yy++) memcpy((uint8_t*)rl.pBits + (size_t)yy * rl.Pitch, rpx + (size_t)yy * rvw, (size_t)rvw * 4);
                rvTex->UnlockRect(0);
                struct RV { float x, y, z, rhw, u, v; };
                RV qv[4] = {{x0 - 0.5f, y0 - 0.5f, 0.5f, 1, 0, 0}, {x1 + 0.5f, y0 - 0.5f, 0.5f, 1, 1, 0}, {x0 - 0.5f, y1 + 0.5f, 0.5f, 1, 0, 1}, {x1 + 0.5f, y1 + 0.5f, 0.5f, 1, 1, 1}};
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
                d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
                d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
                d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
                d->SetTexture(0, rvTex); d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, qv, sizeof(RV));
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
                d->SetTexture(0, sharedTex); d->SetSamplerState(0, D3DSAMP_MINFILTER, f); d->SetSamplerState(0, D3DSAMP_MAGFILTER, f);
                regPic = true;
            }
        }
        // 5.97: the painted sky first (where nothing stands in front of it, soft at the edges), the interface over it
        const uint32_t* spx; int skw, skh; unsigned sser;
        if (!regPic && skyOver && GpuWorld_SkyImage(&spx, &skw, &skh, &sser)) {
            if (!skyTex || skyTW != skw || skyTH != skh) {
                ReleaseSkyTex();
                if (SUCCEEDED(d->CreateTexture(skw, skh, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &skyTex, NULL))) { skyTW = skw; skyTH = skh; skyTSerial = 0; }
                else skyTex = nullptr;
            }
            if (skyTex && skyTSerial != sser) {
                D3DLOCKED_RECT sl;
                if (SUCCEEDED(skyTex->LockRect(0, &sl, NULL, 0))) {
                    for (int yy = 0; yy < skh; yy++) memcpy((uint8_t*)sl.pBits + (size_t)yy * sl.Pitch, spx + (size_t)yy * skw, (size_t)skw * 4);
                    skyTex->UnlockRect(0); skyTSerial = sser;
                }
            }
            static DWORD skyLog = 0;
            if (GetTickCount() - skyLog > 15000) { skyLog = GetTickCount(); Diag("RTX sky: laid in under the interface (%dx%d%s)", skw, skh, skyTex ? "" : " - but no texture for it on RTX Remix's device"); }
            if (skyTex) {
                GpuWorld_DrawSkyScreen(d, skyTex, x0 + 0.5f, y0 + 0.5f, x1 + 0.5f, y1 + 0.5f);   // 6.03: the sky itself, full sharpness
                d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
                d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
                d->SetTexture(0, sharedTex);
                d->SetSamplerState(0, D3DSAMP_MINFILTER, f); d->SetSamplerState(0, D3DSAMP_MAGFILTER, f);
            }
        }
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(q[0]));
        int bx0 = hx0, by0 = hy0, bx1 = hx1 + 1, by1 = hy1 + 1;
        static int lastBox = -1;
        if (lastBox != bx0 + by0 * 7 + bx1 * 13 + by1 * 17) { lastBox = bx0 + by0 * 7 + bx1 * 13 + by1 * 17; Diag("RTX: interface over the world as a screen-space draw (world box %d,%d - %d,%d of %dx%d)", bx0, by0, bx1, by1, sw, sh); }
    }
    (void)q;
    if (((keyed && !menuKey) || regFrameNow) && (!noGeFrameNow || noGeFullNow)) DrawHudOverlay(d, (int)bd.Width, (int)bd.Height);   // (7.58: not over MM6's own interface)   // 4.98: MM6 DX9's HUD over the whole window
    // 4.79: the old picture fading out on top (screen space, like the interface)
    if (prevTex) {
        float t = (GetTickCount() - fadeAt) / 250.0f;
        if (t < 1) {
            DWORD a = (DWORD)((1 - t) * (1 - t) * 255);
            d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
            d->SetTexture(0, prevTex);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
            d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(a, 255, 255, 255));
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, prevAlpha ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
            d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(q[0]));
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        } else ReleasePrev();
    }
    if (inScene) d->EndScene();
    d->SetTexture(0, NULL);
    if (oldRt) { d->SetRenderTarget(0, oldRt); oldRt->Release(); }
    if (sb) { sb->Apply(); sb->Release(); }
    bb->Release();
    ownPresent = true; d->Present(NULL, NULL, NULL, NULL); ownPresent = false;
    if (!movieFrame) lastFrame = GetTickCount();
    return true;
}

// GPU world below 1080 lines on screen (a small window, a low resolution): drawn at 1080 lines (or more) into its own
// picture and scaled down into the window - always at least 1080p detail (Normal mode; RTX Remix draws at its picture)
static IDirect3DTexture9* ssRT; static IDirect3DSurface9* ssDS; static int ssW, ssH;
static void ReleaseSS() {
    if (ssRT) { ssRT->Release(); ssRT = nullptr; }
    if (ssDS) { ssDS->Release(); ssDS = nullptr; }
    ssW = ssH = 0;
}
static void ReleaseDefault() {
    ReleaseSS();
    GpuWorld_ReleaseShot();
    if (canvas) { canvas->Release(); canvas = nullptr; }
    if (upload) { upload->Release(); upload = nullptr; }
    upW = upH = 0;
}
static bool CreateDefault() {
    if (FAILED(dev->CreateTexture(bbW, bbH, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &canvas, NULL))) return false;
    IDirect3DSurface9* s; canvas->GetSurfaceLevel(0, &s); dev->ColorFill(s, NULL, D3DCOLOR_XRGB(0, 0, 0)); s->Release();
    return true;
}
// device for the game window at its client size (created, reset or rebuilt as needed)
static bool Ensure(HWND w) {
    RECT c; if (!GetClientRect(w, &c) || c.right < 16 || c.bottom < 16) { Diag_Fail(DR_GDI, "the game window has no size (minimized?)"); return false; }
    if (!d3d) {
        typedef IDirect3D9* (WINAPI *Create9)(UINT);
        HMODULE m = LoadLibraryA("d3d9.dll");
        Create9 f = m ? (Create9)GetProcAddress(m, "Direct3DCreate9") : nullptr;
        d3d = f ? f(D3D_SDK_VERSION) : nullptr;
        if (!d3d) { Log("enhancer frames: no Direct3D 9 - left to GDI"); Diag("PROBLEM: no Direct3D 9 (d3d9.dll) - the enhancer's frames go out by GDI"); failed = true; return false; }
        char p[MAX_PATH] = ""; if (m) GetModuleFileNameA(m, p, MAX_PATH);
        Log("enhancer frames -> Direct3D 9 (%s)", p);
    }
    if (dev && (devWnd != w || c.right != bbW || c.bottom != bbH)) {
        if (devWnd != w) { ReleaseDefault(); dev->Release(); dev = nullptr; }
        else {
            ReleaseDefault(); bbW = c.right; bbH = c.bottom; pp.BackBufferWidth = bbW; pp.BackBufferHeight = bbH;
            if (FAILED(dev->Reset(&pp)) || !CreateDefault()) { ReleaseDefault(); dev->Release(); dev = nullptr; }
        }
    }
    if (!dev) {
        bbW = c.right; bbH = c.bottom; devWnd = w;
        memset(&pp, 0, sizeof pp);
        pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = w;
        pp.BackBufferWidth = bbW; pp.BackBufferHeight = bbH; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.BackBufferCount = 1;
        pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8;   // the GPU world
        // VSync off (default): unlocked frame rate; on: one frame per refresh
        pp.PresentationInterval = g_cfg.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
        DWORD fl = D3DCREATE_FPU_PRESERVE | D3DCREATE_MULTITHREADED;
        bool made = SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, w, fl | D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev));
        if (!made) { pp.AutoDepthStencilFormat = D3DFMT_D16; made = SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, w, fl | D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)); }
        if (!made && FAILED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, w, fl | D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev))) {
            dev = nullptr; Log("enhancer frames: CreateDevice failed - left to GDI"); Diag("PROBLEM: Direct3D 9 CreateDevice failed for the game window - the enhancer's frames go out by GDI for the rest of this game"); failed = true; return false;
        }
        if (!CreateDefault()) { ReleaseDefault(); dev->Release(); dev = nullptr; failed = true; return false; }
    }
    HRESULT hr = dev->TestCooperativeLevel();
    if (hr == D3DERR_DEVICELOST) { Diag_Fail(DR_GDI, "Direct3D 9 device lost (alt-tab / mode change) - waiting for it"); return false; }
    if (hr == D3DERR_DEVICENOTRESET) {
        ReleaseDefault();
        if (FAILED(dev->Reset(&pp)) || !CreateDefault()) return false;
    }
    return true;
}
static void Show() {
    IDirect3DSurface9 *src, *bb;
    canvas->GetSurfaceLevel(0, &src);
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) {
        dev->StretchRect(src, NULL, bb, NULL, D3DTEXF_NONE);
        bb->Release();
        dev->Present(NULL, NULL, NULL, NULL);
    }
    src->Release();
    lastFrame = GetTickCount();
}

static bool DrawWorldOwn(int dx, int dy, int dw, int dh, int W, int H) {
    // lines to draw with: Render resolution (480p ... 4K), or fit to the screen - at least 1080 there (4.10)
    int lines = g_cfg.renderH > 0 ? g_cfg.renderH : std::max(dh, 1080);
    if (g_cfg.renderH <= 0 && g_cfg.winH > lines && !Companion_IsFullscreen()) lines = g_cfg.winH;   // a window size bigger than the screen
    if (lines == dh || dw <= 0 || dh <= 0) return GpuWorld_Draw(dev, dx, dy, dw, dh, W, H);
    int th = lines, tw = (int)((long long)dw * lines / dh);
    static int failW = 0, failH = 0;                        // a size the card could not make: not tried every frame
    if (tw > 8192 || (tw == failW && th == failH)) return GpuWorld_Draw(dev, dx, dy, dw, dh, W, H);
    if (!ssRT || ssW != tw || ssH != th) {
        ReleaseSS();
        if (FAILED(dev->CreateTexture(tw, th, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &ssRT, NULL))) ssRT = nullptr;
        if (ssRT && FAILED(dev->CreateDepthStencilSurface(tw, th, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &ssDS, NULL))
                 && FAILED(dev->CreateDepthStencilSurface(tw, th, D3DFMT_D16, D3DMULTISAMPLE_NONE, 0, TRUE, &ssDS, NULL))) ssDS = nullptr;
        if (!ssRT || !ssDS) { ReleaseSS(); failW = tw; failH = th; Log("GPU world: no %dx%d picture - drawn at the window's size", tw, th); }
        else { ssW = tw; ssH = th; Log("GPU world: drawn at %dx%d, scaled to %dx%d", tw, th, dw, dh); Diag("GPU world: drawn at %dx%d, scaled to the window's %dx%d", tw, th, dw, dh); }
    }
    if (!ssRT) return GpuWorld_Draw(dev, dx, dy, dw, dh, W, H);
    IDirect3DSurface9 *rt = nullptr, *ds = nullptr, *ss = nullptr;
    dev->GetRenderTarget(0, &rt); dev->GetDepthStencilSurface(&ds);
    ssRT->GetSurfaceLevel(0, &ss);
    dev->SetRenderTarget(0, ss); dev->SetDepthStencilSurface(ssDS);
    bool ok = GpuWorld_Draw(dev, 0, 0, tw, th, W, H);
    dev->SetRenderTarget(0, rt); dev->SetDepthStencilSurface(ds);
    if (ok && rt) { RECT dst = {dx, dy, dx + dw, dy + dh}; dev->StretchRect(ss, NULL, rt, &dst, D3DTEXF_LINEAR); }
    if (ss) ss->Release(); if (rt) rt->Release(); if (ds) ds->Release();
    return ok;
}

// DIB pixel format -> texture format; 0 if not handled
static D3DFORMAT DibFormat(const BITMAPINFO* bmi) {
    const BITMAPINFOHEADER& h = bmi->bmiHeader;
    if (h.biBitCount == 32 && (h.biCompression == BI_RGB || h.biCompression == BI_BITFIELDS)) return D3DFMT_X8R8G8B8;
    if (h.biBitCount == 16) {
        if (h.biCompression == BI_RGB) return D3DFMT_X1R5G5B5;
        if (h.biCompression == BI_BITFIELDS) {
            const DWORD* m = (const DWORD*)bmi->bmiColors;
            if (m[0] == 0xF800 && m[1] == 0x07E0 && m[2] == 0x001F) return D3DFMT_R5G6B5;
            if (m[0] == 0x7C00 && m[1] == 0x03E0 && m[2] == 0x001F) return D3DFMT_X1R5G5B5;
        }
    }
    return (D3DFORMAT)0;
}
// copies the source rectangle (top-down coordinates) into the upload texture and draws it to dst in the canvas
static bool Blit(const void* bits, const BITMAPINFO* bmi, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    D3DFORMAT fmt = DibFormat(bmi);
    if (!fmt) { Diag_Fail(DR_GDI, "frame in a pixel format not handled (only 16-bit 565/555 and 32-bit)"); return false; }
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) { Diag_Fail(DR_GDI, "empty source or target rectangle"); return false; }
    const BITMAPINFOHEADER& h = bmi->bmiHeader;
    int W = h.biWidth, H = abs(h.biHeight), bpp = h.biBitCount / 8;
    if (sx < 0 || sy < 0 || sx + sw > W || sy + sh > H) { Diag_Fail(DR_GDI, "source rectangle outside the frame"); return false; }
    size_t pitch = ((size_t)W * h.biBitCount + 31) / 32 * 4;
    // GPU world: a keyed frame (its world in the key colour) goes up with alpha, the world is drawn under it
    bool keyed = (fmt == D3DFMT_R5G6B5 || fmt == D3DFMT_X8R8G8B8) && GpuWorld_TakeKeyed(W, H);
    if (keyed) fmt = D3DFMT_A8R8G8B8;
    if (!upload || upW != sw || upH != sh || upFmt != fmt) {
        if (upload) { upload->Release(); upload = nullptr; }
        if (FAILED(dev->CreateTexture(sw, sh, 1, D3DUSAGE_DYNAMIC, fmt, D3DPOOL_DEFAULT, &upload, NULL))) { Diag_Fail(DR_GDI, "Direct3D 9: CreateTexture for the frame failed"); return false; }
        upW = sw; upH = sh; upFmt = fmt;
    }
    D3DLOCKED_RECT lr;
    if (FAILED(upload->LockRect(0, &lr, NULL, D3DLOCK_DISCARD))) return false;
    static std::vector<uint32_t> ownRow; if (keyed && (int)ownRow.size() < sw) ownRow.resize(sw);
    int bx0 = sw, by0 = sh, bx1 = -1, by1 = -1;               // the world's box (see-through part of the frame)
    for (int y = 0; y < sh; y++) {
        int row = sy + y;                                        // top-down row of the DIB
        int mem = h.biHeight > 0 ? H - 1 - row : row;            // bottom-up DIBs keep the last row first
        const uint8_t* src = (const uint8_t*)bits + (size_t)mem * pitch + (size_t)sx * bpp;
        if (keyed) {
            uint32_t* dst = (uint32_t*)((uint8_t*)lr.pBits + (size_t)y * lr.Pitch);
            GpuWorld_ConvertRow(src, bpp, ownRow.data(), sw);
            if (sx == 0 && sw == W) Hud_MaskRow(ownRow.data(), row, W, H);
            int a = -1, b = -1;
            for (int x = 0; x < sw; x++) if (!(ownRow[x] >> 24)) { a = x; break; }
            if (a >= 0) {
                for (int x = sw - 1; x >= a; x--) if (!(ownRow[x] >> 24)) { b = x; break; }
                if (a < bx0) bx0 = a; if (b > bx1) bx1 = b; if (y < by0) by0 = y; by1 = y;
            }
            memcpy(dst, ownRow.data(), (size_t)sw * 4);
        }
        else memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, src, (size_t)sw * bpp);
    }
    upload->UnlockRect(0);
    IDirect3DSurface9* rt; canvas->GetSurfaceLevel(0, &rt);
    dev->SetRenderTarget(0, rt); rt->Release();
    if (keyed && !DrawWorldOwn(dx, dy, dw, dh, W, H)) keyed = false;
    if (keyed && bx1 >= 0) {                                  // kept for the menus (4.25)
        IDirect3DSurface9* cs = nullptr;
        if (SUCCEEDED(canvas->GetSurfaceLevel(0, &cs)) && cs) {
            GpuWorld_Snapshot(dev, cs, dx + dw * bx0 / sw, dy + dh * by0 / sh, dx + dw * (bx1 + 1) / sw, dy + dh * (by1 + 1) / sh);
            cs->Release();
        }
    }
    D3DVIEWPORT9 vp = {0, 0, (DWORD)bbW, (DWORD)bbH, 0.0f, 1.0f}; dev->SetViewport(&vp);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE); dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetVertexShader(NULL); dev->SetPixelShader(NULL);
    dev->BeginScene();
    struct V { float x, y, z, rhw, u, v; } q[4] = {
        {dx - 0.5f, dy - 0.5f, 0, 1, 0, 0}, {dx + dw - 0.5f, dy - 0.5f, 0, 1, 1, 0},
        {dx - 0.5f, dy + dh - 0.5f, 0, 1, 0, 1}, {dx + dw - 0.5f, dy + dh - 0.5f, 0, 1, 1, 1}};
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    dev->SetTexture(0, upload);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE); dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); dev->SetRenderState(D3DRS_ALPHABLENDENABLE, keyed ? TRUE : FALSE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    D3DTEXTUREFILTERTYPE f = (dw == sw && dh == sh) ? D3DTEXF_POINT : D3DTEXF_LINEAR;
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, f); dev->SetSamplerState(0, D3DSAMP_MAGFILTER, f);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
    dev->EndScene();
    dev->SetTexture(0, NULL);
    IDirect3DSurface9* bb; if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) { dev->SetRenderTarget(0, bb); bb->Release(); }
    return true;
}

static bool OurWindow(HDC dc, HWND& w) {
    w = WindowFromDC(dc);
    if (w && !failed && GePresent_Active() && (w == g_hwnd || IsChild(g_hwnd, w))) return true;
    g_diag.notOurs++;
    Diag_Fail(DR_GDI, !w ? "the enhancer drew into a DC without a window" : failed ? "Direct3D 9 for the enhancer's frames failed earlier (see MM6_DX9.log)"
                    : !GePresent_Active() ? "not in Direct3D 9 / RTX output" : !g_hwnd ? "the game window is not known yet" : "drawn into another window than the game's");
    return false;
}
static BOOL WINAPI Hk_PatBlt(HDC dc, int x, int y, int w, int h, DWORD rop) {
    HWND wnd;
    g_diag.geBars++;
    if ((rop == BLACKNESS || rop == PATCOPY) && remixMode && OurWindow(dc, wnd)) return TRUE;   // frames cover the window
    if ((rop == BLACKNESS || rop == PATCOPY) && OurWindow(dc, wnd)) {
        EnterCriticalSection(&cs);
        bool ok = Ensure(wnd);
        if (ok) {
            IDirect3DSurface9* s; canvas->GetSurfaceLevel(0, &s);
            RECT r = {std::max(0, x), std::max(0, y), std::min(bbW, x + w), std::min(bbH, y + h)};
            if (r.right > r.left && r.bottom > r.top) dev->ColorFill(s, &r, D3DCOLOR_XRGB(0, 0, 0));   // the enhancer's bars are black
            // never a present of its own: the enhancer clears the bars right after GrayFace has shown a 4:3 frame
            // (its menus, through DxWrapper); presenting this canvas then put the last HD frame - or black - over that
            // menu. The bars go out with the enhancer's next own frame.
            s->Release();
        }
        LeaveCriticalSection(&cs);
        if (ok) return TRUE;
    }
    return realPatBlt(dc, x, y, w, h, rop);
}
// 6.72: where the Graphics Enhancer shows MM6's 640x480 picture inside its frame - found by comparing the frame with
// MM6's own picture (its screen buffer, 0x971068): the scale and place that match best. Used for the main menu's Load
// Game, which the enhancer shows smaller, framed in its 16:9 picture - so its clicks fit at any resolution and shape.
static RECT loadRect; static DWORD loadRectAt = 0; static bool loadRectOk = false;
static void MeasureLoadRect(const void* bits, const BITMAPINFO* bmi, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    if (*(volatile int32_t*)0x4BCDD8 != 12 || *(volatile int32_t*)0x5F811C == -1) return;
    static DWORD lastTry = 0; DWORD now = GetTickCount();
    if (now - lastTry < 400) { if (loadRectOk) loadRectAt = now; return; }
    lastTry = now;
    const BITMAPINFOHEADER& h = bmi->bmiHeader;
    int W = h.biWidth, H = abs(h.biHeight), bpp = h.biBitCount;
    if ((bpp != 16 && bpp != 32) || W < 640 || H < 400 || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    size_t pitch = ((size_t)W * bpp + 31) / 32 * 4;
    const uint32_t SCR = 0x971068;
    if (!MemOk(SCR, 0x40028)) return;
    int mw = *(int32_t*)(SCR + 4), mh = *(int32_t*)(SCR + 8), mp = *(int32_t*)(SCR + 0xC); uint32_t mbuf = *(uint32_t*)(SCR + 0x40024);
    if (mp >= 1280) mp /= 2;
    if (mw != 640 || mh != 480 || mp < 640 || mp > 4096 || !mbuf || !MemOk(mbuf, (size_t)mp * 2 * 480)) return;
    const uint16_t* mm = (const uint16_t*)(uintptr_t)mbuf;
    auto frameRGB = [&](int x, int y, int& r, int& g, int& b) {
        if (x < 0 || y < 0 || x >= W || y >= H) { r = g = b = -999; return; }
        int row = h.biHeight > 0 ? H - 1 - y : y;
        const uint8_t* p = (const uint8_t*)bits + (size_t)row * pitch;
        if (bpp == 16) { uint16_t c = ((const uint16_t*)p)[x]; r = (c >> 11) << 3; g = ((c >> 5) & 63) << 2; b = (c & 31) << 3; }
        else { uint32_t c = ((const uint32_t*)p)[x]; r = (c >> 16) & 255; g = (c >> 8) & 255; b = c & 255; }
    };
    // samples on MM6's picture (a grid, away from the very edge)
    double best = 1e30; float bs = 0, bx = 0, by = 0;
    auto err = [&](float s, float ox, float oy) {
        double e = 0; int n = 0;
        for (int gy = 0; gy < 18; gy++) for (int gx = 0; gx < 24; gx++) {
            int x = 14 + gx * 26, y = 12 + gy * 26;
            uint16_t c = mm[(size_t)y * mp + x]; int r0 = (c >> 11) << 3, g0 = ((c >> 5) & 63) << 2, b0 = (c & 31) << 3;
            int r, g, b; frameRGB((int)(ox + (x + 0.5f) * s), (int)(oy + (y + 0.5f) * s), r, g, b);
            if (r < -1) return 1e30;
            e += abs(r - r0) + abs(g - g0) + abs(b - b0); n++;
        }
        return n ? e / n : 1e30;
    };
    for (float k = 0.40f; k <= 1.001f; k += 0.005f) {                  // the picture's height: 40 % .. 100 % of the frame's
        float s = H * k / 480.0f, ox = (W - 640 * s) * 0.5f, oy = (H - 480 * s) * 0.5f;
        double e = err(s, ox, oy); if (e < best) { best = e; bs = s; bx = ox; by = oy; }
    }
    // (a refinement of the place around the centred one)
    if (bs > 0) { float cx = bx, cy = by; for (int ddy = -6; ddy <= 6; ddy++) for (int ddx = -6; ddx <= 6; ddx++) { double e = err(bs, cx + ddx, cy + ddy); if (e < best) { best = e; bx = cx + ddx; by = cy + ddy; } } }
    bool ok = bs > 0 && best < 40;                                     // (average difference per pixel, three channels)
    if (ok) {
        float kx = (float)dw / sw, ky = (float)dh / sh;
        RECT r = {(LONG)(dx + (bx - sx) * kx), (LONG)(dy + (by - sy) * ky), (LONG)(dx + (bx + 640 * bs - sx) * kx), (LONG)(dy + (by + 480 * bs - sy) * ky)};
        if (!loadRectOk || memcmp(&r, &loadRect, sizeof r)) Diag("Load Game: the enhancer shows MM6's window at %ld,%ld - %ld,%ld of the window (%.0f%% of its frame's height, difference %.1f)", r.left, r.top, r.right, r.bottom, bs * 480 * 100 / H, best);
        loadRect = r; loadRectAt = now;
    }
    loadRectOk = ok;
}
bool GePresent_LoadRect(RECT& r) { if (!loadRectOk || GetTickCount() - loadRectAt > 1500) return false; r = loadRect; return true; }
// 6.86: the main menu's Create Party (MM6 screen 21). The enhancer's frame showed it as a 4:3 picture in its 16:9
//  frame with its own additions, not filling the screen, and the clicks did not do what was under them. In RTX mode
//  it is now MM6's own 640x480 picture (its screen buffer, 0x971068), stretched over the whole window as the game
//  view is; StretchProc (companion.cpp, LoadInset) moves the mouse from the whole window into the 4:3 box the mouse is
//  taken for, so every click lands on what is drawn under it. [Display] CreatePartyFill = 0: the enhancer's frame.
static bool CpRingScreen(); static void CpRingDraw(uint8_t* px, int W, int H, size_t pitch, bool bottomUp, int bpp, float ox, float oy, float k);
static int CpMode() {                    // 0 the enhancer's frame, 1 MM6's picture in the 4:3 box, 2 stretched over the window
    static int v = -1; if (v < 0) v = std::max(0, std::min(2, (int)GetPrivateProfileIntA("Display", "CreatePartyFill", 0, (ExeDirPath() + "MM6_DX9.ini").c_str())));
    return v;
}
static bool CpScreen() { return remixMode && CpMode() > 0 && MemOk(0x4BCDD8, 4) && MemOk(0x5F811C, 4) && *(volatile int32_t*)0x4BCDD8 == 21 && *(volatile int32_t*)0x5F811C != -1; }
bool GePresent_CreatePartyFill() { return CpScreen() && CpMode() == 2; }   // (companion.cpp: the mouse moved from the window into the 4:3 box)
static bool CreatePartyFrame(HWND wnd) {
    if (!CpScreen()) return false;
    const uint32_t SCR = 0x971068;
    if (!MemOk(SCR, 0x40028)) return false;
    int mw = *(int32_t*)(SCR + 4), mh = *(int32_t*)(SCR + 8), mp = *(int32_t*)(SCR + 0xC); uint32_t mbuf = *(uint32_t*)(SCR + 0x40024);
    if (mp >= 1280) mp /= 2;
    if (mw != 640 || mh != 480 || mp < 640 || mp > 4096 || !mbuf || !MemOk(mbuf, (size_t)mp * 2 * 480)) return false;
    RECT c; if (!GetClientRect(wnd, &c) || c.right < 16 || c.bottom < 16) return false;
    // mode 1: the 4:3 box in the middle (where the mouse is taken - every click lands on what is drawn), black beside it;
    // mode 2: stretched over the whole window
    int bw = c.right, bh = c.bottom, bx = 0, by = 0;
    if (CpMode() == 1) { bw = std::min((int)c.right, (int)c.bottom * 4 / 3); bh = bw * 3 / 4; bx = (c.right - bw) / 2; by = (c.bottom - bh) / 2; }
    static std::vector<uint32_t> pic; pic.resize(640 * 480);
    for (int y = 0; y < 480; y++) {
        const uint16_t* r = (const uint16_t*)(uintptr_t)mbuf + (size_t)y * mp;
        uint32_t* d = pic.data() + (size_t)y * 640;
        for (int x = 0; x < 640; x++) { uint16_t v = r[x]; uint32_t R = (v >> 11) & 31, G = (v >> 5) & 63, B = v & 31; d[x] = 0xFF000000u | (R << 19 | (R >> 2) << 16) | (G << 10 | (G >> 4) << 8) | (B << 3 | B >> 2); }
    }
    if (CpRingScreen()) CpRingDraw((uint8_t*)pic.data(), 640, 480, 640 * 4, false, 4, 0, 0, 1.0f);
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bmi.bmiHeader.biWidth = 640; bmi.bmiHeader.biHeight = -480;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
    EnterCriticalSection(&cs);
    movieFrame = true;                                                   // (plain: no world key, no menu see-through)
    bool ok = BlitShared(pic.data(), &bmi, 0, 0, 640, 480, bx, by, bw, bh, wnd);
    movieFrame = false;
    if (ok) lastFrame = GetTickCount();
    LeaveCriticalSection(&cs);
    static bool said = false; if (!said && ok) { said = true; Diag("Create Party: MM6's own picture at %d,%d %dx%d of the %ldx%ld window (mode %d; the enhancer's frame not used there)", bx, by, bw, bh, c.right, c.bottom, CpMode()); }
    if (ok) (g_diag.shownRemix++, Stat_Frame());
    return ok;
}
// 6.90: Create Party's selection ring drawn by MM6 DX9 itself. MM6's own ring (sprite "aframe", drawn by MM6 at
//  0x451037) came out far too big and cut off with the enhanced sprites, whatever size it was given (6.88): MM6's is
//  switched off there now (companion.cpp sets its draw size to 0) and a gold oval ring is drawn into the frame round
//  the chosen character's portrait oval: portrait centres x 46.7 / 205 / 363 / 521, y 73.3 and radii 37 x 47 of
//  MM6's 640x480 screen (the chosen one: 0x6A5F50), placed where the frame shows MM6's screen (its full height, in the
//  middle). [Display] CreatePartyRing = 0: MM6's own ring as it comes.
bool GePresent_CpRingOwn() {
    static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "CreatePartyRing", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    return v == 1;
}
static bool CpRingScreen() {
    return GePresent_CpRingOwn() && MemOk(0x4BCDD8, 4) && MemOk(0x5F811C, 4) && *(volatile int32_t*)0x4BCDD8 == 21 && *(volatile int32_t*)0x5F811C != -1;
}
// draws the ring into a 32-bit top-down or bottom-up picture (W x H, pitch bytes), MM6's 640x480 at ox, oy scaled k
static void CpRingDraw(uint8_t* px, int W, int H, size_t pitch, bool bottomUp, int bpp, float ox, float oy, float k) {
    if (!MemOk(0x6A5F50, 4)) return;
    int sel = *(volatile int32_t*)0x6A5F50;
    if (sel < 0 || sel > 3) return;
    static const float cxs[4] = {46.7f, 205.0f, 363.0f, 521.0f};
    float cx = ox + cxs[sel] * k, cy = oy + 73.3f * k, rx = 37.0f * k, ry = 47.0f * k;
    float band = std::max(2.0f, 2.6f * k), rim = std::max(1.0f, 0.7f * k);
    float t = (GetTickCount() % 4000) / 4000.0f * 6.2831853f;        // (a slow glint running round it)
    int x0 = std::max(0, (int)(cx - rx - band * 2)), x1 = std::min(W - 1, (int)(cx + rx + band * 2));
    int y0 = std::max(0, (int)(cy - ry - band * 2)), y1 = std::min(H - 1, (int)(cy + ry + band * 2));
    float rm = std::min(rx, ry);
    for (int y = y0; y <= y1; y++) {
        uint8_t* row = px + (size_t)(bottomUp ? H - 1 - y : y) * pitch;
        for (int x = x0; x <= x1; x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry, d = sqrtf(dx * dx + dy * dy);
            float e = (d - 1.0f) * rm;                                       // (pixels from the ring's middle line)
            float ae = fabsf(e);
            if (ae > band * 0.5f + rim + 1) continue;
            float a = std::max(0.0f, std::min(1.0f, band * 0.5f + 0.5f - ae));            // gold
            float ar = std::max(0.0f, std::min(1.0f, band * 0.5f + rim + 0.5f - ae)) - a; // dark rim either side
            float ang = atan2f(dy, dx);
            float lit = 0.55f + 0.45f * cosf(ang + 2.3f) + 0.35f * std::max(0.0f, cosf(ang - t) * 3.0f - 2.0f);
            float m = 1.0f - std::min(1.0f, ae / std::max(1.0f, band * 0.5f));          // (rounder: brighter in its middle)
            float R = std::min(255.0f, (170 + 70 * m) * lit + 30), G = std::min(255.0f, (128 + 70 * m) * lit + 18), B = std::min(255.0f, (40 + 50 * m) * lit);
            if (bpp == 4) {
                uint32_t& c = ((uint32_t*)row)[x];
                float r0 = (c >> 16) & 255, g0 = (c >> 8) & 255, b0 = c & 255;
                r0 = r0 * (1 - ar * 0.7f); g0 = g0 * (1 - ar * 0.7f); b0 = b0 * (1 - ar * 0.7f);
                r0 += (R - r0) * a; g0 += (G - g0) * a; b0 += (B - b0) * a;
                c = (c & 0xFF000000u) | (uint32_t)r0 << 16 | (uint32_t)g0 << 8 | (uint32_t)b0;
            } else {
                uint16_t& c = ((uint16_t*)row)[x];
                float r0 = ((c >> 11) & 31) * 8.2258f, g0 = ((c >> 5) & 63) * 4.0476f, b0 = (c & 31) * 8.2258f;
                r0 = r0 * (1 - ar * 0.7f); g0 = g0 * (1 - ar * 0.7f); b0 = b0 * (1 - ar * 0.7f);
                r0 += (R - r0) * a; g0 += (G - g0) * a; b0 += (B - b0) * a;
                c = (uint16_t)(((int)r0 >> 3) << 11 | ((int)g0 >> 2) << 5 | ((int)b0 >> 3));
            }
        }
    }
}
// the frame with the ring in it (a copy), or the frame itself when there is nothing to draw
static const void* CpRingFrame(const void* bits, const BITMAPINFO* bmi, int sx, int sy, int sw, int sh) {
    if (!CpRingScreen() || !bmi) return bits;
    const BITMAPINFOHEADER& h = bmi->bmiHeader;
    int W = h.biWidth, H = abs(h.biHeight), bpp = h.biBitCount / 8;
    if ((bpp != 4 && bpp != 2) || W < 640 || H < 400) return bits;
    size_t pitch = ((size_t)W * h.biBitCount + 31) / 32 * 4;
    static std::vector<uint8_t> cp; cp.assign((const uint8_t*)bits, (const uint8_t*)bits + pitch * H);
    // MM6's 640x480 in the frame's shown part: its full height, in the middle (as the enhancer shows the main menu)
    float k = sh / 480.0f, ox = sx + (sw - 640.0f * k) * 0.5f, oy = (float)sy;
    CpRingDraw(cp.data(), W, H, pitch, h.biHeight > 0, bpp, ox, oy, k);
    static bool said = false; if (!said) { said = true; Diag("Create Party ring: MM6 DX9's own ring round the chosen portrait (frame %dx%d, MM6's screen at %.0f,%.0f x %.2f)", W, H, ox, oy, k); }
    return cp.data();
}
static int WINAPI Hk_SetDIBitsToDevice(HDC dc, int xd, int yd, DWORD w, DWORD h, int xs, int ys, UINT start, UINT lines,
                                       const VOID* bits, const BITMAPINFO* bmi, UINT use) {
    HWND wnd;
    g_diag.geBlit++; g_diag.lastW = bmi ? bmi->bmiHeader.biWidth : 0; g_diag.lastH = bmi ? abs(bmi->bmiHeader.biHeight) : 0; g_diag.lastBpp = bmi ? bmi->bmiHeader.biBitCount : 0;
    if (start != 0 || (bmi && lines < (UINT)abs(bmi->bmiHeader.biHeight))) Diag_Fail(DR_GDI, "the enhancer sent the frame in bands (SetDIBitsToDevice with part of the lines)");
    if (use == DIB_RGB_COLORS && OurWindow(dc, wnd) && start == 0 && lines >= (UINT)abs(bmi->bmiHeader.biHeight)) {
        // ys: the lower-left corner for bottom-up DIBs
        int H = abs(bmi->bmiHeader.biHeight), top = bmi->bmiHeader.biHeight > 0 ? H - ys - (int)h : ys;
        MeasureLoadRect(bits, bmi, xs, top, (int)w, (int)h, xd, yd, (int)w, (int)h);
        if (CreatePartyFrame(wnd)) return (int)lines;
        bits = CpRingFrame(bits, bmi, xs, top, (int)w, (int)h);
        if (remixMode) {
            EnterCriticalSection(&cs);
            lastGeFrame = GetTickCount();                                  // (7.58: the enhancer is there)
            bool ok = BlitShared(bits, bmi, xs, top, (int)w, (int)h, xd, yd, (int)w, (int)h, wnd);
            LeaveCriticalSection(&cs);
            if (ok) { (g_diag.shownRemix++, Stat_Frame()); return (int)lines; }
            g_diag.toGdi++;
            return realSetDIBits(dc, xd, yd, w, h, xs, ys, start, lines, bits, bmi, use);
        }
        EnterCriticalSection(&cs);
        bool ok = Ensure(wnd) && Blit(bits, bmi, xs, top, (int)w, (int)h, xd, yd, (int)w, (int)h);
        if (ok) Show();
        LeaveCriticalSection(&cs);
        if (ok) { (g_diag.shownD3D++, Stat_Frame()); return (int)lines; }
        g_diag.toGdi++;
    }
    return realSetDIBits(dc, xd, yd, w, h, xs, ys, start, lines, bits, bmi, use);
}
static int WINAPI Hk_StretchDIBits(HDC dc, int xd, int yd, int wd, int hd, int xs, int ys, int ws, int hs,
                                   const VOID* bits, const BITMAPINFO* bmi, UINT use, DWORD rop) {
    HWND wnd;
    g_diag.geBlit++; g_diag.lastW = bmi ? bmi->bmiHeader.biWidth : 0; g_diag.lastH = bmi ? abs(bmi->bmiHeader.biHeight) : 0; g_diag.lastBpp = bmi ? bmi->bmiHeader.biBitCount : 0;
    if (rop != SRCCOPY) Diag_Fail(DR_GDI, "StretchDIBits with a raster operation other than SRCCOPY");
    if (use == DIB_RGB_COLORS && rop == SRCCOPY && OurWindow(dc, wnd)) {
        int H = abs(bmi->bmiHeader.biHeight), top = bmi->bmiHeader.biHeight > 0 ? H - ys - hs : ys;
        MeasureLoadRect(bits, bmi, xs, top, ws, hs, xd, yd, wd, hd);
        if (CreatePartyFrame(wnd)) return hs;
        bits = CpRingFrame(bits, bmi, xs, top, ws, hs);
        if (remixMode) {
            EnterCriticalSection(&cs);
            lastGeFrame = GetTickCount();                                  // (7.58: the enhancer is there)
            bool ok = BlitShared(bits, bmi, xs, top, ws, hs, xd, yd, wd, hd, wnd);
            LeaveCriticalSection(&cs);
            if (ok) { (g_diag.shownRemix++, Stat_Frame()); return hs; }
            g_diag.toGdi++;
            return realStretchDIBits(dc, xd, yd, wd, hd, xs, ys, ws, hs, bits, bmi, use, rop);
        }
        EnterCriticalSection(&cs);
        bool ok = Ensure(wnd) && Blit(bits, bmi, xs, top, ws, hs, xd, yd, wd, hd);
        if (ok) Show();
        LeaveCriticalSection(&cs);
        if (ok) (g_diag.shownD3D++, Stat_Frame()); else g_diag.toGdi++;
        if (ok) return hs;
    }
    return realStretchDIBits(dc, xd, yd, wd, hd, xs, ys, ws, hs, bits, bmi, use, rop);
}

int GePresent_FrameAge() { return lastFrame ? (int)std::min<DWORD>(GetTickCount() - lastFrame, 1000000) : 1000000; }
bool GePresent_Active() { return g_companion && g_cfg.dx9Output != 0; }

// 4.46: MM6's full-screen movies in RTX mode (the death movie 'losegame', the intro after "New game", the ending).
// MM6 plays them in a loop of its own: each frame is written straight into the locked DirectDraw primary surface,
// with no present. Through DxWrapper into RTX Remix that never reached the screen - the render log of 4.45 showed
// 20 s with no frame at all, the length of the death movie. The bridge script now hands every decoded movie frame
// here (MM6's movie routine at 0x4A5E00, as the enhancer's 16:9 movies do): the 8-bit Smacker picture with its
// palette, shown centred in a 4:3 picture with black bars, through RTX Remix's device like the enhancer's frames.
// smk: the Smacker handle (Width @4, Height @8, Palette @0x6C); buf: the decoded picture (pitch = Width).
// Returns 1 when shown. Called with no frame (0, 0): 1 = movies are shown here, 0 = MM6 shows them itself.
static bool MemOk(uint32_t a, size_t n) {
    if (a < 0x10000) return false;
    for (uintptr_t p = a, e = (uintptr_t)a + n; p < e;) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery((const void*)p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        p = (uintptr_t)mi.BaseAddress + mi.RegionSize;
    }
    return true;
}
int GePresent_MovieFrame(uint32_t smk, uint32_t buf) {
    static int shown = 0, tried = 0; static DWORD lastLog = 0;
    if (!remixMode || !sharedDev || !g_hwnd) return 0;
    if (!smk && !buf) return 1;                                           // (the script asks: movies shown here?)
    if (!smk || !buf) return 0;
    if (!MemOk(smk, 0x6C + 768)) return 0;
    int mw = *(int*)(uintptr_t)(smk + 4), mh = *(int*)(uintptr_t)(smk + 8);
    if (mw <= 0 || mh <= 0 || mw > 2048 || mh > 2048 || !MemOk(buf, (size_t)mw * mh)) return 0;
    tried++;
    RECT c; if (!GetClientRect(g_hwnd, &c) || c.right < 16 || c.bottom < 16) return 0;
    // 5.89: the movie itself stretched over the whole window (smoothed by the graphics card) - before: 1:1 in the middle
    // of a 640x480 screen with black bars around it
    int cw = mw, sh = mh;
    static std::vector<uint32_t> pic; pic.assign((size_t)cw * sh, 0xFF000000u);
    const uint8_t* pal = (const uint8_t*)(uintptr_t)(smk + 0x6C);
    int mx = 0; for (int i = 0; i < 768; i++) mx = std::max(mx, (int)pal[i]);
    int sft = mx < 64 ? 2 : 0;                                            // (6-bit palettes)
    uint32_t lut[256];
    for (int i = 0; i < 256; i++) lut[i] = 0xFF000000u | (uint32_t)(pal[i * 3] << sft) << 16 | (uint32_t)(pal[i * 3 + 1] << sft) << 8 | (uint32_t)(pal[i * 3 + 2] << sft);
    int ox = 0, oy = 0;
    for (int y = 0; y < mh; y++) {
        const uint8_t* s = (const uint8_t*)(uintptr_t)buf + (size_t)y * mw;
        uint32_t* d = pic.data() + (size_t)(oy + y) * cw + ox;
        for (int x = 0; x < mw; x++) d[x] = lut[s[x]];
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bmi.bmiHeader.biWidth = cw; bmi.bmiHeader.biHeight = -sh;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
    if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
    EnterCriticalSection(&cs);
    movieFrame = true;
    bool ok = BlitShared(pic.data(), &bmi, 0, 0, cw, sh, 0, 0, c.right, c.bottom, g_hwnd);
    movieFrame = false;
    LeaveCriticalSection(&cs);
    if (ok) shown++;
    DWORD now = GetTickCount();
    if (now - lastLog > 2000) { lastLog = now; Diag("movie (MM6's full-screen video): %dx%d, %d of %d frames shown into RTX Remix", mw, mh, shown, tried); }
    return ok ? 1 : 0;
}

// companion thread, about once a second: hooks the enhancer's DLL once it is loaded
void GePresent_Tick() {
    if (hooked || !GePresent_Active()) return;
    static DWORD last = 0; DWORD now = GetTickCount();
    if (now - last < 20) return;                     // soon after the enhancer loads its DLL: no frame goes out by GDI
    last = now;
    HMODULE ge = GetModuleHandleA("MM6GraphicsEnhancer-FullHDNative.dll");
    if (!ge) return;
    if (!csInit) { InitializeCriticalSection(&cs); csInit = true; }
    HMODULE gdi = GetModuleHandleA("gdi32.dll");
    realPatBlt = (PatBlt_t)GetProcAddress(gdi, "PatBlt");
    realSetDIBits = (SetDIBitsToDevice_t)GetProcAddress(gdi, "SetDIBitsToDevice");
    realStretchDIBits = (StretchDIBits_t)GetProcAddress(gdi, "StretchDIBits");
    if (!realPatBlt || !realSetDIBits || !realStretchDIBits) return;
    PatchImport(ge, "GDI32.dll", "PatBlt", (void*)Hk_PatBlt);
    PatchImport(ge, "GDI32.dll", "SetDIBitsToDevice", (void*)Hk_SetDIBitsToDevice);
    PatchImport(ge, "GDI32.dll", "StretchDIBits", (void*)Hk_StretchDIBits);
    hooked = true;
    Log("enhancer frames: GDI output of the Full HD DLL now goes to Direct3D 9");
    Diag("the Graphics Enhancer's Full HD DLL is loaded; its frames are taken over (%s)", remixMode ? "into RTX Remix's device" : "into MM6 DX9's own Direct3D 9 device");
    // RTX mode / GPU world: the enhancer shows its frames from the game thread (the thread DxWrapper and RTX Remix
    // draw on), at once - the bridge script does the same, later
    if (remixMode || GpuWorld_Enabled()) {
        typedef void (__cdecl *SetAsync_t)(int);
        if (SetAsync_t f = (SetAsync_t)GetProcAddress(ge, "FHD_SetAsync")) { f(0); Log("enhancer frames: on the game thread"); }
    }
}
