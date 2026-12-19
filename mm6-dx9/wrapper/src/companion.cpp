// Companion mode: used when GrayFace's MM6 patch (MM6patch.dll) is installed.
// The patch and mods built on it (MMExtension, MM6 Graphics Enhancer with Full HD) do
// their own rendering, windowing and mouse handling on top of the real DirectDraw.
// So in this mode ddraw.dll is a pure pass-through, nothing in the game is hooked, and
// everything we add runs on our own thread:
//   * controller -> real input events (SendInput), translated through the patch's key remapping
//   * pause menu & settings in a transparent overlay window above the game window
//   * keyboard for the menus via a low-level keyboard hook
#include "common.h"
#include <algorithm>
#include <shellapi.h>
#include <math.h>
#include <stddef.h>
#include "snap_logic.h"
void Gfx_Pump();

bool g_companion = false;
static const ULONG_PTR INJECT_TAG = 0x4D4D3644;   // "MM6D" - marks our own injected input

// ------------------------------------------------------------------ paths & mode
static std::string ExeDir() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0; else p[0] = 0;
    return p;
}
std::string GF_IniPath() { return ExeDir() + "MM6.ini"; }

bool Companion_Detect() {
    int mode = (int)GetPrivateProfileIntA("General", "Mode", 0, (ExeDir() + "MM6_DX9.ini").c_str());
    if (mode == 1) return false;           // forced DX9 renderer
    if (mode == 2) return true;            // forced companion
    // (9.32: MM6 DX9's own patch is MM6DX9.dll now - MM6.exe loads it by that name; MM6patch.dll only from before)
    return GetFileAttributesA((ExeDir() + "MM6DX9.dll").c_str()) != INVALID_FILE_ATTRIBUTES || GetFileAttributesA((ExeDir() + "MM6patch.dll").c_str()) != INVALID_FILE_ATTRIBUTES;
}

// ------------------------------------------------------------------ real DirectDraw pass-through
// With "Graphics output: Direct3D 9" (MM6_DX9.ini [General] DirectX9Output=1, the default) GrayFace's DirectDraw
// calls go to DxWrapper (dxwrapper.dll next to MM6.exe, installed by launch.exe, Dd7to9=1 in dxwrapper.ini), which
// implements DirectDraw 1-7 / Direct3D 1-7 on Direct3D 9. Otherwise, or if it can't be loaded, Windows' own ddraw.dll.
static int dx9Active = -1;
FARPROC RealDDraw(const char* name) {
    static HMODULE real = nullptr;
    if (!real) {
        if (g_cfg.dx9Output) {
            if (g_cfg.dx9Output == 2) {
                // RTX Remix: its d3d9.dll (the bridge, with the .trex folder) sits next to MM6.exe. Loaded from there
                // by full path first, so DxWrapper's Direct3D 9 calls go to it and never to Windows' own d3d9.dll.
                std::string rd = ExeDir() + "d3d9.dll";
                HMODULE r = LoadLibraryA(rd.c_str());
                char got[MAX_PATH] = "";
                HMODULE cur = GetModuleHandleA("d3d9.dll");
                if (cur) GetModuleFileNameA(cur, got, MAX_PATH);
                Log("RTX Remix: %s %s; d3d9.dll in use: %s; .trex folder %s", rd.c_str(), r ? "loaded" : "NOT found",
                    got[0] ? got : "(none)", GetFileAttributesA((ExeDir() + ".trex").c_str()) != INVALID_FILE_ATTRIBUTES ? "found" : "missing");
                { void Diag(const char*, ...); Diag("RTX Remix: %s %s (error %lu); d3d9.dll in use: %s; .trex folder %s", rd.c_str(), r ? "loaded" : "NOT loaded", r ? 0ul : GetLastError(),
                    got[0] ? got : "(none)", GetFileAttributesA((ExeDir() + ".trex").c_str()) != INVALID_FILE_ATTRIBUTES ? "found" : "missing"); }
                if (cur) GePresent_HookRemix(cur);
            } else if (g_cfg.gpuWorld && GetPrivateProfileIntA("General", "Enhancer", 0, (ExeDir() + "MM6_DX9.ini").c_str()) == 0
                       && GetPrivateProfileIntA("Display", "NoEnhancerWorld", 1, (ExeDir() + "MM6_DX9.ini").c_str()) != 0) {
                // 7.77: the regular Direct3D 9 mode without the enhancer - DxWrapper's device (Windows' Direct3D 9) is
                //  taken as in RTX mode, so MM6 DX9 shows the picture itself there too: the game view over the whole
                //  screen, MM6's own screens at their 4:3 shape
                char sys[MAX_PATH] = ""; GetSystemDirectoryA(sys, MAX_PATH);
                HMODULE cur = GetModuleHandleA("d3d9.dll");
                if (!cur) cur = LoadLibraryA((std::string(sys) + "\\d3d9.dll").c_str());
                Log("Direct3D 9 mode: Windows' d3d9.dll %s", cur ? "loaded - DxWrapper's device will be taken" : "NOT loaded");
                if (cur) GePresent_HookRemix(cur);
            }
            std::string w = ExeDir() + "dxwrapper.dll";
            if (GetFileAttributesA(w.c_str()) != INVALID_FILE_ATTRIBUTES) {
                HMODULE m = LoadLibraryA(w.c_str());
                void Diag(const char*, ...);
                if (m && GetProcAddress(m, "DirectDrawCreate")) { real = m; dx9Active = 1; Log("DirectDraw -> Direct3D 9 through DxWrapper (%s)", w.c_str()); }
                else { Log("dxwrapper.dll could not be loaded (error %lu) - using Windows' DirectDraw", GetLastError()); Diag("PROBLEM: dxwrapper.dll could not be loaded (error %lu) - no Direct3D 9, no RTX Remix", GetLastError()); }
            } else { Log("dxwrapper.dll not found - using Windows' DirectDraw"); void Diag(const char*, ...); Diag("PROBLEM: dxwrapper.dll not found next to MM6.exe - no Direct3D 9, no RTX Remix"); }
        }
        if (!real) {
            char p[MAX_PATH]; GetSystemDirectoryA(p, MAX_PATH);   // SysWOW64 for this 32-bit process
            strcat(p, "\\ddraw.dll");
            real = LoadLibraryA(p);
            if (!real) { Log("could not load system ddraw.dll"); return nullptr; }
            dx9Active = 0;
        }
    }
    FARPROC f = GetProcAddress(real, name);
    if (!f && dx9Active == 1) {                    // anything DxWrapper lacks still goes to Windows' ddraw
        static HMODULE sys = nullptr;
        if (!sys) { char p[MAX_PATH]; GetSystemDirectoryA(p, MAX_PATH); strcat(p, "\\ddraw.dll"); sys = LoadLibraryA(p); }
        if (sys) f = GetProcAddress(sys, name);
    }
    return f;
}
// true when this session's DirectDraw really runs through Direct3D 9 (before the first DirectDraw call: the setting)
bool Companion_DX9Active() { return dx9Active < 0 ? g_cfg.dx9Output != 0 : dx9Active == 1; }
// RTX Remix's files next to MM6.exe (its d3d9.dll and the .trex folder)
bool Companion_RemixPresent() {
    return GetFileAttributesA((ExeDir() + "d3d9.dll").c_str()) != INVALID_FILE_ATTRIBUTES
        && GetFileAttributesA((ExeDir() + ".trex").c_str()) != INVALID_FILE_ATTRIBUTES;
}

// ------------------------------------------------------------------ GrayFace patch key bindings (MM6.ini [Controls])
// "Key38=87" means: the command normally on key 38 (Up) is now on key 87 (W).
void GF_LoadControls() {
    std::string ini = GF_IniPath();
    for (int i = 0; i < g_numActions; i++) {
        char k[16]; sprintf(k, "Key%d", g_actions[i].vk);
        int v = (int)GetPrivateProfileIntA("Controls", k, g_actions[i].vk, ini.c_str());
        g_cfg.keyPhys[i] = (uint8_t)(v > 0 && v < 256 ? v : g_actions[i].vk);
    }
}
void GF_SaveControls() {
    std::string ini = GF_IniPath();
    for (int i = 0; i < g_numActions; i++) {
        char k[16], v[16]; sprintf(k, "Key%d", g_actions[i].vk); sprintf(v, "%d", g_cfg.keyPhys[i]);
        WritePrivateProfileStringA("Controls", k, g_cfg.keyPhys[i] != g_actions[i].vk ? v : NULL, ini.c_str());
    }
}
int GF_Key(const char* name, int def) {
    int v = (int)GetPrivateProfileIntA("Settings", name, def, GF_IniPath().c_str());
    return v > 0 && v < 256 ? v : def;
}
// Key the player must press for a game command whose original key is vk.
int GF_Physical(int vk) {
    for (int i = 0; i < g_numActions; i++) if (g_actions[i].vk == vk) return g_cfg.keyPhys[i];
    return vk;
}

// ------------------------------------------------------------------ injected input
static bool IsExtended(int vk) {
    switch (vk) {
    case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_PRIOR: case VK_NEXT:
    case VK_HOME: case VK_END: case VK_INSERT: case VK_DELETE: case VK_DIVIDE: case VK_RCONTROL: case VK_RMENU:
        return true;
    }
    return false;
}
void Out_Key(int vk, bool down) {
    INPUT in = {}; in.type = INPUT_KEYBOARD;
    in.ki.wVk = (WORD)vk;
    in.ki.wScan = (WORD)MapVirtualKeyA(vk, 0);
    in.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (IsExtended(vk) ? KEYEVENTF_EXTENDEDKEY : 0);
    in.ki.dwExtraInfo = INJECT_TAG;
    SendInput(1, &in, sizeof in);
}
void Out_MouseButton(int b, bool down) {
    static const DWORD f[3][2] = {{MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN}, {MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN}, {MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN}};
    INPUT in = {}; in.type = INPUT_MOUSE; in.mi.dwFlags = f[b][down]; in.mi.dwExtraInfo = INJECT_TAG;
    SendInput(1, &in, sizeof in);
}
void Out_Wheel(int delta) {
    INPUT in = {}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_WHEEL; in.mi.mouseData = (DWORD)delta; in.mi.dwExtraInfo = INJECT_TAG;
    SendInput(1, &in, sizeof in);
}
// dx, dy in 640x480 game pixels; converted to screen pixels of the game window. Relative motion,
// so it also drives GrayFace's mouse look.
void Out_MouseMove(float dx, float dy) {
    static float ax = 0, ay = 0;
    float k = 1.0f;
    if (g_hwnd) { RECT r; GetClientRect(g_hwnd, &r); k = std::max(1.0f, (float)(r.bottom - r.top) / 480.0f); }
    ax += dx * k; ay += dy * k;
    int ix = (int)ax, iy = (int)ay;
    if (!ix && !iy) return;
    ax -= ix; ay -= iy;
    INPUT in = {}; in.type = INPUT_MOUSE; in.mi.dx = ix; in.mi.dy = iy; in.mi.dwFlags = MOUSEEVENTF_MOVE | 0x2000 /* MOUSEEVENTF_MOVE_NOCOALESCE */; in.mi.dwExtraInfo = INJECT_TAG;
    SendInput(1, &in, sizeof in);
}

// ------------------------------------------------------------------ pausing via the game's own "inactive" state
static bool paused = false, pauseBroken = false;
static DWORD pausedAt = 0;

static void ReinstallKeyboardHook();
static DWORD companionTid = 0; static HWND stretchWnd = 0;
// 8.79: the menu pauses MM6 with a pretend "window to the background" message. Through DxWrapper that message also
//  reached DxWrapper's window procedure, which let go of its Direct3D 9 device as on Alt-Tab - and we let go of all
//  our textures: clicking Settings froze and crashed the game. Now the message carries this tag and goes to MM6's
//  own window procedure only (StretchProc), past DxWrapper and the texture handling.
#define MENU_PAUSE_TAG ((LPARAM)0x4D364458)
static bool OwnKeys_Key(int vk, bool down);   // (8.96)
bool g_menuNoPause = false;
void Companion_OnMenuOpen() {
    // Windows quietly drops a low-level keyboard hook that was slow to answer once too often (e.g. while the game
    // loaded a map); then Esc and every other key did nothing in the menu. A fresh hook each time the menu opens.
    if (GetCurrentThreadId() == companionTid) ReinstallKeyboardHook();
    ClipCursor(NULL);
    if (g_cfg.pauseInMenus && !g_menuNoPause && !pauseBroken && g_hwnd && !paused && stretchWnd == g_hwnd) {
        PostMessageA(g_hwnd, WM_ACTIVATEAPP, FALSE, MENU_PAUSE_TAG);    // MM6 pauses itself when it is deactivated
        paused = true; pausedAt = NowMs();
    }
}
void Companion_OnMenuClose() {
    if (paused && g_hwnd) PostMessageA(g_hwnd, WM_ACTIVATEAPP, TRUE, MENU_PAUSE_TAG);
    paused = false;
}
static void CheckPause() {
    // If deactivating makes the window minimise itself, pausing this way isn't safe on this setup.
    if (paused && g_hwnd && IsIconic(g_hwnd) && NowMs() - pausedAt < 2000) {
        Log("game minimised when paused; pausing disabled for this session");
        pauseBroken = true; paused = false;
        PostMessageA(g_hwnd, WM_ACTIVATEAPP, TRUE, MENU_PAUSE_TAG);
        ShowWindow(g_hwnd, SW_RESTORE);
        SetForegroundWindow(g_hwnd);
    }
}

// ------------------------------------------------------------------ overlay window
// Two windows over the game: a plain black one with constant transparency (the dimmed
// backdrop - costs nothing to show) and the menu itself, a per-pixel-alpha window exactly the
// size the menu appears at. The menu is drawn at that size directly, so nothing is resampled.
static HWND ov = 0, dimWnd = 0;
static HDC ovDC = 0; static HBITMAP ovBmp = 0; static uint32_t* ovPx = nullptr;
static int ovW = 0, ovH = 0;
static RECT ovPlaced = {}, dimPlaced = {};
static bool ovNeedsCompose = true;

bool Menu_MarbleOverlay(); int Menu_LayoutW();
static void OvToCanvas(LPARAM l, int& x, int& y) {
    int cx = (short)LOWORD(l), cy = (short)HIWORD(l);
    x = (int)((int64_t)cx * (Menu_MarbleOverlay() ? Menu_LayoutW() : (int)MENU_W) / std::max(1, ovW));   // (8.83: the marble settings: as wide as the window)
    y = (int)((int64_t)cy * MENU_H / std::max(1, ovH));
}

static LRESULT CALLBACK OvProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursor(NULL, IDC_ARROW)); return TRUE;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN:
        if (h == ov) { int x, y; OvToCanvas(l, x, y); Menu_Mouse(m, x, y, 0); }
        return 0;
    case WM_MOUSEWHEEL: Menu_Mouse(m, 0, 0, (short)HIWORD(w)); return 0;
    case WM_ERASEBKGND: if (h == dimWnd) { RECT r; GetClientRect(h, &r); FillRect((HDC)w, &r, (HBRUSH)GetStockObject(BLACK_BRUSH)); return 1; } break;
    }
    return DefWindowProcA(h, m, w, l);
}

static bool OvCreate() {
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc = {}; wc.lpfnWndProc = OvProc; wc.hInstance = GetModuleHandleA(NULL);
        wc.lpszClassName = "MM6DX9Overlay"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        RegisterClassA(&wc); reg = true;
    }
    DWORD ex = WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    if (!dimWnd) {
        dimWnd = CreateWindowExA(ex, "MM6DX9Overlay", "", WS_POPUP, 0, 0, 1, 1, NULL, NULL, GetModuleHandleA(NULL), NULL);
        if (dimWnd) SetLayeredWindowAttributes(dimWnd, 0, 170, LWA_ALPHA);
    }
    if (!ov) ov = CreateWindowExA(ex, "MM6DX9Overlay", "MM6 DX9", WS_POPUP, 0, 0, 1, 1, NULL, NULL, GetModuleHandleA(NULL), NULL);
    return ov && dimWnd;
}

static bool OvSurface(int w, int h) {
    if (w == ovW && h == ovH && ovPx) return true;
    if (ovBmp) DeleteObject(ovBmp);
    if (!ovDC) ovDC = CreateCompatibleDC(NULL);
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    ovBmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&ovPx, NULL, 0);
    if (!ovBmp) { ovPx = nullptr; ovW = ovH = 0; return false; }
    SelectObject(ovDC, ovBmp);
    ovW = w; ovH = h; ovNeedsCompose = true;
    return true;
}

static void OvHide() {
    if (ov && IsWindowVisible(ov)) ShowWindow(ov, SW_HIDE);
    if (dimWnd && IsWindowVisible(dimWnd)) ShowWindow(dimWnd, SW_HIDE);
    ovPlaced = dimPlaced = RECT{};
}

// 7.99: the redrawn character screen goes into the game's own picture (any window shape) - not the overlay window
static CRITICAL_SECTION wcCs; static bool wcInit = false; static std::vector<uint32_t> wcPx; static int wcW = 0, wcH = 0; static volatile DWORD wcAt = 0;
struct WcMouse { UINT m; int x, y, wheel; }; static WcMouse wcQ[64]; static volatile LONG wcQh = 0, wcQt = 0;
static void WideChar_Update() {
    if (!wcInit) { InitializeCriticalSection(&wcCs); wcInit = true; }
    if (!(Menu_IsOpen() && Menu_IsChar()) || !g_hwnd) { wcAt = 0; return; }
    while (wcQh != wcQt) { WcMouse e = wcQ[wcQh % 64]; wcQh = wcQh + 1; Menu_Mouse(e.m, e.x, e.y, e.wheel); }
    RECT cr; if (!GetClientRect(g_hwnd, &cr) || cr.right < 320 || cr.bottom < 240) return;
    int W = cr.right, H = cr.bottom;
    Menu_SetLayoutWidth((int)((int64_t)MENU_H * W / H));
    Menu_SetCanvas(W, H, false, false);
    bool dirty = false; const uint32_t* px = Menu_Pixels(&dirty);
    if (!px) return;
    int pw, ph; Menu_CanvasSize(pw, ph);
    if (pw != W || ph != H) return;
    if (dirty || wcW != W || wcH != H) { EnterCriticalSection(&wcCs); wcPx.assign(px, px + (size_t)W * H); wcW = W; wcH = H; LeaveCriticalSection(&wcCs); }
    wcAt = GetTickCount();
}
bool WideChar_Active() { return wcAt && GetTickCount() - wcAt < 400 && Menu_IsOpen() && Menu_IsChar(); }
// the character screen's picture (straight alpha) - copied under the lock
bool WideChar_Copy(std::vector<uint32_t>& out, int& w, int& h) {
    if (!WideChar_Active() || !wcInit) return false;
    EnterCriticalSection(&wcCs); out = wcPx; w = wcW; h = wcH; LeaveCriticalSection(&wcCs);
    return !out.empty();
}
static void WideChar_Mouse(UINT m, int cx, int cy, int wheel, int H) {
    int x = (int)((int64_t)cx * MENU_H / std::max(1, H)), y = (int)((int64_t)cy * MENU_H / std::max(1, H));
    LONG t = wcQt; if (t - wcQh >= 63) return;
    wcQ[t % 64] = {m, x, y, wheel}; wcQt = t + 1;
}
static void OvUpdate() {
    if (Menu_IsOpen() && Menu_IsChar() && (g_cfg.charNew || Menu_IsWideSettings())) { OvHide(); return; }   // (8.53: the marble settings too)   // (7.99: drawn into the picture)
    if (!Menu_IsOpen() || !g_hwnd || !IsWindow(g_hwnd) || IsIconic(g_hwnd) || !Win_AppActive()) { OvHide(); return; }
    if (!OvCreate()) return;
    RECT cr; GetClientRect(g_hwnd, &cr);
    POINT tl = {0, 0}; ClientToScreen(g_hwnd, &tl);
    int cw = std::max(320L, cr.right - cr.left), ch = std::max(240L, cr.bottom - cr.top);
    // the menu keeps its 4:3 shape, centred over the game
    double s = std::min((double)cw / MENU_W, (double)ch / MENU_H);
    int mw = (int)(MENU_W * s), mh = (int)(MENU_H * s);
    if (Menu_MarbleOverlay()) { mw = cw; mh = ch; Menu_SetLayoutWidth((int)((int64_t)MENU_H * cw / std::max(1, ch))); }   // (8.83: the marble settings fill the window, as from the game menu)
    RECT mr = {tl.x + (cw - mw) / 2, tl.y + (ch - mh) / 2, tl.x + (cw - mw) / 2 + mw, tl.y + (ch - mh) / 2 + mh};
    RECT dr = {tl.x, tl.y, tl.x + cw, tl.y + ch};

    Menu_SetCanvas(mw, mh, true, false);
    if (!OvSurface(mw, mh)) return;
    bool dirty = false;
    const uint32_t* px = Menu_Pixels(&dirty);
    if (!px) return;
    int pw, ph; Menu_CanvasSize(pw, ph);
    if (pw != mw || ph != mh) return;
    bool moved = memcmp(&mr, &ovPlaced, sizeof mr) != 0;
    if (!dirty && !ovNeedsCompose && !moved) return;          // nothing changed: no work at all

    if (memcmp(&dr, &dimPlaced, sizeof dr)) {
        SetWindowPos(dimWnd, HWND_TOPMOST, dr.left, dr.top, cw, ch, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        dimPlaced = dr;
    }
    if (dirty || ovNeedsCompose) { memcpy(ovPx, px, (size_t)mw * mh * 4); ovNeedsCompose = false; }
    POINT src = {0, 0}, pos = {mr.left, mr.top}; SIZE sz = {mw, mh};
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(ov, NULL, &pos, &sz, ovDC, &src, 0, &bf, ULW_ALPHA);
    if (moved) {
        SetWindowPos(ov, HWND_TOPMOST, mr.left, mr.top, mw, mh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ovPlaced = mr;
    }
}

// ------------------------------------------------------------------ keyboard for the menus
static HHOOK kbHook = 0, msHook = 0;
static bool swallowF10Up = false;
static int keyQueue[64]; static int keyQHead = 0, keyQTail = 0;    // handled in the thread loop, not in the hook
static bool openPauseRequested = false;
void RegWorld_Note();
static void QuickLoad_Want(int slot); static void QuickLoad_Tick();
static void ClickTrace(); static void StretchHook(); static void Snap_Tick(); static void LoadGame_Tick(); static void SaveDel_Tick(); static void CpRing_Tick(); static void Numpad_Tick();
static bool openGameRequested = false, openGfxRequested = false, swallowEscUp = false, swallowF9Up = false;
static void QueueKey(int vk) { int n = (keyQTail + 1) % 64; if (n != keyQHead) { keyQueue[keyQTail] = vk; keyQTail = n; } }

extern volatile LONG mlUnlockToggles;
static LRESULT CALLBACK LLKeyboard(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        KBDLLHOOKSTRUCT* k = (KBDLLHOOKSTRUCT*)l;
        bool down = (w == WM_KEYDOWN || w == WM_SYSKEYDOWN);
        if (k->dwExtraInfo != INJECT_TAG) {
            int vk = (int)k->vkCode;
            if (down && !(k->flags & LLKHF_INJECTED) && Win_AppActive()) Input_KeyboardMouseUsed();
            if (vk == VK_LSHIFT || vk == VK_RSHIFT) vk = VK_SHIFT;
            if (vk == VK_LCONTROL || vk == VK_RCONTROL) vk = VK_CONTROL;
            if (vk == VK_LMENU || vk == VK_RMENU) vk = VK_MENU;
            if (!Menu_IsOpen() && Win_AppActive() && (SaveDel_Active() || vk == VK_DELETE) && (vk == VK_DELETE || vk == VK_RETURN || vk == VK_SPACE || vk == VK_ESCAPE || vk == VK_BACK)) {
                static bool sdSwallowUp[256];                   // 6.77: Delete / Enter / Esc for the delete question
                if (down) { if (SaveDel_Key(vk)) { sdSwallowUp[vk & 255] = true; return 1; } }
                else if (sdSwallowUp[vk & 255]) { sdSwallowUp[vk & 255] = false; return 1; }
            }
            // 8.28: P - the cursor unlocked (shown, free) / locked again (hidden on the middle, the mouse looks around)
            if (vk == 'P' && !Menu_IsOpen() && Win_AppActive()) {
                static bool pDown = false;
                int scr = IsBadReadPtr((void*)0x4BCDD8, 4) ? -1 : *(volatile int32_t*)0x4BCDD8;
                if (scr == 0 || pDown) { if (down && !pDown) { pDown = true; InterlockedIncrement(&mlUnlockToggles); } else if (!down) pDown = false; return 1; }
            }
            if (Menu_IsOpen()) {
                if (down) { QueueKey(vk); return 1; }          // key-ups pass, so nothing sticks in the game
            } else if (vk == VK_F4 && g_cfg.dx9Output == 2 && Win_AppActive()) {
                return 1;                                       // RTX Remix: F4 would rebuild the device (frozen picture)
            } else if (vk == VK_F10 && Win_AppActive()) {
                if (down) { openPauseRequested = true; swallowF10Up = true; }
                return 1;
            }
            if (OwnKeys_Key(vk, down)) return 1;                // (8.96: GrayFace's keys, with MM6 DX9's own patch)
            // 7.68: Space jumps (MM6's jump is X) and E takes Space's old job, MM6's "use" (doors, people, chests) - in the
            //  game view only (Space still goes on through dialogs and menus). MM6_DX9.ini [Controls] SpaceJump=0: as MM6 has it
            {
                static int sj = -1; if (sj < 0) sj = GetPrivateProfileIntA("Controls", "SpaceJump", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
                static bool heldSp = false, heldE = false;
                if (sj && (vk == VK_SPACE || vk == 'E')) {
                    bool& held = vk == VK_SPACE ? heldSp : heldE;
                    int to = vk == VK_SPACE ? 'X' : VK_SPACE;
                    if (down) {
                        auto rd = [](uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; };
                        int scr = rd(0x4BCDD8), mmc = rd(0x5F811C), wh = rd(0x6107D4);
                        if (held || (Win_AppActive() && scr == 0 && mmc == -1 && (wh == 1 || wh == 2))) { held = true; Out_Key(to, true); return 1; }
                    } else if (held) { held = false; Out_Key(to, false); return 1; }
                }
            }
            // (4.55: the overlay interfaces of 4.48-4.53 - game menu on Esc, graphics on F9, character screen, HUD - are removed)
            if (!down && vk == VK_ESCAPE && swallowEscUp) { swallowEscUp = false; return 1; }
            if (!down && vk == VK_F9 && swallowF9Up) { swallowF9Up = false; return 1; }
            if (!down && vk == VK_F10 && swallowF10Up) { swallowF10Up = false; return 1; }
        }
    }
    return CallNextHookEx(kbHook, code, w, l);
}

// 4.69: real mouse input (not the controller's injected moves): the keyboard & mouse interface
static LRESULT CALLBACK LLMouse(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        MSLLHOOKSTRUCT* m = (MSLLHOOKSTRUCT*)l;
        if (m->dwExtraInfo != INJECT_TAG && !(m->flags & LLMHF_INJECTED) && Win_AppActive()) {
            static POINT last = {-99999, -99999}; static int moved = 0;
            if (w == WM_MOUSEMOVE) {
                if (last.x != -99999) moved += abs(m->pt.x - last.x) + abs(m->pt.y - last.y);
                last = m->pt;
                if (moved > 12) { moved = 0; Input_KeyboardMouseUsed(); }
            } else { moved = 0; Input_KeyboardMouseUsed(); }
        }
    }
    return CallNextHookEx(msHook, code, w, l);
}
// 9.83: the low-level mouse hook on a thread of its own that does nothing but answer it. Windows holds every mouse
//  movement - the cursor itself - until the thread that put the hook answers; on the companion thread (20-odd jobs a
//  pass: the HUD, menus, display, logs) a slow pass held the cursor still and then let it jump: the cursor seen moving
//  ~10 times a second, and in mouse look whole frames where the mouse had not moved at all for MM6 (the motion log: one
//  MM6 frame in four with the facing unchanged while turning, the turn lost). The hook only notes "mouse used".
static DWORD msHookTid = 0;
static DWORD WINAPI MouseHookThread(LPVOID) {
    msHook = SetWindowsHookExA(WH_MOUSE_LL, LLMouse, GetModuleHandleA(NULL), 0);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (m.message == WM_APP + 1) {   // (put the hook in again - asked from the companion thread)
            if (msHook) UnhookWindowsHookEx(msHook);
            msHook = SetWindowsHookExA(WH_MOUSE_LL, LLMouse, GetModuleHandleA(NULL), 0);
            continue;
        }
        TranslateMessage(&m); DispatchMessageA(&m);
    }
    return 0;
}
static void StartMouseHook() {
    HANDLE t = CreateThread(NULL, 0, MouseHookThread, NULL, 0, &msHookTid);
    if (t) CloseHandle(t);
}
static void ReinstallKeyboardHook() {
    if (kbHook) UnhookWindowsHookEx(kbHook);
    kbHook = SetWindowsHookExA(WH_KEYBOARD_LL, LLKeyboard, GetModuleHandleA(NULL), 0);
    if (!kbHook) Log("keyboard hook could not be installed again (%lu)", GetLastError());
    if (msHookTid) PostThreadMessageA(msHookTid, WM_APP + 1, 0, 0);
}

