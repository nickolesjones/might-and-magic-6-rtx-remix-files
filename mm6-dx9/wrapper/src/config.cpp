#include "common.h"
#include <algorithm>
#include <stdio.h>
#include <stdarg.h>

// Default MM6 keyboard commands. The names are labels for the menu; what
// matters to the game is the key code, which is sent unchanged.
const GameAction g_actions[] = {
    {"Move forward",        VK_UP},
    {"Move back",           VK_DOWN},
    {"Turn left",           VK_LEFT},
    {"Turn right",          VK_RIGHT},
    {"Interact / talk",     VK_SPACE},
    {"Attack",              'A'},
    {"Quick cast",          'S'},
    {"Spellbook",           'C'},
    {"Jump",                'X'},
    {"Yell",                'Y'},
    {"Turn-based mode",     VK_RETURN},
    {"Pass turn",           'B'},
    {"Next character",      VK_TAB},
    {"Game menu / cancel",  VK_ESCAPE},
    {"Quests",              'Q'},
    {"Quick reference",     'Z'},
    {"Rest",                'R'},
    {"Calendar",            'T'},
    {"Auto notes",          'N'},
    {"Map",                 'M'},
    {"Always run",          'U'},
    {"Look up",             VK_PRIOR},
    {"Look down",           VK_NEXT},
    {"Center view",         VK_END},
    {"Fly up",              VK_INSERT},
    {"Fly down",            VK_DELETE},
    {"Land",                VK_HOME},
    {"Zoom map in",         VK_ADD},
    {"Zoom map out",        VK_SUBTRACT},
    {"Run (hold)",          VK_SHIFT},
};
const int g_numActions = sizeof(g_actions) / sizeof(g_actions[0]);

const char* g_padNames[PI_COUNT] = {
    "A", "B", "X", "Y", "LB (left bumper)", "RB (right bumper)", "LT (left trigger)", "RT (right trigger)",
    "Back / View", "Start / Menu", "L3 (left stick click)", "R3 (right stick click)",
    "D-pad up", "D-pad down", "D-pad left", "D-pad right",
    "Left stick up", "Left stick down", "Left stick left", "Left stick right",
};

const char* g_padShort[PI_COUNT] = {
    "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Back", "Start", "L3", "R3",
    "D-pad up", "D-pad down", "D-pad left", "D-pad right", "L-stick up", "L-stick down", "L-stick left", "L-stick right",
};

Config g_cfg;
uint8_t g_keymap[256];
std::vector<uint8_t> g_keyrev[256];

std::string ExeDirPath() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* sl = strrchr(p, '\\'); if (sl) sl[1] = 0; else p[0] = 0;
    return p;
}
static bool EnhancerInstalled() {
    return GetFileAttributesA((ExeDirPath() + "Scripts\\Modules\\MM6GE_57_FullHD.lua").c_str()) != INVALID_FILE_ATTRIBUTES;
}
void Cfg_Defaults() {
    Config& c = g_cfg;
    c.fullscreen = 1; c.scale = 2; c.shape = 1; c.filter = 2; c.vsync = 0; c.softCursor = 1; c.resW = c.resH = 0; c.refresh = 0; c.monitor = 0; c.compFull = -1; c.winW = c.winH = 0; c.aspect = 0; c.stretch = 0;
    c.controllerOn = 1; c.cursorSpeed = 10; c.deadzone = 25; c.remapOn = 1; c.skipIntro = 1; c.pauseInMenus = 1; c.snapDpad = 1; c.snapMagnet = 1; c.dx9Output = 1; c.gpuDraw = 1; c.hiHz = 1; c.gpuWorld = 1; c.rtxMenuWorld = 1; c.hudStyle = 1; c.smoothMenus = 1; c.rtxPickEvery = 3; c.lookSmooth = 30; c.rtxStillGrass = 1; c.ownHud = 1; c.sprites3D = 1; c.sprites3DAll = 1; c.steadySprites = 1; c.realGrass = 1; c.realSky = 1; c.realWater = 1; c.realTrees = 1; c.realWeather = 1; c.texCompress = 1; c.texDiskCache = 1; c.tessellate = 1; c.hdGpu = 1; c.renderH = 0; c.escNewMenu = 0; c.charNew = 0; c.hudNew = 0;
    // 6.56: the player's own controller layout (sent back from MM6_DX9_controls.txt) is the default now
    uint16_t d[PI_COUNT] = {
        VK_SPACE,      // A  interact (second binding: left click)
        BC_CANCEL,     // B  cancel / close
        'A',           // X  attack
        BC_INVENTORY,  // Y  inventory
        VK_SHIFT,      // LB run (hold)
        BC_NONE,       // RB (nothing)
        'U',           // LT always run
        'X',           // RT jump
        BC_NONE,       // Back (nothing)
        BC_NONE,       // Start (nothing)
        'X',           // L3 jump
        VK_END,        // R3 center view
        VK_PRIOR,      // D-up look up
        VK_NEXT,       // D-down look down
        'C',           // D-left spellbook
        'R',           // D-right rest
        VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,   // left stick moves
    };
    memcpy(c.pad, d, sizeof(d));
    for (int i = 0; i < PI_COUNT; i++) c.pad2[i] = BC_NONE;
    c.pad2[PI_A] = BC_LCLICK;                // 6.56: A also left-clicks
    for (int i = 0; i < NUM_COMBOS; i++) { c.combos[i].mod = COMBO_UNUSED; c.combos[i].btn = 0; c.combos[i].code = BC_NONE; }
    // default combos: hold LB + D-pad jumps the cursor between clickable things (HUD icons in the game view)
    const uint8_t dirs[4] = {PI_DUP, PI_DDOWN, PI_DLEFT, PI_DRIGHT};
    for (int k = 0; k < 4; k++) { c.combos[k].mod = PI_LB; c.combos[k].btn = dirs[k]; c.combos[k].code = (uint16_t)(BC_SNAPUP + k); }
    for (int i = 0; i < g_numActions; i++) c.keyPhys[i] = g_actions[i].vk;
    if (g_companion) GF_LoadControls();      // keyboard bindings belong to GrayFace's patch in this mode
    Cfg_RebuildKeymap();
}

