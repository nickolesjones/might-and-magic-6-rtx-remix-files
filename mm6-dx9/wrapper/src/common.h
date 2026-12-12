// MM6 DX9 - DirectDraw -> Direct3D 9 wrapper with controller & keyboard remapping
#pragma once
#define WIN32_LEAN_AND_MEAN
#ifndef DIRECTDRAW_VERSION
#define DIRECTDRAW_VERSION 0x0700
#endif
#include <windows.h>
#include <ddraw.h>
#include <d3d9.h>
#include <stdint.h>
#include <string>
#include <vector>

// ---------------------------------------------------------------- config
enum PadInput {
    PI_A, PI_B, PI_X, PI_Y, PI_LB, PI_RB, PI_LT, PI_RT, PI_BACK, PI_START,
    PI_L3, PI_R3, PI_DUP, PI_DDOWN, PI_DLEFT, PI_DRIGHT,
    PI_LSUP, PI_LSDOWN, PI_LSLEFT, PI_LSRIGHT,
    PI_COUNT
};

// Binding codes: 1..255 = virtual key, specials below, 0 = none
enum BindCode : uint16_t {
    BC_NONE = 0,
    BC_LCLICK = 0x100, BC_RCLICK, BC_MCLICK, BC_MENU, BC_WHEELUP, BC_WHEELDOWN, BC_PAUSE,
    BC_SNAPUP, BC_SNAPDOWN, BC_SNAPLEFT, BC_SNAPRIGHT,   // jump the cursor to the next clickable thing
    BC_INVENTORY,                                        // 4.73: the character screen's inventory (GrayFace's InventoryKey)
    BC_CANCEL,                                           // 4.75: Escape only where there is something to close / cancel
    BC_GAMEMENU,                                         // 4.75: MM6's game menu (Escape in the game view)
    BC_RAWKEY = 0x200,   // 0x200 | vk: this exact keyboard key, no translation
};

struct GameAction { const char* name; uint8_t vk; };
extern const GameAction g_actions[];
extern const int g_numActions;
extern const char* g_padNames[PI_COUNT];
extern const char* g_padShort[PI_COUNT];
enum { NUM_COMBOS = 8, COMBO_UNUSED = 0xFF };

struct Config {
    int fullscreen, scale, shape, filter, vsync, softCursor;   // shape: 0 = 4:3, 1 = fill monitor, 2 = integer 4:3
    int resW, resH;               // 0 = monitor native (borderless), else true fullscreen display mode
    int refresh;                  // refresh rate (Hz) for that mode, 0 = default
    int monitor;                  // 0 = main display, n = the (n+1)th display (Disp_Monitors order)
    int winW, winH;               // companion mode: game window client size (0 = auto); launch.exe writes it to MM6.ini
    int aspect;                   // companion: 3D world aspect ratio 0 = like the screen, 1 4:3, 2 16:10, 3 16:9, 4 21:9, 5 32:9
    int stretch;                  // companion: 1 = stretch 4:3 pictures (GrayFace) to fill the screen, no black bars
    int compFull;                 // companion mode: -1 = leave GrayFace's window / full screen state alone, 0 = window, 1 = full screen
    // filter: 0 = sharp pixels, 1 = soft, 2 = crisp HD (sharp bilinear), 3 = smooth HD (Scale2x/4x)
    int controllerOn, cursorSpeed, deadzone, remapOn, skipIntro, pauseInMenus, snapDpad, snapMagnet, dx9Output;
    int gpuDraw;                  // companion, Direct3D 9 output: 1 = the enhancer still draws its HD world on the graphics card
                                  // (OpenGL: texture smoothing, edge smoothing and effects on the card), 0 = Direct3D 9 only
    int hiHz;                     // companion: 1 = the display runs at its highest refresh rate while the game runs
    int hdGpu;                    // companion: the enhancer's Full HD world drawn on the graphics card (Direct3D 9), not by MM6 on the CPU
    int realSky, realWater;       // 4.91
    int realTrees;                // 4.92
    int realWeather;              // 4.93
    int texCompress, texDiskCache, tessellate;   // 5.14: DXT textures, their disk cache, smooth (tessellated) ground
    int realGrass;                // 4.89: grass as 3D blades
    int sprites3D;                // 4.88: decorations as solid shapes made from their pictures
    int sprites3DAll;             // 5.82: monsters, people, items and spells too (each picture a body facing the eye)
    int steadySprites;            // 4.88: sprites face the eye's position, not its direction
    int rtxStillGrass;            // 4.83: RTX - grass as still crossed tufts (no turning with the camera, no wind poses)
    int lookSmooth;               // 4.82: RTX - looking around eased over this many ms (0 off)
    int rtxPickEvery;             // 4.81: RTX - MM6's picking buffer made every n-th frame (3)
    int smoothMenus;              // 4.79: RTX - the last picture fades out when the game view / a menu changes
    int hudStyle;                 // 4.65: the enhancer's Kodex screens in MM6 DX9's style (blue glass behind menus in RTX)
    int rtxMenuWorld;             // RTX Remix output: 1 = the path-traced world stays visible behind the enhancer's menus
    int gpuWorld;                 // companion, Direct3D 9 / RTX Remix output: 1 = the 3D world is drawn on the graphics card
    int renderH;                  // companion: lines the picture is drawn with, 0 = fit to the screen / window (480 ... 2160)
    int ownHud;                   // 4.87: MM6 DX9's own in-game HUD drawn into the picture (no old HUD under it)
    int hudNew;                   // companion: 1 = MM6 DX9's own HUD over the enhancer's (4.50)
    int charNew;                  // companion: 1 = MM6 DX9's own character screen replaces MM6's / the enhancer's (4.49)
    int escNewMenu;               // companion: 1 = Esc in the game view opens MM6 DX9's own game menu (4.48), 0 = MM6's / the enhancer's
    uint16_t pad[PI_COUNT];
    uint16_t pad2[PI_COUNT];      // second action: a press does both
    struct Combo { uint8_t mod, btn; uint16_t code; } combos[8];   // hold mod + press btn -> code (mod 0xFF = unused)
    uint8_t keyPhys[64];          // physical key for each action (index = action)
};
extern Config g_cfg;
void Cfg_Defaults();
void Cfg_Load();
void Cfg_Save();
void Cfg_ExportControls();
void Cfg_RebuildKeymap();
extern uint8_t g_keymap[256];                  // physical -> logical (0 = swallow)
extern std::vector<uint8_t> g_keyrev[256];     // logical -> physicals
std::string KeyName(int vk);
std::string BindName(uint16_t code);