// ------------------------------------------------------------------ finding the game window
static BOOL CALLBACK FindProc(HWND h, LPARAM lp) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || h == ov || h == dimWnd || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    char cls[64]; GetClassNameA(h, cls, sizeof cls);
    if (!strcmp(cls, "MM6DX9Overlay")) return TRUE;
    if (!strcmp(cls, "MM6DX9Hud")) return TRUE;
    // MM6's own window is titled "Might and Magic..."; mods can add windows of the same size over it
    // (e.g. the Graphics Enhancer's OpenGL output window), so the title wins over size.
    char title[64] = {0}; GetWindowTextA(h, title, sizeof title);
    bool isGame = !strncmp(title, "Might and Magic", 15);
    RECT r; GetWindowRect(h, &r);
    HWND* best = (HWND*)lp;
    char bt[64] = {0}; RECT br = {};
    if (*best) { GetWindowTextA(*best, bt, sizeof bt); GetWindowRect(*best, &br); }
    bool bestIsGame = *best && !strncmp(bt, "Might and Magic", 15);
    if (!*best || (isGame && !bestIsGame) ||
        (isGame == bestIsGame && (r.right - r.left) * (r.bottom - r.top) > (br.right - br.left) * (br.bottom - br.top))) *best = h;
    return TRUE;
}

// ------------------------------------------------------------------ window / full screen / display / display mode
// GrayFace's patch owns the window: F4 switches it between a window and (borderless) full screen on the display the
// window is on. So: to move to another display it goes to a window first, is moved there, and back; a display mode
// (resolution / refresh rate) is set on that display with ChangeDisplaySettingsEx while in a window, then full screen
// fits the new size. The display mode itself is set by launch.exe before the game starts. Runs only while the game is in
// front and no menu is open (GrayFace reads F4 in its game loop).
static bool dispPending = false, dispStartupDone = false;
static DWORD dispAt = 0, dispSince = 0;
static int dispActions = 0;
void Companion_DisplayRequest() { dispPending = true; dispActions = 0; dispAt = NowMs() + 400; }
// full screen: no title bar, or (4.23) a window covering its whole display - GrayFace's full screen in RTX mode kept a
// style 4.21/4.22 took for a window, and that "window" was then shrunk to the work area (desktop and taskbar showing)
static bool CoversMonitor(HWND h) {
    MONITORINFO mi = {sizeof mi};
    if (!GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    RECT cr; GetClientRect(h, &cr);
    POINT tl = {0, 0}; ClientToScreen(h, &tl);
    return tl.x <= mi.rcMonitor.left && tl.y <= mi.rcMonitor.top
        && tl.x + cr.right >= mi.rcMonitor.right && tl.y + cr.bottom >= mi.rcMonitor.bottom;
}
bool Companion_IsFullscreen() { return g_hwnd && (!(GetWindowLongA(g_hwnd, GWL_STYLE) & WS_CAPTION) || CoversMonitor(g_hwnd)); }
static void TapF4() { Pad_TapKey(BC_RAWKEY | VK_F4); dispActions++; }
// Puts the game window (when it is a window) to the size chosen in the menu, client area, centred on its display.
void Companion_ResizeWindow() {
    if (!g_hwnd || Companion_IsFullscreen() || IsIconic(g_hwnd)) return;
    MonDesc t = Disp_Target();
    int w = g_cfg.winW, h = g_cfg.winH;
    if (w <= 0) Disp_AutoWindow(t, w, h);
    else w = ((int)(h * Disp_WorldRatio() + 4) / 8) * 8;     // same shape as the 3D world (click areas)
    RECT cr; GetClientRect(g_hwnd, &cr);
    if (cr.right - cr.left == w && cr.bottom - cr.top == h) return;
    RECT r = {0, 0, w, h};
    AdjustWindowRectEx(&r, (DWORD)GetWindowLongA(g_hwnd, GWL_STYLE), GetMenu(g_hwnd) != NULL, (DWORD)GetWindowLongA(g_hwnd, GWL_EXSTYLE));
    int ww = r.right - r.left, wh = r.bottom - r.top;
    int x = t.work.left + std::max(0L, ((t.work.right - t.work.left) - ww) / 2), y = t.work.top + std::max(0L, ((t.work.bottom - t.work.top) - wh) / 2);
    SetWindowPos(g_hwnd, NULL, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
    Log("window resized to %dx%d", w, h);
}
// ---- RTX mode: the game window keeps the size it started with. RTX Remix draws into one back buffer of exactly that
// size (launch.exe sets it, DdrawOverrideWidth / Height); maximizing or dragging the frame made DxWrapper show only the
// top-left part of a picture GrayFace had drawn for the bigger window (a cut-off corner, black elsewhere). So: no
// maximize box, no sizing frame, and size changes are refused. A bigger picture: Window size, Resolution or full screen
// in Settings (the game restarts).
static WNDPROC lockOld = nullptr;
static int lockW = 0, lockH = 0;                 // outer size the window keeps
static LRESULT CALLBACK LockProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_WINDOWPOSCHANGING: {
        WINDOWPOS* p = (WINDOWPOS*)l;
        if (lockW > 0 && !(p->flags & SWP_NOSIZE)) { p->cx = lockW; p->cy = lockH; }
        break;
    }
    case WM_SYSCOMMAND: {
        UINT c = (UINT)(w & 0xFFF0);
        if (c == SC_MAXIMIZE || c == SC_SIZE || c == SC_RESTORE) return 0;
        break;
    }
    case WM_NCLBUTTONDBLCLK: if (w == HTCAPTION) return 0; break;    // double click on the title bar maximizes
    case WM_NCHITTEST: {                                                // the frame's edges: no sizing cursor / drag
        LRESULT r = CallWindowProcA(lockOld, h, m, w, l);
        if (r >= HTLEFT && r <= HTBOTTOMRIGHT) return HTBORDER;
        return r;
    }
    case WM_GETMINMAXINFO: {
        LRESULT r = CallWindowProcA(lockOld, h, m, w, l);
        if (lockW > 0) { MINMAXINFO* mm = (MINMAXINFO*)l; mm->ptMinTrackSize.x = mm->ptMaxTrackSize.x = lockW; mm->ptMinTrackSize.y = mm->ptMaxTrackSize.y = lockH; }
        return r;
    }
    }
    return CallWindowProcA(lockOld, h, m, w, l);
}
static void RemixLockWindow() {
    static HWND done = NULL;
    if (!g_hwnd || done == g_hwnd || IsIconic(g_hwnd)) return;
    if (IsZoomed(g_hwnd) && !Companion_IsFullscreen() && g_cfg.compFull != 1) { ShowWindow(g_hwnd, SW_RESTORE); return; }      // started maximized: back to its own size first
    // (4.14: the window's style is left alone - taking the sizing frame away changed the inside of the window by a few
    //  pixels, and RTX Remix, whose picture must match it, stayed black after that; sizing is only refused below)
    // 4.21: the inside of the window must be exactly RTX Remix's picture (DxWrapper's back buffer). When it is not -
    // Windows display scaling, a frame bigger than launch.exe allowed for, a window the screen could not hold - the
    // picture came out shifted under a black band and cut off. So the window is first given that inside size once.
    RECT cr0; GetClientRect(g_hwnd, &cr0);
    static int tries = 0;
    if (Companion_IsFullscreen() && g_remixBBW > 0 && (cr0.right != g_remixBBW || cr0.bottom != g_remixBBH))
        Diag("PROBLEM: RTX full screen - screen %ldx%ld but RTX Remix's picture %dx%d (zoomed / cut off). Start once more with launch.exe.",
             (long)cr0.right, (long)cr0.bottom, g_remixBBW, g_remixBBH);
    if (!Companion_IsFullscreen() && g_cfg.compFull != 1 && (GetWindowLongA(g_hwnd, GWL_STYLE) & WS_CAPTION) && g_remixBBW >= 320 && g_remixBBH >= 240 && cr0.right > 0 && cr0.bottom > 0 && tries < 3) {
        MONITORINFO mi = {sizeof mi};
        RECT wa = Disp_Target().work;
        if (GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi)) wa = mi.rcWork;
        RECT wr; GetWindowRect(g_hwnd, &wr);
        double rb = (double)g_remixBBW / g_remixBBH, rc = (double)cr0.right / cr0.bottom;
        bool shape = fabs(rb - rc) > rb * 0.005;                  // not the picture's shape: shifted / cut off
        bool off = wr.bottom > wa.bottom + 2 || wr.right > wa.right + 2 || wr.top < wa.top - 2 || wr.left < wa.left - 2;
        if (shape || off) {
            tries++;
            DWORD st = (DWORD)GetWindowLongA(g_hwnd, GWL_STYLE), ex = (DWORD)GetWindowLongA(g_hwnd, GWL_EXSTYLE);
            RECT f = {0, 0, 0, 0}; AdjustWindowRectEx(&f, st, GetMenu(g_hwnd) != NULL, ex);
            int fw = f.right - f.left, fh = f.bottom - f.top;
            int aw = (wa.right - wa.left) - fw, ah = (wa.bottom - wa.top) - fh;
            int w = g_remixBBW, h = g_remixBBH;                       // the picture's size, or as big as fits in its shape
            if (w > aw || h > ah) { h = ah; w = (int)(h * rb + 0.5); if (w > aw) { w = aw; h = (int)(w / rb + 0.5); } }
            int ww = w + fw, wh = h + fh;
            int x = wa.left + std::max(0L, ((wa.right - wa.left) - ww) / 2), y = wa.top + std::max(0L, ((wa.bottom - wa.top) - wh) / 2);
            SetWindowPos(g_hwnd, NULL, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
            Log("RTX mode: window inside %ldx%ld -> %dx%d (RTX Remix's picture %dx%d)", (long)cr0.right, (long)cr0.bottom, w, h, g_remixBBW, g_remixBBH);
            Diag("RTX mode: window inside was %ldx%ld%s, RTX Remix's picture %dx%d - window set to %dx%d", (long)cr0.right, (long)cr0.bottom,
                 off ? " and reached off the screen" : "", g_remixBBW, g_remixBBH, w, h);
            return;                                    // locked on the next tick, at the new size
        }
    }
    RECT r; GetWindowRect(g_hwnd, &r);
    lockW = r.right - r.left; lockH = r.bottom - r.top;
    lockOld = (WNDPROC)SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, (LONG_PTR)LockProc);
    done = g_hwnd;
    RECT cr; GetClientRect(g_hwnd, &cr);
    Log("RTX mode: window size locked at %ldx%ld (picture %ldx%ld)", (long)lockW, (long)lockH, (long)cr.right, (long)cr.bottom);
    Diag("RTX mode: window kept at its size - inside %ldx%ld (RTX Remix's picture must match it)", (long)cr.right, (long)cr.bottom);
}

static void DisplayTick() {
    DWORD now = NowMs();
    if (!g_hwnd || !IsWindow(g_hwnd)) return;
    if (g_cfg.dx9Output == 2) {                   // RTX Remix: no switching or resizing while the game runs (see RemixStartMode)
        static DWORD seen = 0;
        if (!seen) seen = now;
        if (now - seen > 1500) RemixLockWindow();  // (once GrayFace has given the window its size)
        return;
    }
    bool front = GetForegroundWindow() == g_hwnd || GetWindow(GetForegroundWindow(), GW_OWNER) == g_hwnd;
    if (!dispStartupDone) {                     // settings saved last time: applied once the game has been up 3 s
        if (!front) { dispSince = 0; return; }
        if (!dispSince) dispSince = now;
        if (now - dispSince < 3000) return;
        dispStartupDone = true;
        if (g_cfg.compFull >= 0 || g_cfg.monitor > 0 || g_cfg.resW > 0) Companion_DisplayRequest();
    }
    static int lastFs = -1;
    int fsNow = Companion_IsFullscreen() ? 1 : 0;
    if (lastFs == 1 && fsNow == 0 && !Menu_IsOpen()) { static DWORD due = 0; if (!due) due = now + 300; if (now >= due) { due = 0; lastFs = fsNow; Companion_ResizeWindow(); } }
    else lastFs = fsNow;
    if (!dispPending || now < dispAt || Menu_IsOpen() || !front || IsIconic(g_hwnd)) return;
    if (dispActions > 8) { dispPending = false; Log("display: gave up (window state did not follow)"); return; }
    MonDesc t = Disp_Target();
    bool fs = Companion_IsFullscreen();
    bool wantFs = g_cfg.compFull < 0 ? fs : g_cfg.compFull == 1;
    // 1. the right display
    if (MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST) != t.h) {
        if (fs) { TapF4(); dispAt = now + 800; return; }
        RECT wr; GetWindowRect(g_hwnd, &wr);
        int w = wr.right - wr.left, h = wr.bottom - wr.top;
        int x = t.work.left + std::max(0L, ((t.work.right - t.work.left) - w) / 2), y = t.work.top + std::max(0L, ((t.work.bottom - t.work.top) - h) / 2);
        SetWindowPos(g_hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Log("display: window moved to %s", t.dev.c_str());
        dispActions++; dispAt = now + 400; return;
    }
    // 2. the display mode is not changed here: switching it under the running game (Direct3D 9 device, the enhancer's
    //    OpenGL window) made the picture flicker and could crash. launch.exe sets it before the game starts instead.
    // 3. window or full screen
    if (fs != wantFs) { TapF4(); dispAt = now + 800; return; }
    if (!fs) Companion_ResizeWindow();
    dispPending = false;
    Log("display: %s on %s", fs ? "full screen" : "window", t.dev.c_str());
}

static void NativeMenuTick(); static void (*volatile nativeMenuKeep)() = NativeMenuTick;
// 6.94: the most out of the computer for the game - asked of Windows once at start, each in the render log:
//  - graphics card: Windows' per-program choice (Settings > Display > Graphics) set to "High performance" for MM6.exe
//    when it has none yet (HKCU\Software\Microsoft\DirectX\UserGpuPreferences: GpuPreference=2) - on a computer with two
//    graphics chips (laptops) the game runs on the strong one; takes effect from the next start
//  - no power throttling (Windows 10/11's "EcoQoS" - lower clocks for programs it thinks are in the background)
//  - the game's process above normal priority, the computer kept awake (no sleep / display off while playing)
//  [General] PerformanceBoost = 0 turns all of it off.
static void PerfBoost() {
    if (!GetPrivateProfileIntA("General", "PerformanceBoost", 1, (ExeDirPath() + "MM6_DX9.ini").c_str())) { Diag("Performance boost: off ([General] PerformanceBoost=0)"); return; }
    char exe[MAX_PATH] = ""; GetModuleFileNameA(NULL, exe, MAX_PATH);
    const char* gpu = "unchanged";
    HKEY k;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\DirectX\\UserGpuPreferences", 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) {
        char cur[128] = ""; DWORD n = sizeof cur, type = 0;
        if (RegQueryValueExA(k, exe, NULL, &type, (BYTE*)cur, &n) != ERROR_SUCCESS) {
            const char* v = "GpuPreference=2;";
            gpu = RegSetValueExA(k, exe, 0, REG_SZ, (const BYTE*)v, (DWORD)strlen(v) + 1) == ERROR_SUCCESS ? "set to High performance (from the next start)" : "could not be set";
        } else gpu = strstr(cur, "GpuPreference=2") ? "High performance (already)" : "left as you set it";
        RegCloseKey(k);
    }
    // power throttling off (ProcessPowerThrottling = 4, PROCESS_POWER_THROTTLING_STATE {Version 1, ControlMask EXECUTION_SPEED 1, StateMask 0})
    const char* thr = "not available (Windows before 10)";
    typedef BOOL (WINAPI *SPI)(HANDLE, int, LPVOID, DWORD);
    if (SPI spi = (SPI)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetProcessInformation")) {
        struct { ULONG Version, ControlMask, StateMask; } st = {1, 1, 0};
        thr = spi(GetCurrentProcess(), 4, &st, sizeof st) ? "off" : "could not be turned off";
    }
    BOOL pr = SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
    Diag("Performance boost: graphics card choice for MM6.exe %s; power throttling %s; priority %s; kept awake", gpu, thr, pr ? "above normal" : "unchanged");
}

