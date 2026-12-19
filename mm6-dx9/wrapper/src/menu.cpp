// Overlay menus, drawn with GDI into a 32-bit buffer and composited by the D3D9 presenter:
//  * Pause menu  - controller-first hub of big tiles (Start / F10). The game is frozen while open.
//  * Settings    - controller bindings, keyboard remapping, display options (Back / F11).
#include "common.h"
#include <algorithm>
#include <map>
#include <climits>

static void CharClosing();
enum Screen { SCR_NONE, SCR_PAUSE, SCR_SETTINGS, SCR_GAME, SCR_GE, SCR_CHAR };
enum { TAB_PAD, TAB_KEYS, TAB_DISPLAY, TAB_GFX, TAB_COMBO, TAB_GAME };   // (8.86: TAB_GAME - GrayFace's patch, MM6.ini)
// 8.53: opened from the game menu's Settings button - the same settings, in that menu's marble and gold, drawn into the
//  game's own picture at the window's shape; MM6 DX9's own settings first, then the Enhancer's
static bool marble = false;
static bool marbleOv = false;   // (8.83: the marble settings in the window over the game - opened with the game paused: F11, the pause menu, the controller)
static bool GeOff() { return GetPrivateProfileIntA("General", "Enhancer", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) == 0; }
static bool GeAbsent() { static int a = -1; if (a < 0) a = GetFileAttributesA((ExeDirPath() + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) == INVALID_FILE_ATTRIBUTES ? 1 : 0; return a == 1; }
// visual order: companion mode has a Graphics tab for the MM6 Graphics Enhancer
static int TabCountN() { return (marble && g_companion) ? 6 : g_companion ? 5 : 4; }
static int TabAt(int pos) {
    static const int gf[5] = {TAB_PAD, TAB_COMBO, TAB_KEYS, TAB_GFX, TAB_DISPLAY};
    static const int dx[4] = {TAB_PAD, TAB_COMBO, TAB_KEYS, TAB_DISPLAY};
    static const int mb[6] = {TAB_DISPLAY, TAB_GFX, TAB_GAME, TAB_PAD, TAB_COMBO, TAB_KEYS};
    if (marble && g_companion) return mb[pos % 6];
    return g_companion ? gf[pos % 5] : dx[pos % 4];
}
static int TabPos(int t) { for (int i = 0; i < TabCountN(); i++) if (TabAt(i) == t) return i; return 0; }
static const char* TabName(int t) {
    switch (t) { case TAB_PAD: return "Controller"; case TAB_COMBO: return "Combos"; case TAB_KEYS: return "Keyboard"; case TAB_GAME: return "Game"; case TAB_GFX: return (marble || GeAbsent() || GeOff()) ? "World & effects" : "Graphics"; }
    return marble ? "MM6 DX9" : g_companion ? "Options" : "Display";
}

// 8.86: GrayFace's patch's own settings (MM6.ini [Settings]) in the settings - no more editing MM6.ini by hand. The
//  patch reads them when the game starts: used from the next start. Left out: what MM6 DX9 sets itself before every
//  start (window and full screen, stretching, its mouse look and Caps Lock, the intro).
struct GfRow { const char* key; const char* label; bool isKey; int n; const char* names[6]; int vals[6]; int def; const char* help; };
static const GfRow gfRows[] = {
    {"QuickSavesKey", "Quick save key", true, 0, {}, {}, 122, "The key that saves the game to a quick slot."},
    {"QuickLoadKey", "Quick load key", true, 0, {}, {}, 119, "The key that loads the last quick save."},
    {"QuickSavesCount", "Quick saves kept", false, 5, {"1", "2", "3", "5", "10"}, {1, 2, 3, 5, 10}, 3, "This many of the latest quick saves are kept."},
    {"InventoryKey", "Inventory key", true, 0, {}, {}, 73, "The key that opens the inventory at once."},
    {"ToggleCharacterScreenKey", "Character screen key", true, 0, {}, {}, 192, "The key that opens and closes the character screen."},
    {"AutorunKey", "Autorun key", true, 0, {}, {}, 114, "Press once to keep walking forward until you do something other than turning."},
    {"DoubleSpeedKey", "Double speed key", true, 0, {}, {}, 113, "The key that doubles the game's speed (and again for normal speed)."},
    {"AlwaysStrafe", "Arrow keys strafe", false, 2, {"Off", "On"}, {0, 1}, 1, "Left / right always step sideways (strafe) instead of turning, without holding Ctrl."},
    {"MouseWheelFly", "Mouse wheel flies", false, 2, {"Off", "On"}, {0, 1}, 1, "While flying, the mouse wheel takes you up and down."},
    {"TurnSpeedNormal", "Turning speed", false, 6, {"50", "75", "100", "125", "150", "200"}, {50, 75, 100, 125, 150, 200}, 100, "How fast the keys turn you."},
    {"TurnSpeedDouble", "Turning speed (double speed)", false, 5, {"80", "100", "120", "150", "200"}, {80, 100, 120, 150, 200}, 120, "How fast the keys turn you in double speed."},
    {"TurnBasedSpeed", "Monsters' turns (turn-based)", false, 4, {"Normal", "x2", "x3", "x4"}, {1, 2, 3, 4}, 1, "Turn-based combat: the monsters' turn plays this many times as fast (GrayFace's TurnBasedSpeed)."},
    {"TurnBasedPartySpeed", "Party's turns (turn-based)", false, 4, {"Normal", "x2", "x3", "x4"}, {1, 2, 3, 4}, 1, "Turn-based combat: the wait while your arrows and spells fly and while no one is ready to act plays this many times as fast (GrayFace's TurnBasedPartySpeed)."},
    {"BlasterRecovery", "Least recovery of blasters / bows", false, 4, {"0 (original)", "2", "4", "6"}, {0, 2, 4, 6}, 4, "The shortest recovery time blasters and bows can have (0 in the original game)."},
    {"ShooterMode", "Shooter mode", false, 2, {"Off", "On"}, {0, 1}, 0, "Aim and attack with the crosshair, like a shooter ."},
    {"PaperDollInChests", "Paper doll with chests", false, 3, {"Off", "From the inventory", "Next to the chest"}, {0, 1, 2}, 1, "Seeing your character's paper doll when you open the inventory from a chest - or right next to the chest's contents."},
    {"DeadPlayerShowItemInfo", "Item info of unconscious heroes", false, 2, {"Off", "On"}, {0, 1}, 0, "Lets you see item information in the inventory of an unconscious hero."},
    {"ExitDialogsWithRightButton", "Right button closes dialogs", false, 2, {"Off", "On"}, {0, 1}, 0, "The right mouse button acts as Esc in houses, NPC talks, map entrances and messages."},
    {"MusicLoopsCount", "Location music", false, 4, {"Endless", "Once", "Twice", "3 times"}, {0, 1, 2, 3}, 1, "How often a place's music plays before it stops."},
    {"LoudMusic", "Loud CD music", false, 2, {"Off", "On"}, {0, 1}, 0, "The in-game CD music's top volume the same as Windows' CD audio slider at its top."},
};
static const int GF_N = sizeof(gfRows) / sizeof(gfRows[0]);
static std::string Mm6Ini() { return ExeDirPath() + "MM6.ini"; }
static int GfGet(const GfRow& r) { if (r.key[0] == '@') return DxIni("OwnPatch", 0) ? 1 : 0; return GetPrivateProfileIntA("Settings", r.key, r.def, Mm6Ini().c_str()); }
static void GfSet(const GfRow& r, int v) { if (r.key[0] == '@') { WritePrivateProfileStringA("General", "OwnPatch", v ? "1" : "0", (ExeDirPath() + "MM6_DX9.ini").c_str()); return; } WritePrivateProfileStringA("Settings", r.key, std::to_string(v).c_str(), Mm6Ini().c_str()); }
static std::string GfValue(const GfRow& r) {
    int v = GfGet(r);
    if (r.isKey) return v > 0 ? KeyName(v) : std::string("(none)");
    for (int i = 0; i < r.n; i++) if (r.vals[i] == v) return r.names[i];
    return std::to_string(v);
}
static std::string GfChange(const GfRow& r, int dir) {
    int v = GfGet(r), i = -1; for (int k = 0; k < r.n; k++) if (r.vals[k] == v) i = k;
    if (i < 0) i = dir > 0 ? -1 : 0;
    i = ((i + dir) % r.n + r.n) % r.n;
    GfSet(r, r.vals[i]);
    return std::string(r.label) + ": " + r.names[i] + (r.key[0] == '@' ? "  - used from the next start (launch.exe switches the DLL)." : "  - used from the next start.");
}
// ---- Graphics tab: MM6 Graphics Enhancer settings, applied live through MM6DX9Bridge.lua
struct GfxRow { int id; const char* label; int n; const char* names[5]; const char* help; };
static const GfxRow gfxRows[] = {
    {0, "Quality preset", 5, {"Low", "Medium", "High", "Ultra", "Max HD"}, "Max HD: Full HD world, HD textures, every effect at its highest (Ultra uses 640x480 supersampling instead)."},
    {24, "Force Full HD", 2, {"Off", "On"}, "Keeps the Full HD world, New HUD, HD textures and graphics card on - turns them back on if anything switches them off."},
    {25, "Full HD resolution", 5, {"1920x1080", "2560x1440 (2K)", "2816x1584 (max)", "Match the display", "640x480 (480 lines)"}, "Size the world and the interface are drawn at. Match the display: as many lines as the screen (or window) shows, up to the enhancer's 1584. 640x480: MM6's own size (wider on a wide shape: 854x480 at 16:9). Restart the game to apply. The GPU world (Options) is always drawn at the display's full resolution."},
    {1, "Anti-aliasing", 3, {"Off", "Normal", "High"}, "Smooths the edges of buildings, trees and monsters (about 1 ms per frame)."},
    {2, "Supersampling", 4, {"Off", "Light", "2x2 (very slow)", "3x3 (extremely slow)"}, "640x480 view only (Full HD off): 3x3 renders the world at 1920x1440 and shrinks it. In Full HD use Anti-aliasing High."},
    {3, "Texture filtering", 2, {"Off", "On"}, "Smooths MM6's blocky textures on the graphics card. Turns the graphics card renderer on."},
    {4, "HD textures", 2, {"Off", "On"}, "The enhancer's high-resolution replacement textures."},
    {5, "Full HD (1920x1080 world)", 2, {"Off", "On"}, "Draws the 3D world at 1920x1080 instead of 640x480. Turns the New HUD on."},
    {6, "Renderer", 2, {"Software", "Graphics card"}, "Graphics card is needed for texture filtering and 3D clouds; falls back to software by itself."},
    {7, "New HUD", 2, {"Off", "On"}, "The enhancer's full-screen interface. Full HD needs it."},
    {8, "Field of view", 4, {"Original", "Wide", "Very wide", "Extreme"}, ""},
    {9, "View distance", 3, {"Normal", "Far", "Maximum"}, "How far you can see outdoors."},
    {10, "Terrain detail", 2, {"Normal", "Maximum"}, ""},
    {28, "Sky", 4, {"3D clouds", "3D clouds + painted sky", "Original painted sky", "Clear sky"}, "The enhancer's sky on the graphics card: volumetric 3D clouds that move with the wind and catch the sun, storm clouds in rain. Needs the Full HD world and the Graphics card renderer (turned on here)."},
    {11, "Cloud shadows", 2, {"Off", "On"}, ""},
    {12, "God rays", 2, {"Off", "On"}, "Light shafts from the sun."},
    {13, "Lens flare", 2, {"Off", "On"}, ""},
    {14, "Ambient particles", 2, {"Off", "On"}, "Dust and pollen by day, fireflies at night."},
    {15, "Model shadows", 2, {"Off", "On"}, "Sun shadows of buildings, trees and monsters (experimental)."},
    {16, "Ambient occlusion", 2, {"Off", "On"}, "Soft shading in corners and where walls meet the ground."},
    {17, "Water reflections", 4, {"Off", "Normal", "Medium", "High"}, ""},
    {18, "Waves", 2, {"Off", "On"}, "Wave light, foam and surf on beaches."},
    {19, "Morning mist", 2, {"Off", "On"}, ""},
    {20, "Grass", 5, {"Off", "Near", "Medium", "Far", "Maximum"}, ""},
    {21, "Wildlife", 2, {"Off", "On"}, "Birds in the sky, on the ground and on roofs."},
    {22, "True perspective", 2, {"Off", "On"}, "On: real 3D look up/down. Off: MM6's original image shift."},
    {23, "Night", 4, {"Original", "Dark", "Medium", "Bright"}, ""},
};
static const int GFX_N = sizeof(gfxRows) / sizeof(gfxRows[0]);
// ---- 4.57: the Graphics tab shows only what still does something. With the 3D world on the graphics card the
// enhancer's own world picture is not seen, so its CPU / OpenGL picture settings are left out (anti-aliasing,
// supersampling, texture filtering, renderer, sky, cloud shadows, particles, model shadows, ambient occlusion,
// wildlife, true perspective, night, view distance, terrain detail, preset). In RTX mode the effects they stood for
// become RTX Remix's own (rtx.conf next to MM6.exe, used from the next start): volumetric light, fog, bloom, water
// normals, reflections, motion blur.
struct RtxRow { const char* label; const char* key; bool def; const char* help; };
static const RtxRow rtxRows[] = {
    {"Volumetric light (god rays)", "rtx.enableVolumetricLighting", false, "RTX Remix's ray-traced volumetric light: light shafts from the sun and lamps through the air (was the enhancer's God rays)."},
    {"Fog / morning mist", "rtx.enableFog", true, "RTX Remix's fog over distance (was the enhancer's Morning mist)."},
    {"Bloom (lens glow)", "rtx.bloom.enable", true, "Glow around bright light (was the enhancer's Lens flare)."},
    {"Water waves", "rtx.opaqueMaterial.layeredWaterNormalEnable", true, "RTX Remix's moving two-layer normals on water marked Animated Water in ALT+X (was the enhancer's Waves)."},
    {"Reflections", "rtx.enablePSRR", true, "Ray-traced mirror reflections on water and shiny surfaces (was the enhancer's Water reflections)."},
    {"Motion blur", "rtx.postfx.enableMotionBlur", true, "RTX Remix's motion blur when turning."},
};
static const int RTX_N = sizeof(rtxRows) / sizeof(rtxRows[0]);
static std::string RtxConfPath() { return ExeDirPath() + "rtx.conf"; }
static bool RtxConfGet(const char* key, bool def) {
    FILE* f = fopen(RtxConfPath().c_str(), "rb"); if (!f) return def;
    char line[1024]; bool v = def; size_t kl = strlen(key);
    while (fgets(line, sizeof line, f)) {
        const char* p = line; while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, key, kl) || (p[kl] != ' ' && p[kl] != '\t' && p[kl] != '=')) continue;
        const char* e = strchr(p, '='); if (!e) continue; e++; while (*e == ' ' || *e == '\t') e++;
        v = (*e == 'T' || *e == 't' || *e == '1');
    }
    fclose(f); return v;
}
static bool RtxConfSet(const char* key, bool on) {
    std::string t; { FILE* f = fopen(RtxConfPath().c_str(), "rb"); if (f) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) t.append(b, n); fclose(f); } }
    std::string line = std::string(key) + " = " + (on ? "True" : "False");
    size_t kl = strlen(key), pos = 0; bool done = false; std::string out;
    while (pos < t.size()) {
        size_t e = t.find('\n', pos); std::string l = t.substr(pos, e == std::string::npos ? std::string::npos : e - pos + 1); pos = e == std::string::npos ? t.size() : e + 1;
        size_t a = l.find_first_not_of(" \t");
        if (a != std::string::npos && !l.compare(a, kl, key) && (l.size() > a + kl) && (l[a + kl] == ' ' || l[a + kl] == '\t' || l[a + kl] == '=')) {
            if (!done) { out += line + (l.find('\r') != std::string::npos ? "\r\n" : "\n"); done = true; }
            continue;
        }
        out += l;
    }
    if (!done) { if (!out.empty() && out.back() != '\n') out += "\n"; out += line + "\n"; }
    FILE* f = fopen(RtxConfPath().c_str(), "wb"); if (!f) return false;
    fwrite(out.data(), 1, out.size(), f); fclose(f); return true;
}
// 8.53: without the Graphics Enhancer its tab holds the Enhancer's features MM6 DX9 now makes itself ([Display] in
//  MM6_DX9.ini); live ones are used at once, the others from the next start
struct EnhRow { const char* key; const char* label; int n; const char* names[5]; int vals[5]; int def; bool live; const char* help; };
static const EnhRow enhRows[] = {
    {"HDTextures", "HD textures", 2, {"Off", "On"}, {0, 1}, 1, false, "The Enhancer's high-resolution textures and sprites (MM6_DX9_Assets\\Textures) in the 3D world."},
    {"FieldOfView", "Field of view", 4, {"Original", "Wide", "Very wide", "Extreme"}, {0, 1, 2, 3}, 0, true, "How wide you see (MM6's view x1.2 / x1.4 / x1.65 across), in RTX Remix's picture and the regular one alike. Clicks on the world land on what is drawn under the cursor."},
    {"Objects3D", "3D objects and buildings", 2, {"Off", "On"}, {0, 1}, 1, true, "Ships, barrels, the fountain, New Sorpigal's rebuilt buildings, bridges, docks, wells, signs, wall torches and the cook fire in 3D."},
    {"GrassRange", "Grass distance", 4, {"Near", "Normal", "Far", "Very far"}, {1500, 2200, 3500, 6000}, 2200, true, "How far the 3D grass reaches around you. Further costs more frames."},
    {"Reeds3D", "Reeds", 2, {"Flat pictures", "3D"}, {0, 1}, 1, true, "The reeds along the banks as real 3D blades, or as flat pictures."},
    {"TreeSway", "Trees in the wind", 4, {"Still", "Gentle", "Normal", "Strong"}, {0, 50, 100, 150}, 100, true, "How much the trees and their leaves move."},
    {"WaterWaves", "Waves on the water", 2, {"Off", "On"}, {0, 1}, 1, true, "Moving waves on the sea and lakes."},
    {"OwnWeather", "Weather", 2, {"Always fair", "Changing"}, {0, 1}, 1, false, "Rain, storms with lightning, clouds and fair days - the Enhancer's kind of weather."},
    {"WeatherSound", "Weather sound", 2, {"Off", "On"}, {0, 1}, 1, true, "Rain you can hear, heavier in a storm, and thunder after the lightning."},
    {"ShoreSound", "Shore sound", 2, {"Off", "On"}, {0, 1}, 1, true, "The surf near the sea and the sound of streams near flowing water."},
    {"LargeTrees", "Tree sizes", 2, {"MM6's", "The Enhancer's (large)"}, {0, 1}, 1, true, "The Enhancer's tree proportions: each kind of tree up to its real size (1.6 - 4 times MM6's), every tree a little different, MM6's size next to houses and kept off the roads."},
    {"AmbientParticles", "Dust, pollen and fireflies", 2, {"Off", "On"}, {0, 1}, 1, true, "Motes drifting in the air by day (brighter towards the sun) and fireflies over the land at night. Regular picture only - RTX Remix makes its own light."},
    {"SunShadows", "Sun shadows", 2, {"Off", "On"}, {0, 1}, 1, true, "Buildings, the 3D objects, trees, decorations, monsters and people cast sun shadows on the ground around you (9000 units), moving with the sun. Regular picture only."},
    {"WaterSplashes", "Splashes on the water", 2, {"Off", "On"}, {0, 1}, 1, true, "Rings where the rain hits the water around you, and a splash with a spray of drops where something falls in. Regular picture only."},
    {"CloudShadows", "Cloud shadows", 2, {"Off", "On"}, {0, 1}, 1, true, "Shadows of the drifting clouds moving over the land and the buildings on partly cloudy days. Regular picture only."},
    {"GodRays", "Light shafts", 2, {"Off", "On"}, {0, 1}, 1, true, "Shafts of sunlight from the sun, strongest when it shines through trees or past a roof. Regular picture only."},
    {"AmbientOcclusion", "Ambient occlusion", 2, {"Off", "On"}, {0, 1}, 1, true, "Darker wall feet, the ground darker along the walls and under the trees. Regular picture only."},
    {"MorningMist", "Morning mist", 2, {"Off", "On"}, {0, 1}, 1, true, "Loose banks of mist over lakes, ponds, bays and beaches at dawn (05:00 - 09:00). Regular picture only."},
    {"FireLight", "Light around fires", 2, {"Off", "On"}, {0, 1}, 1, true, "A warm flickering glow around campfires, cook fires, braziers and torches, stronger the darker it is, and rising sparks. Regular picture only."},
    {"LensFlare", "Lens flare", 2, {"Off", "On"}, {0, 1}, 1, true, "The sun's flare when it is in view and not hidden. Regular picture only."},
    {"RegularViewScale", "RTX mode's regular picture", 4, {"50 %", "75 %", "100 % (sharpest)", "35 % (fastest)"}, {50, 75, 100, 35}, 75, true, "Select / Back in RTX mode shows the world drawn the regular way on the graphics card: its size against the window (it goes to RTX Remix every frame)."},
    {"RegularViewSkipRtx", "RTX Remix under the regular picture", 2, {"Paused (faster)", "Still traced"}, {1, 0}, 1, true, "While Select / Back shows the regular picture in RTX mode, RTX Remix is not given the world to trace underneath it, which frees the graphics card."},
    {"FireplaceFire", "Fireplace fires", 2, {"Camp fires", "Fireplace logs"}, {0, 1}, 1, true, "In the dungeons whose camp fires stand in a fireplace (d02, d03, d07, d10, d17, t7): logs burning on an ash bed instead of the ring of stones."},
    {"PaintedMenuSides", "Title screen's painted sides", 2, {"Off", "On"}, {0, 1}, 1, true, "Beside MM6's title screen and its new game screen, the Enhancer's paintings carried on to the window's sides (when its pictures were imported)."},
    {"StillPlants", "Plants standing still", 2, {"Off", "On"}, {0, 1}, 1, true, "Bushes, flowers, cacti and mushrooms as three crossed pictures fixed in the world: from every side the same plant, nothing turning to face you or bending."},
    {"DecorShapes", "Decorations as solid shapes", 2, {"Off (flat)", "On"}, {0, 1}, 1, true, "On: rocks, statues and bushes as thick shapes cut from their pictures - they change shape as you walk round them. Off: flat and still. (One setting with the old \"3D decorations\".)"},
    {"MonsterBodies", "Monsters and items as solid bodies", 2, {"Off (flat)", "On"}, {0, 1}, 1, true, "On: monsters, peasants and items lying about as thick bodies cut from their pictures. Off: flat pictures, as MM6 drew them. (One setting with the old \"3D creatures & items\".)"},
    {"ViewCapAcross", "Widest view across", 4, {"Off", "80 degrees", "90 degrees", "100 degrees"}, {0, 80, 90, 100}, 0, true, "The world is not drawn wider than this across: the wider, the more things stretch towards the screen's sides when you turn."},
    {"SpriteFeet", "Decorations on their foot", 2, {"Off", "On"}, {0, 1}, 1, true, "Bushes, rocks, statues and signs stand on their foot instead of their picture's middle, so they no longer circle their spot as you walk round them."},
    {"Wildlife", "Wildlife", 2, {"Off", "On"}, {0, 1}, 1, true, "Sparrows on the ground and crossing the sky, ducks on ponds and rivers, dragonflies at the reeds, now and then a whale at sea - by day, with their sounds. The water lilies stay."},
    // (8.83: RTX Remix's own effects - RTX mode only; rtx.conf, used from the next start or live in ALT+X)
    {"@rtx0", "RTX: volumetric light (god rays)", 2, {"Off", "On"}, {0, 1}, 0, false, ""},
    {"@rtx1", "RTX: fog / morning mist", 2, {"Off", "On"}, {0, 1}, 1, false, ""},
    {"@rtx2", "RTX: bloom (lens glow)", 2, {"Off", "On"}, {0, 1}, 1, false, ""},
    {"@rtx3", "RTX: water waves", 2, {"Off", "On"}, {0, 1}, 1, false, ""},
    {"@rtx4", "RTX: reflections", 2, {"Off", "On"}, {0, 1}, 1, false, ""},
    {"@rtx5", "RTX: motion blur", 2, {"Off", "On"}, {0, 1}, 1, false, ""},
    // (8.83: from the Enhancer's old game menu)
    {"@stats", "In-game statistics", 3, {"Off", "Compact", "Full"}, {0, 1, 2}, 0, true, "A plate under the menu button: frames a second and frame time (Compact); Full adds the worst frame, mode and size, what the 3D world draws, memory, map, position, time and monsters near."},
    {"@perf", "Performance log", 2, {"Off", "On"}, {0, 1}, 0, true, "Every 10 s while you play: MM6_DX9_perf.log in the game folder - where each frame's time goes. For finding what makes it slow."},
    {"NightLook", "Night", 4, {"MM6's original", "Dark", "Medium", "Bright"}, {0, 1, 2, 3}, 2, true, "How dark the night is in MM6's own (regular) picture. RTX Remix has its own night."},
};
static const int ENH_ALL = sizeof(enhRows) / sizeof(enhRows[0]);
// 8.82: only the rows that do something on this setup - the RTX picture's rows only in RTX mode
static std::vector<int> enhVis;
static bool EnhUsed(const EnhRow& r) {
    bool rtx = g_cfg.dx9Output == 2;
    if (!rtx && (!strcmp(r.key, "RegularViewScale") || !strcmp(r.key, "RegularViewSkipRtx") || !strncmp(r.key, "@rtx", 4))) return false;
    return true;
}
static int EnhCount() { enhVis.clear(); for (int i = 0; i < ENH_ALL; i++) if (EnhUsed(enhRows[i])) enhVis.push_back(i); return (int)enhVis.size(); }
static const EnhRow& EnhAt(int i) { if (enhVis.empty()) EnhCount(); return enhRows[enhVis[std::max(0, std::min((int)enhVis.size() - 1, i))]]; }
#define ENH_N EnhCount()
// 8.78: also with the Enhancer's files there but switched off ([General] Enhancer=0, MM6 DX9 draws the world): its own
//  settings did nothing then - MM6 DX9's versions of its features are listed instead (one list, the working one)
static bool EnhTab() { return GeAbsent() || GeOff(); }
static int EnhGet(const EnhRow& r) {
    if (!strncmp(r.key, "@rtx", 4)) { int k = r.key[4] - '0'; return RtxConfGet(rtxRows[k].key, rtxRows[k].def) ? 1 : 0; }
    if (!strcmp(r.key, "@stats")) return Stats_Mode();
    if (!strcmp(r.key, "@perf")) return PerfLog_Get() ? 1 : 0;
    if (!strcmp(r.key, "DecorShapes")) return (g_cfg.sprites3D && DxIni(r.key, r.def)) ? 1 : 0;
    if (!strcmp(r.key, "MonsterBodies")) return (g_cfg.sprites3D && g_cfg.sprites3DAll && DxIni(r.key, r.def)) ? 1 : 0;
    return DxIni(r.key, r.def);
}
static int EnhDef(const EnhRow& r) { if (!strncmp(r.key, "@rtx", 4)) return rtxRows[r.key[4] - '0'].def ? 1 : 0; return r.def; }
static const char* EnhHelp(const EnhRow& r) { if (!strncmp(r.key, "@rtx", 4)) return rtxRows[r.key[4] - '0'].help; return r.help; }
static int EnhIndex(const EnhRow& r) { int v = EnhGet(r); for (int i = 0; i < r.n; i++) if (r.vals[i] == v) return i; return -1; }
static std::string EnhValue(const EnhRow& r) { int i = EnhIndex(r); return i >= 0 ? r.names[i] : std::to_string(EnhGet(r)); }
static std::string EnhChange(const EnhRow& r, int dir) {
    int i = EnhIndex(r); if (i < 0) i = dir > 0 ? -1 : 0;
    i = ((i + dir) % r.n + r.n) % r.n;
    int v = r.vals[i];
    if (!strncmp(r.key, "@rtx", 4)) { const RtxRow& q = rtxRows[r.key[4] - '0'];
        if (!RtxConfSet(q.key, v != 0)) return "rtx.conf could not be written (folder rights?).";
        return std::string(r.label) + ": " + r.names[i] + "  - RTX Remix uses it from the next start (or change it live in ALT+X)."; }
    if (!strcmp(r.key, "@stats")) { while (Stats_Mode() != v) Stats_Step(+1); return std::string(r.label) + ": " + r.names[i]; }
    if (!strcmp(r.key, "@perf")) { if ((PerfLog_Get() ? 1 : 0) != v) PerfLog_Toggle(); return std::string(r.label) + ": " + r.names[i]; }
    // (8.83: the old 3D decorations / creatures switches go with these)
    if (!strcmp(r.key, "DecorShapes") && v) g_cfg.sprites3D = 1;
    if (!strcmp(r.key, "MonsterBodies")) { g_cfg.sprites3DAll = v ? 1 : 0; if (v) g_cfg.sprites3D = 1; }
    DxIni_Set(r.key, v);
    return std::string(r.label) + ": " + r.names[i] + (r.live ? "  - used at once." : "  - used from the next start.");
}
// what the tab lists: ids >= 0 = gfxRows (the enhancer's), -1 - k = rtxRows[k]
static std::vector<int> gfxVis;
static void BuildGfxVis() {
    gfxVis.clear();
    bool gw = g_companion && g_cfg.gpuWorld, rtx = g_cfg.dx9Output == 2;
    static const int gone[] = {0, 1, 2, 3, 6, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 28};
    for (int i = 0; i < GFX_N; i++) {
        bool hide = false;
        if (gw) for (int g : gone) if (gfxRows[i].id == g) hide = true;
        if (!hide) gfxVis.push_back(i);
    }
    if (gw && rtx) for (int k = 0; k < RTX_N; k++) gfxVis.push_back(-1 - k);
}
static int GfxCount() { BuildGfxVis(); return (int)gfxVis.size(); }
enum { D_MODE, D_MONITOR, D_RES, D_WINSIZE, D_WASPECT, D_STRETCH, D_SCALE, D_ASPECT, D_FILTER, D_CURSOR, D_VSYNC, D_PAD, D_SPEED, D_DEADZONE, D_REMAP, D_INTRO, D_PAUSEOPT, D_SNAPDPAD, D_SNAPMAG, D_DX9, D_GPUDRAW, D_HIHZ, D_GPUWORLD, D_RESTART, D_RENDERRES, D_HDGPU, D_RESET, D_CLOSE, D_ESCMENU, D_CHARNEW, D_HUDNEW, D_PATCHSEL, D_COUNT };
// rows shown on the Display tab, per mode
static std::vector<int> dRows;
static void BuildDisplayRows() {
    dRows.clear();
    if (g_companion) { int r[] = {D_DX9, D_MODE, D_MONITOR, D_RES, D_WASPECT, D_HIHZ, D_VSYNC, D_GPUWORLD, D_HDGPU, D_RESTART, D_PATCHSEL, D_PAD, D_SPEED, D_DEADZONE, D_SNAPDPAD, D_SNAPMAG, D_PAUSEOPT, D_INTRO, D_RESET, D_CLOSE}; dRows.assign(r, r + 20);
        if (GeAbsent() || GeOff()) {   // (8.67: a fixed aspect ratio is only for the Enhancer's world; 8.82: its Full HD world too - not drawn with it off)
            for (int gone : {(int)D_WASPECT, (int)D_HDGPU}) dRows.erase(std::remove(dRows.begin(), dRows.end(), gone), dRows.end()); } }   // (8.67: a fixed aspect ratio is only for the Enhancer's world - without it the game is always the screen's shape)
    else { int r[] = {D_MODE, D_MONITOR, D_RES, D_SCALE, D_ASPECT, D_FILTER, D_CURSOR, D_VSYNC, D_PAD, D_SPEED, D_DEADZONE, D_REMAP, D_INTRO, D_RESET, D_CLOSE}; dRows.assign(r, r + 15); }
}
static int DRow(int i) { if (dRows.empty()) BuildDisplayRows(); return i >= 0 && i < (int)dRows.size() ? dRows[i] : D_CLOSE; }

