// XInput controller -> key presses / mouse, plus menu navigation.
#include "common.h"
#include <xinput.h>
#include <math.h>
#include "combo_logic.h"
#define GetTickCount NowMs

LPARAM MakeKeyLParam(int vk, bool up, bool repeat);

typedef DWORD(WINAPI* XInputGetState_t)(DWORD, XINPUT_STATE*);
static XInputGetState_t pXInputGetState = nullptr;
static bool xinputTried = false;
static int padIndex = -1;
static DWORD lastScan = 0, lastPoll = 0;

static bool prevIn[PI_COUNT], prevIn_tmp[PI_COUNT];
static int holdCount[0x300];        // per binding code (incl. BC_RAWKEY | vk)
static DWORD holdSince[256], lastRepeat[256];
static bool vkHeld[256];
static bool mouseHeld[3];

bool Pad_IsHeld(int vk) {
    vk &= 0xFF;
    if (vk == VK_LBUTTON) return mouseHeld[0];
    if (vk == VK_RBUTTON) return mouseHeld[1];
    if (vk == VK_MBUTTON) return mouseHeld[2];
    return vkHeld[vk];
}

static void PostKey(int vk, bool down, bool repeat) {
    if (g_companion) { Out_Key(vk, down); return; }      // real input: works with every patch/hook
    if (!g_hwnd) return;
    LPARAM l = MakeKeyLParam(vk, !down, repeat) | ((LPARAM)1 << 25);
    PostMessageA(g_hwnd, down ? WM_KEYDOWN : WM_KEYUP, vk, l);
}

// code: a game command's original key, or BC_RAWKEY | vk for an exact key
static int KeyFor(int code) {
    if (code & BC_RAWKEY) return code & 0xFF;
    return g_companion ? GF_Physical(code & 0xFF) : (code & 0xFF);
}
// Timed input: games and patches that poll keys once per frame (GetAsyncKeyState - GrayFace's
// inventory / quick save / quick load hotkeys) miss a press and release sent in the same instant.
struct Timed { DWORD at; int what; uint16_t code; bool down; };   // what: 0 key (vk), 1 binding code
static Timed timed[64]; static int timedN = 0;
static void Schedule(DWORD delayMs, int what, uint16_t code, bool down) {
    if (timedN < 64) timed[timedN++] = {NowMs() + delayMs, what, code, down};
}
static const DWORD TAP_HOLD_MS = 150;

// Menu tiles: the game is just resuming from pause, so wait a moment, then hold the key.
void Pad_TapKey(int code) {
    int vk = KeyFor(code);
    Schedule(80, 0, (uint16_t)vk, true);
    Schedule(80 + TAP_HOLD_MS, 0, (uint16_t)vk, false);
}
bool Pad_Connected() { return padIndex >= 0; }
// 4.69: which interface to show - the controller's (button prompts, Y / LB / RB on the pages) once the controller is
// used, keyboard & mouse once a real key is pressed or the mouse moved
static volatile bool padMode = false; static volatile DWORD padUsedAt = 0;
bool Pad_InUse() { return padIndex >= 0 && padMode; }
void Input_KeyboardMouseUsed() {
    if (!padMode) return;
    if (GetTickCount() - padUsedAt < 250) return;        // (the controller's own cursor moves / clicks)
    padMode = false; Log("input: keyboard & mouse interface");
}
static void PadUsed() { padUsedAt = GetTickCount(); if (!padMode) { padMode = true; Log("input: controller interface"); } }

// 4.63: LB / RB on the game's own pages - character, spells, quests, notes, map, calendar, rest - go to the
// previous / next page in that order (as the Graphics Enhancer's icon bar lists them). The open page is closed
// (Escape) and the next one opened with its key (GrayFace's key settings followed).
// MM6's screens: 7 character, 8 spellbook, 5 rest; 3 and 6 hold quests, notes, map and calendar.
static const int PAGE_N = 7;
static int pageLast = -1; static DWORD pageAt = 0;
static int pgState = 0, pgNext = 0, pgEscs = 0; static DWORD pgAt = 0, pgSeen0 = 0;
static int PageKey(int p) {
    switch (p) {
    case 0: return BC_RAWKEY | GF_Key("InventoryKey", 'I');
    case 1: return 'C'; case 2: return 'Q'; case 3: return 'N'; case 4: return 'M'; case 5: return 'T'; default: return 'R';
    }
}
static int PageOfScreen(int scr) {
    if (scr == 7 || scr == 15) return 0;
    if (scr == 8) return 1;
    if (scr == 5) return 6;
    if (scr == 3 || scr == 6) return (pageLast >= 2 && pageLast <= 5) ? pageLast : (scr == 3 ? 2 : 3);
    return -1;
}
bool Pad_PageScreen() { return g_companion && PageOfScreen(Gfx_Screen()) >= 0; }
static void PageStep(int dir) {
    int cur = PageOfScreen(Gfx_Screen());
    if (cur < 0) return;
    int next = (cur + dir + PAGE_N) % PAGE_N;
    pageLast = next; pageAt = NowMs();
    // 4.70: switched by the bridge script the way the enhancer's chapter icons do it - MM6's exit action of this page,
    // then the next page's open action from the game view. No Escape key any more: an Escape that reached the game
    // view (4.63 - 4.69) opened MM6's game menu.
    Gfx_Command(6, 0, dir, 0, 0, nullptr);
    Log("controller: page %d -> %d (screen %d)", cur, next, Gfx_Screen());
}
static void PageTick() {
    if (!pgState) return;
    DWORD now = NowMs();
    pageAt = now;                                        // (the bumpers stay ours while switching)
    if (now - pgAt > 1500) { pgState = 0; Log("controller: page switch gave up (screen %d)", Gfx_Screen()); return; }
    if (now - pgAt < 140) return;
    int s = Gfx_Screen();
    if (s == 1 && pgEscs < 2) {                          // MM6's game menu came up: close it again
        Schedule(0, 0, VK_ESCAPE, true); Schedule(50, 0, VK_ESCAPE, false);
        pgEscs++; pgAt = now; pgSeen0 = 0;
        Log("controller: the game menu came up while switching pages - closed");
        return;
    }
    if (s != 0) { pgSeen0 = 0; return; }
    if (!pgSeen0) { pgSeen0 = now; return; }
    if (now - pgSeen0 < 60) return;                      // the game view for a moment (no Escape still on its way)
    int vk = KeyFor(PageKey(pgNext));
    Schedule(0, 0, (uint16_t)vk, true); Schedule(TAP_HOLD_MS, 0, (uint16_t)vk, false);
    pgState = 0;
}