void Cfg_RebuildKeymap() {
    for (int i = 0; i < 256; i++) g_keymap[i] = (uint8_t)i;
    if (g_cfg.remapOn && !g_companion)
        for (int i = 0; i < g_numActions; i++)
            if (g_cfg.keyPhys[i] != g_actions[i].vk) g_keymap[g_cfg.keyPhys[i]] = g_actions[i].vk;
    for (int i = 0; i < 256; i++) g_keyrev[i].clear();
    for (int p = 1; p < 256; p++) if (g_keymap[p]) g_keyrev[g_keymap[p]].push_back((uint8_t)p);
}

static std::string IniPath() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0; else p[0] = 0;
    return std::string(p) + "MM6_DX9.ini";
}

static int RdI(const char* sec, const char* key, int def) {
    return (int)GetPrivateProfileIntA(sec, key, def, IniPath().c_str());
}
static void WrI(const char* sec, const char* key, int v, const std::string& note = "") {
    char b[160];
    if (note.empty()) snprintf(b, sizeof b, "%d", v); else snprintf(b, sizeof b, "%d   ; %s", v, note.c_str());
    WritePrivateProfileStringA(sec, key, b, IniPath().c_str());
}

void Cfg_Load() {
    Cfg_Defaults();
    Config& c = g_cfg;
    if (GetFileAttributesA(IniPath().c_str()) == INVALID_FILE_ATTRIBUTES) { Cfg_Save(); return; }
    c.fullscreen = RdI("Display", "Fullscreen", c.fullscreen);
    c.scale = RdI("Display", "WindowScale", c.scale);
    c.shape = RdI("Display", "PictureShape", c.shape);
    if (c.shape < 0 || c.shape > 2) c.shape = 1;
    c.softCursor = RdI("Display", "ScaledCursor", c.softCursor);
    c.filter = RdI("Display", "Filter", c.filter); if (c.filter < 0 || c.filter > 3) c.filter = 2;
    c.resW = RdI("Display", "ResolutionWidth", 0); c.resH = RdI("Display", "ResolutionHeight", 0);
    if (c.resW < 640 || c.resH < 480) c.resW = c.resH = 0;
    c.refresh = RdI("Display", "RefreshRate", 0); c.monitor = RdI("Display", "Monitor", 0);
    if (c.monitor < 0) c.monitor = 0;
    c.compFull = RdI("Display", "GrayFaceFullscreen", -1); if (c.compFull > 1) c.compFull = 1;
    c.winW = RdI("Display", "WindowWidth", 0); c.winH = RdI("Display", "WindowHeight", 0);
    if (c.winW < 640 || c.winH < 480) c.winW = c.winH = 0;
    c.aspect = RdI("Display", "AspectRatio", 0); if (c.aspect < 0 || c.aspect > 5) c.aspect = 0;
    if (RdI("General", "Enhancer", 0) == 0 || GetFileAttributesA((ExeDirPath() + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) == INVALID_FILE_ATTRIBUTES) c.aspect = 0;   // (8.67: only for the Enhancer's world)
    c.stretch = RdI("Display", "Stretch", 0) ? 1 : 0;
    c.hudStyle = RdI("Display", "HudStyle", 1) ? 1 : 0;
    c.smoothMenus = RdI("Display", "SmoothMenus", 1) ? 1 : 0;
    c.rtxPickEvery = std::max(1, std::min(8, RdI("Display", "RtxPickEvery", 3)));
    c.lookSmooth = std::max(0, std::min(100, RdI("Display", "LookSmoothing", 30)));
    c.rtxStillGrass = RdI("Display", "RtxStillGrass", 1) ? 1 : 0;
    c.sprites3D = RdI("Display", "Sprites3D", 1) ? 1 : 0;
    c.sprites3DAll = RdI("Display", "Sprites3DAll", 1) ? 1 : 0;
    c.realGrass = RdI("Display", "RealGrass", 1) ? 1 : 0;
    c.realSky = RdI("Display", "RealSky", 1) ? 1 : 0;
    c.realTrees = RdI("Display", "RealTrees", 1) ? 1 : 0;
    c.realWeather = RdI("Display", "RealWeather", 1) ? 1 : 0;
    c.texCompress = RdI("Display", "TextureCompress", 1) ? 1 : 0;
    c.texDiskCache = RdI("Display", "TextureCache", 1) ? 1 : 0;
    c.tessellate = std::max(0, std::min(3, RdI("Display", "Tessellate", 1)));
    c.realWater = RdI("Display", "RealWater", 1) ? 1 : 0;
    c.steadySprites = RdI("Display", "SteadySprites", 1) ? 1 : 0;
    c.ownHud = RdI("Display", "OwnHud", 1) ? 1 : 0;
    c.vsync = RdI("Display", "VSync", c.vsync);
    c.skipIntro = RdI("General", "SkipIntro", c.skipIntro);
    c.controllerOn = RdI("Controller", "Enabled", c.controllerOn);
    c.cursorSpeed = RdI("Controller", "CursorSpeed", c.cursorSpeed);
    c.deadzone = RdI("Controller", "Deadzone", c.deadzone);
    for (int i = 0; i < PI_COUNT; i++) c.pad[i] = (uint16_t)RdI("ControllerBindings", g_padNames[i], c.pad[i]);
    for (int i = 0; i < PI_COUNT; i++) c.pad2[i] = (uint16_t)RdI("ControllerBindings2", g_padNames[i], c.pad2[i]);
    for (int i = 0; i < NUM_COMBOS; i++) {
        char k[16], v[64]; sprintf(k, "Combo%d", i + 1);
        GetPrivateProfileStringA("ControllerCombos", k, "", v, sizeof v, IniPath().c_str());
        int m = -1, b = -1, code = 0;
        if (sscanf(v, "%d %d %d", &m, &b, &code) == 3 && m >= 0 && m < PI_COUNT && b >= 0 && b < PI_COUNT && m != b) {
            c.combos[i].mod = (uint8_t)m; c.combos[i].btn = (uint8_t)b; c.combos[i].code = (uint16_t)code;
        } else if (v[0]) { c.combos[i].mod = COMBO_UNUSED; c.combos[i].code = BC_NONE; }   // saved as empty
    }
    if (RdI("General", "Version", 1) < 3 && c.pad[PI_START] == 'M') c.pad[PI_START] = BC_PAUSE;
    if (RdI("General", "Version", 1) < 13 && c.pad[PI_Y] == 'S') c.pad[PI_Y] = BC_INVENTORY;   // 4.73: Y opens the inventory
    if (RdI("General", "Version", 1) < 14) {             // 4.75: B only cancels, Start opens the game menu
        if (c.pad[PI_B] == VK_ESCAPE) c.pad[PI_B] = BC_CANCEL;
        if (c.pad[PI_START] == BC_PAUSE) c.pad[PI_START] = BC_GAMEMENU;
    }
    if (RdI("General", "Version", 1) < 16 && c.pad[PI_Y] == BC_GAMEMENU) c.pad[PI_Y] = BC_INVENTORY;   // 5.88: Y opens the inventory again
    c.remapOn = RdI("Keyboard", "RemapEnabled", c.remapOn);
    if (g_companion) GF_LoadControls();
    else for (int i = 0; i < g_numActions; i++) c.keyPhys[i] = (uint8_t)RdI("KeyboardBindings", g_actions[i].name, c.keyPhys[i]);
    c.pauseInMenus = RdI("General", "PauseInMenus", c.pauseInMenus);
    c.dx9Output = RdI("General", "DirectX9Output", c.dx9Output); if (c.dx9Output < 1 || c.dx9Output > 2) c.dx9Output = 1;   // 4.2: always Direct3D 9
    { char lb[256]; snprintf(lb, sizeof lb, "Graphics output read from %s: DirectX9Output=%d (%s)", IniPath().c_str(), c.dx9Output, c.dx9Output == 2 ? "RTX" : "Normal"); Log("%s", lb); }   // (8.76)
    c.gpuDraw = RdI("General", "EnhancerGraphicsCard", c.gpuDraw) ? 1 : 0;
    c.hiHz = RdI("Display", "HighestRefreshRate", c.hiHz) ? 1 : 0;
    c.gpuWorld = RdI("General", "GpuWorld", c.gpuWorld) ? 1 : 0;
    if (c.dx9Output == 1) c.gpuWorld = 1;   // 8.55: the regular (Direct3D 9) mode is always drawn by the graphics card - MM6 no longer draws the world by hand
    c.rtxMenuWorld = RdI("General", "RtxMenuWorld", c.rtxMenuWorld) ? 1 : 0;
    c.escNewMenu = 0; c.hudNew = 0;      // 4.55: the overlay interfaces are removed
    c.charNew = GetPrivateProfileIntA("Display", "WideMenus", 1, IniPath().c_str()) && RdI("Display", "WideCharacter", 1) ? 1 : 0;   // 7.99: the character screen redrawn, in the frame
    c.hdGpu = RdI("General", "FullHDOnGraphicsCard", c.hdGpu) ? 1 : 0;
    c.renderH = RdI("Display", "RenderHeight", 0); if (c.renderH < 480 || c.renderH > 4320) c.renderH = 0;
    c.snapDpad = RdI("Controller", "SnapDpadInMenus", c.snapDpad);
    c.snapMagnet = RdI("Controller", "SnapMagnet", c.snapMagnet);
    if (c.scale < 1) c.scale = 1; if (c.scale > 6) c.scale = 6;
    if (c.cursorSpeed < 1) c.cursorSpeed = 1; if (c.cursorSpeed > 30) c.cursorSpeed = 30;
    if (c.deadzone < 5) c.deadzone = 5; if (c.deadzone > 70) c.deadzone = 70;
    Cfg_RebuildKeymap();
    // a file from an older version: written again once, so every new setting shows up in it with its default
    // 3.3: with the Graphics Enhancer, its own window / GDI output and DxWrapper's Direct3D 9 output fought over the
    // game window: parts of the picture vanished for a frame, flickered or looked grainy. Windows' DirectDraw is the
    // default there now (switched once for older files; Options > Graphics output still offers Direct3D 9).
    int ver = RdI("General", "Version", 1);
    if (ver < 5 && g_companion && EnhancerInstalled()) c.dx9Output = 0;
    // 3.5: Direct3D 9 does all the drawing, the enhancer's frames included (gepresent.cpp): the default again
    if (ver < 6 && c.dx9Output == 0) c.dx9Output = 1;
    // 3.6: frame rate unlocked (VSync off) and the enhancer's graphics card renderer back on: with Direct3D 9 alone its
    // HD world lost the card's texture / edge smoothing and the effects went back to the CPU (stutter while moving)
    if (ver < 7) { c.vsync = 0; c.gpuDraw = 1; c.hiHz = 1; }
    // 4.19: one Resolution choice (Fit / Stretch / a size); the display mode is no longer switched, no separate shape
    if (ver < 10 && g_companion) { c.resW = c.resH = c.refresh = 0; c.aspect = 0; }
    if (ver < 12) c.hdGpu = 1;             // 4.33: Full HD on the graphics card fixed for RTX mode (own Direct3D 9) - on
    if (ver < 14) Cfg_Save();             // (4.73: Y opens the inventory)
    Cfg_ExportControls();                 // (6.56)
}

void Cfg_Save() {
    Config& c = g_cfg;
    WrI("Display", "Fullscreen", c.fullscreen, "1 = borderless fullscreen, 0 = window");
    WrI("Display", "WindowScale", c.scale, "window size = 640x480 times this");
    WrI("Display", "PictureShape", c.shape, "0 = 4:3 with black bars, 1 = fill monitor, 2 = sharp 4:3 (whole-number scaling)");
    WrI("Display", "ScaledCursor", c.softCursor, "1 = game cursor drawn at game scale, 0 = normal Windows cursor");
    WritePrivateProfileStringA("Display", "KeepAspect", NULL, IniPath().c_str());
    WrI("Display", "Filter", c.filter, "0 sharp pixels, 1 soft, 2 crisp HD, 3 smooth HD upscale");
    WrI("Display", "ResolutionWidth", c.resW, "0 = monitor native (borderless); otherwise true fullscreen mode");
    WrI("Display", "ResolutionHeight", c.resH);
    WrI("Display", "RefreshRate", c.refresh, "Hz for that resolution, 0 = the highest the display offers");
    WrI("Display", "Monitor", c.monitor, "0 = main display, 1 = second display, ...");
    WrI("Display", "WindowWidth", c.winW, "with GrayFace's patch: window size (client area), 0 = automatic; launch.exe puts it into MM6.ini");
    WrI("Display", "WindowHeight", c.winH);
    WrI("Display", "AspectRatio", c.aspect, "with GrayFace's patch: shape of the enhancer's 3D world: 0 = like the screen, 1 = 4:3, 2 = 16:10, 3 = 16:9, 4 = 21:9, 5 = 32:9");
    WrI("Display", "OwnHud", c.ownHud, "1 = MM6 DX9's own in-game HUD, drawn into the picture (party, minimap, clock, menu) - MM6's old HUD is never used; 0 = the Graphics Enhancer's HUD");
    WrI("Display", "RtxStillGrass", c.rtxStillGrass, "RTX Remix: 1 = grass as still, crossed tufts (no light flicker while looking around), 0 = turning with the camera and swaying in the wind");
    WrI("Display", "TextureCompress", c.texCompress, "GPU world: 1 = big textures compressed (DXT1 / DXT5: 4 - 8x less memory in the 32-bit game and on the card), 0 = full 32-bit colour");
    WrI("Display", "TextureCache", c.texDiskCache, "GPU world: 1 = compressed textures kept on disk (MM6DX9Cache folder next to MM6.exe) - made once, loaded fast afterwards; delete the folder to clear it");
    WrI("Display", "Tessellate", c.tessellate, "GPU world: the ground smoothed - each square split into 2x2 (1), 4x4 (2) or 8x8 (3) along a smooth surface through MM6's heights, with smooth lighting; 0 = MM6's flat squares");
    WrI("Display", "RealWeather", c.realWeather, "GPU world: 1 = the weather drawn in the 3D world (overcast sky, fog, rain, snow, sand, lightning; RTX Remix sees it), the enhancer's flat picture of it left out; 0 = the enhancer's");
    WrI("Display", "RealTrees", c.realTrees, "GPU world: 1 = real 3D trees (trunk, branches, leaves or needles) in place of MM6's tree pictures - kind, size and colours from each picture; 0 = the pictures as solid shapes (Sprites3D)");
    WrI("Display", "RealSky", c.realSky, "GPU world: 1 = a painted sky (deep blue, soft layered clouds, warm dawn and dusk, stars at night), 0 = the map's own sky picture");
    WrI("Display", "RealWater", c.realWater, "GPU world: 1 = realistic water (deep, rippled, two wave layers, the sky mirrored in it), 0 = the map's water tile");
    WrI("Display", "RealGrass", c.realGrass, "GPU world: 1 = grass as real 3D blades (clumps of thin, bending blades), 0 = the enhancer's grass pictures");
    WrI("Display", "Sprites3D", c.sprites3D, "GPU world: 1 = trees, bushes, rocks, statues and other decorations as solid 3D shapes built from their pictures (seen from all sides, still - RTX Remix can replace each kind with a model), 0 = flat pictures turning with the camera");
    WrI("Display", "Sprites3DAll", c.sprites3DAll, "GPU world: 1 = monsters, people, items and spells as solid 3D bodies made from their pictures too (facing you, every animation frame), 0 = flat pictures");
    WrI("Display", "SteadySprites", c.steadySprites, "GPU world: 1 = monsters and items turn towards where you stand, not where you look (no swaying while looking around), 0 = as 4.87");
    WrI("Display", "LookSmoothing", c.lookSmooth, "RTX Remix: looking around is eased over this many ms (0 = off, 30 = default, up to 100 = very soft)");
    WrI("Display", "RtxPickEvery", c.rtxPickEvery, "RTX Remix: what is under the mouse is worked out on the graphics card every n-th frame (1 - 8; 3 = smooth, 1 = every frame but slower)");
    WrI("Display", "SmoothMenus", c.smoothMenus, "1 = opening / closing the game menu and other screens fades smoothly (the last picture fades out, about 0.25 s)");
    WrI("Display", "HudStyle", c.hudStyle, "1 = the Graphics Enhancer's character / spellbook / info screens in MM6 DX9's style: blue see-through glass, black panels, blue grid lines, gold trim (0 = the enhancer's own look)");
    WrI("Display", "Stretch", c.stretch, "with GrayFace's patch: 1 = stretch 4:3 pictures to fill the screen (no black bars)");
    WrI("Display", "GrayFaceFullscreen", c.compFull, "with GrayFace's patch: -1 = leave as is (F4 toggles), 0 = window, 1 = full screen");
    WritePrivateProfileStringA("Display", "SmoothFilter", NULL, IniPath().c_str());
    WrI("General", "Version", 16);
    WrI("General", "SkipIntro", c.skipIntro, "1 = skip the 3DO / JVC / intro videos at start");
    WrI("Display", "VSync", c.vsync, "0 = frame rate unlocked, 1 = capped to the refresh rate (no tearing)");
    WrI("Display", "RenderHeight", c.renderH, "with GrayFace's patch: lines the picture is drawn with - 0 = fit to the screen / window, or 480 ... 4320 (scaled to the screen)");
    WrI("Display", "HighestRefreshRate", c.hiHz, "with GrayFace's patch: 1 = launch.exe switches the display to its highest refresh rate for the game");
    WrI("Controller", "Enabled", c.controllerOn);
    WrI("Controller", "CursorSpeed", c.cursorSpeed, "1-30");
    WrI("Controller", "Deadzone", c.deadzone, "stick deadzone percent");
    WrI("Controller", "SnapDpadInMenus", c.snapDpad, "1 = in menus the D-pad jumps the cursor between buttons");
    WrI("Controller", "SnapMagnet", c.snapMagnet, "1 = the cursor settles onto a nearby button when the right stick lets go");
    WritePrivateProfileStringA("Controller", "CharScreenPageNav", NULL, IniPath().c_str());
    for (int i = 0; i < PI_COUNT; i++) WrI("ControllerBindings", g_padNames[i], c.pad[i], BindName(c.pad[i]));
    for (int i = 0; i < PI_COUNT; i++) WrI("ControllerBindings2", g_padNames[i], c.pad2[i], BindName(c.pad2[i]));
    for (int i = 0; i < NUM_COMBOS; i++) {
        char k[16], v[200]; sprintf(k, "Combo%d", i + 1);
        const Config::Combo& cb = c.combos[i];
        if (cb.mod == COMBO_UNUSED) { WritePrivateProfileStringA("ControllerCombos", k, "none", IniPath().c_str()); continue; }
        snprintf(v, sizeof v, "%d %d %d   ; hold %s + press %s = %s", cb.mod, cb.btn, cb.code, g_padShort[cb.mod], g_padShort[cb.btn], BindName(cb.code).c_str());
        WritePrivateProfileStringA("ControllerCombos", k, v, IniPath().c_str());
    }
    WrI("Keyboard", "RemapEnabled", c.remapOn);
    if (g_companion) GF_SaveControls();
    else for (int i = 0; i < g_numActions; i++) WrI("KeyboardBindings", g_actions[i].name, c.keyPhys[i], KeyName(c.keyPhys[i]));
    WrI("General", "PauseInMenus", c.pauseInMenus, "1 = the game pauses while the pause menu / settings are open");
    WrI("General", "DirectX9Output", c.dx9Output, "with GrayFace's patch, window or full screen: 1 = Direct3D 9 through DxWrapper (dxwrapper.dll), 2 = the same into RTX Remix's d3d9.dll next to MM6.exe (DirectDraw is no longer used)");
    WrI("General", "FullHDOnGraphicsCard", c.hdGpu, "with the GPU world: 1 = the Graphics Enhancer's Full HD world (outdoors) is drawn on the graphics card through Direct3D 9 instead of by MM6 on the CPU (experimental)");
    WrI("General", "RtxMenuWorld", c.rtxMenuWorld, "RTX Remix output: 1 = the path-traced world stays visible behind the Graphics Enhancer's menus and paused screens, 0 = their darkened copy of the world");
    WrI("General", "GpuWorld", c.gpuWorld, "with Direct3D 9 / RTX Remix output: 1 = the 3D world (terrain, buildings, dungeons, monsters, trees, items) is drawn as Direct3D 9 geometry, 0 = MM6's own CPU picture");
    WrI("General", "EnhancerGraphicsCard", c.gpuDraw, "with Direct3D 9 output: 1 = the Graphics Enhancer still draws its HD world on the graphics card (smooth, fast), 0 = Direct3D 9 draws everything");
    if (GetPrivateProfileIntA("General", "Mode", -1, IniPath().c_str()) == -1)
        WrI("General", "Mode", 0, "0 = automatic, 1 = DX9 renderer, 2 = companion (keep GrayFace patch rendering)");
    Cfg_ExportControls();
}
// 6.56: a copy of all the controls as they are now - MM6_DX9_controls.txt next to MM6.exe, written whenever the settings
// are saved and when the game starts: the controller's buttons (both bindings), its combos and settings, and the
// keyboard's keys, each with its name. The same lines as in MM6_DX9.ini, so a copy can be put back.
void Cfg_ExportControls() {
    const Config& c = g_cfg;
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* sl = strrchr(p, '\\'); if (sl) sl[1] = 0; else p[0] = 0;
    std::string fn = std::string(p) + "MM6_DX9_controls.txt";
    FILE* f = fopen(fn.c_str(), "wb"); if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "; MM6 DX9 - a copy of all the controls, %04d-%02d-%02d %02d:%02d\r\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    fprintf(f, "; (written by the game whenever the settings are saved; the same lines as in MM6_DX9.ini)\r\n\r\n");
    fprintf(f, "[Controller]\r\nEnabled=%d\r\nCursorSpeed=%d\r\nDeadzone=%d\r\nSnapDpadInMenus=%d\r\nSnapMagnet=%d\r\n\r\n", c.controllerOn, c.cursorSpeed, c.deadzone, c.snapDpad, c.snapMagnet);
    fprintf(f, "[ControllerBindings]\r\n");
    for (int i = 0; i < PI_COUNT; i++) fprintf(f, "%s=%d   ; %s\r\n", g_padNames[i], c.pad[i], BindName(c.pad[i]).c_str());
    fprintf(f, "\r\n[ControllerBindings2]\r\n");
    for (int i = 0; i < PI_COUNT; i++) fprintf(f, "%s=%d   ; %s\r\n", g_padNames[i], c.pad2[i], BindName(c.pad2[i]).c_str());
    fprintf(f, "\r\n[ControllerCombos]\r\n");
    for (int i = 0; i < NUM_COMBOS; i++) {
        const Config::Combo& cb = c.combos[i];
        if (cb.mod == COMBO_UNUSED) fprintf(f, "Combo%d=none\r\n", i + 1);
        else fprintf(f, "Combo%d=%d %d %d   ; hold %s + press %s = %s\r\n", i + 1, cb.mod, cb.btn, cb.code, g_padShort[cb.mod], g_padShort[cb.btn], BindName(cb.code).c_str());
    }
    fprintf(f, "\r\n[Keyboard]\r\nRemapEnabled=%d\r\n\r\n[KeyboardBindings]\r\n", c.remapOn);
    for (int i = 0; i < g_numActions; i++) fprintf(f, "%s=%d   ; %s (MM6's own key: %s)\r\n", g_actions[i].name, c.keyPhys[i], KeyName(c.keyPhys[i]).c_str(), KeyName(g_actions[i].vk).c_str());
    fclose(f);
}

std::string KeyName(int vk) {
    switch (vk) {
    case 0: return "(none)";
    case VK_UP: return "Up"; case VK_DOWN: return "Down"; case VK_LEFT: return "Left"; case VK_RIGHT: return "Right";
    case VK_SPACE: return "Space"; case VK_RETURN: return "Enter"; case VK_ESCAPE: return "Esc"; case VK_TAB: return "Tab";
    case VK_PRIOR: return "Page Up"; case VK_NEXT: return "Page Down"; case VK_HOME: return "Home"; case VK_END: return "End";
    case VK_INSERT: return "Insert"; case VK_DELETE: return "Delete"; case VK_BACK: return "Backspace";
    case VK_ADD: return "Num +"; case VK_SUBTRACT: return "Num -"; case VK_MULTIPLY: return "Num *"; case VK_DIVIDE: return "Num /";
    case VK_SHIFT: case VK_LSHIFT: return "Shift"; case VK_RSHIFT: return "Right Shift";
    case VK_CONTROL: case VK_LCONTROL: return "Ctrl"; case VK_RCONTROL: return "Right Ctrl";
    case VK_MENU: return "Alt"; case VK_CAPITAL: return "Caps Lock";
    case VK_OEM_PLUS: return "="; case VK_OEM_MINUS: return "-"; case VK_OEM_COMMA: return ","; case VK_OEM_PERIOD: return ".";
    case VK_OEM_1: return ";"; case VK_OEM_2: return "/"; case VK_OEM_3: return "`"; case VK_OEM_4: return "[";
    case VK_OEM_5: return "\\"; case VK_OEM_6: return "]"; case VK_OEM_7: return "'";
    }
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::string(1, (char)vk);
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
    char b[64] = {0};
    UINT sc = MapVirtualKeyA(vk, 0);
    if (sc && GetKeyNameTextA((LONG)(sc << 16), b, sizeof b) > 0) return b;
    return "Key " + std::to_string(vk);
}

std::string BindName(uint16_t code) {
    switch (code) {
    case BC_NONE: return "(nothing)";
    case BC_LCLICK: return "Left mouse click";
    case BC_RCLICK: return "Right mouse click";
    case BC_MCLICK: return "Middle mouse click";
    case BC_MENU: return "Open controls & display menu";
    case BC_PAUSE: return "Open pause menu";
    case BC_SNAPUP: return "Cursor: jump up";
    case BC_SNAPDOWN: return "Cursor: jump down";
    case BC_SNAPLEFT: return "Cursor: jump left";
    case BC_SNAPRIGHT: return "Cursor: jump right";
    case BC_INVENTORY: return "Open the inventory";
    case BC_CANCEL: return "Cancel / close (never the game menu)";
    case BC_GAMEMENU: return "Open / close the game menu";
    case BC_WHEELUP: return "Mouse wheel up";
    case BC_WHEELDOWN: return "Mouse wheel down";
    }
    if (code & BC_RAWKEY) return "Key " + KeyName(code & 0xFF);
    for (int i = 0; i < g_numActions; i++)
        if (g_actions[i].vk == code) return std::string(g_actions[i].name) + "  [" + KeyName(g_companion ? GF_Physical(code) : code) + "]";
    return "Key " + KeyName(code);
}

void Log(const char* fmt, ...) {
    static bool enabled = GetFileAttributesA("MM6_DX9.log.enable") != INVALID_FILE_ATTRIBUTES ||
                          GetEnvironmentVariableA("MM6DX9_LOG", NULL, 0) > 0;
    char b[1024];
    va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    Crash_Note(b);                                    // (4.79: kept for MM6_DX9_crash.log, also with the log off)
    if (!enabled) return;
    FILE* f = fopen("MM6_DX9.log", "a"); if (!f) return;
    fputs(b, f); fputc('\n', f); fclose(f);
}

// 8.53: [Display] values that Settings can change while the game runs - kept, and read again after a change
#include <map>
#include <string>
static SRWLOCK dxIniLock = SRWLOCK_INIT; static std::map<std::string, int> dxIniCache;
int DxIni(const char* key, int def) {
    AcquireSRWLockShared(&dxIniLock); auto it = dxIniCache.find(key); bool got = it != dxIniCache.end(); int v = got ? it->second : 0; ReleaseSRWLockShared(&dxIniLock);
    if (got) return v;
    v = (int)GetPrivateProfileIntA("Display", key, def, IniPath().c_str());
    AcquireSRWLockExclusive(&dxIniLock); dxIniCache[key] = v; ReleaseSRWLockExclusive(&dxIniLock);
    return v;
}
void DxIni_Set(const char* key, int v) {
    WritePrivateProfileStringA("Display", key, std::to_string(v).c_str(), IniPath().c_str());
    AcquireSRWLockExclusive(&dxIniLock); dxIniCache[key] = v; ReleaseSRWLockExclusive(&dxIniLock);
}