static Screen screen = SCR_NONE;
static bool settingsFromPause = false, settingsFromGame = false;
static bool redraw = true, listening = false, confirmReset = false;
static int tab = TAB_PAD, sel = 0, scroll = 0, hoverTab = -1;
static int field = 0;        // Controller tab: 0 action 1, 1 action 2.  Combos tab: 0 hold, 1 press, 2 action
static int pauseSel = 0;
static int cursorShows = 0;
static HDC mdc = 0; static HBITMAP mbmp = 0; static uint32_t* px = nullptr;
static HFONT fHuge, fTitle, fTab, fRow, fSmall, fBadge, fGlyph;
static std::vector<uint16_t> choices;
static std::vector<std::pair<int, int>> modes;
static std::string status;
// resolution change awaiting confirmation
static bool resPending = false; static int resOldW, resOldH; static DWORD resDeadline = 0; static int resShownSecs = -1;

static const int PANEL_L = 70, PANEL_T = 40, PANEL_R = 1210, PANEL_B = 920;
static const int TAB_T = 122, TAB_B = 170;
static const int ROWS_T = 196, ROW_H = 40, VISIBLE_ROWS = 15;

static const COLORREF C_BG = RGB(0, 0, 0);                 // fully dimmed area marker
static const COLORREF C_PANEL = RGB(10, 9, 8), C_LINE = RGB(122, 96, 52);
static const COLORREF C_ROW = RGB(18, 16, 13), C_SEL = RGB(66, 56, 38);
static const COLORREF C_TEXT = RGB(232, 222, 196), C_DIM = RGB(160, 148, 122);
static const COLORREF C_ACCENT = RGB(232, 196, 110), C_ACCENT_DARK = RGB(26, 20, 10);

static int g_lw = MENU_W;   // 7.99: the character screen's layout width (units at 960 high) follows the window
bool Menu_IsOpen() { return screen != SCR_NONE; }
bool Menu_IsChar() { return screen == SCR_CHAR || (screen == SCR_SETTINGS && marble && !marbleOv); }   // (8.53: drawn into the picture like it)
bool Menu_IsWideSettings() { return screen == SCR_SETTINGS && marble; }
bool Menu_MarbleOverlay() { return screen == SCR_SETTINGS && marble && marbleOv; }
int Menu_LayoutW();
static int LX() { return (screen == SCR_CHAR || (screen == SCR_SETTINGS && marble)) ? g_lw : (int)MENU_W; }
// 8.81: the marble settings fit the window's whole width (as the game menu does): the panels stretch across, not a
//  1280-wide layout in the middle with empty marble each side
static int MOx() { return 0; }
static int MarbleR() { return PANEL_R + ((marble && screen == SCR_SETTINGS) ? std::max(0, LX() - (int)MENU_W) : 0); }
static void Changed() { redraw = true; }
static int RowCount() { if (dRows.empty()) BuildDisplayRows(); return tab == TAB_PAD ? PI_COUNT : tab == TAB_COMBO ? NUM_COMBOS : tab == TAB_KEYS ? g_numActions : tab == TAB_GAME ? GF_N : tab == TAB_GFX ? (EnhTab() ? ENH_N : GfxCount()) : (int)dRows.size(); }
void Menu_Refresh() { redraw = true; }

static void BuildChoices() {
    if (!choices.empty()) return;
    uint16_t specials[] = {BC_NONE, BC_LCLICK, BC_RCLICK, BC_MCLICK, BC_WHEELUP, BC_WHEELDOWN, BC_PAUSE, BC_MENU,
                           BC_SNAPUP, BC_SNAPDOWN, BC_SNAPLEFT, BC_SNAPRIGHT, BC_INVENTORY, BC_CANCEL, BC_GAMEMENU};
    for (uint16_t s : specials) choices.push_back(s);
    for (int i = 0; i < g_numActions; i++) choices.push_back(g_actions[i].vk);
}

// ------------------------------------------------------------------ open / close
static void ShowOsCursor() {
    cursorShows = 0;
    int c; do { c = ShowCursor(TRUE); cursorShows++; } while (c < 0 && cursorShows < 50);
}
static void HideOsCursor() { while (cursorShows > 0) { ShowCursor(FALSE); cursorShows--; } }

// ---- settings launch.exe sets up before MM6 opens (companion). 4.21: the game is never restarted by itself any more.
// Normal mode: window / full screen, display, resolution (window size and the lines the picture is drawn with) are
// used at once when Settings is left. Everything else - the mode, aspect ratio, refresh rate, frame rate, GPU world,
// Full HD size, and in RTX mode the picture size (RTX Remix keeps the one back buffer it started with) - is kept and
// used from the next start; "Restart now" in Settings does that right away if wanted.
struct RestartSnap { int dx9, full, mon, rw, rh, hz, ww, wh, asp, str, vs, gw, hi, rend, fhd; };
static RestartSnap restartSnap; static bool restartSnapOk = false;
static RestartSnap TakeSnap() {
    const Config& c = g_cfg;
    int full = c.compFull < 0 ? (Companion_IsFullscreen() ? 1 : 0) : c.compFull;
    return {c.dx9Output, full, c.monitor, c.resW, c.resH, c.refresh, c.winW, c.winH, c.aspect, c.stretch, c.vsync, c.gpuWorld, c.hiHz, c.renderH,
            Gfx_Ready() ? Gfx_Get(25) : -1};
}
static RestartSnap startSnap; static bool startSnapOk = false;          // as the game started (first Settings)
static void SnapRestart() {
    if (!g_companion) return;
    restartSnap = TakeSnap(); restartSnapOk = true;
    if (!startSnapOk) { startSnap = restartSnap; startSnapOk = true; }
}
// changes since snapshot a that only a new start can use (Normal mode: display, window and resolution go live)
static bool NeedsStart(RestartSnap a) {
    RestartSnap n = TakeSnap();
    if (a.fhd < 0 || n.fhd < 0) n.fhd = a.fhd;
    if (a.dx9 == 1 && n.dx9 == 1) { n.full = a.full; n.mon = a.mon; n.ww = a.ww; n.wh = a.wh; n.rend = a.rend; }
    return memcmp(&n, &a, sizeof n) != 0;
}
static bool NextStartPending() { return g_companion && restartSnapOk && NeedsStart(restartSnap); }
static bool RestartPending() { return g_companion && startSnapOk && NeedsStart(startSnap); }
static void RestartNow() {
    Cfg_RebuildKeymap(); Cfg_Save();
    restartSnapOk = false;
    Companion_RestartGame();
}
// Normal mode: what can change while the game runs is applied when Settings is left
static void ApplyLive() {
    if (!g_companion || !restartSnapOk) return;
    RestartSnap a = restartSnap, n = TakeSnap();
    bool pending = NextStartPending();
    restartSnapOk = false;
    if (g_cfg.dx9Output == 1 && a.dx9 == 1) {
        if (n.full != a.full || n.mon != a.mon) Companion_DisplayRequest();
        else if (n.ww != a.ww || n.wh != a.wh) Companion_ResizeWindow();
        if (n.rend != a.rend) Log("resolution: picture drawn with %d lines from now on", n.rend);
    }
    if (pending) { Cfg_RebuildKeymap(); Cfg_Save(); Log("settings saved: used from the next start with launch.exe"); }
}
static void RestartNote() {
    if (NextStartPending())
        status = g_cfg.dx9Output == 2 ? "Saved - used from the next start (RTX Remix keeps its picture size while it runs). \"Restart now\" if you want it at once."
                                      : "Saved - used from the next start with launch.exe. \"Restart now\" if you want it at once.";
    else if (g_companion && restartSnapOk) { RestartSnap n = TakeSnap(); if (memcmp(&n, &restartSnap, sizeof n)) status = "Used when you leave Settings - no restart needed."; }
}

static void OpenScreen(Screen s) {
    bool was = Menu_IsOpen();
    if (!was) { Pad_ReleaseAll(); if (g_companion) Companion_OnMenuOpen(); else ShowOsCursor(); }
    screen = s;
    listening = false; confirmReset = false; status.clear();
    if (s == SCR_SETTINGS) { if (sel >= RowCount()) sel = 0; if (!g_companion) R_ListModes(modes); SnapRestart(); }
    if (!g_companion) Win_UpdateClip();
    Changed();
}

static void RevertResolution(const char* why) {
    if (!resPending) return;
    resPending = false;
    g_cfg.resW = resOldW; g_cfg.resH = resOldH;
    Win_ApplyMode();
    status = why;
}

// 8.83: F11 / the controller's menu button: the marble settings (in the window over the game, the game paused)
void Menu_Open() { settingsFromPause = false; marble = g_companion; marbleOv = g_companion; tab = TAB_DISPLAY; sel = 0; scroll = 0; OpenScreen(SCR_SETTINGS); }
// 8.80: the settings from the game menu are drawn into MM6's own picture (as the character screen) - so MM6 must go on
//  drawing: no pause (the pause made MM6 stop drawing - the picture froze with the settings never shown; the game menu
//  has the game stopped already). Back to the game menu when closed.
void Menu_OpenWideSettings() {
    settingsFromPause = false; marble = true; marbleOv = false; tab = TAB_DISPLAY; sel = 0; scroll = 0;
    g_menuNoPause = true; OpenScreen(SCR_SETTINGS); g_menuNoPause = false;
    Diag("Settings opened from the game menu (drawn into the game's picture, %s)", EnhTab() ? "World & effects: MM6 DX9's own" : "World & effects: the Enhancer's");
}
void Menu_OpenPause() { pauseSel = 0; OpenScreen(SCR_PAUSE); }

void Menu_Close() {
    if (!Menu_IsOpen()) return;
    if (screen == SCR_CHAR) CharClosing();
    if (screen == SCR_SETTINGS) ApplyLive();
    RevertResolution("Resolution restored.");
    screen = SCR_NONE; listening = false; marble = false; marbleOv = false;
    Cfg_RebuildKeymap();
    Cfg_Save();
    if (g_companion) { Companion_OnMenuClose(); return; }
    HideOsCursor();
    Win_UpdateClip();
    Present_MarkDirty(true);
}

void Menu_Toggle() { if (Menu_IsOpen()) Menu_Close(); else Menu_Open(); }

static void SettingsBack() {
    if (listening) { listening = false; status = "Cancelled."; Changed(); return; }
    ApplyLive();
    if (settingsFromPause) { RevertResolution("Resolution restored."); Cfg_RebuildKeymap(); Cfg_Save(); screen = settingsFromGame ? SCR_GAME : SCR_PAUSE; marble = false; marbleOv = false; Changed(); }
    else Menu_Close();
}

static void CharTick();
void Menu_Tick() {
    if (screen == SCR_CHAR) CharTick();
    if ((screen == SCR_SETTINGS && tab == TAB_GFX) || screen == SCR_GE) {     // show values the enhancer changes by itself
        static DWORD last = 0, lastSig = 0; DWORD t = NowMs();
        if (t - last > 250) {
            last = t;
            DWORD sig = Gfx_Ready() ? 1 : 0;
            for (int i = 0; i < 32; i++) sig = sig * 31 + (DWORD)(Gfx_Get(i) + 2);
            if (sig != lastSig) { lastSig = sig; Changed(); }
        }
    }
    if (!resPending) return;
    DWORD now = NowMs();
    if ((int)(resDeadline - now) <= 0) { RevertResolution("No confirmation - previous resolution restored."); Changed(); return; }
    int secs = (int)((resDeadline - now + 999) / 1000);
    if (secs != resShownSecs) {
        resShownSecs = secs;
        status = "Keep this resolution?  Press A / Enter to keep.  Reverting in " + std::to_string(secs) + " s";
        Changed();
    }
}

// ------------------------------------------------------------------ pause menu
struct PauseItem { const char* title; const char* sub; int vk; COLORREF color; char glyph; };
enum { PV_RESUME = -1, PV_SETTINGS = -2 };
static const PauseItem pauseItems[] = {
    {"Resume", "Back to the game", PV_RESUME, RGB(96, 200, 120), '>'},
    {"Quests", "Current quests", 'Q', RGB(236, 180, 76), '!'},
    {"Map", "World & area map", 'M', RGB(90, 170, 240), 'M'},
    {"Spellbook", "Cast & browse spells", 'C', RGB(170, 120, 240), '*'},
    {"Rest", "Rest & heal the party", 'R', RGB(120, 200, 200), 'Z'},
    {"Auto notes", "Things you've learned", 'N', RGB(220, 140, 100), 'N'},
    {"Calendar", "Date & time", 'T', RGB(200, 200, 120), 'T'},
    {"Quick reference", "Party stats at a glance", 'Z', RGB(150, 180, 220), 'i'},
    {"Turn-based mode", "Toggle real-time / turn-based", VK_RETURN, RGB(230, 110, 110), 'T'},
    {"Always run", "Toggle running", 'U', RGB(140, 210, 140), 'R'},
    {"Settings", "Controls & display", PV_SETTINGS, RGB(180, 180, 190), '='},
    {"Game menu", "Save, load, options, quit", VK_ESCAPE, RGB(240, 150, 60), 'S'},
};
// Companion mode adds GrayFace patch features; their keys are read from MM6.ini when the menu opens.
enum { PV_QUICKSAVE = -10, PV_QUICKLOAD = -11, PV_INVENTORY = -12 };
static const PauseItem pauseItemsGF[] = {
    {"Resume", "Back to the game", PV_RESUME, RGB(96, 200, 120), '>'},
    {"Quests", "Current quests", 'Q', RGB(236, 180, 76), '!'},
    {"Map", "World & area map", 'M', RGB(90, 170, 240), 'M'},
    {"Spellbook", "Cast & browse spells", 'C', RGB(170, 120, 240), '*'},
    {"Inventory", "Character & items", PV_INVENTORY, RGB(200, 160, 110), 'I'},
    {"Rest", "Rest & heal the party", 'R', RGB(120, 200, 200), 'Z'},
    {"Quick save", "Save to a quick slot", PV_QUICKSAVE, RGB(110, 200, 150), 'S'},
    {"Quick load", "Load the last quick save", PV_QUICKLOAD, RGB(230, 120, 120), 'L'},
    {"Auto notes", "Things you've learned", 'N', RGB(220, 140, 100), 'N'},
    {"Turn-based mode", "Toggle real-time / turn-based", VK_RETURN, RGB(230, 110, 110), 'T'},
    {"Settings", "Controller & options", PV_SETTINGS, RGB(180, 180, 190), '='},
    {"Game menu", "Save, load, options, quit", VK_ESCAPE, RGB(240, 150, 60), 'E'},
};
static const PauseItem* Items() { return g_companion ? pauseItemsGF : pauseItems; }
static const int PAUSE_N = 12;
// key code to send for an item (BC_RAWKEY for exact keys), 0 if none
static int ItemCode(const PauseItem& it) {
    switch (it.vk) {
    case PV_QUICKSAVE: return BC_RAWKEY | GF_Key("QuickSavesKey", VK_F11);
    case PV_QUICKLOAD: return BC_RAWKEY | GF_Key("QuickLoadKey", VK_F8);
    case PV_INVENTORY: return BC_RAWKEY | GF_Key("InventoryKey", 'I');
    }
    return it.vk > 0 ? it.vk : 0;
}
static std::string ItemKeyName(const PauseItem& it) {
    int c = ItemCode(it);
    if (!c) return "";
    return KeyName((c & BC_RAWKEY) ? (c & 0xFF) : (g_companion ? GF_Physical(c) : c));
}
static const int P_COLS = 4, P_TW = 236, P_TH = 168, P_GAP = 22, P_TOP = 236;
static RECT TileRect(int i) {
    int gw = P_COLS * P_TW + (P_COLS - 1) * P_GAP, x0 = (MENU_W - gw) / 2;
    int c = i % P_COLS, r = i / P_COLS;
    int l = x0 + c * (P_TW + P_GAP), t = P_TOP + r * (P_TH + P_GAP);
    return RECT{l, t, l + P_TW, t + P_TH};
}

static void PauseActivate(int i) {
    const PauseItem& it = Items()[i];
    if (it.vk == PV_RESUME) { Menu_Close(); return; }
    if (it.vk == PV_SETTINGS) { settingsFromPause = true; settingsFromGame = false; marble = g_companion; marbleOv = g_companion; tab = TAB_DISPLAY; screen = SCR_SETTINGS; sel = 0; scroll = 0; status.clear(); if (!g_companion) R_ListModes(modes); SnapRestart(); Changed(); return; }
    int code = ItemCode(it);
    Menu_Close();
    if (code) Pad_TapKey(code);      // delivered to the game as soon as it resumes
}

static void PauseNav(int a) {
    int r = pauseSel / P_COLS, c = pauseSel % P_COLS, rows = (PAUSE_N + P_COLS - 1) / P_COLS;
    switch (a) {
    case MN_UP: r = (r + rows - 1) % rows; break;
    case MN_DOWN: r = (r + 1) % rows; break;
    case MN_LEFT: c = (c + P_COLS - 1) % P_COLS; break;
    case MN_RIGHT: c = (c + 1) % P_COLS; break;
    case MN_ACCEPT: PauseActivate(pauseSel); return;
    case MN_BACK: Menu_Close(); return;
    default: return;
    }
    pauseSel = std::min(r * P_COLS + c, PAUSE_N - 1);
    Changed();
}

// ------------------------------------------------------------------ settings logic
static void ClampSel() {
    static int lastSel = -1, lastTab = -1;
    if (sel != lastSel || tab != lastTab) { field = 0; lastSel = sel; lastTab = tab; }
    int n = RowCount();
    if (sel < 0) sel = n - 1;
    if (sel >= n) sel = 0;
    if (sel < scroll) scroll = sel;
    if (sel >= scroll + VISIBLE_ROWS) scroll = sel - VISIBLE_ROWS + 1;
    scroll = std::max(0, std::min(scroll, std::max(0, n - VISIBLE_ROWS)));
}

static void SetTab(int t) {
    int n = TabCountN(); tab = TabAt(((t % n) + n) % n); sel = 0; scroll = 0; field = 0; listening = false; confirmReset = false;
    if (!resPending) status.clear();
    Changed();
}

static void CycleCode(uint16_t& code, int dir) {
    BuildChoices();
    int idx = -1;
    for (size_t i = 0; i < choices.size(); i++) if (choices[i] == code) idx = (int)i;
    if (idx < 0) idx = 0;
    idx = (idx + dir + (int)choices.size()) % (int)choices.size();
    code = choices[idx];
}
static uint16_t& PadField(int row) { return field == 1 ? g_cfg.pad2[row] : g_cfg.pad[row]; }

// action names without the key in brackets, for the two-field rows
static std::string ShortBind(uint16_t code) {
    std::string s = BindName(code);
    size_t p = s.find("  [");
    return p == std::string::npos ? s : s.substr(0, p);
}

static void CycleCombo(int slot, int dir) {
    Config::Combo& c = g_cfg.combos[slot];
    if (c.mod == COMBO_UNUSED) {                        // first change makes the slot: LB + A by default
        c.mod = PI_LB; c.btn = PI_A; c.code = BC_NONE;
        if (field == 0) return;
    }
    if (field == 0) {
        int m = (c.mod + dir + PI_COUNT + 1) % (PI_COUNT + 1);      // PI_COUNT = "empty"
        if (m == c.btn) m = (m + dir + PI_COUNT + 1) % (PI_COUNT + 1);
        if (m == PI_COUNT) { c.mod = COMBO_UNUSED; c.code = BC_NONE; } else c.mod = (uint8_t)m;
    } else if (field == 1) {
        int b = (c.btn + dir + PI_COUNT) % PI_COUNT;
        if (b == c.mod) b = (b + dir + PI_COUNT) % PI_COUNT;
        c.btn = (uint8_t)b;
    } else CycleCode(c.code, dir);
}

static void NativeSize(int& w, int& h) {
    DEVMODEA dm = {}; dm.dmSize = sizeof dm;
    if (EnumDisplaySettingsA(NULL, ENUM_REGISTRY_SETTINGS, &dm)) { w = dm.dmPelsWidth; h = dm.dmPelsHeight; }
    else { w = GetSystemMetrics(SM_CXSCREEN); h = GetSystemMetrics(SM_CYSCREEN); }
}

// companion mode: the modes of the chosen display (size + refresh rate); -1 = desktop resolution
// companion: ONE Resolution choice (4.19): Fit to screen, Stretch to screen, or 640x480 ... 3840x2160.
//   Fit      the screen's own resolution and shape (a window: the biggest that fits); 4:3 menus keep their shape
//   Stretch  the same, 4:3 menus and screens stretched over the whole screen
//   a size   full screen: drawn at that size and scaled to the screen; window: a window of that size (the game takes
//            its shape; bigger than the screen = the biggest that fits, drawn at the chosen size)
// The display mode itself is no longer switched (only to the highest refresh rate, see Refresh rate).
// 4.21: the list is unlocked - the presets 640x480 ... 8K plus every size the chosen display has (its own modes, at
// least 640x480), smallest first. Sizes bigger than the screen are drawn at that size and scaled down to it (a sharper
// picture, like supersampling). Entry 0 = Fit to screen, 1 = Stretch to screen.
struct ResSize { int w, h; };
static std::vector<ResSize> ResList() {
    static std::vector<ResSize> v; static std::string dev; static DWORD at = 0;
    MonDesc t = Disp_Target();
    if (!v.empty() && dev == t.dev && NowMs() - at < 5000) return v;
    v.clear(); dev = t.dev; at = NowMs();
    v.push_back({0, 0}); v.push_back({0, 0});
    std::vector<ResSize> s = {{640, 480}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}, {5120, 2880}, {7680, 4320}};
    for (auto& m : Disp_Modes(t.dev)) s.push_back({m.w, m.h});
    std::sort(s.begin(), s.end(), [](const ResSize& a, const ResSize& b) { return a.h != b.h ? a.h < b.h : a.w < b.w; });
    for (auto& r : s) {
        if (r.h > 4320 || r.w > 8192) continue;
        if (v.size() > 2 && v.back().w == r.w && v.back().h == r.h) continue;
        v.push_back(r);
    }
    return v;
}
static int ResPick() {
    const Config& c = g_cfg;
    std::vector<ResSize> l = ResList();
    for (int i = 2; i < (int)l.size(); i++) if (c.renderH == l[i].h && c.winW == l[i].w) return i;
    for (int i = 2; i < (int)l.size(); i++) if (c.renderH == l[i].h && c.winW == 0) return i;
    return c.stretch ? 1 : 0;
}
static void CycleResolutionCompanion(int dir) {
    Config& c = g_cfg;
    std::vector<ResSize> l = ResList();
    int n = (int)l.size();
    int p = ((ResPick() + dir) % n + n) % n;
    c.resW = c.resH = c.refresh = 0;                         // (the aspect ratio is its own choice again, 4.21)
    c.stretch = p == 1;
    c.winW = l[p].w; c.winH = l[p].h; c.renderH = l[p].h;
}
static void CycleResolution(int dir) {
    if (g_companion) { CycleResolutionCompanion(dir); return; }
    if (!g_cfg.fullscreen) { status = "Resolution applies to fullscreen. In a window, use Window size."; return; }
    int idx = -1;   // -1 = native
    for (size_t i = 0; i < modes.size(); i++) if (modes[i].first == g_cfg.resW && modes[i].second == g_cfg.resH) idx = (int)i;
    int n = (int)modes.size() + 1;
    idx = ((idx + 1 + dir) % n + n) % n - 1;
    if (!resPending) { resOldW = g_cfg.resW; resOldH = g_cfg.resH; }
    if (idx < 0) { g_cfg.resW = g_cfg.resH = 0; } else { g_cfg.resW = modes[idx].first; g_cfg.resH = modes[idx].second; }
    if (g_cfg.resW == resOldW && g_cfg.resH == resOldH) { resPending = false; status.clear(); }
    else { resPending = true; resDeadline = NowMs() + 12000; resShownSecs = -1; }
    Win_ApplyMode();
    Menu_Tick();
}