static DWORD menuWantAt = 0, menuSentAt = 0; static int menuTries = 0;
static int MM6Screen() { return *(volatile int32_t*)0x4BCDD8; }
// 6.73: MM6's own window's buttons and its action queue - companion.cpp (LoadGame_*)
static void Fire(uint16_t code, bool down) {
    if (code == BC_NONE) return;
    int& hc = holdCount[code < 0x300 ? code : 0];
    if (down) { if (hc++ > 0) return; } else { if (hc <= 0) { hc = 0; return; } if (--hc > 0) return; }
    switch (code) {
    case BC_LCLICK: mouseHeld[0] = down; if (g_companion) Out_MouseButton(0, down); else Win_PostClick(0, down); return;
    case BC_RCLICK: mouseHeld[1] = down; if (g_companion) Out_MouseButton(1, down); else Win_PostClick(1, down); return;
    case BC_MCLICK: mouseHeld[2] = down; if (g_companion) Out_MouseButton(2, down); else Win_PostClick(2, down); return;
    // 5.62: only the Graphics Enhancer's game menu from the controller - Back / a pause binding open it as Start does
    // (MM6 DX9's own menus stay on F10 on the keyboard)
    case BC_MENU: case BC_PAUSE: if (g_companion) { Fire(BC_GAMEMENU, down); return; } if (down) (code == BC_MENU ? Menu_Open() : Menu_OpenPause()); return;
    case BC_SNAPUP: case BC_SNAPDOWN: case BC_SNAPLEFT: case BC_SNAPRIGHT: if (down) Snap_Dir(code - BC_SNAPUP); return;
    case BC_CANCEL:                                     // 4.75: Escape, but not in the bare game view (the game menu)
    case BC_GAMEMENU:
        if (down) {
            int sc = g_companion ? Gfx_Screen() : -1;
            // nothing to cancel in the game view: no game menu (4.76: and
            // just after B closed something - the Escape for it must not reach the game view as a second one)
            static DWORD lastCancel = 0;
            // 5.65: MM6's own screen number, read now (the bridge's copy is a few frames old - just after the menu was
            // closed it still said "menu" and the next press was dropped)
            if (code == BC_GAMEMENU && g_companion) {
                sc = MM6Screen();
                if (sc != 0) return;                                          // 4.77: Start only opens the game menu
                if (menuWantAt) return;                                       // (a press already on its way: not a second one)
                menuWantAt = menuSentAt = GetTickCount(); menuTries = 0;
            }
            if (code == BC_CANCEL) {
                // 6.89: MM6's own screen, read now (the bridge's copy can be old: B in the plain game view went through
                //  as Escape and opened the game menu). In the game view (screen 0) B does nothing unless a spell is
                //  being aimed; it only ever closes or cancels.
                if (g_companion) {
                    bool inGame = !IsBadReadPtr((const void*)0x5F811C, 4) && *(const int32_t*)0x5F811C == -1;
                    int live = MM6Screen();
                    if (inGame && live == 0 && !Gfx_TargetMode()) return;
                    if (sc == 0 && live == 0 && !Gfx_TargetMode()) return;
                }
                if (GetTickCount() - lastCancel < 400) return;
                lastCancel = GetTickCount();
            }
            // (5.66: a short Escape for the game menu too - held 150 ms it was still down when the menu had opened, and
            //  the menu took it as its own Escape and closed again)
            Schedule(0, 0, VK_ESCAPE, true); Schedule(code == BC_CANCEL ? 30 : 40, 0, VK_ESCAPE, false);
        }
        return;
    case BC_INVENTORY:                                  // a tap (held, it would repeat and close it again)
        if (down) { int vk = g_companion ? GF_Key("InventoryKey", 'I') : 'I'; Schedule(0, 0, (uint16_t)vk, true); Schedule(TAP_HOLD_MS, 0, (uint16_t)vk, false); }
        return;
    case BC_WHEELUP: case BC_WHEELDOWN:
        if (down && g_companion) { Out_Wheel(code == BC_WHEELUP ? WHEEL_DELTA : -WHEEL_DELTA); return; }
        if (down && g_hwnd) {
            POINT p; Real_GetCursorPos(&p);
            PostMessageA(g_hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, code == BC_WHEELUP ? WHEEL_DELTA : -WHEEL_DELTA), MAKELPARAM(p.x, p.y));
        }
        return;
    }
    if (code < 256 || (code & BC_RAWKEY)) {
        int vk = KeyFor(code);
        vkHeld[vk] = down;
        holdSince[vk] = lastRepeat[vk] = GetTickCount();
        PostKey(vk, down, false);
    }
}

