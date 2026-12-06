// Monitors and display modes: which screen the game goes on, and the resolution / refresh rate it uses there.
// Shared by both modes: the DX9 renderer (window placement, adapter) and companion mode (GrayFace's window).
#include "common.h"
#include <algorithm>

static BOOL CALLBACK MonProc(HMONITOR h, HDC, LPRECT, LPARAM lp) {
    auto* v = (std::vector<MonDesc>*)lp;
    MONITORINFOEXA mi; mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(h, &mi)) return TRUE;
    MonDesc d; d.h = h; d.rc = mi.rcMonitor; d.work = mi.rcWork; d.dev = mi.szDevice; d.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    v->push_back(d);
    return TRUE;
}
// Primary first, the others left to right (the order Windows' display settings use, roughly).
std::vector<MonDesc> Disp_Monitors() {
    std::vector<MonDesc> v;
    EnumDisplayMonitors(NULL, NULL, MonProc, (LPARAM)&v);
    std::stable_sort(v.begin(), v.end(), [](const MonDesc& a, const MonDesc& b) {
        if (a.primary != b.primary) return a.primary;
        return a.rc.left != b.rc.left ? a.rc.left < b.rc.left : a.rc.top < b.rc.top;
    });
    return v;
}
// The chosen monitor (g_cfg.monitor, 0 = primary); falls back to the primary one when that screen is gone.
MonDesc Disp_Target() {
    std::vector<MonDesc> v = Disp_Monitors();
    if (v.empty()) { MonDesc d; d.h = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY); MONITORINFO mi = {sizeof mi}; GetMonitorInfoA(d.h, &mi); d.rc = mi.rcMonitor; d.work = mi.rcWork; d.primary = true; return d; }
    int i = g_cfg.monitor; if (i < 0 || i >= (int)v.size()) i = 0;
    return v[i];
}
std::string Disp_MonitorLabel(int idx) {
    std::vector<MonDesc> v = Disp_Monitors();
    if (idx < 0 || idx >= (int)v.size()) idx = 0;
    if (v.empty()) return "Main display";
    const MonDesc& d = v[idx];
    DEVMODEA dm = {}; dm.dmSize = sizeof dm;
    int w = d.rc.right - d.rc.left, h = d.rc.bottom - d.rc.top, hz = 0;
    if (EnumDisplaySettingsA(d.dev.c_str(), ENUM_CURRENT_SETTINGS, &dm)) { w = dm.dmPelsWidth; h = dm.dmPelsHeight; hz = dm.dmDisplayFrequency; }
    char b[96]; snprintf(b, sizeof b, "Display %d%s  %d x %d%s", idx + 1, d.primary ? " (main)" : "", w, h, hz > 1 ? (" " + std::to_string(hz) + " Hz").c_str() : "");
    return b;
}
// The modes of a monitor (32-bit colour, at least 640x480), largest first, each size / refresh rate once.
std::vector<DispMode> Disp_Modes(const std::string& dev) {
    std::vector<DispMode> v;
    DEVMODEA dm = {}; dm.dmSize = sizeof dm;
    // EDS_RAWMODE: also the modes the display's own list leaves out (640x480 on most flat panels) - the graphics card
    // scales them; in RTX mode the size is used for the picture even where the display mode itself cannot be set
    for (DWORD i = 0; EnumDisplaySettingsExA(dev.empty() ? NULL : dev.c_str(), i, &dm, EDS_RAWMODE); i++) {
        if (dm.dmBitsPerPel != 32 || dm.dmPelsWidth < 640 || dm.dmPelsHeight < 480) continue;
        // (4.5: modes Windows lists only with a scaling variant - often 640x480 and other small ones - count too; each
        //  size / rate is listed once below)
        DispMode m = {(int)dm.dmPelsWidth, (int)dm.dmPelsHeight, (int)dm.dmDisplayFrequency};
        bool dup = false; for (auto& o : v) if (o.w == m.w && o.h == m.h && o.hz == m.hz) dup = true;
        if (!dup) v.push_back(m);
    }
    std::sort(v.begin(), v.end(), [](const DispMode& a, const DispMode& b) {
        return a.w != b.w ? a.w > b.w : a.h != b.h ? a.h > b.h : a.hz > b.hz;
    });
    return v;
}
// Switches a monitor to w x h @ hz for this program only (Windows puts the desktop mode back when the game exits).
static std::string changedDev;
bool Disp_SetMode(const std::string& dev, int w, int h, int hz) {
    if (hz <= 1) for (auto& m : Disp_Modes(dev)) if (m.w == w && m.h == h && m.hz > hz) hz = m.hz;   // no rate chosen: the highest
    DEVMODEA dm = {}; dm.dmSize = sizeof dm;
    dm.dmPelsWidth = w; dm.dmPelsHeight = h; dm.dmBitsPerPel = 32;
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    if (hz > 1) { dm.dmDisplayFrequency = hz; dm.dmFields |= DM_DISPLAYFREQUENCY; }
    LONG r = ChangeDisplaySettingsExA(dev.empty() ? NULL : dev.c_str(), &dm, NULL, CDS_FULLSCREEN, NULL);
    Log("display mode %s -> %dx%d@%d: %ld", dev.c_str(), w, h, hz, r);
    if (r == DISP_CHANGE_SUCCESSFUL) { changedDev = dev; return true; }
    return false;
}
void Disp_RestoreMode() {
    if (changedDev.empty()) return;
    ChangeDisplaySettingsExA(changedDev.c_str(), NULL, NULL, 0, NULL);
    Log("display mode of %s restored", changedDev.c_str());
    changedDev.clear();
}
bool Disp_ModeChanged() { return !changedDev.empty(); }
// Current mode of a monitor.
DispMode Disp_Current(const std::string& dev) {
    DEVMODEA dm = {}; dm.dmSize = sizeof dm; DispMode m = {0, 0, 0};
    if (EnumDisplaySettingsA(dev.empty() ? NULL : dev.c_str(), ENUM_CURRENT_SETTINGS, &dm)) m = DispMode{(int)dm.dmPelsWidth, (int)dm.dmPelsHeight, (int)dm.dmDisplayFrequency};
    return m;
}