// ---- 7.67: mouse look of MM6 DX9's own. GrayFace's mouse look did not turn the view any more (the cursor did not lock
// in, the view stayed put). In the game view the mouse now turns the party left / right and looks up / down by itself:
// raw mouse movement (Windows' raw input - not the cursor, so no edge stops it) goes straight into MM6's party
// direction and look angle, and the cursor is kept on the middle of MM6's 3D view - a click hits what is straight
// ahead. Middle mouse button or Caps Lock: mouse look off / on (free cursor); holding the right button frees the cursor
// while held. Not while a menu, a dialog or the controller is in use, and not while GrayFace's own mouse look has the
// cursor (hidden). MM6_DX9.ini [Controls] MouseLook=0 turns it off, MouseLookSpeed (100 = normal), MouseLookInvert,
// MouseLookMaxPitch (MM6's look-angle units, 2048 a full turn; 128 = MM6's own keys' limit, 200 by default).
static bool RenderRect(RECT& r);
static volatile LONG mlRawX = 0, mlRawY = 0;   // (9.74: raw counts for the patch's mouse look, GrayFace's raw mode)
extern "C" __declspec(dllexport) int MM6DX9_PeekRawMouse(int* x, int* y) { *x = (int)mlRawX; *y = (int)mlRawY; return 1; }
extern "C" __declspec(dllexport) int MM6DX9_TakeRawMouse(int* x, int* y) { *x = (int)InterlockedExchange(&mlRawX, 0); *y = (int)InterlockedExchange(&mlRawY, 0); return 1; }
static volatile LONG mlDx = 0, mlDy = 0; static volatile bool mlRight = false; static volatile LONG mlToggles = 0;
// 9.60: the mouse look straight from the raw mouse, on a thread of its own: the moves were gathered and handed on by the
//  companion thread's loop, which also does the HUD, the hints and more - the motion log showed the facing changing only
//  every 3 - 4 frames, in jumps (the loop's turns), where GrayFace's patch turned it a little every frame. Now each raw
//  mouse message is turned into look at once (MM6's thread puts it into the facing every frame, as before).
static volatile bool mlDirect = false; static volatile float mlKx = 0, mlKy = 0; static volatile int mlMaxP = 460;
bool Look_Add(float dDir, float dLook, int maxP); extern volatile DWORD g_mlStamp;
volatile LONG mlUnlockToggles = 0; volatile bool mlHideNow = false;   // (8.28)
static LRESULT CALLBACK MlWnd(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INPUT) {
        RAWINPUT ri; UINT sz = sizeof ri;
        if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) != (UINT)-1 && ri.header.dwType == RIM_TYPEMOUSE) {
            const RAWMOUSE& rm = ri.data.mouse;
            if (!(rm.usFlags & MOUSE_MOVE_ABSOLUTE) && (rm.lLastX || rm.lLastY)) {
                InterlockedExchangeAdd(&mlRawX, rm.lLastX); InterlockedExchangeAdd(&mlRawY, rm.lLastY);
                if (mlDirect && Look_Add(-rm.lLastX * mlKx, -rm.lLastY * mlKy, mlMaxP)) g_mlStamp = GetTickCount();   // (9.60: at once)
                else { InterlockedExchangeAdd(&mlDx, rm.lLastX); InterlockedExchangeAdd(&mlDy, rm.lLastY); }
            }
            if (rm.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN) InterlockedIncrement(&mlToggles);
            if (rm.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) mlRight = true;
            if (rm.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP) mlRight = false;
        }
    }
    return DefWindowProcA(h, m, w, l);
}
static int MlIni(const char* k, int def) { return GetPrivateProfileIntA("Controls", k, def, (ExeDirPath() + "MM6_DX9.ini").c_str()); }
void Gfx_SkipNote();
// 7.75: the game view over the whole window (no enhancer): MM6 takes its mouse through its ScreenToClient import (the
//  enhancer's Full HD did the same, 0x4B9224). In the game view the window's point is moved to the matching point of
//  MM6's own 3D view (the whole window's world is laid into that box for MM6's picking, gpuworld.cpp): what is under the
//  cursor on screen is what MM6 finds under its mouse; MM6's hidden old buttons are never hit.
bool GePresent_NoGeFull();
// 8.92: MM6 DX9's own patch in place of GrayFace's (patch\mm6dx9patch.cpp): GrayFace's patch handed MM6 its mouse as
//  MM6's own 640x480 points (window messages and GetCursorPos); without it MM6 got the window's / screen's points -
//  every click fell outside its 640x480 screen. Now MM6 DX9 hands MM6 its 640x480 points itself while its own patch runs.
void Diag(const char*, ...);
static bool OwnPatch() {
    static int own = -1;
    if (own < 0) { HMODULE m = GetModuleHandleA("MM6DX9.dll"); if (!m) m = GetModuleHandleA("MM6patch.dll"); if (m) { own = GetProcAddress(m, "MM6DX9_OwnPatch") ? 1 : 0; { typedef int (*H_t)(); H_t hy = (H_t)GetProcAddress(m, "MM6DX9_Hybrid"); if (hy && hy()) own = 0; }   /* (9.71: GrayFace's engine runs the game) */
        if (own) { typedef int (*V_t)(); V_t v = (V_t)GetProcAddress(m, "MM6DX9_PatchVersion"); int ver = v ? v() : 0;
            if (ver >= 930) { extern const char* g_ownPatchNote; Diag("MM6 DX9 Patch: version %d.%02d in use (%s)", ver / 100, ver % 100, g_ownPatchNote); }
            else Diag("MM6 DX9 Patch: an OLD copy of MM6 DX9's MM6patch.dll is in use (before 9.30 - none of the newer game fixes) - start the game with launch.exe so it puts the new one in; see MM6_DX9_launch.log if it can't"); } } }
    return own == 1;
}
bool GePresent_GfBox(RECT& r);
static void Mm6Box(HWND h, RECT& B) {                      // (where MM6's 640x480 is shown in the window - the 4:3 box)
    if (GePresent_GfBox(B) && B.right > B.left && B.bottom > B.top) return;
    RECT cr; GetClientRect(h, &cr); int bw = std::min(cr.right, cr.bottom * 4 / 3), bh = bw * 3 / 4;
    if (bw <= 0 || bh <= 0) { B = RECT{0, 0, 640, 480}; return; }
    B = RECT{(cr.right - bw) / 2, (cr.bottom - bh) / 2, (cr.right - bw) / 2 + bw, (cr.bottom - bh) / 2 + bh};
}
static POINT ClientToMm6(HWND h, POINT c) {
    RECT B; Mm6Box(h, B);
    POINT q = {(LONG)((c.x - B.left) * 640LL / std::max(1L, B.right - B.left)), (LONG)((c.y - B.top) * 480LL / std::max(1L, B.bottom - B.top))};
    q.x = std::max(0L, std::min(639L, q.x)); q.y = std::max(0L, std::min(479L, q.y));
    return q;
}
typedef BOOL (WINAPI* S2C_t)(HWND, LPPOINT);
static S2C_t prevS2C = nullptr; static volatile LONG s2cMoved = 0;
static bool RenderRect(RECT& r);
bool GePresent_GfBox(RECT& r); bool GePresent_NoGeBox(RECT& r);
static volatile LONG s2cOutX = 0, s2cOutY = 0; static volatile DWORD s2cOutAt = 0;
bool CompanionS2COut(POINT& p) {
    if (!s2cOutAt || GetTickCount() - s2cOutAt > 250) return false;
    p.x = s2cOutX; p.y = s2cOutY; return true;
}
// the 640x480 point MM6 should get for the window's client point c (false: nothing to move)
static bool WantMM6(HWND h, POINT c, double& mx, double& my, RECT& B) {
    RECT cr, D;
    if (!h || !GetClientRect(h, &cr) || cr.right <= 0 || cr.bottom <= 0 || !GePresent_GfBox(B) || !GePresent_NoGeBox(D) || B.right <= B.left || B.bottom <= B.top || D.right <= D.left || D.bottom <= D.top) return false;
    auto rd = [](uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; };
    int32_t scr = rd(0x4BCDD8), mm = rd(0x5F811C);
    (void)scr; (void)mm;   // (7.82: the game view is not moved any more - the picking buffer follows GrayFace's mouse)
    bool WideMenu_Map(POINT c, double& mx, double& my);
    if (!WideMenu_Map(c, mx, my)) {   // (7.94: a redrawn screen: its buttons are MM6's own, elsewhere a spot with none)
        mx = (c.x - D.left + 0.5) * 640.0 / (D.right - D.left); my = (c.y - D.top + 0.5) * 480.0 / (D.bottom - D.top);
    }
    mx = std::max(0.0, std::min(639.0, mx)); my = std::max(0.0, std::min(479.0, my));
    return true;
}
static BOOL WINAPI Hk_S2C(HWND h, LPPOINT p) {
    // 7.80: whenever MM6 DX9 shows MM6's picture itself (no enhancer) and somewhere else than GrayFace takes the mouse
    //  for it (the picture over the whole window, the 4:3 box on menus / character pages / houses), the point
    //  is moved to the same spot of GrayFace's box - so a click lands on what is drawn under the cursor
    RECT B; double mx, my;
    if (OwnPatch()) return prevS2C ? prevS2C(h, p) : ::ScreenToClient(h, p);   // (8.92: the point is MM6's already - Hk_GCP)
    if (p && h) {
        POINT c = *p; ::ScreenToClient(h, &c);
        if (WantMM6(h, c, mx, my, B)) {
            POINT q = {B.left + (LONG)(mx * (B.right - B.left) / 640.0), B.top + (LONG)(my * (B.bottom - B.top) / 480.0)};
            s2cOutX = q.x; s2cOutY = q.y; s2cOutAt = GetTickCount();
            if (q.x != c.x || q.y != c.y) { ClientToScreen(h, &q); *p = q; InterlockedIncrement(&s2cMoved); }
        }
    }
    return prevS2C ? prevS2C(h, p) : ::ScreenToClient(h, p);
}
// 7.81: MM6 reads its mouse at 0x45ADF0 with GetCursorPos (0x4B9168) and calls ScreenToClient only in a window
//  ([0x9B10B4]); in full screen GrayFace's GetCursorPos hands MM6 its 640x480 point straight away - the ScreenToClient
//  move of 7.75 / 7.80 was never reached (render log: a click in the middle of the screen came to MM6 as 320,240, the
//  middle of its frame, not of its 3D view). When the point handed back is not the screen point, it is MM6's 640x480
//  point: it is replaced by the one wanted.
typedef BOOL (WINAPI* GCP_t)(LPPOINT);
static GCP_t prevGCP = nullptr; static volatile LONG gcpMoved = 0;
static POINT WindowToMm6(HWND h, POINT c);
static BOOL WINAPI Hk_GCP(LPPOINT p) {
    BOOL r = prevGCP ? prevGCP(p) : ::GetCursorPos(p);
    if (OwnPatch() && r && p && g_hwnd) {                    // (8.92: MM6's 640x480 point, as GrayFace's patch gave it)
        POINT c = *p; ::ScreenToClient(g_hwnd, &c);
        POINT q = WindowToMm6(g_hwnd, c);
        bool windowed = !IsBadReadPtr((void*)0x9B10B4, 4) && *(volatile int32_t*)0x9B10B4 != 0;
        if (windowed) { POINT sc = q; ::ClientToScreen(g_hwnd, &sc); *p = sc; } else *p = q;   // (in a window MM6 calls ScreenToClient itself)
        static bool said = false; if (!said) { said = true; Diag("MM6 DX9 Patch: MM6's mouse given as its 640x480 point (window %ld,%ld -> %ld,%ld)%s", c.x, c.y, q.x, q.y, windowed ? " - MM6 in a window" : ""); }
        return r;
    }
    POINT raw;
    if (r && p && g_hwnd && ::GetCursorPos(&raw) && (raw.x != p->x || raw.y != p->y)) {
        POINT c = raw; ::ScreenToClient(g_hwnd, &c);
        RECT B; double mx, my;
        if (WantMM6(g_hwnd, c, mx, my, B)) {
            POINT q = {B.left + (LONG)(mx * (B.right - B.left) / 640.0), B.top + (LONG)(my * (B.bottom - B.top) / 480.0)};
            // (only where the point handed back is GrayFace's 640x480 one: within a few points of its box's mapping)
            double gx = (c.x - B.left) * 640.0 / (B.right - B.left), gy = (c.y - B.top) * 480.0 / (B.bottom - B.top);
            if (fabs(p->x - gx) <= 3 && fabs(p->y - gy) <= 3) {
                p->x = (LONG)mx; p->y = (LONG)my; InterlockedIncrement(&gcpMoved);
                s2cOutX = q.x; s2cOutY = q.y; s2cOutAt = GetTickCount();
                static bool said = false; if (!said) { said = true; Diag("Whole-window view: MM6's mouse moved at GetCursorPos (window %ld,%ld -> MM6 %d,%d)", c.x, c.y, (int)mx, (int)my); }
            }
        }
    }
    return r;
}
static void TakeSlot(uintptr_t slot, void* fn, void** prev, const char* what) {
    if (IsBadReadPtr((void*)slot, 4)) return;
    void* cur = *(void**)slot;
    if (!cur || cur == fn) return;
    *prev = cur;
    DWORD op; if (!VirtualProtect((void*)slot, 4, PAGE_READWRITE, &op)) { Diag("Whole-window view: MM6's %s import could not be taken", what); return; }
    *(void**)slot = fn; VirtualProtect((void*)slot, 4, op, &op);
    HMODULE m = nullptr; char nm[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)cur, &m)) GetModuleFileNameA(m, nm, MAX_PATH);
    const char* b = strrchr(nm, '\\');
    Diag("Whole-window view: MM6's mouse taken at its %s import (was %s) - the cursor's point is moved to what is drawn under it", what, b ? b + 1 : nm);
}
static void FullViewMouse_Init() {                         // (called again every second: if another hook replaced ours, ours goes on top)
    TakeSlot(0x4B9224, (void*)&Hk_S2C, (void**)&prevS2C, "ScreenToClient");
    TakeSlot(0x4B9168, (void*)&Hk_GCP, (void**)&prevGCP, "GetCursorPos");
}
// 8.93: with MM6 DX9's own patch the cursor stays on the game's window while the game is in front (with several
//  monitors it no longer slides onto the next screen in the middle of a fight); free again the moment another program
//  is in front, the window is minimised or MM6 DX9's own menus are open. [Controls] KeepCursorInWindow = 0: never.
static void OwnPatchClip_Tick() {
    static bool clipped = false; static RECT last = {};
    bool want = OwnPatch() && g_hwnd && !IsIconic(g_hwnd) && GetForegroundWindow() == g_hwnd && !Menu_IsOpen() && MlIni("KeepCursorInWindow", 1) != 0;
    if (want) {
        RECT cr; GetClientRect(g_hwnd, &cr); POINT a = {0, 0}, b = {cr.right, cr.bottom}; ClientToScreen(g_hwnd, &a); ClientToScreen(g_hwnd, &b);
        RECT r = {a.x, a.y, b.x, b.y}, cur;
        if (r.right > r.left && r.bottom > r.top && (!clipped || memcmp(&r, &last, sizeof r) || (GetClipCursor(&cur) && memcmp(&cur, &r, sizeof r)))) {
            ClipCursor(&r); last = r;
            if (!clipped) Diag("MM6 DX9 Patch: the cursor kept on the game's window (%ld,%ld - %ld,%ld)", r.left, r.top, r.right, r.bottom);
            clipped = true;
        }
    } else if (clipped) { ClipCursor(NULL); clipped = false; }
}
// 8.96: MM6 DX9's own patch - GrayFace's keys, made here (their keys as set in MM6.ini [Settings], changed on the
//  settings' Game tab): inventory (I), character screen (~, opens and closes), autorun (F3: walks on until a move key, a
//  screen or another program), double speed (F2: MM6's clock twice as fast - MM6DX9_Speed in the own patch), the mouse
//  wheel flying up / down (MouseWheelFly). Quick save / quick load come in the next part.
static volatile LONG autorun = 0; static volatile DWORD wheelUpTo = 0; static volatile int wheelKey = 0;
static void Autorun_Set(bool on) {
    if (on == (autorun != 0)) return;
    autorun = on ? 1 : 0; Out_Key(VK_UP, on);
    Diag("MM6 DX9 Patch: autorun %s", on ? "on" : "off");
}
static void OwnKeys_Tick() {
    QuickLoad_Tick();
    if (autorun) {
        int scr = IsBadReadPtr((void*)0x4BCDD8, 4) ? -1 : *(volatile int32_t*)0x4BCDD8;
        if (!OwnPatch() || !Win_AppActive() || Menu_IsOpen() || scr != 0) Autorun_Set(false);
    }
    if (wheelKey && (int)(GetTickCount() - wheelUpTo) >= 0) { Out_Key(wheelKey, false); wheelKey = 0; }
    // 9.43: MouseLookFly (GrayFace's, MM6.ini, 1 here): while flying in mouse look, moving forward climbs when you look
    //  up and sinks when you look down - MM6's own fly up / fly down keys held for it (the same ones the wheel uses)
    static int mlFly = -1; static int flyKey = 0;
    if (mlFly < 0) mlFly = GetPrivateProfileIntA("Settings", "MouseLookFly", 1, (ExeDirPath() + "MM6.ini").c_str()) ? 1 : 0;
    int want = 0;
    if (mlFly && mlHideNow && OwnPatch() && !IsBadReadPtr((void*)0x908CA8, 0x44)) {
        bool flying = *(volatile int32_t*)0x908CE8 != 0;
        bool fwd = autorun || (GetAsyncKeyState(GF_Physical(VK_UP)) & 0x8000) || (GetAsyncKeyState(VK_UP) & 0x8000);
        int look = *(volatile int32_t*)0x908CA8;
        if (flying && fwd && look > 48) want = VK_INSERT; else if (flying && fwd && look < -48) want = VK_DELETE;
    }
    if (want != flyKey && !wheelKey) { if (flyKey) Out_Key(flyKey, false); if (want) Out_Key(want, true); flyKey = want; }
}
static bool OwnKeys_Wheel(int delta) {                    // (true: taken - flying up / down)
    if (!OwnPatch() || Menu_IsOpen() || !GetPrivateProfileIntA("Settings", "MouseWheelFly", 1, (ExeDirPath() + "MM6.ini").c_str())) return false;
    int scr = IsBadReadPtr((void*)0x4BCDD8, 4) ? -1 : *(volatile int32_t*)0x4BCDD8; if (scr != 0) return false;
    int k = delta > 0 ? VK_INSERT : VK_DELETE;              // (MM6's own fly up / fly down keys)
    if (wheelKey && wheelKey != k) Out_Key(wheelKey, false);
    if (wheelKey != k) Out_Key(k, true);
    wheelKey = k; wheelUpTo = GetTickCount() + 160;          // (held a moment per notch - MM6 looks at its keys every frame)
    return true;
}
// 8.97: quick save / quick load with MM6 DX9's own patch. MM6 has 40 save slots (Saves\save000.mm6 - save039.mm6);
//  its save routine writes into one by number. A quick save only ever goes into a slot that is empty or holds a quick
//  save already (its name, the first 20 bytes of the save's header.bin, starts with "Quicksave") - never over one of
//  the player's own saves. Up to MM6.ini QuickSavesCount of them (empty slots from the last one down); when that many
//  are there, the oldest is written again. Quick load loads the newest of them through MM6's own Load Game screen.
static std::string SaveName(int slot, FILETIME* ft) {   // ("" no file, "?" unreadable)
    char f[MAX_PATH]; snprintf(f, sizeof f, "%sSaves\\save%03d.mm6", ExeDirPath().c_str(), slot);
    HANDLE h = CreateFileA(f, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return "";
    if (ft) GetFileTime(h, NULL, NULL, ft);
    auto rd = [&](uint32_t off, void* b, DWORD n) { OVERLAPPED o = {}; o.Offset = off; DWORD got = 0; return ReadFile(h, b, n, &got, &o) && got == n; };
    std::string name = "?"; uint8_t hd[0x120];
    if (rd(0, hd, sizeof hd) && !memcmp(hd, "LOD", 3)) {
        uint32_t base = *(uint32_t*)(hd + 0x110), cnt = *(uint32_t*)(hd + 0x11C);
        if (cnt < 5000) { std::vector<uint8_t> d((size_t)cnt * 32);
            if (rd(base, d.data(), (DWORD)d.size())) for (uint32_t i = 0; i < cnt; i++) {
                const uint8_t* e = d.data() + (size_t)i * 32;
                if (_strnicmp((const char*)e, "header.bin", 16)) continue;
                char nm[21] = {}; if (rd(base + *(uint32_t*)(e + 16), nm, 20)) name = nm;
                break; } }
    }
    CloseHandle(h); return name;
}
static int QuickSaveSlot() {                              // (-1: no slot it may use)
    int want = std::max(1, std::min(10, (int)GetPrivateProfileIntA("Settings", "QuickSavesCount", 3, (ExeDirPath() + "MM6.ini").c_str())));
    int quick = 0, oldest = -1; FILETIME oldT = {0xFFFFFFFF, 0xFFFFFFFF}; int empty = -1;
    for (int i = 39; i >= 0; i--) {
        FILETIME t = {}; std::string n = SaveName(i, &t);
        if (n.empty()) { if (empty < 0) empty = i; continue; }
        if (_strnicmp(n.c_str(), "Quicksave", 9) == 0) { quick++; if (CompareFileTime(&t, &oldT) < 0) { oldT = t; oldest = i; } }
    }
    if (quick < want && empty >= 0) return empty;
    return oldest;                                        // (none of its own yet and no empty slot: -1)
}
static int QuickLoadSlot() {
    int best = -1; FILETIME bt = {};
    for (int i = 0; i < 40; i++) { FILETIME t = {}; std::string n = SaveName(i, &t); if (_strnicmp(n.c_str(), "Quicksave", 9) == 0 && (best < 0 || CompareFileTime(&t, &bt) > 0)) { best = i; bt = t; } }
    return best;
}
static bool QuickKeys(int vk, bool down) {             // (8.97 / 8.98: F11 or MM6.ini QuickSavesKey, QuickLoadKey)
    int qsk = GF_Key("QuickSavesKey", VK_F11), qlk = GF_Key("QuickLoadKey", VK_F8);
    bool isSave = vk == qsk || (vk == VK_F11 && qlk != VK_F11), isLoad = vk == qlk;
    if (!isSave && !isLoad) return false;
    static bool held[256];
    if (!down) { if (held[vk]) { held[vk] = false; return true; } return false; }
    if (held[vk]) return true;                             // (auto-repeat)
    int scr = IsBadReadPtr((void*)0x4BCDD8, 4) ? -1 : *(volatile int32_t*)0x4BCDD8;
    Diag("MM6 DX9 quick keys: %s pressed (key %d, MM6 screen %d, %s patch)", isSave ? "quick save" : "quick load", vk, scr, OwnPatch() ? "MM6 DX9's own" : "GrayFace's");
    if (isSave) {
        if (scr != 0) { Diag("MM6 DX9 quick keys: quick save only from the game view"); held[vk] = true; return true; }                    // (8.97)
        int slot = QuickSaveSlot();
        if (slot < 0) Diag("MM6 DX9 Patch: quick save - no slot free (all 40 hold your own saves)");
        else { Autorun_Set(false); SYSTEMTIME st; GetLocalTime(&st); Gfx_Command(41, 0, slot, st.wHour * 100 + st.wMinute, 0, nullptr); Diag("MM6 DX9 Patch: quick save into slot %d (Saves\\save%03d.mm6)", slot, slot); }
        held[vk] = true; return true;
    }
    if (isLoad) {
        if (scr != 0 && scr != 1) { Diag("MM6 DX9 quick keys: quick load only from the game view or game menu"); held[vk] = true; return true; }
        int slot = QuickLoadSlot();
        if (slot < 0) Diag("MM6 DX9 Patch: quick load - no quick save yet");
        else { Autorun_Set(false); QuickLoad_Want(slot); if (scr == 0) Pad_TapKey(BC_RAWKEY | VK_ESCAPE); Gfx_NativeAction(125);
               Diag("MM6 DX9 Patch: quick load from slot %d - through MM6's Load Game", slot); }
        held[vk] = true; return true;
    }
    return false;
}
static bool OwnKeys_Key(int vk, bool down) {              // (true: the key is taken)
    if (Menu_IsOpen() || !Win_AppActive()) return false;
    if (vk <= 0 || vk > 255) return false;
    if (QuickKeys(vk, down)) return true;                 // (8.98: with either patch)
    if (!OwnPatch()) return false;
    if (autorun && down && (vk == VK_UP || vk == VK_DOWN)) Autorun_Set(false);   // (a move key ends it - the key goes on)
    int inv = GF_Key("InventoryKey", 'I'), chr = GF_Key("ToggleCharacterScreenKey", VK_OEM_3), run = GF_Key("AutorunKey", VK_F3), dbl = GF_Key("DoubleSpeedKey", VK_F2);
    int scr = IsBadReadPtr((void*)0x4BCDD8, 4) ? -1 : *(volatile int32_t*)0x4BCDD8;
    static bool held[256];
    if (vk <= 0 || vk > 255) return false;
    if (!down) { if (held[vk]) { held[vk] = false; return true; } return false; }
    if (vk == inv && inv) { if (scr == 0 || scr == 7 || scr == 15) { Gfx_Command(40, 0, 1, 0, 0, nullptr); held[vk] = true; return true; } return false; }
    if (vk == chr && chr) { if (scr == 0 || scr == 7) { Gfx_Command(40, 0, 0, 0, 0, nullptr); held[vk] = true; return true; } return false; }
    if (vk == run && run && scr == 0) { Autorun_Set(!autorun); held[vk] = true; return true; }
    if (vk == dbl && dbl) {
        typedef void (*Sp_t)(int); typedef int (*Gs_t)();
        HMODULE m = GetModuleHandleA("MM6DX9.dll"); if (!m) m = GetModuleHandleA("MM6patch.dll"); Sp_t sp = m ? (Sp_t)GetProcAddress(m, "MM6DX9_Speed") : nullptr; Gs_t gs = m ? (Gs_t)GetProcAddress(m, "MM6DX9_GetSpeed") : nullptr;
        if (sp && gs) { int now = gs() == 1 ? 2 : 1; sp(now); Diag("MM6 DX9 Patch: double speed %s", now == 2 ? "on" : "off"); held[vk] = true; return true; }
        return false;
    }
    return false;
}
static DWORD WINAPI MlThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    WNDCLASSA wc = {}; wc.lpfnWndProc = MlWnd; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "MM6DX9MouseLook";
    RegisterClassA(&wc);
    HWND h = CreateWindowExA(0, wc.lpszClassName, "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    RAWINPUTDEVICE rid = {0x01, 0x02, RIDEV_INPUTSINK, h};
    Log("mouse look: %s (a thread of its own - each mouse move turned into look at once)", h && RegisterRawInputDevices(&rid, 1, sizeof rid) ? "raw mouse input on" : "raw mouse input could not be registered");
    MSG m; while (GetMessageA(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageA(&m); }
    return 0;
}
static void MouseLook_Init() {
    if (!MlIni("MouseLook", 1)) { Log("mouse look: off (MM6_DX9.ini [Controls] MouseLook=0)"); return; }
    HANDLE t = CreateThread(NULL, 0, MlThread, NULL, 0, NULL); if (t) CloseHandle(t);
}
// 9.40: the look (mouse / right stick) handed to MM6 DX9's patch, which puts it into MM6's facing on MM6's own thread
//  right before MM6's movement runs - written from here, MM6's movement threw away what came between its read and write
typedef void (*AddLook_t)(float, float, int); typedef void (*LookFine_t)(float*, float*); typedef void (*ClearLook_t)();
static AddLook_t pAddLook = nullptr; static LookFine_t pLookFine = nullptr; static ClearLook_t pClearLook = nullptr; static int lookRes = -1;
static bool LookResolve() {
    if (lookRes >= 0) return lookRes == 1;
    HMODULE m = GetModuleHandleA("MM6DX9.dll"); if (!m) m = GetModuleHandleA("MM6patch.dll");
    typedef int (*R_t)(); R_t r = m ? (R_t)GetProcAddress(m, "MM6DX9_LookReady") : nullptr;
    if (r && r()) { pAddLook = (AddLook_t)GetProcAddress(m, "MM6DX9_AddLook"); pLookFine = (LookFine_t)GetProcAddress(m, "MM6DX9_LookFine"); pClearLook = (ClearLook_t)GetProcAddress(m, "MM6DX9_ClearLook"); }
    lookRes = pAddLook && pLookFine ? 1 : 0;
    Diag("Look: %s", lookRes ? "the mouse / stick look goes into MM6's facing on MM6's own thread (MM6 DX9's patch)" : "written straight into MM6's facing (the patch can't take it)");
    return lookRes == 1;
}
bool Look_Add(float dDir, float dLook, int maxP) { if (!LookResolve()) return false; pAddLook(dDir, dLook, maxP); return true; }
bool Look_Fine(float& dir, float& look) { if (!LookResolve()) return false; pLookFine(&dir, &look); return true; }
void Look_Clear() { if (LookResolve() && pClearLook) pClearLook(); }
volatile float g_mlYawF = 0, g_mlPitchF = 0; volatile DWORD g_mlStamp = 0;   // (9.32)
extern "C" { volatile long MM6DX9_MouseLookOn = 0; }
// 9.69: the point the mouse look keeps the cursor on (screen coordinates): the middle of MM6's 3D view where the window
//  shows it. Exported for the patch, which (GrayFace's way, MouseSensitivityDirectMul = 0) reads the cursor's move from
//  it and puts it back there itself, on MM6's own thread, every frame.
static bool MlCenter(POINT& c) {
    auto rdI = [](uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; };
    int x1 = rdI(0x9DE398), y1 = rdI(0x9DE39C), x2 = rdI(0x9DE3A0), y2 = rdI(0x9DE3A4);
    if (!(x1 >= 0 && x2 > x1 + 50 && x2 < 640 && y1 >= 0 && y2 > y1 + 50 && y2 < 480)) { x1 = 8; y1 = 8; x2 = 468; y2 = 352; }
    RECT rr; if (!g_hwnd || !RenderRect(rr) || rr.right <= rr.left) return false;
    c = {rr.left + (LONG)((x1 + x2) * 0.5 * (rr.right - rr.left) / 640), rr.top + (LONG)((y1 + y2) * 0.5 * (rr.bottom - rr.top) / 480)};
    if (GePresent_NoGeFull()) { RECT cr; if (GetClientRect(g_hwnd, &cr)) c = {cr.right / 2, cr.bottom / 2}; }
    ClientToScreen(g_hwnd, &c);
    return true;
}
extern "C" __declspec(dllexport) int MM6DX9_MouseCenter(int* x, int* y) { POINT c; if (!MlCenter(c)) return 0; *x = c.x; *y = c.y; return 1; }
static bool GfCursorMode() {   // (GrayFace's MM6.ini: MouseSensitivityDirectMul 0 or none = the cursor's own move, not the raw mouse)
    static int m = -1; static DWORD at = 0;
    if (m < 0 || GetTickCount() - at > 2000) { at = GetTickCount(); char b[32]; GetPrivateProfileStringA("Settings", "MouseSensitivityDirectMul", "0", b, sizeof b, (ExeDirPath() + "MM6.ini").c_str()); m = atof(b) <= 0 && MlIni("RawMouseLook", 0) == 0 ? 1 : 0; }
    return m == 1;
}
static void MouseLook_Tick() {
    static int on = -1, speed = 100, invert = 0, maxP = 128; static bool active = false, wasActive = false; static LONG togSeen = 0;
    if (on < 0) { on = MlIni("MouseLook", 1) ? 1 : 0; speed = std::max(10, std::min(400, MlIni("MouseLookSpeed", 100))); invert = MlIni("MouseLookInvert", 0); maxP = std::max(32, std::min(500, MlIni("MouseLookMaxPitch", 460))); }   // (9.39: 460 = 81 degrees up / down - was 200, 35 degrees: a narrow band to look in)
    LONG dx = InterlockedExchange(&mlDx, 0), dy = InterlockedExchange(&mlDy, 0);
    if (!on) return;
    {   // 9.56: GrayFace's MM6patch.dll chosen for comparing (Settings, Game patch): its own mouse look does the looking
        static int gf = -1; if (gf < 0) { HMODULE p = GetModuleHandleA("MM6patch.dll"); gf = p && !GetProcAddress(p, "MM6DX9_PatchVersion") ? 1 : (p ? 0 : -1); }
        if (gf == 1) { if (mlHideNow) { mlHideNow = false; void Hud_Crosshair(bool); Hud_Crosshair(false); } return; }
    }
    // 9.41: GrayFace's mouse look keys (MM6.ini, his names and defaults): MouseLookChangeKey (4 = the middle button; 0 =
    //  none) toggles it, MouseLookTempKey held turns it the other way while held, MouseLookPermKey toggles it too,
    //  CapsLockToggleMouseLook (1), MouseLookUseAltMode (1: off at the start, the keys turn it on),
    //  MouseLookWhileRightClick (1: the right button held keeps looking around)
    static int gfChange = -1, gfTemp = 0, gfPerm = 0, gfCaps = 1, gfAlt = 0, gfRight = 0;
    if (gfChange < 0) { std::string mi = ExeDirPath() + "MM6.ini";
        gfChange = GetPrivateProfileIntA("Settings", "MouseLookChangeKey", 4, mi.c_str()); gfTemp = GetPrivateProfileIntA("Settings", "MouseLookTempKey", 0, mi.c_str());
        gfPerm = GetPrivateProfileIntA("Settings", "MouseLookPermKey", 0, mi.c_str()); gfCaps = GetPrivateProfileIntA("Settings", "CapsLockToggleMouseLook", 1, mi.c_str());
        gfAlt = GetPrivateProfileIntA("Settings", "MouseLookUseAltMode", 0, mi.c_str()); gfRight = GetPrivateProfileIntA("Settings", "MouseLookWhileRightClick", 0, mi.c_str()); }
    LONG tg = mlToggles; if (tg != togSeen) { if (Win_AppActive() && gfChange == 4) active = !active ? true : false; togSeen = tg; }
    auto edge = [](int vk, bool& was) { bool now = vk > 0 && vk < 256 && (GetAsyncKeyState(vk) & 0x8000); bool e = now && !was; was = now; return e; };
    static bool chWas = false, pmWas = false;
    if (gfChange > 0 && gfChange != 4 && edge(gfChange, chWas) && Win_AppActive()) active = !active;
    if (gfPerm > 0 && edge(gfPerm, pmWas) && Win_AppActive()) active = !active;
    static LONG unSeen = 0; LONG un = mlUnlockToggles; if (un != unSeen) { unSeen = un; if (Win_AppActive()) { active = !active; Diag("Mouse look: P - cursor %s", active ? "locked (hidden, crosshair)" : "unlocked"); } }
    static bool capsWas = false; bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    static bool capsInit = false; if (!capsInit) { capsInit = true; capsWas = caps; }
    if (caps != capsWas) { capsWas = caps; if (Win_AppActive() && gfCaps) active = !active; }
    static bool first = true; if (first) { first = false; active = !gfAlt; }
    bool tempHeld = gfTemp > 0 && gfTemp < 256 && (GetAsyncKeyState(gfTemp) & 0x8000) && Win_AppActive();
    auto rdI = [](uint32_t a) { return IsBadReadPtr((void*)(uintptr_t)a, 4) ? INT32_MIN : *(volatile int32_t*)(uintptr_t)a; };
    int scr = rdI(0x4BCDD8), mm = rdI(0x5F811C), where = rdI(0x6107D4);
    CURSORINFO ci = {sizeof ci}; bool cursorShown = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING);
    (void)cursorShown;
    // (8.28: the controller too - the cursor kept on the middle for it, the right stick looks; the cursor hidden, a
    //  crosshair instead, unless unlocked with P / middle button / Caps Lock)
    bool use = (active != tempHeld) && (!mlRight || gfRight) && g_hwnd && Win_AppActive() && !Menu_IsOpen() && scr == 0 && mm == -1 && (where == 1 || where == 2);
    void Hud_Crosshair(bool on); Hud_Crosshair(use);
    if (use != mlHideNow) { mlHideNow = use; if (g_hwnd) PostMessageA(g_hwnd, WM_APP + 77, use ? 1 : 0, 0); }
    MM6DX9_MouseLookOn = use ? 1 : 0;   // (9.54: for the patch's NormalStrafe)
    if (!use) mlDirect = false;
    if (use != wasActive) { wasActive = use; Diag("Mouse look: %s", use ? "on (the mouse turns the view, a crosshair in the middle; P, the middle button or Caps Lock for a free cursor)" : "free cursor"); }
    if (!use) return;
    const uint32_t DIR = 0x908CA4, LOOK = 0x908CA8;
    // 9.41: GrayFace's mouse look sensitivity, rebuilt from his read-me: MM6.ini MouseSensitivityX / MouseSensitivityY
    //  (35 by default; Y = X when not set; a negative Y turns up / down round), MouseSensitivityDirectMul (raw input
    //  multiplier, 0 = 1 here - MM6 DX9 always reads the raw mouse). His formula ties it to Valorant's: degrees per mouse
    //  count = Valorant sensitivity x 0.07, Valorant sensitivity = MouseSensitivityX x DirectMul / 25.486222 - which is
    //  MouseSensitivityX x DirectMul / 64 of MM6's steps (2048 a turn) per count. MM6_DX9.ini MouseLookSpeed (100) on top.
    static float gfX = -1, gfY = 0;
    if (gfX < 0) {
        std::string mi = ExeDirPath() + "MM6.ini"; char b[32];
        GetPrivateProfileStringA("Settings", "MouseSensitivityX", "35", b, sizeof b, mi.c_str()); float sx = (float)atof(b); if (sx == 0) sx = 35;
        GetPrivateProfileStringA("Settings", "MouseSensitivityY", "", b, sizeof b, mi.c_str()); float sy = b[0] ? (float)atof(b) : sx;
        GetPrivateProfileStringA("Settings", "MouseSensitivityDirectMul", "0", b, sizeof b, mi.c_str()); float dm = (float)atof(b); if (dm <= 0) dm = 1;
        gfX = sx * dm / 64.0f; gfY = sy * dm / 64.0f;
        Diag("Mouse look: GrayFace's sensitivity - MouseSensitivityX %.1f, Y %.1f, DirectMul %.2f -> %.3f / %.3f of MM6's steps a mouse count (x MouseLookSpeed %d %%)", sx, sy, dm, gfX, gfY, speed);
    }
    {   // 9.74: the patch has GrayFace's mouse look (MM6DX9_GfLook) and reads the mouse itself on MM6's thread, both ways
        static int pl = -1; if (pl < 0) { HMODULE m = GetModuleHandleA("MM6DX9.dll"); pl = m && GetProcAddress(m, "MM6DX9_GfLook") ? 1 : (m ? 0 : -1); }
        if (pl == 1) { mlDirect = false; return; }
    }
    if (GfCursorMode()) { mlDirect = false; return; }   // (9.69: the patch reads the cursor on MM6's thread, GrayFace's way)
    float kx = gfX * speed / 100.0f, ky = gfY * speed / 100.0f * (invert ? -1.0f : 1.0f);
    mlKx = kx; mlKy = ky; mlMaxP = maxP; mlDirect = true;   // (9.60: from now on each raw mouse move goes in at once)
    if ((dx || dy) && !IsBadWritePtr((void*)(uintptr_t)DIR, 8) && Look_Add(-dx * kx, -dy * ky, maxP)) {
        g_mlStamp = GetTickCount();                                // (9.40: handed to the patch - MM6's thread puts it in)
    } else if ((dx || dy) && !IsBadWritePtr((void*)(uintptr_t)DIR, 8)) {
        static float ax = 0, ay = 0;
        float k = 0.32f * speed / 100.0f;
        ax += dx * k; ay += dy * k * (invert ? -1.0f : 1.0f);
        int ix = (int)ax, iy = (int)ay; ax -= ix; ay -= iy;
        volatile int32_t* d = (volatile int32_t*)(uintptr_t)DIR; volatile int32_t* lk = (volatile int32_t*)(uintptr_t)LOOK;
        if (ix) *d = ((*d - ix) % 2048 + 2048) % 2048;
        if (iy) *lk = std::max(-maxP, std::min(maxP, (int)*lk - iy));
        // 9.32: the view the mouse asked for, finer than MM6's whole steps (1/2048 of a turn) - the GPU world draws that
        g_mlYawF = (float)*d - ax; g_mlPitchF = std::max((float)-maxP, std::min((float)maxP, (float)*lk - ay)); g_mlStamp = GetTickCount();
    }
    // the cursor on the middle of MM6's 3D view (where the window shows it)
    int x1 = rdI(0x9DE398), y1 = rdI(0x9DE39C), x2 = rdI(0x9DE3A0), y2 = rdI(0x9DE3A4);
    if (!(x1 >= 0 && x2 > x1 + 50 && x2 < 640 && y1 >= 0 && y2 > y1 + 50 && y2 < 480)) { x1 = 8; y1 = 8; x2 = 468; y2 = 352; }
    RECT rr; if (!RenderRect(rr) || rr.right <= rr.left) return;
    POINT c = {rr.left + (LONG)((x1 + x2) * 0.5 * (rr.right - rr.left) / 640), rr.top + (LONG)((y1 + y2) * 0.5 * (rr.bottom - rr.top) / 480)};
    if (GePresent_NoGeFull()) { RECT cr; if (GetClientRect(g_hwnd, &cr)) c = {cr.right / 2, cr.bottom / 2}; }   // (7.75: the world over the whole window: its middle)
    ClientToScreen(g_hwnd, &c);
    POINT cur; GetCursorPos(&cur);
    if (abs(cur.x - c.x) > 1 || abs(cur.y - c.y) > 1) SetCursorPos(c.x, c.y);
}
static DWORD WINAPI CompanionThread(LPVOID) {
    companionTid = GetCurrentThreadId();
    PerfBoost();
    kbHook = SetWindowsHookExA(WH_KEYBOARD_LL, LLKeyboard, GetModuleHandleA(NULL), 0);
    StartMouseHook(); Sleep(20);
    Log("companion thread started, keyboard hook %s, mouse hook %s (on its own thread)", kbHook ? "ok" : "failed", msHook ? "ok" : "failed");
    MouseLook_Init();
    DWORD lastFind = 0;
    // 1 ms timer resolution so the stick is read every ~2 ms: camera turning from the stick then reaches the game
    // in small, even steps every frame instead of a lump every 16 ms (that was the jitter).
    typedef UINT (WINAPI *TBP)(UINT);
    if (HMODULE wm = LoadLibraryA("winmm.dll")) if (TBP tbp = (TBP)GetProcAddress(wm, "timeBeginPeriod")) tbp(1);
    for (;;) {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 2, QS_ALLINPUT);
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
        DWORD now = NowMs();
        if ((!g_hwnd || !IsWindow(g_hwnd) || now - lastFind > 1000) && now - lastFind > 200) {
            HWND best = 0; EnumWindows(FindProc, (LPARAM)&best);
            if (best && best != g_hwnd) { Log("game window %p", best); g_hwnd = best; }
            lastFind = now;
        }
        if (openPauseRequested) { openPauseRequested = false; if (!Menu_IsOpen()) Menu_OpenPause(); }
        if (openGameRequested) { openGameRequested = false; if (!Menu_IsOpen()) Menu_OpenGame(); }
        if (openGfxRequested) { openGfxRequested = false; if (!Menu_IsOpen()) Menu_OpenGraphics(); }
        // (5.62: no stand-in game menu any more - only the enhancer's; the last picture is held until it is drawn)
        ClickTrace();
        StretchHook();
        Snap_Tick();
        Crash_Tick();
        Hud_Tick();
        MouseLook_Tick();
        { static DWORD clAt = 0; if (now - clAt > 200) { clAt = now; OwnPatchClip_Tick(); } }   // (8.93)
        OwnKeys_Tick();                                                                  // (8.96)
        { static DWORD fvAt = 0; if (now - fvAt > 1000) { fvAt = now; FullViewMouse_Init(); } }
        Gfx_SkipNote();
        RegWorld_Note();
        LoadGame_Tick();
        SaveDel_Tick();
        CpRing_Tick();
        Numpad_Tick();
        while (keyQHead != keyQTail) { int vk = keyQueue[keyQHead]; keyQHead = (keyQHead + 1) % 64; if (Menu_IsOpen()) Menu_Key(vk); }
        Pad_Poll();
        DisplayTick();
        GePresent_Tick();
        Diag_Tick();
        Menu_Tick();
        Gfx_Pump();
        CheckPause();
        if (g_cfg.charNew) Menu_CharWatch();   // (7.99: MM6's character screen -> the redrawn one)
        WideChar_Update();
        OvUpdate();
    }
    return 0;
}

