// Window management, import-table hooks and the window procedure wrapper.
#include "common.h"
HCURSOR Cursor_Scaled(HWND h);   // (9.77)
extern int g_gameCursorCount;
#include <algorithm>

HWND g_hwnd = 0;
static WNDPROC g_gameProc = nullptr;
static bool g_suppressChar = false;
static const LPARAM SYNTH_FLAG = (LPARAM)1 << 25;   // marks key messages we generated

BOOL (WINAPI* Real_GetCursorPos)(LPPOINT) = GetCursorPos;
BOOL (WINAPI* Real_SetCursorPos)(int, int) = SetCursorPos;
SHORT(WINAPI* Real_GetAsyncKeyState)(int) = GetAsyncKeyState;
BOOL (WINAPI* Real_PeekMessageA)(LPMSG, HWND, UINT, UINT, UINT) = PeekMessageA;

// ------------------------------------------------------------------ geometry
RECT Win_GameRect() {
    RECT c = {0, 0, (LONG)g_modeW, (LONG)g_modeH};
    if (g_hwnd) GetClientRect(g_hwnd, &c);
    int cw = c.right, ch = c.bottom;
    if (cw <= 0 || ch <= 0) return RECT{0, 0, 1, 1};
    if (g_cfg.shape == 1) return RECT{0, 0, cw, ch};
    double s = std::min((double)cw / g_modeW, (double)ch / g_modeH);
    if (g_cfg.shape == 2 && s >= 1) s = (int)s;
    int w = (int)(g_modeW * s + 0.5), h = (int)(g_modeH * s + 0.5);
    int x = (cw - w) / 2, y = (ch - h) / 2;
    return RECT{x, y, x + w, y + h};
}

void Win_ClientToVirtual(POINT& p) {
    RECT r = Win_GameRect();
    int rw = std::max(1L, r.right - r.left), rh = std::max(1L, r.bottom - r.top);
    p.x = (LONG)((int64_t)(p.x - r.left) * (LONG)g_modeW / rw);
    p.y = (LONG)((int64_t)(p.y - r.top) * (LONG)g_modeH / rh);
    p.x = std::max(0L, std::min(p.x, (LONG)g_modeW - 1));
    p.y = std::max(0L, std::min(p.y, (LONG)g_modeH - 1));
}

void Win_VirtualToClient(POINT& p) {
    RECT r = Win_GameRect();
    int rw = r.right - r.left, rh = r.bottom - r.top;
    p.x = r.left + (LONG)((p.x + 0.5) * rw / g_modeW);
    p.y = r.top + (LONG)((p.y + 0.5) * rh / g_modeH);
}

static POINT VirtualCursor() {
    POINT p; Real_GetCursorPos(&p);
    if (g_hwnd) { ScreenToClient(g_hwnd, &p); Win_ClientToVirtual(p); }
    return p;
}

void Win_MoveCursorBy(float dx, float dy) {
    static float ax = 0, ay = 0;
    ax += dx; ay += dy;
    int ix = (int)ax, iy = (int)ay;
    if (!ix && !iy) return;
    ax -= ix; ay -= iy;
    POINT v = VirtualCursor();
    v.x = std::max(0L, std::min(v.x + ix, (LONG)g_modeW - 1));
    v.y = std::max(0L, std::min(v.y + iy, (LONG)g_modeH - 1));
    Win_VirtualToClient(v);
    ClientToScreen(g_hwnd, &v);
    Real_SetCursorPos(v.x, v.y);
}

void Win_PostClick(int button, bool down) {
    if (!g_hwnd) return;
    POINT p; Real_GetCursorPos(&p); ScreenToClient(g_hwnd, &p);
    RECT gr = Win_GameRect();
    p.x = std::max(gr.left, std::min(p.x, gr.right - 1)); p.y = std::max(gr.top, std::min(p.y, gr.bottom - 1));
    LPARAM lp = MAKELPARAM(p.x, p.y);
    if (button == 0) PostMessageA(g_hwnd, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, lp);
    else if (button == 1) PostMessageA(g_hwnd, down ? WM_RBUTTONDOWN : WM_RBUTTONUP, down ? MK_RBUTTON : 0, lp);
    else if (button == 2) PostMessageA(g_hwnd, down ? WM_MBUTTONDOWN : WM_MBUTTONUP, down ? MK_MBUTTON : 0, lp);
}

void Win_UpdateClip() {
    if (g_hwnd && g_cfg.fullscreen && Win_AppActive() && !Menu_IsOpen()) {
        RECT r = Win_GameRect();
        POINT a = {r.left, r.top}, b = {r.right, r.bottom};
        ClientToScreen(g_hwnd, &a); ClientToScreen(g_hwnd, &b);
        RECT s = {a.x, a.y, b.x, b.y};
        ClipCursor(&s);
    } else ClipCursor(NULL);
}

bool Win_AppActive() {
    HWND f = GetForegroundWindow();
    if (!f) return false;
    DWORD pid = 0; GetWindowThreadProcessId(f, &pid);
    return pid == GetCurrentProcessId();
}