// ---- combos (logic in combo_logic.h, shared with the tests)
static ComboEngine<PI_COUNT, NUM_COMBOS> combo;
// 5.65: the controller's game-menu button: MM6 sometimes misses the Escape (a frame where it does not look at the keys,
// the key's release too soon after the press). When the game view is still there 0.5 s later the Escape is sent again
// (twice at most); a second press of the button meanwhile is not sent - it would close the menu just opening.
static void MenuRetryTick() {
    if (!menuWantAt) return;
    DWORD now = GetTickCount();
    int sc = MM6Screen();
    if (sc != 0) { menuWantAt = 0; return; }                         // opened (or another screen came)
    if (now - menuSentAt < 500) return;
    if (menuTries >= 2 || Menu_IsOpen()) { menuWantAt = 0; Log("controller: the game menu did not open"); return; }
    menuTries++; menuSentAt = now;
    Schedule(0, 0, VK_ESCAPE, true); Schedule(40, 0, VK_ESCAPE, false);
    Log("controller: the game menu did not open - Escape sent again (%d)", menuTries);
}
static void ProcessTimed() {
    DWORD now = NowMs();
    for (int i = 0; i < timedN;) {
        if ((int)(now - timed[i].at) >= 0) {
            Timed t = timed[i];
            timed[i] = timed[--timedN];
            if (t.what == 0) { vkHeld[t.code] = t.down; PostKey(t.code, t.down, false); }
            else Fire(t.code, t.down);
        } else i++;
    }
}
static_assert(sizeof(ComboEngine<PI_COUNT, NUM_COMBOS>::Combo) == sizeof(Config::Combo), "combo layout");
static void ButtonEdge(int i, bool down, const bool* in) {
    combo.edge(i, down, in, g_cfg.pad, g_cfg.pad2, (const ComboEngine<PI_COUNT, NUM_COMBOS>::Combo*)g_cfg.combos,
               [](uint16_t code, bool d, bool tap) {
                   Fire(code, d);
                   if (tap) Schedule(TAP_HOLD_MS, 1, code, false);   // keep a tapped modifier's action pressed briefly
               });
}

void Pad_ReleaseAll() {
    combo.reset();
    // prevIn is kept on purpose: a button still held after this must not
    // register a fresh press (e.g. Back that just opened the menu).
    for (int c = 1; c < 0x300; c++) if (holdCount[c] > 0) { holdCount[c] = 1; Fire((uint16_t)c, false); }
}

static bool LoadXInput() {
    if (pXInputGetState) return true;
    if (xinputTried) return false;
    xinputTried = true;
    const char* dlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll", "xinput1_2.dll", "xinput1_1.dll"};
    for (const char* d : dlls) {
        HMODULE m = LoadLibraryA(d);
        if (m && (pXInputGetState = (XInputGetState_t)GetProcAddress(m, "XInputGetState"))) { Log("using %s", d); return true; }
    }
    return false;
}

extern "C" { volatile float MM6DX9_PadMoveF = 0, MM6DX9_PadMoveR = 0; volatile long MM6DX9_PadMoveOn = 0; }
// 9.84: the right stick's look rate for MM6DX9.dll, which turns by it on MM6's thread, once a frame, by the frame's own
//  time (1/2048 turns a second; MM6DX9_PadLookOn 0 when the stick is not looking)
extern "C" { volatile float MM6DX9_PadLookYaw = 0, MM6DX9_PadLookPitch = 0; volatile long MM6DX9_PadLookOn = 0; volatile DWORD MM6DX9_PadLookStamp = 0; }
static bool PatchTurnsStick() {
    static int v = -1; static DWORD at = 0;
    if (v < 0 || (v == 0 && GetTickCount() - at > 3000)) {
        at = GetTickCount(); HMODULE m = GetModuleHandleA("MM6DX9.dll");
        // 9.85: the stick values are handed to the patch itself (no lookup of ddraw.dll by name, which DxWrapper's
        //  system ddraw.dll could answer); only when the patch takes them does ddraw leave the turning to it
        typedef int (*A)(volatile float*, volatile float*, volatile long*, volatile DWORD*);
        A att = m ? (A)GetProcAddress(m, "MM6DX9_PadLookAttach") : nullptr;
        v = att && att(&MM6DX9_PadLookYaw, &MM6DX9_PadLookPitch, &MM6DX9_PadLookOn, &MM6DX9_PadLookStamp) ? 1 : 0;
        static int said = -1; if (said != v) { said = v; Log(v ? "controller look: the right stick handed to MM6 DX9's patch (it turns the party on MM6's thread)"
            : !m ? "controller look: MM6DX9.dll not loaded - the right stick turns from here" : !att ? "controller look: MM6DX9.dll has no stick handshake (an old one?) - the right stick turns from here"
            : "controller look: the patch has no place to turn from yet - the right stick turns from here"); }
    }
    return v == 1;
}
static float Axis(SHORT v, float dz) {
    float f = v / 32767.0f; if (f < -1) f = -1;
    float a = fabsf(f);
    if (a < dz) return 0;
    return (f < 0 ? -1 : 1) * (a - dz) / (1 - dz);
}