static void AdjustDisplay(int row, int dir) {
    Config& c = g_cfg;
    switch (row) {
    case D_MODE:
        if (g_companion) {
            bool fs = c.compFull < 0 ? Companion_IsFullscreen() : c.compFull == 1;
            c.compFull = fs ? 0 : 1;
        } else { c.fullscreen = !c.fullscreen; Win_ApplyMode(); }
        break;
    case D_WASPECT: c.aspect = ((c.aspect + dir) % 6 + 6) % 6; c.resW = c.resH = c.refresh = 0; break;   // (launch.exe picks the display mode of that shape)
    case D_STRETCH: c.stretch = !c.stretch; status = "Used from the next start with launch.exe."; break;
    case D_WINSIZE: {
        // window heights; the width follows the 3D world's shape, so clicks stay on the interface icons
        // (4.18: like Render resolution - Fit to screen or 480p ... 4K, all of them; a size bigger than the screen gives
        //  the biggest window that fits, drawn at the chosen size and scaled into it)
        // (4.19: exact sizes - the window is that size and the game's shape follows it)
        static const int ws[] = {0, 640, 1280, 1920, 2560, 3840}, hs[] = {0, 480, 720, 1080, 1440, 2160};
        int cur = 0; for (int i = 0; i < 6; i++) if (hs[i] == c.winH && ws[i] == c.winW) cur = i;
        cur = ((cur + dir) % 6 + 6) % 6;
        c.winW = ws[cur]; c.winH = hs[cur];
        break;
    }
    case D_MONITOR: {
        int n = (int)Disp_Monitors().size(); if (n < 1) n = 1;
        c.monitor = ((c.monitor + dir) % n + n) % n;
        c.resW = c.resH = c.refresh = 0;                     // modes differ per display: start from its desktop mode
        if (!g_companion) { R_ListModes(modes); Win_ApplyMode(); status = "Moved. True fullscreen resolutions on another display apply after a restart."; }
        break;
    }
    case D_RES: CycleResolution(dir); break;
    case D_SCALE: c.scale = std::max(1, std::min(6, c.scale + dir)); if (!c.fullscreen) Win_ApplyMode(); break;
    case D_ASPECT: c.shape = (c.shape + dir + 3) % 3; Win_UpdateClip(); break;
    case D_FILTER: c.filter = (c.filter + dir + 4) % 4; break;
    case D_CURSOR: c.softCursor = !c.softCursor; break;
    case D_VSYNC: c.vsync = !c.vsync; if (g_companion) status = "Used from the next start with launch.exe."; break;
    case D_GPUDRAW: c.gpuDraw = !c.gpuDraw; status = "Used from the next start with launch.exe."; break;
    case D_GPUWORLD: if (c.dx9Output == 1) { c.gpuWorld = 1; status = "The regular mode is always drawn by the graphics card."; break; } c.gpuWorld = !c.gpuWorld; status = "Used from the next start with launch.exe."; break;
    case D_HDGPU: c.hdGpu = !c.hdGpu; status = c.gpuWorld ? "Used at once (outdoors)." : "Needs \"3D world on graphics card\" on."; break;
    case D_RENDERRES: {
        static const int hs[] = {0, 480, 720, 1080, 1440, 2160};
        int i = 0; for (int k = 0; k < 6; k++) if (hs[k] == c.renderH) i = k;
        c.renderH = hs[((i + dir) % 6 + 6) % 6];
        break;
    }
    case D_HIHZ: c.hiHz = !c.hiHz; status = "Used from the next start with launch.exe."; break;
    case D_PAD: c.controllerOn = !c.controllerOn; break;
    case D_SPEED: c.cursorSpeed = std::max(1, std::min(30, c.cursorSpeed + dir)); break;
    case D_DEADZONE: c.deadzone = std::max(5, std::min(70, c.deadzone + dir * 5)); break;
    case D_REMAP: c.remapOn = !c.remapOn; Cfg_RebuildKeymap(); break;
    case D_INTRO: c.skipIntro = !c.skipIntro; break;
    case D_PAUSEOPT: c.pauseInMenus = !c.pauseInMenus; break;
    case D_ESCMENU: c.escNewMenu = !c.escNewMenu; break;
    case D_CHARNEW: c.charNew = !c.charNew; break;
    case D_HUDNEW: c.hudNew = !c.hudNew; break;
    case D_DX9: c.dx9Output = c.dx9Output == 2 ? 1 : 2; Cfg_Save();     // Normal (Direct3D 9) or RTX (RTX Remix)
        { void Diag(const char*, ...); Diag("Graphics output set to %s in Settings - MM6_DX9.ini DirectX9Output=%d now", c.dx9Output == 2 ? "RTX" : "Normal", GetPrivateProfileIntA("General", "DirectX9Output", -1, (ExeDirPath() + "MM6_DX9.ini").c_str())); }
        Log("Graphics output set to %s - written to MM6_DX9.ini [General] DirectX9Output=%d (used from the next start)", c.dx9Output == 2 ? "RTX (RTX Remix)" : "Normal (Direct3D 9)", c.dx9Output); break;
    case D_PATCHSEL: {   // (9.72: three ways - GrayFace's engine with MM6 DX9 on top / MM6 DX9's own alone / GrayFace's alone)
        std::string ini = ExeDirPath() + "MM6_DX9.ini";
        bool gfOnly = GetPrivateProfileIntA("General", "PatchChoice", 0, ini.c_str()) == 1, engine = GetPrivateProfileIntA("General", "GrayFaceEngine", 1, ini.c_str()) != 0;
        int cur = gfOnly ? 2 : engine ? 0 : 1, nx = (cur + 1) % 3;
        bool haveGf = GetFileAttributesA((ExeDirPath() + "MM6patch.dll.grayface").c_str()) != INVALID_FILE_ATTRIBUTES || GetFileAttributesA((ExeDirPath() + "MM6patch.dll").c_str()) != INVALID_FILE_ATTRIBUTES;
        haveGf = true;   // (9.73: MM6DX9.dll carries his MM6patch.dll and puts it in place)
        if (nx != 1 && !haveGf) nx = 1;
        if (nx == cur) { status = "GrayFace's MM6patch.dll is not there - put it next to MM6.exe (as MM6patch.dll or MM6patch.dll.grayface)."; return; }
        WritePrivateProfileStringA("General", "PatchChoice", nx == 2 ? "1" : "0", ini.c_str());
        WritePrivateProfileStringA("General", "GrayFaceEngine", nx == 0 ? "1" : "0", ini.c_str());
        Log("Game patch switched to %s - restarting", nx == 0 ? "GrayFace's engine with MM6 DX9 on top" : nx == 1 ? "MM6 DX9's own alone" : "GrayFace's MM6patch.dll alone");
        RestartNow(); return; }
    case D_RESTART:
        if (RestartPending()) RestartNow();
        else status = "Nothing waits for a new start.";
        return;
    case D_SNAPDPAD: c.snapDpad = !c.snapDpad; break;
    case D_SNAPMAG: c.snapMagnet = !c.snapMagnet; break;
    }
}

static void ResetRow() {
    Config cur = g_cfg;
    Cfg_Defaults();
    Config d = g_cfg; g_cfg = cur;
    if (tab == TAB_PAD) { g_cfg.pad[sel] = d.pad[sel]; g_cfg.pad2[sel] = d.pad2[sel]; }
    else if (tab == TAB_COMBO) { g_cfg.combos[sel].mod = COMBO_UNUSED; g_cfg.combos[sel].code = BC_NONE; status = "Combo cleared."; return; }
    else if (tab == TAB_KEYS) g_cfg.keyPhys[sel] = g_actions[sel].vk;
    else if (tab == TAB_GAME) { if (sel >= 0 && sel < GF_N) { GfSet(gfRows[sel], gfRows[sel].def); status = std::string(gfRows[sel].label) + " back to the default (from the next start)."; } return; }
    else return;
    Cfg_RebuildKeymap();
    status = "Reset to default.";
}

static void ResetAll() {
    Config keep = g_cfg;
    Cfg_Defaults();
    g_cfg.fullscreen = keep.fullscreen; g_cfg.scale = keep.scale; g_cfg.shape = keep.shape; g_cfg.filter = keep.filter;
    g_cfg.vsync = keep.vsync; g_cfg.softCursor = keep.softCursor; g_cfg.skipIntro = keep.skipIntro; g_cfg.resW = keep.resW; g_cfg.resH = keep.resH;
    g_cfg.pauseInMenus = keep.pauseInMenus; g_cfg.snapDpad = keep.snapDpad; g_cfg.snapMagnet = keep.snapMagnet;
    for (int i = 0; i < g_numActions; i++) g_cfg.keyPhys[i] = g_actions[i].vk;
    Cfg_RebuildKeymap();
    status = "All controller and keyboard bindings reset to defaults.";
}

static void AssignKey(int vk) {
    listening = false;
    uint16_t code = (uint16_t)(g_companion ? (BC_RAWKEY | vk) : vk);
    if (tab == TAB_PAD) {
        PadField(sel) = code;
        status = std::string(g_padNames[sel]) + (field ? " action 2" : "") + " now sends " + KeyName(vk) + ".";
    } else if (tab == TAB_COMBO) {
        Config::Combo& c = g_cfg.combos[sel];
        if (c.mod == COMBO_UNUSED) { c.mod = PI_LB; c.btn = PI_A; }
        c.code = code; field = 2;
        status = std::string("Combo ") + std::to_string(sel + 1) + " now sends " + KeyName(vk) + ".";
    } else if (tab == TAB_GAME) {                                     // (8.86)
        if (sel >= 0 && sel < GF_N) { GfSet(gfRows[sel], vk); status = std::string(gfRows[sel].label) + " = " + KeyName(vk) + "  - used from the next start."; }
    } else if (tab == TAB_KEYS) {
        uint8_t old = g_cfg.keyPhys[sel];
        std::string moved;
        for (int i = 0; i < g_numActions; i++)
            if (i != sel && g_cfg.keyPhys[i] == vk) { g_cfg.keyPhys[i] = old; moved = std::string(g_actions[i].name) + " moved to " + KeyName(old) + "."; }
        g_cfg.keyPhys[sel] = (uint8_t)vk;
        status = std::string(g_actions[sel].name) + " = " + KeyName(vk) + ".  " + moved;
        Cfg_RebuildKeymap();
    }
}

static void Activate(int dir, bool fromAccept) {
    if (!(tab == TAB_DISPLAY && DRow(sel) == D_RESET)) confirmReset = false;
    if (tab == TAB_PAD) {
        if (fromAccept) { field = (field + 1) % 2; status = field ? "Editing action 2 - both actions happen on one press." : "Editing action 1."; }
        else CycleCode(PadField(sel), dir);
    }
    else if (tab == TAB_COMBO) {
        if (fromAccept) { field = (field + 1) % 3; }
        else CycleCombo(sel, dir);
    }
    else if (tab == TAB_GFX && EnhTab()) { if (sel >= 0 && sel < ENH_N) status = EnhChange(EnhAt(sel), dir); }
    else if (tab == TAB_GFX && sel < GfxCount() && gfxVis[sel] < 0) {
        const RtxRow& q = rtxRows[-1 - gfxVis[sel]];
        bool v = !RtxConfGet(q.key, q.def);
        status = RtxConfSet(q.key, v) ? std::string(q.label) + ": " + (v ? "On" : "Off") + "  - RTX Remix uses it from the next start (or change it live in ALT+X)." : "rtx.conf could not be written (folder rights?).";
    }
    else if (tab == TAB_GFX) {
        if (sel >= GfxCount()) return;
        const GfxRow& r = gfxRows[gfxVis[sel]];
        if (!Gfx_Ready()) { status = Gfx_Diagnosis(); }
        else {
            int v = Gfx_Get(r.id); if (v < 0 || v >= r.n) v = (dir > 0) ? -1 : 0;
            v = ((v + dir) % r.n + r.n) % r.n;
            Gfx_Set(r.id, v);
            status = std::string(r.label) + ": " + r.names[v] + (g_cfg.pauseInMenus ? "  - applied when you return to the game." : "  - applied.");
            if (r.id == 25) RestartNote();
        }
    }
    else if (tab == TAB_KEYS) { listening = true; status = std::string("Press a key for \"") + g_actions[sel].name + "\"   (Esc / Backspace / B cancels)"; }
    else if (tab == TAB_GAME) {                                       // (8.86)
        if (sel < 0 || sel >= GF_N) return;
        if (gfRows[sel].isKey) { if (fromAccept) { listening = true; status = std::string("Press a key for \"") + gfRows[sel].label + "\"   (Esc / Backspace cancels)"; } }
        else status = GfChange(gfRows[sel], dir);
    }
    else if (DRow(sel) == D_RES && fromAccept && resPending) { resPending = false; status = "Resolution kept."; }
    else if (DRow(sel) == D_RESET) {
        if (confirmReset) { ResetAll(); confirmReset = false; }
        else { confirmReset = true; status = "Press again to confirm resetting all bindings."; }
    } else if (DRow(sel) == D_CLOSE) { SettingsBack(); return; }
    else { AdjustDisplay(DRow(sel), dir); if (g_companion && DRow(sel) != D_RESTART) RestartNote(); }
    Changed();
}

static void SettingsKey(int vk) {
    if (listening) {
        // Esc backs out (it used to get bound as the new key, so Esc seemed to do nothing)
        if (vk == VK_ESCAPE || vk == VK_BACK || vk == VK_F11) { listening = false; status = "Cancelled."; }
        else AssignKey(vk);
        Changed(); return;
    }
    switch (vk) {
    case VK_ESCAPE: SettingsBack(); return;
    case VK_UP: sel--; break;
    case VK_DOWN: sel++; break;
    case VK_PRIOR: sel = std::max(0, sel - VISIBLE_ROWS); break;
    case VK_NEXT: sel = std::min(RowCount() - 1, sel + VISIBLE_ROWS); break;
    case VK_TAB: SetTab(TabPos(tab) + ((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1)); return;
    case VK_LEFT: if (tab != TAB_KEYS) Activate(-1, false); return;
    case VK_RIGHT: if (tab != TAB_KEYS) Activate(+1, false); return;
    case VK_SPACE:
        if (tab == TAB_PAD || tab == TAB_COMBO) {
            if (tab == TAB_COMBO) field = 2;
            listening = true; status = "Press the keyboard key to send   (Esc / Backspace cancels)"; Changed(); return;
        }
        Activate(+1, true); return;
    case VK_RETURN: Activate(+1, true); return;
    case VK_DELETE: ResetRow(); break;
    default: return;
    }
    confirmReset = false; if (!resPending) status.clear();
    ClampSel(); Changed();
}

static void GameKey(int vk); static void GeKey(int vk); static void GamePad(int a); static void GePad(int a);
static void CharKey(int vk); static void CharPad(int a); static void CharMouse(UINT msg, int x, int y, int wheel); static void CharClosing();
static void GameMouse(UINT msg, int x, int y, int wheel); static void GeMouse(UINT msg, int x, int y, int wheel);
void Menu_Key(int vk) {
    if (screen == SCR_GAME) { GameKey(vk); return; }
    if (screen == SCR_CHAR) { CharKey(vk); return; }
    if (screen == SCR_GE) { GeKey(vk); return; }
    if (screen == SCR_SETTINGS) { SettingsKey(vk); return; }
    switch (vk) {
    case VK_UP: PauseNav(MN_UP); break;
    case VK_DOWN: PauseNav(MN_DOWN); break;
    case VK_LEFT: PauseNav(MN_LEFT); break;
    case VK_RIGHT: PauseNav(MN_RIGHT); break;
    case VK_RETURN: case VK_SPACE: PauseNav(MN_ACCEPT); break;
    case VK_ESCAPE: case VK_BACK: Menu_Close(); break;
    }
}

void Menu_PadNav(int a) {
    if (screen == SCR_GAME) { GamePad(a); return; }
    if (screen == SCR_CHAR) { CharPad(a); return; }
    if (screen == SCR_GE) { GePad(a); return; }
    if (screen == SCR_PAUSE) { PauseNav(a); return; }
    if (listening) { if (a == MN_BACK) SettingsBack(); return; }
    switch (a) {
    case MN_UP: sel--; break;
    case MN_DOWN: sel++; break;
    case MN_LEFT: if (tab != TAB_KEYS) Activate(-1, false); return;
    case MN_RIGHT: if (tab != TAB_KEYS) Activate(+1, false); return;
    case MN_ACCEPT: Activate(+1, true); return;
    case MN_BACK: SettingsBack(); return;
    case MN_TABPREV: SetTab(TabPos(tab) - 1); return;
    case MN_TABNEXT: SetTab(TabPos(tab) + 1); return;
    case MN_RESET: ResetRow(); break;
    }
    confirmReset = false; if (!resPending && a != MN_RESET) status.clear();
    ClampSel(); Changed();
}

void Menu_Mouse(UINT msg, int x, int y, int wheel) {
    if (screen == SCR_GAME) { GameMouse(msg, x, y, wheel); return; }
    if (screen == SCR_CHAR) { CharMouse(msg, x, y, wheel); return; }
    if (screen == SCR_GE) { GeMouse(msg, x, y, wheel); return; }
    if (screen == SCR_PAUSE) {
        int hit = -1;
        for (int i = 0; i < PAUSE_N; i++) { RECT r = TileRect(i); if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) hit = i; }
        if (hit >= 0 && hit != pauseSel && msg == WM_MOUSEMOVE) { pauseSel = hit; Changed(); }
        if (msg == WM_LBUTTONDOWN && hit >= 0) PauseActivate(hit);
        if (msg == WM_RBUTTONDOWN) Menu_Close();
        return;
    }
    if (msg == WM_MOUSEWHEEL) { sel += wheel > 0 ? -3 : 3; sel = std::max(0, std::min(sel, RowCount() - 1)); ClampSel(); Changed(); return; }
    x -= MOx(); const int PANEL_R = MarbleR();
    int tw = g_companion ? 150 : 178, tx0 = PANEL_L + 40;
    int ht = -1;
    if (y >= TAB_T && y < TAB_B && x >= tx0 && x < tx0 + TabCountN() * (tw + 12)) ht = (x - tx0) / (tw + 12);
    if (ht != hoverTab) { hoverTab = ht; Changed(); }
    int row = -1;
    if (y >= ROWS_T && y < ROWS_T + VISIBLE_ROWS * ROW_H && x >= PANEL_L && x < PANEL_R) {
        row = scroll + (y - ROWS_T) / ROW_H;
        if (row >= RowCount()) row = -1;
    }
    if (listening) { if (msg == WM_RBUTTONDOWN) { listening = false; status = "Cancelled."; Changed(); } return; }
    if (msg == WM_MOUSEMOVE) { if (row >= 0 && row != sel) { sel = row; field = 0; Changed(); } return; }
    bool twoField = tab == TAB_PAD || tab == TAB_COMBO;
    if (msg == WM_LBUTTONDOWN) {
        if (ht >= 0 && ht < TabCountN()) { SetTab(ht); return; }
        if (row >= 0) { sel = row; Activate(+1, !twoField); }          // two-field rows: click changes the value
    } else if (msg == WM_RBUTTONDOWN) {
        if (row >= 0) { sel = row; if (twoField) Activate(+1, true); else if (tab != TAB_KEYS) Activate(-1, false); }   // right click: next field
        else SettingsBack();
    }
}

// ------------------------------------------------------------------ drawing helpers
// The menu is laid out in 1280x960 units. The bitmap it is drawn into can be any size
// (companion mode: the size it appears on screen), GDI scales the drawing itself, so no
// resampling pass is needed and text stays sharp.
static int canvasW = MENU_W, canvasH = MENU_H;
static bool canvasPremul = false, canvasBackdrop = true;
static bool fontsMade = false;
static HGDIOBJ origBmp = 0;
void Menu_SetCanvas(int w, int h, bool premultiplied, bool backdrop) {
    w = std::max(320, w); h = std::max(240, h);
    if (w != canvasW || h != canvasH) {
        canvasW = w; canvasH = h;
        if (mbmp) { if (mdc && origBmp) SelectObject(mdc, origBmp); DeleteObject(mbmp); mbmp = 0; px = nullptr; }
        redraw = true;
    }
    if (premultiplied != canvasPremul || backdrop != canvasBackdrop) { canvasPremul = premultiplied; canvasBackdrop = backdrop; redraw = true; }
}
void Menu_CanvasSize(int& w, int& h) { w = canvasW; h = canvasH; }
int Menu_LayoutW() { return LX(); }
void Menu_SetLayoutWidth(int lw) { lw = std::max((int)MENU_W, std::min(4 * (int)MENU_W, lw)); if (lw != g_lw) { g_lw = lw; if (mbmp) { if (mdc && origBmp) SelectObject(mdc, origBmp); DeleteObject(mbmp); mbmp = 0; px = nullptr; } redraw = true; } }

static void InitGdi() {
    if (mdc && mbmp) return;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = canvasW; bi.bmiHeader.biHeight = -canvasH;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    mbmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&px, NULL, 0);
    if (!mdc) mdc = CreateCompatibleDC(NULL);
    HGDIOBJ prev = SelectObject(mdc, mbmp);
    if (!origBmp) origBmp = prev;
    SetGraphicsMode(mdc, GM_ADVANCED);
    XFORM xf = {(float)canvasW / LX(), 0, 0, (float)canvasH / MENU_H, 0, 0};
    SetWorldTransform(mdc, &xf);
    SetBkMode(mdc, TRANSPARENT);
    if (fontsMade) return;
    fontsMade = true;
    // 5.70: the Graphics Enhancer's look (its Kodex menus): a book serif, titles in gold italics
    auto mk = [](int h, int w, const char* face, bool it = false) { return CreateFontA(-h, 0, 0, 0, w, it, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face); };
    fHuge = mk(66, FW_NORMAL, "Palatino Linotype", true);
    fTitle = mk(44, FW_NORMAL, "Palatino Linotype", true);
    fTab = mk(26, FW_NORMAL, "Palatino Linotype");
    fRow = mk(25, FW_NORMAL, "Palatino Linotype");
    fSmall = mk(21, FW_NORMAL, "Palatino Linotype");
    fBadge = mk(19, FW_BOLD, "Palatino Linotype");
    fGlyph = mk(44, FW_BOLD, "Palatino Linotype");
}