// RTX Remix: every window / full screen switch makes DxWrapper build its Direct3D 9 device again, and Remix stays on the
// first one (a frozen picture in the middle of the screen). So the game starts straight in the chosen mode - MM6 reads
// that from the registry ("startinwindow", the same view of the registry as MM6 itself) - and is not switched while it runs.
// (4.4: in both modes - the window / full screen choice is applied by starting in it, the game restarts to change it)
static void RemixStartMode() {
    if (g_cfg.compFull < 0) return;
    HKEY k;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\New World Computing\\Might and Magic\xae VI\\1.0", 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) { Log("RTX Remix: start mode not set (registry)"); return; }
    DWORD v = g_cfg.compFull == 0 ? 1 : 0;
    RegSetValueExA(k, "startinwindow", 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    RegCloseKey(k);
    Log("game starts in %s", v ? "a window" : "full screen");
}
// Settings that launch.exe sets up before MM6 opens changed: start the game again through launch.exe (it waits for this
// process to end) and end this one. Unsaved progress is lost - the menu says so before.
void Companion_RestartGame() {
    if (g_cfg.compFull < 0) { g_cfg.compFull = Companion_IsFullscreen() ? 1 : 0; Cfg_Save(); }
    std::string dir = ExeDir(), exe = dir + "launch.exe";
    bool viaLauncher = GetFileAttributesA(exe.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!viaLauncher) exe = dir + "MM6.exe";
    char cmd[1200];
    if (viaLauncher) snprintf(cmd, sizeof cmd, "\"%s\" --restart %lu", exe.c_str(), GetCurrentProcessId());
    else snprintf(cmd, sizeof cmd, "\"%s\"", exe.c_str());
    STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi = {};
    if (!CreateProcessA(exe.c_str(), cmd, NULL, NULL, FALSE, 0, NULL, dir.c_str(), &si, &pi)) {
        Log("restart: could not start %s (error %lu)", exe.c_str(), GetLastError());
        return;
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    Log("restart: %s started, this game ends", exe.c_str());
    ClipCursor(NULL);
    if (g_hwnd) ShowWindow(g_hwnd, SW_HIDE);
    TerminateProcess(GetCurrentProcess(), 0);
}
void Companion_Start() {
    Diag_Start();
    RemixStartMode();
    HANDLE t = CreateThread(NULL, 0, CompanionThread, NULL, 0, NULL);
    if (t) CloseHandle(t);
}

void Companion_Invalidate() { ovNeedsCompose = true; }

// ------------------------------------------------------------------ Graphics Enhancer bridge
// Shared with Scripts/General/MM6DX9Bridge.lua, which calls MM6DX9_Shared() through MMExtension's
// mem.dll and applies commands with the enhancer's public API (_G.MM6GraphicsEnhancer). Plain
// 32-bit integers only; the script writes the enhancer's real values back into state[].
struct GfxShared {
    int32_t magic, version, heartbeat, cmdSeq, cmdId, cmdValue, ackSeq, stateValid;   // offsets 0..28
    int32_t state[32];                                                              // 32..156
    int32_t status, bridgeVersion;                                                  // 160, 164
    char msg[256];                                                                  // 168
    int32_t screen, rrLeft, rrTop, rrRight, rrBottom;                               // 424..440 (script)
    int32_t targetCount, targetSeq;                                                 // 444, 448
    int32_t targets[128][4];                                                        // 452: x, y, w, h (640x480)
    int32_t keyBuf, keyW, keyH, keyPitch;                                           // 2500: MM6DX9_WorldKey's frame
    int32_t shotBuf, shotW, shotH, shotPitch;                                       // 2516: MM6DX9_WorldShot's frame
    int32_t hdW, hdH, hdPitch, hdCol, hdRef;                                        // 2532: MM6DX9_HDWorld's buffers
    int32_t movSmk, movBuf;                                                         // 2552: MM6DX9_MovieFrame's frame
    int32_t natAct, natSeq;                                                         // 2560: 4.48 MM6 game-menu action for the script
    int32_t charTab, charPlayer, charLen, charSeq, charWant;                        // 2568: 4.49 character screen data (charBuf)
    int32_t hudLen, hudSeq, hudWant;                                                // 2588: 4.50 HUD data (hudBuf)
    int32_t xOp, xP, xA, xB, xC, xSeq, xResSeq, xResCode;                           // 2600: 4.50 commands to the script
    int32_t xSizes[16];                                                           // 2632
    int32_t mmMouseX, mmMouseY, mmFrameW, mmFrameH;                                 // 2696: 4.58 MM6's mouse (640x480), the enhancer's frame size
    int32_t targetShift[128];                                                       // 2712: 4.64 x shift of a target onto the enhancer's HD HUD
    int32_t targetsVisual;                                                          // 3224: 4.67 targets are where things are drawn (Kodex), not MM6's mouse places
    int32_t padUI;                                                                  // 3228: 4.69 1 = the controller interface (prompts), 0 = keyboard & mouse
    int32_t charTabNow;                                                             // 3232: 4.74 Game.CurrentCharScreen (103 = Inventory)
    int32_t targetMode;                                                             // 3236: 4.75 a spell / item looks for its target
    int32_t geFrameAge;                                                             // 3240: 4.78 ms since an enhancer picture was shown
    int32_t wxCloud, wxRain, wxStorm;                                               // 3244: 4.93 the enhancer's weather, 0..1000 each
    int32_t wxMode, wxRoof, wxFlash, wxSeq;                                         // 3256: mode (5 snow, 6 snowstorm, 7 sand), under a roof, lightning, written count
    int32_t wxOwn;                                                                  // 3272: ddraw.dll draws the weather (the enhancer's snow is not drawn)
    int32_t lootX, lootY, lootW, lootH;                                             // 3276: 5.51 the Kodex chest window's Loot All as drawn (640x480; w 0 = none)
    int32_t escReq;                                                                 // 3292: 5.52 the script asks for an Escape key (counter)
    int32_t geMenuWill;                                                             // 3296: 5.59 the enhancer will draw its game menu (1)
    int32_t geMenuUp;                                                               // 3300: 5.60 the enhancer's game menu is on screen now (1)
    int32_t openReq;                                                                // 3304: 5.69 open MM6 DX9's menu: count * 16 + which
    int32_t setLen, setSeq, stepSeq, stepId, stepDir;                               // 3308: 5.71 settings list (setBuf) / a step from the game menu
    int32_t gmScroll, gmMaxScroll;                                                  // 3328: 5.91 the game menu's list: rows scrolled, the most
    int32_t skipHook, skipCalls;                                                    // 3336: 7.69 MM6's world draw skipped: hook state (script), calls
};
static volatile GfxShared g_sh = {0x4D364458 /* 'XD6M' */, 1, 0, 0, 0, 0, 0, 0, {}, 0, 0, {}, -1, 0, 0, 0, 0, 0, 0, {}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static_assert(offsetof(GfxShared, targets) == 452, "layout must match MM6DX9Bridge.lua");
static_assert(offsetof(GfxShared, keyBuf) == 2500, "layout must match MM6DX9Bridge.lua");
static_assert(offsetof(GfxShared, hdW) == 2532, "layout must match MM6DX9Bridge.lua");
static_assert(offsetof(GfxShared, movSmk) == 2552, "layout must match MM6DX9Bridge.lua");
static_assert(offsetof(GfxShared, natAct) == 2560, "layout must match MM6DX9Bridge.lua");
static_assert(offsetof(GfxShared, charTab) == 2568, "layout must match MM6DX9Bridge.lua");
static_assert(offsetof(GfxShared, skipHook) == 3336, "layout must match MM6DX9Bridge.lua");
bool Gfx_Alive();
static char charBuf[262144];
extern "C" void* WINAPI MM6DX9_CharBuf() { return charBuf; }
bool Gfx_CharData(std::string& out, int& seq, int& tab, int& player) {
    int s1 = g_sh.charSeq, n = g_sh.charLen;
    if (!Gfx_Alive() || s1 == 0 || n <= 0 || n >= (int)sizeof charBuf) return false;
    std::string t((const char*)charBuf, (size_t)n);
    if (g_sh.charSeq != s1) return false;                 // (written again meanwhile: next time)
    out.swap(t); seq = s1; tab = g_sh.charTab; player = g_sh.charPlayer;
    return true;
}
void Gfx_CharWant(int on) { g_sh.charWant = on; }
static_assert(offsetof(GfxShared, hudLen) == 2588 && offsetof(GfxShared, xOp) == 2600 && offsetof(GfxShared, xSizes) == 2632, "layout must match MM6DX9Bridge.lua");
// 8.07: houses, shops, conversations - MM6's buttons, words and portrait, written by the bridge script once a frame
// (MM6DX9_HouseBuf: [0] sequence, [4] length, [8] the lines)
static char houseBuf[32768 + 16];
extern "C" void* WINAPI MM6DX9_HouseBuf() { return houseBuf; }
bool Gfx_HouseData(std::string& out, int& seq) {
    volatile int32_t* h = (volatile int32_t*)houseBuf;
    int s1 = h[0], n = h[1];
    if (s1 == 0 || n <= 0 || n > 32768) return false;
    std::string t(houseBuf + 8, (size_t)n);
    if (h[0] != s1) return false;
    out.swap(t); seq = s1;
    return true;
}
static char hudBuf[16384];
static char setBuf[32768];
extern "C" void* WINAPI MM6DX9_SetBuf() { return setBuf; }
extern "C" void* WINAPI MM6DX9_HudBuf() { return hudBuf; }
bool Gfx_HudData(std::string& out, int& seq) {
    int s1 = g_sh.hudSeq, n = g_sh.hudLen;
    if (!Gfx_Alive() || s1 == 0 || n <= 0 || n >= (int)sizeof hudBuf) return false;
    std::string t((const char*)hudBuf, (size_t)n);
    if (g_sh.hudSeq != s1) return false;
    out.swap(t); seq = s1;
    return true;
}
void Gfx_HudWant(int on) { g_sh.hudWant = on; }
int Gfx_Command(int op, int player, int a, int b, int c, const int* sizes16) {
    if (sizes16) for (int i = 0; i < 16; i++) g_sh.xSizes[i] = sizes16[i];
    g_sh.xOp = op; g_sh.xP = player; g_sh.xA = a; g_sh.xB = b; g_sh.xC = c;
    int s = g_sh.xSeq % 1000000 + 1; g_sh.xSeq = s;
    return s;
}
bool Gfx_CommandResult(int seq, int& code) { if (g_sh.xResSeq != seq) return false; code = g_sh.xResCode; return true; }
static_assert(offsetof(GfxShared, mmMouseX) == 2696 && offsetof(GfxShared, targetShift) == 2712 && offsetof(GfxShared, targetsVisual) == 3224 && offsetof(GfxShared, padUI) == 3228 && offsetof(GfxShared, charTabNow) == 3232 && offsetof(GfxShared, targetMode) == 3236 && offsetof(GfxShared, geFrameAge) == 3240 && offsetof(GfxShared, wxCloud) == 3244 && offsetof(GfxShared, wxSeq) == 3268, "layout must match MM6DX9Bridge.lua");
// 4.93: the weather as the bridge script last wrote it
bool Gfx_Weather(float& cloud, float& rain, float& storm, int& mode, bool& roof, bool& flash) {
    if (!Gfx_Alive() || g_sh.wxSeq == 0) return false;
    cloud = g_sh.wxCloud / 1000.0f; rain = g_sh.wxRain / 1000.0f; storm = g_sh.wxStorm / 1000.0f;
    mode = g_sh.wxMode; roof = g_sh.wxRoof != 0; flash = g_sh.wxFlash != 0;
    return true;
}
// 4.58: where a click lands - the window position, the 4:3 box, what MM6 made of it (its 640x480 mouse) and
// what the enhancer's frame is: in the render log, so a mismatch between picture and click areas can be seen
// 4.60: "Stretch to screen" with the Graphics Enhancer's Full HD screens. GrayFace stretches its 640x480 picture - and
// takes the mouse - over the whole window; the enhancer draws its screens (character screen, houses, chests, menus) in
// the 4:3 middle of the window. On those screens every mouse message is moved before GrayFace sees it: a point in the
// 4:3 middle becomes the point of the whole window that GrayFace's stretched picture has there, so the click reaches
// what is drawn under the cursor. The game view (the enhancer moves its own HUD clicks there) is left as it is.
static WNDPROC stretchPrev = nullptr;
static bool LoadInset(RECT& d, RECT& b); static bool LgOnLoad(); static bool RenderRect(RECT& r); static int LgI4(uint32_t a);
bool GePresent_GfBox(RECT& r); bool GePresent_NoGeFull(); bool GePresent_NoGeBox(RECT& r);
// (8.93: the window's point straight to MM6's - the same mapping as the pointer's position (Hk_GCP): what is drawn under
//  the cursor on every screen, the redrawn ones included, not GrayFace's plain 4:3 box; rounded to the nearest point)
static POINT WindowToMm6(HWND h, POINT c) {
    RECT B; double mx, my;
    if (WantMM6(h, c, mx, my, B)) return POINT{(LONG)std::min(639.0, std::max(0.0, floor(mx))), (LONG)std::min(479.0, std::max(0.0, floor(my)))};
    return ClientToMm6(h, c);
}
static LRESULT PassOn(HWND h, UINT m, WPARAM w, LPARAM l, bool boxPoint = false) {   // (8.92: with MM6 DX9's own patch the mouse messages carry MM6's 640x480 points)
    if (OwnPatch() && m >= WM_MOUSEMOVE && m <= WM_MBUTTONDBLCLK && m != WM_MOUSEWHEEL) {
        POINT c = {(short)LOWORD(l), (short)HIWORD(l)}; POINT q = boxPoint ? ClientToMm6(h, c) : WindowToMm6(h, c); l = MAKELPARAM((WORD)q.x, (WORD)q.y);
    }
    return stretchPrev ? CallWindowProcA(stretchPrev, h, m, w, l) : DefWindowProcA(h, m, w, l);
}
static LRESULT CALLBACK StretchProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ACTIVATEAPP && l == MENU_PAUSE_TAG) {          // (8.79: the menu's pause - MM6's own window procedure only)
        WNDPROC own = (WNDPROC)GetClassLongPtrA(h, GCLP_WNDPROC);
        if (own && own != StretchProc) return CallWindowProcA(own, h, m, w, 0);
        return 0;
    }
    { void GePresent_WindowMessage(UINT m, WPARAM w); GePresent_WindowMessage(m, w); }   // (8.72: textures let go of before DxWrapper's device goes)
    if (m == WM_APP + 77) {                                  // (8.28: the cursor hidden / shown on MM6's own thread)
        static bool hidden = false;
        if (w && !hidden) { hidden = true; ShowCursor(FALSE); SetCursor(NULL); }
        else if (!w && hidden) { hidden = false; ShowCursor(TRUE); }
        return 0;
    }
    if (m == WM_SETCURSOR && mlHideNow && LOWORD(l) == HTCLIENT) { SetCursor(NULL); return TRUE; }
    if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT && g_cfg.softCursor && !Menu_IsOpen()) {   // (9.77: MM6's cursor, scaled, shown by Windows)
        HCURSOR Cursor_Scaled(HWND); HCURSOR c = Cursor_Scaled(h); if (c) { SetCursor(c); return TRUE; } }
    if (WideChar_Active() && m >= WM_MOUSEMOVE && m <= WM_MOUSEWHEEL) {   // 7.99: the redrawn character screen takes the mouse
        RECT cr; GetClientRect(h, &cr);
        if (m == WM_MOUSEWHEEL) WideChar_Mouse(m, 0, 0, (short)HIWORD(w), cr.bottom);
        else if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP || m == WM_RBUTTONDOWN) WideChar_Mouse(m, (short)LOWORD(l), (short)HIWORD(l), 0, cr.bottom);
        return 0;
    }
    if (Hud_Mouse(h, m, l)) return 0;                     // 4.87: MM6 DX9's HUD takes its clicks itself
    // 7.82: the game view over the whole window - a click outside MM6's own 3D view area would press one of MM6's old
    //  interface buttons (hidden under the world there): left out
    if (m >= WM_LBUTTONDOWN && m <= WM_MBUTTONDBLCLK && GePresent_NoGeFull() && LgI4(0x4BCDD8) == 0 && LgI4(0x5F811C) == -1) {
        RECT B;   // (7.87: where MM6's frame is shown - the regular world's box is not GrayFace's)
        if (GePresent_NoGeBox(B) && B.right > B.left && B.bottom > B.top) {
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            int mx = (int)((x - B.left) * 640LL / (B.right - B.left)), my = (int)((y - B.top) * 480LL / (B.bottom - B.top));
            int x1 = LgI4(0x9DE398), y1 = LgI4(0x9DE39C), x2 = LgI4(0x9DE3A0), y2 = LgI4(0x9DE3A4);
            if (!(x1 >= 0 && x2 > x1 + 50 && x2 < 640 && y1 >= 0 && y2 > y1 + 50 && y2 < 480)) { x1 = 8; y1 = 8; x2 = 468; y2 = 351; }
            if (mx < x1 || mx > x2 || my < y1 || my > y2) return 0;
        }
    }
    // 7.95: a redrawn screen (widemenu.cpp): MM6 takes its menus' mouse from the mouse messages, not from GetCursorPos -
    //  so every mouse message gets the point of GrayFace's box that is MM6's own button under the new one (or a spot
    //  with none), and the hover is followed here
    {
        bool WideMenu_Map(POINT c, double& mx, double& my); bool WideMenu_Click(POINT c, bool down); bool WideMenu_Wheel(int delta);
        if (m == WM_MOUSEWHEEL && WideMenu_Wheel((short)HIWORD(w))) return 0;   // (7.96: the Load / Save list scrolls)
        if (m == WM_MOUSEWHEEL && OwnKeys_Wheel((short)HIWORD(w))) return 0;    // (8.96: flying up / down)
        if (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP || m == WM_LBUTTONDBLCLK) {      // (7.96: its rows and arrows act here)
            POINT c = {(short)LOWORD(l), (short)HIWORD(l)};
            if (WideMenu_Click(c, m != WM_LBUTTONUP)) return 0;
        }
        if (m >= WM_MOUSEMOVE && m <= WM_MBUTTONDBLCLK && m != WM_MOUSEWHEEL) {
            POINT c = {(short)LOWORD(l), (short)HIWORD(l)}; double mx, my;
            if (WideMenu_Map(c, mx, my)) {
                RECT B, cr; GetClientRect(h, &cr);
                if (!GePresent_GfBox(B) || B.right <= B.left || B.bottom <= B.top) {   // (GrayFace keeps menus in the 4:3 middle)
                    int bw = std::min(cr.right, cr.bottom * 4 / 3), bh = bw * 3 / 4; B = RECT{(cr.right - bw) / 2, (cr.bottom - bh) / 2, (cr.right - bw) / 2 + bw, (cr.bottom - bh) / 2 + bh};
                }
                LONG qx = B.left + (LONG)((mx + 0.5) * (B.right - B.left) / 640.0), qy = B.top + (LONG)((my + 0.5) * (B.bottom - B.top) / 480.0);
                s2cOutX = qx; s2cOutY = qy; s2cOutAt = GetTickCount();
                l = MAKELPARAM((WORD)(short)qx, (WORD)(short)qy);
                static int said = 0; if (m == WM_LBUTTONDOWN && said < 20) { said++; Diag("Wide menus: click at %ld,%ld of the window -> MM6's %d,%d (its point %ld,%ld)", c.x, c.y, (int)mx, (int)my, qx, qy); }
                if (OwnPatch()) { LPARAM l2 = MAKELPARAM((WORD)std::min(639.0, std::max(0.0, floor(mx))), (WORD)std::min(479.0, std::max(0.0, floor(my))));   // (8.93: MM6's point as it is)
                                  return stretchPrev ? CallWindowProcA(stretchPrev, h, m, w, l2) : DefWindowProcA(h, m, w, l2); }
                return PassOn(h, m, w, l);
            }
        }
    }
    // 7.91: MM6's own screens shown at 4:3 in the middle of a wide window: a click beside them does nothing (it would
    //  land on the screen's edge buttons)
    if (m >= WM_LBUTTONDOWN && m <= WM_MBUTTONDBLCLK && !GePresent_NoGeFull()) {
        RECT D;
        if (GePresent_NoGeBox(D) && (D.left > 0 || D.top > 0)) {
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            if (x < D.left || x >= D.right || y < D.top || y >= D.bottom) return 0;
        }
    }
    // 6.71: the main menu's Load Game shown smaller in the enhancer's 16:9 picture: a point on it becomes the point of
    //  the 4:3 box GrayFace maps MM6's 640x480 to, so a click lands on the button drawn under the cursor
    if (m >= WM_MOUSEMOVE && m <= WM_MBUTTONDBLCLK && m != WM_MOUSEWHEEL) {
        RECT d, b;
        bool inset = LoadInset(d, b);
        if (m == WM_LBUTTONUP && LgOnLoad()) {                // 6.73: a click on the tick / cross: made sure of (LoadGame_Request)
            RECT v = d; if (!inset) RenderRect(v);
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            if (v.right > v.left && v.bottom > v.top) {
                int gx = (int)((x - v.left) * 640LL / (v.right - v.left)), gy = (int)((y - v.top) * 480LL / (v.bottom - v.top));
                int a = LoadGame_ButtonAt(gx, gy);
                static int clicks = 0;
                if (++clicks <= 40) Diag("Load Game: click at %d,%d of the window -> %d,%d of MM6's window%s", x, y, gx, gy, a == 164 ? " - the tick" : a == 166 ? " - the cross" : "");
                if (a == 164) LoadGame_Request(1, "mouse"); else if (a == 166) LoadGame_Request(2, "mouse");
            }
        }
        if (inset) {
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            int nx = b.left + (int)((x - d.left) * (long long)(b.right - b.left) / std::max(1L, d.right - d.left));
            int ny = b.top + (int)((y - d.top) * (long long)(b.bottom - b.top) / std::max(1L, d.bottom - d.top));
            nx = std::max(b.left, std::min(b.right - 1, (LONG)nx)); ny = std::max(b.top, std::min(b.bottom - 1, (LONG)ny));
            return PassOn(h, m, w, MAKELPARAM(nx, ny), true);
        }
    }
    if (g_cfg.stretch && m >= WM_MOUSEMOVE && m <= WM_MBUTTONDBLCLK && m != WM_MOUSEWHEEL) {
        int scr = Gfx_Screen();
        RECT c;
        if (scr > 0 && GePresent_FrameAge() < 400 && !GePresent_NoGe() && GetClientRect(h, &c) && c.right > 0 && c.bottom > 0) {
            int W = c.right, H = c.bottom, bw = std::min(W, H * 4 / 3), bh = bw * 3 / 4, bl = (W - bw) / 2, bt = (H - bh) / 2;
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            int nx = (int)((x - bl) * (long long)W / std::max(1, bw)), ny = (int)((y - bt) * (long long)H / std::max(1, bh));
            nx = std::max(0, std::min(W - 1, nx)); ny = std::max(0, std::min(H - 1, ny));
            l = MAKELPARAM(nx, ny);
        }
    }
    return PassOn(h, m, w, l);
}
static void StretchHook() {
    if (!g_hwnd || g_hwnd == stretchWnd || !IsWindow(g_hwnd)) return;
    WNDPROC prev = (WNDPROC)GetWindowLongPtrA(g_hwnd, GWLP_WNDPROC);
    if (!prev || prev == StretchProc) return;
    stretchPrev = prev; stretchWnd = g_hwnd;
    SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, (LONG_PTR)StretchProc);
    Log("stretch: mouse of the enhancer's 4:3 screens matched (window procedure wrapped)");
}
static bool RenderRect(RECT& r);
static int LgI4(uint32_t a);
static void MM6ControlAt(int x, int y, int& act, int& par);
static bool LgReadable(uint32_t a, size_t n);
static void ClickTrace() {
    static bool down = false; static DWORD pendAt = 0; static POINT pc; static RECT cr; static int n = 0;
    bool now = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (now && !down && g_hwnd && Win_AppActive() && !Menu_IsOpen()) {
        POINT p; GetCursorPos(&p); ScreenToClient(g_hwnd, &p); GetClientRect(g_hwnd, &cr);
        if (p.x >= 0 && p.y >= 0 && p.x < cr.right && p.y < cr.bottom) { pc = p; pendAt = NowMs(); }
    }
    down = now;
    if (pendAt && NowMs() - pendAt > 200) {
        pendAt = 0; n++;
        if (n <= 30 || n % 20 == 0) {
            RECT rb = {}; RenderRect(rb);
            int rw = rb.right - rb.left, rh = rb.bottom - rb.top;
            int ex = rw > 0 ? (int)((pc.x - rb.left) * 640LL / rw) : -1, ey = rh > 0 ? (int)((pc.y - rb.top) * 480LL / rh) : -1;
            // 6.87: MM6's own mouse (Game.Mouse 0x6A6110: X +0x10, Y +0x14) and screen read directly (the bridge's copy is
            //  0,0 in the main menu), and which of MM6's buttons is under it (action, parameter)
            int mx = LgI4(0x6A6120), my = LgI4(0x6A6124), ms = LgI4(0x4BCDD8), act = -1, par = 0;
            MM6ControlAt(mx, my, act, par);
            Diag("click %d: window %ld,%ld of %ldx%ld | the 4:3 box %d,%d-%d,%d -> %d,%d expected | MM6's mouse %d,%d (MM6 screen %d, button there: action %d param %d) | screen %d | enhancer frame %dx%d | aspect %d stretch %d",
                 n, pc.x, pc.y, cr.right, cr.bottom, (int)rb.left, (int)rb.top, (int)rb.right, (int)rb.bottom, ex, ey, mx, my, ms, act, par, g_sh.screen, g_diag.lastW, g_diag.lastH, g_cfg.aspect, g_cfg.stretch);
            // 7.80: in the game view, what MM6's picking buffer holds under its mouse (what MM6 will act on)
            if (ms == 0 && mx >= 0 && mx < 640 && my >= 0 && my < 480) {
                uint32_t rb2 = (uint32_t)LgI4(0x9B1090); int pitch = LgI4(0x971074);
                if (rb2 && pitch >= 640 && pitch < 4096 && LgReadable(rb2 + (uint32_t)(my * pitch + mx) * 4, 4)) {
                    uint32_t v = *(const volatile uint32_t*)(uintptr_t)(rb2 + (uint32_t)(my * pitch + mx) * 4);
                    Diag("click %d: under MM6's mouse in its picking buffer: 0x%08X (object %u - kind %u, number %u; depth %u)%s", n, v, v & 0xFFFF, v & 7, (v & 0xFFFF) >> 3, v >> 16, (v & 0xFFFF) == 0 ? " - nothing there" : "");
                    void GpuWorld_PickNote(char* out, size_t n2); char pn[400]; GpuWorld_PickNote(pn, sizeof pn);
                    Diag("click %d: %s; party at %d,%d,%d facing %d", n, pn, LgI4(0x908C98), LgI4(0x908C9C), LgI4(0x908CA0), LgI4(0x908CA4) * 360 / 2048);
                    // (8.22: MM6_DX9_pick1..6.bmp - a picture of the picking buffer on every click - no longer written)
                }
            }
        }
    }
}
static_assert(offsetof(GfxShared, gmScroll) == 3328 && offsetof(GfxShared, stepDir) == 3324 && offsetof(GfxShared, setLen) == 3308 && offsetof(GfxShared, openReq) == 3304 && offsetof(GfxShared, geMenuUp) == 3300 && offsetof(GfxShared, geMenuWill) == 3296 && offsetof(GfxShared, escReq) == 3292 && offsetof(GfxShared, lootX) == 3276, "layout must match MM6DX9Bridge.lua");
// 5.55: MM6's own game menu (Escape: its 640x480 picture with the old interface around it) showed in the Direct3D 9 /
// RTX Remix modes whenever the Graphics Enhancer did not draw its game menu over it. When MM6's menu is up and no
// enhancer picture has come for a moment, MM6 DX9's own game menu is opened over it instead (it covers the screen);
// its choices press MM6's buttons, and leaving it resumes the game (MM6's "Resume").
extern bool g_menuOverNative, g_menuNativeDone;
static void NativeMenuTick() {
    static DWORD since = 0; static bool suppress = false, wasOpen = false;
    bool open = Menu_IsOpen();
    bool geUp = g_sh.stateValid && g_sh.geMenuUp == 1;
    // (5.60: the enhancer's own menu came after all: ddraw.dll's steps aside, MM6's menu stays - the enhancer's is on it)
    if (open && g_menuOverNative && geUp) { g_menuNativeDone = true; Menu_Close(); open = false; }
    if (wasOpen && !open && g_menuOverNative) {
        g_menuOverNative = false;
        if (!g_menuNativeDone && Gfx_Screen() == 1) Gfx_NativeAction(123);
        g_menuNativeDone = false;
        suppress = true;                                   // (until MM6's menu is gone)
    }
    wasOpen = open;
    int sc = Gfx_Screen();
    bool title = *(volatile int32_t*)0x5F811C != -1;
    if (!g_companion || g_cfg.dx9Output == 0 || sc != 1 || title) { since = 0; if (sc != 1) suppress = false; return; }
    // 5.60: as soon as MM6's menu is up and the enhancer's is not on screen (0.15 s - its first frame comes within
    // that when it draws at all): 5.59 waited for the enhancer's picture to stop coming, the menu seemed not to open
    if (open || suppress || geUp || !Win_AppActive()) { since = 0; return; }   // (5.61: not while the game is in the background)
    DWORD now = NowMs();
    if (!since) { since = now; return; }
    if (now - since < 150) return;
    since = 0;
    g_menuOverNative = true; g_menuNativeDone = false;
    Menu_OpenGame();
    Log("game menu: the enhancer's menu is not on screen (will %d) - MM6 DX9's game menu opened over MM6's", (int)g_sh.geMenuWill);
}
int Gfx_TargetMode() { return Gfx_Alive() ? g_sh.targetMode : 0; }
int Gfx_CharTab() { return Gfx_Alive() ? g_sh.charTabNow : 0; }
int Gfx_Screen() { return Gfx_Alive() ? g_sh.screen : -1; }
void Gfx_NativeAction(int a) { g_sh.natAct = a; g_sh.natSeq = g_sh.natSeq + 1; }