void Pad_Poll() {
    ProcessTimed();                 // before any early return: menu tiles work without a controller too
    MenuRetryTick();
    PageTick();
    DWORD now = GetTickCount();
    // dt from the precise clock: GetTickCount only moves in ~16 ms steps, which made stick turning judder
    static LARGE_INTEGER qf, qlast; LARGE_INTEGER qn; QueryPerformanceCounter(&qn);
    if (!qf.QuadPart) { QueryPerformanceFrequency(&qf); qlast = qn; }
    float dt = (float)((double)(qn.QuadPart - qlast.QuadPart) / (double)qf.QuadPart); if (dt > 0.1f) dt = 0.1f;
    qlast = qn; lastPoll = now;
    if (!g_cfg.controllerOn || !g_hwnd || !LoadXInput()) return;
    if (!Win_AppActive()) { if (padIndex >= 0) Pad_ReleaseAll(); return; }

    XINPUT_STATE st = {};
    if (padIndex < 0) {
        if (now - lastScan < 1500) return;
        lastScan = now;
        for (int i = 0; i < 4; i++) if (pXInputGetState(i, &st) == ERROR_SUCCESS) { padIndex = i; break; }
        if (padIndex < 0) return;
        Log("controller found at slot %d", padIndex);
    }
    if (pXInputGetState(padIndex, &st) != ERROR_SUCCESS) { Pad_ReleaseAll(); padIndex = -1; return; }

    const XINPUT_GAMEPAD& g = st.Gamepad;
    float dz = g_cfg.deadzone / 100.0f;
    float lx = Axis(g.sThumbLX, dz), ly = Axis(g.sThumbLY, dz);
    float rx = Axis(g.sThumbRX, dz), ry = Axis(g.sThumbRY, dz);
    bool in[PI_COUNT] = {};
    WORD b = g.wButtons;
    in[PI_A] = b & XINPUT_GAMEPAD_A; in[PI_B] = b & XINPUT_GAMEPAD_B;
    in[PI_X] = b & XINPUT_GAMEPAD_X; in[PI_Y] = b & XINPUT_GAMEPAD_Y;
    in[PI_LB] = b & XINPUT_GAMEPAD_LEFT_SHOULDER; in[PI_RB] = b & XINPUT_GAMEPAD_RIGHT_SHOULDER;
    in[PI_LT] = g.bLeftTrigger > 60; in[PI_RT] = g.bRightTrigger > 60;
    in[PI_BACK] = b & XINPUT_GAMEPAD_BACK; in[PI_START] = b & XINPUT_GAMEPAD_START;
    in[PI_L3] = b & XINPUT_GAMEPAD_LEFT_THUMB; in[PI_R3] = b & XINPUT_GAMEPAD_RIGHT_THUMB;
    in[PI_DUP] = b & XINPUT_GAMEPAD_DPAD_UP; in[PI_DDOWN] = b & XINPUT_GAMEPAD_DPAD_DOWN;
    in[PI_DLEFT] = b & XINPUT_GAMEPAD_DPAD_LEFT; in[PI_DRIGHT] = b & XINPUT_GAMEPAD_DPAD_RIGHT;
    in[PI_LSUP] = ly > 0.35f; in[PI_LSDOWN] = ly < -0.35f;
    in[PI_LSLEFT] = lx < -0.35f; in[PI_LSRIGHT] = lx > 0.35f;
    {   // 9.55: analog movement - in the game view the left stick moves the party in any direction at any speed, as
        //  in a modern game, instead of pressing MM6's arrow keys (four directions, always full speed). The stick only
        //  holds the forward binding (so MM6 moves at all, walking or running as it would); MM6 DX9's patch then turns
        //  and scales that movement to the stick (MM6DX9_PadMove*, read on MM6's own thread). [Display] AnalogMove = 0: keys.
        bool gameView = !Menu_IsOpen() && !IsBadReadPtr((const void*)0x5F811C, 4) && *(const int32_t*)0x5F811C == -1 && *(const int32_t*)0x4BCDD8 == 0;
        float m = sqrtf(lx * lx + ly * ly);
        if (DxIni("AnalogMove", 1) && gameView && m > 0.0f) {
            bool go = m > 0.15f;
            in[PI_LSUP] = go; in[PI_LSDOWN] = in[PI_LSLEFT] = in[PI_LSRIGHT] = false;
            float k = m > 1 ? 1 / m : 1;
            MM6DX9_PadMoveF = ly * k; MM6DX9_PadMoveR = lx * k; MM6DX9_PadMoveOn = go ? 1 : 0;
        } else MM6DX9_PadMoveOn = 0;
    }
    { bool any = lx != 0 || ly != 0 || rx != 0 || ry != 0; for (int i = 0; i < PI_COUNT && !any; i++) any = in[i]; if (any) PadUsed(); }

    if (Menu_IsOpen()) {
        // Navigation with auto-repeat on directions
        static DWORD navNext[PI_COUNT];
        struct { int pi; int nav; bool rep; } map[] = {
            {PI_DUP, MN_UP, true}, {PI_LSUP, MN_UP, true}, {PI_DDOWN, MN_DOWN, true}, {PI_LSDOWN, MN_DOWN, true},
            {PI_DLEFT, MN_LEFT, true}, {PI_LSLEFT, MN_LEFT, true}, {PI_DRIGHT, MN_RIGHT, true}, {PI_LSRIGHT, MN_RIGHT, true},
            {PI_A, MN_ACCEPT, false}, {PI_B, MN_BACK, false}, {PI_BACK, MN_BACK, false}, {PI_START, MN_BACK, false},
            {PI_LB, MN_TABPREV, false}, {PI_RB, MN_TABNEXT, false}, {PI_X, MN_RESET, false},
            {PI_Y, MN_ALT, false}, {PI_LT, MN_HEROPREV, false}, {PI_RT, MN_HERONEXT, false},
            {PI_L3, MN_L3, false}, {PI_R3, MN_R3, false},   // (8.28: the sticks pressed - sort, identify)
        };
        for (auto& e : map) {
            if (in[e.pi] && !prevIn[e.pi]) { Menu_PadNav(e.nav); navNext[e.pi] = now + 350; }
            else if (in[e.pi] && e.rep && now >= navNext[e.pi]) { Menu_PadNav(e.nav); navNext[e.pi] = now + 90; }
            if (!Menu_IsOpen()) break;
        }
        memcpy(prevIn, in, sizeof in);
        if (!Menu_IsOpen()) {   // closed by this press: don't leak it into the game
            for (int i = 0; i < PI_COUNT; i++) prevIn[i] = in[i];
        }
        return;
    }

    memcpy(prevIn_tmp, prevIn, sizeof prevIn);
    memcpy(prevIn, in, sizeof in);
    // Menus: the D-pad jumps the cursor between clickable things (with auto-repeat while held).
    // A press taken for snapping is released here too, so nothing sticks.
    static bool snapHeld[PI_COUNT]; static DWORD snapNext[PI_COUNT];
    int scr = (g_cfg.snapDpad && g_companion) ? Snap_Screen() : -1;
    // 5.76: the game menu (and its save / load / controls pages): the D-pad always snaps to its buttons, the left
    // stick moves the cursor freely (not in steps)
    int gmScr = g_companion ? MM6Screen() : -1;
    // (6.17: in the game only - the main menu's own Load Game screen is screen 12 too: there the D-pad and the sticks
    //  work as on MM6's other screens, onto its own buttons (the tick and the cross), not the game menu's panels)
    bool inGame = !IsBadReadPtr((const void*)0x5F811C, 4) && *(const int32_t*)0x5F811C == -1;
    bool inGm = inGame && (gmScr == 1 || gmScr == 2 || gmScr == 11 || gmScr == 12);
    if (inGm && scr < 0 && g_companion) scr = Snap_Screen();
    static bool pageHeld[PI_COUNT];
    bool onPage = Pad_PageScreen() && !pgState && NowMs() - pageAt > 450;   // (not while the last step is still switching)
    // 6.67: the main menu's Load Game (MM6's own window, the tick and the cross): A is a plain short click (no Space
    // key with it - Space and a click held across the window closing glitched the controller), B presses the cross
    // (Cancel), Start / Y the tick (Load), straight as MM6's own buttons; each press is kept until it is let go
    const bool mmLoad = g_companion && !inGame && gmScr == 12;   // (6.68: the main menu's screen 12 is only ever Load Game)
    for (int i = 0; i < PI_COUNT; i++) {
        // 6.92: the number pad (MM6 waits for a number, e.g. at the bank): the D-pad / left stick move over it, A presses,
        //  X deletes, Y is Enter; B goes on as Cancel
        {
            static bool npHeld[PI_COUNT]; static DWORD npNext[PI_COUNT];
            if (Numpad_Active() && i != PI_B) {
                int what = i == PI_DUP || i == PI_LSUP ? 0 : i == PI_DDOWN || i == PI_LSDOWN ? 1 : i == PI_DLEFT || i == PI_LSLEFT ? 2 : i == PI_DRIGHT || i == PI_LSRIGHT ? 3 : i == PI_A ? 4 : i == PI_X ? 5 : i == PI_Y ? 6 : -1;
                if (what >= 0) {
                    if (in[i] && !prevIn_tmp[i]) { Numpad_Pad(what); npHeld[i] = true; npNext[i] = now + 400; }
                    else if (in[i] && npHeld[i] && what <= 3 && now >= npNext[i]) { Numpad_Pad(what); npNext[i] = now + 160; }
                    if (!in[i]) npHeld[i] = false;
                    continue;
                }
            }
            if (npHeld[i]) { if (!in[i]) npHeld[i] = false; continue; }
        }
        {
            static bool lgHeld[PI_COUNT];
            if (i == PI_A || i == PI_B || i == PI_Y || i == PI_START || i == PI_X) {
                if (mmLoad && in[i] && !prevIn_tmp[i] && (i == PI_X || SaveDel_Active())) {
                    // 6.77: X asks to delete the chosen saved game; while asked, A deletes, B keeps
                    if (i == PI_X) SaveDel_Open("controller");
                    else if (i == PI_A) SaveDel_Key(VK_RETURN);
                    else if (i == PI_B) SaveDel_Key(VK_ESCAPE);
                    lgHeld[i] = true; continue;
                }
                if (mmLoad && in[i] && !prevIn_tmp[i]) {
                    // (6.68, from MM6.exe's own dialog code at 0x42FB21: 164 / 166 only show the tick / cross pressed
                    //  in - the loading itself is action 82 (0x52: "load the chosen game", which MM6 queues after the
                    //  tick's press) and closing the window action 113 (0x71, what Esc does). 6.67 queued 164 alone:
                    //  the tick went down and nothing happened.)
                    int ga = -1, gx = 0, gy = 0;
                    if (i == PI_A && Companion_CursorGame(gx, gy)) ga = LoadGame_ButtonAt(gx, gy);
                    if (i == PI_A && ga != 164 && ga != 166) { Fire(BC_LCLICK, true); Schedule(60, 1, BC_LCLICK, false); }
                    else if (i == PI_B || ga == 166) LoadGame_Request(2, "controller");
                    else if (i != PI_X) LoadGame_Request(1, "controller");
                    lgHeld[i] = true; continue;
                }
                if (lgHeld[i]) { if (!in[i]) lgHeld[i] = false; continue; }
            }
        }
        // 4.71: the pages with the controller - LT / RT previous / next hero, A click, Y item info (right click; in the
        // spellbook the next school, as Tab), X sort the backpack, D-pad left / right Stats - Skills - Inventory - Awards
        // 4.72: the left stick left / right on the pages does what the D-pad does there
        if (g_companion && (i == PI_LSLEFT || i == PI_LSRIGHT)) {
            static bool lsHeld[2]; static DWORD lsNext[2]; int j = i == PI_LSLEFT ? 0 : 1;
            bool page = Pad_PageScreen() && !pgState;
            if (in[i] && !prevIn_tmp[i] && page) {
                if (Gfx_Screen() == 7) Gfx_Command(9, 0, j ? 1 : -1, 0, 0, nullptr);
                else Snap_Dir(j ? 3 : 2);
                lsHeld[j] = true; lsNext[j] = now + 350; continue;
            }
            if (lsHeld[j]) {
                if (!in[i]) lsHeld[j] = false;
                else if (Gfx_Screen() != 7 && now >= lsNext[j]) { Snap_Dir(j ? 3 : 2); lsNext[j] = now + 150; }
                continue;
            }
        }
        // 5.92: LB / RB in the game menu: the setting under the cursor one value back / on (its left / right arrow; held:
        // repeats) - what the left stick did there
        if (g_companion && (i == PI_LB || i == PI_RB) && inGm) {
            static DWORD bumpNext[2]; int k = i == PI_LB ? 0 : 1;
            if (in[i] && !prevIn_tmp[i]) { Gm_ArrowClick(k ? 1 : -1); bumpNext[k] = now + 380; }
            else if (in[i] && now >= bumpNext[k]) { Gm_ArrowClick(k ? 1 : -1); bumpNext[k] = now + 160; }
            continue;
        }
        // 5.85: RB in the game view (only there) opens the rest screen (MM6's Rest key); on the pages it still switches
        if (g_companion && i == PI_RB) {
            static bool rbRest = false;
            if (in[i] && !prevIn_tmp[i] && MM6Screen() == 0 && !pgState && NowMs() - pageAt > 700 && !Menu_IsOpen()) {
                int vk = KeyFor('R');
                // (5.89: a short tap - held 150 ms, the key was still down when the rest screen had opened, and the rest
                //  screen took it as its own R: it rested at once)
                Schedule(0, 0, (uint16_t)vk, true); Schedule(30, 0, (uint16_t)vk, false);
                rbRest = true; continue;
            }
            if (rbRest) { if (!in[i]) rbRest = false; continue; }
        }
        // 5.89: the right stick pressed in on every screen other than the game view = a right click (held as long)
        if (g_companion && i == PI_R3) {
            static bool r3Held = false;
            if (in[i] && !prevIn_tmp[i] && MM6Screen() != 0) { Fire(BC_RCLICK, true); r3Held = true; continue; }
            if (r3Held) { if (!in[i]) { r3Held = false; Fire(BC_RCLICK, false); } continue; }
        }
        // 5.89: a button while one of MM6's movies plays (the death movie, the intro ...): skips it (Escape)
        // 6.64: B instead of Start, and B does only that - it is held back until it is let go, so nothing else gets
        // it; Start does nothing while a movie plays
        {
            // 6.91: only a full-screen movie (MM6 screen 16, or one in the main menu). MM6's movie object stays set by a
            //  house's talking picture after the house is left: B in the game view went through as Escape there and
            //  opened the game menu. In a house B is the plain Cancel (closes one step).
            const bool movie = *(volatile uint32_t*)(0x9DE330 + 0x34) != 0 && (MM6Screen() == 16 || (!IsBadReadPtr((const void*)0x5F811C, 4) && *(const int32_t*)0x5F811C != -1));
            static bool bSkip = false, startHeld = false;
            if (g_companion && i == PI_B) {
                if (in[i] && !prevIn_tmp[i] && movie) {
                    Schedule(0, 0, VK_ESCAPE, true); Schedule(40, 0, VK_ESCAPE, false);
                    Log("controller: B - movie skipped");
                    bSkip = true; continue;
                }
                if (bSkip) { if (!in[i]) bSkip = false; continue; }
            }
            if (g_companion && i == PI_START) {
                if (in[i] && !prevIn_tmp[i] && movie) { startHeld = true; continue; }
                if (startHeld) { if (!in[i]) startHeld = false; continue; }
            }
        }
        // 5.74: Start only ever opens the game menu (the Graphics Enhancer's); Select switches the 3D world on the
        // graphics card on / off - whatever they are bound to otherwise
        // 5.81: Y too - only ever the game menu, on every screen (also the character pages, where it was the Inventory)
        if (g_companion && i == PI_START) {   // (5.88: Y is the Inventory again)
            if (in[i] != prevIn_tmp[i]) Fire(BC_GAMEMENU, in[i]);
            continue;
        }
        if (g_companion && i == PI_BACK) {
            if (in[i] && !prevIn_tmp[i]) GpuWorld_Toggle();
            continue;
        }
        // 5.67: the left stick pressed in on the character screen = a right click (item / stat info), held as long as it is
        if (g_companion && i == PI_L3) {
            static bool l3Held = false;
            int s3 = Gfx_Screen();
            if (in[i] && !prevIn_tmp[i] && (s3 == 7 || s3 == 15)) { Fire(BC_RCLICK, true); l3Held = true; continue; }
            if (l3Held) { if (!in[i]) { l3Held = false; Fire(BC_RCLICK, false); } continue; }
        }
        // 5.51: X in a chest window with AutoLoot's "Loot All": the cursor onto that button and a click (its release
        // with X's)
        if (g_companion && i == PI_X) {
            static bool lootHeld = false;
            if (in[i] && !prevIn_tmp[i] && Gfx_Screen() == 10 && Gfx_PointAtLoot()) {
                Schedule(40, 1, BC_LCLICK, true);
                lootHeld = true; continue;
            }
            if (lootHeld) { if (!in[i]) { lootHeld = false; Schedule(60, 1, BC_LCLICK, false); } continue; }
        }
        if (g_companion && (i == PI_LT || i == PI_RT || i == PI_A || i == PI_Y || i == PI_X || i == PI_DLEFT || i == PI_DRIGHT)) {
            static bool held[PI_COUNT]; static int heldCode[PI_COUNT];
            int sc = Gfx_Screen();
            // 5.54: LT / RT in a chest window too: the previous / next hero (whose backpack is shown)
            // 5.58: on every screen other than the game view (houses, shops, chests, menus...): the previous / next hero
            bool page = (Pad_PageScreen() && !pgState) || (sc > 0 && (i == PI_LT || i == PI_RT));
            // 4.74: Y opens the Inventory (on the Inventory itself: item info); X in the spellbook: next school
            if (in[i] && !prevIn_tmp[i] && page && !((i == PI_DLEFT || i == PI_DRIGHT) && sc != 7) && !(i == PI_X && sc != 7 && sc != 8)) {
                heldCode[i] = 0;
                bool onInv = (sc == 7 || sc == 15) && Gfx_CharTab() == 103;
                if (i == PI_LT || i == PI_RT) Gfx_Command(8, 0, i == PI_LT ? -1 : 1, 0, 0, nullptr);
                else if (i == PI_DLEFT || i == PI_DRIGHT) Gfx_Command(9, 0, i == PI_DLEFT ? -1 : 1, 0, 0, nullptr);
                else if (i == PI_X && sc == 8) { int vk = KeyFor(VK_TAB); Schedule(0, 0, (uint16_t)vk, true); Schedule(TAP_HOLD_MS, 0, (uint16_t)vk, false); }
                else if (i == PI_X) Gfx_Command(7, 0, 0, 0, 0, nullptr);
                else if (i == PI_Y && !onInv) Gfx_Command(10, 0, 0, 0, 0, nullptr);
                else { heldCode[i] = i == PI_A ? BC_LCLICK : BC_RCLICK; Fire((uint16_t)heldCode[i], true); }
                held[i] = true; continue;
            }
            if (held[i]) { if (!in[i]) { held[i] = false; if (heldCode[i]) { Fire((uint16_t)heldCode[i], false); heldCode[i] = 0; } } continue; }
        }
        // 6.84: on MM6's own screens in the game (houses, dialogs, the "travel to ..." question at a map's edge...) A is
        //  only the click. With Space as well (A's game-view binding), MM6 took Space as "yes / the chosen topic": a
        //  click on Back / Leave / the cross went through as Space first and the party travelled instead.
        if (i == PI_A && g_companion && (inGame || gmScr == 21)) {     // (6.86: Create Party too - Space there is not a click)
            static bool aHeld = false;
            int ms = MM6Screen();
            if (in[i] && !prevIn_tmp[i] && ms != 0 && ms > 0) {
                Fire(BC_LCLICK, true); aHeld = true;
                static int said = 0; if (said++ < 5) Log("controller: A on MM6 screen %d - a click only (no Space)", ms);
                continue;
            }
            if (aHeld) { if (!in[i]) { aHeld = false; Fire(BC_LCLICK, false); } continue; }
        }
        if (i == PI_LB || i == PI_RB) {
            // (a press while the pages are switching is swallowed - it would be Tab / Enter in the game view)
            if (in[i] && !prevIn_tmp[i] && (Pad_PageScreen() || pgState || NowMs() - pageAt < 700)) {
                if (onPage) PageStep(i == PI_LB ? -1 : 1);
                pageHeld[i] = true; continue;
            }
            if (pageHeld[i]) { if (!in[i]) pageHeld[i] = false; continue; }   // its release stays ours too
            if (in[i] && !prevIn_tmp[i] && g_companion && Gfx_Screen() > 0) Log("controller: LB/RB on MM6 screen %d - not one of the pages it switches", Gfx_Screen());
        }
        int dir = i == PI_DUP ? 0 : i == PI_DDOWN ? 1 : i == PI_DLEFT ? 2 : i == PI_DRIGHT ? 3 : -1;
        // 4.77: on MM6's screens (game menu, save / load, houses ...) the left stick goes over the buttons like the D-pad
        if (inGm && (i == PI_LSUP || i == PI_LSDOWN || i == PI_LSLEFT || i == PI_LSRIGHT)) continue;   // (5.76: the cursor)
        // 5.77: the D-pad in the game menu moves only from button / setting to button, never freely; a press with no
        // buttons known yet does nothing (it never reaches the game as a key)
        if (inGm && dir >= 0) {
            extern volatile bool g_snapStrict;
            // (5.91: in the game menu itself its own way - along a panel, over to the other one, scrolling at the end)
            auto go = [&](int d) { if (!Gm_Dpad(d)) { g_snapStrict = true; Snap_Dir(d); g_snapStrict = false; } };
            if (in[i] && !prevIn_tmp[i]) { go(dir); snapHeld[i] = true; snapNext[i] = now + 350; }
            else if (snapHeld[i] && in[i] && now >= snapNext[i]) { go(dir); snapNext[i] = now + 150; }
            if (!in[i]) snapHeld[i] = false;
            continue;
        }
        // 6.50: the main menu's screens (not in the game): the left stick only steps from button to button (snapping) -
        // never let through as arrow keys, which moved MM6's cursor freely over the screen; with no buttons known yet
        // it does nothing
        if (!inGame && g_companion && (i == PI_LSUP || i == PI_LSDOWN || i == PI_LSLEFT || i == PI_LSRIGHT)) {
            int sdir = i == PI_LSUP ? 0 : i == PI_LSDOWN ? 1 : i == PI_LSLEFT ? 2 : 3;
            int s2 = Snap_Screen();
            if (in[i] && !prevIn_tmp[i]) { if (s2 >= 0) Snap_Dir(sdir); snapHeld[i] = true; snapNext[i] = now + 350; }
            else if (snapHeld[i] && in[i] && now >= snapNext[i]) { if (s2 >= 0) Snap_Dir(sdir); snapNext[i] = now + 150; }
            if (!in[i]) snapHeld[i] = false;
            continue;
        }
        if (dir < 0 && scr > 0) dir = i == PI_LSUP ? 0 : i == PI_LSDOWN ? 1 : i == PI_LSLEFT ? 2 : i == PI_LSRIGHT ? 3 : -1;
        if (dir >= 0) {
            if (in[i] && !prevIn_tmp[i] && scr > 0) { Snap_Dir(dir); snapHeld[i] = true; snapNext[i] = now + 350; continue; }
            if (snapHeld[i]) {
                if (!in[i]) snapHeld[i] = false;
                else if (now >= snapNext[i]) { Snap_Dir(dir); snapNext[i] = now + 150; }
                continue;
            }
        }
        if (in[i] != prevIn_tmp[i]) ButtonEdge(i, in[i], in);
        if (Menu_IsOpen()) return;   // a button opened the menu: stop sending to the game
    }

    // keyboard-style auto-repeat for held keys
    for (int vk = 1; vk < 256; vk++) if (vkHeld[vk]) {
        if (now - holdSince[vk] > 250 && now - lastRepeat[vk] >= 33) { lastRepeat[vk] = now; PostKey(vk, true, true); }
    }

    // 5.90: the sticks swapped in the game menu - the left stick scrolls (up / down) and steps settings (left / right),
    // the right stick moves the cursor (the blocks below are written for the right stick: the values are swapped here)
    if (inGm) { std::swap(lx, rx); std::swap(ly, ry); rx = ry = 0; }   // (5.92: the left stick does nothing there - LB / RB do its work)
    // 5.75: in the game menu (and its save / load / controls pages) the right stick up / down scrolls (the mouse wheel,
    // faster the further it is pushed); left / right still moves the cursor
    if (g_companion) {
        int ms = MM6Screen();
        if (inGm && (ms == 1 || ms == 2 || ms == 11 || ms == 12)) {   // (6.51: the game menu only - in the main menu's Load Game the right stick moves the cursor freely, up / down too)
            static DWORD wheelNext = 0;
            if (fabsf(ry) > 0.3f) {
                if ((int)(now - wheelNext) >= 0) {
                    Out_Wheel(ry > 0 ? WHEEL_DELTA : -WHEEL_DELTA);
                    wheelNext = now + (DWORD)(260 - 190 * std::min(1.0f, fabsf(ry)));
                }
            } else wheelNext = now;
            ry = 0;
        }
    }
    // 5.78: in the game menu the right stick left / right steps the setting under the cursor (a click on its left /
    // right arrow; held: repeats); the left stick alone moves the cursor (5.76)
    if (inGm) {
        static DWORD arrowNext = 0; static int arrowDir = 0;
        int d = rx > 0.5f ? 1 : rx < -0.5f ? -1 : 0;
        if (d == 0) arrowDir = 0;
        else if (d != arrowDir || (int)(now - arrowNext) >= 0) {
            Gm_ArrowClick(d);
            arrowNext = now + (d != arrowDir ? 380 : 160);
            arrowDir = d;
        }
        rx = lx; ry = ly;
    }
    // 8.22: in the game view the right stick looks around - it turns the party (left / right) and tilts the view (up /
    //  down) as the mouse look does, instead of moving the cursor. [Controls] PadLook=0 in MM6_DX9.ini: the cursor again.
    {
        static int padLook = -1; if (padLook < 0) padLook = GetPrivateProfileIntA("Controls", "PadLook", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
        bool stickLooks = false;
        int where = IsBadReadPtr((const void*)0x6107D4, 4) ? 0 : *(const int32_t*)0x6107D4;
        if (padLook && inGame && !inGm && gmScr == 0 && (where == 1 || where == 2) && !Menu_IsOpen() && (rx != 0 || ry != 0) && !IsBadWritePtr((void*)0x908CA4, 8)) {
            static float ax = 0, ay = 0;
            float mag = sqrtf(rx * rx + ry * ry); if (mag > 1) mag = 1; float curve = mag > 0 ? (mag * mag) / mag : 0;
            bool Look_Add(float, float, int); extern volatile DWORD g_mlStamp;
            // 9.88: a check that the hand-over really turns: the stick held well over for 500 ms and MM6's facing / look
            //  not moved at all -> for the rest of the game the stick turns from here, written straight into MM6's facing
            //  (as with GrayFace's patch, where it always worked) - not by the patch, not by Look_Add
            static bool stickDirect = false; static DWORD heldSince = 0; static int32_t dir0 = 0, look0 = 0;
            bool patchTurns = !stickDirect && PatchTurnsStick();
            if (patchTurns) {
                int32_t dn = *(volatile int32_t*)0x908CA4, ln = *(volatile int32_t*)0x908CA8;
                if (mag < 0.5f) heldSince = 0;
                else if (!heldSince || dn != dir0 || ln != look0) { heldSince = now; dir0 = dn; look0 = ln; }
                else if (now - heldSince > 500) {
                    stickDirect = true; patchTurns = false; MM6DX9_PadLookOn = 0;
                    Log("controller look: the stick was held for 500 ms and MM6's facing did not turn - the right stick now turns from here, straight into MM6's facing");
                }
            }
            if (stickDirect) goto stickDirectWrite;
            if (patchTurns) {                                           // (9.84: the patch turns by it, on MM6's thread)
                MM6DX9_PadLookYaw = -rx * curve * 900.0f; MM6DX9_PadLookPitch = ry * curve * 420.0f; MM6DX9_PadLookStamp = GetTickCount(); MM6DX9_PadLookOn = 1; stickLooks = true;
                g_mlStamp = GetTickCount(); rx = ry = 0; goto padLookDone;
            }
            if (Look_Add(-rx * curve * 900.0f * dt, ry * curve * 420.0f * dt, 460)) { g_mlStamp = GetTickCount(); rx = ry = 0; goto padLookDone; }   // (9.40: into MM6's facing on its own thread)
            stickDirectWrite:
            ax += rx * curve * 900.0f * dt; ay += ry * curve * 420.0f * dt;      // (full tilt: ~160 degrees / s turning)
            int ix = (int)ax, iy = (int)ay; ax -= ix; ay -= iy;
            volatile int32_t* d = (volatile int32_t*)0x908CA4; volatile int32_t* lk = (volatile int32_t*)0x908CA8;
            if (ix) *d = ((*d - ix) % 2048 + 2048) % 2048;
            if (iy) *lk = std::max(-460, std::min(460, (int)*lk + iy));   // (9.39: 81 degrees up / down, as the mouse)
            { extern volatile float g_mlYawF, g_mlPitchF; extern volatile DWORD g_mlStamp;   // (9.39: the fine view for the 3D world, as the mouse look's)
              g_mlYawF = (float)*d - ax; g_mlPitchF = std::max(-460.0f, std::min(460.0f, (float)*lk + ay)); g_mlStamp = GetTickCount(); }
            rx = ry = 0;
        }
        padLookDone:;
        if (!stickLooks) MM6DX9_PadLookOn = 0;
    }
    // right stick moves the mouse cursor; when it lets go, the cursor settles onto a nearby button
    static bool rsMoving = false; static DWORD rsStopped = 0;
    if (rx != 0 || ry != 0) rsMoving = true, rsStopped = 0;
    else if (rsMoving) {
        if (!rsStopped) rsStopped = now;
        else if (now - rsStopped > 90) {
            rsMoving = false;
            // not while the cursor is hidden (GrayFace's mouse look): moving it would turn the camera
            CURSORINFO ci = {sizeof ci};
            bool shown = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING);
            int s = g_companion && g_cfg.snapMagnet && shown && !inGm ? Snap_Screen() : -1;
            if (s >= 0) Snap_Magnet(s > 0 ? 22.0f : 12.0f);     // smaller pull in the game view
        }
    }
    if (rx != 0 || ry != 0) {
        float mag = sqrtf(rx * rx + ry * ry); if (mag > 1) mag = 1;
        float curve = mag * mag;                       // fine control near centre
        float speed = g_cfg.cursorSpeed * 60.0f;       // virtual pixels / second at full tilt
        float k = curve / (mag > 0 ? mag : 1) * speed * dt;
        if (g_companion) Out_MouseMove(rx * k, -ry * k); else Win_MoveCursorBy(rx * k, -ry * k);
    }
}
