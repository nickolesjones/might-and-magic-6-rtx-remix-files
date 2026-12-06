// MM6_DX9_render.log - always written (companion mode): why the picture looks the way it does.
// A header with the settings and files that matter, then every 2 seconds - when something happened - one line per
// path a frame can take: the Graphics Enhancer's frames (GDI calls taken over or not, and why), how they were shown
// (Direct3D 9 / RTX Remix / GDI), the GPU world (keyed frames, drawn or not and why, triangles, sprites, camera).
// Repeated identical events are written once. The file restarts with every game start and stops growing at 4 MB.
#include "common.h"
#include <stdarg.h>
#include <string.h>

extern "C" const char g_marker[];
DiagCounters g_diag;
static FILE* df = nullptr;
static bool dfTried = false;
static long dfSize = 0;
static DWORD t0 = 0;

static bool Open() {
    if (df) return true;
    if (dfTried || !g_companion) return false;
    dfTried = true;
    df = fopen((ExeDirPath() + "MM6_DX9_render.log").c_str(), "w");
    if (!df) return false;
    t0 = GetTickCount();
    return true;
}
static void Line(const char* s) {
    Crash_Note(s);
    if (!Open() || dfSize > 4 * 1024 * 1024) return;
    DWORD t = GetTickCount() - t0;
    dfSize += fprintf(df, "[%5lu.%03lu] %s\n", (unsigned long)(t / 1000), (unsigned long)(t % 1000), s);
    fflush(df);
}
void Diag(const char* fmt, ...) {
    char b[600];
    va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    static char last[600];
    if (!strcmp(b, last)) return;                     // the same event again: once is enough
    strcpy(last, b);
    Line(b);
}
void Diag_Fail(int which, const char* why) {          // a reason, kept for the next summary (the newest wins)
    if (which < 0 || which >= DIAG_REASONS) return;
    strncpy(g_diag.why[which], why, sizeof g_diag.why[which] - 1);
    g_diag.why[which][sizeof g_diag.why[which] - 1] = 0;
}
static bool Exists(const std::string& p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

void Diag_Start() {
    if (!Open()) return;
    const Config& c = g_cfg;
    std::string d = ExeDirPath();
    Line("MM6 DX9 render log - why the picture looks the way it does (written every game start; see the end of the file)");
    Diag("version: %s", g_marker);
    {   // 5.12: how much memory the game may use (a 32-bit program: 2 GB, or 4 GB with the Large Address Aware flag)
        const uint8_t* b = (const uint8_t*)GetModuleHandleA(NULL);
        const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew);
        MEMORYSTATUSEX ms; ms.dwLength = sizeof ms; GlobalMemoryStatusEx(&ms);
        Diag("memory: MM6.exe Large Address Aware %s - the game may use %u MB (the most a 32-bit program can have is 4096)",
             (nt->FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) ? "ON" : "OFF (run launch.exe)", (unsigned)(ms.ullTotalVirtual >> 20));
    }
    Diag("render resolution: %s", c.renderH ? (std::to_string(c.renderH) + " lines, scaled to the screen").c_str() : "fit to screen");
    Diag("mode: %s | GPU world (3D world on graphics card): %s | window/full screen setting: %s | resolution: %s",
         c.dx9Output == 2 ? "RTX (RTX Remix)" : "Normal (Direct3D 9)", c.gpuWorld ? "on" : "off",
         c.compFull < 0 ? "as the game was" : c.compFull ? "full screen" : "window",
         c.resW > 0 ? (std::to_string(c.resW) + "x" + std::to_string(c.resH)).c_str() : "desktop");
    Diag("files: dxwrapper.dll %s, d3d9.dll next to MM6.exe (RTX Remix) %s, .trex %s, Data\\BITMAPS.LOD %s, Data\\SPRITES.LOD %s, "
         "enhancer Full HD script %s, bridge script %s",
         Exists(d + "dxwrapper.dll") ? "yes" : "NO", Exists(d + "d3d9.dll") ? "yes" : "no", Exists(d + ".trex") ? "yes" : "no",
         Exists(d + "Data\\BITMAPS.LOD") ? "yes" : "NO", Exists(d + "Data\\SPRITES.LOD") ? "yes" : "NO",
         Exists(d + "Scripts\\Modules\\MM6GE_57_FullHD.lua") ? "yes" : "NO", Exists(d + "Scripts\\General\\MM6DX9Bridge.lua") ? "yes" : "NO");
    if (c.dx9Output == 2 && !Exists(d + "d3d9.dll")) Diag("PROBLEM: RTX mode, but RTX Remix's d3d9.dll is not next to MM6.exe");
    if (c.dx9Output == 2) {
        std::string t; if (FILE* f = fopen((d + "rtx.conf").c_str(), "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) t.append(b, n); fclose(f); }
        Diag("rtx.conf: %s; rtx.preTransformedVerticesIsUI %s; rtx.skyAutoDetect %s; rtx.fallbackLightMode %s", t.empty() ? "none" : "found",
             t.find("rtx.preTransformedVerticesIsUI = True") != std::string::npos ? "True" : "NOT True (no HUD over the RTX world - start with launch.exe)",
             t.find("rtx.skyAutoDetect = 1") != std::string::npos ? "1 (the sky dome's own camera)" : t.find("rtx.skyAutoDetect = 2") != std::string::npos ? "2" : "off",
             t.find("rtx.fallbackLightMode") != std::string::npos ? "set" : "not set");
        if (c.gpuWorld) Diag("RTX mode + GPU world: RTX Remix path-traces the 3D world itself - a dark world means no light / sky in Remix, not a missing picture");
        // 6.44: RTX Remix's settings as they are (rtx.conf and user.conf), for finding what it does with the picture
        for (const char* cf : {"rtx.conf", "user.conf"}) {
            std::string u; if (FILE* f = fopen((d + cf).c_str(), "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) u.append(b, n); fclose(f); }
            size_t p = 0; int lines = 0;
            while (p < u.size() && lines < 200) {
                size_t e = u.find('\n', p); if (e == std::string::npos) e = u.size();
                std::string l = u.substr(p, e - p); while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                if (!l.empty() && l[0] != '#') { Diag("%s: %.300s", cf, l.c_str()); lines++; }
                p = e + 1;
            }
        }
    }
    if (!Exists(d + "dxwrapper.dll")) Diag("PROBLEM: dxwrapper.dll is missing - run launch.exe (it installs it); the game falls back to Windows' DirectDraw");
    Line("--- every 2 s while something happens: what came in, what was shown, and why not ---");
}

static void Reason(std::string& s, int which, const char* label) {
    if (g_diag.why[which][0]) { s += "; "; s += label; s += ": "; s += g_diag.why[which]; g_diag.why[which][0] = 0; }
}
void Diag_Tick() {
    static DWORD last = 0; DWORD now = GetTickCount();
    if (now - last < 2000) return;
    last = now;
    DiagCounters& k = g_diag;
    int any = k.geBlit + k.geBars + k.geOther + k.notOurs + k.shownD3D + k.shownRemix + k.toGdi + k.keyCalls + k.keyRefused
            + k.keyedFrames + k.worldDrawn + k.worldFailed + k.grayFace;
    for (int i = 0; i < DIAG_REASONS; i++) any += k.why[i][0] != 0;
    if (!any) return;
    char b[700];
    snprintf(b, sizeof b, "enhancer frames in: %d (bar clears %d, other GDI %d, not for the game window %d) | shown: Direct3D 9 %d, RTX Remix %d, "
             "left to GDI %d | last frame %dx%d %d-bit",
             k.geBlit, k.geBars, k.geOther, k.notOurs, k.shownD3D, k.shownRemix, k.toGdi, k.lastW, k.lastH, k.lastBpp);
    std::string s = b;
    Reason(s, DR_GDI, "why GDI");
    Line(s.c_str());
    if (Gfx_Ready() && Gfx_Get(6) == 1)
        Line("PROBLEM: the Graphics Enhancer's OpenGL renderer is ON - its frames go to its own OpenGL window, past Direct3D 9 / RTX Remix (the bridge script switches it off)");
    if (k.keyCalls > 0 && k.geBlit == 0 && k.grayFace == 0 && k.shownRemix == 0)
        Line("PROBLEM: the game is running (key requests) but no frame reached Direct3D 9 - the enhancer shows them some other way (OpenGL?)");
    if (g_cfg.gpuWorld) {
        snprintf(b, sizeof b, "GPU world: key requests %d (refused %d), keyed frames %d, world drawn %d, not drawn %d | %d triangles, %d sprites, "
                 "%d textures | camera %.0f %.0f %.0f yaw %.0f pitch %.0f focal %.0f",
                 k.keyCalls, k.keyRefused, k.keyedFrames, k.worldDrawn, k.worldFailed, k.tris, k.sprites, k.textures,
                 k.camX, k.camY, k.camZ, k.yawDeg, k.pitchDeg, k.focal);
        s = b;
        Reason(s, DR_KEY, "why no key");
        Reason(s, DR_WORLD, "why not drawn");
        if (k.keyCalls == 0 && k.geBlit > 0) s += "; NOTE: the bridge script never asked for the key - is Scripts\\General\\MM6DX9Bridge.lua running and the enhancer's MM6GE_57_FullHD.lua patched (launch.exe does both)? Is Full HD on?";
        Line(s.c_str());
    }
    if (k.grayFace) { snprintf(b, sizeof b, "MM6 / GrayFace 640x480 frames (Full HD off, menus, videos): %d - shown by DxWrapper%s", k.grayFace, g_cfg.dx9Output == 2 ? " into RTX Remix" : ""); Line(b); }
    char why[DIAG_REASONS][160]; memcpy(why, k.why, sizeof why);
    memset(&k, 0, sizeof k);
    (void)why;
}