// Why the Graphics tab isn't connected, in plain words (empty when it is).
std::string Gfx_Diagnosis() {
    if (g_sh.stateValid) return "";
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* sl = strrchr(p, '\\'); if (sl) sl[1] = 0;
    std::string dir = p;
    if (GetFileAttributesA((dir + "Scripts\\General\\MM6DX9Bridge.lua").c_str()) == INVALID_FILE_ATTRIBUTES)
        return "The bridge script is missing: run launch.exe (allow the admin prompt) to install Scripts\\General\\MM6DX9Bridge.lua.";
    if (!GetModuleHandleA("lua51.dll"))
        return "MMExtension isn't running, so the Graphics Enhancer isn't either. Check MMExtension is installed (ExeMods\\MMExtension.dll).";
    if (g_sh.status == 3) { char m[300]; snprintf(m, sizeof m, "The Graphics Enhancer failed to load: %.250s", (const char*)g_sh.msg); return m; }
    if (g_sh.status == 1) return "MMExtension is running, but the MM6 Graphics Enhancer hasn't loaded.";
    if (g_sh.heartbeat == 0)
        return "MMExtension's scripts aren't running yet. Load or start a game; if a Lua error appeared at start, apply the MMExtension fix.";
    return "Connecting to the Graphics Enhancer...";
}
extern "C" void* WINAPI MM6DX9_Shared() { return (void*)&g_sh; }
// no arguments (any calling convention works): the frame is in the shared block (keyBuf ...)
// 1 = the enhancer's HD world drawn on the card; 2 = not, but the GPU world is what is shown (its CPU effects are not
// needed); 0 = the enhancer as before
static volatile LONG hdCalls = 0, hdDone = 0;
int GpuWorld_RestorePick(); LONG GpuWorld_PickRestored();
int RegWorld_RestorePick(); void RegWorld_Note();
// 8.01: MM6's own drawing of its character screen (0x4173D0) is not done while MM6 DX9's character screen is that
//  screen (MM6DX9Bridge.lua asks here every frame): MM6 keeps the screen's state (the game stays paused, the hero, the
//  page), MM6 DX9 draws it and takes its mouse
bool Menu_CharSuppressed();
extern "C" int WINAPI MM6DX9_CharReplaced() { return g_cfg.charNew && !Menu_CharSuppressed() ? 1 : 0; }
extern "C" int WINAPI MM6DX9_RestorePick() { return GpuWorld_RestorePick() | RegWorld_RestorePick(); }   // 7.85 (MM6DX9Bridge.lua)
extern "C" int WINAPI MM6DX9_HDWorld() {
    InterlockedIncrement(&hdCalls);
    if (GpuWorld_HDWorld(g_sh.hdW, g_sh.hdH, g_sh.hdPitch, (uint32_t)g_sh.hdCol, (uint32_t)g_sh.hdRef)) { InterlockedIncrement(&hdDone); return 1; }
    return GpuWorld_Enabled() ? 2 : 0;
}
// 7.69: MM6's own drawing of the 3D view skipped without the enhancer (MM6DX9Bridge.lua 7.66) - is it? (render log, 10 s)
void Gfx_SkipNote() {
    static DWORD at = 0; DWORD now = GetTickCount();
    if (now - at < 10000) return;
    at = now;
    int h = g_sh.skipHook;
    if (h == 0 && hdCalls == 0) return;
    static const char* hs[] = {"not set up by the script (old script?)", "in place", "not in place - MM6's routine starts differently (another mod changed it)", "off ([Display] SkipMM6World=0, or the enhancer installed)", "not in place - no RTX / GPU world"};
    static LONG lastRest = 0; LONG rest = GpuWorld_PickRestored();
    Diag("MM6's own 3D drawing (outdoors and indoors): hook %s; MM6 asked to draw %d times, %ld times ddraw.dll did MM6's picking instead (%ld asked of ddraw.dll); MM6 DX9's picking put back after MM6's own %ld times",
         hs[h >= 0 && h <= 4 ? h : 0], (int)g_sh.skipCalls, (long)hdDone, (long)hdCalls, (long)(rest - lastRest));
    lastRest = rest;
    g_sh.skipCalls = 0; InterlockedExchange(&hdCalls, 0); InterlockedExchange(&hdDone, 0);
}
// 4.46: one decoded frame of MM6's full-screen movie (RTX mode): 1 = shown, 0 = MM6 should draw it
extern "C" int WINAPI MM6DX9_MovieFrame() { return GePresent_MovieFrame((uint32_t)g_sh.movSmk, (uint32_t)g_sh.movBuf); }
extern "C" int WINAPI MM6DX9_WorldUnkey() { GpuWorld_Unkey(); return 1; }
extern "C" int WINAPI MM6DX9_WorldShot() { GpuWorld_PasteShot(g_sh.shotBuf, g_sh.shotW, g_sh.shotH, g_sh.shotPitch); return 1; }
extern "C" int WINAPI MM6DX9_WorldKey() { GpuWorld_KeyFromShared(g_sh.keyBuf, g_sh.keyW, g_sh.keyH, g_sh.keyPitch); return GpuWorld_Enabled() ? 1 : 0; }