// ---------------------------------------------------------------- display mode / window
extern HWND  g_hwnd;
extern DWORD g_modeW, g_modeH, g_modeBpp;
void Win_Attach(HWND h);
void Win_ApplyMode();
void Win_ApplyGeometry();        // window placement only (no device reset)
RECT Win_GameRect();                       // area (client coords) the game image occupies
void Win_ClientToVirtual(POINT& p);
void Win_VirtualToClient(POINT& p);
void Win_MoveCursorBy(float dx, float dy); // in virtual pixels
void Win_PostClick(int button, bool down);
void Win_UpdateClip();
void Hooks_Install();

// real (unhooked) API pointers
extern BOOL (WINAPI* Real_GetCursorPos)(LPPOINT);
extern BOOL (WINAPI* Real_SetCursorPos)(int, int);
extern SHORT(WINAPI* Real_GetAsyncKeyState)(int);
extern BOOL (WINAPI* Real_PeekMessageA)(LPMSG, HWND, UINT, UINT, UINT);

// ---------------------------------------------------------------- ddraw objects
struct DDSurf;
struct DDPal;
DDSurf* DD_Primary();
void Present_MarkDirty(bool force);
void Frame_Tick();        // called every game loop iteration (PeekMessage)

// ---------------------------------------------------------------- renderer
struct PresentSource {
    const uint8_t* bits; int w, h, pitch, bpp;
    const PALETTEENTRY* pal;
    bool changed;      // false: only the cursor/menu moved, reuse the uploaded frame
};
bool R_Present(const PresentSource& src);
void R_RequestReset();
void R_ListModes(std::vector<std::pair<int, int>>& out);

// ---------------------------------------------------------------- controller
void Pad_Poll();
void Pad_ReleaseAll();
bool Pad_IsHeld(int vk);
void Pad_TapKey(int vk);         // press + release a game key
bool Pad_Connected();
bool Pad_InUse();                 // 4.69: a controller is connected and was the last thing used (else keyboard & mouse)
void Input_KeyboardMouseUsed();   // 4.69: real keyboard / mouse input (not ours)