// Shape of the enhancer's 3D world for this start (MM6DX9Bridge.cfg WorldWidth / WorldHeight, written by launch.exe).
// The game window keeps this shape, so the enhancer's interface and MM6's click areas stay on top of each other.
double Disp_WorldRatio() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* sl = strrchr(p, '\\'); if (sl) sl[1] = 0; else p[0] = 0;
    FILE* f = fopen((std::string(p) + "MM6DX9Bridge.cfg").c_str(), "r");
    int w = 0, h = 0; char line[128];
    if (f) {
        while (fgets(line, sizeof line, f)) { sscanf(line, " WorldWidth = %d", &w); sscanf(line, " WorldHeight = %d", &h); }
        fclose(f);
    }
    return (w >= 640 && h >= 480) ? (double)w / h : 16.0 / 9.0;
}
// Default window: the biggest one of the world's shape that fits the display's work area with the frame.
// (4.18: "Fit to screen" - exactly as big as the work area allows, not the next size from a list)
// The window frame's real size (title bar + borders at the current display scaling; 4.21 - a fixed 16 x 40 was too
// little at 125% / 150%, the window then reached below the screen and the bottom of the picture was cut off)
void Disp_FrameSize(int& fw, int& fh) {
    RECT r = {0, 0, 640, 480};
    if (!AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0)) { fw = 16; fh = 40; return; }
    fw = (r.right - r.left) - 640; fh = (r.bottom - r.top) - 480;
    if (fw < 0 || fw > 200) fw = 16;
    if (fh < 0 || fh > 300) fh = 40;
}
void Disp_WorkClient(const MonDesc& m, int& aw, int& ah) {
    int fw, fh; Disp_FrameSize(fw, fh);
    aw = m.work.right - m.work.left - fw; ah = m.work.bottom - m.work.top - fh;
}
void Disp_AutoWindow(const MonDesc& m, int& w, int& h) {
    double r = Disp_WorldRatio();
    int aw, ah; Disp_WorkClient(m, aw, ah);
    h = ah & ~1; w = ((int)(h * r) / 8) * 8;
    if (w > aw) { w = (aw / 8) * 8; h = ((int)(w / r)) & ~1; }
    if (h < 480) { h = 480; w = ((int)(480 * r + 4) / 8) * 8; }
}