// MM6 only counts itself as active if GetForegroundWindow() equals its window at the moment
// WM_ACTIVATEAPP arrives; otherwise it sets an "inactive" flag and its main loop just waits,
// ignoring all input. During window restyling or a display-mode change that check can fail
// and the flag never clears. While our window really is in front, keep re-confirming it;
// the game ignores the message when it is already active.
void Win_KeepGameActive() {
    static DWORD last = 0;
    DWORD now = NowMs();
    if (now - last < 250) return;
    last = now;
    if (!g_hwnd || !g_gameProc || Menu_IsOpen() || IsIconic(g_hwnd) || !Win_AppActive()) return;
    CallWindowProcA(g_gameProc, g_hwnd, WM_ACTIVATEAPP, TRUE, 0);
}

// Keeps borderless fullscreen exactly covering the monitor, whatever else happens.
void Win_Watchdog() {
    static DWORD last = 0;
    DWORD now = NowMs();
    if (now - last < 500) return;
    last = now;
    if (!g_hwnd || !g_cfg.fullscreen || IsIconic(g_hwnd) || !IsWindowVisible(g_hwnd)) return;
    MonDesc tm = Disp_Target();
    MONITORINFO mi = {sizeof mi}; mi.rcMonitor = tm.rc; mi.rcWork = tm.work;
    RECT wr; GetWindowRect(g_hwnd, &wr);
    LONG st = GetWindowLongA(g_hwnd, GWL_STYLE);
    static int tries = 0;
    RECT want = mi.rcMonitor;
    if (g_cfg.resW > 0) return;      // true fullscreen: Direct3D owns the display mode and window size
    if (!memcmp(&wr, &want, sizeof wr) && !(st & WS_CAPTION)) { tries = 0; return; }
    if (tries < 3) {
        tries++;
        Log("watchdog: window %ld,%ld-%ld,%ld vs monitor %ld,%ld-%ld,%ld, re-applying", wr.left, wr.top, wr.right, wr.bottom,
            mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom);
        Win_ApplyMode();
    }
}

void Win_ApplyMode() {
    if (!g_hwnd) return;
    Win_ApplyGeometry();
    R_RequestReset();
    Win_UpdateClip();
    Present_MarkDirty(true);
}