static bool pend[32]; static int pendVal[32];
static int inflightId = -1, inflightVal = 0;

bool Gfx_Ready() { return g_sh.stateValid != 0; }
// 7.74: the bridge script running (its heartbeat moving), with or without the Graphics Enhancer: the game's own data it
//  sends (screen, HUD, characters, weather) does not need the enhancer - before, all of it waited for the enhancer's
//  settings (stateValid), so without the enhancer the own HUD said "bridge not ready" and the weather never came
bool Gfx_Alive() {
    if (g_sh.stateValid) return true;
    static int32_t lastHb = 0; static DWORD at = 0;
    int32_t hb = g_sh.heartbeat; DWORD now = GetTickCount();
    if (hb != 0 && hb != lastHb) { lastHb = hb; at = now; }
    return at != 0 && now - at < 3000;
}
void Gfx_Set(int id, int v) { if (id >= 0 && id < 32) { pend[id] = true; pendVal[id] = v; } }
int Gfx_Get(int id) {
    if (id < 0 || id >= 32) return -1;
    if (pend[id]) return pendVal[id];
    if (inflightId == id) return inflightVal;
    return g_sh.stateValid ? g_sh.state[id] : -1;
}
bool Gfx_Busy() {
    if (inflightId >= 0) return true;
    for (int i = 0; i < 32; i++) if (pend[i]) return true;
    return false;
}
void Gfx_Pump() {
    if (g_sh.ackSeq != g_sh.cmdSeq) return;          // the script hasn't taken the last one yet
    if (inflightId >= 0) { inflightId = -1; Companion_Invalidate(); Menu_Refresh(); }
    // the preset goes first: it changes many values at once
    int id = -1;
    if (pend[0]) id = 0; else for (int i = 1; i < 32; i++) if (pend[i]) { id = i; break; }
    if (id < 0) return;
    g_sh.cmdId = id; g_sh.cmdValue = pendVal[id];
    MemoryBarrier();
    g_sh.cmdSeq = g_sh.cmdSeq + 1;
    inflightId = id; inflightVal = pendVal[id]; pend[id] = false;
}



// ------------------------------------------------------------------ cursor snapping
// Targets come from the bridge script (see MM6DX9Bridge.lua). Game coordinates map to the game
// window through GrayFace's render rect - the same mapping the game uses to read the mouse.
static DWORD lastTargetSeq = 0, targetsFreshAt = 0;
static bool TargetsFresh() {
    DWORD now = NowMs();
    if ((DWORD)g_sh.targetSeq != lastTargetSeq) { lastTargetSeq = g_sh.targetSeq; targetsFreshAt = now; }
    return targetsFreshAt && now - targetsFreshAt < 600;     // (4.54: also with no targets - the D-pad then steps)
}
int Snap_Screen() { return TargetsFresh() ? g_sh.screen : -1; }     // -1: no snapping data