static void RRect(int l, int t, int r, int b, int rad, COLORREF fill, COLORREF border = CLR_INVALID, int bw = 1) {
    rad = std::min(rad, 9);                                // (5.70: the enhancer's square-ish panels and pills)
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, bw, border == CLR_INVALID ? fill : border);
    HGDIOBJ ob = SelectObject(mdc, br), op = SelectObject(mdc, pen);
    RoundRect(mdc, l, t, r, b, rad, rad);
    SelectObject(mdc, ob); SelectObject(mdc, op); DeleteObject(br); DeleteObject(pen);
}
static void Circle(int cx, int cy, int r, COLORREF fill) {
    HBRUSH br = CreateSolidBrush(fill); HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ ob = SelectObject(mdc, br), op = SelectObject(mdc, pen);
    Ellipse(mdc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(mdc, ob); SelectObject(mdc, op); DeleteObject(br); DeleteObject(pen);
}
static int TextW(const std::string& s, HFONT f) {
    SelectObject(mdc, f); SIZE sz; GetTextExtentPoint32A(mdc, s.c_str(), (int)s.size(), &sz); return sz.cx;
}
static void Text(int x, int y, const std::string& s, HFONT f, COLORREF c, UINT align = DT_LEFT, int w = 2000) {
    SelectObject(mdc, f); SetTextColor(mdc, c);
    RECT r = {x, y, x + w, y + 80};
    if (align == DT_RIGHT) r = RECT{x - w, y, x, y + 80};
    if (align == DT_CENTER) r = RECT{x - w / 2, y, x + w / 2, y + 80};
    DrawTextA(mdc, s.c_str(), -1, &r, align | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// 5.70: the settings panel as the enhancer's panels (black, thin gold frame, gold corner pieces)
static void GlassPanelEarly(int l, int t, int r, int b) {
    RRect(l, t, r, b, 0, C_PANEL, RGB(122, 100, 58), 2);
    RRect(l + 5, t + 5, r - 5, b - 5, 0, C_PANEL, RGB(70, 58, 38), 1);
    for (int k = 0; k < 4; k++) {
        int cx = (k & 1) ? r - 3 : l + 3, cy = (k & 2) ? b - 3 : t + 3;
        RRect(cx - 5, cy - 5, cx + 5, cy + 5, 0, RGB(214, 176, 96));
    }
}
static bool Modern();
// A controller face button (coloured circle) or a keyboard key cap, then a label. Returns new x.
static int Prompt(int x, int y, const char* button, const char* label) {
    bool pad = Pad_InUse();
    std::string b = button;
    if (pad && (b == "A" || b == "B" || b == "X" || b == "Y")) {
        COLORREF c = b == "A" ? RGB(96, 190, 90) : b == "B" ? RGB(220, 80, 70) : b == "X" ? RGB(70, 130, 230) : RGB(230, 190, 60);
        Circle(x + 15, y + 14, 15, c);
        Text(x + 15, y + 2, b, fBadge, RGB(250, 236, 196), DT_CENTER, 30);
        x += 38;
    } else {
        int w = std::max(34, TextW(b, fBadge) + 18);
        RRect(x, y, x + w, y + 29, 10, RGB(40, 34, 26), RGB(150, 126, 80));
        Text(x + w / 2, y + 3, b, fBadge, C_TEXT, DT_CENTER, w);
        x += w + 8;
    }
    Text(x, y + 2, label, fSmall, marble ? (Modern() ? RGB(206, 182, 128) : RGB(40, 27, 10)) : C_DIM);     // (8.53: dark ink on the marble)
    return x + TextW(label, fSmall) + 30;
}

// l,t,r,b in layout units. Black (unpainted) pixels get the backdrop alpha; with no backdrop
// (companion mode, a separate dim window does it) they become fully transparent.
static void ApplyAlpha(int l, int t, int r, int b, uint32_t inside, uint32_t outside) {
    if (!canvasBackdrop) outside = 0;
    int dl = l * canvasW / LX(), dr = r * canvasW / LX(), dt = t * canvasH / MENU_H, db = b * canvasH / MENU_H;
    for (int y = 0; y < canvasH; y++) {
        uint32_t* row = px + (size_t)y * canvasW;
        bool inY = y >= dt && y < db;
        for (int x = 0; x < canvasW; x++) {
            uint32_t c = row[x] & 0xFFFFFF;
            uint32_t a = (c == 0) ? outside : ((inY && x >= dl && x < dr) ? inside : 245);
            if (canvasPremul && a != 255) {
                if (a == 0) { row[x] = 0; continue; }
                uint32_t k = a * 257 + 1;                        // v*a/255 as multiply + shift
                c = ((((c >> 16) & 255) * k >> 16) << 16) | ((((c >> 8) & 255) * k >> 16) << 8) | ((c & 255) * k >> 16);
            }
            row[x] = c | a << 24;
        }
    }
}

// ------------------------------------------------------------------ pause screen
static void DrawPauseMarble();
static void DrawPause() {
    if (g_companion) { DrawPauseMarble(); return; }   // (8.83: the pause menu in the marble look)
    { RECT dev = {0, 0, canvasW, canvasH}; ModifyWorldTransform(mdc, NULL, MWT_IDENTITY); FillRect(mdc, &dev, (HBRUSH)GetStockObject(BLACK_BRUSH));
      XFORM xf = {(float)canvasW / LX(), 0, 0, (float)canvasH / MENU_H, 0, 0}; SetWorldTransform(mdc, &xf); }
    RECT t0 = TileRect(0);
    Text(t0.left, 92, "Paused", fHuge, C_ACCENT);
    Text(t0.left + 4, 170, "Might and Magic VI", fSmall, C_DIM);
    RECT tl = TileRect(P_COLS - 1);
    Text(tl.right, 120, Pad_InUse() ? "Controller" : (Pad_Connected() ? "Keyboard & mouse (controller connected)" : "Keyboard & mouse"), fSmall, C_DIM, DT_RIGHT, 500);

    for (int i = 0; i < PAUSE_N; i++) {
        const PauseItem& it = Items()[i];
        RECT r = TileRect(i);
        bool s = i == pauseSel;
        if (s) { r.left -= 6; r.top -= 6; r.right += 6; r.bottom += 6; }
        RRect(r.left, r.top, r.right, r.bottom, 26, s ? RGB(58, 50, 36) : RGB(16, 14, 12), s ? it.color : RGB(70, 58, 38), s ? 3 : 1);
        // glyph badge
        Circle(r.left + 46, r.top + 50, 28, s ? it.color : RGB(70, 58, 38));
        char g[2] = {it.glyph, 0};
        Text(r.left + 46, r.top + 24, g, fGlyph, s ? RGB(20, 16, 10) : it.color, DT_CENTER, 60);
        std::string k = ItemKeyName(it);
        if (!k.empty()) {
            int kw = std::max(30, TextW(k, fBadge) + 16);
            RRect(r.right - 18 - kw, r.top + 18, r.right - 18, r.top + 44, 9, RGB(44, 38, 30), RGB(122, 100, 58));
            Text(r.right - 18 - kw / 2, r.top + 20, k, fBadge, C_DIM, DT_CENTER, kw);
        }
        Text(r.left + 22, r.bottom - 74, it.title, fTab, s ? RGB(250, 236, 196) : C_TEXT, DT_LEFT, P_TW - 30);
        Text(r.left + 22, r.bottom - 42, it.sub, fSmall, C_DIM, DT_LEFT, P_TW - 30);
    }

    int y = TileRect(PAUSE_N - 1).bottom + 46, x = TileRect(0).left;
    bool pad = Pad_InUse();
    x = Prompt(x, y, pad ? "A" : "Enter", "Select");
    x = Prompt(x, y, pad ? "B" : "Esc", "Resume");
    x = Prompt(x, y, pad ? "D-pad" : "Arrows", "Move");
    Text(TileRect(P_COLS - 1).right, y + 2, "The game is paused while this menu is open", fSmall, C_DIM, DT_RIGHT, 600);
    ApplyAlpha(0, 0, MENU_W, MENU_H, 245, 200);
}

// ------------------------------------------------------------------ settings screen
static std::string DisplayLabel(int row) {
    static const char* n[D_COUNT] = {"Display mode", "Display", "Resolution", "Window size", "Aspect ratio", "Stretch to fill", "Window size", "Picture shape", "Image quality",
                                     "Mouse cursor", "VSync", "Controller", "Controller cursor speed", "Stick deadzone",
                                     "Keyboard remapping", "Intro videos", "Pause while in menus", "D-pad snaps in menus", "Cursor magnet", "Graphics output", "Enhancer HD world", "Refresh rate", "3D world on graphics card", "Restart to apply", "Render resolution", "Enhancer Full HD on graphics card", "Reset all bindings", "Back", "Esc key in the game", "Character screen", "HUD (party bar, minimap)", "Game patch (for comparing)"};
    if (g_companion && row == D_VSYNC) return "Frame rate";
    if (g_companion && row == D_DX9) return "Mode";
    return n[row];
}
static std::string DisplayValue(int row) {
    Config& c = g_cfg;
    switch (row) {
    case D_MODE:
        if (g_companion) {
            bool fs = c.compFull < 0 ? Companion_IsFullscreen() : c.compFull == 1;
            return fs ? "Full screen" : "Window";
        }
        return c.fullscreen ? "Fullscreen" : "Window";
    case D_WASPECT: {
        static const char* a[6] = {"Like the screen", "4:3", "16:10", "16:9", "21:9 (ultrawide)", "32:9 (super ultrawide)"};
        return a[c.aspect % 6];
    }
    case D_STRETCH:
        if (c.stretch && Gfx_Ready() && Gfx_Get(5) == 1) return "On - not used with the Full HD world";
        return c.stretch ? "On - fill the screen" : "Off - keep the shape (black bars)";
    case D_WINSIZE: {
        int fw, fh; Disp_AutoWindow(Disp_Target(), fw, fh);
        if (c.winW <= 0) return "Fit to screen  " + std::to_string(fw) + " x " + std::to_string(fh);
        std::string v = std::to_string(c.winW) + " x " + std::to_string(c.winH);
        MonDesc t = Disp_Target();
        int aw, ah; Disp_WorkClient(t, aw, ah);
        if (c.winW > aw || c.winH > ah) {
            double r = (double)c.winW / c.winH; int h2 = ah, w2 = (int)(h2 * r); if (w2 > aw) { w2 = aw; h2 = (int)(aw / r); }
            v += "  - bigger than the screen: " + std::to_string(w2) + " x " + std::to_string(h2) + " window, drawn at " + std::to_string(c.winW) + " x " + std::to_string(c.winH);
        }
        (void)fw; (void)fh;
        return v;
    }
    case D_MONITOR: {
        int n = (int)Disp_Monitors().size();
        return Disp_MonitorLabel(c.monitor) + (n > 1 ? "   (" + std::to_string(n) + " displays)" : "");
    }
    case D_RES: {
        if (g_companion) {
            int p = ResPick();
            bool fs = c.compFull < 0 ? Companion_IsFullscreen() : c.compFull == 1;
            DispMode d = Disp_Current(Disp_Target().dev);
            if (p <= 1) return std::string(p ? "Stretch to screen" : "Fit to screen") + "  (" + std::to_string(d.w) + " x " + std::to_string(d.h) + ")";
            ResSize r = ResList()[p];
            std::string v = std::to_string(r.w) + " x " + std::to_string(r.h);
            if (r.w == d.w && r.h == d.h) v += "  (the display's own)";
            else if (c.dx9Output == 2) v += "  - RTX: game picture at this size, RTX Remix's own resolution in ALT+X";
            else if (fs) v += r.h > d.h ? "  - drawn bigger, scaled down (sharper)" : "  - scaled to the screen";
            if (!fs) {
                MonDesc t = Disp_Target();
                int aw, ah; Disp_WorkClient(t, aw, ah);
                if (r.w > aw || r.h > ah) v += "  - window as big as fits, drawn at this size";
            }
            return v;
        }
        if (!c.fullscreen) return "Window mode - see Window size";
        if (c.resW <= 0) { int w, h; NativeSize(w, h); return "Monitor native  " + std::to_string(w) + " x " + std::to_string(h); }
        return std::to_string(c.resW) + " x " + std::to_string(c.resH) + "  (true fullscreen)";
    }
    case D_SCALE: return std::to_string(c.scale) + "x  (" + std::to_string(g_modeW * c.scale) + " x " + std::to_string(g_modeH * c.scale) + ")" + (c.fullscreen ? "  - window mode only" : "");
    case D_ASPECT: return c.shape == 0 ? "Keep 4:3" : c.shape == 1 ? "Fill screen" : "Sharp 4:3 (whole-number scale)";
    case D_FILTER: { static const char* f[4] = {"Sharp pixels", "Soft", "Crisp HD", "Smooth HD (edge upscaler)"}; return f[c.filter & 3]; }
    case D_CURSOR: return c.softCursor ? "Game cursor, scaled" : "Windows cursor";
    case D_VSYNC:
        if (g_companion) return c.vsync ? "VSync on - capped to the refresh rate" : "Unlocked frame rate (VSync off)";
        return c.vsync ? "On" : "Off";
    case D_HDGPU:
        if (!c.gpuWorld) return c.hdGpu ? "On (needs 3D world on graphics card)" : "Off - MM6 draws it on the CPU";
        return c.hdGpu ? "On - graphics card (Direct3D 9), outdoors" : "Off - MM6 draws it on the CPU";
    case D_GPUWORLD:
        if (c.dx9Output == 1) return "On - always in the regular mode (graphics card)";
        if (c.dx9Output == 0) return c.gpuWorld ? "On (needs Graphics output Direct3D 9 or RTX Remix)" : "Off";
        return c.gpuWorld ? "On - Direct3D 9 geometry (experimental)" : "Off - MM6's CPU picture";
    case D_GPUDRAW:
        if (c.gpuWorld && c.dx9Output != 0) return "Direct3D 9 (the 3D world is on the graphics card)";
        if (c.dx9Output == 2) return "Direct3D 9 - RTX Remix sees only Direct3D 9";
        if (c.dx9Output == 0) return c.gpuDraw ? "Graphics card (not used with DirectDraw)" : "Direct3D 9 only (not used with DirectDraw)";
        return c.gpuDraw ? "Graphics card - smooth, fastest" : "Direct3D 9 only - CPU effects";
    case D_HIHZ: {
        std::vector<DispMode> m = Disp_Modes(Disp_Target().dev); DispMode cur = Disp_Current(Disp_Target().dev);
        int w = c.resW > 0 ? c.resW : cur.w, h = c.resW > 0 ? c.resH : cur.h, best = 0;
        for (auto& d : m) if (d.w == w && d.h == h && d.hz > best) best = d.hz;
        if (c.resW > 0 && c.refresh > 1) return std::to_string(c.refresh) + " Hz (chosen with Resolution)";
        if (!c.hiHz) return "Leave as is" + (cur.hz > 1 ? "  (" + std::to_string(cur.hz) + " Hz now)" : std::string());
        return "Highest" + (best > 1 ? "  " + std::to_string(best) + " Hz" : std::string());
    }
    case D_PAD: return c.controllerOn ? (Pad_Connected() ? "On - connected" : "On - not detected") : "Off";
    case D_SPEED: return std::to_string(c.cursorSpeed);
    case D_DEADZONE: return std::to_string(c.deadzone) + "%";
    case D_REMAP: return c.remapOn ? "On" : "Off";
    case D_INTRO: return c.skipIntro ? "Skip at start" : "Play at start";
    case D_PAUSEOPT: return c.pauseInMenus ? "On" : "Off";
    case D_ESCMENU: return c.escNewMenu ? "MM6 DX9 game menu" : "Classic menu";
    case D_CHARNEW: return c.charNew ? "MM6 DX9" : "Classic";
    case D_HUDNEW: return c.hudNew ? "MM6 DX9" : "Graphics Enhancer's";
    case D_DX9: {
        static const char* o[3] = {"Normal - Direct3D 9", "Normal - Direct3D 9", "RTX - RTX Remix (d3d9.dll)"};
        std::string v = o[c.dx9Output % 3];
        if (c.dx9Output == 2 && !Companion_RemixPresent()) v += "  - not installed";
        if (restartSnapOk && c.dx9Output != restartSnap.dx9) v += "  (restarts)";
        return v;
    }
    case D_RESTART: return RestartPending() ? "Restart now  (else used from the next start)" : "Nothing waits for a new start";
    case D_PATCHSEL: { std::string ini = ExeDirPath() + "MM6_DX9.ini";
        if (GetPrivateProfileIntA("General", "PatchChoice", 0, ini.c_str()) == 1) return "GrayFace's alone  (select: next, restarts)";
        return GetPrivateProfileIntA("General", "GrayFaceEngine", 1, ini.c_str()) ? "GrayFace's engine + MM6 DX9  (select: next, restarts)" : "MM6 DX9's own alone  (select: next, restarts)"; }
    case D_RENDERRES: {
        if (!c.renderH) return "Fit to screen";
        static const char* n[] = {"640 x 480", "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160"};
        static const int hs[] = {480, 720, 1080, 1440, 2160}, ws[] = {640, 1280, 1920, 2560, 3840};
        for (int k = 0; k < 5; k++) if (hs[k] == c.renderH) {
            int w = ((int)(c.renderH * Disp_WorldRatio() + 4) / 8) * 8;
            std::string v = std::string(n[k]) + " - scaled to the screen";
            if (abs(w - ws[k]) > 8) v += "  (" + std::to_string(w) + " x " + std::to_string(c.renderH) + " at the game's shape)";
            return v;
        }
        return std::to_string(c.renderH) + " lines";
    }
    case D_SNAPDPAD: return c.snapDpad ? "On" : "Off";
    case D_SNAPMAG: return c.snapMagnet ? "On" : "Off";
    }
    return "";
}
static std::string DisplayHelp(int row) {
    switch (row) {
    case D_RES: return g_companion ? "Fit to screen: the screen's own size. Stretch: the same, 4:3 menus fill the screen. A size: drawn at it and scaled to the screen (full screen), or a window of it."
                                   : "Monitor native uses your desktop resolution. Other entries switch the display to that mode.";
    case D_MONITOR: return "Which screen the game is shown on.";
    case D_WASPECT: return "The game's shape: screen, window and 3D world together (icons stay clickable). 16:9 removes the black bands of 16:9 menus on a 16:10 screen. Used from the next start.";
    case D_STRETCH: return "Stretches the 4:3 picture over the screen. Not with the Full HD world: the enhancer's interface would no longer match the click areas.";
    case D_WINSIZE: return "Size of the game window (inside the frame): Fit to screen, or 640x480 ... 3840x2160 - the game takes that shape. Bigger than the screen: the window fits the screen and the picture is drawn at the chosen size.";
    case D_MODE: return g_companion ? "Window or full screen (borderless full screen; F4 does the same)." : "Window or full screen.";
    case D_ASPECT: return "MM6 is drawn at 640 x 480; this sets how that picture fits your screen.";
    case D_FILTER: return "Crisp HD: sharp without uneven pixels.  Smooth HD: rounds jagged edges on text and the interface.";
    case D_CURSOR: return "Scaled keeps MM6's cursor the right size on large screens.";
    case D_INTRO: return "Takes effect the next time you start the game with launch.exe. Any key or button also skips a video.";
    case D_PAUSEOPT: return "Freezes the game while the pause menu or settings are open.";
    case D_HUDNEW: return "MM6 DX9: MM6 DX9's own party bar, minimap with compass and monsters, clock and menu button, drawn at the window's full resolution over the Graphics Enhancer's New HUD (which stays on underneath: its Full HD world needs it). Click a hero to select, again for the character screen; the minimap opens the map.";
    case D_CHARNEW: return "MM6 DX9: when MM6 opens a character screen (a portrait, the Inventory key, the pause hub), MM6 DX9's own screen shows instead - stats, skills, inventory (hold an item to move it or mix it), equipment, awards; mouse, keyboard and controller, in RTX Remix too.";
    case D_ESCMENU: return "MM6 DX9 game menu: Esc in the game view opens MM6 DX9's own menu (save, load, graphics, controls) - drawn over the game, so it shows in RTX Remix too. Its Classic menu entry still opens MM6's / the enhancer's. F9 opens the graphics settings directly.";
    case D_DX9: return g_cfg.dx9Output == 2
        ? "RTX mode: RTX Remix (its d3d9.dll and .trex folder next to MM6.exe) at any resolution, in a window or full screen. The game restarts to switch."
        : "Normal mode: everything drawn with Direct3D 9 (DxWrapper). The game restarts to switch.";
    case D_VSYNC: return g_companion ? "Unlocked: frames go out as fast as they are drawn (DxWrapper, the enhancer and MM6 DX9 all stop waiting for the display)." : "";
    case D_GPUDRAW: return "Graphics card: the enhancer draws its HD world with OpenGL - texture and edge smoothing, effects on the card. Direct3D 9 only: slower and blockier.";
    case D_HDGPU: return "The enhancer's Full HD world (what MM6 uses for clicks on the world and menu backdrops) drawn by the graphics card through Direct3D 9 instead of by MM6 on the CPU. Outdoors; dungeons stay on the CPU.";
    case D_GPUWORLD: return "Terrain, buildings, dungeons, monsters, trees and items drawn as real 3D on the graphics card - what RTX Remix captures. Needs Full HD.";
    case D_HIHZ: return "Highest: launch.exe switches the display to its highest refresh rate (e.g. 144 Hz) while the game runs; Windows puts it back after.";
    case D_RENDERRES: return "Fit to screen: drawn with as many pixels as the screen / window shows. 640x480 - 3840x2160: drawn at that size and scaled to the screen (4K on a smaller screen = sharper). Resolution sets the display mode itself.";
    case D_PATCHSEL: return "Which patch runs the game: GrayFace's engine with MM6 DX9's additions on top (his timing, movement, mouse look and fixes; MM6 DX9's moved keys, analog controller, memory and extras), MM6 DX9's own patch alone, or GrayFace's MM6patch.dll alone. Restarts the game at once - save first. The picture, menus and controller stay on every way.";
    case D_RESTART: return "Never needed: display and resolution changes are used at once (Normal mode). Mode, aspect ratio, frame rate and RTX picture size are used from the next start - this restarts now (unsaved progress is lost).";
    case D_SNAPDPAD: return "In menus (character screen, spellbook, shops ...) the D-pad jumps the cursor between buttons. Game view: hold LB + D-pad.";
    case D_SNAPMAG: return "When you let go of the right stick, the cursor settles onto a button right next to it.";
    case D_PAD: return g_companion ? "Display, resolution and Full HD are handled by MM6 DX9." : "";
    }
    return "";
}

// (8.53: one row's words - shared by both looks of the settings screen; custom: the value has its own < > markers)
static void RowStrings(int i, bool s, std::string& label, std::string& val, bool& changed, bool& cyc, bool& custom) {
    if (tab == TAB_GAME) {                                            // (8.86)
        if (i < 0 || i >= GF_N) return;
        const GfRow& r = gfRows[i]; label = r.label; val = GfValue(r); cyc = !r.isKey; changed = GfGet(r) != r.def; (void)s; (void)custom;
        return;
    }
    {
        if (tab == TAB_PAD) {
            label = g_padNames[i];
            std::string a1 = ShortBind(g_cfg.pad[i]), a2 = g_cfg.pad2[i] != BC_NONE ? ShortBind(g_cfg.pad2[i]) : "";
            if (s && !listening) {
                custom = true;
                if (field == 0) val = "< " + a1 + " >" + (a2.empty() ? "   + 2nd action" : "   +   " + a2);
                else val = a1 + "   +   < " + (a2.empty() ? "(nothing)" : a2) + " >";
            } else val = a2.empty() ? BindName(g_cfg.pad[i]) : a1 + "  +  " + a2;
        } else if (tab == TAB_COMBO) {
            const Config::Combo& c = g_cfg.combos[i];
            label = "Combo " + std::to_string(i + 1);
            if (c.mod == COMBO_UNUSED) val = s ? "< add a combo >" : "(empty)";
            else {
                std::string f0 = g_padShort[c.mod], f1 = g_padShort[c.btn], f2 = c.code != BC_NONE ? ShortBind(c.code) : "(choose action)";
                if (s && !listening) {
                    if (field == 0) f0 = "< " + f0 + " >"; else if (field == 1) f1 = "< " + f1 + " >"; else f2 = "< " + f2 + " >";
                }
                val = "Hold " + f0 + "  +  press " + f1 + "   =   " + f2;
            }
            custom = true;
        }
        else if (tab == TAB_GFX && EnhTab()) { const EnhRow& r = EnhAt(i); label = r.label; val = EnhValue(r); cyc = true; changed = EnhGet(r) != EnhDef(r); }
        else if (tab == TAB_GFX && i < (int)gfxVis.size() && gfxVis[i] < 0) {
            const RtxRow& q = rtxRows[-1 - gfxVis[i]]; label = std::string("RTX: ") + q.label; cyc = true;
            val = RtxConfGet(q.key, q.def) ? "On" : "Off";
        }
        else if (tab == TAB_GFX) {
            const GfxRow& r = gfxRows[i < (int)gfxVis.size() ? gfxVis[i] : 0]; label = r.label; cyc = true;
            int v = Gfx_Get(r.id);
            val = !Gfx_Ready() ? "not connected" : (v >= 0 && v < r.n) ? r.names[v] : (r.id == 0 ? "Custom" : "?");
            if (r.id == 6 && Gfx_Ready() && Gfx_Get(31) == 1 && v == 1) val += "  (unavailable - using software)";
            if ((r.id == 5 || r.id == 7) && g_cfg.gpuWorld) val += "  (kept on: the 3D world on the graphics card needs it)";
            if (r.id == 28 && Gfx_Ready() && v >= 0 && v != 2) {
                if (true) val += "  (off: needs the enhancer's OpenGL renderer - only Direct3D 9 draws)";
                else if (g_cfg.dx9Output != 0 && !g_cfg.gpuDraw) val += "  (off: Options > Enhancer HD world is Direct3D 9 only)";
                else if (Gfx_Get(31) == 1) val += "  (graphics card renderer unavailable)";
                else if (Gfx_Get(6) != 1) val += "  (needs Renderer: Graphics card)";
                else if (Gfx_Get(29) == 1) val += "  (active)";
                else val += "  (shows outdoors in the Full HD world)";
            }
            if (r.id == 6 || r.id == 3) val += "  (off: Direct3D 9 draws)";
            // the enhancer's supersampling works on the 640x480 view only; Full HD frames skip it
            if (r.id == 2 && Gfx_Ready() && v > 0 && Gfx_Get(5) == 1) val += "  (inactive in Full HD)";
            if (r.id == 25 && Gfx_Ready() && v >= 0) {
                int act = Gfx_Get(26), given = Gfx_Get(27), want = v == 4 ? 480 : v == 3 ? given : v == 2 ? 1584 : v == 1 ? 1440 : 1080;
                if (act > 0 && act != want && act != given) val += "  (after restart)";
                if (act > 0 && given > 0 && act == given && given != want) val += "  (" + std::to_string(given) + " lines: aspect ratio limit)";
            }
        }
        else if (tab == TAB_KEYS) {
            label = g_actions[i].name; val = KeyName(g_cfg.keyPhys[i]);
            changed = g_cfg.keyPhys[i] != g_actions[i].vk;
            if (changed) val += "   (was " + KeyName(g_actions[i].vk) + ")";
        } else { int d = DRow(i); label = DisplayLabel(d); val = DisplayValue(d); cyc = d < D_RESET; }
    }
}
static std::string FooterInfo() {
    std::string info = status;
    if (info.empty() && tab == TAB_DISPLAY) info = DisplayHelp(DRow(sel));
    if (info.empty() && tab == TAB_GAME && sel >= 0 && sel < GF_N) info = std::string(gfRows[sel].help) + (gfRows[sel].isKey ? "  (Enter: press the new key.)" : "") + "  MM6 DX9's patch, MM6.ini - used from the next start.";
    if (info.empty() && tab == TAB_PAD) info = "Each button can do two things at once: action 1 + action 2. Switch between them with A / Enter.";
    if (info.empty() && tab == TAB_COMBO) info = "Hold the first button, press the second. The held button still does its own action when tapped alone.";
    if (info.empty() && tab == TAB_GFX && EnhTab()) { if (sel >= 0 && sel < ENH_N) info = std::string(EnhHelp(EnhAt(sel))) + (EnhAt(sel).live ? "" : "  (Used from the next start.)"); }
    if (info.empty() && tab == TAB_GFX && !EnhTab()) {
        if (!Gfx_Ready()) info = Gfx_Diagnosis();
        else if (sel < (int)gfxVis.size()) info = gfxVis[sel] < 0 ? rtxRows[-1 - gfxVis[sel]].help : gfxRows[gfxVis[sel]].help;
    }
    if (info.empty() && tab == TAB_KEYS) info = g_companion ? "These are MM6 DX9's key bindings (MM6.ini). Changes apply the next time you start the game."
                                                            : "Pick a game action and press your key. Keys already in use swap places.";
    return info;
}
static void DrawSettingsMarble();
static void DrawSettings() {
    if (marble) { DrawSettingsMarble(); return; }
    { RECT dev = {0, 0, canvasW, canvasH}; ModifyWorldTransform(mdc, NULL, MWT_IDENTITY); FillRect(mdc, &dev, (HBRUSH)GetStockObject(BLACK_BRUSH));
      XFORM xf = {(float)canvasW / LX(), 0, 0, (float)canvasH / MENU_H, 0, 0}; SetWorldTransform(mdc, &xf); }
    GlassPanelEarly(PANEL_L, PANEL_T, PANEL_R, PANEL_B);
    Text(PANEL_L + 44, PANEL_T + 30, "Settings", fTitle, C_ACCENT);
    Text(PANEL_R - 44, PANEL_T + 44, settingsFromPause ? "Pause menu  >  Settings" : (g_companion ? "Back opens this menu" : "F11 / Back opens this menu"), fSmall, C_DIM, DT_RIGHT, 600);

    // tabs as pills, with bumper hints
    bool pad = Pad_InUse();
    int tw = g_companion ? 150 : 178, tx = PANEL_L + 40;
    for (int i = 0; i < TabCountN(); i++) {
        int l = tx + i * (tw + 12);
        bool s = TabAt(i) == tab;
        if (s) RRect(l, TAB_T, l + tw, TAB_B, 46, C_ACCENT);
        else if (i == hoverTab) RRect(l, TAB_T, l + tw, TAB_B, 46, RGB(44, 38, 30));
        Text(l + tw / 2, TAB_T + 10, TabName(TabAt(i)), fTab, s ? C_ACCENT_DARK : C_DIM, DT_CENTER, tw);
    }
    {
        int x = tx + TabCountN() * (tw + 12) + 10;
        if (pad) { Prompt(x, TAB_T + 10, "LB", ""); Prompt(x + 60, TAB_T + 10, "RB", "switch tab"); }
        else Prompt(x, TAB_T + 10, "Tab", "switch tab");
    }

    int n = RowCount();
    for (int v = 0; v < VISIBLE_ROWS; v++) {
        int i = scroll + v; if (i >= n) break;
        int y = ROWS_T + v * ROW_H;
        bool s = i == sel;
        if (s) {
            RRect(PANEL_L + 30, y, PANEL_R - 34, y + ROW_H - 4, 18, listening ? RGB(92, 70, 32) : C_SEL);
            RRect(PANEL_L + 30, y + 8, PANEL_L + 36, y + ROW_H - 12, 6, C_ACCENT);
        }
        std::string label, val; bool changed = false, cyc = false, custom = false;
        RowStrings(i, s, label, val, changed, cyc, custom);
        Text(PANEL_L + 56, y + 6, label, fRow, s ? RGB(250, 236, 196) : C_TEXT, DT_LEFT, (tab == TAB_PAD || tab == TAB_COMBO) ? 290 : 440);
        if (s && listening) val = "press a key...";
        int vr = PANEL_R - 64;
        if (custom) {
            bool empty = tab == TAB_COMBO && g_cfg.combos[i].mod == COMBO_UNUSED;
            Text(PANEL_R - 64, y + 6, val, fRow, s ? RGB(250, 236, 196) : (empty ? C_DIM : C_TEXT), DT_RIGHT, 700);
        } else if (s && cyc && !listening) {
            Text(vr, y + 4, ">", fTab, C_ACCENT, DT_RIGHT, 30);
            int w = TextW(val, fRow);
            Text(vr - 30, y + 6, val, fRow, RGB(250, 236, 196), DT_RIGHT, 600);
            Text(vr - 40 - w, y + 4, "<", fTab, C_ACCENT, DT_RIGHT, 30);
        } else Text(vr, y + 6, val, fRow, changed ? C_ACCENT : (s ? RGB(250, 236, 196) : C_DIM), DT_RIGHT, 600);
    }
    if (n > VISIBLE_ROWS) {
        int trackT = ROWS_T, trackB = ROWS_T + VISIBLE_ROWS * ROW_H;
        int th = (trackB - trackT) * VISIBLE_ROWS / n;
        int ty = trackT + (trackB - trackT - th) * scroll / std::max(1, n - VISIBLE_ROWS);
        RRect(PANEL_R - 26, trackT, PANEL_R - 20, trackB, 6, RGB(36, 30, 22));
        RRect(PANEL_R - 26, ty, PANEL_R - 20, ty + th, 6, C_ACCENT);
    }

    int fy = ROWS_T + VISIBLE_ROWS * ROW_H + 12;
    RRect(PANEL_L + 30, fy, PANEL_R - 30, fy + 1, 1, C_LINE);
    std::string info = FooterInfo();
    if (!info.empty()) Text(PANEL_L + 50, fy + 14, info, fSmall, status.empty() ? C_DIM : C_ACCENT, DT_LEFT, PANEL_R - PANEL_L - 100);
    int x = PANEL_L + 50, y = fy + 56;
    if (pad) {
        bool two = tab == TAB_PAD || tab == TAB_COMBO;
        if (two) { x = Prompt(x, y, "A", "Next field"); x = Prompt(x, y, "D-pad", "Change"); }
        else x = Prompt(x, y, "A", tab == TAB_KEYS ? "Rebind" : "Change");
        if (tab != TAB_DISPLAY && tab != TAB_GFX) x = Prompt(x, y, "X", tab == TAB_COMBO ? "Clear" : "Reset");
        x = Prompt(x, y, "B", "Back");
    } else {
        if (tab == TAB_PAD || tab == TAB_COMBO) {
            x = Prompt(x, y, "Enter", "Next field"); x = Prompt(x, y, "< >", "Change"); x = Prompt(x, y, "Space", "Bind a key");
        } else {
            x = Prompt(x, y, "Enter", tab == TAB_KEYS ? "Rebind" : "Change");
            if (tab != TAB_KEYS) x = Prompt(x, y, "< >", "Change");
        }
        if (tab != TAB_DISPLAY && tab != TAB_GFX) x = Prompt(x, y, "Del", tab == TAB_COMBO ? "Clear" : "Reset");
        x = Prompt(x, y, "Esc", "Back");
    }
    ApplyAlpha(PANEL_L, PANEL_T, PANEL_R, PANEL_B, 248, 190);
}



// ================================================================== 8.53: the settings in the game menu's marble and gold
// Laid out in the same 1280 x 960 units as the other look (the same rows, tabs and mouse places), centred in a layout as
// wide as the window, over the game menu's marble wall with its gold frame; plates of lightened / darkened marble in gold
// frames, gold lettering, the chosen row as the game menu's hot button.
bool WideMenu_Marble(uint32_t* dst, int W, int H);
static HFONT mfTitle, mfTab, mfRow, mfSmall; static bool mfMade = false;
static void MarbleFonts() {
    if (mfMade) return; mfMade = true;
    auto mk = [](int h) { return CreateFontA(-h, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Georgia"); };
    mfTitle = mk(70); mfTab = mk(27); mfRow = mk(25); mfSmall = mk(20);
}
static void MXform() { int ox = MOx(); XFORM xf = {(float)canvasW / LX(), 0, 0, (float)canvasH / MENU_H, (float)ox * canvasW / LX(), 0}; SetWorldTransform(mdc, &xf); }
static void MDev(int l, int t, int r, int b, int& dl, int& dt, int& dr, int& db) {
    int ox = MOx(); dl = (l + ox) * canvasW / LX(); dr = (r + ox) * canvasW / LX(); dt = t * canvasH / MENU_H; db = b * canvasH / MENU_H;
    dl = std::max(0, dl); dt = std::max(0, dt); dr = std::min(canvasW, dr); db = std::min(canvasH, db);
}
static void MFrame(int l, int t, int r, int b, COLORREF c, int w) { for (int i = 0; i < w; i++) { HBRUSH br = CreateSolidBrush(c); RECT rc = {l + i, t + i, r - i, b - i}; FrameRect(mdc, &rc, br); DeleteObject(br); } }
static void MGoldFrame(int l, int t, int r, int b, int w) {      // (in layout units: dark, gold, light gold, gold, dark - as the game menu's)
    MFrame(l, t, r, b, RGB(70, 48, 16), w);
    MFrame(l + w, t + w, r - w, b - w, RGB(196, 150, 60), w);
    MFrame(l + 2 * w, t + 2 * w, r - 2 * w, b - 2 * w, RGB(255, 228, 140), 1);
    MFrame(l + 2 * w + 1, t + 2 * w + 1, r - 2 * w - 1, b - 2 * w - 1, RGB(160, 112, 40), w);
    MFrame(l + 3 * w + 1, t + 3 * w + 1, r - 3 * w - 1, b - 3 * w - 1, RGB(40, 30, 14), 1);
}
// 8.78: the settings in the new look (as the new game screen): the title painting softened and darkened behind, dark
//  glass plates with a gold hairline, cream and gold lettering. [Display] ModernSettings=0: the marble and gold again.
static bool Modern() { return marble && DxIni("ModernSettings", 0) != 0; }   // (8.81: the marble look by default again)
static void MPlateModern(int l, int t, int r, int b, float shade, int w) {
    GdiFlush(); int dl, dt, dr, db; MDev(l, t, r, b, dl, dt, dr, db);
    float k = shade >= 1.15f ? 0.62f : shade >= 1.03f ? 0.52f : 0.38f; int lift = shade >= 1.15f ? 30 : shade >= 1.03f ? 14 : 0;
    for (int y = dt; y < db; y++) { uint32_t* row = px + (size_t)y * canvasW; float vy = db > dt ? (float)(y - dt) / (db - dt) : 0; int lf = (int)(lift * (1 - vy));
        for (int x = dl; x < dr; x++) { uint32_t c = row[x];
            int R = (int)(((c >> 16) & 255) * k) + 6 + lf, G = (int)(((c >> 8) & 255) * k) + 5 + lf * 85 / 100, B = (int)((c & 255) * k) + 4 + lf * 6 / 10;
            row[x] = (uint32_t)std::min(255, R) << 16 | (uint32_t)std::min(255, G) << 8 | (uint32_t)std::min(255, B); } }
    if (w > 0) { MFrame(l, t, r, b, shade >= 1.15f ? RGB(255, 222, 130) : RGB(200, 160, 80), 1);
                 if (w > 1 && r - l > 16 && b - t > 16) MFrame(l + 4, t + 4, r - 4, b - 4, RGB(90, 72, 40), 1); }
}
static void MPlate(int l, int t, int r, int b, float shade, int w = 2) {
    if (Modern()) { MPlateModern(l, t, r, b, shade, w); return; }
    GdiFlush(); int dl, dt, dr, db; MDev(l, t, r, b, dl, dt, dr, db);
    for (int y = dt; y < db; y++) { uint32_t* row = px + (size_t)y * canvasW; for (int x = dl; x < dr; x++) { uint32_t c = row[x];
        row[x] = (uint32_t)std::min(255, (int)(((c >> 16) & 255) * shade)) << 16 | (uint32_t)std::min(255, (int)(((c >> 8) & 255) * shade)) << 8 | (uint32_t)std::min(255, (int)((c & 255) * shade)); } }
    if (w > 0) MGoldFrame(l, t, r, b, w);
}
static void MGold(const std::string& t, RECT r, HFONT f, bool hot, UINT al = DT_CENTER) {   // gold lettering: dark edge, deep gold, light top
    SelectObject(mdc, f); UINT fl = al | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
    if (Modern()) {   // (8.78: soft dark edge, warm gold - brighter, near cream, when chosen)
        SetTextColor(mdc, RGB(8, 6, 4)); for (int dy = 0; dy <= 2; dy++) for (int dx = -1; dx <= 1; dx++) { RECT q = r; OffsetRect(&q, dx, dy); DrawTextA(mdc, t.c_str(), -1, &q, fl); }
        SetTextColor(mdc, hot ? RGB(255, 236, 180) : RGB(226, 186, 104)); DrawTextA(mdc, t.c_str(), -1, &r, fl); return;
    }
    SetTextColor(mdc, RGB(20, 12, 4));
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { RECT q = r; OffsetRect(&q, dx + 1, dy + 1); DrawTextA(mdc, t.c_str(), -1, &q, fl); }
    SetTextColor(mdc, hot ? RGB(220, 70, 40) : RGB(176, 124, 34)); DrawTextA(mdc, t.c_str(), -1, &r, fl);
    RECT q = r; OffsetRect(&q, 0, -1); SetTextColor(mdc, hot ? RGB(255, 140, 90) : RGB(255, 222, 120)); DrawTextA(mdc, t.c_str(), -1, &q, fl);
}
static COLORREF ModernInk(COLORREF c) {   // (8.78: the marble's dark inks as light ones on the glass)
    int lum = (GetRValue(c) * 3 + GetGValue(c) * 6 + GetBValue(c)) / 10; if (lum >= 110) return c;
    if (GetRValue(c) > GetGValue(c) + 50) return RGB(255, 168, 96);           // (a changed value: warm orange)
    return lum < 35 ? RGB(236, 226, 200) : RGB(206, 182, 128);                // (labels cream, values soft gold)
}
static void MInk(const std::string& t, RECT r, HFONT f, COLORREF c, UINT al) { if (Modern()) c = ModernInk(c); SelectObject(mdc, f); SetTextColor(mdc, c); DrawTextA(mdc, t.c_str(), -1, &r, al | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS); }
static void DrawSettingsMarble() {
    const int PANEL_R = MarbleR();
    MarbleFonts();
    ModifyWorldTransform(mdc, NULL, MWT_IDENTITY);
    { bool WideMenu_ModernBg(uint32_t* dst, int W, int H);
      bool ok = Modern() ? WideMenu_ModernBg(px, canvasW, canvasH) : WideMenu_Marble(px, canvasW, canvasH);
      if (!ok) { RECT dev = {0, 0, canvasW, canvasH}; FillRect(mdc, &dev, (HBRUSH)GetStockObject(GRAY_BRUSH)); } }
    if (!Modern()) { int w = std::max(2, canvasH / 160);                       // the window's gold frame (device pixels)
      auto fr = [&](int i, COLORREF c, int ww) { for (int k = 0; k < ww; k++) { HBRUSH br = CreateSolidBrush(c); RECT rc = {i + k, i + k, canvasW - i - k, canvasH - i - k}; FrameRect(mdc, &rc, br); DeleteObject(br); } };
      fr(0, RGB(70, 48, 16), w); fr(w, RGB(196, 150, 60), w); fr(2 * w, RGB(255, 228, 140), std::max(1, w / 2)); fr(2 * w + std::max(1, w / 2), RGB(160, 112, 40), w); fr(3 * w + std::max(1, w / 2), RGB(40, 30, 14), std::max(1, w / 2)); }
    MXform();
    // title
    MPlate(PANEL_L + 230, 22, PANEL_R - 230, 108, 1.08f, 3);
    { RECT r = {PANEL_L + 230, 24, PANEL_R - 230, 106}; MGold("Settings", r, mfTitle, false); }
    // tabs
    int tw = g_companion ? 150 : 178, tx = PANEL_L + 40;
    for (int i = 0; i < TabCountN(); i++) {
        int l = tx + i * (tw + 12); bool sl = TabAt(i) == tab, hv = i == hoverTab;
        MPlate(l, TAB_T, l + tw, TAB_B, sl ? 1.16f : hv ? 1.06f : 0.92f, 2);
        RECT r = {l, TAB_T, l + tw, TAB_B}; MGold(TabName(TabAt(i)), r, mfTab, sl);
    }
    { bool pad = Pad_InUse(); int x = tx + TabCountN() * (tw + 12) + 10; if (pad) { Prompt(x, TAB_T + 10, "LB", ""); Prompt(x + 60, TAB_T + 10, "RB", "tab"); } else Prompt(x, TAB_T + 10, "Tab", "next tab"); }
    // rows on a darker plate
    int listB = ROWS_T + VISIBLE_ROWS * ROW_H;
    MPlate(PANEL_L + 18, ROWS_T - 10, PANEL_R - 18, listB + 8, 0.86f, 3);
    int n = RowCount();
    for (int v = 0; v < VISIBLE_ROWS; v++) {
        int i = scroll + v; if (i >= n) break;
        int y = ROWS_T + v * ROW_H; bool s = i == sel;
        std::string label, val; bool changed = false, cyc = false, custom = false;
        RowStrings(i, s, label, val, changed, cyc, custom);
        if (s && listening) val = "press a key...";
        if (s) MPlate(PANEL_L + 30, y, PANEL_R - 34, y + ROW_H - 3, 1.22f, 1);
        bool two = tab == TAB_PAD || tab == TAB_COMBO;
        RECT lr = {PANEL_L + 50, y, PANEL_L + 50 + (two ? 300 : 460), y + ROW_H - 3};
        RECT vr = {PANEL_L + (two ? 360 : 520), y, PANEL_R - 64, y + ROW_H - 3};
        if (s) {
            MGold(label, lr, mfRow, false, DT_LEFT);
            if (cyc && !custom && !listening) { MGold("<  " + val + "  >", vr, mfRow, true, DT_RIGHT); }
            else MGold(val, vr, mfRow, true, DT_RIGHT);
        } else {
            MInk(label, lr, mfRow, RGB(40, 27, 10), DT_LEFT);
            MInk(val, vr, mfRow, changed ? RGB(120, 52, 18) : RGB(66, 46, 18), DT_RIGHT);
        }
    }
    if (n > VISIBLE_ROWS) {
        int th = (listB - ROWS_T) * VISIBLE_ROWS / n, ty = ROWS_T + (listB - ROWS_T - th) * scroll / std::max(1, n - VISIBLE_ROWS);
        MPlate(PANEL_R - 30, ROWS_T, PANEL_R - 22, listB, 0.7f, 0);
        MPlate(PANEL_R - 31, ty, PANEL_R - 21, ty + th, 1.25f, 1);
    }
    // what the row does, and the keys
    int fy = listB + 16;
    MPlate(PANEL_L + 18, fy, PANEL_R - 18, fy + 92, 0.95f, 2);
    std::string info = FooterInfo();
    if (!info.empty()) { RECT r = {PANEL_L + 40, fy + 6, PANEL_R - 40, fy + 46}; MInk(info, r, mfSmall, status.empty() ? RGB(40, 27, 10) : RGB(150, 50, 16), DT_LEFT); }
    int x = PANEL_L + 40, y = fy + 52; bool pad = Pad_InUse();
    if (pad) {
        bool two = tab == TAB_PAD || tab == TAB_COMBO;
        if (two) { x = Prompt(x, y, "A", "Next field"); x = Prompt(x, y, "D-pad", "Change"); } else x = Prompt(x, y, "A", tab == TAB_KEYS ? "Rebind" : "Change");
        if (tab != TAB_DISPLAY && tab != TAB_GFX) x = Prompt(x, y, "X", tab == TAB_COMBO ? "Clear" : "Reset");
        x = Prompt(x, y, "B", "Back");
    } else {
        if (tab == TAB_PAD || tab == TAB_COMBO) { x = Prompt(x, y, "Enter", "Next field"); x = Prompt(x, y, "< >", "Change"); x = Prompt(x, y, "Space", "Bind a key"); }
        else { x = Prompt(x, y, "Enter", tab == TAB_KEYS ? "Rebind" : "Change"); if (tab != TAB_KEYS) x = Prompt(x, y, "< >", "Change"); }
        if (tab != TAB_DISPLAY && tab != TAB_GFX) x = Prompt(x, y, "Del", tab == TAB_COMBO ? "Clear" : "Reset");
        x = Prompt(x, y, "Esc", "Back to the game menu");
    }
    GdiFlush();
    for (size_t k = 0, e = (size_t)canvasW * canvasH; k < e; k++) px[k] |= 0xFF000000u;   // (solid: it is the whole screen)
}

// 8.83: the pause menu (F10) in the marble look of the settings and the game menu: marble, gold-framed plates, gold
//  lettering; the same tiles, keys and places as before (so the mouse and controller work as they did)
static void DrawPauseMarble() {
    bool was = marble; marble = true;
    MarbleFonts();
    ModifyWorldTransform(mdc, NULL, MWT_IDENTITY);
    if (!WideMenu_Marble(px, canvasW, canvasH)) { RECT dev = {0, 0, canvasW, canvasH}; FillRect(mdc, &dev, (HBRUSH)GetStockObject(GRAY_BRUSH)); }
    { int w = std::max(2, canvasH / 160);
      auto fr = [&](int i, COLORREF c, int ww) { for (int k = 0; k < ww; k++) { HBRUSH br = CreateSolidBrush(c); RECT rc = {i + k, i + k, canvasW - i - k, canvasH - i - k}; FrameRect(mdc, &rc, br); DeleteObject(br); } };
      fr(0, RGB(70, 48, 16), w); fr(w, RGB(196, 150, 60), w); fr(2 * w, RGB(255, 228, 140), std::max(1, w / 2)); fr(2 * w + std::max(1, w / 2), RGB(160, 112, 40), w); }
    MXform();
    RECT t0 = TileRect(0), tl = TileRect(P_COLS - 1);
    MPlate(t0.left + 160, 70, tl.right - 160, 178, 1.08f, 3);
    { RECT r = {t0.left + 160, 72, tl.right - 160, 150}; MGold("Paused", r, mfTitle, false); }
    { RECT r = {t0.left + 160, 142, tl.right - 160, 176}; MInk(Pad_InUse() ? "Controller" : (Pad_Connected() ? "Keyboard & mouse (controller connected)" : "Keyboard & mouse"), r, mfSmall, RGB(66, 46, 18), DT_CENTER); }
    for (int i = 0; i < PAUSE_N; i++) {
        const PauseItem& it = Items()[i];
        RECT r = TileRect(i); bool sl = i == pauseSel;
        if (sl) { r.left -= 6; r.top -= 6; r.right += 6; r.bottom += 6; }
        MPlate(r.left, r.top, r.right, r.bottom, sl ? 1.2f : 0.94f, sl ? 3 : 2);
        MXform();
        Circle(r.left + 46, r.top + 50, 26, sl ? it.color : RGB(120, 92, 44));
        char g[2] = {it.glyph, 0};
        Text(r.left + 46, r.top + 25, g, fGlyph, sl ? RGB(20, 16, 10) : RGB(250, 232, 180), DT_CENTER, 60);
        std::string k = ItemKeyName(it);
        if (!k.empty()) { int kw = std::max(30, TextW(k, fBadge) + 16); RECT kr = {r.right - 18 - kw, r.top + 18, r.right - 18, r.top + 44}; MInk(k, kr, mfSmall, RGB(66, 46, 18), DT_RIGHT); }
        RECT tr = {r.left + 20, r.bottom - 80, r.right - 10, r.bottom - 46}, sr = {r.left + 20, r.bottom - 46, r.right - 10, r.bottom - 14};
        if (sl) MGold(it.title, tr, mfTab, true, DT_LEFT); else MInk(it.title, tr, mfTab, RGB(40, 27, 10), DT_LEFT);
        MInk(it.sub, sr, mfSmall, RGB(66, 46, 18), DT_LEFT);
    }
    int y = TileRect(PAUSE_N - 1).bottom + 30;
    MPlate(t0.left, y - 10, tl.right, y + 46, 0.95f, 2);
    MXform();
    int x = t0.left + 20; bool pad = Pad_InUse();
    x = Prompt(x, y + 2, pad ? "A" : "Enter", "Select");
    x = Prompt(x, y + 2, pad ? "B" : "Esc", "Resume");
    x = Prompt(x, y + 2, pad ? "D-pad" : "Arrows", "Move");
    { RECT r = {x + 10, y, tl.right - 20, y + 34}; MInk("The game is paused while this menu is open", r, mfSmall, RGB(66, 46, 18), DT_RIGHT); }
    GdiFlush();
    for (size_t k = 0, e = (size_t)canvasW * canvasH; k < e; k++) px[k] |= 0xFF000000u;
    marble = was;
}

// ================================================================== 4.48: MM6 DX9's own game menu and graphics settings
// An overlay of MM6 DX9's own (its design, not the Graphics Enhancer's artwork): drawn into this menu's picture and shown
// in the layered window over the game, so it is there in RTX Remix as in Normal mode; mouse, keyboard and controller.
// Game menu: Esc in the game view (or the pause hub's "Game menu"). Its Save / Load / New / Quit open MM6's own screens:
// MM6's game menu is opened (Esc to the game) and the bridge script fires the button's action there (Game.Actions).
// Graphics: the Graphics Enhancer's settings in five pages, applied live through the bridge (as the Graphics tab).
static const COLORREF G_GOLD = RGB(214, 176, 96), G_GOLD_DIM = RGB(122, 100, 58), G_GLASS = RGB(8, 7, 6), G_GLASS2 = RGB(16, 14, 12);
static const COLORREF G_SEL = RGB(66, 56, 38), G_TEXT = RGB(232, 222, 196), G_DIM = RGB(160, 148, 122);
enum { GA_RESUME, GA_SAVE, GA_LOAD, GA_QSAVE, GA_QLOAD, GA_GE, GA_SETTINGS, GA_CLASSIC, GA_NEW, GA_QUIT };
struct GmItem { const char* title; const char* sub; int act; };
static const GmItem gmItems[] = {
    {"Resume", "Back to the game", GA_RESUME},
    {"Save game", "Pick a slot and save", GA_SAVE},
    {"Load game", "Pick a saved game", GA_LOAD},
    {"Quick save", "Save to the quick slot", GA_QSAVE},
    {"Quick load", "Load the quick save", GA_QLOAD},
    {"Graphics", "Graphics Enhancer settings", GA_GE},
    {"Controls & display", "Controller, keys, screen", GA_SETTINGS},
    {"Classic menu", "MM6's own game menu", GA_CLASSIC},
    {"New game", "Start a new party", GA_NEW},
    {"Quit game", "Leave Might and Magic VI", GA_QUIT},
};
static const int GM_N = sizeof(gmItems) / sizeof(gmItems[0]);
static int gmSel = 0, gmConfirm = -1;
static const int GM_L = 330, GM_R = 950, GM_T = 96, GM_B = 900, GM_Y0 = 214, GM_H = 58;

struct GeCat { const char* name; const char* sub; int ids[12]; };
static const GeCat geCats[] = {
    {"World & display", "Full HD, interface, view", {0, 24, 25, 5, 7, 6, 8, 9, 10, 22, -1}},
    {"Image quality", "Edges, filtering, textures", {1, 2, 3, 4, -1}},
    {"Sky & light", "Clouds, sun, shadows, night", {28, 11, 12, 13, 23, 16, 15, -1}},
    {"Water", "Reflections, waves, mist", {17, 18, 19, -1}},
    {"Nature & life", "Grass, birds, particles", {20, 21, 14, -1}},
};
static const int GE_NCAT = sizeof(geCats) / sizeof(geCats[0]);
static int geCat = 0, geSel = 0; static bool geFromGame = false;
static const int GE_L = 70, GE_R = 1210, GE_T = 50, GE_B = 910, GE_CX = 100, GE_CW = 300, GE_CY0 = 176, GE_CH = 86;
static const int GE_RX = 430, GE_RR = 1180, GE_RY0 = 176, GE_RH = 52;

static int GeCount(int c) { int n = 0; while (n < 12 && geCats[c].ids[n] >= 0) n++; return n; }
static const GfxRow* GeRow(int id) { for (int i = 0; i < GFX_N; i++) if (gfxRows[i].id == id) return &gfxRows[i]; return nullptr; }
// settings the 3D world on the graphics card does not use (its picture replaces the enhancer's; in RTX mode RTX Remix
// path-traces shadows, reflections and light itself) - launch.exe keeps them off while it is on
static const char* GeNotUsed(int id) {
    if (!g_companion || !g_cfg.gpuWorld) return nullptr;
    static const int ids[] = {1, 2, 11, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22};
    for (int k : ids) if (k == id) return g_cfg.dx9Output == 2 ? ((id == 12 || id == 15 || id == 16 || id == 17) ? "RTX Remix does this" : "not used with RTX") : "off with the GPU world";
    return nullptr;
}

// 5.63: MM6 DX9's own game menu (the blue one) is never opened - the Graphics Enhancer's game menu is the only one
void Menu_OpenGame() { gmSel = 0; gmConfirm = -1; }
// 8.83: the old graphics screen retired - everything on it is on the settings' World & effects tab
void Menu_OpenGraphics() {
    if (g_companion) { settingsFromPause = false; marble = true; marbleOv = true; tab = TAB_GFX; sel = 0; scroll = 0; OpenScreen(SCR_SETTINGS); return; }
    geFromGame = false; geCat = 0; geSel = 0; OpenScreen(SCR_GE);
}

// 5.55: opened over MM6's own game menu (the enhancer did not draw its own - ddraw.dll's replaces it): MM6's menu is
// already open, so its buttons are pressed directly; leaving this one closes MM6's too (companion.cpp)
bool g_menuOverNative = false, g_menuNativeDone = false;
static void GameActivate(int i) {
    int a = gmItems[i].act;
    if (g_menuOverNative && a != GA_GE && a != GA_SETTINGS && a != GA_RESUME) {
        if ((a == GA_NEW || a == GA_QUIT) && gmConfirm != i) {
            gmConfirm = i; status = a == GA_NEW ? "Start a new game? Unsaved progress is lost - select again to confirm." : "Quit the game? Unsaved progress is lost - select again to confirm.";
            Changed(); return;
        }
        gmConfirm = -1; status.clear();
        g_menuNativeDone = true;
        switch (a) {
        case GA_SAVE: Gfx_NativeAction(126); break;
        case GA_LOAD: Gfx_NativeAction(125); break;
        case GA_NEW: Gfx_NativeAction(124); break;
        case GA_QUIT: Gfx_NativeAction(132); break;
        case GA_QSAVE: Gfx_NativeAction(123); Pad_TapKey(BC_RAWKEY | GF_Key("QuickSavesKey", VK_F11)); break;
        case GA_QLOAD: Gfx_NativeAction(123); Pad_TapKey(BC_RAWKEY | GF_Key("QuickLoadKey", VK_F8)); break;
        case GA_CLASSIC: break;                          // (MM6's own menu stays, as it is)
        }
        Menu_Close();
        return;
    }
    if ((a == GA_NEW || a == GA_QUIT) && gmConfirm != i) {
        gmConfirm = i; status = a == GA_NEW ? "Start a new game? Unsaved progress is lost - select again to confirm." : "Quit the game? Unsaved progress is lost - select again to confirm.";
        Changed(); return;
    }
    gmConfirm = -1; status.clear();
    switch (a) {
    case GA_RESUME: Menu_Close(); return;
    case GA_GE: geFromGame = true; geCat = 0; geSel = 0; screen = SCR_GE; Changed(); return;
    case GA_SETTINGS: settingsFromPause = true; settingsFromGame = true; screen = SCR_SETTINGS; sel = 0; scroll = 0; if (!g_companion) R_ListModes(modes); SnapRestart(); Changed(); return;
    case GA_QSAVE: Menu_Close(); Pad_TapKey(BC_RAWKEY | GF_Key("QuickSavesKey", VK_F11)); return;
    case GA_QLOAD: Menu_Close(); Pad_TapKey(BC_RAWKEY | GF_Key("QuickLoadKey", VK_F8)); return;
    case GA_CLASSIC: Menu_Close(); Pad_TapKey(BC_RAWKEY | VK_ESCAPE); return;
    case GA_SAVE: case GA_LOAD: case GA_NEW: case GA_QUIT: {
        // MM6's game-menu buttons (their actions): its game menu opens with Esc, the script presses the button there
        int act = a == GA_SAVE ? 126 : a == GA_LOAD ? 125 : a == GA_NEW ? 124 : 132;
        Gfx_NativeAction(act);
        Menu_Close(); Pad_TapKey(BC_RAWKEY | VK_ESCAPE);
        return;
    }
    }
}
static void GameNav(int a) {
    switch (a) {
    case MN_UP: gmSel = (gmSel + GM_N - 1) % GM_N; break;
    case MN_DOWN: gmSel = (gmSel + 1) % GM_N; break;
    case MN_ACCEPT: GameActivate(gmSel); return;
    case MN_BACK: Menu_Close(); return;
    default: return;
    }
    if (gmConfirm != gmSel) { gmConfirm = -1; status.clear(); }
    Changed();
}
static void GameKey(int vk) {
    switch (vk) {
    case VK_UP: GameNav(MN_UP); break;
    case VK_DOWN: GameNav(MN_DOWN); break;
    case VK_RETURN: case VK_SPACE: GameNav(MN_ACCEPT); break;
    case VK_ESCAPE: case VK_BACK: Menu_Close(); break;
    case VK_F9: GameActivate(5); break;
    }
}
static void GamePad(int a) { GameNav(a); }
static void GameMouse(UINT msg, int x, int y, int wheel) {
    int hit = -1;
    if (x >= GM_L + 20 && x < GM_R - 20 && y >= GM_Y0 && y < GM_Y0 + GM_N * GM_H) hit = (y - GM_Y0) / GM_H;
    if (msg == WM_MOUSEWHEEL) { GameNav(wheel > 0 ? MN_UP : MN_DOWN); return; }
    if (msg == WM_MOUSEMOVE && hit >= 0 && hit != gmSel) { gmSel = hit; if (gmConfirm != gmSel) { gmConfirm = -1; status.clear(); } Changed(); }
    if (msg == WM_LBUTTONDOWN && hit >= 0) { gmSel = hit; GameActivate(hit); }
    if (msg == WM_RBUTTONDOWN) Menu_Close();
}

static void GeBack() { if (geFromGame) { screen = SCR_GAME; status.clear(); Changed(); } else Menu_Close(); }
static void GeChange(int dir) {
    if (!Gfx_Ready()) { status = Gfx_Diagnosis(); Changed(); return; }
    const GfxRow* r = GeRow(geCats[geCat].ids[geSel]);
    if (!r) return;
    int v = Gfx_Get(r->id); if (v < 0 || v >= r->n) v = (dir > 0) ? -1 : 0;
    v = ((v + dir) % r->n + r->n) % r->n;
    Gfx_Set(r->id, v);
    status = std::string(r->label) + ": " + r->names[v] + (g_cfg.pauseInMenus ? " - applied when you return to the game." : " - applied.");
    if (r->id == 25) RestartNote();
    Changed();
}
static void GeNav(int a) {
    int n = GeCount(geCat);
    switch (a) {
    case MN_UP: geSel = (geSel + n - 1) % n; break;
    case MN_DOWN: geSel = (geSel + 1) % n; break;
    case MN_LEFT: GeChange(-1); return;
    case MN_RIGHT: case MN_ACCEPT: GeChange(+1); return;
    case MN_TABPREV: geCat = (geCat + GE_NCAT - 1) % GE_NCAT; geSel = 0; break;
    case MN_TABNEXT: geCat = (geCat + 1) % GE_NCAT; geSel = 0; break;
    case MN_BACK: GeBack(); return;
    default: return;
    }
    status.clear(); Changed();
}
static void GeKey(int vk) {
    switch (vk) {
    case VK_UP: GeNav(MN_UP); break;
    case VK_DOWN: GeNav(MN_DOWN); break;
    case VK_LEFT: GeNav(MN_LEFT); break;
    case VK_RIGHT: GeNav(MN_RIGHT); break;
    case VK_RETURN: case VK_SPACE: GeNav(MN_ACCEPT); break;
    case VK_TAB: GeNav((GetKeyState(VK_SHIFT) & 0x8000) ? MN_TABPREV : MN_TABNEXT); break;
    case VK_PRIOR: GeNav(MN_TABPREV); break;
    case VK_NEXT: GeNav(MN_TABNEXT); break;
    case VK_ESCAPE: case VK_BACK: GeBack(); break;
    case VK_F9: Menu_Close(); break;
    }
}
static void GePad(int a) { GeNav(a); }
static void GeMouse(UINT msg, int x, int y, int wheel) {
    if (msg == WM_MOUSEWHEEL) { GeNav(wheel > 0 ? MN_UP : MN_DOWN); return; }
    int cat = -1, row = -1;
    if (x >= GE_CX && x < GE_CX + GE_CW && y >= GE_CY0 && y < GE_CY0 + GE_NCAT * GE_CH) cat = (y - GE_CY0) / GE_CH;
    if (x >= GE_RX && x < GE_RR && y >= GE_RY0 && y < GE_RY0 + GeCount(geCat) * GE_RH) row = (y - GE_RY0) / GE_RH;
    if (msg == WM_MOUSEMOVE && row >= 0 && row != geSel) { geSel = row; Changed(); }
    if (msg == WM_LBUTTONDOWN) {
        if (cat >= 0 && cat != geCat) { geCat = cat; geSel = 0; status.clear(); Changed(); }
        else if (row >= 0) { geSel = row; GeChange(+1); }
    }
    if (msg == WM_RBUTTONDOWN) { if (row >= 0) { geSel = row; GeChange(-1); } else GeBack(); }
}

// a glass panel with a gold frame and corner marks
static void GlassPanel(int l, int t, int r, int b) {
    // 5.70: as the enhancer's panels: black, a thin gold frame, small gold corner pieces
    RRect(l, t, r, b, 0, G_GLASS, G_GOLD_DIM, 2);
    RRect(l + 5, t + 5, r - 5, b - 5, 0, G_GLASS, RGB(70, 58, 38), 1);
    for (int k = 0; k < 4; k++) {
        int cx = (k & 1) ? r - 3 : l + 3, cy = (k & 2) ? b - 3 : t + 3;
        RRect(cx - 5, cy - 5, cx + 5, cy + 5, 0, G_GOLD);
    }
}
static void Wrap(int l, int t, int r, int b, const std::string& s, HFONT f, COLORREF c) {
    SelectObject(mdc, f); SetTextColor(mdc, c);
    RECT rc = {l, t, r, b};
    DrawTextA(mdc, s.c_str(), -1, &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
}
static void Blank() {
    RECT dev = {0, 0, canvasW, canvasH}; ModifyWorldTransform(mdc, NULL, MWT_IDENTITY); FillRect(mdc, &dev, (HBRUSH)GetStockObject(BLACK_BRUSH));
    XFORM xf = {(float)canvasW / LX(), 0, 0, (float)canvasH / MENU_H, 0, 0}; SetWorldTransform(mdc, &xf);
}
static void DrawGame() {
    Blank();
    GlassPanel(GM_L, GM_T, GM_R, GM_B);
    Text((GM_L + GM_R) / 2, GM_T + 34, "Might and Magic VI", fSmall, G_DIM, DT_CENTER, 560);
    Text((GM_L + GM_R) / 2, GM_T + 58, "Game Menu", fTitle, G_GOLD, DT_CENTER, 560);
    RRect(GM_L + 60, GM_Y0 - 14, GM_R - 60, GM_Y0 - 12, 2, G_GOLD_DIM);
    for (int i = 0; i < GM_N; i++) {
        int y = GM_Y0 + i * GM_H;
        bool s = i == gmSel, warn = gmItems[i].act == GA_NEW || gmItems[i].act == GA_QUIT;
        if (s) {
            RRect(GM_L + 26, y + 4, GM_R - 26, y + GM_H - 4, 16, G_SEL, gmConfirm == i ? RGB(220, 90, 70) : G_GOLD, 2);
            RRect(GM_L + 34, y + 14, GM_L + 40, y + GM_H - 14, 4, gmConfirm == i ? RGB(220, 90, 70) : G_GOLD);
        }
        COLORREF tc = s ? RGB(255, 248, 230) : (warn ? RGB(214, 150, 130) : G_TEXT);
        Text(GM_L + 56, y + 14, gmItems[i].title, fTab, tc, DT_LEFT, 250);
        Text(GM_R - 46, y + 18, gmItems[i].sub, fSmall, s ? G_GOLD : G_DIM, DT_RIGHT, 270);
    }
    int y = GM_Y0 + GM_N * GM_H + 8;
    if (!status.empty()) Text((GM_L + GM_R) / 2, y, status, fSmall, gmConfirm >= 0 ? RGB(240, 140, 110) : G_GOLD, DT_CENTER, 580);
    int x = GM_L + 40; y = GM_B - 56;
    x = Prompt(x, y, Pad_InUse() ? "A" : "Enter", "Select");
    x = Prompt(x, y, Pad_InUse() ? "B" : "Esc", "Back");
    if (!Pad_InUse()) Prompt(x, y, "F9", "Graphics");
    ApplyAlpha(GM_L, GM_T, GM_R, GM_B, 238, 170);
}
static void DrawGe() {
    Blank();
    GlassPanel(GE_L, GE_T, GE_R, GE_B);
    Text(GE_L + 46, GE_T + 40, "Graphics", fTitle, G_GOLD);
    std::string mode = !g_companion ? "" : g_cfg.dx9Output == 2 ? (g_cfg.gpuWorld ? "RTX Remix  -  3D world on the graphics card" : "RTX Remix") : (g_cfg.gpuWorld ? "Direct3D 9  -  3D world on the graphics card" : "Direct3D 9");
    Text(GE_R - 46, GE_T + 52, "Graphics Enhancer settings, applied live" + (mode.empty() ? std::string() : "   |   " + mode), fSmall, G_DIM, DT_RIGHT, 900);
    RRect(GE_L + 40, GE_CY0 - 22, GE_R - 40, GE_CY0 - 20, 2, G_GOLD_DIM);
    // pages
    for (int c = 0; c < GE_NCAT; c++) {
        int y = GE_CY0 + c * GE_CH; bool s = c == geCat;
        RRect(GE_CX, y + 4, GE_CX + GE_CW, y + GE_CH - 6, 18, s ? G_SEL : G_GLASS2, s ? G_GOLD : RGB(70, 58, 38), s ? 2 : 1);
        Text(GE_CX + 24, y + 14, geCats[c].name, fTab, s ? RGB(255, 248, 230) : G_TEXT, DT_LEFT, GE_CW - 40);
        Text(GE_CX + 24, y + 46, geCats[c].sub, fSmall, s ? G_GOLD : G_DIM, DT_LEFT, GE_CW - 40);
    }
    if (Pad_InUse()) { int y = GE_CY0 + GE_NCAT * GE_CH + 12; int x = Prompt(GE_CX + 10, y, "LB", "Page"); Prompt(x - 14, y, "RB", ""); }
    // the page's settings
    bool ready = Gfx_Ready();
    int n = GeCount(geCat);
    for (int i = 0; i < n; i++) {
        const GfxRow* r = GeRow(geCats[geCat].ids[i]);
        if (!r) continue;
        int y = GE_RY0 + i * GE_RH; bool s = i == geSel;
        if (s) RRect(GE_RX, y + 3, GE_RR, y + GE_RH - 3, 16, G_SEL, G_GOLD, 2);
        const char* nu = GeNotUsed(r->id);
        Text(GE_RX + 22, y + 12, r->label, fRow, nu ? G_DIM : (s ? RGB(255, 248, 230) : G_TEXT), DT_LEFT, 380);
        int v = ready ? Gfx_Get(r->id) : -1;
        std::string val = (v >= 0 && v < r->n) ? r->names[v] : (ready ? "-" : "...");
        int vw = std::max(150, TextW(val, fRow) + 70), vr = GE_RR - 18;
        RRect(vr - vw, y + 8, vr, y + GE_RH - 8, 14, s ? RGB(70, 60, 40) : G_GLASS2, s ? G_GOLD : RGB(92, 76, 48));
        Text(vr - vw + 14, y + 11, "<", fRow, s ? G_GOLD : G_DIM);
        Text(vr - 14, y + 11, ">", fRow, s ? G_GOLD : G_DIM, DT_RIGHT, 30);
        Text(vr - vw / 2, y + 12, val, fRow, s ? RGB(255, 248, 230) : G_TEXT, DT_CENTER, vw - 50);
        if (nu) Text(vr - vw - 16, y + 15, nu, fSmall, RGB(160, 148, 122), DT_RIGHT, 220);
    }
    // help for the selected setting
    int hy = GE_RY0 + 10 * GE_RH + 14;
    RRect(GE_RX, hy, GE_RR, hy + 108, 16, G_GLASS2, RGB(70, 58, 38));
    if (const GfxRow* r = GeRow(geCats[geCat].ids[std::min(geSel, n - 1)])) {
        std::string h = r->help[0] ? r->help : "";
        if (const char* nu = GeNotUsed(r->id)) h = std::string(g_cfg.dx9Output == 2 ? "With RTX Remix and the 3D world on the graphics card this is " : "With the 3D world on the graphics card this is ") + "kept off (" + nu + "). " + h;
        if (h.empty()) h = r->label;
        Wrap(GE_RX + 20, hy + 12, GE_RR - 20, hy + 100, h, fSmall, G_DIM);
    }
    if (!ready) Text(GE_RX, hy + 118, Gfx_Diagnosis(), fSmall, RGB(240, 140, 110), DT_LEFT, GE_RR - GE_RX);
    else if (!status.empty()) Text(GE_RX, hy + 118, status, fSmall, G_GOLD, DT_LEFT, GE_RR - GE_RX);
    int x = GE_L + 40, y = GE_B - 52;
    bool pad = Pad_InUse();
    x = Prompt(x, y, pad ? "D-pad" : "Arrows", "Move / change");
    x = Prompt(x, y, pad ? "A" : "Enter", "Next value");
    if (!pad) x = Prompt(x, y, "Tab", "Page");
    x = Prompt(x, y, pad ? "B" : "Esc", geFromGame ? "Game menu" : "Close");
    ApplyAlpha(GE_L, GE_T, GE_R, GE_B, 240, 170);
}


// ================================================================== 4.49: MM6 DX9's own character screen
// Opens by itself when MM6 opens its character screen (a portrait, the Inventory key, the pause hub's Inventory) and
// covers it; closing it closes MM6's too (Esc to the game). The data comes from the bridge script as text
// (Gfx_CharData), the item pictures and class emblems from MM6's own icons.lod. The game is not paused by it (MM6's
// character screen stops the game time itself; the script has to keep running to send the party).
// Shows; does not move items yet: Y / C hides it until MM6's screen is left, to move items there.
struct CStat { std::string name; int a = 0, b = 0; };
struct CItem { int idx = 0, num = 0, estat = -1, skill = -1; char where = 'B'; int x = 0, y = 0, w = 1, h = 1, value = 0; bool broken = false, ident = true; std::string pic, name, notes, stats; };
struct CHero {
    bool ok = false; std::string name, cls, cond, melee, meleeDmg, ranged, rangedDmg;
    int face = 0, clsIdx = 0, level = 0, levelBase = 0, hp = 0, fhp = 1, sp = 0, fsp = 0, ac = 0, age = 0, skillPts = 0; long long exp = 0;
    std::vector<CStat> stats, res, skills; std::vector<std::string> awards; std::vector<CItem> items;
};
static CHero heroes[4]; static int chGold = 0, chFood = 0, chSeq = -1;
static int chHero = 0, chTab = 0, chScroll = 0, chCx = 0, chCy = 0; static bool chSuppressed = false, chEscOnClose = true;
static DWORD chLeftMm6 = 0;                               // 8.03: when MM6's own character screen was left
static const char* chTabs[6] = {"Stats", "Skills", "Inventory", "Equipment", "Awards", "Chest"};
// 8.04: a chest open in MM6 is a page of this screen ("Chest" - shown only while one is open)
struct CChestItem { int idx = 0, x = 0, y = 0, w = 1, h = 1, value = 0; bool ident = true; std::string pic, name, notes; };
static int chChestId = -1, chChestW = 9, chChestH = 9; static std::vector<CChestItem> chChest;
#define CH_NTAB (chChestId >= 0 ? 6 : 5)
static int chEq = 1, chPend = 0, chHeld = 0; static std::string chStatus;
static std::vector<std::string> Split(const std::string& l, char c) {
    std::vector<std::string> v; size_t a = 0;
    for (;;) { size_t b = l.find(c, a); v.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; }
    return v;
}
static int I(const std::vector<std::string>& v, size_t k) { return k < v.size() ? atoi(v[k].c_str()) : 0; }
static std::string S(const std::vector<std::string>& v, size_t k) { return k < v.size() ? v[k] : std::string(); }
static bool CharLoad(int* tabOut = nullptr, int* playerOut = nullptr) {
    std::string t; int seq, tab, pl;
    if (!Gfx_CharData(t, seq, tab, pl)) return false;
    if (tabOut) *tabOut = tab; if (playerOut) *playerOut = pl;
    if (seq == chSeq) return true;
    chSeq = seq;
    for (auto& h : heroes) h = CHero();
    chChestId = -1; chChest.clear();
    for (const std::string& l : Split(t, '\n')) {
        auto v = Split(l, '\t');
        if (v.empty()) continue;
        if (v[0] == "G") { chGold = I(v, 1); chFood = I(v, 2); continue; }
        if (v[0] == "C") { chChestId = I(v, 1); chChestW = std::max(1, std::min(20, I(v, 2))); chChestH = std::max(1, std::min(20, I(v, 3))); continue; }
        if (v[0] == "J") { CChestItem c; c.idx = I(v, 1); c.x = I(v, 2); c.y = I(v, 3); c.w = std::max(1, I(v, 4)); c.h = std::max(1, I(v, 5)); c.pic = S(v, 6); c.name = S(v, 7); c.value = I(v, 8); c.notes = S(v, 9); c.ident = I(v, 10) != 0; chChest.push_back(c); continue; }
        int i = I(v, 1); if (i < 0 || i > 3) continue;
        CHero& h = heroes[i];
        if (v[0] == "P") {
            h.ok = true; h.name = S(v, 2); h.cls = S(v, 3); h.clsIdx = I(v, 4); h.level = I(v, 5); h.levelBase = I(v, 6);
            h.hp = I(v, 7); h.fhp = std::max(1, I(v, 8)); h.sp = I(v, 9); h.fsp = I(v, 10); h.ac = I(v, 11); h.age = I(v, 12);
            h.exp = atoll(S(v, 13).c_str()); h.skillPts = I(v, 14); h.cond = S(v, 15);
            h.melee = S(v, 16); h.meleeDmg = S(v, 17); h.ranged = S(v, 18); h.rangedDmg = S(v, 19); h.face = I(v, 20);
        } else if (v[0] == "T") h.stats.push_back({S(v, 2), I(v, 3), I(v, 4)});
        else if (v[0] == "R") h.res.push_back({S(v, 2), I(v, 3), I(v, 4)});
        else if (v[0] == "K") h.skills.push_back({S(v, 2), I(v, 3), I(v, 4)});
        else if (v[0] == "A") h.awards.push_back(S(v, 2));
        else if (v[0] == "I") {
            CItem it; it.idx = I(v, 2); it.where = S(v, 3).empty() ? 'B' : S(v, 3)[0]; it.x = I(v, 4); it.y = I(v, 5); it.w = std::max(1, I(v, 6)); it.h = std::max(1, I(v, 7));
            it.pic = S(v, 8); it.name = S(v, 9); it.value = I(v, 10); it.notes = S(v, 11); it.broken = I(v, 12) != 0; it.ident = I(v, 13) != 0;
            it.num = I(v, 14); it.estat = v.size() > 15 ? I(v, 15) : -1; it.skill = v.size() > 16 ? I(v, 16) : -1; it.stats = v.size() > 17 ? S(v, 17) : "";
            h.items.push_back(it);
        }
    }
    return true;
}
void Menu_CharWatch() {
    int scr = Gfx_Screen();
    if (scr != 7 && scr != 10) { chSuppressed = false; if (screen != SCR_CHAR) Gfx_CharWant(0); return; }   // (8.04: a chest too)
    if (!g_companion || !g_cfg.charNew || chSuppressed) return;
    if (Menu_IsOpen()) { if (screen != SCR_CHAR) { static DWORD w = 0; if (NowMs() - w > 5000) { w = NowMs(); Diag("Character screen: MM6's is up but another MM6 DX9 menu is open - not shown"); } } return; }
    Gfx_CharWant(1);                                          // (8.00: the party is asked for at once)
    int tab = 0, pl = 0;
    if (!CharLoad(&tab, &pl)) { static DWORD w = 0; if (NowMs() - w > 3000) { w = NowMs(); Diag("Character screen: waiting for the party from the bridge script"); } return; }
    if (scr == 10 && chChestId < 0) { static DWORD w = 0; if (NowMs() - w > 3000) { w = NowMs(); Diag("Character screen: waiting for the chest from the bridge script"); } return; }
    chTab = scr == 10 ? 5 : tab == 101 ? 1 : tab == 103 ? 2 : tab == 102 ? 4 : 0; chStatus.clear(); chPend = 0;
    chHero = (pl >= 0 && pl < 4) ? pl : 0; chScroll = 0; chCx = chCy = 0; chEscOnClose = true;
    Gfx_CharWant(1);
    g_menuNoPause = true; OpenScreen(SCR_CHAR); g_menuNoPause = false;
    // 8.03: one character screen - MM6's own is left at once (the game is paused by the bridge script instead), so
    //  there is nothing of MM6's under this one; it closes with this one's Esc
    chEscOnClose = false;
    Gfx_Command(12, 0, 0, 0, 0, nullptr);
    Pad_TapKey(BC_RAWKEY | VK_ESCAPE);
    chLeftMm6 = NowMs();
    Diag("Character screen: MM6 DX9's own is the character screen (hero %d, page %d%s) - MM6's closed, the game paused", chHero, chTab, scr == 10 ? ", a chest" : "");
}
bool Menu_CharSuppressed() { return chSuppressed; }
static void CharTick() {
    // (8.03: MM6's screen is left on purpose - closed only when MM6 goes to another screen than the game view)
    { static DWORD away = 0; int sc = Gfx_Screen(); if (sc != 7 && sc != 0 && NowMs() - chLeftMm6 > 1500) { if (!away) away = NowMs(); else if (NowMs() - away > 400) { away = 0; Menu_Close(); return; } } else away = 0; }
    static DWORD last = 0; DWORD t = NowMs();
    if (t - last < 250) return;
    last = t;
    int old = chSeq;
    CharLoad();
    if (chSeq != old) { if (chTab >= CH_NTAB) chTab = 2; Changed(); }
    int code;
    if (chPend && Gfx_CommandResult(chPend, code)) {
        chPend = 0;
        chStatus = code == 0 ? "Done." : code == 1 ? "No room in the backpack." : code == 2 ? "This hero lacks the skill to use that." : code == 4 ? "Something is already in MM6's hand - put it down first." : "That cannot be done.";
        Changed();
    }
}
static void CharClosing() {
    Gfx_CharWant(0);
    Gfx_Command(13, 0, 0, 0, 0, nullptr);                   // (8.03: the game goes on)
    if (Gfx_Screen() == 7) { chSuppressed = true; Pad_TapKey(BC_RAWKEY | VK_ESCAPE); }   // (MM6's, if it is still up)
}
static void CharHero(int d) { chHero = (chHero + d + 4) % 4; chScroll = 0; chStatus.clear(); Changed(); }
static void CharTab(int d) { chTab = (chTab + d + CH_NTAB) % CH_NTAB; chScroll = 0; chStatus.clear(); Changed(); }
static void CharMove(int dx, int dy) {
    if (chTab == 2) {
        chCx = std::max(0, std::min(14, chCx + dx));            // column 14: the equipment list
        int rows = chCx == 14 ? 16 : 9;
        chCy = ((chCy + dy) % rows + rows) % rows;
        if (chCx == 14 && dx > 0) chCy = std::min(chCy, 15);
    } else if (chTab == 5) {                                // 8.04: the chest's grid
        chCx = ((chCx + dx) % chChestW + chChestW) % chChestW; chCy = ((chCy + dy) % chChestH + chChestH) % chChestH;
    } else if (chTab == 3) {
        // the doll's slots: left column 0..7, right column 8..15 (eqOrder)
        int col = chEq / 8, r = chEq % 8;
        if (dx) col = (col + dx + 2) % 2;
        r = (r + dy + 8) % 8;
        chEq = col * 8 + r;
    } else { if (dx) CharTab(dx); else chScroll = std::max(0, chScroll + dy); }
    Changed();
}
static void CharAct(); static int EqHit(int x, int y); static void CharHold(); static const CItem* BagItemAt(const CHero& h, int cx, int cy);
static void CharPad(int a) {
    // 8.28 (controller, the backpack): A picks an item up to move / mix it (A again puts it down or mixes), X wears /
    //  uses it, the left stick pressed sorts the backpack, the right stick pressed identifies (tries to)
    if (a == MN_ACCEPT) { if (chTab == 2 && chCx < 14) { if (chHeld) CharAct(); else CharHold(); } else CharAct(); return; }
    if (a == MN_L3) { if (chTab == 2 && !chPend) { chPend = Gfx_Command(19, chHero, 0, 0, 0, nullptr); chStatus = "Sorting the backpack..."; Changed(); } return; }
    if (a == MN_R3) {
        if (chTab == 2 && chCx < 14 && !chPend) { const CItem* it = BagItemAt(heroes[chHero], chCx, chCy);
            if (it) { chPend = Gfx_Command(18, chHero, it->idx, 0, 0, nullptr); chStatus = it->ident ? it->name + " is identified already." : "Trying to identify " + it->name + "..."; Changed(); } }
        return;
    }
    switch (a) {
    case MN_UP: CharMove(0, -1); break;
    case MN_DOWN: CharMove(0, 1); break;
    case MN_LEFT: CharMove(-1, 0); break;
    case MN_RIGHT: CharMove(1, 0); break;
    case MN_TABPREV: CharTab(-1); break;
    case MN_TABNEXT: CharTab(1); break;
    case MN_HEROPREV: CharHero(-1); break;
    case MN_HERONEXT: CharHero(1); break;
    case MN_RESET: if (chTab == 5) { if (!chChest.empty() && !chPend) { chPend = Gfx_Command(15, chHero, 0, 0, 0, nullptr); chStatus = "Taking everything..."; Changed(); } } else if (chTab == 2) { if (chHeld) { chHeld = 0; chStatus = "Let go."; Changed(); } CharAct(); } else CharHero(1); break;   // (8.28: X wears / uses)   // (8.27: X on the chest: take all)
    case MN_ALT: break;                                     // (8.02: one character screen - no classic one)
    case MN_BACK: if (chHeld) { chHeld = 0; chStatus = "Let go."; Changed(); } else Menu_Close(); break;
    }
}
static void CharKey(int vk) {
    switch (vk) {
    case VK_UP: CharMove(0, -1); break;
    case VK_DOWN: CharMove(0, 1); break;
    case VK_LEFT: CharMove(-1, 0); break;
    case VK_RIGHT: CharMove(1, 0); break;
    case VK_TAB: CharHero((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1); break;
    case VK_PRIOR: CharTab(-1); break;
    case VK_NEXT: CharTab(1); break;
    case '1': case '2': case '3': case '4': chHero = vk - '1'; chScroll = 0; Changed(); break;
    case 'S': chTab = 0; Changed(); break;
    case 'K': chTab = 1; Changed(); break;
    case 'I': chTab = 2; Changed(); break;
    case 'A': chTab = 4; Changed(); break;

    case 'E': chTab = 3; Changed(); break;
    case 'M': CharHold(); break;
    case VK_RETURN: case VK_SPACE: CharAct(); break;
    case VK_ESCAPE: case VK_BACK: if (chHeld) { chHeld = 0; chStatus = "Let go."; Changed(); } else Menu_Close(); break;
    }
}
// layout (1280x960 units)
static const int CH_L = 36, CH_T = 24, CH_B = 936;
static int CH_R = 1244;
static const int CH_PX = 66, CH_PW = 230, CH_PY0 = 150, CH_PH = 176;          // party cards
static const int CH_CX = 322, CH_CY = 150, CH_CB = 862;                       // content
static int CH_CR = 1214;
static int CH_TABX = 560; static const int CH_TABW = 132, CH_TABY = 64;
static int INV_X = 336; static const int INV_Y = 196, INV_C = 40;             // 14 x 9 cells
static int EQ_X = 930; static const int EQ_Y = 196, EQ_H = 40;
static int DOLL_LX = 340, DOLL_RX = 950;
// 7.99: the layout spread over the window's width (the extra width ex over 1280 units)
static void CharLayout() {
    int ex = g_lw - MENU_W;
    CH_R = 1244 + ex; CH_CR = 1214 + ex; CH_TABX = 560 + ex / 2;
    INV_X = 336 + ex / 4; EQ_X = 930 + ex * 3 / 4; DOLL_LX = 340 + ex / 4; DOLL_RX = 950 + ex * 3 / 4;
}
static const char* eqNames[16] = {"Off hand", "Main hand", "Bow", "Armor", "Helm", "Belt", "Cloak", "Gauntlets", "Boots", "Amulet", "Ring", "Ring", "Ring", "Ring", "Ring", "Ring"};
static const CItem* EqItem(const CHero& h, int slot) { for (auto& it : h.items) if (it.where == 'E' && it.x == slot) return &it; return nullptr; }
static const CItem* BagItemAt(const CHero& h, int cx, int cy) {
    for (auto& it : h.items) if (it.where == 'B' && cx >= it.x && cx < it.x + it.w && cy >= it.y && cy < it.y + it.h) return &it;
    return nullptr;
}
// 8.27: the chest page - the chest's grid and the hero's backpack side by side, items dragged between them
struct ChGeom { int C, cx, cy, bx, by, tx, ty; };
static ChGeom ChestGeom() {
    ChGeom g; int avail = CH_CR - INV_X, gap = 44;
    g.C = std::min({INV_C, (avail - gap) / std::max(1, chChestW + 14), (CH_CB - 150 - INV_Y) / std::max(9, chChestH)});
    g.cx = INV_X; g.cy = INV_Y; g.bx = INV_X + chChestW * g.C + gap; g.by = INV_Y;
    g.tx = INV_X; g.ty = INV_Y + std::max(chChestH, 9) * g.C + 20;
    return g;
}
static int chDragFrom = 0, chDragIdx = 0, chDragX = 0, chDragY = 0;   // (1 chest, 2 backpack)
static int chHoverGrid = 0;
static const CItem* ItemByIdx(const CHero& h, int idx);
static void CharMouse(UINT msg, int x, int y, int wheel) {
    CharLayout();
    if (msg == WM_MOUSEWHEEL) { if (chTab != 2) { chScroll = std::max(0, chScroll + (wheel > 0 ? -2 : 2)); Changed(); } return; }
    if (msg == WM_RBUTTONDOWN) {
        if (chTab == 2 && x >= INV_X && x < INV_X + 14 * INV_C && y >= INV_Y && y < INV_Y + 9 * INV_C) { chCx = (x - INV_X) / INV_C; chCy = (y - INV_Y) / INV_C; CharHold(); return; }
        if (chHeld) { chHeld = 0; chStatus.clear(); Changed(); return; }
        Menu_Close(); return;
    }
    if (msg == WM_MOUSEMOVE && chTab == 3) { int hit = EqHit(x, y); if (hit >= 0 && hit != chEq) { chEq = hit; Changed(); } return; }
    if (chTab == 5) {                                       // 8.04 / 8.27: the chest page
        ChGeom g = ChestGeom(); const CHero& hh = heroes[chHero];
        bool inChest = x >= g.cx && x < g.cx + chChestW * g.C && y >= g.cy && y < g.cy + chChestH * g.C;
        bool inBag = x >= g.bx && x < g.bx + 14 * g.C && y >= g.by && y < g.by + 9 * g.C;
        int ccx = inChest ? (x - g.cx) / g.C : -1, ccy = inChest ? (y - g.cy) / g.C : -1, bcx = inBag ? (x - g.bx) / g.C : -1, bcy = inBag ? (y - g.by) / g.C : -1;
        if (msg == WM_MOUSEMOVE) {
            int grid = inChest ? 1 : inBag ? 2 : 0, cx = inChest ? ccx : bcx, cy = inChest ? ccy : bcy;
            if (grid != chHoverGrid || (grid && (cx != chCx || cy != chCy)) || chDragFrom) { chHoverGrid = grid; if (grid) { chCx = cx; chCy = cy; } chDragX = x; chDragY = y; Changed(); }
            return;
        }
        if (msg == WM_LBUTTONDOWN) {
            if (x >= g.tx && x < g.tx + 300 && y >= g.ty && y < g.ty + 54 && !chChest.empty() && !chPend) { chPend = Gfx_Command(15, chHero, 0, 0, 0, nullptr); chStatus = "Taking everything..."; Changed(); return; }
            if (inChest) for (auto& it : chChest) if (ccx >= it.x && ccx < it.x + it.w && ccy >= it.y && ccy < it.y + it.h) { chDragFrom = 1; chDragIdx = it.idx; chDragX = x; chDragY = y; Changed(); return; }
            if (inBag) if (const CItem* it = BagItemAt(hh, bcx, bcy)) { chDragFrom = 2; chDragIdx = it->idx; chDragX = x; chDragY = y; Changed(); return; }
        }
        if (msg == WM_LBUTTONUP && chDragFrom) {
            int from = chDragFrom, idx = chDragIdx; chDragFrom = 0; chDragIdx = 0; Changed();
            if (chPend) return;
            if (from == 1 && (inBag || inChest)) {         // (a chest item dropped on the backpack - or just clicked: into the backpack)
                for (auto& it : chChest) if (it.idx == idx) { chPend = Gfx_Command(14, chHero, idx, 0, 0, nullptr); chStatus = "Taking " + it.name + "..."; break; }
                return;
            }
            if (from == 2 && inBag) {                      // (a backpack item moved in the backpack - or just clicked: into the chest)
                const CItem* it = ItemByIdx(hh, idx); const CItem* at = BagItemAt(hh, bcx, bcy);
                if (at && at->idx == idx) { chPend = Gfx_Command(17, chHero, idx, 0, 0, nullptr); chStatus = "Putting " + (it ? it->name : std::string("it")) + " into the chest..."; }
                else if (!at) { chPend = Gfx_Command(11, chHero, idx, bcx, bcy, nullptr); chStatus = "Moving " + (it ? it->name : std::string("it")) + "..."; }
                return;
            }
            if (from == 2 && inChest) { const CItem* it = ItemByIdx(hh, idx); chPend = Gfx_Command(17, chHero, idx, 0, 0, nullptr); chStatus = "Putting " + (it ? it->name : std::string("it")) + " into the chest..."; return; }
            return;
        }
        if (msg == WM_LBUTTONUP) return;
    }
    if (msg == WM_MOUSEMOVE && chTab == 2) {
        int cx = -1, cy = -1;
        if (x >= INV_X && x < INV_X + 14 * INV_C && y >= INV_Y && y < INV_Y + 9 * INV_C) { cx = (x - INV_X) / INV_C; cy = (y - INV_Y) / INV_C; }
        else if (x >= EQ_X && x < CH_CR && y >= EQ_Y && y < EQ_Y + 16 * EQ_H) { cx = 14; cy = (y - EQ_Y) / EQ_H; }
        if (cx >= 0 && (cx != chCx || cy != chCy)) { chCx = cx; chCy = cy; Changed(); }
        return;
    }
    if (msg != WM_LBUTTONDOWN) return;
    for (int i = 0; i < 4; i++) { int t = CH_PY0 + i * (CH_PH + 12); if (x >= CH_PX && x < CH_PX + CH_PW && y >= t && y < t + CH_PH) { chHero = i; chScroll = 0; Changed(); return; } }
    for (int i = 0; i < CH_NTAB; i++) if (x >= CH_TABX + i * CH_TABW && x < CH_TABX + (i + 1) * CH_TABW && y >= CH_TABY - 6 && y < CH_TABY + 40) { chTab = i; chScroll = 0; chStatus.clear(); Changed(); return; }
    if (chTab == 2 && x >= INV_X && x < INV_X + 14 * INV_C && y >= INV_Y && y < INV_Y + 9 * INV_C) { chCx = (x - INV_X) / INV_C; chCy = (y - INV_Y) / INV_C; CharAct(); return; }
    if (chTab == 2 && x >= EQ_X && x < CH_CR && y >= EQ_Y && y < EQ_Y + 16 * EQ_H) { chCx = 14; chCy = (y - EQ_Y) / EQ_H; CharAct(); return; }
    if (chTab == 3) { int hit = EqHit(x, y); if (hit >= 0) { chEq = hit; CharAct(); return; } }
}

// item pictures (MM6's icons.lod), premultiplied DIBs, kept by name
struct IconBmp { HBITMAP bmp = 0; int w = 0, h = 0; };
static std::map<std::string, IconBmp> iconCache;
static const IconBmp* Icon(const std::string& name) {
    auto it = iconCache.find(name);
    if (it != iconCache.end()) return it->second.bmp ? &it->second : nullptr;
    IconBmp& ib = iconCache[name];
    std::vector<uint32_t> p; int w = 0, h = 0;
    if (name.empty() || !GpuWorld_IconPixels(name, p, w, h) || w <= 0 || h <= 0) return nullptr;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    uint32_t* d = nullptr;
    ib.bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&d, NULL, 0);
    if (!ib.bmp) return nullptr;
    for (size_t i = 0; i < p.size(); i++) {
        uint32_t c = p[i];
        if (!(c >> 24)) { d[i] = 0; continue; }
        if (!(c & 0xFFFFFF)) c |= 0x010101;                 // (pure black is the menu's see-through marker)
        d[i] = c | 0xFF000000u;
    }
    ib.w = w; ib.h = h;
    return &ib;
}
static void DrawIcon(const std::string& name, int l, int t, int r, int b, bool fit = true) {
    const IconBmp* ib = Icon(name);
    if (!ib) return;
    int bw = r - l, bh = b - t;
    double k = std::min((double)bw / ib->w, (double)bh / ib->h);
    if (!fit) k = std::min(k, 1.25);
    int w = std::max(1, (int)(ib->w * k)), h = std::max(1, (int)(ib->h * k));
    int x = l + (bw - w) / 2, y = t + (bh - h) / 2;
    HDC src = CreateCompatibleDC(mdc); HGDIOBJ o = SelectObject(src, ib->bmp);
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(mdc, x, y, w, h, src, 0, 0, ib->w, ib->h, bf);
    SelectObject(src, o); DeleteDC(src);
}
// ---- 4.50: equipment - the hero's own body picture (MM6's paper doll body by portrait) with the worn items around it
// in slots; A / Enter / a click takes the item off (into the backpack). In the backpack A wears the item.
static const int eqOrder[16] = {1, 0, 2, 3, 4, 6, 5, 7,  8, 9, 10, 11, 12, 13, 14, 15};   // left column, right column
static const int DOLL_SW = 250, DOLL_Y0 = 170, DOLL_SH = 78;
static RECT EqRect(int k) { int col = k / 8, r = k % 8; int x = col ? DOLL_RX : DOLL_LX, y = DOLL_Y0 + r * DOLL_SH; return RECT{x, y, x + DOLL_SW, y + DOLL_SH - 8}; }
static int EqHit(int x, int y) { for (int k = 0; k < 16; k++) { RECT r = EqRect(k); if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return k; } return -1; }
static void ItemCells(const std::string& pic, int& cw, int& ch) {
    const IconBmp* ib = Icon(pic);
    int w = ib ? ib->w : 32, h = ib ? ib->h : 32;
    cw = std::max(1, std::min(14, (w - 14) / 32 + 1)); ch = std::max(1, std::min(9, (h - 14) / 32 + 1));   // MM6's cells of a picture
}
static void SendTakeOff(const CHero& h, int slot) {
    const CItem* it = EqItem(h, slot);
    if (!it) { chStatus = "Nothing worn there."; Changed(); return; }
    int cw, ch; ItemCells(it->pic, cw, ch);
    chPend = Gfx_Command(2, chHero, slot, cw, ch, nullptr);
    chStatus = "Taking off " + it->name + "...";
    Changed();
}
static void SendWear(const CHero& h, const CItem& it) {
    int sizes[16] = {};
    for (int sl = 0; sl < 16; sl++) if (const CItem* e = EqItem(h, sl)) { int cw, ch; ItemCells(e->pic, cw, ch); sizes[sl] = cw + ch * 256; }
    chPend = Gfx_Command(1, chHero, it.idx, 0, 0, sizes);
    chStatus = "Putting on " + it.name + "...";
    Changed();
}
// 4.53: potions, herbs, scrolls and books (MM6's item kinds 13..17 as EquipStat): A uses them on the hero (MM6's own
// code: books are learned, scrolls cast, potions drunk); X / M / a right click picks one up to mix, A on another potion,
// herb or bottle mixes them (MM6's own mixing, explosions included).
static bool Usable(const CItem& it) { return it.estat >= 13 && it.estat <= 17; }
static const CItem* ItemByIdx(const CHero& h, int idx) { for (auto& it : h.items) if (it.idx == idx && it.where == 'B') return &it; return nullptr; }
static void CharHold() {
    const CHero& h = heroes[chHero];
    if (chTab != 2 || chCx >= 14) return;
    const CItem* it = BagItemAt(h, chCx, chCy);
    if (chHeld) { chHeld = 0; chStatus = "Let go."; Changed(); return; }
    if (!it) return;
    chHeld = it->idx; chStatus = "Holding " + it->name + (Usable(*it) ? " - click an empty spot to move it, or a potion to mix it into." : " - click an empty spot to move it there.");
    Changed();
}
static void CharAct() {
    const CHero& h = heroes[chHero];
    if (!h.ok || chPend) return;
    if (chTab == 5) {                                      // 8.04: Enter / A on a chest item takes it
        for (auto& it : chChest) if (chCx >= it.x && chCx < it.x + it.w && chCy >= it.y && chCy < it.y + it.h) { chPend = Gfx_Command(14, chHero, it.idx, 0, 0, nullptr); chStatus = "Taking " + it.name + "..."; Changed(); return; }
        return;
    }
    if (chTab == 2) {
        if (chCx == 14) { SendTakeOff(h, chCy); return; }
        const CItem* it = BagItemAt(h, chCx, chCy);
        if (chHeld && (!it || it->idx == chHeld)) {           // 8.02: the held item moved to this spot
            const CItem* held = ItemByIdx(h, chHeld);
            chPend = Gfx_Command(11, chHero, chHeld, chCx, chCy, nullptr);
            chStatus = "Moving " + (held ? held->name : std::string("it")) + "...";
            chHeld = 0; Changed(); return;
        }
        if (!it) return;
        if (chHeld && chHeld != it->idx) {
            const CItem* held = ItemByIdx(h, chHeld);
            chPend = Gfx_Command(5, chHero, chHeld, it->idx, 0, nullptr);
            chStatus = "Mixing " + (held ? held->name : std::string("it")) + " into " + it->name + "...";
            chHeld = 0; Changed(); return;
        }
        chHeld = 0;
        if (Usable(*it)) { chPend = Gfx_Command(4, chHero, it->idx, chHero, 0, nullptr); chStatus = "Using " + it->name + "..."; Changed(); return; }
        SendWear(h, *it);
    } else if (chTab == 3) SendTakeOff(h, eqOrder[chEq]);
}
// ---- 4.52: the paper doll exactly as MM6 dresses it (its character screen code, MM6.exe 0x412300-0x412D40): the
// body and both arms at MM6's places for each portrait; the armor's own body and arm pictures at MM6's places for each
// armor; bow and cloak behind; helmet, boots, belt worn pictures; the weapon at its items.txt place (Equip X / Y) so
// it sits in the fist; with a two-handed weapon (or a spear without a shield) the second arm over its grip; a dagger or
// sword in the off hand at MM6's own places. All in MM6's 640x480 character screen coordinates.
struct Pix { std::vector<uint32_t> p; int w = 0, h = 0; };
static bool LoadPix(const std::string& n, Pix& out) { return !n.empty() && GpuWorld_IconPixels(n, out.p, out.w, out.h); }
static std::map<int, POINT> equipXY;                     // items.txt by item number
static POINT EquipXY(int num) {
    static bool loaded = false;
    if (!loaded) {
        loaded = true; std::string t;
        if (GpuWorld_IconFile("items.txt", t))
            for (const std::string& l : Split(t, '\n')) {
                auto v = Split(l, '\t');
                if (v.size() > 14 && !v[0].empty() && isdigit((unsigned char)v[0][0])) equipXY[atoi(v[0].c_str())] = POINT{atoi(v[13].c_str()), atoi(v[14].c_str())};
            }
    }
    auto it = equipXY.find(num);
    return it == equipXY.end() ? POINT{0, 0} : it->second;
}
static const int DOLL_OX = 440, DOLL_OY = 0, DOLL_W = 240, DOLL_H = 400;      // the part of MM6's 640x480 screen kept
// MM6's tables (by portrait 0..11): body, arm 1 (the free arm), arm 2 (the second hand on a two-handed grip)
static const short bodyX[12] = {495, 495, 495, 495, 495, 495, 494, 495, 497, 493, 495, 495}, bodyY[12] = {52, 53, 52, 52, 52, 52, 53, 51, 52, 52, 52, 51};
static const short arm1X[12] = {587, 579, 574, 588, 592, 584, 582, 585, 585, 583, 586, 584}, arm1Y[12] = {106, 100, 107, 102, 102, 105, 100, 104, 104, 103, 102, 101};
static const short arm2X[12] = {513, 513, 513, 513, 513, 513, 513, 513, 513, 513, 513, 513}, arm2Y[12] = {104, 99, 103, 102, 100, 104, 107, 106, 105, 104, 107, 101};
// by armor 0..12 (leather 1-5, chain 1-5, plate 1-3): its body picture, its arm 1, its arm 2
static const short armBX[13] = {534, 516, 514, 510, 525, 523, 521, 506, 508, 497, 494, 494, 495}, armBY[13] = {98, 94, 93, 92, 93, 92, 91, 94, 94, 94, 102, 101, 97};
static const short armA1X[13] = {569, 568, 569, 569, 577, 577, 576, 568, 569, 572, 580, 583, 582}, armA1Y[13] = {98, 96, 97, 96, 96, 96, 95, 95, 97, 96, 103, 103, 104};
static const short armA2X[13] = {563, 568, 569, 572, 566, 565, 564, 568, 568, 568, 513, 513, 513}, armA2Y[13] = {98, 96, 99, 95, 97, 95, 94, 94, 97, 97, 103, 104, 103};
// a dagger / sword in the off hand, by item number 1..22
static const short offX[23] = {0, 591, 594, 598, 597, 595, 0, 0, 0, 597, 594, 596, 595, 598, 594, 595, 600, 598, 602, 596, 596, 598, 596};
static const short offY[23] = {0, 32, 34, 35, 29, 33, 0, 0, 0, 43, 41, 28, 29, 39, 39, 107, 101, 94, 109, 106, 69, 74, 86};
static void Put(std::vector<uint32_t>& cv, const Pix& im, int x0, int y0) {
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        uint32_t c = im.p[(size_t)y * im.w + x]; if (!(c >> 24)) continue;
        int X = x + x0 - DOLL_OX, Y = y + y0 - DOLL_OY;
        if (X >= 0 && Y >= 0 && X < DOLL_W && Y < DOLL_H) cv[(size_t)Y * DOLL_W + X] = c | 0xFF000000u;
    }
}
static std::string Low(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static int ArmorIndex(int num) { if (num == 406 || num == 421) return 9; if (num == 407 || num == 422) return 12; int i = num - 66; return i >= 0 && i <= 12 ? i : -1; }
static std::string ArmorPic(int idx, const char* part) {
    char n[24];
    if (idx < 5) snprintf(n, sizeof n, "lr%d%s", idx + 1, part); else if (idx < 10) snprintf(n, sizeof n, "chn%d%s", idx - 4, part); else snprintf(n, sizeof n, "pl%d%s", idx - 9, part);
    return n;
}
static std::string WornPic(const std::string& pic) {          // the worn picture of a helmet / belt / cloak
    std::string l = Low(pic); Pix t;
    if (l.size() > 7 && l.compare(0, 3, "hlm") == 0 && l.compare(l.size() - 4, 4, "icon") == 0) return "helm" + l.substr(3, l.size() - 7);
    if (!l.empty() && l.back() == 'a' && LoadPix(l.substr(0, l.size() - 1) + "b", t)) return l.substr(0, l.size() - 1) + "b";
    return pic;
}
static std::string dollSig; static HBITMAP dollBmp = 0;
static HBITMAP BuildDoll(const CHero& h) {
    static const char* bodies[12] = {"mlabod", "mlbbod", "mlcbod", "mldbod", "mlebod", "mlfbod", "mlgbod", "mlhbod", "grlabod", "grlbbod", "grlcbod", "grldbod"};
    static const char* arms1[12] = {"mlaarm1", "mlbarm1", "mlcarm1", "mldarm1", "mlearm1", "mlfarm1", "mlgarm1", "mlharm1", "grlaarm1", "grlbarm1", "grlcarm1", "grldarm1"};
    static const char* arms2[12] = {"mlaarm2", "mlbarm2", "mlcarm2", "mldarm2", "mlearm2", "mlfarm2", "mlgarm2", "mlharm2", "grlaarm2", "grlbarm2", "grlcarm2", "grldarm2"};
    std::string sig = std::to_string(h.face);
    for (auto& it : h.items) if (it.where == 'E') sig += "|" + std::to_string(it.x) + ":" + std::to_string(it.num);
    if (sig == dollSig && dollBmp) return dollBmp;
    dollSig = sig;
    if (dollBmp) { DeleteObject(dollBmp); dollBmp = 0; }
    int f = h.face;
    if (f < 0 || f >= 12) return 0;
    std::vector<uint32_t> cv((size_t)DOLL_W * DOLL_H, 0);
    Pix p;
    auto atItem = [&](const CItem* it, const std::string& pic) { if (it && LoadPix(pic, p)) { POINT q = EquipXY(it->num); Put(cv, p, q.x, q.y); } };
    const CItem* main = EqItem(h, 1); const CItem* extra = EqItem(h, 0); const CItem* armor = EqItem(h, 3);
    bool twoHands = main && (main->estat == 1 || (main->skill == 4 && !extra));      // two-handed, or a spear with no shield
    atItem(EqItem(h, 2), EqItem(h, 2) ? EqItem(h, 2)->pic : "");                    // bow (on the back)
    if (const CItem* cl = EqItem(h, 6)) atItem(cl, WornPic(cl->pic));                // cloak (behind)
    if (LoadPix(bodies[f], p)) Put(cv, p, bodyX[f], bodyY[f]);
    int ai = armor ? ArmorIndex(armor->num) : -1;
    if (ai >= 0 && LoadPix(ArmorPic(ai, "bod"), p)) Put(cv, p, armBX[ai], armBY[ai]);
    if (const CItem* hm = EqItem(h, 4)) atItem(hm, WornPic(hm->pic));                // helmet
    if (const CItem* bt = EqItem(h, 8)) atItem(bt, bt->pic);                         // boots
    if (!twoHands && LoadPix(arms1[f], p)) Put(cv, p, arm1X[f], arm1Y[f]);           // the free arm
    if (const CItem* bl = EqItem(h, 5)) atItem(bl, WornPic(bl->pic));                // belt
    if (main) atItem(main, main->pic);                                               // weapon in the fist
    if (twoHands && LoadPix(arms2[f], p)) Put(cv, p, arm2X[f], arm2Y[f]);            // the second hand on the grip
    if (ai >= 0) {                                                                   // the armor's sleeves
        if (!twoHands) { if (LoadPix(ArmorPic(ai, "arm1"), p)) Put(cv, p, armA1X[ai], armA1Y[ai]); }
        else if (LoadPix(ArmorPic(ai, "arm2"), p)) Put(cv, p, armA2X[ai], armA2Y[ai]);
    }
    if (extra && LoadPix(extra->pic, p)) {                                           // shield, or a dagger / sword in the off hand
        POINT q = EquipXY(extra->num);
        if (extra->skill == 1 || extra->skill == 2) {
            if (extra->num == 400) q = POINT{0x254, 0x56}; else if (extra->num == 403) q = POINT{0x254, 0x1c}; else if (extra->num == 415) q = POINT{0x253, 0x21};
            else if (extra->num > 0 && extra->num < 23) q = POINT{offX[extra->num], offY[extra->num]};
        }
        Put(cv, p, q.x, q.y);
    }
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = DOLL_W; bi.bmiHeader.biHeight = -DOLL_H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    uint32_t* d = nullptr;
    dollBmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&d, NULL, 0);
    if (dollBmp) for (size_t i = 0; i < cv.size(); i++) { uint32_t c = cv[i]; if (c >> 24) { if (!(c & 0xFFFFFF)) c |= 0x010101; d[i] = c | 0xFF000000u; } else d[i] = 0; }
    return dollBmp;
}
static void DrawDoll(const CHero& h) {
    int bl = DOLL_LX + DOLL_SW + 30, br = DOLL_RX - 30;
    RRect(bl, DOLL_Y0, br, DOLL_Y0 + 8 * DOLL_SH - 8, 20, G_GLASS2, RGB(92, 76, 48));
    if (HBITMAP bm = BuildDoll(h)) {
        int bw = br - bl - 20, bh = 8 * DOLL_SH - 28;
        double k = std::min((double)bw / DOLL_W, (double)bh / DOLL_H);
        int w = (int)(DOLL_W * k), hh = (int)(DOLL_H * k), x = bl + 10 + (bw - w) / 2, y = DOLL_Y0 + 10 + (bh - hh) / 2;
        HDC src = CreateCompatibleDC(mdc); HGDIOBJ o = SelectObject(src, bm);
        BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(mdc, x, y, w, hh, src, 0, 0, DOLL_W, DOLL_H, bf);
        SelectObject(src, o); DeleteDC(src);
    }
    for (int k = 0; k < 16; k++) {
        int slot = eqOrder[k]; RECT r = EqRect(k); bool s = k == chEq;
        const CItem* it = EqItem(h, slot);
        RRect(r.left, r.top, r.right, r.bottom, 14, s ? G_SEL : G_GLASS2, s ? G_GOLD : RGB(58, 50, 36), s ? 2 : 1);
        RRect(r.left + 8, r.top + 7, r.left + 64, r.bottom - 7, 8, RGB(12, 11, 9), RGB(70, 58, 38));
        if (it) DrawIcon(it->pic, r.left + 10, r.top + 9, r.left + 62, r.bottom - 9);
        Text(r.left + 74, r.top + 8, slot >= 10 ? "Ring " + std::to_string(slot - 9) : eqNames[slot], fSmall, s ? G_GOLD : G_DIM, DT_LEFT, DOLL_SW - 84);
        Text(r.left + 74, r.top + 34, it ? it->name : "-", fSmall, it ? G_TEXT : RGB(110, 100, 80), DT_LEFT, DOLL_SW - 84);
    }
    Text((bl + br) / 2, DOLL_Y0 + 8 * DOLL_SH, Pad_InUse() ? "A: take off the selected item   -   in Inventory, A puts an item on" : "Click / Enter: take off   -   in Inventory, click an item to put it on", fSmall, G_DIM, DT_CENTER, 860);
}
// a hero's portrait: MM6's own face pictures (malea01 ... maleh01, girla01 ... girld01 - the order of MM6's portraits)
static std::string FacePic(int face, const std::string& cond) {
    if (cond == "Dead") return "dead";
    if (cond == "Eradicated") return "eradcate";
    if (face < 0 || face >= 12) return "";
    char n[16]; snprintf(n, sizeof n, face < 8 ? "male%c01" : "girl%c01", face < 8 ? 'a' + face : 'a' + face - 8);
    return n;
}
static void Bar(int l, int t, int r, int b, int v, int full, COLORREF c) {
    RRect(l, t, r, b, 6, RGB(26, 23, 19), RGB(90, 80, 62));
    int w = full > 0 ? (int)((int64_t)(r - l - 4) * std::max(0, std::min(v, full)) / full) : 0;
    if (w > 0) RRect(l + 2, t + 2, l + 2 + w, b - 2, 4, c);
}
static const char* Mastery(int m) { return m == 2 ? "Expert" : m == 3 ? "Master" : m == 4 ? "Grandmaster" : "Normal"; }
static void DrawChar() {
    CharLayout();
    Blank();
    GlassPanel(0, 0, g_lw, MENU_H);                         // (8.02: the whole window, edge to edge - one screen)
    const CHero& h = heroes[chHero];
    Text(CH_PX, 44, h.ok ? h.name : "...", fTitle, G_GOLD, DT_LEFT, 520);
    if (h.ok) Text(CH_PX + 2, 96, h.cls + "   Level " + std::to_string(h.level), fSmall, G_DIM, DT_LEFT, 520);
    for (int i = 0; i < CH_NTAB; i++) {
        int x = CH_TABX + i * CH_TABW; bool s = i == chTab;
        Text(x + CH_TABW / 2, CH_TABY, chTabs[i], fTab, s ? RGB(255, 248, 230) : G_DIM, DT_CENTER, CH_TABW);
        if (s) RRect(x + 22, CH_TABY + 36, x + CH_TABW - 22, CH_TABY + 40, 2, G_GOLD);
    }
    if (Pad_InUse()) { Prompt(CH_TABX - 70, CH_TABY + 2, "LB", ""); Prompt(CH_TABX + CH_NTAB * CH_TABW + 2, CH_TABY + 2, "RB", ""); }
    RRect(CH_L + 30, 130, CH_R - 30, 132, 2, G_GOLD_DIM);
    if (!chStatus.empty()) Text(CH_CR, 104, chStatus, fSmall, chStatus == "Done." ? RGB(120, 220, 130) : RGB(240, 140, 110), DT_RIGHT, 600);
    // party
    static const char* emblems[6] = {"ic_knig", "ic_cler", "ic_sorc", "ic_palad", "ic_arch", "ic_druid"};
    for (int i = 0; i < 4; i++) {
        const CHero& p = heroes[i]; int t = CH_PY0 + i * (CH_PH + 12); bool s = i == chHero;
        RRect(CH_PX, t, CH_PX + CH_PW, t + CH_PH, 18, s ? G_SEL : G_GLASS2, s ? G_GOLD : RGB(70, 58, 38), s ? 2 : 1);
        if (!p.ok) continue;
        DrawIcon(FacePic(p.face, p.cond), CH_PX + 12, t + 8, CH_PX + 64, t + 76);
        Text(CH_PX + 76, t + 14, p.name, fTab, s ? RGB(255, 248, 230) : G_TEXT, DT_LEFT, CH_PW - 86);
        Text(CH_PX + 76, t + 44, p.cls, fSmall, G_DIM, DT_LEFT, CH_PW - 86);
        Bar(CH_PX + 14, t + 80, CH_PX + CH_PW - 14, t + 96, p.hp, p.fhp, p.hp * 4 < p.fhp ? RGB(210, 70, 60) : RGB(90, 190, 100));
        Bar(CH_PX + 14, t + 104, CH_PX + CH_PW - 14, t + 120, p.sp, p.fsp, RGB(80, 130, 230));
        Text(CH_PX + 14, t + 128, std::to_string(p.hp) + " / " + std::to_string(p.fhp) + " HP", fSmall, G_TEXT, DT_LEFT, 200);
        Text(CH_PX + CH_PW - 14, t + 128, p.cond, fSmall, p.cond == "Good" ? G_DIM : RGB(240, 140, 110), DT_RIGHT, 120);
    }
    if (!h.ok) { Text(CH_CX + 20, CH_CY + 20, "Waiting for the party from the bridge script...", fRow, G_DIM); }
    else if (chTab == 0) {
        int x = CH_CX + 20, y = CH_CY + 10;
        Text(x, y, "ATTRIBUTES", fSmall, G_GOLD); y += 34;
        for (auto& st : h.stats) {
            Text(x, y, st.name, fRow, G_TEXT, DT_LEFT, 220);
            Text(x + 330, y, std::to_string(st.b), fRow, st.b > st.a ? RGB(120, 220, 130) : st.b < st.a ? RGB(240, 120, 100) : G_TEXT, DT_RIGHT, 100);
            Text(x + 420, y + 3, "/ " + std::to_string(st.a), fSmall, G_DIM, DT_RIGHT, 80);
            y += 38;
        }
        y += 18; Text(x, y, "RESISTANCES", fSmall, G_GOLD); y += 34;
        for (auto& st : h.res) {
            Text(x, y, st.name, fRow, G_TEXT, DT_LEFT, 220);
            Text(x + 330, y, std::to_string(st.b), fRow, G_TEXT, DT_RIGHT, 100);
            Text(x + 420, y + 3, "/ " + std::to_string(st.a), fSmall, G_DIM, DT_RIGHT, 80);
            y += 38;
        }
        x = CH_CX + 480; y = CH_CY + 10;
        Text(x, y, "CHARACTER", fSmall, G_GOLD); y += 34;
        auto row = [&](const char* k, const std::string& v) { Text(x, y, k, fRow, G_DIM, DT_LEFT, 200); Text(CH_CR - 30, y, v, fRow, G_TEXT, DT_RIGHT, 260); y += 38; };
        row("Hit points", std::to_string(h.hp) + " / " + std::to_string(h.fhp));
        row("Spell points", std::to_string(h.sp) + " / " + std::to_string(h.fsp));
        row("Armor class", std::to_string(h.ac));
        row("Condition", h.cond);
        row("Level", std::to_string(h.level) + (h.level != h.levelBase ? " (" + std::to_string(h.levelBase) + ")" : ""));
        row("Experience", std::to_string(h.exp));
        row("Skill points", std::to_string(h.skillPts));
        row("Age", std::to_string(h.age));
        y += 18; Text(x, y, "COMBAT", fSmall, G_GOLD); y += 34;
        row("Attack", h.melee); row("Damage", h.meleeDmg); row("Shoot", h.ranged); row("Damage", h.rangedDmg);
    } else if (chTab == 1) {
        int n = (int)h.skills.size(), per = 16;
        chScroll = std::min(chScroll, std::max(0, n - 2 * per));
        Text(CH_CX + 20, CH_CY + 10, "SKILLS", fSmall, G_GOLD);
        Text(CH_CR - 30, CH_CY + 10, "Skill points to spend: " + std::to_string(h.skillPts), fSmall, G_DIM, DT_RIGHT, 400);
        for (int k = 0; k < std::min(n - chScroll, 2 * per); k++) {
            const CStat& sk = h.skills[chScroll + k];
            int x = CH_CX + 20 + (k / per) * 450, y = CH_CY + 50 + (k % per) * 40;
            RRect(x - 8, y - 4, x + 420, y + 34, 12, G_GLASS2, RGB(36, 32, 26));
            Text(x + 6, y + 2, sk.name, fRow, G_TEXT, DT_LEFT, 220);
            Text(x + 300, y + 5, Mastery(sk.b), fSmall, sk.b > 1 ? G_GOLD : G_DIM, DT_RIGHT, 140);
            Text(x + 408, y + 2, std::to_string(sk.a), fRow, RGB(255, 248, 230), DT_RIGHT, 80);
        }
        if (!n) Text(CH_CX + 20, CH_CY + 60, "No skills.", fRow, G_DIM);
    } else if (chTab == 3) {
        DrawDoll(h);
    } else if (chTab == 5) {                                // 8.04 / 8.27: the chest and the backpack side by side
        ChGeom g = ChestGeom();
        Text(g.cx, CH_CY + 12, "CHEST", fSmall, G_GOLD, DT_LEFT, 400);
        Text(g.bx, CH_CY + 12, "BACKPACK", fSmall, G_GOLD, DT_LEFT, 600);
        Text(CH_CR, CH_CY + 12, "drag items between them - a click moves one across", fSmall, G_DIM, DT_RIGHT, 640);
        RRect(g.cx - 6, g.cy - 6, g.cx + chChestW * g.C + 6, g.cy + chChestH * g.C + 6, 10, G_GLASS2, RGB(92, 76, 48));
        RRect(g.bx - 6, g.by - 6, g.bx + 14 * g.C + 6, g.by + 9 * g.C + 6, 10, G_GLASS2, RGB(92, 76, 48));
        for (int cy = 0; cy < chChestH; cy++) for (int cx = 0; cx < chChestW; cx++) { int l = g.cx + cx * g.C, t = g.cy + cy * g.C; RRect(l + 1, t + 1, l + g.C - 1, t + g.C - 1, 4, RGB(16, 14, 12), RGB(36, 32, 26)); }
        for (int cy = 0; cy < 9; cy++) for (int cx = 0; cx < 14; cx++) { int l = g.bx + cx * g.C, t = g.by + cy * g.C; RRect(l + 1, t + 1, l + g.C - 1, t + g.C - 1, 4, RGB(16, 14, 12), RGB(36, 32, 26)); }
        std::string hotName; int hotValue = -1;
        for (auto& it : chChest) {
            if (chDragFrom == 1 && chDragIdx == it.idx) continue;
            int l = g.cx + it.x * g.C, t = g.cy + it.y * g.C, r = l + it.w * g.C, b = t + it.h * g.C;
            bool sel = chHoverGrid == 1 && chCx >= it.x && chCx < it.x + it.w && chCy >= it.y && chCy < it.y + it.h;
            if (sel) { hotName = it.name; hotValue = it.value; RRect(l + 1, t + 1, r - 1, b - 1, 6, G_SEL, G_GOLD, 2); }
            DrawIcon(it.pic, l + 3, t + 3, r - 3, b - 3);
        }
        for (auto& it : h.items) if (it.where == 'B') {
            if (chDragFrom == 2 && chDragIdx == it.idx) continue;
            int l = g.bx + it.x * g.C, t = g.by + it.y * g.C, r = l + it.w * g.C, b = t + it.h * g.C;
            bool sel = chHoverGrid == 2 && chCx >= it.x && chCx < it.x + it.w && chCy >= it.y && chCy < it.y + it.h;
            if (sel) { hotName = it.name; hotValue = it.value; RRect(l + 1, t + 1, r - 1, b - 1, 6, G_SEL, G_GOLD, 2); }
            DrawIcon(it.pic, l + 3, t + 3, r - 3, b - 3, false);
        }
        RRect(g.tx, g.ty, g.tx + 300, g.ty + 54, 14, chChest.empty() ? G_GLASS2 : G_SEL, G_GOLD, 2);
        Text(g.tx + 150, g.ty + 12, chChest.empty() ? "Empty" : (Pad_InUse() ? "Take all  (X)" : "Take all"), fTab, chChest.empty() ? G_DIM : RGB(255, 248, 230), DT_CENTER, 280);
        if (!hotName.empty()) {
            Text(g.tx + 330, g.ty + 4, hotName, fTab, G_GOLD, DT_LEFT, CH_CR - g.tx - 340);
            if (hotValue >= 0) Text(g.tx + 330, g.ty + 38, "Value " + std::to_string(hotValue) + " gold", fSmall, G_DIM, DT_LEFT, 400);
        } else Text(g.tx + 330, g.ty + 16, chChest.empty() ? "Nothing left in the chest." : "Point at an item for its details.", fSmall, G_DIM, DT_LEFT, 700);
        if (chDragFrom) {                                     // (the dragged item under the mouse)
            std::string pic; int w = 1, hgt = 1;
            if (chDragFrom == 1) { for (auto& it : chChest) if (it.idx == chDragIdx) { pic = it.pic; w = it.w; hgt = it.h; } }
            else { for (auto& it : h.items) if (it.where == 'B' && it.idx == chDragIdx) { pic = it.pic; w = it.w; hgt = it.h; } }
            if (!pic.empty()) DrawIcon(pic, chDragX - w * g.C / 2, chDragY - hgt * g.C / 2, chDragX + w * g.C / 2, chDragY + hgt * g.C / 2);
        }
    } else if (chTab == 4) {
        int n = (int)h.awards.size(), per = 17;
        chScroll = std::min(chScroll, std::max(0, n - per));
        Text(CH_CX + 20, CH_CY + 10, "AWARDS", fSmall, G_GOLD);
        for (int k = 0; k < std::min(n - chScroll, per); k++) {
            int y = CH_CY + 50 + k * 40;
            Circle(CH_CX + 32, y + 15, 6, G_GOLD);
            Text(CH_CX + 52, y + 2, h.awards[chScroll + k], fRow, G_TEXT, DT_LEFT, CH_CR - CH_CX - 80);
        }
        if (!n) Text(CH_CX + 20, CH_CY + 60, "No awards yet.", fRow, G_DIM);
        if (n > per) Text(CH_CR - 30, CH_CY + 10, std::to_string(chScroll + 1) + "-" + std::to_string(std::min(n, chScroll + per)) + " of " + std::to_string(n), fSmall, G_DIM, DT_RIGHT, 300);
    } else {
        // backpack 14 x 9
        Text(INV_X, CH_CY + 12, "BACKPACK", fSmall, G_GOLD);
        RRect(INV_X - 6, INV_Y - 6, INV_X + 14 * INV_C + 6, INV_Y + 9 * INV_C + 6, 10, G_GLASS2, RGB(92, 76, 48));
        for (int cy = 0; cy < 9; cy++) for (int cx = 0; cx < 14; cx++) {
            int l = INV_X + cx * INV_C, t = INV_Y + cy * INV_C;
            RRect(l + 1, t + 1, l + INV_C - 1, t + INV_C - 1, 4, RGB(16, 14, 12), RGB(36, 32, 26));
        }
        for (auto& it : h.items) if (it.where == 'B') {
            int l = INV_X + it.x * INV_C, t = INV_Y + it.y * INV_C;
            DrawIcon(it.pic, l + 2, t + 2, l + it.w * INV_C - 2, t + it.h * INV_C - 2, false);
        }
        if (const CItem* hd = chHeld ? ItemByIdx(h, chHeld) : nullptr) {
            int l = INV_X + hd->x * INV_C, t = INV_Y + hd->y * INV_C;
            HBRUSH nb = (HBRUSH)GetStockObject(NULL_BRUSH); HPEN pen = CreatePen(PS_DOT, 1, RGB(120, 200, 255));
            HGDIOBJ ob = SelectObject(mdc, nb), op = SelectObject(mdc, pen); RoundRect(mdc, l + 3, t + 3, l + hd->w * INV_C - 3, t + hd->h * INV_C - 3, 8, 8); SelectObject(mdc, ob); SelectObject(mdc, op); DeleteObject(pen);
        }
        const CItem* sel = nullptr;
        if (chCx < 14) {
            sel = BagItemAt(h, chCx, chCy);
            int l = INV_X + chCx * INV_C, t = INV_Y + chCy * INV_C, r = l + INV_C, b = t + INV_C;
            if (sel) { l = INV_X + sel->x * INV_C; t = INV_Y + sel->y * INV_C; r = l + sel->w * INV_C; b = t + sel->h * INV_C; }
            HBRUSH nb = (HBRUSH)GetStockObject(NULL_BRUSH); HPEN pen = CreatePen(PS_SOLID, 3, G_GOLD);
            HGDIOBJ ob = SelectObject(mdc, nb), op = SelectObject(mdc, pen); RoundRect(mdc, l, t, r, b, 8, 8); SelectObject(mdc, ob); SelectObject(mdc, op); DeleteObject(pen);
        }
        // equipment
        Text(EQ_X, CH_CY + 12, "EQUIPMENT", fSmall, G_GOLD);
        for (int sl = 0; sl < 16; sl++) {
            const CItem* it = EqItem(h, sl);
            int y = EQ_Y + sl * EQ_H; bool s = chCx == 14 && chCy == sl;
            if (s) { sel = it; RRect(EQ_X - 6, y, CH_CR - 6, y + EQ_H - 2, 10, G_SEL, G_GOLD, 2); }
            if (sl >= 10 && !it && !s) continue;
            if (it) DrawIcon(it->pic, EQ_X, y + 2, EQ_X + 36, y + EQ_H - 4);
            Text(EQ_X + 44, y + 9, eqNames[sl], fSmall, G_DIM, DT_LEFT, 100);
            Text(CH_CR - 14, y + 7, it ? it->name : "-", fRow, it ? G_TEXT : RGB(110, 100, 80), DT_RIGHT, 150);
        }
        // details
        int dt = INV_Y + 9 * INV_C + 20;
        RRect(INV_X - 6, dt, INV_X + 14 * INV_C + 6, CH_CB, 12, G_GLASS2, RGB(92, 76, 48));
        if (sel) {
            DrawIcon(sel->pic, INV_X + 10, dt + 12, INV_X + 110, CH_CB - 12);
            Text(INV_X + 126, dt + 12, sel->name + (sel->broken ? "  (broken)" : ""), fTab, sel->broken ? RGB(240, 120, 100) : G_GOLD, DT_LEFT, 420);
            Text(INV_X + 14 * INV_C - 10, dt + 16, std::to_string(sel->value) + " gold", fSmall, G_DIM, DT_RIGHT, 160);
            int ny = dt + 52;
            if (!sel->stats.empty() && sel->ident) { Text(INV_X + 126, ny, sel->stats, fRow, RGB(240, 214, 150), DT_LEFT, 420); ny += 36; }   // (8.28: damage / armour)
            Wrap(INV_X + 126, ny, INV_X + 14 * INV_C - 10, CH_CB - 10, sel->ident ? sel->notes : "Not identified.", fSmall, G_TEXT);
        } else Text(INV_X + 20, dt + 20, Pad_InUse() ? "Move over an item with the D-pad for its details." : "Point at an item for its details.", fSmall, G_DIM);
    }
    // footer
    int y = CH_B - 58;
    Circle(CH_PX + 10, y + 16, 9, G_GOLD);
    Text(CH_PX + 28, y + 2, std::to_string(chGold) + " gold     " + std::to_string(chFood) + " food", fRow, G_TEXT, DT_LEFT, 400);
    bool pad = Pad_InUse();
    int x = CH_CX + 40;
    x = Prompt(x, y + 2, pad ? "LT/RT" : "Tab", "Hero");
    x = Prompt(x, y + 2, pad ? "LB/RB" : "PgUp/Dn", "Page");
    if (chTab == 2 && pad) {                                   // (8.28)
        x = Prompt(x, y + 2, "X", "Wear / use"); x = Prompt(x, y + 2, "A", "Move / mix"); x = Prompt(x, y + 2, "L3", "Sort"); x = Prompt(x, y + 2, "R3", "Identify");
    } else {
        x = Prompt(x, y + 2, pad ? "A" : "Enter", chTab == 2 ? "Wear / use" : chTab == 3 ? "Take off" : "Select");
        if (chTab == 2) x = Prompt(x, y + 2, "M / right click", "Hold: move / mix");
    }
    Prompt(x, y + 2, pad ? "B" : "Esc", "Close");
    ApplyAlpha(0, 0, g_lw, MENU_H, 255, 255);
}

const uint32_t* Menu_Pixels(bool* dirty) {
    if (redraw || !px) {
        InitGdi();
        if (screen == SCR_PAUSE) DrawPause(); else if (screen == SCR_GAME) DrawGame(); else if (screen == SCR_GE) DrawGe(); else if (screen == SCR_CHAR) DrawChar(); else DrawSettings();
        GdiFlush();
        redraw = false;
        if (dirty) *dirty = true;
    } else if (dirty) *dirty = false;
    return px;
}

// ================================================================ 5.71: MM6 DX9's settings in the enhancer's game menu
// The Graphics Enhancer's game menu shows MM6 DX9's settings in its own pages (launch.exe adds a row kind to
// MM6GE_65_GameMenu.lua): Display & performance (mode, display, resolution, frame rate, GPU world ...), Effects (RTX
// Remix's effects in RTX mode), Gameplay (pause in menus, intro videos) and a new Controller page (controller,
// cursor, deadzone, snapping, every button's action, the combos). One line per row, tab separated:
//   page \t h|s \t id \t label \t value \t help
// Ids: D_* rows; 100 + k RTX rows; 300 + i controller buttons; 400 + k combos.
static std::string Clean(std::string s) { for (char& ch : s) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' '; return s; }
std::string Menu_SettingsList() {
    std::string o;
    auto head = [&](const char* page, const std::string& label) { o += std::string(page) + "\th\t0\t" + Clean(label) + "\t\t\n"; };
    auto row = [&](const char* page, int id, const std::string& label, const std::string& value, const std::string& help) {
        o += std::string(page) + "\ts\t" + std::to_string(id) + "\t" + Clean(label) + "\t" + Clean(value) + "\t" + Clean(help) + "\n";
    };
    const Config& c = g_cfg;
    head("display", "MM6 DX9");
    for (int d : {D_DX9, D_MODE, D_MONITOR, D_RES, D_WASPECT, D_HIHZ, D_VSYNC, D_GPUWORLD, D_HDGPU, D_RESTART, D_PATCHSEL}) if (d != D_WASPECT || !(GeAbsent() || GeOff()))
        row("display", d, DisplayLabel(d), DisplayValue(d), DisplayHelp(d));
    if (c.dx9Output == 2 && c.gpuWorld) {
        head("effects", "RTX Remix (from the next start)");
        for (int k = 0; k < RTX_N; k++) row("effects", 100 + k, rtxRows[k].label, RtxConfGet(rtxRows[k].key, rtxRows[k].def) ? "On" : "Off", rtxRows[k].help);
    }
    head("world", "MM6 DX9");
    row("world", 500, "3D decorations", c.sprites3D ? "On" : "Off", "Trees, bushes, rocks and statues as solid 3D shapes made from their pictures (and real trees).");
    row("world", 501, "3D creatures & items", c.sprites3DAll ? "On" : "Off", "Monsters, people, items and spells as solid 3D bodies made from their pictures - every animation frame, facing you. Needs 3D decorations on.");
    head("test", "MM6 DX9");
    row("test", 502, "In-game statistics", Stats_Mode() == 2 ? "Full" : Stats_Mode() == 1 ? "Compact" : "Off",
        "A plate under the menu button: frames a second and frame time (Compact); Full adds the worst frame, mode and size, what the 3D world draws, memory, CPU threads, map, position, time and monsters near.");
    row("test", 503, "Performance log", PerfLog_Get() ? "On" : "Off",
        "Every 10 s while you play: MM6_DX9_perf.log in the game folder - where each frame's time goes (each part of the world's drawing on the processor, the graphics card's own time), what is sent from memory to the card, processor, memory and disk use, the limit, and what could be faster without changing the look.");
    head("mods", "MM6 DX9");
    for (int d : {D_PAUSEOPT, D_INTRO}) row("mods", d, DisplayLabel(d), DisplayValue(d), DisplayHelp(d));
    for (int d : {D_PAD, D_SPEED, D_DEADZONE, D_SNAPDPAD, D_SNAPMAG}) row("pad", d, DisplayLabel(d), DisplayValue(d), DisplayHelp(d));
    head("pad", "Buttons");
    for (int i = 0; i < PI_COUNT; i++) {
        if (g_companion && i == PI_START) { row("pad", 300 + i, g_padNames[i], "Game menu (fixed)", "This button always opens the game menu."); continue; }
        if (g_companion && i == PI_BACK) { row("pad", 300 + i, g_padNames[i], "3D world on / off (fixed)", "Switches the 3D world on the graphics card off and on while you play."); continue; }
        std::string v = ShortBind(c.pad[i]);
        if (c.pad2[i] != BC_NONE) v += " + " + ShortBind(c.pad2[i]);
        row("pad", 300 + i, g_padNames[i], v, "What this button does. Left / right: the next action.");
    }
    head("pad", "Combos (hold + press)");
    for (int k = 0; k < NUM_COMBOS; k++) {
        const Config::Combo& cb = c.combos[k];
        if (cb.mod == COMBO_UNUSED) continue;
        row("pad", 400 + k, std::string(g_padShort[cb.mod]) + " + " + g_padShort[cb.btn], cb.code != BC_NONE ? ShortBind(cb.code) : "(nothing)",
            "Hold the first button and press the second. Left / right: the next action.");
    }
    return o;
}
// one step of a row (dir -1 / +1); saved at once, used live where it can be
void Menu_SettingsStep(int id, int dir) {
    if (dir == 0) dir = 1;
    if (g_companion) SnapRestart();
    if (id >= 0 && id < D_COUNT) AdjustDisplay(id, dir);
    else if (id >= 100 && id < 100 + RTX_N) { const RtxRow& r = rtxRows[id - 100]; RtxConfSet(r.key, !RtxConfGet(r.key, r.def)); }
    else if (id >= 300 && id < 300 + PI_COUNT) {
        int b = id - 300;
        if (g_companion && (b == PI_START || b == PI_BACK)) return;   // (5.81: fixed)
        CycleCode(g_cfg.pad[b], dir);
    }
    else if (id >= 400 && id < 400 + NUM_COMBOS) CycleCode(g_cfg.combos[id - 400].code, dir);
    else if (id == 500) g_cfg.sprites3D = !g_cfg.sprites3D;
    else if (id == 501) g_cfg.sprites3DAll = !g_cfg.sprites3DAll;
    else if (id == 502) { Stats_Step(dir); Log("game menu: in-game statistics %d", Stats_Mode()); return; }
    else if (id == 503) { PerfLog_Toggle(); Log("game menu: performance log %d", PerfLog_Get()); return; }
    else return;
    ApplyLive();
    Cfg_RebuildKeymap(); Cfg_Save();
    Log("game menu: MM6 DX9 setting %d changed", id);
}