void Win_ApplyGeometry() {
    if (!g_hwnd) return;
    MonDesc tm = Disp_Target();     // the display chosen in the menu (main display by default)
    MONITORINFO mi = {sizeof mi}; mi.rcMonitor = tm.rc; mi.rcWork = tm.work;
    Log("ApplyMode fullscreen=%d monitor %ldx%ld", g_cfg.fullscreen, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top);
    if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
    if (g_cfg.fullscreen) {
        SetWindowLongA(g_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowLongA(g_hwnd, GWL_EXSTYLE, WS_EX_APPWINDOW);
        RECT m = mi.rcMonitor;
        int w = m.right - m.left, h = m.bottom - m.top;
        if (g_cfg.resW > 0 && g_cfg.resH > 0) { w = g_cfg.resW; h = g_cfg.resH; }   // true fullscreen mode
        SetWindowPos(g_hwnd, HWND_TOP, m.left, m.top, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
        SetWindowLongA(g_hwnd, GWL_STYLE, style);
        SetWindowLongA(g_hwnd, GWL_EXSTYLE, WS_EX_APPWINDOW);
        RECT wa = mi.rcWork;
        int scale = g_cfg.scale;
        RECT r;
        for (;;) {
            r = RECT{0, 0, (LONG)g_modeW * scale, (LONG)g_modeH * scale};
            AdjustWindowRectEx(&r, style, FALSE, WS_EX_APPWINDOW);
            if (scale <= 1 || (r.right - r.left <= wa.right - wa.left && r.bottom - r.top <= wa.bottom - wa.top)) break;
            scale--;
        }
        int w = r.right - r.left, h = r.bottom - r.top;
        int x = wa.left + std::max(0L, ((wa.right - wa.left) - w) / 2);
        int y = wa.top + std::max(0L, ((wa.bottom - wa.top) - h) / 2);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
}

// ------------------------------------------------------------------ window proc
static bool IsExtendedKey(int vk) {
    switch (vk) {
    case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_PRIOR: case VK_NEXT:
    case VK_HOME: case VK_END: case VK_INSERT: case VK_DELETE: case VK_DIVIDE: case VK_RCONTROL: case VK_RMENU:
        return true;
    }
    return false;
}
LPARAM MakeKeyLParam(int vk, bool up, bool repeat) {
    UINT sc = MapVirtualKeyA(vk, 0);
    LPARAM l = 1 | (sc & 0xFF) << 16;
    if (IsExtendedKey(vk)) l |= 1 << 24;
    if (up) l |= (LPARAM)3 << 30;
    else if (repeat) l |= (LPARAM)1 << 30;
    return l;
}

volatile bool g_windowGoing = false;
static LRESULT CALLBACK HookProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        bool down = (m == WM_KEYDOWN || m == WM_SYSKEYDOWN);
        if (l & SYNTH_FLAG) { l &= ~SYNTH_FLAG; g_suppressChar = false; break; }
        if (down && w == VK_F11) { if (!(l & (1 << 30))) Menu_Toggle(); g_suppressChar = true; return 0; }
        if (down && w == VK_F10) { if (!(l & (1 << 30))) { if (Menu_IsOpen()) Menu_Close(); else Menu_OpenPause(); } g_suppressChar = true; return 0; }
        if (w == VK_F10) return 0;
        if (down && m == WM_SYSKEYDOWN && w == VK_RETURN) {
            if (!(l & (1 << 30))) { g_cfg.fullscreen = !g_cfg.fullscreen; Win_ApplyMode(); Cfg_Save(); }
            g_suppressChar = true; return 0;
        }
        if (Menu_IsOpen()) { if (down) Menu_Key((int)w); g_suppressChar = true; return 0; }
        if (w == VK_F11) return 0;
        uint8_t t = g_keymap[w & 0xFF];
        if (t != (uint8_t)w) {
            g_suppressChar = true;
            if (!t) return 0;
            w = t;
            l = (l & 0xC000FFFF) | (MakeKeyLParam(t, false, false) & 0x01FF0000);
        } else if (down) g_suppressChar = false;
        break;
    }
    case WM_CHAR: case WM_SYSCHAR: case WM_DEADCHAR:
        if (g_suppressChar || Menu_IsOpen()) return 0;
        break;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK: {
        POINT p = {(short)LOWORD(l), (short)HIWORD(l)};
        if (Menu_IsOpen()) {
            RECT gr = Win_GameRect();
            int rw = std::max(1L, gr.right - gr.left), rh = std::max(1L, gr.bottom - gr.top);
            Menu_Mouse(m, (int)((p.x - gr.left) * (int64_t)MENU_W / rw), (int)((p.y - gr.top) * (int64_t)MENU_H / rh), 0);
            return 0;
        }
        Win_ClientToVirtual(p);
        l = MAKELPARAM(p.x, p.y);
        break;
    }
    case WM_MOUSEWHEEL:
        if (Menu_IsOpen()) { Menu_Mouse(m, 0, 0, (short)HIWORD(w)); return 0; }
        {
            POINT p = {(short)LOWORD(l), (short)HIWORD(l)};
            ScreenToClient(h, &p); Win_ClientToVirtual(p); l = MAKELPARAM(p.x, p.y);
        }
        break;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            if (Menu_IsOpen()) { SetCursor(LoadCursor(NULL, IDC_ARROW)); return TRUE; }
            // MM6 uses a real Windows cursor (its class cursor). Either draw it ourselves,
            // scaled with the picture, or let Windows show it.
            if (g_cfg.softCursor) { SetCursor(g_gameCursorCount >= 0 ? Cursor_Scaled(h) : NULL); return TRUE; }   // (9.77: a real cursor, scaled)
            SetCursor(g_gameCursorCount >= 0 ? (HCURSOR)GetClassLongA(h, GCL_HCURSOR) : NULL);
            return TRUE;
        }
        break;
    case WM_DISPLAYCHANGE: case 0x02E0 /* WM_DPICHANGED */:
        Win_ApplyMode();
        if (m == 0x02E0) return 0;
        break;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)l;
        mm->ptMaxTrackSize.x = mm->ptMaxSize.x = 16384; mm->ptMaxTrackSize.y = mm->ptMaxSize.y = 16384;
        return 0;
    }
    case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED: case WM_MOVE: case WM_SIZING: case WM_NCCALCSIZE:
        // geometry is ours to manage; don't let the 1998 window code see or veto it
        return DefWindowProcA(h, m, w, l);
    case WM_SIZE:
        R_RequestReset(); Present_MarkDirty(false);
        if (w != SIZE_MINIMIZED) l = MAKELPARAM(g_modeW, g_modeH);   // the game only ever sees its own mode size
        break;
    case WM_ACTIVATEAPP: case WM_ACTIVATE:
        if (m == WM_ACTIVATEAPP && !w) Pad_ReleaseAll();
        Win_UpdateClip();
        break;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_KEYMENU || (w & 0xFFF0) == SC_SCREENSAVE || (w & 0xFFF0) == SC_MONITORPOWER) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps);
        Present_MarkDirty(false);
        return 0;
    }
    case WM_DESTROY:
        g_windowGoing = true;                                          // (5.11: the game is closing)
        ClipCursor(NULL);
        break;
    }
    return CallWindowProcA(g_gameProc, h, m, w, l);
}

void Win_Attach(HWND h) {
    if (g_hwnd == h) return;
    g_hwnd = h;
    g_gameProc = (WNDPROC)SetWindowLongA(h, GWL_WNDPROC, (LONG)(LONG_PTR)HookProc);
    Log("Attached to window %p", h);
    Win_ApplyMode();
}