// ---------------------------------------------------------------- overlay menu
bool Menu_IsOpen();
void Menu_Open();                // settings
void Menu_OpenPause();           // pause hub
void Menu_OpenGame();            // 4.48: MM6 DX9's own game menu (Esc)
void Menu_OpenGraphics();        // 4.48: MM6 DX9's Graphics Enhancer settings (F9)
std::string Menu_SettingsList();   // 5.71: MM6 DX9's settings for the enhancer's game menu
void Menu_SettingsStep(int id, int dir);
int Gfx_Screen();
bool Gfx_PointAtLoot();
int GpuWorld_Toggle();            // 5.74: the 3D world on the graphics card on / off while the game runs
int Gfx_CharTab();
int Gfx_TargetMode();           // 4.75: 1 while a spell / item looks for its target in the game view              // 4.74: the character screen's tab (100 stats, 101 skills, 103 inventory, 102 awards)                // MM6's Game.CurrentScreen as the bridge script last wrote it (-1 unknown)
void Gfx_NativeAction(int a);    // 4.48: the bridge script fires MM6's game-menu action a once MM6's game menu is up
void Menu_Tick();
void Menu_Close();
void Menu_Toggle();
void Menu_Key(int vk);                    // keyboard while open
void Menu_Mouse(UINT msg, int vx, int vy, int wheel);
void Menu_PadNav(int action);             // see MenuNav
enum MenuNav { MN_UP, MN_DOWN, MN_LEFT, MN_RIGHT, MN_ACCEPT, MN_BACK, MN_TABPREV, MN_TABNEXT, MN_RESET, MN_ALT, MN_HEROPREV, MN_HERONEXT, MN_L3, MN_R3 };
// returns non-null BGRA buffer (MENU_W x MENU_H) when menu needs drawing; sets *dirty when changed
const uint32_t* Menu_Pixels(bool* dirty);
enum { MENU_W = 1280, MENU_H = 960 };