static bool RenderRect(RECT& r) {
    // 4.59: GrayFace's RenderRect is MM6's 3D view inside the 640x480 picture (8,8 - 468,352 in the 4.58 log), not where
    // that picture lies in the window: the D-pad put the cursor into the top left corner. The picture is the 4:3 part
    // in the middle of the window - 4.60: with "Stretch to screen" in the game view the whole window (GrayFace's
    // stretched picture; on the enhancer's screens the clicks are moved into the 4:3 part, see StretchProc)
    RECT c; if (!g_hwnd || !GetClientRect(g_hwnd, &c)) return false;
    if (GePresent_NoGeBox(r)) return r.right > r.left;   // 7.60: without the enhancer - where MM6 DX9 shows MM6's frame
    if (g_cfg.stretch && (Gfx_Screen() == 0 || GePresent_FrameAge() >= 400)) { r = c; return c.right > 0 && c.bottom > 0; }   // (4.61: GrayFace's own screens fill it too)
    int w = c.right, h = c.bottom, fw = std::min(w, h * 4 / 3), fh = fw * 3 / 4;
    r = RECT{(w - fw) / 2, (h - fh) / 2, (w - fw) / 2 + fw, (h - fh) / 2 + fh};
    // 6.71: the main menu's Load Game: where it is shown (see LoadInset) - the controller's cursor and its jumps
    RECT d, b; if (LoadInset(d, b)) r = d;
    return fw > 0;
}
// 6.71 / 6.72: the main menu's Load Game: the Graphics Enhancer shows MM6's 640x480 window smaller, framed in the middle
// of its picture, while the mouse was taken for the whole 4:3 box - clicks and the controller's cursor missed the tick
// and the cross. d: where it is shown, b: the 4:3 box. 6.72: d is measured on the enhancer's frames themselves (the
// scale and place where they match MM6's own picture), so it fits any resolution, window size and shape; until it is
// measured, 3/4 of the box in a wide window (6.71). [Display] LoadScreenScale = 100 turns it off.
// 6.73: the main menu's Load Game - its tick and cross. From MM6.exe's own dialog code (0x42FB21): the tick's button
// action 164 only shows it pressed in, loading is action 82 (which, when the chosen saved game is good -
// 0x610444[chosen] - sets MainMenuCode 0x5F811C to 9: load it) and closing the window action 113 (as Esc). A press is
// put into MM6's action queue (0x4D5F48 count, 0x4D5F4C its entries); if MM6 has not acted on it a moment later, the
// same is done directly: MainMenuCode 9 for loading, Esc for back. Every step goes to the render log.
static bool LgReadable(uint32_t a, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void*)(uintptr_t)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (uintptr_t)mi.BaseAddress + mi.RegionSize >= a + n;
}
static int LgI4(uint32_t a) { return LgReadable(a, 4) ? *(volatile int32_t*)(uintptr_t)a : 0; }
static void MM6ControlAt(int x, int y, int& act, int& par) {     // 6.87: the topmost of MM6's dialog buttons at a 640x480 place
    act = -1; par = 0;
    for (int i = -1; i < 7; i++) {
        uint32_t d = i < 0 ? (uint32_t)LgI4(0x4D50CC) : 0x4D48F8 + i * 0x54;
        if (!d || !LgReadable(d, 0x54)) continue;
        uint32_t ptr = (uint32_t)LgI4(d + 0x4C); int n = 0;
        while (ptr && n++ < 200 && LgReadable(ptr, 0x34)) {
            const volatile int32_t* c = (const volatile int32_t*)(uintptr_t)ptr;
            if (c[2] > 0 && c[3] > 0 && x >= c[0] && x < c[0] + c[2] && y >= c[1] && y < c[1] + c[3]) { act = c[8]; par = c[9]; return; }
            ptr = (uint32_t)LgI4(ptr + 0x30);
        }
        if (i < 0 && act >= 0) return;
    }
}
int LoadGame_ButtonAt(int x, int y) {
    for (int i = -1; i < 7; i++) {
        uint32_t d = i < 0 ? (uint32_t)LgI4(0x4D50CC) : 0x4D48F8 + i * 0x54;
        if (!d || !LgReadable(d, 0x54)) continue;
        uint32_t ptr = (uint32_t)LgI4(d + 0x4C); int n = 0;
        while (ptr && n++ < 64 && LgReadable(ptr, 0x34)) {
            const volatile int32_t* c = (const volatile int32_t*)(uintptr_t)ptr;
            if (c[2] > 0 && c[3] > 0 && (c[8] == 164 || c[8] == 166) && x >= c[0] - 4 && x < c[0] + c[2] + 4 && y >= c[1] - 4 && y < c[1] + c[3] + 4) return c[8];
            ptr = (uint32_t)LgI4(ptr + 0x30);
        }
    }
    return -1;
}
static bool LgQueue(int action, int param = 0) {
    const uint32_t CNT = 0x4D5F48, ITEMS = 0x4D5F4C;
    if (!LgReadable(CNT, 4 + 40 * 12)) return false;
    int n = *(volatile int32_t*)(uintptr_t)CNT;
    if (n < 0 || n >= 40) return false;
    volatile int32_t* it = (volatile int32_t*)(uintptr_t)(ITEMS + n * 12);
    it[0] = action; it[1] = param; it[2] = 0;
    *(volatile int32_t*)(uintptr_t)CNT = n + 1;
    return true;
}
static int lgWant = 0; static DWORD lgAt = 0; static int lgCode0 = 0;
// 7.96: for the redrawn screens (widemenu.cpp) - MM6's action queue, its live buttons, a spot with no button
bool Mm6Queue(int action, int param) { return LgQueue(action, param); }
bool Mm6ButtonByAction(int action, int param, RECT& r) {
    for (int i = -1; i < 7; i++) {
        uint32_t d = i < 0 ? (uint32_t)LgI4(0x4D50CC) : 0x4D48F8 + i * 0x54;
        if (!d || !LgReadable(d, 0x54)) continue;
        uint32_t ptr = (uint32_t)LgI4(d + 0x4C); int n = 0;
        while (ptr && n++ < 200 && LgReadable(ptr, 0x34)) {
            const volatile int32_t* c = (const volatile int32_t*)(uintptr_t)ptr;
            if (c[2] > 0 && c[3] > 0 && c[8] == action && (param < 0 || c[9] == param)) { r = RECT{c[0], c[1], c[0] + c[2], c[1] + c[3]}; return true; }
            ptr = (uint32_t)LgI4(ptr + 0x30);
        }
    }
    return false;
}
int Mm6CountButtons(int action) {
    int k = 0;
    uint32_t d = (uint32_t)LgI4(0x4D50CC);
    if (!d || !LgReadable(d, 0x54)) return 0;
    uint32_t ptr = (uint32_t)LgI4(d + 0x4C); int n = 0;
    while (ptr && n++ < 200 && LgReadable(ptr, 0x34)) { if (*(const volatile int32_t*)(uintptr_t)(ptr + 32) == action) k++; ptr = (uint32_t)LgI4(ptr + 0x30); }
    return k;
}
// 7.97: MM6's buttons of the game view's right-hand panel (the books, the round buttons: spells, rest...) with their
//  own hint text - for MM6 DX9's HUD, which shows them as plates of its own and puts their action in MM6's queue
int Mm6PanelButtons(std::vector<Mm6PanelBtn>& out) {
    out.clear();
    for (int i = -1; i < 7; i++) {
        uint32_t d = i < 0 ? (uint32_t)LgI4(0x4D50CC) : 0x4D48F8 + i * 0x54;
        if (!d || !LgReadable(d, 0x54)) continue;
        uint32_t ptr = (uint32_t)LgI4(d + 0x4C); int n = 0;
        while (ptr && n++ < 200 && LgReadable(ptr, 0xB8)) {
            const volatile int32_t* c = (const volatile int32_t*)(uintptr_t)ptr;
            int shape = c[6], cx = shape == 2 ? c[0] : c[0] + c[2] / 2, cy = shape == 2 ? c[1] : c[1] + c[3] / 2;
            char hint[104] = {}; memcpy(hint, (const void*)(uintptr_t)(ptr + 0x51), 103);
            for (char& ch : hint) if (ch && (unsigned char)ch < 32) ch = ' ';
            if (cx >= 470 && cx < 640 && cy >= 175 && cy < 480 && hint[0] && c[8] > 0) {
                bool dup = false; for (auto& b : out) if (b.hint == hint) dup = true;
                if (!dup && out.size() < 12) out.push_back({hint, c[8], c[9], cx, cy});
            }
            ptr = (uint32_t)LgI4(ptr + 0x30);
        }
    }
    std::sort(out.begin(), out.end(), [](const Mm6PanelBtn& a, const Mm6PanelBtn& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    return (int)out.size();
}
// 8.05: the buttons of MM6's current dialog in its right-hand panel (houses, shops, conversations): their rectangles
//  in MM6's 640x480 screen, top to bottom
int Mm6RightButtons(std::vector<RECT>& out) {
    out.clear();
    // 8.07: the buttons of every open dialog but the adventure screen (houses keep theirs in the NPC dialog 0x4D50C0,
    // not in 0x4D50CC)
    // (8.08: 0x4D46BC holds the count less one; the house's own dialogs 0x4D50C0 / 0x4D50C4 first)
    std::vector<uint32_t> dl;
    for (uint32_t a : {0x4D50C0u, 0x4D50C4u}) { uint32_t p = (uint32_t)LgI4(a); if (p >= 0x4D48F8 && p < 0x4D48F8 + 20 * 0x54) dl.push_back(p); }
    int cnt = LgI4(0x4D46BC) + 1;
    if (cnt > 0 && cnt <= 20) for (int k = 1; k < cnt; k++) { int idx = LgI4(0x4CB5F8 + k * 4) - 1; if (idx >= 1 && idx < 20) dl.push_back(0x4D48F8 + idx * 0x54); }
    std::sort(dl.begin(), dl.end()); dl.erase(std::unique(dl.begin(), dl.end()), dl.end());
    for (uint32_t d : dl) {
    if (!LgReadable(d, 0x54)) continue;
    uint32_t ptr = (uint32_t)LgI4(d + 0x4C); int n = 0;
    while (ptr && n++ < 200 && LgReadable(ptr, 0x34)) {
        const volatile int32_t* c = (const volatile int32_t*)(uintptr_t)ptr;
        RECT r = c[6] == 2 ? RECT{c[0] - c[2], c[1] - c[2], c[0] + c[2], c[1] + c[2]} : RECT{c[0], c[1], c[0] + c[2], c[1] + c[3]};
        int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        if (c[2] > 0 && cx >= 468 && cx < 640 && cy >= 0 && cy < 352 && r.right - r.left < 200 && r.bottom - r.top < 200) {
            r.left = std::max<LONG>(0, r.left); r.top = std::max<LONG>(0, r.top); r.right = std::min<LONG>(640, r.right); r.bottom = std::min<LONG>(352, r.bottom);
            bool dup = false; for (auto& o : out) if (o.left == r.left && o.top == r.top && o.right == r.right && o.bottom == r.bottom) dup = true;
            if (!dup && out.size() < 24) out.push_back(r);
        }
        ptr = (uint32_t)LgI4(ptr + 0x30);
    }
    }
    std::sort(out.begin(), out.end(), [](const RECT& a, const RECT& b) { return a.top != b.top ? a.top < b.top : a.left < b.left; });
    return (int)out.size();
}
bool Mm6FreeSpot(int& x, int& y) {
    static const int cand[][2] = {{320, 4}, {4, 4}, {635, 4}, {320, 476}, {4, 476}, {635, 476}, {320, 240}};
    for (auto& c : cand) { int a, p; MM6ControlAt(c[0], c[1], a, p); if (a < 0) { x = c[0]; y = c[1]; return true; } }
    x = 320; y = 4; return false;
}

static bool LgOnLoad() { return LgI4(0x4BCDD8) == 12 && LgI4(0x5F811C) != -1; }
void LoadGame_Request(int what, const char* who) {
    if (!LgOnLoad()) return;
    int sel = LgI4(0x6A5F6C), good = (sel >= 0 && sel < 40) ? LgI4(0x610444 + sel * 4) : 0;
    lgCode0 = LgI4(0x5F811C);
    bool q = what == 1 ? (LgQueue(164), LgQueue(82)) : LgQueue(113);
    Diag("Load Game (%s): %s - chosen %d (good %d), queue %s, MainMenuCode %d", who, what == 1 ? "load" : "back", sel, good, q ? "taken" : "full", lgCode0);
    lgWant = what; lgAt = NowMs();
}
static void LoadGame_Tick() {
    if (!lgWant) return;
    if (NowMs() - lgAt < 350) return;
    int what = lgWant; lgWant = 0;
    if (!LgOnLoad()) { Diag("Load Game: MM6 acted on it (screen %d, MainMenuCode %d)", LgI4(0x4BCDD8), LgI4(0x5F811C)); return; }
    int code = LgI4(0x5F811C);
    if (what == 1) {
        int sel = LgI4(0x6A5F6C), good = (sel >= 0 && sel < 40) ? LgI4(0x610444 + sel * 4) : 0;
        if (code == 9) { Diag("Load Game: loading (MainMenuCode 9)"); return; }
        if (good && LgReadable(0x5F811C, 4)) { *(volatile int32_t*)0x5F811C = 9; Diag("Load Game: MM6 did not act on the tick - loading set directly (MainMenuCode 9, saved game %d)", sel); }
        else Diag("Load Game: the chosen saved game %d is not one MM6 can load (its flag at 0x610444 is 0) - nothing done", sel);
    } else {
        Pad_TapKey(BC_RAWKEY | VK_ESCAPE);
        Diag("Load Game: MM6 did not act on the cross - Esc sent");
    }
}
// 8.97: quick load - MM6's Load Game is opened (game menu, Load); once it is up the row of the quick save's file is
//  chosen (0x6A5F6C) and MM6's own load action 82 is put into its queue.
static int qlSlot = -1; static uint64_t qlAt = 0; static bool qlDone = false;
static void QuickLoad_Want(int slot) { qlSlot = slot; qlAt = NowMs(); qlDone = false; }
static void QuickLoad_Tick() {
    if (qlSlot < 0) return;
    if (NowMs() - qlAt > 6000) { Diag("MM6 DX9 Patch: quick load - MM6's Load Game did not come up"); qlSlot = -1; return; }
    if (LgI4(0x4BCDD8) != 12 || qlDone) { if (qlDone && LgI4(0x4BCDD8) != 12) qlSlot = -1; return; }
    int n = LgI4(0x5FB9B4); if (n <= 0 || n > 1000) return;
    char want[32]; snprintf(want, sizeof want, "save%03d.mm6", qlSlot);
    for (int i = 0; i < n; i++) {
        if (!LgReadable(0x5F883C + i * 280, 280)) break;
        const char* f = (const char*)(uintptr_t)(0x5F883C + i * 280); size_t l = strnlen(f, 279), w = strlen(want);
        if (l < w || _stricmp(f + l - w, want)) continue;
        if (!LgI4(0x610444 + i * 4)) { Diag("MM6 DX9 Patch: quick load - MM6 says %s can't be loaded", want); qlSlot = -1; return; }
        *(volatile int32_t*)0x6A5F6C = i;
        if (i < LgI4(0x6A5F68) || i >= LgI4(0x6A5F68) + 10) *(volatile int32_t*)0x6A5F68 = i;
        bool q = LgQueue(82);
        Diag("MM6 DX9 Patch: quick load - %s is row %d, load %s", want, i, q ? "asked" : "queue full");
        qlDone = q; if (!q) qlAt = NowMs() - 5000; return;
    }
    if (NowMs() - qlAt > 3000) { Diag("MM6 DX9 Patch: quick load - %s not in MM6's list", want); qlSlot = -1; }
}
// 6.77: deleting saved games on the main menu's Load Game. MM6 has no way to do it; X on the controller, the Delete
//  key or the "Delete save" button under the window asks first (a small window: Delete - A / Enter, Keep - B / Esc),
//  then the chosen saved game goes to the Recycle Bin (it can be brought back from there) and MM6's own list in
//  memory is closed up (names 0x5F883C, 280 each; headers 0x5FB9B8, 100 each; good flags 0x610444; count 0x5FB9B4;
//  top / chosen 0x6A5F68 / 0x6A5F6C), then the row is chosen again (action 165) so the picture and details follow.
static HWND sdBtn = 0, sdAsk = 0; static int sdSel = -1; static char sdName[64] = "", sdFile[300] = "";
static bool sdHot = false;
static bool sdInline = false;   // (8.34: asked inside the redrawn Load Game screen - no window of its own)
bool WideMenu_LoadUp();
static bool LoadInset(RECT& d, RECT& b);
static std::string SdPath(const char* f) {
    if (!f[0]) return "";
    if (strchr(f, ':') || f[0] == '\\') return f;
    std::string a = ExeDirPath() + f;
    if (GetFileAttributesA(a.c_str()) != INVALID_FILE_ATTRIBUTES) return a;
    std::string b = ExeDirPath() + "Saves\\" + f;
    if (GetFileAttributesA(b.c_str()) != INVALID_FILE_ATTRIBUTES) return b;
    return a;
}
static bool SdArea(RECT& v) {           // where MM6's Load Game window is in the game window (client coordinates)
    RECT d, b;
    if (LoadInset(d, b)) { v = d; return true; }
    return RenderRect(v);
}
static void SdPaintBox(HDC dc, RECT r, const char* t, bool hot, COLORREF edge) {
    HBRUSH br = CreateSolidBrush(hot ? RGB(120, 40, 34) : RGB(64, 26, 22)); FillRect(dc, &r, br); DeleteObject(br);
    HBRUSH eb = CreateSolidBrush(edge); FrameRect(dc, &r, eb); InflateRect(&r, -1, -1); FrameRect(dc, &r, eb); DeleteObject(eb);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(246, 230, 196));
    DrawTextA(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}
static HFONT SdFont(int h, bool bold) {
    return CreateFontA(-h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Georgia");
}
static void SaveDel_Close(const char* why) {
    if (sdAsk) { DestroyWindow(sdAsk); sdAsk = 0; }
    sdInline = false;
    if (why) Diag("Delete save: %s", why);
}
static RECT SdAskBtn(int i) { RECT c; GetClientRect(sdAsk, &c); int w = (c.right - 60) / 2; return RECT{20 + i * (w + 20), c.bottom - 58, 20 + i * (w + 20) + w, c.bottom - 18}; }
static void SaveDel_Do() {
    int n = LgI4(0x5FB9B4), sel = sdSel;
    SaveDel_Close(nullptr);
    if (!LgOnLoad() || sel < 0 || sel >= n || n <= 0 || n > 1000) { Diag("Delete save: nothing done (chosen %d of %d)", sel, n); return; }
    const char* f = (const char*)(uintptr_t)(0x5F883C + sel * 280);
    if (!LgReadable(0x5F883C + sel * 280, 280) || strncmp(f, sdFile, 279)) { Diag("Delete save: the list changed meanwhile - nothing done"); return; }
    std::string path = SdPath(sdFile);
    bool gone = false;
    if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::string from = path; from.push_back('\0');              // (double zero end)
        SHFILEOPSTRUCTA op = {}; op.hwnd = NULL; op.wFunc = FO_DELETE; op.pFrom = from.c_str();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        int r = SHFileOperationA(&op);
        gone = r == 0 && !op.fAnyOperationsAborted && GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES;
        if (!gone && DeleteFileA(path.c_str())) gone = true;        // (no Recycle Bin on that drive)
        Diag("Delete save: %s \"%s\" -> %s", path.c_str(), sdName, gone ? "to the Recycle Bin" : "could not be deleted");
    } else Diag("Delete save: file %s not found", path.c_str());
    if (!gone) { MessageBeep(MB_ICONHAND); return; }
    // close up MM6's list
    if (!LgReadable(0x5F883C, 280 * n) || !LgReadable(0x5FB9B8, 100 * n) || !LgReadable(0x610444, 4 * n)) return;
    for (int i = sel; i < n - 1; i++) {
        memmove((void*)(uintptr_t)(0x5F883C + i * 280), (void*)(uintptr_t)(0x5F883C + (i + 1) * 280), 280);
        memmove((void*)(uintptr_t)(0x5FB9B8 + i * 100), (void*)(uintptr_t)(0x5FB9B8 + (i + 1) * 100), 100);
        *(volatile int32_t*)(uintptr_t)(0x610444 + i * 4) = *(volatile int32_t*)(uintptr_t)(0x610444 + (i + 1) * 4);
    }
    memset((void*)(uintptr_t)(0x5F883C + (n - 1) * 280), 0, 280);
    memset((void*)(uintptr_t)(0x5FB9B8 + (n - 1) * 100), 0, 100);
    *(volatile int32_t*)(uintptr_t)(0x610444 + (n - 1) * 4) = 0;
    n--; *(volatile int32_t*)0x5FB9B4 = n;
    int top = LgI4(0x6A5F68);
    int ns = std::max(0, std::min(sel, n - 1));
    if (top > ns) top = ns;
    if (top > std::max(0, n - 1)) top = std::max(0, n - 1);
    if (top < 0) top = 0;
    *(volatile int32_t*)0x6A5F68 = top; *(volatile int32_t*)0x6A5F6C = ns; *(volatile int32_t*)0x5F8118 = -1;
    if (n > 0) LgQueue(165, ns - top);
    Diag("Delete save: list now %d, chosen %d (top %d)", n, ns, top);
}
static LRESULT CALLBACK SdProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE;
    case WM_MOUSEMOVE:
        if (h == sdBtn && !sdHot) { sdHot = true; InvalidateRect(h, NULL, FALSE); TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); }
        return 0;
    case WM_MOUSELEAVE: if (h == sdBtn) { sdHot = false; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_LBUTTONUP: {
        if (h == sdBtn) { SaveDel_Open("mouse"); return 0; }
        POINT p = {(short)LOWORD(l), (short)HIWORD(l)};
        RECT a = SdAskBtn(0), k = SdAskBtn(1);
        if (PtInRect(&a, p)) SaveDel_Do(); else if (PtInRect(&k, p)) SaveDel_Close("kept");
        return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT c; GetClientRect(h, &c);
        HBRUSH bg = CreateSolidBrush(RGB(24, 18, 14)); FillRect(dc, &c, bg); DeleteObject(bg);
        if (h == sdBtn) {
            HFONT f = SdFont(c.bottom * 45 / 100, true); HGDIOBJ o = SelectObject(dc, f);
            SdPaintBox(dc, c, Pad_InUse() ? "Delete save  (X)" : "Delete save  (Del)", sdHot, RGB(201, 160, 72));
            SelectObject(dc, o); DeleteObject(f);
        } else {
            HBRUSH eb = CreateSolidBrush(RGB(201, 160, 72)); FrameRect(dc, &c, eb); RECT i = c; InflateRect(&i, -3, -3); FrameRect(dc, &i, eb); DeleteObject(eb);
            HFONT f1 = SdFont(24, true), f2 = SdFont(19, false), f3 = SdFont(18, true);
            SetBkMode(dc, TRANSPARENT);
            HGDIOBJ o = SelectObject(dc, f1); SetTextColor(dc, RGB(246, 230, 196));
            RECT t = {16, 16, c.right - 16, 50}; DrawTextA(dc, "Delete this saved game?", -1, &t, DT_CENTER | DT_SINGLELINE);
            SelectObject(dc, f2); SetTextColor(dc, RGB(230, 200, 140));
            char line[120]; snprintf(line, sizeof line, "\"%s\"", sdName[0] ? sdName : sdFile);
            t = RECT{16, 54, c.right - 16, 80}; DrawTextA(dc, line, -1, &t, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SetTextColor(dc, RGB(170, 150, 120));
            t = RECT{16, 82, c.right - 16, 104}; DrawTextA(dc, "It goes to the Recycle Bin.", -1, &t, DT_CENTER | DT_SINGLELINE);
            SelectObject(dc, f3);
            bool pad = Pad_InUse();
            SdPaintBox(dc, SdAskBtn(0), pad ? "Delete  (A)" : "Delete  (Enter)", true, RGB(220, 110, 90));
            SdPaintBox(dc, SdAskBtn(1), pad ? "Keep  (B)" : "Keep  (Esc)", false, RGB(201, 160, 72));
            SelectObject(dc, o); DeleteObject(f1); DeleteObject(f2); DeleteObject(f3);
        }
        EndPaint(h, &ps); return 0; }
    }
    return DefWindowProcA(h, m, w, l);
}
static HWND SdMake(int x, int y, int w, int hh, BYTE alpha) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc = {}; wc.lpfnWndProc = SdProc; wc.hInstance = GetModuleHandleA(NULL);
        wc.lpszClassName = "MM6DX9SaveDel"; wc.hCursor = LoadCursor(NULL, IDC_HAND);
        RegisterClassA(&wc); reg = true;
    }
    HWND h = CreateWindowExA(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, "MM6DX9SaveDel", "", WS_POPUP,
                             x, y, w, hh, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (h) { SetLayeredWindowAttributes(h, 0, alpha, LWA_ALPHA); ShowWindow(h, SW_SHOWNOACTIVATE); }
    return h;
}
bool SaveDel_Active() { return sdAsk != 0 || sdInline; }
// 8.34: for the redrawn Load Game screen: the question being asked (the saved game's name) and its two answers
bool SaveDel_Asking(std::string& name) { if (!sdInline) return false; name = sdName[0] ? sdName : sdFile; return true; }
void SaveDel_Answer(bool del) { if (!sdInline) return; if (del) SaveDel_Do(); else SaveDel_Close("kept"); }
void SaveDel_Open(const char* who) {
    if (sdAsk || !LgOnLoad() || Menu_IsOpen()) return;
    int n = LgI4(0x5FB9B4), sel = LgI4(0x6A5F6C);
    if (n <= 0 || sel < 0 || sel >= n || !LgReadable(0x5F883C + sel * 280, 280) || !LgReadable(0x5FB9B8 + sel * 100, 100)) {
        Diag("Delete save (%s): no saved game chosen (%d of %d)", who, sel, n); MessageBeep(MB_ICONHAND); return;
    }
    sdSel = sel;
    memcpy(sdFile, (const void*)(uintptr_t)(0x5F883C + sel * 280), 279); sdFile[279] = 0;
    memcpy(sdName, (const void*)(uintptr_t)(0x5FB9B8 + sel * 100), 20); sdName[20] = 0;
    if (WideMenu_LoadUp()) { sdInline = true; Diag("Delete save (%s): asking about %d \"%s\" (%s) on the redrawn screen", who, sel, sdName, sdFile); return; }
    RECT v; if (!SdArea(v)) GetClientRect(g_hwnd, &v);
    POINT p = {(v.left + v.right) / 2, (v.top + v.bottom) / 2}; ClientToScreen(g_hwnd, &p);
    int w = 440, hh = 180;
    sdAsk = SdMake(p.x - w / 2, p.y - hh / 2, w, hh, 242);
    Diag("Delete save (%s): asking about %d \"%s\" (%s)", who, sel, sdName, sdFile);
}
// keys while asking: Enter / A delete, Esc / B keep. true: taken
bool SaveDel_Key(int vk) {
    if (!sdAsk) {
        if (vk == VK_DELETE && LgOnLoad() && Win_AppActive() && !Menu_IsOpen()) { SaveDel_Open("Delete key"); return true; }
        return false;
    }
    if (vk == VK_RETURN || vk == VK_SPACE) SaveDel_Do();
    else if (vk == VK_ESCAPE || vk == VK_BACK) SaveDel_Close("kept");
    return true;
}
static void SaveDel_Tick() {
    bool on = LgOnLoad() && g_hwnd && IsWindow(g_hwnd) && !IsIconic(g_hwnd) && !Menu_IsOpen() && Win_AppActive();
    if (!on) { if (SaveDel_Active()) SaveDel_Close("Load Game closed"); if (sdBtn) { DestroyWindow(sdBtn); sdBtn = 0; } return; }
    if (WideMenu_LoadUp()) { if (sdBtn) { DestroyWindow(sdBtn); sdBtn = 0; } if (sdAsk) { SaveDel_Close(nullptr); } return; }   // (8.34: the redrawn screen has its own Delete button)
    if (LgI4(0x5FB9B4) <= 0) { if (sdBtn) { DestroyWindow(sdBtn); sdBtn = 0; } return; }
    RECT v; if (!SdArea(v)) return;
    RECT c; GetClientRect(g_hwnd, &c);
    int hgt = std::max(26, (int)(v.bottom - v.top) / 18), w = hgt * 7;
    POINT p = {(v.left + v.right) / 2 - w / 2, v.bottom + hgt / 3};
    if (p.y + hgt > c.bottom - 2) p.y = v.bottom - hgt - 4;           // (no room under it: inside its bottom edge)
    ClientToScreen(g_hwnd, &p);
    static RECT last = {};
    (void)last; if (sdBtn) { DestroyWindow(sdBtn); sdBtn = 0; }   // (9.43: no extra "Delete save" window under the screen - only the marble Delete button (and the Del key))
    return;
    static bool lastPad = false; bool pad = Pad_InUse();
    if (pad != lastPad) { lastPad = pad; InvalidateRect(sdBtn, NULL, FALSE); if (sdAsk) InvalidateRect(sdAsk, NULL, FALSE); }
}
// 8.14: in houses and conversations (screens 13, 4 - redrawn, MM6's portraits not shown) MM6's hero ring is not drawn
//  at all: its drawing (0x4353F0) is skipped by turning its "no hero chosen" jump (0x435445: je +0x7E) into an
//  unconditional one while such a screen is up. 8.12 set its size to 0, which MM6's sprite drawer ignored.
void HouseRing_Apply() {
    const uint32_t J = 0x435445;
    static int ok = -1;
    if (ok < 0) { ok = LgReadable(J, 2) && (*(volatile uint8_t*)J == 0x74 || *(volatile uint8_t*)J == 0xEB) && *(volatile uint8_t*)(J + 1) == 0x7E ? 1 : 0; Diag("Hero ring in houses: MM6's code at 0x435445 %s", ok ? "as expected - skipped in houses" : "not as expected - left alone"); }
    if (ok != 1) return;
    int sc = LgI4(0x4BCDD8);
    // (8.22: everywhere - MM6's size for it is ignored, the ring came out huge over the party on every screen of
    //  MM6's own, the spell book's too; MM6 DX9's own screens and HUD show the chosen hero themselves)
    uint8_t want = 0xEB; (void)sc;
    if (*(volatile uint8_t*)J != want) {
        DWORD old; if (VirtualProtect((void*)(uintptr_t)J, 1, PAGE_EXECUTE_READWRITE, &old)) { *(volatile uint8_t*)J = want; VirtualProtect((void*)(uintptr_t)J, 1, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)(uintptr_t)J, 1); }
    }
}
// 6.88: Create Party's selection ring. MM6 draws it (0x451037: sprite group "aframe1", the gold ring around the chosen
//  character's portrait - 0x6A5F50 0..3 -> x 45 / 204 / 362 / 521, foot at y 119) with its sprite drawer at scale 1.0
//  (0x451026: mov [esp+0x58], 0x10000). With a larger picture of the ring (HD sprites) or MM6's doubling of
//  half-resolution sprites (0x6107E0) it came out 2 - 4 times too big, off to the side of the portrait and cut off. While Create Party is up, that 1.0 is set to original size / loaded size (69 pixels wide originally),
//  so the ring wraps the portrait again; anything else is left alone.
static void CpRing_Tick() {
    HouseRing_Apply();
    static DWORD last = 0; DWORD now = NowMs(); if (now - last < 150) return; last = now;
    const uint32_t IMM = 0x45102A;
    static bool checked = false, ok = false;
    if (!checked) {
        checked = true;
        const uint8_t want[8] = {0xC7, 0x44, 0x24, 0x58, 0x00, 0x00, 0x01, 0x00};
        ok = LgReadable(IMM - 4, 8) && !memcmp((const void*)(uintptr_t)(IMM - 4), want, 8);
        Diag("Create Party ring: MM6's code at 0x451026 %s", ok ? "as expected - its size will be matched" : "not as expected - left alone");
    }
    int32_t want = 0x10000;
    bool GePresent_CpRingOwn();
    if (LgI4(0x4BCDD8) == 21 && LgI4(0x5F811C) != -1 && GePresent_CpRingOwn()) want = 0;   // (6.90: MM6 DX9 draws the ring itself - MM6's is off: size 0 draws nothing)
    else if (LgI4(0x4BCDD8) == 21 && LgI4(0x5F811C) != -1) {
        int group = LgI4(0x4D59B4), nFrames = LgI4(0x55DD88); uint32_t frames = (uint32_t)LgI4(0x55DD88 + 0xC);
        if (group > 0 && group < nFrames && frames && LgReadable(frames + group * 56, 56)) {
            int si = *(const volatile int16_t*)(uintptr_t)(frames + group * 56 + 0x18);
            uint32_t spr = 0x61AC4C + (uint32_t)si * 40;
            if (si >= 0 && si < 8000 && LgReadable(spr, 40)) {
                int w = *(const volatile int16_t*)(uintptr_t)(spr + 0x10);
                // (MM6 doubles a sprite marked as half resolution (+0x16) when 0x6107E0 is set - the size it ends up at)
                bool dbl = LgReadable(0x6107E0, 1) && *(const volatile uint8_t*)0x6107E0 && *(const volatile int16_t*)(uintptr_t)(spr + 0x16);
                int ew = dbl ? w * 2 : w;
                if (ew > 90 && ew < 4000) want = (int32_t)(0x10000LL * 69 / ew);
                static int saidW = -1; if (ew != saidW) { saidW = ew; Diag("Create Party ring: its picture is %d pixels wide%s (69 originally) - drawn at %.2f", w, dbl ? ", doubled by MM6" : "", want / 65536.0); }
            }
        }
    }
    if (ok && *(volatile int32_t*)(uintptr_t)IMM != want) {
        DWORD old; if (VirtualProtect((void*)(uintptr_t)IMM, 4, PAGE_EXECUTE_READWRITE, &old)) {
            *(volatile int32_t*)(uintptr_t)IMM = want; VirtualProtect((void*)(uintptr_t)IMM, 4, old, &old);
            FlushInstructionCache(GetCurrentProcess(), (void*)(uintptr_t)IMM, 4);
        }
    }
    // 7.76: the same ring in the game view - MM6 draws it round the chosen hero's portrait (0x4353F0: "aframe1", x 50 /
    //  163 / 276 / 388, foot at y 467) at size 1.0 (0x435439: mov [esp+0x18], 0x10000). With the larger HD ring
    //  picture it came out several times too big: a huge gold ring over the bottom left of the screen. Its size is
    //  set so it is the original 69 pixels wide again.
    {
        const uint32_t IMM2 = 0x43543D;
        static int ok2 = -1;
        if (ok2 < 0) {
            const uint8_t want2[8] = {0xC7, 0x44, 0x24, 0x18, 0x00, 0x00, 0x01, 0x00};
            ok2 = LgReadable(IMM2 - 4, 8) && !memcmp((const void*)(uintptr_t)(IMM2 - 4), want2, 8) ? 1 : 0;
            Diag("Hero ring in the game view: MM6's code at 0x435439 %s", ok2 ? "as expected - its size will be matched" : "not as expected - left alone");
        }
        if (ok2 == 1) {
            int32_t w2 = 0x10000;
            int group = LgI4(0x4D59B4), nFrames = LgI4(0x55DD88); uint32_t frames = (uint32_t)LgI4(0x55DD88 + 0xC);
            if (group > 0 && group < nFrames && frames && LgReadable(frames + group * 56, 56)) {
                int si = *(const volatile int16_t*)(uintptr_t)(frames + group * 56 + 0x18);
                uint32_t spr = 0x61AC4C + (uint32_t)si * 40;
                if (si >= 0 && si < 8000 && LgReadable(spr, 40)) {
                    int w = *(const volatile int16_t*)(uintptr_t)(spr + 0x10);
                    bool dbl = LgReadable(0x6107E0, 1) && *(const volatile uint8_t*)0x6107E0 && *(const volatile int16_t*)(uintptr_t)(spr + 0x16);
                    int ew = dbl ? w * 2 : w;
                    if (ew > 90 && ew < 4000) w2 = (int32_t)(0x10000LL * 69 / ew);
                    static int said2 = -1; if (ew != said2) { said2 = ew; Diag("Hero ring in the game view: its picture is %d pixels wide%s (69 originally) - drawn at %.2f", w, dbl ? ", doubled by MM6" : "", w2 / 65536.0); }
                }
            }
            if (*(volatile int32_t*)(uintptr_t)IMM2 != w2) {
                DWORD old; if (VirtualProtect((void*)(uintptr_t)IMM2, 4, PAGE_EXECUTE_READWRITE, &old)) {
                    *(volatile int32_t*)(uintptr_t)IMM2 = w2; VirtualProtect((void*)(uintptr_t)IMM2, 4, old, &old);
                    FlushInstructionCache(GetCurrentProcess(), (void*)(uintptr_t)IMM2, 4);
                }
            }
        }
    }
}
// 6.92: a number pad for MM6's number entry (the bank's deposit / withdraw, any amount MM6 asks for). MM6's text entry
//  (0x5F6E00: buffer +0x70, length byte +0x171, limit +0x6C, mode +0x174 - 2 = numbers only, set by 0x44C8A0) has no
//  way in without a keyboard. While MM6 waits for a number, a pad of 0 - 9, a delete key and Enter is shown under the
//  middle of the screen: clicked with the mouse, or on the controller the D-pad / left stick moves over it, A presses
//  the key, X deletes, Y is Enter (B cancels as before). The digits go straight into MM6's entry.
static HWND npWnd = 0; static int npSel = 10; static int npHot = -1; static DWORD npFlash = 0; static int npFlashKey = -1;
static const char* const npLab[12] = {"7", "8", "9", "4", "5", "6", "1", "2", "3", "Del", "0", "Enter"};
static bool NpEntryOn() {
    if (!LgReadable(0x5F6E00, 0x180)) return false;
    return *(volatile int32_t*)0x5F6F74 == 2 && LgI4(0x5F811C) == -1;
}
static void NpPress(int k) {
    if (!NpEntryOn() || k < 0 || k > 11) return;
    npFlash = NowMs(); npFlashKey = k; if (npWnd) InvalidateRect(npWnd, NULL, FALSE);
    volatile uint8_t* len = (volatile uint8_t*)0x5F6F71; volatile char* buf = (volatile char*)0x5F6E70;
    int lim = LgI4(0x5F6E6C); if (lim <= 0 || lim > 255) lim = 10;
    if (k == 11) { Pad_TapKey(BC_RAWKEY | VK_RETURN); Diag("Number pad: Enter (\"%.*s\")", (int)*len, (const char*)buf); return; }
    if (k == 9) { if (*len > 0) { (*len)--; buf[*len] = 0; } return; }
    char ch = npLab[k][0];
    if (*len < lim && *len < 250) { buf[*len] = ch; (*len)++; buf[*len] = 0; }
}
static RECT NpKey(int k, const RECT& c) {
    int cols = 3, gap = 6, top = 46, kw = (c.right - gap * (cols + 1)) / cols, kh = (c.bottom - top - gap * 5) / 4;
    int col = k % 3, row = k / 3;
    return RECT{gap + col * (kw + gap), top + gap + row * (kh + gap), gap + col * (kw + gap) + kw, top + gap + row * (kh + gap) + kh};
}
static LRESULT CALLBACK NpProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE;
    case WM_MOUSEMOVE: { RECT c; GetClientRect(h, &c); POINT p = {(short)LOWORD(l), (short)HIWORD(l)}; int hot = -1;
        for (int k = 0; k < 12; k++) { RECT r = NpKey(k, c); if (PtInRect(&r, p)) hot = k; }
        if (hot != npHot) { npHot = hot; InvalidateRect(h, NULL, FALSE); TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); } return 0; }
    case WM_MOUSELEAVE: npHot = -1; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_LBUTTONDOWN: { RECT c; GetClientRect(h, &c); POINT p = {(short)LOWORD(l), (short)HIWORD(l)};
        for (int k = 0; k < 12; k++) { RECT r = NpKey(k, c); if (PtInRect(&r, p)) { npSel = k; NpPress(k); } } return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT c; GetClientRect(h, &c);
        HBRUSH bg = CreateSolidBrush(RGB(24, 18, 14)); FillRect(dc, &c, bg); DeleteObject(bg);
        HBRUSH eb = CreateSolidBrush(RGB(201, 160, 72)); FrameRect(dc, &c, eb); RECT i2 = c; InflateRect(&i2, -2, -2); FrameRect(dc, &i2, eb); DeleteObject(eb);
        SetBkMode(dc, TRANSPARENT);
        // the amount typed so far
        char amt[300] = ""; int n = LgReadable(0x5F6E70, 257) ? *(volatile uint8_t*)0x5F6F71 : 0; if (n > 250) n = 250;
        for (int q = 0; q < n; q++) amt[q] = ((volatile char*)0x5F6E70)[q]; amt[n] = 0;
        HFONT f1 = SdFont(24, true), f2 = SdFont(22, true), f3 = SdFont(16, true);
        HGDIOBJ o = SelectObject(dc, f1); SetTextColor(dc, RGB(246, 230, 196));
        RECT tr = {10, 8, c.right - 10, 42};
        HBRUSH fb = CreateSolidBrush(RGB(10, 8, 6)); FillRect(dc, &tr, fb); DeleteObject(fb);
        RECT tt = tr; tt.right -= 8; DrawTextA(dc, n ? amt : "0", -1, &tt, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        bool pad = Pad_InUse();
        for (int k = 0; k < 12; k++) {
            RECT r = NpKey(k, c);
            bool sel = pad ? (k == npSel) : (k == npHot);
            bool flash = k == npFlashKey && NowMs() - npFlash < 150;
            HBRUSH kb = CreateSolidBrush(flash ? RGB(150, 110, 40) : sel ? RGB(110, 40, 32) : k == 11 ? RGB(40, 70, 40) : RGB(64, 26, 22));
            FillRect(dc, &r, kb); DeleteObject(kb);
            HBRUSH rb = CreateSolidBrush(sel ? RGB(255, 220, 120) : RGB(201, 160, 72)); FrameRect(dc, &r, rb); DeleteObject(rb);
            SelectObject(dc, k >= 9 && k != 10 ? f3 : f2); SetTextColor(dc, RGB(246, 230, 196));
            const char* t = npLab[k]; char tmp[24];
            if (pad && k == 9) { snprintf(tmp, sizeof tmp, "Del (X)"); t = tmp; }
            if (pad && k == 11) { snprintf(tmp, sizeof tmp, "Enter (Y)"); t = tmp; }
            DrawTextA(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        SelectObject(dc, o); DeleteObject(f1); DeleteObject(f2); DeleteObject(f3);
        EndPaint(h, &ps); return 0; }
    }
    return DefWindowProcA(h, m, w, l);
}
bool Numpad_Active() { return npWnd != 0; }
// the controller on the pad: 0 up, 1 down, 2 left, 3 right, 4 press (A), 5 delete (X), 6 Enter (Y)
void Numpad_Pad(int what) {
    if (!npWnd) return;
    int r = npSel / 3, c = npSel % 3;
    if (what == 0) r = (r + 3) % 4; else if (what == 1) r = (r + 1) % 4; else if (what == 2) c = (c + 2) % 3; else if (what == 3) c = (c + 1) % 3;
    if (what <= 3) { npSel = r * 3 + c; InvalidateRect(npWnd, NULL, FALSE); return; }
    if (what == 4) NpPress(npSel); else if (what == 5) NpPress(9); else if (what == 6) NpPress(11);
}
static void Numpad_Tick() {
    bool on = NpEntryOn() && g_hwnd && IsWindow(g_hwnd) && !IsIconic(g_hwnd) && !Menu_IsOpen() && Win_AppActive();
    if (!on) { if (npWnd) { DestroyWindow(npWnd); npWnd = 0; } return; }
    RECT c; if (!GetClientRect(g_hwnd, &c)) return;
    int h = c.bottom, w = c.right, kh = std::max(34, h / 16), pw = kh * 3 * 2 + 24, ph = 46 + kh * 4 + 30;
    POINT p = {w / 2 - pw / 2, h - ph - h / 5}; ClientToScreen(g_hwnd, &p);
    static RECT last = {};
    if (!npWnd) {
        static bool reg = false;
        if (!reg) { WNDCLASSA wc = {}; wc.lpfnWndProc = NpProc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "MM6DX9NumPad"; wc.hCursor = LoadCursor(NULL, IDC_HAND); RegisterClassA(&wc); reg = true; }
        npWnd = CreateWindowExA(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, "MM6DX9NumPad", "", WS_POPUP, p.x, p.y, pw, ph, NULL, NULL, GetModuleHandleA(NULL), NULL);
        if (npWnd) { SetLayeredWindowAttributes(npWnd, 0, 240, LWA_ALPHA); ShowWindow(npWnd, SW_SHOWNOACTIVATE); last = RECT{p.x, p.y, pw, ph}; npSel = 10; Diag("Number pad: shown (MM6 asks for a number)"); }
        return;
    }
    if (last.left != p.x || last.top != p.y || last.right != pw || last.bottom != ph) { SetWindowPos(npWnd, HWND_TOPMOST, p.x, p.y, pw, ph, SWP_NOACTIVATE); last = RECT{p.x, p.y, pw, ph}; }
    static int lastLen = -1; int len = *(volatile uint8_t*)0x5F6F71;
    static bool lastFlash = false; bool fl = NowMs() - npFlash < 150;
    if (len != lastLen || fl != lastFlash) { lastLen = len; lastFlash = fl; InvalidateRect(npWnd, NULL, FALSE); }
}
bool GePresent_LoadRect(RECT& r); bool GePresent_CreatePartyFill();
static bool LoadInset(RECT& d, RECT& b) {
    // 6.91: the main menu's Load Game (12) and Create Party (21): d where the picture of MM6's 640x480 is shown, b where
    //  the mouse is taken for it. The render log of 6.88 settled the second: with "stretch to screen" GrayFace takes the
    //  mouse over the WHOLE window (MM6's x = window x / 4 on a 2560-wide window, y as the 4:3 box) while the enhancer
    //  shows these screens in the 4:3 middle - every click landed further out than drawn, nothing on the left half of
    //  Create Party could be hit. The mouse is moved from d to b (StretchProc) so it lands where it is drawn.
    if (!g_hwnd || IsBadReadPtr((const void*)0x4BCDD8, 4) || IsBadReadPtr((const void*)0x5F811C, 4)) return false;
    int scr = *(volatile int32_t*)0x4BCDD8;
    if (*(volatile int32_t*)0x5F811C == -1 || (scr != 12 && scr != 21)) return false;
    if (GePresent_FrameAge() >= 400) return false;
    if (GePresent_NoGe()) return false;                 // (7.80: no enhancer - MM6 DX9 moves the mouse itself, Hk_S2C)
    RECT c; if (!GetClientRect(g_hwnd, &c) || c.right < 64 || c.bottom < 48) return false;
    int w = c.right, h = c.bottom, fw = std::min(w, h * 4 / 3), fh = fw * 3 / 4;
    RECT box = {(w - fw) / 2, (h - fh) / 2, (w - fw) / 2 + fw, (h - fh) / 2 + fh};
    b = g_cfg.stretch ? c : box;
    auto same = [](const RECT& x, const RECT& y) { return abs(x.left - y.left) <= 2 && abs(x.top - y.top) <= 2 && abs(x.right - y.right) <= 2 && abs(x.bottom - y.bottom) <= 2; };
    if (scr == 21) {
        d = GePresent_CreatePartyFill() ? c : box;                       // (6.86's mode 2: shown over the whole window)
        return !same(d, b);
    }
    static int pct = -1; if (pct < 0) pct = std::max(50, std::min(100, (int)GetPrivateProfileIntA("Display", "LoadScreenScale", 75, (ExeDirPath() + "MM6_DX9.ini").c_str())));
    if (GePresent_LoadRect(d)) {
        if (d.right - d.left <= 64 || d.bottom - d.top <= 48) return false;
        return !same(d, b);
    }
    if (pct >= 100 || w * 9 <= h * 15) { d = box; return !same(d, b); }
    int iw = fw * pct / 100, ih = fh * pct / 100;
    d = RECT{(w - iw) / 2, (h - ih) / 2, (w - iw) / 2 + iw, (h - ih) / 2 + ih};
    return true;
}
static bool CursorGame(float& gx, float& gy) {
    RECT rr; POINT p;
    if (!g_hwnd || !RenderRect(rr) || !GetCursorPos(&p) || !ScreenToClient(g_hwnd, &p)) return false;
    gx = (p.x - rr.left) * 640.0f / (rr.right - rr.left);
    gy = (p.y - rr.top) * 480.0f / (rr.bottom - rr.top);
    return true;
}
bool Companion_CursorGame(int& gx, int& gy) { float x, y; if (!CursorGame(x, y)) return false; gx = (int)x; gy = (int)y; return true; }   // 6.68
static bool Box43(RECT& r) {
    RECT c; if (!g_hwnd || !GetClientRect(g_hwnd, &c)) return false;
    int w = c.right, h = c.bottom, fw = std::min(w, h * 4 / 3), fh = fw * 3 / 4;
    r = RECT{(w - fw) / 2, (h - fh) / 2, (w - fw) / 2 + fw, (h - fh) / 2 + fh};
    return fw > 0;
}
static void MoveCursorGame(float gx, float gy, bool box = false) {
    RECT rr; if (!(box ? Box43(rr) : RenderRect(rr))) return;
    POINT p = {rr.left + (LONG)(gx * (rr.right - rr.left) / 640.0f), rr.top + (LONG)(gy * (rr.bottom - rr.top) / 480.0f)};
    ClientToScreen(g_hwnd, &p);
    SetCursorPos(p.x, p.y);
}
// 4.64: where the cursor really lands. The Graphics Enhancer moves the mouse on its own HUD (the party, minimap and
// buttons in the side bars and corners of the Full HD view) and on its 16:9 screens (character screen, spellbook...)
// to MM6's 640x480 places - not a straight scaling of the window, so a cursor put by straight scaling missed what
// it was meant for. Now the cursor is put there, then corrected by what MM6 itself reports as its mouse (written
// by the bridge script a few times a second) until MM6 sees it on the target. And the cursor's place for choosing
// the next target is MM6's own mouse whenever that is live.
static struct { bool on; float gx, gy; int tries; DWORD at; int seq; POINT win; int lastX, lastY; } fix;
static DWORD cursorMovedAt = 0, mmChangedAt = 0; static POINT cursorLast; static int mmLastX = -9999, mmLastY = -9999;
static bool MmLive(float& gx, float& gy) {
    int x = g_sh.mmMouseX, y = g_sh.mmMouseY;
    if (!TargetsFresh() || g_sh.screen <= 0 || g_sh.targetsVisual || x < 0 || y < 0 || x >= 640 || y >= 480) return false;   // (game view: targets of the HD HUD are shown shifted - the window's place is right there)
    if (!mmChangedAt || (int)(mmChangedAt - cursorMovedAt) < 0) return false;   // not changed since the cursor last moved
    gx = (float)x; gy = (float)y; return true;
}
// gx, gy: where the target is shown (640x480 units of the 4:3 box when shift != 0: the enhancer's HD HUD); MM6 sees it
// shift units further left
static void SnapTo(float gx, float gy, int shift = 0) {
    MoveCursorGame(gx, gy, shift != 0);
    POINT p; GetCursorPos(&p);
    // 4.67: no correction where the targets are the places as drawn (the enhancer's Kodex screens: MM6 sees its mouse
    // at its own old layout there - "correcting" to that threw the cursor all over the character screen)
    fix = {!g_sh.targetsVisual, gx - shift, gy, 0, NowMs(), g_sh.targetSeq, p, g_sh.mmMouseX, g_sh.mmMouseY};
    cursorLast = p; cursorMovedAt = NowMs();
}
static void Gm_ScrollTick();
static void Snap_Tick() {
    {   // 5.52: the Kodex house's "Back" on MM6's travel / enter screens = Escape (the script counts up)
        static int32_t escSeen = 0; static bool escInit = false;
        int32_t r = g_sh.escReq;
        if (!escInit) { escSeen = r; escInit = true; }
        else if (r != escSeen) { escSeen = r; Pad_TapKey(BC_RAWKEY | VK_ESCAPE); Log("Kodex house: Back -> Escape"); }
    }
    {   // 5.69: MM6 DX9's menus from the enhancer's game menu (its Experimental page)
        static int32_t seen = 0; static bool init = false;
        int32_t r = g_sh.openReq;
        if (!init) { seen = r; init = true; }
        else if (r != seen) {
            seen = r;
            int which = r & 15;
            if (Menu_IsOpen()) Menu_Close();
            if (which == 2) Menu_Open(); else if (which == 3) Menu_OpenGraphics(); else Menu_OpenPause();
            Log("game menu: MM6 DX9's menu %d opened from the enhancer's game menu", which);
        }
    }
    {   // 5.71: MM6 DX9's settings in the enhancer's game menu - the list for the bridge script, its steps applied here
        static int32_t stepSeen = 0; static bool stepInit = false; static DWORD lastList = 0;
        bool force = false;
        int32_t sq = g_sh.stepSeq;
        if (!stepInit) { stepSeen = sq; stepInit = true; }
        else if (sq != stepSeen) { stepSeen = sq; Menu_SettingsStep(g_sh.stepId, g_sh.stepDir); force = true; }
        DWORD now = NowMs();
        if (force || (g_sh.stateValid && g_sh.screen == 1 && now - lastList > 400)) {   // (only while the game menu is up)
            lastList = now;
            std::string t = Menu_SettingsList();
            if (t.size() < sizeof setBuf) {
                g_sh.setLen = 0;
                memcpy(setBuf, t.data(), t.size());
                g_sh.setLen = (int32_t)t.size();
                g_sh.setSeq = g_sh.setSeq % 1000000 + 1;
            }
        }
    }
    Gm_ScrollTick();
    g_sh.padUI = Pad_InUse() ? 1 : 0;
    g_sh.geFrameAge = GePresent_FrameAge();
    g_sh.wxOwn = g_cfg.realWeather && GpuWorld_Enabled() ? 1 : 0;
    DWORD now = NowMs();
    POINT p; if (!GetCursorPos(&p)) return;
    if (p.x != cursorLast.x || p.y != cursorLast.y) { cursorLast = p; cursorMovedAt = now; if (fix.on && (p.x != fix.win.x || p.y != fix.win.y)) fix.on = false; }
    if (g_sh.mmMouseX != mmLastX || g_sh.mmMouseY != mmLastY) { mmLastX = g_sh.mmMouseX; mmLastY = g_sh.mmMouseY; mmChangedAt = now; }
    if (!fix.on) return;
    if (g_sh.targetsVisual) { fix.on = false; return; }
    // a fresh report of MM6's mouse, made after the cursor was put
    if ((int)(g_sh.targetSeq - fix.seq) < 2 || now - fix.at < 40) { if (now - fix.at > 800) fix.on = false; return; }
    int mx = g_sh.mmMouseX, my = g_sh.mmMouseY;
    float ex = fix.gx - mx, ey = fix.gy - my;
    if ((fabsf(ex) <= 3 && fabsf(ey) <= 3) || fix.tries >= 5 || mx < 0 || my < 0 || mx >= 640 || my >= 480) { fix.on = false; return; }
    if (fix.tries > 0 && mx == fix.lastX && my == fix.lastY) { fix.on = false; return; }   // MM6's mouse does not follow here
    RECT rr; if (!RenderRect(rr)) { fix.on = false; return; }
    float kx = (rr.right - rr.left) / 640.0f, ky = (rr.bottom - rr.top) / 480.0f;
    RECT c; GetClientRect(g_hwnd, &c);
    POINT q = p; ScreenToClient(g_hwnd, &q);
    q.x = std::max(0L, std::min((LONG)c.right - 1, q.x + (LONG)lroundf(ex * kx)));
    q.y = std::max(0L, std::min((LONG)c.bottom - 1, q.y + (LONG)lroundf(ey * ky)));
    ClientToScreen(g_hwnd, &q);
    SetCursorPos(q.x, q.y);
    fix.tries++; fix.at = now; fix.seq = g_sh.targetSeq; fix.win = q; fix.lastX = mx; fix.lastY = my;
    cursorLast = q; cursorMovedAt = now;
    if (fix.tries == 1) { static int n = 0; if (n++ < 6) Log("snap: MM6 saw %d,%d for target %.0f,%.0f - cursor corrected (screen %d)", mx, my, fix.gx, fix.gy, (int)g_sh.screen); }
}
// 5.51: controller X in the chest window - the cursor onto the drawn Loot All button (the click follows from pad.cpp)
bool Gfx_PointAtLoot() {
    if (!g_sh.stateValid || g_sh.screen != 10 || g_sh.lootW <= 0 || g_sh.lootH <= 0) return false;
    MoveCursorGame(g_sh.lootX + g_sh.lootW * 0.5f, g_sh.lootY + g_sh.lootH * 0.5f);
    fix.on = false;
    return true;
}
// 5.78: the game menu - the cursor onto the left (dir < 0) or right arrow of the row it is on (the enhancer's value
// column, 498 / 614 of its 640 layout) and a click there: the setting steps back / on
void Gm_ArrowClick(int dir) {
    float gx, gy; if (!CursorGame(gx, gy)) return;
    if (gx < 204 || gx > 632 || gy < 52 || gy > 362) return;   // (only on the settings panel - not the page list)
    MoveCursorGame(dir < 0 ? 497.0f : 614.0f, gy);
    fix.on = false;
    Out_MouseButton(0, true); Out_MouseButton(0, false);
}
// 5.91: the D-pad in the enhancer's game menu: up / down go along the panel the cursor is in (the page list on the
// left, the settings on the right), left / right go over to the other panel (to the row at about the same height); at the
// last (first) row of the settings the list scrolls on, and the cursor goes to the row that came next
static struct { int dir = 0; int s0 = 0; DWORD at = 0; float y = 0; } gmScrollFix;
static const float GM_SPLIT = 201.0f, GM_ROW = 21.0f;
bool Gm_Dpad(int dir) {
    if (!TargetsFresh() || g_sh.targetsVisual != 2) return false;
    SnapRect t[128]; int n = 0;
    { int m = std::min(128, (int)g_sh.targetCount); for (int i = 0; i < m; i++) t[n++] = SnapRect{g_sh.targets[i][0], g_sh.targets[i][1], g_sh.targets[i][2], g_sh.targets[i][3]}; }
    if (!n) return true;
    float gx, gy; if (!CursorGame(gx, gy)) return true;
    auto cxOf = [&](int i) { return t[i].x + t[i].w * 0.5f; };
    auto cyOf = [&](int i) { return t[i].y + t[i].h * 0.5f; };
    auto panel = [&](int i) { return cxOf(i) < GM_SPLIT ? 0 : 1; };
    int cur = -1; float best = 1e9f;
    for (int i = 0; i < n; i++) {
        if (gx >= t[i].x && gx < t[i].x + t[i].w && gy >= t[i].y && gy < t[i].y + t[i].h) { cur = i; break; }
        float dx = cxOf(i) - gx, dy = cyOf(i) - gy, d = dx * dx + dy * dy; if (d < best) { best = d; cur = i; }
    }
    bool inside = cur >= 0 && gx >= t[cur].x && gx < t[cur].x + t[cur].w && gy >= t[cur].y && gy < t[cur].y + t[cur].h;
    if (!inside && cur >= 0) { SnapTo(cxOf(cur), cyOf(cur)); return true; }          // (first: onto the nearest one)
    int cp = panel(cur); float cx = cxOf(cur), cy = cyOf(cur);
    int pick = -1; best = 1e9f;
    if (dir == 0 || dir == 1) {
        for (int i = 0; i < n; i++) {
            if (i == cur || panel(i) != cp) continue;
            float dy = cyOf(i) - cy;
            if (dir == 1 ? dy <= 2 : dy >= -2) continue;
            float score = fabsf(dy) + 0.3f * fabsf(cxOf(i) - cx);
            if (score < best) { best = score; pick = i; }
        }
        if (pick < 0) {
            if (cp == 1 && g_sh.gmMaxScroll > 0) {                        // the end of what shows: the list scrolls on
                Out_Wheel(dir == 1 ? -WHEEL_DELTA : WHEEL_DELTA);
                gmScrollFix.dir = dir == 1 ? 1 : -1; gmScrollFix.s0 = g_sh.gmScroll; gmScrollFix.at = NowMs(); gmScrollFix.y = cy;
            }
            return true;
        }
    } else {
        int want = dir == 2 ? 0 : 1;
        for (int i = 0; i < n; i++) {
            if (i == cur) continue;
            if (want != cp) { if (panel(i) != want) continue; }
            else {                                                         // (the same panel: along its row)
                if (panel(i) != cp || fabsf(cyOf(i) - cy) > 8) continue;
                float dx = cxOf(i) - cx; if (dir == 2 ? dx >= -2 : dx <= 2) continue;
            }
            float score = fabsf(cyOf(i) - cy) + 0.2f * fabsf(cxOf(i) - cx);
            if (score < best) { best = score; pick = i; }
        }
        if (pick < 0) return true;
    }
    SnapTo(cxOf(pick), cyOf(pick));
    return true;
}
// after the scroll: the row that came next (the list moved by however many rows it could)
static void Gm_ScrollTick() {
    if (!gmScrollFix.dir) return;
    DWORD now = NowMs();
    if (now - gmScrollFix.at < 120) return;
    int moved = abs(g_sh.gmScroll - gmScrollFix.s0);
    if (!moved && now - gmScrollFix.at < 400) return;
    int dir = gmScrollFix.dir; gmScrollFix.dir = 0;
    if (!moved) return;
    float y = gmScrollFix.y + (dir > 0 ? (1 - moved) : (moved - 1)) * GM_ROW;
    float gx, gy; if (!CursorGame(gx, gy)) return;
    // onto the settings row nearest that height
    int m = std::min(128, (int)g_sh.targetCount), pick = -1; float best = 1e9f;
    for (int i = 0; i < m; i++) {
        float cx = g_sh.targets[i][0] + g_sh.targets[i][2] * 0.5f, cy = g_sh.targets[i][1] + g_sh.targets[i][3] * 0.5f;
        if (cx < GM_SPLIT) continue;
        float sc = fabsf(cy - y) + 0.3f * fabsf(cx - gx); if (sc < best) { best = sc; pick = i; }
    }
    if (pick >= 0) SnapTo(g_sh.targets[pick][0] + g_sh.targets[pick][2] * 0.5f, g_sh.targets[pick][1] + g_sh.targets[pick][3] * 0.5f);
}
static int TargetShift(int k) { int v = k >= 0 && k < 128 ? g_sh.targetShift[k] : 0; return v > -400 && v < 400 ? v : 0; }
static int LoadTargets(SnapRect* t) {
    int n = std::min(128, (int)g_sh.targetCount);
    for (int i = 0; i < n; i++) t[i] = SnapRect{g_sh.targets[i][0], g_sh.targets[i][1], g_sh.targets[i][2], g_sh.targets[i][3]};
    return n;
}
// dir: 0 up, 1 down, 2 left, 3 right. Returns false if there was nothing to snap to.
// 5.77: strict (the game menu): only from button to button - no free steps of the cursor
volatile bool g_snapStrict = false;
bool Snap_Dir(int dir) {
    if (!TargetsFresh()) return false;
    CURSORINFO ci = {sizeof ci};                      // GrayFace's mouse look hides the cursor: moving it would turn the view
    if (GetCursorInfo(&ci) && !(ci.flags & CURSOR_SHOWING)) return false;
    SnapRect t[128]; int n = LoadTargets(t);
    // 4.68: no snapping on the enhancer's Kodex screens (character pages, spellbook, info pages, chests): the D-pad
    // moves the cursor in steps there and the cursor is never pulled onto anything
    if (g_sh.targetsVisual == 1) n = 0;   // (2: the game menu's rows as drawn - snapped to, no correction)
    float gx, gy; if (!MmLive(gx, gy) && !CursorGame(gx, gy)) return false;
    int k = n ? SnapPick(t, n, gx, gy, dir) : -1;
    if (k < 0) {   // off every target (e.g. cursor parked in the middle): go to the nearest one first
        k = n ? SnapNearest(t, n, gx, gy, 1000.0f) : -1;
        if (k == -2) k = -1;                          // (on one, nothing further that way)
    }
    if (k < 0 && g_snapStrict) return true;            // (5.77: nothing further that way - the cursor stays on its button)
    if (k < 0) {
        // 4.54: nothing known in that direction (a screen of the Graphics Enhancer whose buttons are not known):
        // the cursor moves a step that way, so the D-pad still reaches everything
        static const float sx[4] = {0, 0, -1, 1}, sy[4] = {-1, 1, 0, 0};
        // (4.64: a step of the window, from where the cursor is - the enhancer's layout is not a straight scaling)
        RECT rr, c; POINT p;
        if (!RenderRect(rr) || !GetClientRect(g_hwnd, &c) || !GetCursorPos(&p) || !ScreenToClient(g_hwnd, &p)) return false;
        float st = 16 * (rr.bottom - rr.top) / 480.0f;
        p.x = std::max(1L, std::min((LONG)c.right - 2, p.x + (LONG)lroundf(sx[dir] * st)));
        p.y = std::max(1L, std::min((LONG)c.bottom - 2, p.y + (LONG)lroundf(sy[dir] * st)));
        ClientToScreen(g_hwnd, &p); SetCursorPos(p.x, p.y);
        fix.on = false;
        return true;
    }
    SnapTo(t[k].x + t[k].w * 0.5f, t[k].y + t[k].h * 0.5f, TargetShift(k));
    return true;
}
// After the right stick lets go: settle onto a target that is close enough.
void Snap_Magnet(float radius) {
    if (!TargetsFresh() || g_sh.targetsVisual == 1) return;   // (4.68: not on the Kodex screens)
    SnapRect t[128]; int n = LoadTargets(t);
    float gx, gy; if (!MmLive(gx, gy) && !CursorGame(gx, gy)) return;
    int k = SnapNearest(t, n, gx, gy, radius);
    if (k >= 0) SnapTo(t[k].x + t[k].w * 0.5f, t[k].y + t[k].h * 0.5f, TargetShift(k));
}