// ------------------------------------------------------------------ hooks
static SHORT WINAPI Hk_GetAsyncKeyState(int vk) {
    vk &= 0xFF;
    if (g_hwnd && (!Win_AppActive() || Menu_IsOpen())) return 0;
    SHORT r = 0;
    if (vk >= 1 && vk <= 6) r = Real_GetAsyncKeyState(vk);
    else for (uint8_t p : g_keyrev[vk]) r |= Real_GetAsyncKeyState(p);
    if (Pad_IsHeld(vk)) r |= (SHORT)0x8000;
    return r;
}
static BOOL WINAPI Hk_GetCursorPos(LPPOINT p) {
    if (!p) return FALSE;
    if (!g_hwnd) return Real_GetCursorPos(p);
    *p = VirtualCursor();
    return TRUE;
}
static BOOL WINAPI Hk_SetCursorPos(int x, int y) {
    if (!g_hwnd) return Real_SetCursorPos(x, y);
    POINT p = {x, y}; Win_VirtualToClient(p); ClientToScreen(g_hwnd, &p);
    return Real_SetCursorPos(p.x, p.y);
}
static BOOL WINAPI Hk_ClientToScreen(HWND h, LPPOINT p) { if (g_hwnd && h == g_hwnd) return TRUE; return ClientToScreen(h, p); }
static BOOL WINAPI Hk_ScreenToClient(HWND h, LPPOINT p) { if (g_hwnd && h == g_hwnd) return TRUE; return ScreenToClient(h, p); }
static BOOL WINAPI Hk_GetClientRect(HWND h, LPRECT r) {
    if (g_hwnd && h == g_hwnd && r) { *r = RECT{0, 0, (LONG)g_modeW, (LONG)g_modeH}; return TRUE; }
    return GetClientRect(h, r);
}
static BOOL WINAPI Hk_GetWindowRect(HWND h, LPRECT r) {
    if (g_hwnd && h == g_hwnd && r) { *r = RECT{0, 0, (LONG)g_modeW, (LONG)g_modeH}; return TRUE; }
    return GetWindowRect(h, r);
}
static BOOL WINAPI Hk_MoveWindow(HWND h, int x, int y, int w, int hh, BOOL rp) {
    if (g_hwnd && h == g_hwnd) return TRUE;
    return MoveWindow(h, x, y, w, hh, rp);
}
static LONG WINAPI Hk_SetWindowLongA(HWND h, int idx, LONG v) {
    if (g_hwnd && h == g_hwnd) {
        if (idx == GWL_WNDPROC) { LONG old = (LONG)(LONG_PTR)g_gameProc; g_gameProc = (WNDPROC)(LONG_PTR)v; return old; }
        if (idx == GWL_STYLE || idx == GWL_EXSTYLE) return GetWindowLongA(h, idx);
    }
    return SetWindowLongA(h, idx, v);
}
static BOOL WINAPI Hk_SetMenu(HWND h, HMENU m) { if (g_hwnd && h == g_hwnd) return TRUE; return SetMenu(h, m); }
static int WINAPI Hk_GetSystemMetrics(int i) {
    if (i == SM_CXSCREEN) return g_modeW;
    if (i == SM_CYSCREEN) return g_modeH;
    return GetSystemMetrics(i);
}
// ---- pausing: while an overlay is open the game's loop is held here and its clock stops
static LONGLONG g_pausedQpc = 0;
static DWORD g_pausedMs = 0;