extern int g_gameCursorCount;   // MM6's own ShowCursor balance (hidden while < 0)
void Win_Watchdog();
bool Win_AppActive();            // the foreground window belongs to this process
void Win_KeepGameActive();
void Pause_Loop();               // runs while an overlay is open: the game is frozen
// companion mode (GrayFace patch installed): pass-through DirectDraw, input & overlay on own thread
extern bool g_companion;
bool Companion_Detect();
void Companion_Start();
void Companion_OnMenuOpen();
void Companion_OnMenuClose();
void Companion_Invalidate();
bool Gfx_Ready();
bool Gfx_Alive();
bool GePresent_NoGe();
bool GePresent_NoGeFull();   // 7.75: the game view over the whole window (no enhancer)
void GpuWorld_SetFullView(bool on, float xFix, const RECT& gf, int cw, int ch);   // 7.74: the bridge script running (with or without the enhancer)
int Snap_Screen();             // MM6 screen (0 = game view) while snapping targets are available, else -1
bool Snap_Dir(int dir);         // 0 up, 1 down, 2 left, 3 right
void Snap_Magnet(float radius); // game pixels
std::string Gfx_Diagnosis();
bool Companion_DX9Active();
bool Companion_RemixPresent();
void PatchImport(HMODULE mod, const char* dllName, const char* fn, void* hook);
void GePresent_Tick();                    // companion: hooks the Graphics Enhancer's GDI output into Direct3D 9
int GePresent_MovieFrame(uint32_t smk, uint32_t buf);
bool GePresent_Active();
bool GePresent_NoGeBox(RECT& r);        // 7.60: where MM6's own frame is shown without the enhancer (false: not now)
int GePresent_FrameAge();                // ms since the enhancer's own frame was last shown by us (large = none)
void GePresent_HookRemix(HMODULE d3d9);
// gpuworld.cpp: the 3D world as Direct3D 9 geometry
bool GpuWorld_Enabled();
// 4.49: a picture of MM6's icons.lod (items, class emblems) for the menus: 32-bit, see-through = 0 (any thread but one)
bool GpuWorld_IconPixels(const std::string& name, std::vector<uint32_t>& px, int& w, int& h);
bool GpuWorld_IconFile(const std::string& name, std::string& out);
// 4.49: the character screen's data from the bridge script (text, see menu.cpp); seq changes with every new copy
bool Gfx_CharData(std::string& out, int& seq, int& tab, int& player);
bool Gfx_HouseData(std::string& out, int& seq);
void Gfx_CharWant(int on);
void Menu_CharWatch();
bool Companion_CursorGame(int& gx, int& gy);
int LoadGame_ButtonAt(int x, int y);             // 6.73: the main menu's Load Game: 164 tick / 166 cross at a 640x480 place, else -1
void LoadGame_Request(int what, const char* who);
bool Numpad_Active(); void Numpad_Pad(int what);   // 6.92: the number pad for MM6's number entry
bool SaveDel_Active(); void SaveDel_Open(const char* who); bool SaveDel_Key(int vk);   // 6.77: deleting saved games // 1 load the chosen game, 2 back    // 6.68: the cursor in MM6's 640x480 picture
bool Gfx_HudData(std::string& out, int& seq);
bool Gfx_Weather(float& cloud, float& rain, float& storm, int& mode, bool& roof, bool& flash);   // 4.93
void Gfx_HudWant(int on);
int Gfx_Command(int op, int player, int a, int b, int c, const int* sizes16);   // returns its sequence number
bool Gfx_CommandResult(int seq, int& code);
void Hud_Tick();
void Stat_Frame();                // 7.24: a frame shown (for the in-game statistics)
int Stats_Mode();                 // 7.24: in-game statistics 0 off, 1 compact, 2 full ([Display] Stats)
void Stats_Step(int dir);
int PerfLog_Get();                // 7.41: the performance log (MM6_DX9_perf.log) on / off
void PerfLog_Toggle();                 // 4.50: MM6 DX9's own HUD (hud.cpp), companion thread
bool Hud_Shown();
bool Hud_Mouse(HWND h, UINT m, LPARAM l);   // 4.87: a click on MM6 DX9's HUD (true: taken, goes no further)
void Hud_MaskRow(uint32_t* row, int y, int W, int H);   // see-through where the HUD covers the enhancer's (keyed frames)
void Menu_OpenCharFromHud(int hero);
extern bool g_menuNoPause;
bool GpuWorld_Draw(struct IDirect3DDevice9* d, int vx, int vy, int vw, int vh, int fw, int fh);
void GpuWorld_SetExtend(float l, float t, float r, float b);   // 4.98
void GpuWorld_SkyFirst(struct IDirect3DDevice9* d);
bool GpuWorld_TakeKeyed(int w, int h);
void GpuWorld_KeyNoGE(int w, int h);
int GpuWorld_MenuKeyRow(const void* src, int bpp, uint32_t* d, int n);
void GpuWorld_ConvertRow(const void* s, int bpp, uint32_t* d, int n);
int  GpuWorld_HeldRefs(struct IDirect3DDevice9* d);
void GpuWorld_ReleaseFor(struct IDirect3DDevice9* d);
void GpuWorld_KeyFromShared(int32_t buf, int32_t w, int32_t h, int32_t pitch);
void GpuWorld_Snapshot(struct IDirect3DDevice9* d, struct IDirect3DSurface9* src, int x0, int y0, int x1, int y1);
void GpuWorld_PasteShot(int32_t buf, int32_t w, int32_t h, int32_t pitch);
void GpuWorld_ReleaseShot();
void GpuWorld_Unkey();
bool GpuWorld_HDOn();
bool GpuWorld_HDWorld(int w, int h, int pitch, uint32_t colBuf, uint32_t refBuf);
bool GpuWorld_SkyPrepare(int fw, int fh);                 // 5.95: RTX - the painted sky for this frame
bool GpuWorld_SkyImage(const uint32_t** px, int* w, int* h, unsigned* serial);   // 5.97: ... where it shows (6.03: a mask)
struct IDirect3DDevice9; struct IDirect3DTexture9;
bool GpuWorld_DrawSkyScreen(IDirect3DDevice9* d, IDirect3DTexture9* mask, float fx0, float fy0, float fx1, float fy1);   // 6.03
std::string ExeDirPath();
// 8.85: a Graphics Enhancer file that was in Data\ - there, else where the launcher keeps it once the Enhancer is retired
//  (MM6_DX9_Assets\Enhancer\, the same name)
// 8.99: MM6 DX9's own look - sounds, HUD pictures and the rest made for MM6 DX9 itself (free to share), in the
//  MM6_DX9_Data folder next to MM6.exe; used before anything of the Graphics Enhancer's. MM6_DX9.ini [General]
//  EnhancerLook = 1: the Enhancer's copies (MM6_DX9_Assets) first again. "" when there is no own file of that name.
inline bool EnhancerLookFirst() {
    static int v = -1; if (v < 0) v = GetPrivateProfileIntA("General", "EnhancerLook", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    return v == 1;
}
inline std::string OwnData(const std::string& sub, const std::string& name) {
    std::string a = ExeDirPath() + "MM6_DX9_Data\\" + sub + "\\" + name;
    if (GetFileAttributesA(a.c_str()) == INVALID_FILE_ATTRIBUTES) return "";
    if (EnhancerLookFirst()) { std::string b = ExeDirPath() + "MM6_DX9_Assets\\" + sub + "\\" + name; if (GetFileAttributesA(b.c_str()) != INVALID_FILE_ATTRIBUTES) return b; }
    return a;
}
inline std::string GeData(const std::string& file) {
    std::string a = ExeDirPath() + "Data\\" + file;
    if (GetFileAttributesA(a.c_str()) != INVALID_FILE_ATTRIBUTES) return a;
    return ExeDirPath() + "MM6_DX9_Assets\\Enhancer\\" + file;
}
// diag.cpp: MM6_DX9_render.log (always written in companion mode)
enum { DR_GDI, DR_KEY, DR_WORLD, DIAG_REASONS };
struct DiagCounters {
    int hdGpuFrames, geBlit, geBars, geOther, notOurs, shownD3D, shownRemix, toGdi, grayFace;
    int lastW, lastH, lastBpp;
    int keyCalls, keyRefused, keyedFrames, worldDrawn, worldFailed, tris, sprites, textures;
    float camX, camY, camZ, yawDeg, pitchDeg, focal;
    char why[DIAG_REASONS][160];
};
extern DiagCounters g_diag;
void Diag(const char* fmt, ...);
void Diag_Fail(int which, const char* why);
void Diag_Start();
void Diag_Tick();   // RTX Remix: the enhancer's frames go into DxWrapper's own device (Remix takes one)
void Gfx_Set(int id, int v);
int Gfx_Get(int id);
bool Gfx_Busy();
void Menu_Refresh();
void Menu_SetCanvas(int w, int h, bool premultiplied, bool backdrop);
void Menu_SetLayoutWidth(int lw); bool Menu_IsChar(); bool Menu_IsWideSettings();
// 8.53: a [Display] value of MM6_DX9.ini, read again when Settings changes one (DxIni_Set)
int DxIni(const char* key, int def); void DxIni_Set(const char* key, int v);
void Menu_CanvasSize(int& w, int& h);
FARPROC RealDDraw(const char* name);
void GF_LoadControls();
void GF_SaveControls();
int GF_Key(const char* name, int def);
int GF_Physical(int vk);
void Out_Key(int vk, bool down);
void Out_MouseButton(int b, bool down);
void Gm_ArrowClick(int dir);
bool Gm_Dpad(int dir);            // 5.91: the D-pad in the enhancer's game menu (false: not that menu)      // 5.78: the game menu row's left / right arrow clicked
void Out_Wheel(int delta);
void Out_MouseMove(float dx, float dy);
void Log(const char* fmt, ...);
void Crash_Note(const char* line);   // 4.79: the last lines, for MM6_DX9_crash.log
void Crash_Install();
void Crash_Tick();

// ---------------------------------------------------------------- monitors and display modes (display.cpp)
struct MonDesc { HMONITOR h = 0; RECT rc = {}, work = {}; std::string dev; bool primary = false; };
struct DispMode { int w, h, hz; };
std::vector<MonDesc> Disp_Monitors();
MonDesc Disp_Target();
std::string Disp_MonitorLabel(int idx);
std::vector<DispMode> Disp_Modes(const std::string& dev);
DispMode Disp_Current(const std::string& dev);
bool Disp_SetMode(const std::string& dev, int w, int h, int hz);
void Disp_RestoreMode();
bool Disp_ModeChanged();
void Companion_DisplayRequest();
void Companion_RestartGame();             // companion: launch.exe starts the game again with the saved settings          // companion: apply window / fullscreen / monitor / mode settings
bool Companion_IsFullscreen();
void Disp_AutoWindow(const MonDesc& m, int& w, int& h);
void Disp_FrameSize(int& fw, int& fh);
void Disp_WorkClient(const MonDesc& m, int& aw, int& ah);   // client area the work area leaves for a framed window
extern int g_remixBBW, g_remixBBH, g_remixWindowed;          // RTX Remix: DxWrapper's back buffer
double Disp_WorldRatio();
void Companion_ResizeWindow();
DWORD NowMs();
void Gdi_CaptureFrame(int dx, int dy, int w, int h, int sx, int sy, const void* bits, const BITMAPINFO* bmi);
// 7.97: MM6's right-hand panel buttons (companion.cpp) for the HUD
struct Mm6PanelBtn { std::string hint; int action, param, x, y; };
int Mm6PanelButtons(std::vector<Mm6PanelBtn>& out);
bool Mm6Queue(int action, int param);