void Pause_Loop() {
    static bool inLoop = false;
    if (inLoop || !Menu_IsOpen()) return;
    inLoop = true;
    LARGE_INTEGER q0; QueryPerformanceCounter(&q0);
    DWORD t0 = GetTickCount();
    bool quit = false; int quitCode = 0;
    while (Menu_IsOpen() && !quit) {
        MSG m;
        while (Real_PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { quit = true; quitCode = (int)m.wParam; break; }
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        if (!IsWindow(g_hwnd)) break;
        Frame_Tick();
        Menu_Tick();
        Sleep(4);
    }
    LARGE_INTEGER q1; QueryPerformanceCounter(&q1);
    g_pausedQpc += q1.QuadPart - q0.QuadPart;
    g_pausedMs += GetTickCount() - t0;
    inLoop = false;
    if (quit) PostQuitMessage(quitCode);
}

static BOOL WINAPI Hk_PeekMessageA(LPMSG m, HWND h, UINT a, UINT b, UINT r) {
    Frame_Tick();
    Menu_Tick();
    if (Menu_IsOpen()) Pause_Loop();
    return Real_PeekMessageA(m, h, a, b, r);
}
static BOOL WINAPI Hk_QueryPerformanceCounter(LARGE_INTEGER* c) {
    BOOL r = QueryPerformanceCounter(c);
    if (r && c) c->QuadPart -= g_pausedQpc;
    return r;
}
static HWND WINAPI Hk_GetForegroundWindow() {
    HWND f = GetForegroundWindow();
    if (g_hwnd && f && f != g_hwnd) {
        DWORD pid = 0; GetWindowThreadProcessId(f, &pid);
        if (pid == GetCurrentProcessId()) return g_hwnd;   // our own popups/focus window count as the game
    }
    return f;
}
static BOOL WINAPI Hk_WaitMessage() {
    // never sleep forever: lets the keep-active check and the controller run while MM6 idles
    Frame_Tick();
    MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    return TRUE;
}
static DWORD WINAPI Hk_GetTickCount() { return GetTickCount() - g_pausedMs; }
int g_gameCursorCount = 0;
static int WINAPI Hk_ShowCursor(BOOL show) {
    g_gameCursorCount += show ? 1 : -1;
    Present_MarkDirty(false);
    return ShowCursor(show);
}


// 9.77: the game's cursor, scaled, as a real Windows cursor. It used to be drawn into the picture (ScaledCursor = 1), so it
//  could only move when a new picture was shown - in your video about 10 times a second, sliding after the mouse. Windows
//  moves its own cursor at the mouse's full rate however slowly the picture comes: MM6's cursor (its window class cursor)
//  is now made into a Windows cursor the size the picture shows it (nearest-pixel, MM6's pixel art), and nothing is drawn.
static HCURSOR s_scaledSrc = NULL, s_scaledMade = NULL; static int s_scaledK = 0;
HCURSOR Cursor_Scaled(HWND h) {
    HCURSOR hc = (HCURSOR)GetClassLongA(h, GCL_HCURSOR);
    if (!hc) return NULL;
    RECT gr = Win_GameRect(); int gw = gr.right - gr.left;
    int k = gw > 0 ? (int)(gw * 100.0 / 640 + 0.5) : 100; k = std::max(100, std::min(600, k));
    if (hc == s_scaledSrc && k == s_scaledK && s_scaledMade) return s_scaledMade;
    ICONINFO ii = {}; if (!GetIconInfo(hc, &ii)) return hc;
    BITMAP bm = {}; GetObjectA(ii.hbmColor ? ii.hbmColor : ii.hbmMask, sizeof bm, &bm);
    int w = bm.bmWidth, hh = ii.hbmColor ? bm.bmHeight : bm.bmHeight / 2;
    int nw = std::max(1, std::min(256, w * k / 100)), nh = std::max(1, std::min(256, hh * k / 100));
    HDC sdc = GetDC(NULL), a = CreateCompatibleDC(sdc), b = CreateCompatibleDC(sdc);
    HBITMAP nm = CreateBitmap(nw, ii.hbmColor ? nh : nh * 2, 1, 1, NULL), nc = ii.hbmColor ? CreateCompatibleBitmap(sdc, nw, nh) : NULL;
    SetStretchBltMode(b, COLORONCOLOR);
    HGDIOBJ oa = SelectObject(a, ii.hbmMask), ob = SelectObject(b, nm);
    StretchBlt(b, 0, 0, nw, ii.hbmColor ? nh : nh * 2, a, 0, 0, w, ii.hbmColor ? hh : hh * 2, SRCCOPY);
    if (nc) { SelectObject(a, ii.hbmColor); SelectObject(b, nc); SetStretchBltMode(b, COLORONCOLOR); StretchBlt(b, 0, 0, nw, nh, a, 0, 0, w, hh, SRCCOPY); }
    SelectObject(a, oa); SelectObject(b, ob); DeleteDC(a); DeleteDC(b); ReleaseDC(NULL, sdc);
    ICONINFO ni = {FALSE, (DWORD)(ii.xHotspot * k / 100), (DWORD)(ii.yHotspot * k / 100), nm, nc};
    HCURSOR made = (HCURSOR)CreateIconIndirect(&ni);
    DeleteObject(nm); if (nc) DeleteObject(nc); if (ii.hbmMask) DeleteObject(ii.hbmMask); if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (!made) return hc;
    if (s_scaledMade) DestroyCursor(s_scaledMade);
    s_scaledMade = made; s_scaledSrc = hc; s_scaledK = k;
    return made;
}
// keeps the shown cursor right when MM6 changes its cursor (a target cursor for a spell) between mouse moves
void Cursor_Tick() {
    if (!g_cfg.softCursor || !g_hwnd || g_gameCursorCount < 0 || Menu_IsOpen()) return;
    static HCURSOR last = NULL; HCURSOR hc = (HCURSOR)GetClassLongA(g_hwnd, GCL_HCURSOR);
    if (hc == last) return; last = hc;
    POINT p; if (!Real_GetCursorPos(&p) || WindowFromPoint(p) != g_hwnd) return;
    HCURSOR c = Cursor_Scaled(g_hwnd); if (c && GetCursor() != NULL) SetCursor(c);
}

static BOOL WINAPI Hk_InvalidateRect(HWND h, const RECT* r, BOOL e) {
    if (g_hwnd && h == g_hwnd) { Present_MarkDirty(false); return TRUE; }
    return InvalidateRect(h, r, e);
}

static int WINAPI Hk_SetDIBitsToDevice(HDC dc, int xd, int yd, DWORD w, DWORD h, int xs, int ys, UINT start, UINT lines,
                                        const VOID* bits, const BITMAPINFO* bmi, UINT usage) {
    HWND wnd = WindowFromDC(dc);
    if (wnd && bmi && bits && usage == DIB_RGB_COLORS && start == 0) {
        HWND top = GetAncestor(wnd, GA_ROOT);
        if (!g_hwnd) Win_Attach(top);
        if (top == g_hwnd) {
            // MM6 passes source y in DIB (bottom-up) convention; normalise to rows from the top
            int bh = bmi->bmiHeader.biHeight < 0 ? -bmi->bmiHeader.biHeight : bmi->bmiHeader.biHeight;
            int sy = bmi->bmiHeader.biHeight > 0 ? bh - ys - (int)h : ys;
            Gdi_CaptureFrame(xd, yd, (int)w, (int)h, xs, sy, bits, bmi);
            return (int)h;
        }
    }
    return SetDIBitsToDevice(dc, xd, yd, w, h, xs, ys, start, lines, bits, bmi, usage);
}

static int WINAPI Hk_GetDeviceCaps(HDC dc, int idx) {
    if (idx == HORZRES) return g_modeW;
    if (idx == VERTRES) return g_modeH;
    return GetDeviceCaps(dc, idx);
}

void PatchImport(HMODULE mod, const char* dllName, const char* fn, void* hook) {
    uint8_t* base = (uint8_t*)mod;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    FARPROC real = GetProcAddress(GetModuleHandleA(dllName), fn);
    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; d++) {
        if (_stricmp((char*)(base + d->Name), dllName)) continue;
        IMAGE_THUNK_DATA* names = d->OriginalFirstThunk ? (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk) : nullptr;
        IMAGE_THUNK_DATA* addrs = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        for (int i = 0; addrs[i].u1.Function; i++) {
            bool match = false;
            if (names && !(names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG)) {
                IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + names[i].u1.AddressOfData);
                match = !strcmp((char*)ibn->Name, fn);
            } else match = real && (FARPROC)addrs[i].u1.Function == real;
            if (!match) continue;
            DWORD old;
            VirtualProtect(&addrs[i].u1.Function, sizeof(void*), PAGE_READWRITE, &old);
            addrs[i].u1.Function = (ULONG_PTR)hook;
            VirtualProtect(&addrs[i].u1.Function, sizeof(void*), old, &old);
            Log("hooked %s!%s", dllName, fn);
        }
    }
}

void Hooks_Install() {
    HMODULE exe = GetModuleHandleA(NULL);
    PatchImport(exe, "USER32.dll", "GetAsyncKeyState", (void*)Hk_GetAsyncKeyState);
    PatchImport(exe, "USER32.dll", "GetCursorPos", (void*)Hk_GetCursorPos);
    PatchImport(exe, "USER32.dll", "SetCursorPos", (void*)Hk_SetCursorPos);
    PatchImport(exe, "USER32.dll", "ClientToScreen", (void*)Hk_ClientToScreen);
    PatchImport(exe, "USER32.dll", "ScreenToClient", (void*)Hk_ScreenToClient);
    PatchImport(exe, "USER32.dll", "GetClientRect", (void*)Hk_GetClientRect);
    PatchImport(exe, "USER32.dll", "GetWindowRect", (void*)Hk_GetWindowRect);
    PatchImport(exe, "USER32.dll", "MoveWindow", (void*)Hk_MoveWindow);
    PatchImport(exe, "USER32.dll", "SetWindowLongA", (void*)Hk_SetWindowLongA);
    PatchImport(exe, "USER32.dll", "SetMenu", (void*)Hk_SetMenu);
    PatchImport(exe, "USER32.dll", "GetSystemMetrics", (void*)Hk_GetSystemMetrics);
    PatchImport(exe, "USER32.dll", "PeekMessageA", (void*)Hk_PeekMessageA);
    PatchImport(exe, "USER32.dll", "InvalidateRect", (void*)Hk_InvalidateRect);
    PatchImport(exe, "KERNEL32.dll", "QueryPerformanceCounter", (void*)Hk_QueryPerformanceCounter);
    PatchImport(exe, "KERNEL32.dll", "GetTickCount", (void*)Hk_GetTickCount);
    PatchImport(exe, "USER32.dll", "GetForegroundWindow", (void*)Hk_GetForegroundWindow);
    PatchImport(exe, "USER32.dll", "WaitMessage", (void*)Hk_WaitMessage);
    PatchImport(exe, "GDI32.dll", "GetDeviceCaps", (void*)Hk_GetDeviceCaps);
    PatchImport(exe, "USER32.dll", "ShowCursor", (void*)Hk_ShowCursor);
    PatchImport(exe, "GDI32.dll", "SetDIBitsToDevice", (void*)Hk_SetDIBitsToDevice);
}

extern "C" __attribute__((used)) const char g_marker[] = "MM6DX9-WRAPPER v9.85";

// MM6 reads its "-nomovie" flag (skip 3DO, JVC and intro videos) at 0x4A6B1F: mov eax,[0x6A5F64].
// Only touch it if this is exactly that exe.
static void SkipIntroFlag() {
    uint8_t* base = (uint8_t*)GetModuleHandleA(NULL);
    if (base != (uint8_t*)0x400000) return;
    const uint8_t sig[] = {0xA1, 0x64, 0x5F, 0x6A, 0x00};
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)0x4A6B1F, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) return;
    if (memcmp((void*)0x4A6B1F, sig, sizeof sig)) { Log("skip intro: unknown MM6.exe version, not patched"); return; }
    if (!VirtualQuery((void*)0x6A5F64, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT ||
        !(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE))) return;
    *(volatile DWORD*)0x6A5F64 = 1;
    Log("intro videos will be skipped");
}

static void MakeDpiAware(bool systemAware = false) {
    // Without this, Windows display scaling (125%/150%...) blurs and mis-sizes the game window.
    // 4.21, with GrayFace's patch: system aware - the window's frame then is the size GrayFace works out for it (per
    // monitor aware would scale the frame while AdjustWindowRect still gives 100% sizes), and RTX Remix (a separate,
    // DPI aware process) sees the same pixels as the game: at 125% the scaled window showed its picture shifted down
    // under a black band and cut off.
    HMODULE u = GetModuleHandleA("user32.dll");
    typedef BOOL(WINAPI * Ctx_t)(HANDLE);
    typedef BOOL(WINAPI * Aware_t)();
    if (Ctx_t f = (Ctx_t)GetProcAddress(u, "SetProcessDpiAwarenessContext"))
        if (f((HANDLE)(INT_PTR)(systemAware ? -2 /* SYSTEM_AWARE */ : -4 /* PER_MONITOR_AWARE_V2 */))) return;
    if (Aware_t f = (Aware_t)GetProcAddress(u, "SetProcessDPIAware")) f();
}


// 9.33: MM6 DX9's own patch made sure of by ddraw.dll itself - however the game is started (launch.exe, MM6.exe straight,
//  GOG Galaxy, a shortcut). ddraw.dll is loaded by MM6.exe before MM6.exe's own start code runs, and that code loads
//  the patch DLL named at 0x4C0E60 ("MM6patch.dll" in GrayFace's / GOG's MM6.exe). Here, before that:
//   - MM6DX9.dll (MM6 DX9's patch, carried inside ddraw.dll) is written next to MM6.exe when it is missing or different
//   - the name MM6.exe is about to load is turned into "MM6DX9.dll" in memory (launch.exe also changes it in the file)
//   - a GrayFace MM6patch.dll is moved aside (MM6patch.dll.grayface): MMExtension would otherwise load it by name and
//     its code would run in the game; an old MM6 DX9 copy under that name is deleted
const char* g_ownPatchNote = "not checked";
static void EnsureOwnPatch(HINSTANCE inst) {
    char* nm = (char*)0x4C0E60;
    if (IsBadReadPtr(nm, 13)) { g_ownPatchNote = "MM6.exe not as expected (no patch name at 0x4C0E60)"; return; }
    bool wantsGf = !memcmp(nm, "MM6patch.dll", 13), wantsOwn = !memcmp(nm, "MM6DX9.dll", 11);
    if (!wantsGf && !wantsOwn) {
        // 9.79: a plain MM6.exe (GOG's / the CD's, never patched by GrayFace's installer) has no patch loader at all -
        //  only the import name GetKeyState at 0x4C0E60 - and MM6 DX9's patch never ran: MM6DX9.dll is loaded from here then.
        if (!memcmp(nm, "GetKeyState", 12)) {   // (the plain exe has this import name there; GrayFace's installer writes its patch's name over it)
            char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH); char* sl = strrchr(exe, '\\'); if (sl) sl[1] = 0; else exe[0] = 0;
            std::string own = std::string(exe) + "MM6DX9.dll";
            g_ownPatchNote = LoadLibraryA(own.c_str()) ? "plain MM6.exe (no patch loader) - MM6DX9.dll loaded by ddraw.dll" : "plain MM6.exe (no patch loader) and MM6DX9.dll could not be loaded";
            return;
        }
        g_ownPatchNote = "MM6.exe not as expected (another patch name at 0x4C0E60)"; return; }
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH); char* sl = strrchr(exe, '\\'); if (sl) sl[1] = 0; else exe[0] = 0;
    std::string dir = exe, own = dir + "MM6DX9.dll", gf = dir + "MM6patch.dll";
    HRSRC r = FindResourceA(inst, MAKEINTRESOURCEA(201), MAKEINTRESOURCEA(10)); HGLOBAL g = r ? LoadResource(inst, r) : NULL;
    const char* data = g ? (const char*)LockResource(g) : nullptr; DWORD size = r ? SizeofResource(inst, r) : 0;
    bool have = false, wrote = false;
    if (data && size) {
        HANDLE h = CreateFileA(own.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD sz = GetFileSize(h, NULL), got = 0;
            if (sz == size) { std::vector<char> b(sz); have = ReadFile(h, b.data(), sz, &got, NULL) && got == sz && !memcmp(b.data(), data, sz); }
            CloseHandle(h);
        }
        if (!have) {
            std::string tmp = own + ".new";
            HANDLE w = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (w != INVALID_HANDLE_VALUE) {
                DWORD put = 0; BOOL ok = WriteFile(w, data, size, &put, NULL) && put == size; CloseHandle(w);
                SetFileAttributesA(own.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (ok && MoveFileExA(tmp.c_str(), own.c_str(), MOVEFILE_REPLACE_EXISTING)) have = wrote = true; else DeleteFileA(tmp.c_str());
            }
        }
    } else have = GetFileAttributesA(own.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!have) { g_ownPatchNote = "MM6DX9.dll could not be written next to MM6.exe (protected folder? run launch.exe once)"; return; }
    // 9.56: [General] PatchChoice = 1 (MM6 DX9's settings, "Game patch"): GrayFace's MM6patch.dll for comparing - put
    //  back from MM6patch.dll.grayface (a copy; the kept one stays) and MM6.exe pointed at it, in memory, for this start
    if (GetPrivateProfileIntA("General", "PatchChoice", 0, (dir + "MM6_DX9.ini").c_str()) == 1) {
        std::string keep = gf + ".grayface";
        if (GetFileAttributesA(keep.c_str()) != INVALID_FILE_ATTRIBUTES) { SetFileAttributesA(gf.c_str(), FILE_ATTRIBUTE_NORMAL); CopyFileA(keep.c_str(), gf.c_str(), FALSE); }
        bool gfThere = false; HANDLE h = CreateFileA(gf.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) { DWORD sz = GetFileSize(h, NULL), got = 0; if (sz && sz < (64u << 20)) { std::vector<char> b(sz); if (ReadFile(h, b.data(), sz, &got, NULL) && got == sz) { static const char m[] = "MM6DX9-OWNPATCH"; gfThere = std::search(b.begin(), b.end(), m, m + sizeof m - 1) == b.end(); } } CloseHandle(h); }
        if (gfThere) {
            DWORD old; if (VirtualProtect(nm, 13, PAGE_READWRITE, &old)) { memcpy(nm, "MM6patch.dll", 13); VirtualProtect(nm, 13, old, &old); }
            g_ownPatchNote = "GrayFace's MM6patch.dll in use for comparing ([General] PatchChoice = 1 - MM6 DX9's settings, Game patch)"; return;
        }
        g_ownPatchNote = "GrayFace's patch was chosen (PatchChoice = 1) but MM6patch.dll(.grayface) is not there - MM6 DX9's own is used";
    }
    if (wantsGf) { DWORD old; if (VirtualProtect(nm, 13, PAGE_READWRITE, &old)) { memcpy(nm, "MM6DX9.dll\0\0", 13); VirtualProtect(nm, 13, old, &old); } }
    const char* gfWhat = "";
    // 9.71: GrayFace's engine (MM6_DX9.ini [General] GrayFaceEngine, 1): his MM6patch.dll kept / put back next to MM6.exe -
    //  MM6DX9.dll loads it first and lets it run the game (see the patch). Not moved aside then.
    bool engine = false;   // (9.74: his DLL no longer used)
    if (engine) {
        auto isOurs = [](const std::string& f) { bool o = false; HANDLE h = CreateFileA(f.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (h != INVALID_HANDLE_VALUE) { DWORD sz = GetFileSize(h, NULL), got = 0; if (sz && sz < (64u << 20)) { std::vector<char> b(sz); if (ReadFile(h, b.data(), sz, &got, NULL) && got == sz) { static const char m[] = "MM6DX9-OWNPATCH"; o = std::search(b.begin(), b.end(), m, m + sizeof m - 1) != b.end(); } } CloseHandle(h); }
            return o; };
        std::string keep = gf + ".grayface";
        bool have = GetFileAttributesA(gf.c_str()) != INVALID_FILE_ATTRIBUTES && !isOurs(gf);
        if (!have && GetFileAttributesA(keep.c_str()) != INVALID_FILE_ATTRIBUTES && !isOurs(keep)) {
            SetFileAttributesA(gf.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileA(gf.c_str());
            have = CopyFileA(keep.c_str(), gf.c_str(), FALSE) != 0;
        }
        if (have) {
            static char note2[300];
            snprintf(note2, sizeof note2, "MM6DX9.dll %s; MM6.exe loads it; GrayFace's MM6patch.dll runs the game under it (GrayFaceEngine)", wrote ? "written next to MM6.exe" : "in place");
            g_ownPatchNote = note2; return;
        }
    }
    if (GetFileAttributesA(gf.c_str()) != INVALID_FILE_ATTRIBUTES) {
        bool ours = false; HANDLE h = CreateFileA(gf.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) { DWORD sz = GetFileSize(h, NULL), got = 0; if (sz && sz < (64u << 20)) { std::vector<char> b(sz); if (ReadFile(h, b.data(), sz, &got, NULL) && got == sz) { static const char m[] = "MM6DX9-OWNPATCH"; ours = std::search(b.begin(), b.end(), m, m + sizeof m - 1) != b.end(); } } CloseHandle(h); }
        SetFileAttributesA(gf.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (ours) gfWhat = DeleteFileA(gf.c_str()) ? "; the old MM6patch.dll (MM6 DX9's, from before) removed" : "; an old MM6patch.dll could not be removed";
        else gfWhat = MoveFileExA(gf.c_str(), (gf + ".grayface").c_str(), MOVEFILE_REPLACE_EXISTING) ? "; GrayFace's MM6patch.dll moved aside (MM6patch.dll.grayface)" : "; GrayFace's MM6patch.dll could NOT be moved aside";
    }
    static char note[300];
    snprintf(note, sizeof note, "MM6DX9.dll %s; MM6.exe %s%s", wrote ? "written next to MM6.exe" : "in place", wantsGf ? "pointed at it (in memory - launch.exe changes the file too)" : "loads it", gfWhat);
    g_ownPatchNote = note;
}
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        Crash_Install();                                  // 4.79: MM6_DX9_crash.log
        EnsureOwnPatch(inst);                             // (9.33)
        g_companion = Companion_Detect();
        Log("%s - %s mode", g_marker, g_companion ? "companion (MM6 DX9's patch found)" : "DX9 renderer");
        Cfg_Load();
        if (g_companion) {
            // Nothing in the game is hooked; the patch keeps doing display, window and mouse.
            MakeDpiAware(true);
            Companion_Start();
        } else {
            MakeDpiAware();
            if (g_cfg.skipIntro) SkipIntroFlag();
            Hooks_Install();
        }
        Log("MM6 DX9 patch: %s", g_ownPatchNote);
        Log("MM6 DX9 loaded");
    } else if (reason == DLL_PROCESS_DETACH) {
        ClipCursor(NULL);
    }
    return TRUE;
}
