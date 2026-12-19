// MM6 DX9 Patch - MM6 DX9's own stand-in for GrayFace's MM6patch.dll, written from scratch (none of GrayFace's code).
//
// MM6.exe (1.2, as GrayFace's installer left it) calls LoadLibraryA("MM6patch.dll") first thing in its entry point and
// carries on whether that works or not. With [General] OwnPatch = 1 in MM6_DX9.ini, launch.exe puts this DLL there
// instead of GrayFace's (kept as MM6patch.dll.grayface; OwnPatch = 0 puts it back).
//
// Phase 1 (8.87):
//   - loads every DLL in ExeMods\ (MMExtension - MM6 DX9's bridge script runs in it), right after MM6.exe loaded us:
//     MM6.exe's next instruction is sent through a stub that does it (outside DllMain's loader lock), then goes on
//   - MM6_DX9_patch.log: what was done
// The window, the full screen and the picture are MM6 DX9's and DxWrapper's (launch.exe sets DxWrapper's borderless
// full screen while this patch is used). The rest of the patch's features come in the next phases.
#include <windows.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdarg>
#include <algorithm>
#include <cctype>
#include <cmath>

#define PATCH_VERSION 987                                         // (9.30: told in the log and to ddraw.dll - an old copy shows up)
static const char* MARK = "MM6DX9-OWNPATCH 1";   // (9.00: music, archives, strafing)   // (launch.exe tells this DLL from GrayFace's by this text)

static std::string Dir() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0; else p[0] = 0;
    return p;
}
static void Log(const char* fmt, ...) {
    static bool first = true;
    FILE* f = fopen((Dir() + "MM6_DX9_patch.log").c_str(), first ? "wb" : "ab"); if (!f) return;
    if (first) { fprintf(f, "MM6 DX9 Patch (MM6 DX9's own MM6patch.dll) - %s - version %d.%02d\r\n", MARK, PATCH_VERSION / 100, PATCH_VERSION % 100); first = false; }
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputs("\r\n", f); fclose(f);
}

extern "C" __declspec(dllexport) int MM6DX9_OwnPatch() { return 1; }
static bool g_hybrid = false;   // (9.71: GrayFace's MM6patch.dll runs the game - LoadGrayFaceEngine)
extern "C" __declspec(dllexport) int MM6DX9_PatchVersion() { return PATCH_VERSION; }   // (8.92: ddraw.dll tells this patch from GrayFace's)

extern "C" void __cdecl MM6DX9_LoadMods() {
    static bool done = false; if (done) return; done = true;
    std::string d = Dir() + "ExeMods\\";
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((d + "*.dll").c_str(), &fd);
    int n = 0;
    if (h != INVALID_HANDLE_VALUE) {
        std::vector<std::string> names;
        do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.push_back(fd.cFileName); while (FindNextFileA(h, &fd));
        FindClose(h);
        for (auto& nm : names) {
            HMODULE m = LoadLibraryA((d + nm).c_str());
            if (m) n++;
            Log("ExeMods\\%s %s", nm.c_str(), m ? "loaded" : ("NOT loaded (error " + std::to_string(GetLastError()) + ")").c_str());
        }
    }
    Log("ExeMods: %d DLL(s) loaded", n);
}

// MM6.exe at 0x4B8DDF: push "MM6patch.dll"; call [LoadLibraryA]; then at 0x4B8DEA "push 0x4C0E24" (5 bytes). That push
// becomes a jump here: the mods are loaded, the push is done, and MM6.exe goes on at 0x4B8DEF.
extern "C" void MM6DX9_Stub();
asm(".globl _MM6DX9_Stub\n"
    "_MM6DX9_Stub:\n"
    "  pushal\n"
    "  call _MM6DX9_LoadMods\n"
    "  popal\n"
    "  pushl $0x4C0E24\n"
    "  pushl $0x4B8DEF\n"
    "  ret\n");

static bool HookAfterLoad() {
    static const unsigned char want[5] = {0x68, 0x24, 0x0E, 0x4C, 0x00};
    unsigned char* p = (unsigned char*)0x4B8DEA;
    if (IsBadReadPtr(p, 5) || memcmp(p, want, 5)) return false;
    DWORD old; if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    p[0] = 0xE9; *(int32_t*)(p + 1) = (int32_t)((uintptr_t)MM6DX9_Stub - ((uintptr_t)p + 5));
    VirtualProtect(p, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 5);
    return true;
}

// 8.94: a crash inside MM6.exe while this patch runs is written down precisely (MM6_DX9_patch.log): every register, the
//  stack, the code round the address, the memory the registers point at, and MM6's collision state (the object / model
//  facet being bounced off). The crash itself goes on as before (MM6 DX9's crash log, launch.exe's switch back).
static void Dump(FILE* f, const char* what, uintptr_t a, int n) {
    fprintf(f, "  %s %08X:", what, (unsigned)a);
    if (a < 0x10000 || IsBadReadPtr((void*)a, n)) { fputs(" (not readable)\r\n", f); return; }
    for (int i = 0; i < n; i++) fprintf(f, "%s%02X", i % 16 ? " " : "\r\n    ", ((unsigned char*)a)[i]);
    fputs("\r\n", f);
}
static LONG CALLBACK CrashVeh(EXCEPTION_POINTERS* e) {
    static volatile LONG once = 0;
    DWORD code = e->ExceptionRecord->ExceptionCode; uintptr_t eip = (uintptr_t)e->ExceptionRecord->ExceptionAddress;
    // (9.32: also a crash in code that belongs to no DLL - code a mod wrote into memory (MMExtension's hooks are put
    //  there) or a jump to a freed place: the v9.30 crash at 002903FE was one, with nothing to say whose it was)
    HMODULE owner = NULL;
    bool noModule = !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)eip, &owner);
    if (code != EXCEPTION_ACCESS_VIOLATION || (!noModule && (eip < 0x401000 || eip >= 0x4B9000)) || InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    FILE* f = fopen((Dir() + "MM6_DX9_patch.log").c_str(), "ab"); if (!f) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = e->ContextRecord;
    fprintf(f, "CRASH in MM6.exe at %08X - %s %08X\r\n", (unsigned)eip, e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading", (unsigned)e->ExceptionRecord->ExceptionInformation[1]);
    fprintf(f, "  EAX %08lX EBX %08lX ECX %08lX EDX %08lX ESI %08lX EDI %08lX EBP %08lX ESP %08lX\r\n", c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    Dump(f, "code before/at", eip - 48, 64);
    Dump(f, "stack", c->Esp, 256);
    Dump(f, "[ESI]", c->Esi, 64); Dump(f, "[EDI]", c->Edi, 64); Dump(f, "[EBP]", c->Ebp, 32);
    Dump(f, "collision 6A71A0", 0x6A71A0, 0x90);
    if (noModule) {                                   // (who called it: return addresses on the stack, with their DLL)
        MEMORY_BASIC_INFORMATION mb = {}; VirtualQuery((void*)eip, &mb, sizeof mb);
        fprintf(f, "  (in no DLL: memory block %08X, %u KB, state %lX, protection %lX)\r\n", (unsigned)(uintptr_t)mb.AllocationBase, (unsigned)(mb.RegionSize >> 10), mb.State, mb.Protect);
        uint32_t* sp = (uint32_t*)c->Esp; int shown = 0;
        for (int i = 0; i < 256 && shown < 16; i++) {
            if (IsBadReadPtr(sp + i, 4)) break;
            HMODULE m = NULL; uint32_t v = sp[i];
            if (v < 0x10000 || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(uintptr_t)v, &m)) continue;
            char nm[MAX_PATH] = ""; GetModuleFileNameA(m, nm, MAX_PATH); const char* b = strrchr(nm, '\\');
            uint8_t* rp = (uint8_t*)(uintptr_t)v; bool call = !IsBadReadPtr(rp - 6, 6) && (rp[-5] == 0xE8 || rp[-6] == 0xFF || rp[-2] == 0xFF || rp[-3] == 0xFF);
            if (!call) continue;
            fprintf(f, "  stack+%03X: return to %08X in %s+%X\r\n", i * 4, v, b ? b + 1 : nm, (unsigned)(v - (uint32_t)(uintptr_t)m)); shown++;
        }
    }   // (MM6's bounce state: object position, speed, what was hit at 6A7220)
    fclose(f);
    return EXCEPTION_CONTINUE_SEARCH;
}
// 8.95: MM6's map-script runner (0x43C7C0, "sub esp, 26Ch" - 6 bytes) gets a proper 5-byte call there before MMExtension
//  loads. Run with GrayFace's patch, MMExtension finds a call already in place at that spot; without one only the call's
//  first byte (E8) was written over MM6's own instruction - the call went into the middle of MM6's bounce code
//  (0x4634B1) and the game crashed a few seconds into every map (MM6_DX9_patch.log of v8.94). The call goes to a stub
//  that does MM6's own first instruction and goes on - the script runner works as in the original game.
extern "C" void MM6DX9_EvtStub();
asm(".globl _MM6DX9_EvtStub\n"
    "_MM6DX9_EvtStub:\n"
    "  addl $4, %esp\n"            // (the call's return address - MM6 goes on at 0x43C7C6 itself)
    "  subl $0x26C, %esp\n"        // (MM6's own first instruction)
    "  pushl $0x43C7C6\n"
    "  ret\n");
static bool HookEvtRunner() {
    static const unsigned char want[6] = {0x81, 0xEC, 0x6C, 0x02, 0x00, 0x00};
    unsigned char* p = (unsigned char*)0x43C7C0;
    if (IsBadReadPtr(p, 6) || memcmp(p, want, 6)) return false;
    DWORD old; if (!VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old)) return false;
    p[0] = 0xE8; *(int32_t*)(p + 1) = (int32_t)((uintptr_t)MM6DX9_EvtStub - ((uintptr_t)p + 5)); p[5] = 0x90;
    VirtualProtect(p, 6, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 6);
    return true;
}
// 8.96: double speed (GrayFace's F2) - MM6 times its world with QueryPerformanceCounter and GetTickCount (its imports at
//  0x4B906C / 0x4B9080): while double speed is on, the time MM6 sees passes twice as fast from the moment it was
//  switched on (no jump either way). ddraw.dll switches it with MM6DX9_Speed(2 / 1).
static int Ini(const char* key, int def); static bool Patch(uintptr_t at, const void* bytes, size_t n);
typedef BOOL (WINAPI* QPC_t)(LARGE_INTEGER*); typedef DWORD (WINAPI* GTC_t)();
static QPC_t realQPC = nullptr; static GTC_t realGTC = nullptr;
static CRITICAL_SECTION spCs; static int spMul = 1;
static LONGLONG qBaseR = 0, qBaseV = 0;
// 9.38: smooth motion. MM6 times its whole world - its frames, turning, walking, monsters - with GetTickCount, which
//  Windows only moves on every 15.6 ms. MM6 waits for its next tick (1/128 s) of that clock between frames, so its
//  frames could only start on those 15.6 ms steps, and how far the party turned or walked in a frame jumped between
//  one and two or three steps' worth: the judder in turning and moving at any frame rate. MM6's GetTickCount is now
//  answered from the precise performance counter (to the microsecond, the same moment as Windows' own count at start),
//  double speed included.
static double gtQf = 0, gtQ0 = 0, gtR0 = 0, gtRB = 0, gtVB = 0; static bool gtSpeedSet = false;
static double RealMs() { LARGE_INTEGER n; realQPC(&n); return gtR0 + (n.QuadPart * 1000.0 / gtQf - gtQ0); }
static double VirtMs() {
    EnterCriticalSection(&spCs);
    double r = RealMs(), v = gtSpeedSet ? gtVB + (r - gtRB) * spMul : r;
    LeaveCriticalSection(&spCs); return v;
}
static BOOL WINAPI Hk_QPC(LARGE_INTEGER* p) {
    BOOL r = realQPC(p); if (!r || !p || spMul == 1) { if (r && p && spMul == 1 && qBaseR) { EnterCriticalSection(&spCs); p->QuadPart = qBaseV + (p->QuadPart - qBaseR); LeaveCriticalSection(&spCs); } return r; }
    EnterCriticalSection(&spCs); p->QuadPart = qBaseV + (p->QuadPart - qBaseR) * spMul; LeaveCriticalSection(&spCs); return r;
}
static DWORD WINAPI Hk_GTC() { return (DWORD)(int64_t)VirtMs(); }
static void TurnSpeedApply();
extern "C" __declspec(dllexport) void MM6DX9_Speed(int mul) {
    if (mul < 1) mul = 1; if (mul > 4) mul = 4;
    EnterCriticalSection(&spCs);
    if (!realQPC) { spMul = mul; LeaveCriticalSection(&spCs); TurnSpeedApply(); return; }   // (9.70: GrayFaceTiming - the frame's time multiplied at 0x420EFF)
    LARGE_INTEGER now; realQPC(&now);
    // (the time MM6 sees now stays where it is; from here on it runs at the new rate)
    LONGLONG vq = qBaseR ? qBaseV + (now.QuadPart - qBaseR) * spMul : now.QuadPart;
    qBaseR = now.QuadPart; qBaseV = vq;
    double r = RealMs(), v = gtSpeedSet ? gtVB + (r - gtRB) * spMul : r;
    gtRB = r; gtVB = v; gtSpeedSet = true; spMul = mul;
    LeaveCriticalSection(&spCs);
    TurnSpeedApply();
}
extern "C" __declspec(dllexport) int MM6DX9_GetSpeed() { return spMul; }
// 9.38: MM6's frame timer (0x420EC0, for its world clock 0x4D5180 and its second clock 0x4D51A8) written anew: the same
//  whole ticks (1/128 s) as MM6's for everything that counts them, but the frame's time as a fraction (MM6's 16.16 at
//  +0x20, which the party's turning and the monsters' and missiles' moving go by) from the precise clock: each frame
//  turns and moves by exactly the time it took, not by whole ticks (a frame of 2.4 ticks was 2, the next 3).
struct MTimer { int32_t f0, paused, tbPaused, last, f10, f14, f18, dt, dtFix, total; };
static inline uint32_t TickOf(double ms) { uint32_t g = (uint32_t)(int64_t)ms; return (uint32_t)(((uint64_t)(uint32_t)(g << 7) * 0x10624DD3ull) >> 38); }
extern "C" __attribute__((thiscall)) void MM6DX9_TimerUpdate(MTimer* t) {
    static double prev[2]; static int32_t wrote[2]; static bool have[2];
    int k = t == (MTimer*)0x4D5180 ? 0 : t == (MTimer*)0x4D51A8 ? 1 : -1;
    int32_t lastBefore = t->last;
    double ms; uint32_t tt;
    for (;;) {                                          // (as MM6: wait for at least one whole tick)
        ms = VirtMs(); tt = TickOf(ms);
        if (t->last >= 0 && tt < (uint32_t)t->last) t->last = 0;
        t->dt = (int32_t)(tt - (uint32_t)t->last);
        if (t->dt > 0) break;
        YieldProcessor();
    }
    int32_t dt = t->dt; t->last = (int32_t)tt;
    // 9.66: TurnBasedSpeed / TurnBasedPartySpeed - now GrayFace's own logic (MM6Patch Hooks.pas DoubleSpeedHook, GPL,
    //  ported; MM6.ini, 1 by default). In turn-based combat (0x908E30) MM6's clocks run faster:
    //  - TurnBasedSpeed times while the monsters take their turn (phase 0x4C7DF4 below 2);
    //  - TurnBasedPartySpeed times in the party's phase (2) while its arrows and spells are still flying (0x4C7E08) or
    //    while no character is ready to act (0x4D50E8 = 0) - the waiting between the party's actions;
    //  - not while a character chooses what to do, and not in the walking phase.
    //  9.43's version had the phases wrong (it sped up phases 1-2 and the walking phase). Better than his: he only
    //  looked at either setting when TurnBasedSpeed was above 1, so TurnBasedPartySpeed alone did nothing - here each
    //  works on its own; up to 10x.
    int tbMul = 1;
    if (k >= 0 && *(volatile uint8_t*)0x908E30) {
        static int tbs = -1, tbp = 1; static DWORD tbAt = 0; if (tbs < 0 || GetTickCount() - tbAt > 2000) { tbAt = GetTickCount();   // (re-read: the in-game menu changes it)
            tbs = std::max(1, std::min(10, Ini("TurnBasedSpeed", 1))); tbp = std::max(1, std::min(10, Ini("TurnBasedPartySpeed", 1))); }
        int ph = *(volatile int32_t*)0x4C7DF4;
        if (ph < 2) tbMul = tbs;
        else if (ph == 2 && (*(volatile int32_t*)0x4C7E08 != 0 || *(volatile int32_t*)0x4D50E8 == 0)) tbMul = tbp;
    }
    if (tbMul > 1) { dt *= tbMul; t->dt = dt; }
    if (!t->paused && !t->tbPaused) t->total += dt;
    int32_t fix = (int32_t)(((int64_t)dt << 16) / 128);
    if (k >= 0) {
        double exact = ms * 0.128;                         // (ticks)
        if (have[k] && lastBefore == wrote[k]) {
            double ed = exact - prev[k];
            ed *= tbMul;
            if (ed > dt - 1.5 * tbMul && ed < dt + 1.5 * tbMul && ed > 0) fix = (int32_t)(ed * 512.0 + 0.5);
        }
        prev[k] = exact; wrote[k] = (int32_t)tt; have[k] = true;
    }
    t->dtFix = fix;
}
static bool HookFrameTimer() {
    if (!Ini("SmoothMotion", 1)) return false;
    const uint8_t want[7] = {0x53, 0x8B, 0x1D, 0x80, 0x90, 0x4B, 0x00};
    if (IsBadReadPtr((void*)0x420EC0, 7) || memcmp((void*)0x420EC0, want, 7)) return false;
    uint8_t b[5] = {0xE9}; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)MM6DX9_TimerUpdate - (0x420EC0 + 5));
    return Patch(0x420EC0, b, 5);
}
// 9.38: GrayFace's TurnSpeedNormal / TurnSpeedDouble (MM6.ini, percent; 100 and 120 by default): how fast the keys and
//  the controller turn the view (smooth turning). MM6's own factor for it is the float at 0x6296D0 (1.0, set at
//  0x44E004); in double speed MM6's clock runs twice as fast, so the factor there is TurnSpeedDouble / 2.
static void TurnSpeedApply() {
    if (IsBadReadPtr((void*)0x44E004, 10) || *(uint16_t*)0x44E004 != 0x05C7 || *(uint32_t*)0x44E006 != 0x006296D0) return;
    float f = spMul >= 2 ? Ini("TurnSpeedDouble", 120) / 100.0f / spMul : Ini("TurnSpeedNormal", 100) / 100.0f;
    if (f < 0.1f) f = 0.1f; if (f > 5) f = 5;
    Patch(0x44E00A, &f, 4);                                  // (what MM6 sets it to)
    Patch(0x6296D0, &f, 4);                                  // (and now)
}
static bool HookTimers() {
    void** q = (void**)0x4B906C; void** g = (void**)0x4B9080;
    if (IsBadReadPtr(q, 4) || IsBadReadPtr(g, 4) || !*q || !*g) return false;   // (whatever is there - Windows' compatibility layer may stand in between)
    realQPC = (QPC_t)*q; realGTC = (GTC_t)*g;
    LARGE_INTEGER f, n; QueryPerformanceFrequency(&f); realQPC(&n); gtQf = (double)f.QuadPart / 1000.0 * 1000.0; gtQ0 = n.QuadPart * 1000.0 / gtQf; gtR0 = (double)realGTC();
    DWORD old;
    if (!VirtualProtect(q, 4, PAGE_READWRITE, &old)) return false; *q = (void*)Hk_QPC; VirtualProtect(q, 4, old, &old);
    if (!VirtualProtect(g, 4, PAGE_READWRITE, &old)) return false; *g = (void*)Hk_GTC; VirtualProtect(g, 4, old, &old);
    return true;
}

// ---- 9.00: settings of GrayFace's that this patch honours, from MM6.ini [Settings] (the same names)
static int Ini(const char* key, int def) { return GetPrivateProfileIntA("Settings", key, def, (Dir() + "MM6.ini").c_str()); }
static bool Patch(uintptr_t at, const void* bytes, size_t n) {
    DWORD old; if (!VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)at, bytes, n); VirtualProtect((void*)at, n, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)at, n); return true;
}
static bool SetIat(uintptr_t slot, void* fn, void** orig) {
    if (IsBadReadPtr((void*)slot, 4)) return false;
    if (orig) *orig = *(void**)slot;
    return Patch(slot, &fn, 4);
}

// ---- 9.00: music from files (MM6 plays CD audio tracks; nobody has the CD in a drive now). MM6's CD calls (MSS's
//  AIL_redbook_*) are answered here: track N is Music\N.mp3 / Music\N.wav, or Sounds\N.mp3 (GOG's copy), played as
//  an MSS stream on MM6's own sound driver. MM6's music volume is kept (LoudMusic = 1: twice as loud as MM6 sets it,
//  like the CD slider at full); MusicLoopsCount (0 = for ever). PlayMP3 = 0 in MM6.ini: the CD as before.
typedef void* (WINAPI* OpenStream_t)(void*, const char*, int);
typedef void (WINAPI* HStream_t)(void*);
typedef void (WINAPI* HStreamI_t)(void*, int);
static OpenStream_t sOpen; static HStream_t sStart, sClose; static HStreamI_t sVol, sLoops, sPause, sAuto;
static void* music = nullptr; static int musicVol = 127, musicTrack = 0;
static const uintptr_t FAKE_CD = 0x6D6D3600;
static std::string TrackFile(int t) {
    for (const char* f : {"Music\\%d.mp3", "Music\\%d.wav", "Sounds\\%d.mp3", "Music\\%02d.mp3"}) {
        char b[64]; snprintf(b, sizeof b, f, t); std::string p = Dir() + b;
        if (GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    }
    return "";
}
static void MusicStop() { if (music && sClose) sClose(music); music = nullptr; }
static int WINAPI Rb_Tracks(void*) { return 20; }
static int WINAPI Rb_TrackInfo(void*, int t, int* s, int* e) { if (s) *s = t * 100000; if (e) *e = t * 100000 + 99999; return 1; }
static int WINAPI Rb_Play(void*, int s, int) {
    int t = s / 100000; MusicStop(); musicTrack = t;
    std::string f = TrackFile(t); void* dig = *(void**)0x9CF5A4;
    if (f.empty() || !dig || !sOpen) { Log("music: track %d - %s", t, f.empty() ? "no file (Music\\N.mp3 / .wav, Sounds\\N.mp3)" : "no sound driver"); return 0; }
    music = sOpen(dig, f.c_str(), 0);
    if (!music) { Log("music: %s could not be opened", f.c_str()); return 0; }
    if (sLoops) sLoops(music, Ini("MusicLoopsCount", 1));
    if (sVol) sVol(music, musicVol);
    if (sAuto) sAuto(music, 1);
    sStart(music);
    static int logged = 0; if (logged++ < 30) Log("music: track %d from %s", t, f.c_str());
    return 1;
}
static int WINAPI Rb_Stop(void*) { MusicStop(); return 1; }
static int WINAPI Rb_Pause(void*) { if (music && sPause) sPause(music, 1); return 1; }
static int WINAPI Rb_Resume(void*) { if (music && sPause) sPause(music, 0); return 1; }
static int WINAPI Rb_Volume(void*, int v) {
    if (Ini("LoudMusic", 0)) v *= 2;
    musicVol = v < 0 ? 0 : v > 127 ? 127 : v; if (music && sVol) sVol(music, musicVol); return musicVol;
}
static void WINAPI Rb_Close(void*) { MusicStop(); }
static bool HookMusic() {
    if (!Ini("PlayMP3", 1)) return false;
    bool any = false; for (int t = 2; t <= 20 && !any; t++) any = !TrackFile(t).empty();
    if (!any) { Log("music: no Music\\N.mp3 or Sounds\\N.mp3 files - the CD as before"); return false; }
    HMODULE m = GetModuleHandleA("mss32.dll"); if (!m) return false;
    sOpen = (OpenStream_t)GetProcAddress(m, "_AIL_open_stream@12"); sStart = (HStream_t)GetProcAddress(m, "_AIL_start_stream@4");
    sClose = (HStream_t)GetProcAddress(m, "_AIL_close_stream@4"); sVol = (HStreamI_t)GetProcAddress(m, "_AIL_set_stream_volume@8");
    sLoops = (HStreamI_t)GetProcAddress(m, "_AIL_set_stream_loop_count@8"); sPause = (HStreamI_t)GetProcAddress(m, "_AIL_pause_stream@8");
    sAuto = (HStreamI_t)GetProcAddress(m, "_AIL_auto_service_stream@8");
    if (!sOpen || !sStart || !sClose) { Log("music: this mss32.dll has no streams - the CD as before"); return false; }
    // MM6's CD opening (0x4B8FA0, called at 0x48FCF8, result kept in its sound manager +8): a CD handle of our own
    static const uint8_t ret[6] = {0xB8, (uint8_t)FAKE_CD, (uint8_t)(FAKE_CD >> 8), (uint8_t)(FAKE_CD >> 16), (uint8_t)(FAKE_CD >> 24), 0xC3};
    const uint8_t want[3] = {0x56, 0x57, 0xE8};
    if (IsBadReadPtr((void*)0x4B8FA0, 3) || memcmp((void*)0x4B8FA0, want, 3)) { Log("music: MM6's CD opening not as expected at 0x4B8FA0"); return false; }
    Patch(0x4B8FA0, ret, sizeof ret);
    SetIat(0x4B9258, (void*)Rb_Tracks, nullptr); SetIat(0x4B9288, (void*)Rb_TrackInfo, nullptr); SetIat(0x4B928C, (void*)Rb_Play, nullptr);
    SetIat(0x4B92A0, (void*)Rb_Stop, nullptr); SetIat(0x4B923C, (void*)Rb_Pause, nullptr); SetIat(0x4B925C, (void*)Rb_Resume, nullptr);
    SetIat(0x4B9284, (void*)Rb_Volume, nullptr); SetIat(0x4B9238, (void*)Rb_Close, nullptr);
    return true;
}

// ---- 9.00: extra archives (mods and map fixes): Data\*.icons.lod are looked in before icons.lod, Data\*.games.lod
//  before games.lod and so on (bitmaps, sprites, spriteLO), the later name first. MM6 finds every file of an archive
//  through one routine (0x44CBC0: the archive, a name - an open file at the data, or 0) and checks for one through
//  another (0x44CCA0); both look in the extra archives first. The files are opened with MM6's own C library (fopen
//  0x4AE445, fseek 0x4AE5B0), so MM6 reads them like its own.
typedef void* (__cdecl* Fopen_t)(const char*, const char*);
typedef int (__cdecl* Fseek_t)(void*, long, int);
struct Extra { std::string file; void* fp = nullptr; std::vector<std::pair<std::string, uint32_t>> dir; };
struct Kind { std::string kind; bool scanned = false; std::vector<Extra> x; };
static std::vector<Kind> kinds;
static std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static Kind* KindOf(void* lod) {
    const char* path = (const char*)lod + 4;
    if (IsBadReadPtr(path, 8)) return nullptr;
    std::string p = Lower(std::string(path, strnlen(path, 255)));
    size_t sl = p.find_last_of("\\/"); std::string base = sl == std::string::npos ? p : p.substr(sl + 1);
    if (base.size() < 5 || base.compare(base.size() - 4, 4, ".lod")) return nullptr;
    std::string k = base.substr(0, base.size() - 4);
    if (k != "icons" && k != "bitmaps" && k != "sprites" && k != "spritelo" && k != "games") return nullptr;   // (not the saves)
    for (auto& e : kinds) if (e.kind == k) return &e;
    kinds.push_back(Kind{k}); return &kinds.back();
}
static void Scan(Kind& K) {
    K.scanned = true;
    std::string d = Dir() + "Data\\";
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((d + "*." + K.kind + ".lod").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::string> names;
    do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.push_back(fd.cFileName); while (FindNextFileA(h, &fd));
    FindClose(h);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return Lower(a) > Lower(b); });   // (the later name first)
    for (auto& nm : names) {
        Extra x; x.file = d + nm;
        HANDLE f = CreateFileA(x.file.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        uint8_t hd[0x120]; DWORD got = 0;
        bool ok = ReadFile(f, hd, sizeof hd, &got, NULL) && got == sizeof hd && !memcmp(hd, "LOD", 3);
        uint32_t base = ok ? *(uint32_t*)(hd + 0x110) : 0, cnt = ok ? *(uint32_t*)(hd + 0x11C) : 0;
        if (ok && cnt && cnt < 100000) {
            std::vector<uint8_t> e((size_t)cnt * 32);
            SetFilePointer(f, base, NULL, FILE_BEGIN);
            if (ReadFile(f, e.data(), (DWORD)e.size(), &got, NULL) && got == e.size())
                for (uint32_t i = 0; i < cnt; i++) { const char* n = (const char*)&e[i * 32]; x.dir.push_back({Lower(std::string(n, strnlen(n, 16))), base + *(uint32_t*)&e[i * 32 + 16]}); }
        }
        CloseHandle(f);
        if (x.dir.empty()) { Log("archives: %s - not an archive MM6 can read, left out", nm.c_str()); continue; }
        x.fp = ((Fopen_t)0x4AE445)(x.file.c_str(), "rb");
        if (!x.fp) { Log("archives: %s could not be opened", nm.c_str()); continue; }
        Log("archives: Data\\%s - %d files, looked in before %s.lod", nm.c_str(), (int)x.dir.size(), K.kind.c_str());
        K.x.push_back(std::move(x));
    }
}
static const Extra* Lookup(void* lod, const char* name, uint32_t* off) {
    if (!name || IsBadReadPtr(name, 1)) return nullptr;
    Kind* K = KindOf(lod); if (!K) return nullptr;
    if (!K->scanned) Scan(*K);
    if (K->x.empty()) return nullptr;
    std::string n = Lower(std::string(name, strnlen(name, 64)));
    for (auto& x : K->x) for (auto& e : x.dir) if (e.first == n) { *off = e.second; return &x; }
    return nullptr;
}
extern "C" void* __cdecl MM6DX9_FindExtra(void* lod, const char* name) {
    uint32_t off = 0; const Extra* x = Lookup(lod, name, &off);
    if (!x) return nullptr;
    ((Fseek_t)0x4AE5B0)(x->fp, (long)off, 0);
    return x->fp;
}
extern "C" int __cdecl MM6DX9_HasExtra(void* lod, const char* name) { uint32_t off; return Lookup(lod, name, &off) ? 1 : 0; }
extern "C" void MM6DX9_FindStub(); extern "C" void MM6DX9_HasStub();
asm(".globl _MM6DX9_FindStub\n"
    "_MM6DX9_FindStub:\n"            // thiscall (name, how) - ret 8
    "  pushl %ecx\n"
    "  pushl 8(%esp)\n"               // name
    "  pushl %ecx\n"
    "  call _MM6DX9_FindExtra\n"
    "  addl $8,%esp\n"
    "  popl %ecx\n"
    "  testl %eax,%eax\n"
    "  jz 1f\n"
    "  ret $8\n"
    "1:\n"
    "  pushl %ebx\n  pushl %ebp\n  pushl %esi\n  movl %ecx,%esi\n  pushl %edi\n"   // (MM6's own first 6 bytes)
    "  pushl $0x44CBC6\n  ret\n"
    ".globl _MM6DX9_HasStub\n"
    "_MM6DX9_HasStub:\n"             // thiscall (name) - ret 4
    "  pushl %ecx\n"
    "  pushl 8(%esp)\n"
    "  pushl %ecx\n"
    "  call _MM6DX9_HasExtra\n"
    "  addl $8,%esp\n"
    "  popl %ecx\n"
    "  testl %eax,%eax\n"
    "  jz 2f\n"
    "  ret $4\n"
    "2:\n"
    "  pushl %ebx\n  pushl %ebp\n  pushl %esi\n  movl %ecx,%esi\n  xorl %ebx,%ebx\n"   // (7 bytes)
    "  pushl $0x44CCA7\n  ret\n");
static bool JmpAt(uintptr_t at, void* to, size_t len) {
    if (len < 5 || len > 8) return false; uint8_t b[8]; b[0] = 0xE9; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)to - (at + 5)); for (size_t i = 5; i < len; i++) b[i] = 0x90;
    return Patch(at, b, len);
}
static bool HookArchives() {
    const uint8_t f[6] = {0x53, 0x55, 0x56, 0x8B, 0xF1, 0x57}, h[7] = {0x53, 0x55, 0x56, 0x8B, 0xF1, 0x33, 0xDB};
    if (IsBadReadPtr((void*)0x44CBC0, 8) || memcmp((void*)0x44CBC0, f, 6) || memcmp((void*)0x44CCA0, h, 7)) return false;
    return JmpAt(0x44CBC0, (void*)MM6DX9_FindStub, 6) && JmpAt(0x44CCA0, (void*)MM6DX9_HasStub, 7);
}

// ---- 9.31: key bindings - MM6.ini [Controls] KeyC=P ("the command on key C is on key P now", the lines MM6 DX9's
//  settings page writes). GrayFace's patch did this; with MM6 DX9's own patch nothing did, so moved movement keys (and
//  the controller's buttons, which press the moved keys) did nothing. MM6 asks for its held keys through
//  GetAsyncKeyState (import 0x4B916C) and gets the rest as window messages (DispatchMessageA, import 0x4B918C): both
//  are answered here in MM6's own keys. A key not moved keeps its command; a command's old key keeps working unless
//  another command was put on it. Typed text (WM_CHAR) is left as it is.
typedef SHORT (WINAPI* GAKS_t)(int); typedef LRESULT (WINAPI* DispM_t)(const MSG*);
static GAKS_t realGAKS = nullptr; static DispM_t realDisp = nullptr;
static uint8_t cmdOf[256]; static uint8_t physList[256][4]; static uint8_t physN[256]; static bool keysMoved = false;
static SHORT WINAPI Hk_GAKS(int vk) {
    int v = vk & 0xFF;
    if (!keysMoved || v <= 6 || vk != v) return realGAKS(vk);
    SHORT r = 0; for (int i = 0; i < physN[v]; i++) r |= realGAKS(physList[v][i]);
    return r;
}
static int exitRmb = -1, keepMsg = -1, freeTab = -1; static bool rmbAsEsc = false;
static int RdI(uintptr_t a) { return IsBadReadPtr((void*)a, 4) ? -1 : *(volatile int32_t*)a; }
static LRESULT WINAPI Hk_Disp(const MSG* m) {
    if (m) {
        int scr = RdI(0x4BCDD8);
        // 9.49 ExitDialogsWithRightButton (0 by default, his read-me): the right button acts as Esc in houses, NPC talks,
        //  map entrances and messages (screens 13, 4, 18, 19, 22). Not on a house's item pages (buy / sell / identify /
        //  repair - house screens 2..6), where the right button shows an item.
        if (exitRmb && (m->message == WM_RBUTTONDOWN || m->message == WM_RBUTTONUP)) {
            int hs = RdI(0x9DDD8C);
            bool dlg = scr == 4 || scr == 18 || scr == 19 || scr == 22 || (scr == 13 && !(hs >= 2 && hs <= 6));
            if (m->message == WM_RBUTTONDOWN && dlg) { rmbAsEsc = true; MSG c = *m; c.message = WM_KEYDOWN; c.wParam = VK_ESCAPE; c.lParam = 0x00010001; return realDisp(&c); }
            if (m->message == WM_RBUTTONUP && rmbAsEsc) { rmbAsEsc = false; MSG c = *m; c.message = WM_KEYUP; c.wParam = VK_ESCAPE; c.lParam = 0xC0010001; return realDisp(&c); }
        }
        // 9.49 DontSkipSimpleMessage (1 by default): a simple message (screen 19 - an obelisk's words and the like) is not
        //  closed by just any key: Esc, Enter, Space and the mouse still close it.
        // 9.49 FreeTabInInventory (1 by default): Tab on the character screen (7) goes to the next character, the
        //  unconscious and dead too (MM6 skips them there - their items and stats could not be looked at)
        if (freeTab && scr == 7 && m->message == WM_KEYDOWN && m->wParam == VK_TAB && !(GetKeyState(VK_SHIFT) & 0x8000)) {
            int cur = RdI(0x4D50E8); if (cur >= 1 && cur <= 4) { *(volatile int32_t*)0x4D50E8 = cur % 4 + 1; *(volatile int32_t*)0x52D29C = 1; return 0; }
        }
        if (keepMsg && scr == 19 && m->message == WM_KEYDOWN && m->wParam != VK_ESCAPE && m->wParam != VK_RETURN && m->wParam != VK_SPACE) return 0;
    }
    if (keysMoved && m && (m->message == WM_KEYDOWN || m->message == WM_KEYUP || m->message == WM_SYSKEYDOWN || m->message == WM_SYSKEYUP) && m->wParam < 256 && cmdOf[m->wParam] != m->wParam) {
        MSG c = *m; c.wParam = cmdOf[m->wParam]; return realDisp(&c);
    }
    return realDisp(m);
}
static int HookKeys() {
    for (int i = 0; i < 256; i++) cmdOf[i] = (uint8_t)i;
    std::string ini = Dir() + "MM6.ini"; int n = 0;
    for (int c = 7; c < 256; c++) {
        char k[16]; snprintf(k, sizeof k, "Key%d", c);
        int p = GetPrivateProfileIntA("Controls", k, c, ini.c_str());
        if (p > 6 && p < 256 && p != c) { cmdOf[p] = (uint8_t)c; n++; }
    }
    for (int i = 0; i < 256; i++) physN[i] = 0;
    for (int p = 1; p < 256; p++) { int c = cmdOf[p]; if (physN[c] < 4) physList[c][physN[c]++] = (uint8_t)p; }
    exitRmb = Ini("ExitDialogsWithRightButton", 0); keepMsg = Ini("DontSkipSimpleMessage", 1); freeTab = Ini("FreeTabInInventory", 1);
    if (g_hybrid) exitRmb = keepMsg = freeTab = 0;   // (9.72: GrayFace's engine does these itself)
    if (IsBadReadPtr((void*)0x4B916C, 4) || IsBadReadPtr((void*)0x4B918C, 4)) return -1;
    if (!SetIat(0x4B918C, (void*)Hk_Disp, (void**)&realDisp)) return -1;   // (9.49: always - the right button and messages too)
    if (!n) return 0;
    if (!SetIat(0x4B916C, (void*)Hk_GAKS, (void**)&realGAKS)) return -1;
    keysMoved = true; return n;
}

// ---- 9.31: more memory for MM6 - MM6 keeps its maps, pictures and sounds in one block it takes at its start (0x4574D5:
//  push 0x6590 = 26,000 KB, ~25 MB, for its allocator at 0x421240); when that is full it stops with "out of memory".
//  MM6.ini MemoryPoolMB (default 256; 25 = MM6's own) - the largest that Windows can give in one piece is taken.
static int MorePoolMemory() {
    int mb = Ini("MemoryPoolMB", 256); if (mb < 26) return 0; if (mb > 1024) mb = 1024;
    const uint8_t want[5] = {0x68, 0x90, 0x65, 0x00, 0x00};
    if (IsBadReadPtr((void*)0x4574D5, 5) || memcmp((void*)0x4574D5, want, 5) || *(uint8_t*)0x4574DA != 0xE8) return -1;
    for (; mb >= 32; mb = mb * 3 / 4) {
        void* t = VirtualAlloc(NULL, (SIZE_T)mb << 20, MEM_RESERVE, PAGE_NOACCESS);   // (one piece of that size free?)
        if (t) { VirtualFree(t, 0, MEM_RELEASE); break; }
    }
    if (mb < 32) return -1;
    uint8_t b[5] = {0x68}; *(uint32_t*)(b + 1) = (uint32_t)mb * 1024;   // (KB)
    return Patch(0x4574D5, b, 5) ? mb : -1;
}

// ---- 9.32: smooth turning - MM6's "turn delta" (registry TurnDelta, read at 0x457BB3 through the table at 0x457C3C:
//  0 = by the computer's speed - 64 on any computer today, i.e. 1/32 of a turn per step - 1 = 128, 2 = 64, 3 = smooth)
//  made the keys and the controller turn the view in jumps of 11 degrees, and MM6 rounds the view to those steps again
//  when its options close (0x44F2FC) - mouse look too. GrayFace's patch had it smooth; now this one does.
//  MM6.ini [Settings] SmoothTurn = 0: MM6's own choice.

// 9.70: MM6's timing exactly as under GrayFace's patch (MM6.ini GrayFaceTiming, 1 by default). His patch leaves MM6's
//  clock (GetTickCount) and its frame timer (0x420EC0) as they are and only multiplies the frame's time at 0x420EFF
//  (his DoubleSpeedHook, ported - GPL-2.0-or-later, Sergey Rozhenko): double speed, and the turn-based speeds. MM6 DX9
//  had replaced MM6's clock (9.38: microsecond time, every frame its exact time) and its frame timer - a different
//  rhythm of frames and steps from the one his patch has, the one that feels right. With GrayFaceTiming = 1 none of
//  that is installed; GrayFaceTiming = 0: MM6 DX9's 9.38 clock and frame timer as before.
extern "C" int __cdecl MM6DX9_SpeedMul() {
    static int tbs = 1, tbp = 1; static DWORD at = 0;
    if (!at || GetTickCount() - at > 2000) { at = GetTickCount(); if (!at) at = 1; tbs = std::max(1, std::min(10, Ini("TurnBasedSpeed", 1))); tbp = std::max(1, std::min(10, Ini("TurnBasedPartySpeed", 1))); }
    if (*(volatile uint8_t*)0x908E30 == 1 || *(volatile int32_t*)0x908E30 == 1) {          // (turn-based)
        int ph = *(volatile int32_t*)0x4C7DF4;
        if (ph < 2 && tbs > 1) return tbs;                                                    // (the monsters' turn)
        if (ph == 2 && tbp > 1 && (*(volatile int32_t*)0x4C7E08 != 0 || *(volatile int32_t*)0x4D50E8 == 0)) return tbp;
        if (ph < 2 || (ph == 2 && (*(volatile int32_t*)0x4C7E08 != 0 || *(volatile int32_t*)0x4D50E8 == 0))) return 1;
    }
    return spMul >= 2 ? spMul : 1;                                                            // (double speed, F2)
}
extern "C" void GF_SpeedHook();
asm(".globl _GF_SpeedHook\n_GF_SpeedHook:\n"
    "  pushl %ecx\n  pushl %edx\n  call _MM6DX9_SpeedMul\n  popl %edx\n  popl %ecx\n"
    "  imull 0x1c(%esi),%eax\n  movl %eax,0x1c(%esi)\n  movl $0x10624DD3,%eax\n  ret\n");
static bool HookSpeedLikeGrayFace() {
    const uint8_t want[5] = {0xB8, 0xD3, 0x4D, 0x62, 0x10};
    if (IsBadReadPtr((void*)0x420EFF, 5) || memcmp((void*)0x420EFF, want, 5)) return false;
    uint8_t c[5] = {0xE8}; *(int32_t*)(c + 1) = (int32_t)((uintptr_t)GF_SpeedHook - (0x420EFF + 5));
    return Patch(0x420EFF, c, 5);
}
static bool FixSmoothTurn() {
    if (!Ini("SmoothTurn", 1)) return false;
    const uint32_t want[4] = {0x457BC4, 0x457BED, 0x457C07, 0x457C21};
    if (IsBadReadPtr((void*)0x457C3C, 16) || memcmp((void*)0x457C3C, want, 16) || *(uint8_t*)0x457C21 != 0xC7) return false;
    const uint32_t smooth[4] = {0x457C21, 0x457C21, 0x457C21, 0x457C21};
    return Patch(0x457C3C, smooth, 16);
}

// ---- 9.32: memory, the hacky way - three things that keep a long session from wearing MM6's memory into pieces:
//  - the low-fragmentation heap (Windows' allocator for many small, short-lived blocks) on every heap of the process and on
//    each heap MM6 makes later (its HeapCreate import 0x4B9114): fewer "holes" after hours of loading maps and pictures
//  - a floor under the working set (MM6's memory kept in RAM, not paged out when another program wants it - no hitches
//    when coming back to the game or turning to a part of the map not seen for a while); MM6.ini KeepInRamMB (default
//    512, 0 = off)
//  - the 256 MB block (above) is written once at start, so all of it is in RAM from the start
typedef HANDLE (WINAPI* HeapCreate_t)(DWORD, SIZE_T, SIZE_T);
static HeapCreate_t realHeapCreate = nullptr; static volatile LONG lfhCount = 0;
static void Lfh(HANDLE h) { ULONG v = 2; if (h && HeapSetInformation(h, HeapCompatibilityInformation, &v, sizeof v)) InterlockedIncrement(&lfhCount); }
static HANDLE WINAPI Hk_HeapCreate(DWORD fl, SIZE_T a, SIZE_T b) { HANDLE h = realHeapCreate(fl, a, b); if (!(fl & HEAP_NO_SERIALIZE)) Lfh(h); return h; }
static void MoreMemoryHacks() {
    HANDLE hs[64]; DWORD n = GetProcessHeaps(64, hs);
    for (DWORD i = 0; i < n && i < 64; i++) Lfh(hs[i]);
    bool hooked = !IsBadReadPtr((void*)0x4B9114, 4) && SetIat(0x4B9114, (void*)Hk_HeapCreate, (void**)&realHeapCreate);
    int keep = Ini("KeepInRamMB", 512); bool ws = false;
    if (keep > 0) { if (keep > 2048) keep = 2048;
        ws = SetProcessWorkingSetSizeEx(GetCurrentProcess(), (SIZE_T)keep << 20, (SIZE_T)3072 << 20, QUOTA_LIMITS_HARDWS_MIN_DISABLE | QUOTA_LIMITS_HARDWS_MAX_DISABLE) != 0; }
    Log("memory: low-fragmentation heap on %ld heap(s)%s; %s", (long)lfhCount, hooked ? " (and on MM6's own, when it makes them)" : "",
        keep <= 0 ? "working set left to Windows (KeepInRamMB = 0)" : ws ? "up to the first KeepInRamMB of MM6's memory kept in RAM" : "working set floor refused by Windows");
}

// ---- 9.40: mouse look / controller look given to MM6 on its own thread. MM6's party movement (indoors 0x463A20,
//  outdoors 0x464E40) reads the party's facing and look angle (0x908CA4 / 0x908CA8) at its start and writes them back
//  at its end. MM DX9's mouse look wrote them from its own thread, any moment: every mouse movement that fell between
//  that read and that write was thrown away by MM6's write - a good part of each movement lost, unevenly, frame by
//  frame. Looking around felt held back, sticking, "in a locked space". Now ddraw.dll only adds the movement here
//  (MM6DX9_AddLook) and it is put into MM6's facing right before MM6's movement runs, in MM6's own thread, nothing
//  lost; the part smaller than MM6's step is kept for the next frame (and shown by the 3D world - MM6DX9_LookFine).
static CRITICAL_SECTION lookCs; static double lookDir = 0, lookPitch = 0; static int lookMax = 460; static volatile LONG lookUsed = 0;
extern "C" __declspec(dllexport) void MM6DX9_AddLook(float dDir, float dLook, int maxPitch) {
    EnterCriticalSection(&lookCs);
    lookDir += dDir; lookPitch += dLook; if (maxPitch > 0) lookMax = maxPitch;
    if (lookDir > 1024) lookDir = 1024; if (lookDir < -1024) lookDir = -1024; if (lookPitch > 1024) lookPitch = 1024; if (lookPitch < -1024) lookPitch = -1024;
    LeaveCriticalSection(&lookCs);
    InterlockedExchange(&lookUsed, 1);
}
extern "C" __declspec(dllexport) void MM6DX9_ClearLook() { EnterCriticalSection(&lookCs); lookDir = lookPitch = 0; LeaveCriticalSection(&lookCs); }
extern "C" __declspec(dllexport) void MM6DX9_LookFine(float* dir, float* look) {   // (MM6's facing with what is still to come)
    EnterCriticalSection(&lookCs);
    int32_t d = *(volatile int32_t*)0x908CA4, l = *(volatile int32_t*)0x908CA8;
    if (dir) *dir = (float)(d + lookDir); if (look) *look = (float)std::max<double>(-lookMax, std::min<double>(lookMax, l + lookPitch));
    LeaveCriticalSection(&lookCs);
}
// 9.69: GrayFace's mouse look itself (MMCommon MMHooks.pas ProcessMouseLook, GPL-2.0-or-later, Sergey Rozhenko -
//  ported), used when MM6.ini MouseSensitivityDirectMul is 0 / not set, as his patch does: once each MM6 frame, on MM6's
//  thread, right before the party moves - how far the Windows cursor went from where it was put (pixels, with Windows'
//  own pointer speed and precision), times MouseSensitivityX / Y x 32, in 1/2048 turns, the part below a step kept for
//  the next frame (his Partial, rounded to nearest); then the cursor goes back to the middle of the view. MM6 DX9's
//  raw-mouse thread (9.60) read raw counts and handed them on from another thread - the view moved in uneven pieces,
//  "like turning with keys". MM6_DX9.ini [Controls] MouseLookSpeed / MouseLookInvert still apply on top.
//  MouseSensitivityDirectMul > 0 (or MM6_DX9.ini [Controls] RawMouseLook = 1): the raw mouse, as before.
static int GfPartial(int move, int& part, int factor) { int x = part + move * factor; int r = (x + 1024) & ~2047; part = x - r; return r / 2048; }
// 9.74: GrayFace's mouse look, all of it, in MM6 DX9's patch (MMCommon MMHooks.pas ProcessMouseLook / CheckMouseLook,
//  MMCommon.pas options - GPL-2.0-or-later, Sergey Rozhenko - ported), run where he runs it: from MM6's main loop at
//  0x453AD3, right before MM6 handles its keys and actions (0x42ADA0), once every pass of the loop - not from the
//  movement code (9.69) or another thread (9.60). Cursor mode (MM6.ini MouseSensitivityDirectMul = 0): the cursor's
//  move from where it was put, times MouseSensitivityX / Y x 32 (MouseSensitivityAltModeX / Y while MouseLookTempKey
//  is held); raw mode (DirectMul > 0): the raw mouse counts since the last pass x the same x DirectMul. 1/2048 turns,
//  the part below a step kept (his Partial), up / down kept within MaxMLookAngle (240) down and MaxMLookUpAngle (300)
//  up; the cursor put back in the middle of the view whenever the mouse moved. MM6 DX9's ddraw decides when mouse
//  look is on (his keys: middle button, Caps Lock, MouseLookTempKey / PermKey, alt mode, the right button) and hides
//  the cursor; MM6_DX9.ini [Controls] MouseLookSpeed / MouseLookInvert on top.
extern "C" __declspec(dllexport) int MM6DX9_GfLook() { return 1; }   // (ddraw: the patch does the looking)
static int glRaw = -1, glSpX = 1120, glSpY = 1120, glSp2X = 2400, glSp2Y = 2400, glPartX = 0, glPartY = 0, glLo = 240, glHi = 300, glTempKey = 0;
static bool glHad = false; static POINT glLastPos; static volatile long* glOn = nullptr;
typedef int (*GlMC_t)(int*, int*); static GlMC_t glPeekRaw = nullptr;
// 9.76: what the mouse has turned the view by since the last pass of MM6's loop - for the picture (drawn on MM6's thread,
//  at the end of its frame): the view drawn where the mouse is now, not where it was at the start of the frame (at 13 -
//  20 pictures a second that was most of a frame behind the hand - the "slug"). MM6's next pass takes the same move, so
//  the view never jumps back. Nothing is changed here.
extern "C" __declspec(dllexport) int MM6DX9_PeekLook(float* dDir, float* dLook) {
    *dDir = 0; *dLook = 0;
    HWND w = *(HWND volatile*)0x61076C;
    if (!glHad || !glOn || !*glOn || !w || GetForegroundWindow() != w) return 0;
    int dx = 0, dy = 0;
    if (glRaw == 1) { if (!glPeekRaw || !glPeekRaw(&dx, &dy)) return 0; }
    else { POINT p; if (!GetCursorPos(&p)) return 0; dx = p.x - glLastPos.x; dy = p.y - glLastPos.y; }
    bool temp = glTempKey > 0 && glTempKey < 256 && (GetAsyncKeyState(glTempKey) & 0x8000);
    *dDir = -(float)(glPartX + (double)dx * (temp ? glSp2X : glSpX)) / 2048.0f;
    float l = (float)*(volatile int32_t*)0x908CA8, nl = l - (float)(glPartY + (double)dy * (temp ? glSp2Y : glSpY)) / 2048.0f;
    nl = std::max((float)-glLo, std::min((float)glHi, nl)); *dLook = nl - l;
    return 1;
}
// 9.87: the right stick through the mouse look itself - its turn for this pass (rate x the pass's real time) in the
//  mouse look's own units (1/2048 steps), added to the mouse's move: one sum, one rest carried, the same limits
static volatile float* plYaw_; static volatile float* plPit_; static volatile long* plOn_; static volatile DWORD* plStamp_;
static long lkFresh_ = 0, lkStale_ = 0; static DWORD lkAge_ = 0;
static void GfStick(double& ux, double& uy) {
    static LARGE_INTEGER last = {}, fq = {};
    if (!fq.QuadPart) QueryPerformanceFrequency(&fq);
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    double dt = last.QuadPart ? (double)(now.QuadPart - last.QuadPart) / fq.QuadPart : 0; last = now;
    ux = uy = 0;
    if (!plYaw_ || !plPit_ || !plOn_ || !plStamp_ || !*plOn_) return;
    DWORD age = GetTickCount() - *plStamp_;
    if (age > 250) { lkStale_++; if (age > lkAge_) lkAge_ = age; return; }   // (the stick not read lately)
    lkFresh_++;
    if (dt > 0.1) dt = 0.1;                                        // (a stall - a load, a menu - is not a long turn)
    ux = -*plYaw_ * dt * 2048; uy = -*plPit_ * dt * 2048;         // (as the mouse: right / down positive)
}
static int GfPartialSt(int move, int factor, double stick, int& part) {   // (GfPartial with the stick's units added)
    int x = part + move * factor + (int)lround(stick); int r = (x + 1024) & ~2047; part = x - r; return r / 2048;
}
static void GfMouseLook() {
    int& raw = glRaw; int& spX = glSpX; int& spY = glSpY; int& sp2X = glSp2X; int& sp2Y = glSp2Y; int& partX = glPartX; int& partY = glPartY;
    int& lo = glLo; int& hi = glHi; int& tempKey = glTempKey; static DWORD at = 0;
    bool& had = glHad; POINT& lastPos = glLastPos;
    volatile long*& on = glOn; typedef int (*MC_t)(int*, int*); static MC_t center = nullptr, takeRaw = nullptr;
    if (raw < 0 || GetTickCount() - at > 2000) {
        at = GetTickCount(); std::string mi = Dir() + "MM6.ini", di = Dir() + "MM6_DX9.ini"; char b[32];
        auto rf = [&](const char* k, const char* d) { GetPrivateProfileStringA("Settings", k, d, b, sizeof b, mi.c_str()); return (double)atof(b); };
        double dm = rf("MouseSensitivityDirectMul", "0");
        raw = dm > 0 || GetPrivateProfileIntA("Controls", "RawMouseLook", 0, di.c_str()) ? 1 : 0; if (dm <= 0) dm = 1; if (!raw) dm = 1;
        double sx = rf("MouseSensitivityX", "35"), sy; GetPrivateProfileStringA("Settings", "MouseSensitivityY", "", b, sizeof b, mi.c_str()); sy = b[0] ? atof(b) : sx;
        double ax = rf("MouseSensitivityAltModeX", "75"), ay; GetPrivateProfileStringA("Settings", "MouseSensitivityAltModeY", "", b, sizeof b, mi.c_str()); ay = b[0] ? atof(b) : ax;
        int spd = std::max(10, std::min(400, (int)GetPrivateProfileIntA("Controls", "MouseLookSpeed", 100, di.c_str())));
        int inv = GetPrivateProfileIntA("Controls", "MouseLookInvert", 0, di.c_str()) ? -1 : 1;
        spX = (int)lround(lround(sx * 32) * dm * spd / 100); spY = (int)lround(lround(sy * 32) * dm * spd / 100) * inv;
        sp2X = (int)lround(lround(ax * 32) * dm * spd / 100); sp2Y = (int)lround(lround(ay * 32) * dm * spd / 100) * inv;
        lo = GetPrivateProfileIntA("Settings", "MaxMLookAngle", 240, mi.c_str()); hi = std::max(lo, (int)GetPrivateProfileIntA("Settings", "MaxMLookUpAngle", 300, mi.c_str()));
        tempKey = GetPrivateProfileIntA("Settings", "MouseLookTempKey", 0, mi.c_str());
        if (!on) { HMODULE d = GetModuleHandleA("ddraw.dll"); if (d) { on = (volatile long*)GetProcAddress(d, "MM6DX9_MouseLookOn"); center = (MC_t)GetProcAddress(d, "MM6DX9_MouseCenter"); takeRaw = (MC_t)GetProcAddress(d, "MM6DX9_TakeRawMouse"); glPeekRaw = (GlMC_t)GetProcAddress(d, "MM6DX9_PeekRawMouse"); } }
    }
    int rdx = 0, rdy = 0; if (raw && takeRaw) takeRaw(&rdx, &rdy);                 // (raw counts since the last pass)
    double sux, suy; GfStick(sux, suy);                                           // (9.87: the right stick's share)
    volatile int32_t* d = (volatile int32_t*)0x908CA4; volatile int32_t* l = (volatile int32_t*)0x908CA8;
    auto turn = [&](int dx, int dy, bool temp) {
        *d = (*d - GfPartialSt(dx, temp ? sp2X : spX, sux, partX)) & 2047;
        *l = std::max(-lo, std::min(hi, (int)*l - GfPartialSt(dy, temp ? sp2Y : spY, suy, partY)));
    };
    HWND w = *(HWND volatile*)0x61076C;
    POINT p; GetCursorPos(&p);
    bool stick = sux != 0 || suy != 0;
    if (!on || !center || !*on || !w || GetForegroundWindow() != w) { had = false; lastPos = p; if (stick) turn(0, 0, false); return; }   // (free cursor: the stick still looks)
    int cx, cy; if (!center(&cx, &cy)) { lastPos = p; if (stick) turn(0, 0, false); return; }
    if (!had) { had = true; SetCursorPos(cx, cy); lastPos = {cx, cy}; if (stick) turn(0, 0, false); return; }   // (turned on: from the middle)
    bool temp = tempKey > 0 && tempKey < 256 && (GetAsyncKeyState(tempKey) & 0x8000);
    int dx = raw ? rdx : p.x - lastPos.x, dy = raw ? rdy : p.y - lastPos.y;
    turn(dx, dy, temp);
    if (dx || dy) { SetCursorPos(cx, cy); p = {cx, cy}; }
    lastPos = p;
}
static void PadLookFrame(); static void LookStepsKeys();
extern "C" void __cdecl MM6DX9_KeysProc() { GfMouseLook(); LookStepsKeys(); }   // (9.87: the stick turns inside the mouse look)
extern "C" void GF_KeysHook();
asm(".globl _GF_KeysHook\n_GF_KeysHook:\n  call _MM6DX9_KeysProc\n  movl $0x42ADA0,%eax\n  jmp *%eax\n");
static bool HookKeysProc() {   // (his "My keys handler": the call to MM6's 0x42ADA0 at 0x453AD3)
    const uint8_t want[5] = {0xE8, 0xC8, 0x72, 0xFD, 0xFF};
    if (IsBadReadPtr((void*)0x453AD3, 5) || memcmp((void*)0x453AD3, want, 5)) return false;
    uint8_t c[5] = {0xE8}; *(int32_t*)(c + 1) = (int32_t)((uintptr_t)GF_KeysHook - (0x453AD3 + 5));
    return Patch(0x453AD3, c, 5);
}
// 9.80: a movement log from the game's side (MM6_DX9.ini [Controls] PatchMotionLog = 1): one line each time MM6 moves the
//  party - the precise time, the party's place and facing, MM6's frame step (ticks, 16.16). Written by this patch, so it
//  works with any renderer (also under Wine for testing the rebuild). Only while moving / turning, up to 20000 lines a start.
static void PatchMotionLog() {
    static int on = -1; static FILE* f = nullptr; static int n = 0; static double t0 = 0, tp = 0;
    if (on < 0) on = GetPrivateProfileIntA("Controls", "PatchMotionLog", 0, (Dir() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    if (!on || n >= 20000) return;
    static int32_t lx, ly, ld, idle = 0;   // (only while the party moves or turns, and a few frames after)
    int32_t x = *(volatile int32_t*)0x908C98, y = *(volatile int32_t*)0x908C9C, d = *(volatile int32_t*)0x908CA4;
    bool moved = x != lx || y != ly || d != ld; lx = x; ly = y; ld = d;
    if (moved) idle = 0; else if (++idle > 5) { if (f) fflush(f); return; }
    LARGE_INTEGER q, fq; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&fq); double t = q.QuadPart * 1000.0 / fq.QuadPart;
    if (!f) { f = fopen((Dir() + "MM6_DX9_patchmotion.log").c_str(), "w"); if (!f) { on = 0; return; } t0 = tp = t;
        fprintf(f, "ms\tframe_ms\tx\ty\tz\tdir\tlook\tdt_ticks\tdt_fix\n"); }
    fprintf(f, "%.2f\t%.2f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", t - t0, t - tp, *(volatile int32_t*)0x908C98, *(volatile int32_t*)0x908C9C, *(volatile int32_t*)0x908CA0,
            *(volatile int32_t*)0x908CA4, *(volatile int32_t*)0x908CA8, *(volatile int32_t*)0x4D519C, *(volatile int32_t*)0x4D51A0);
    tp = t; if (++n % 50 == 0) fflush(f); if (n >= 20000) { fclose(f); f = nullptr; }
}
// 9.84: the controller's right stick turned on MM6's own thread, once a frame, by that frame's real time - ddraw.dll
//  only says how far the stick is tilted (MM6DX9_PadLookYaw / Pitch, 1/2048 turns a second; MM6DX9_PadLookOn). Before,
//  ddraw's companion thread added "tilt x the time since its last pass" itself; that thread runs unevenly (a slow pass
//  of its HUD / menu / display jobs), so how much turn fell into each MM6 frame went up and down - a short step, then a
//  double one: the stick's look stuttered, most of all while walking. Now every frame turns by exactly its own time.
// 9.85: ddraw.dll hands its stick values over itself (MM6DX9_PadLookAttach) - 9.84 looked ddraw.dll up by name, and
//  with DxWrapper Windows' own ddraw.dll is loaded too: the name could give that one, the patch found no stick values, and
//  ddraw had already left the turning to the patch - the right stick did not look around at all.
static bool lookHooked = false; static bool keysHooked = false;
static long lkKeys = 0, lkMove = 0, lkFresh = 0, lkStale = 0, lkSteps = 0; static DWORD lkAge = 0;   // (9.86: the stick turns from either)
static volatile float* plYaw = nullptr; static volatile float* plPit = nullptr; static volatile long* plOn = nullptr; static volatile DWORD* plStamp = nullptr;
extern "C" __declspec(dllexport) int MM6DX9_PadLookAttach(volatile float* yaw, volatile float* pit, volatile long* on, volatile DWORD* stamp) {
    if (!yaw || !pit || !on || !stamp) return 0;
    plYaw = yaw; plPit = pit; plOn = on; plStamp = stamp;
    if (keysHooked) { plYaw_ = yaw; plPit_ = pit; plOn_ = on; plStamp_ = stamp; }   // (9.87: the mouse look turns by the stick)
    static bool logged = false; if (!logged) { logged = true; Log("controller look: the right stick turns the party on MM6's thread, once a frame"); }
    return (lookHooked || keysHooked) ? 1 : 0;                     // (1: the patch turns by them - ddraw leaves it)
}
static void PadLookFrame() {
    volatile float* yaw = plYaw; volatile float* pit = plPit; volatile long* on = plOn; volatile DWORD* stamp = plStamp;
    static LARGE_INTEGER last = {}, fq = {};
    if (!fq.QuadPart) QueryPerformanceFrequency(&fq);
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    double dt = last.QuadPart ? (double)(now.QuadPart - last.QuadPart) / fq.QuadPart : 0; last = now;
    if (!yaw || !pit || !on || !*on || !stamp) return;
    { DWORD age = GetTickCount() - *stamp; if (age > 250) { lkStale++; if (age > lkAge) lkAge = age; return; } }   // (the stick not read lately: no turning)
    lkFresh++;
    if (dt > 0.1) dt = 0.1;                                        // (a stall - a load, a menu - is not a long turn)
    float y = *yaw, p = *pit;
    if (y == 0 && p == 0) return;
    if (!lookUsed) { lookUsed = true; if (lookMax <= 0) lookMax = 460; }
    EnterCriticalSection(&lookCs);
    lookDir += (float)(y * dt); lookPitch += (float)(p * dt);
    if (lookMax <= 0) lookMax = 460;
    LeaveCriticalSection(&lookCs);
}
// 9.86: whole steps of the look put into MM6's facing - from MM6's keys handler (0x453AD3, where the mouse look runs)
//  and from right before its movement; the stick's turn is integrated by real time, so two places a frame still turn
//  each frame by exactly its own time
static void LookSteps();
static void LookDiag() {   // (every 10 s while the stick is used: what ran, what came)
    static DWORD at = 0; DWORD now = GetTickCount();
    if (!at) at = now;
    if (now - at < 10000) return;
    lkFresh += lkFresh_; lkStale += lkStale_; if (lkAge_ > lkAge) lkAge = lkAge_;
    if (lkFresh || lkStale) Log("controller look: last %u s - keys hook (mouse look) %ld, movement hook %ld runs; stick values fresh %ld, stale %ld (oldest %u ms)",
        (now - at) / 1000, lkKeys, lkMove, lkFresh, lkStale, lkAge);
    at = now; lkKeys = lkMove = lkFresh = lkStale = lkSteps = 0; lkAge = 0; lkFresh_ = lkStale_ = 0; lkAge_ = 0;
}
extern "C" void __cdecl MM6DX9_ApplyLook() {
    PatchMotionLog();
    lkMove++;
    if (!keysHooked) PadLookFrame();                               // (9.87: else the mouse look turns by the stick)
    LookSteps();
}
static void LookSteps() {
    LookDiag();
    if (!lookUsed) return;
    EnterCriticalSection(&lookCs);
    int id = (int)lookDir, ip = (int)lookPitch;                    // (whole steps now; the rest stays)
    lookDir -= id; lookPitch -= ip;
    volatile int32_t* d = (volatile int32_t*)0x908CA4; volatile int32_t* l = (volatile int32_t*)0x908CA8;
    if (id) *d = ((*d + id) % 2048 + 2048) % 2048;
    if (ip) *l = std::max(-lookMax, std::min(lookMax, (int)*l + ip));
    lkSteps += abs(id) + abs(ip);
    LeaveCriticalSection(&lookCs);
}
extern "C" void MM6DX9_LookIn(); extern "C" void MM6DX9_LookOut();
asm(".globl _MM6DX9_LookIn\n"
    "_MM6DX9_LookIn:\n"
    "  pushal\n  call _MM6DX9_ApplyLook\n  popal\n"
    "  pushl $0x463A20\n  ret\n"
    ".globl _MM6DX9_LookOut\n"
    "_MM6DX9_LookOut:\n"
    "  pushal\n  call _MM6DX9_ApplyLook\n  popal\n"
    "  pushl $0x464E40\n  ret\n");
static bool HookLook() {
    InitializeCriticalSection(&lookCs);
    if (IsBadReadPtr((void*)0x45C535, 5) || *(uint8_t*)0x45C535 != 0xE8 || *(int32_t*)0x45C536 != 0x463A20 - 0x45C53A ||
        *(uint8_t*)0x45C569 != 0xE8 || *(int32_t*)0x45C56A != 0x464E40 - 0x45C56E) return false;
    int32_t r1 = (int32_t)((uintptr_t)MM6DX9_LookIn - 0x45C53A), r2 = (int32_t)((uintptr_t)MM6DX9_LookOut - 0x45C56E);
    return Patch(0x45C536, &r1, 4) && Patch(0x45C56A, &r2, 4);
}
extern "C" __declspec(dllexport) int MM6DX9_LookReady() { return lookHooked ? 1 : 0; }
static void LookStepsKeys() { lkKeys++; LookSteps(); }

// ---- 9.42: AlwaysRun (Mok's patch / GrayFace's, default on): the party runs, Shift walks. MM6.exe 1.2 as GOG ships it
//  has Mok's running code built in (0x4B8E6E, called after MM6 reads Shift at 0x42ADE7): it runs when the dword at
//  0x4C0E18 is 1 - and that dword was set only by GrayFace's MM6patch.dll. Without it the party always walked (and
//  strafed at half a walk): slow. CapsLockToggleRun (0 by default): Caps Lock turns running / walking around - Mok's
//  code asks the function at 0x4C0E4C (a GetKeyState-like call with 0x14, Caps Lock) for it.
static int WINAPI CapsRunState(int vk) { return (Ini("CapsLockToggleRun", 0) && (GetKeyState(vk) & 1)) ? 1 : 0; }
static int FixAlwaysRun() {
    const uint8_t call[5] = {0xE8, 0x82, 0xE0, 0x08, 0x00};
    if (IsBadReadPtr((void*)0x42ADE7, 5) || memcmp((void*)0x42ADE7, call, 5) || IsBadReadPtr((void*)0x4B8EAA, 6) ||
        *(uint16_t*)0x4B8EAA != 0x0D8B || *(uint32_t*)0x4B8EAC != 0x4C0E18) return -1;
    int on = Ini("AlwaysRun", 1) ? 1 : 0;
    void* fn = (void*)CapsRunState;
    return Patch(0x4C0E18, &on, 4) && Patch(0x4C0E4C, &fn, 4) ? on : -1;
}

// ---- 9.43: more of GrayFace's patch, rebuilt from his read-me and MM6.exe (not his code) ----
// BlasterRecovery (MM6.ini, 5 by default as his read-me says): the least recovery of a shot with a bow and of an attack
//  with a blaster - MM6's recovery (0x481A80, thiscall player, shoot flag) can reach 0 there. The function is wrapped:
//  its first two instructions run in a trampoline, then MM6DX9_RecovMin looks at the result.
extern "C" int __cdecl MM6DX9_RecovMin(uint8_t* pl, int shoot, int r) {
    static int mn = -1; if (mn < 0) mn = std::max(0, Ini("BlasterRecovery", 5));
    if (r >= mn || IsBadReadPtr(pl, 0x1440)) return r;
    int slot = (shoot & 0xFF) ? *(int32_t*)(pl + 0x1430) : *(int32_t*)(pl + 0x142C);   // (bow slot / main hand)
    if (slot <= 0 || slot > 140) return r;
    int num = *(int32_t*)(pl + slot * 28 + 0x128);
    if (num <= 0 || num > 600) return r;
    uint8_t skill = *(uint8_t*)(0x560C14 + num * 40 + 0x15);
    return (skill == 5 || skill == 7) ? mn : r;                 // (5 bow, 7 blaster)
}
extern "C" void MM6DX9_RecovWrap(); extern "C" void MM6DX9_RecovTramp();
asm(".globl _MM6DX9_RecovWrap\n"
    "_MM6DX9_RecovWrap:\n"
    "  pushl %ecx\n"                 // player
    "  pushl 8(%esp)\n"              // the shoot flag again
    "  call _MM6DX9_RecovTramp\n"    // MM6's own (ret 4)
    "  popl %ecx\n"
    "  pushl %eax\n"
    "  pushl 8(%esp)\n"
    "  pushl %ecx\n"
    "  call _MM6DX9_RecovMin\n"
    "  addl $12, %esp\n"
    "  ret $4\n"
    ".globl _MM6DX9_RecovTramp\n"
    "_MM6DX9_RecovTramp:\n"
    "  subl $0x18, %esp\n"
    "  movl 0x4C2750, %edx\n"
    "  pushl $0x481A89\n  ret\n");
static bool FixBlasterRecovery() {
    const uint8_t want[9] = {0x83, 0xEC, 0x18, 0x8B, 0x15, 0x50, 0x27, 0x4C, 0x00};
    if (IsBadReadPtr((void*)0x481A80, 9) || memcmp((void*)0x481A80, want, 9)) return false;
    return JmpAt(0x481A80, (void*)MM6DX9_RecovWrap, 5);
}
// NoDeathMovie (0 by default): MM6's death movie ("losegame", played by 0x4A6C70) left out
static bool FixNoDeathMovie() {
    if (!Ini("NoDeathMovie", 0)) return false;
    if (IsBadReadPtr((void*)0x4A6C70, 12) || *(uint16_t*)0x4A6C70 != 0xC033 || *(uint32_t*)0x4A6C79 != 0x4C4AE4) return false;
    const uint8_t r = 0xC3; return Patch(0x4A6C70, &r, 1);
}
// NoIntro (0 by default): the intro movie (mm6Intro, 0x4A6B72) left out at the start - the logos still play (unless
//  NoIntroLogos = 1)
static int FixNoIntro() {
    int n = 0;
    if (Ini("NoIntro", 0) && !IsBadReadPtr((void*)0x4A6B72, 14) && *(uint16_t*)0x4A6B72 == 0x016A && *(uint32_t*)0x4A6B77 == 0x4C4ACC) {
        const uint8_t j[2] = {0xEB, 0x0C}; if (Patch(0x4A6B72, j, 2)) n |= 1;
    }
    if (Ini("NoIntroLogos", 0) && !IsBadReadPtr((void*)0x4A6B42, 4) && *(uint32_t*)0x4A6B46 == 0x4C4ADC) {
        const uint8_t j[2] = {0xEB, 0x2E}; if (Patch(0x4A6B42, j, 2)) n |= 2;   // (0x4A6B42 -> 0x4A6B72)
    }
    return n;
}
// WinScreenDelay (500 by default, ms): how long the winning screen ignores all input (MM6: 5 seconds, 0x4A7314)
static bool FixWinScreenDelay() {
    if (IsBadReadPtr((void*)0x4A7314, 6) || *(uint16_t*)0x4A7314 != 0xC781 || *(uint32_t*)0x4A7316 != 0x1388) return false;
    uint32_t v = (uint32_t)std::max(0, Ini("WinScreenDelay", 500)); return Patch(0x4A7316, &v, 4);
}
// NoPlayerSwap (1 by default): Ctrl + click on a portrait no longer swaps characters between slots (0x420B2D asks
//  for Ctrl, 0x420B38 goes on to the swap - now never)
static bool FixNoPlayerSwap() {
    if (!Ini("NoPlayerSwap", 1)) return false;
    if (IsBadReadPtr((void*)0x420B2D, 13) || *(uint16_t*)0x420B2D != 0x116A || *(uint16_t*)0x420B38 != 0x597D) return false;
    const uint8_t j = 0xEB; return Patch(0x420B38, &j, 1);
}

// ReputationNumber (1 by default): the party's reputation on the stats screen shows its number with its name (the one
//  call at 0x4172FD to MM6's reputation-name function 0x489C60 - the others, in houses, keep the bare name)
typedef const char* (__attribute__((fastcall)) *RepName_t)(int);
extern "C" __attribute__((fastcall)) const char* MM6DX9_RepName(int rep) {
    static char buf[96]; const char* n = ((RepName_t)0x489C60)(rep);
    if (!n || IsBadReadPtr(n, 1)) return n;
    snprintf(buf, sizeof buf, "%s (%d)", n, rep); return buf;
}
static bool FixReputationNumber() {
    if (!Ini("ReputationNumber", 1)) return false;
    if (IsBadReadPtr((void*)0x4172FD, 5) || *(uint8_t*)0x4172FD != 0xE8 || *(int32_t*)0x4172FE != 0x489C60 - 0x417302) return false;
    int32_t r = (int32_t)((uintptr_t)MM6DX9_RepName - 0x417302); return Patch(0x4172FE, &r, 4);
}

// KeepEmptyWands (1 by default): a wand whose last charge is used breaks and stays (MM6 took it out of the hand and out
//  of the inventory: 0x42A18A, 0x42A31B) - "or the item's condition, 2 (broken)" instead
static int FixKeepEmptyWands() {
    if (!Ini("KeepEmptyWands", 1)) return 0;
    const uint8_t a[14] = {0x33, 0xC9, 0x89, 0x88, 0x28, 0x01, 0x00, 0x00, 0x89, 0x8E, 0x2C, 0x14, 0x00, 0x00};
    const uint8_t b[12] = {0x89, 0x98, 0x28, 0x01, 0x00, 0x00, 0x89, 0x9E, 0x2C, 0x14, 0x00, 0x00};
    int n = 0;
    if (!IsBadReadPtr((void*)0x42A18A, 14) && !memcmp((void*)0x42A18A, a, 14)) {
        uint8_t r[14] = {0x83, 0x88, 0x3C, 0x01, 0x00, 0x00, 0x02, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90}; if (Patch(0x42A18A, r, 14)) n++; }
    for (uintptr_t at : {(uintptr_t)0x42A31B, (uintptr_t)0x429FC3})   // (0x429FC3: an empty one in the hand at the attack's start)
        if (!IsBadReadPtr((void*)at, 12) && !memcmp((void*)at, b, 12)) {
            uint8_t r[12] = {0x83, 0x88, 0x3C, 0x01, 0x00, 0x00, 0x02, 0x90, 0x90, 0x90, 0x90, 0x90}; if (Patch(at, r, 12)) n++; }
    return n;
}

// FixConditionPriorities (1 by default): the condition shown on a character's face is the most severe one, in GrayFace's
//  order (Eradicated, Dead, Stoned, Unconscious, Paralyzed, Asleep, Weak, Cursed, Disease 3, Poison 3, Disease 2,
//  Poison 2, Disease 1, Poison 1, Insane, Drunk, Afraid) - MM6's own order (0x4C276C, used by 0x482D30) puts Asleep
//  under Stoned / Dead and Weak, Cursed last of all. The stats keep MM6's order (as his read-me says, the stats screen
//  shows the condition that decides the stats). The faces' call at 0x4145C0 goes here.
extern "C" __attribute__((thiscall)) int MM6DX9_ShownCondition(uint8_t* pl) {
    static const int order[17] = {16, 14, 15, 13, 12, 2, 1, 0, 11, 10, 9, 8, 7, 6, 5, 4, 3};
    for (int c : order) { uint32_t* t = (uint32_t*)(pl + 0x1380 + c * 8); if (t[0] | t[1]) return c; }
    return 17;
}
static bool FixConditionPriorities() {
    if (!Ini("FixConditionPriorities", 1)) return false;
    if (IsBadReadPtr((void*)0x4145C0, 5) || *(uint8_t*)0x4145C0 != 0xE8 || *(int32_t*)0x4145C1 != 0x482D30 - 0x4145C5) return false;
    int32_t r = (int32_t)((uintptr_t)MM6DX9_ShownCondition - 0x4145C5); return Patch(0x4145C1, &r, 4);
}

// ---- 9.45: FixMovement (GrayFace's "movement rounding issues fixed - strafes weren't precise", MM6.ini, 1 by default).
//  Each frame MM6 moves the party by (its direction, 16.16) x (the distance this frame) through its fixed-point multiply
//  0x4453C0 - rounded down to whole units, per axis, every frame: the part below one unit was lost each frame (more of
//  the step the shorter the frames - a slower, uneven walk at a good frame rate), and always rounded towards minus
//  infinity, so moving one way lost more than the other (strafes drifted). Here those four multiplies (x, y, z and the
//  head's z; indoors 0x4645CC.., outdoors 0x465F32..) keep what was below a unit and hand it on to the next frame.
static int64_t mvCarry[4];
static inline int32_t MvMul(int a, int b, int k) {
    int64_t p = (int64_t)a * b + mvCarry[k];
    int64_t r = p >> 16; mvCarry[k] = p - (r << 16); return (int32_t)r;
}
extern "C" __attribute__((fastcall)) int MM6DX9_MvX(int a, int b) { return MvMul(a, b, 0); }
extern "C" __attribute__((fastcall)) int MM6DX9_MvY(int a, int b) { return MvMul(a, b, 1); }
extern "C" __attribute__((fastcall)) int MM6DX9_MvZ(int a, int b) { return MvMul(a, b, 2); }
extern "C" __attribute__((fastcall)) int MM6DX9_MvZ2(int a, int b) { return MvMul(a, b, 3); }
// 9.63: FixMovement - ported from GrayFace's MM6 patch (github.com/GrayFace/Misc, MMPatches/MM6Patch/Hooks.pas, "Fix
//  movement rounding problems"; GPL-2.0-or-later, Copyright (c) Sergey Rozhenko - see LICENSE-GrayFace.txt). MM6 moves
//  everything - the party, every monster, every flying object - with 16.16 multiplies (0x4453C0) that drop what is below
//  a unit each frame; so monsters and the party moved in uneven little jerks, more so the shorter the frame. GrayFace
//  keeps that remainder for each mover - five slots each: the distance of the frame (0x4D51A0 x speed) and the four
//  steps of the position - for the party, 500 monsters and 1000 objects, and rounds three other products to nearest.
//  With the rounding fixed a jump goes a little higher, so the jump's push is lowered as he does (x56/64).
//  This replaces 9.45's own version, which covered only the party's four position steps.
extern "C" {
    int32_t* MM6DX9_CurRem = nullptr;
    int32_t MM6DX9_PlayerRem[5] = {};
    int32_t MM6DX9_MonsterRem[501][5] = {};
    int32_t MM6DX9_ObjectRem[1001][5] = {};
    void MM6DX9_Strafe1(); void MM6DX9_Strafe2(); void MM6DX9_StrafePlayer();
    void MM6DX9_StrafeMon1(); void MM6DX9_StrafeMon2(); void MM6DX9_StrafeObj1(); void MM6DX9_StrafeObj2(); void MM6DX9_MoveNerf();
}
#define GF_REM_TAIL \
    "  imull %edx\n  addl (%ecx),%eax\n  adcl $0,%edx\n  movw %ax,(%ecx)\n  addl $4,%ecx\n  movl %ecx,_MM6DX9_CurRem\n  shrdl $16,%edx,%eax\n  ret\n"
#define GF_IDX(name, off, arr, lim) \
    ".globl _" name "\n_" name ":\n  movl %ecx,%eax\n  movl " off "(%esp),%ecx\n  cmpl $" lim ",%ecx\n  jb 1f\n  movl $" lim ",%ecx\n1:\n" \
    "  leal (%ecx,%ecx,4),%ecx\n  leal _" arr "(,%ecx,4),%ecx\n" GF_REM_TAIL
asm(".globl _MM6DX9_Strafe1\n_MM6DX9_Strafe1:\n  movl %ecx,%eax\n  movl _MM6DX9_CurRem,%ecx\n" GF_REM_TAIL
    ".globl _MM6DX9_StrafePlayer\n_MM6DX9_StrafePlayer:\n  movl %ecx,%eax\n  leal _MM6DX9_PlayerRem,%ecx\n" GF_REM_TAIL
    ".globl _MM6DX9_Strafe2\n_MM6DX9_Strafe2:\n  movl %ecx,%eax\n  imull %edx\n  addl $0x8000,%eax\n  adcl $0,%edx\n  shrdl $16,%edx,%eax\n  ret\n"
    GF_IDX("MM6DX9_StrafeMon1", "0x14", "MM6DX9_MonsterRem", "500")
    GF_IDX("MM6DX9_StrafeMon2", "0x14", "MM6DX9_MonsterRem", "500")
    GF_IDX("MM6DX9_StrafeObj1", "0x24", "MM6DX9_ObjectRem", "1000")
    GF_IDX("MM6DX9_StrafeObj2", "0x1C", "MM6DX9_ObjectRem", "1000")
    ".globl _MM6DX9_MoveNerf\n_MM6DX9_MoveNerf:\n  shll $3,%eax\n  subl %eax,%ecx\n  shll $3,%eax\n  addl %eax,%ecx\n  ret\n");
static int g_fixMoveN = 0;
extern "C" __declspec(dllexport) int MM6DX9_FixMovementOn() { return g_fixMoveN > 0 ? 1 : 0; }
extern "C" __declspec(dllexport) int32_t* MM6DX9_PlayerRemPtr() { return MM6DX9_PlayerRem; }
extern "C" __declspec(dllexport) int32_t** MM6DX9_CurRemPtr() { return &MM6DX9_CurRem; }
static int FixMovement() {
    if (!Ini("FixMovement", 1)) return 0;
    struct H { uintptr_t at; void (*fn)(); };
    const H calls[] = {
        {0x460D18, MM6DX9_StrafeMon1}, {0x460D38, MM6DX9_Strafe1}, {0x460D5B, MM6DX9_Strafe1}, {0x460D7E, MM6DX9_Strafe1}, {0x460D9C, MM6DX9_Strafe1},
        {0x461B82, MM6DX9_StrafeMon2}, {0x461BA2, MM6DX9_Strafe1}, {0x461BC5, MM6DX9_Strafe1}, {0x461BE8, MM6DX9_Strafe1}, {0x461C06, MM6DX9_Strafe1},
        {0x4626BD, MM6DX9_StrafeObj1}, {0x4626DD, MM6DX9_Strafe1}, {0x462700, MM6DX9_Strafe1}, {0x462723, MM6DX9_Strafe1}, {0x462741, MM6DX9_Strafe1},
        {0x46314E, MM6DX9_StrafeObj2}, {0x46316E, MM6DX9_Strafe1}, {0x463191, MM6DX9_Strafe1}, {0x4631B4, MM6DX9_Strafe1}, {0x4631D2, MM6DX9_Strafe1},
        {0x4645AC, MM6DX9_StrafePlayer}, {0x4645CC, MM6DX9_Strafe1}, {0x4645EF, MM6DX9_Strafe1}, {0x464612, MM6DX9_Strafe1}, {0x464630, MM6DX9_Strafe1},
        {0x465F12, MM6DX9_StrafePlayer}, {0x465F32, MM6DX9_Strafe1}, {0x465F55, MM6DX9_Strafe1}, {0x465F78, MM6DX9_Strafe1}, {0x465F96, MM6DX9_Strafe1},
        {0x464784, MM6DX9_Strafe2}, {0x46479D, MM6DX9_Strafe2}, {0x4647B6, MM6DX9_Strafe2}, {0x466103, MM6DX9_Strafe2}, {0x46611C, MM6DX9_Strafe2}, {0x466135, MM6DX9_Strafe2}};
    // all or nothing: every site must still be MM6's own call of 0x4453C0
    for (const H& h : calls) if (IsBadReadPtr((void*)h.at, 5) || *(uint8_t*)h.at != 0xE8 || *(int32_t*)(h.at + 1) != (int32_t)(0x4453C0 - (h.at + 5))) { Log("FixMovement: MM6.exe not as expected at %08X - left as MM6 has it", (unsigned)h.at); return 0; }
    const uint8_t jmpWant[5] = {0xC1, 0xE0, 0x06, 0x03, 0xC8};   // shl eax,6 / add ecx,eax (the jump's push)
    bool nerf = !IsBadReadPtr((void*)0x465AD6, 5) && !memcmp((void*)0x465AD6, jmpWant, 5) && !IsBadReadPtr((void*)0x4643E4, 5) && !memcmp((void*)0x4643E4, jmpWant, 5);
    int n = 0;
    for (const H& h : calls) { int32_t r = (int32_t)((uintptr_t)h.fn - (h.at + 5)); if (Patch(h.at + 1, &r, 4)) n++; }
    if (nerf) for (uintptr_t at : {(uintptr_t)0x465AD6, (uintptr_t)0x4643E4}) { uint8_t b[5] = {0xE8}; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)MM6DX9_MoveNerf - (at + 5)); if (Patch(at, b, 5)) n++; }
    return n;
}

// ---- 9.46: PlaceItemsVertically (GrayFace's, MM6.ini, 1 by default): an item put into a character's backpack by the
//  game (picked up, bought, given) goes into the first place that fits down the columns, left to right - the backpack
//  fills like MM7's and MM8's, small things stacking in a column - instead of along the rows. MM6's "add item" (0x486F80,
//  thiscall player, slot or -1, item) looks along the rows when the slot is -1 (0x486F8E); that search is done here.
typedef int (__attribute__((thiscall)) *InvFn_t)(void*, int, int);
extern "C" int __cdecl MM6DX9_AddVert(void* pl, int item) {
    InvFn_t canTake = (InvFn_t)0x486CF0, put = (InvFn_t)0x486DF0;
    for (int col = 0; col < 14; col++) for (int row = 0; row < 9; row++) {
        int slot = row * 14 + col;
        if (canTake(pl, slot, item)) return put(pl, slot, item);
    }
    return 0;
}
extern "C" void MM6DX9_AddVertStub();
asm(".globl _MM6DX9_AddVertStub\n"
    "_MM6DX9_AddVertStub:\n"            // (edi = the player; [esp] edi, esi, ebx, return, slot, item)
    "  pushl 0x14(%esp)\n"
    "  pushl %edi\n"
    "  call _MM6DX9_AddVert\n"
    "  addl $8, %esp\n"
    "  popl %edi\n  popl %esi\n  popl %ebx\n"
    "  ret $8\n");
static bool FixPlaceItemsVertically() {
    if (!Ini("PlaceItemsVertically", 1)) return false;
    const uint8_t want[6] = {0x8B, 0x5C, 0x24, 0x14, 0x33, 0xF6};
    if (IsBadReadPtr((void*)0x486F8E, 6) || memcmp((void*)0x486F8E, want, 6) || *(uint8_t*)0x486F98 != 0xE8) return false;
    return JmpAt(0x486F8E, (void*)MM6DX9_AddVertStub, 6);
}

// ---- 9.00: AlwaysStrafe = 1 - the left / right keys step sideways, Ctrl with them turns (MM6: the other way round).
//  MM6's key handler asks for Ctrl at 0x42AF20 (left) and 0x42AF87 (right) and turns when it is up (je); jne swaps it.
// 9.54: AlwaysStrafe (1) and NormalStrafe (0) together. MM6 asks at 0x42AF20 / 0x42AF87 whether Ctrl is held with
//  left / right (push 0x11, call GetAsyncKeyState, test ax,ax - held: step sideways). Here: AlwaysStrafe steps
//  sideways unless Ctrl is held; in mouse look (ddraw.dll's MM6DX9_MouseLookOn) the arrows always step sideways (Ctrl
//  turns) unless NormalStrafe = 1. GetAsyncKeyState is called through MM6's import (moved keys still count).
static int strafeAlways = 1, strafeNormal = 0;
extern "C" int __cdecl MM6DX9_Strafe() {
    typedef SHORT (WINAPI* G_t)(int); G_t g = *(G_t*)0x4B916C;
    bool ctrl = (g(VK_CONTROL) & 0x8000) != 0;
    static volatile long* ml = nullptr; static bool tried = false;
    static DWORD mlAt = 0; (void)tried;   // (9.86: again every 2 s until found)
    if (!ml && GetTickCount() - mlAt > 2000) { mlAt = GetTickCount(); HMODULE d = GetModuleHandleA("ddraw.dll"); if (d) ml = (volatile long*)GetProcAddress(d, "MM6DX9_MouseLookOn"); }
    bool look = ml && *ml;
    bool strafe = (strafeAlways || (look && !strafeNormal)) ? !ctrl : ctrl;
    return strafe ? 1 : 0;
}
extern "C" void MM6DX9_StrafeStub();
asm(".globl _MM6DX9_StrafeStub\n"
    "_MM6DX9_StrafeStub:\n"
    "  pushl %ecx\n  pushl %edx\n"
    "  call _MM6DX9_Strafe\n"
    "  popl %edx\n  popl %ecx\n"
    "  testw %ax,%ax\n"
    "  ret\n");
static bool HookStrafe() {
    strafeAlways = Ini("AlwaysStrafe", 1); strafeNormal = Ini("NormalStrafe", 0);
    const uint8_t want[7] = {0x6A, 0x11, 0xFF, 0xD3, 0x66, 0x85, 0xC0};
    for (uintptr_t a : {(uintptr_t)0x42AF20, (uintptr_t)0x42AF87}) if (IsBadReadPtr((void*)a, 9) || memcmp((void*)a, want, 7) || *(uint8_t*)(a + 7) != 0x74) return false;
    for (uintptr_t a : {(uintptr_t)0x42AF20, (uintptr_t)0x42AF87}) { uint8_t b[7] = {0xE8, 0, 0, 0, 0, 0x90, 0x90}; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)MM6DX9_StrafeStub - (a + 5)); if (!Patch(a, b, 7)) return false; }
    return true;
}

// ---- 9.05: game fixes (behaviour as GrayFace's readme describes it; found in MM6.exe, written here from scratch)
//  FixWaterWalkManaDrain (default 1): Water Walk took its caster's spell point every 5 minutes instead of every 20.
//  MM6's regeneration (every 5 minutes) takes the periods gone by (edx) from the caster at 0x487B22; here only every
//  fourth period is taken (the rest carried over to the next time).
extern "C" { uint32_t MM6DX9_wwAcc = 0; void MM6DX9_WaterWalkStub(); }
asm(".globl _MM6DX9_WaterWalkStub\n"
    "_MM6DX9_WaterWalkStub:\n"
    "  addl %edx, _MM6DX9_wwAcc\n"
    "  movl _MM6DX9_wwAcc, %edx\n"
    "  shrl $2, %edx\n"
    "  andl $3, _MM6DX9_wwAcc\n"
    "  movl 0x908D30(,%ecx,4), %ecx\n"       // (MM6's own instruction: the caster's spell points)
    "  pushl $0x487B29\n"
    "  ret\n");
static bool FixWaterWalk() {
    if (!Ini("FixWaterWalkManaDrain", 1)) return false;
    const uint8_t want[7] = {0x8B, 0x0C, 0x8D, 0x30, 0x8D, 0x90, 0x00};
    if (IsBadReadPtr((void*)0x487B22, 7) || memcmp((void*)0x487B22, want, 7)) return false;
    return JmpAt(0x487B22, (void*)MM6DX9_WaterWalkStub, 7);
}

//  FixStrongerBuffs (default 1): a buff could not be cast over a weaker one that lasts longer - MM6's SpellBuff.Set
//  (0x44A970: time, skill, power, overlay, caster) gave up when the buff already ran past the new time (0x44A991).
//  Now a stronger one (more power) takes its place; a weaker shorter one is still refused.
extern "C" void MM6DX9_BuffStub();
asm(".globl _MM6DX9_BuffStub\n"
    "_MM6DX9_BuffStub:\n"
    "  movzwl 0x18(%esp), %eax\n"            // (the new power - esi, edi pushed)
    "  movzwl 8(%esi), %ecx\n"               // (the buff's power now)
    "  cmpl %ecx, %eax\n"
    "  jbe 1f\n"
    "  pushl $0x44A998\n"                    // stronger: set it
    "  ret\n"
    "1:\n"
    "  popl %edi\n  xorl %eax, %eax\n  popl %esi\n  ret $0x18\n");   // (MM6's own: refused)
static bool FixBuffs() {
    if (!Ini("FixStrongerBuffs", 1)) return false;
    const uint8_t want[7] = {0x5F, 0x33, 0xC0, 0x5E, 0xC2, 0x18, 0x00};
    if (IsBadReadPtr((void*)0x44A991, 7) || memcmp((void*)0x44A991, want, 7) || *(uint8_t*)0x44A970 != 0x56) return false;
    return JmpAt(0x44A991, (void*)MM6DX9_BuffStub, 7);
}

//  FixScholar (default 1): a Scholar in the party gave no experience bonus. MM6's kill experience (AddKillExp 0x421520)
//  asks HasNPCProfession (0x467F30) for professions 13 (+10 %) and 14 (+15 %) only; at 0x4215C7 it now also asks for
//  the Scholar (4, +5 %) before going on as MM6 does.
extern "C" void MM6DX9_ScholarStub();
asm(".globl _MM6DX9_ScholarStub\n"
    "_MM6DX9_ScholarStub:\n"
    "  movl $4, %ecx\n"
    "  movl $0x467F30, %eax\n"
    "  call *%eax\n"
    "  testl %eax, %eax\n"
    "  jz 1f\n"
    "  addl $5, %ebx\n"
    "1:\n"
    "  movl $0xE, %ecx\n"                     // (MM6's own instruction)
    "  pushl $0x4215CC\n"
    "  ret\n");
static bool FixScholar() {
    if (!Ini("FixScholar", 1)) return false;
    const uint8_t want[5] = {0xB9, 0x0E, 0x00, 0x00, 0x00};
    if (IsBadReadPtr((void*)0x4215C7, 5) || memcmp((void*)0x4215C7, want, 5) || *(uint8_t*)0x4215CC != 0xE8) return false;
    return JmpAt(0x4215C7, (void*)MM6DX9_ScholarStub, 5);
}

//  FixMonsterSpells (default 1): every spell a monster cast at the party did Fire damage. Where MM6 picks the damage
//  kind of a monster's hit (0x431D85, 0x432013) - its attack 1 or 2 element, or for its spell the attack's number
//  (2 = Fire) - the spell now does the damage kind of that spell (Spells.txt, 0x56ABD0 + 0x1C each, kind at +0x18; the
//  monster's spell number at +0x4E of the map monster in edi).
#define MM6DX9_KIND_PICK(ret) \
    "  cmpl $1, %eax\n  je 1f\n  cmpl $2, %eax\n  je 2f\n" \
    "  movzbl 0x42(%edi), %eax\n  jmp 4f\n" \
    "1:\n  movzbl 0x48(%edi), %eax\n  jmp 4f\n" \
    "2:\n  movzbl 0x4E(%edi), %eax\n  testl %eax, %eax\n  jz 3f\n  cmpl $99, %eax\n  ja 3f\n" \
    "  imull $0x1C, %eax, %eax\n  movzbl 0x56ABE8(%eax), %eax\n  jmp 4f\n" \
    "3:\n  movl $2, %eax\n" \
    "4:\n  pushl $" ret "\n  ret\n"
extern "C" void MM6DX9_KindA(); extern "C" void MM6DX9_KindB();
asm(".globl _MM6DX9_KindA\n_MM6DX9_KindA:\n  movl %ebx, %eax\n" MM6DX9_KIND_PICK("0x431D9F")
    ".globl _MM6DX9_KindB\n_MM6DX9_KindB:\n  movl 0x10(%esp), %eax\n" MM6DX9_KIND_PICK("0x43202F"));
static bool FixMonsterSpells() {
    if (!Ini("FixMonsterSpells", 1)) return false;
    const uint8_t a[6] = {0x8B, 0xC3, 0x48, 0x74, 0x0A, 0x48}, b[6] = {0x8B, 0x44, 0x24, 0x10, 0x48, 0x74};
    const uint8_t ea[4] = {0x8B, 0x44, 0x24, 0x10};
    if (IsBadReadPtr((void*)0x431D85, 0x2E) || memcmp((void*)0x431D85, a, 6) || memcmp((void*)0x432013, b, 6)
        || memcmp((void*)0x431D9B, ea, 4) || memcmp((void*)0x43202B, ea, 4)) return false;
    uint8_t pad[0x1C]; memset(pad, 0x90, sizeof pad);
    Patch(0x431D8A, pad, 0x431D9F - 0x431D8A); Patch(0x432018, pad, 0x43202F - 0x432018);   // (the rest of MM6's choice: never reached now)
    return JmpAt(0x431D85, (void*)MM6DX9_KindA, 5) && JmpAt(0x432013, (void*)MM6DX9_KindB, 5);
}

//  FixConditionSpells (default 1): Resurrection, Cure Paralysis, Cure Insanity, Cure Weakness, Cure Poison and Cure
//  Disease reached back 3 hours per skill point at Expert and 3 days at Master - three times what the other cures do
//  (Stone to Flesh, Remove Curse, Raise Dead: 1 hour, 1 day). In each of their cases of MM6's spell code (the same six
//  steps each): Expert's 10800 * skill -> 3600, Master's 5 * 5 * 9 * 9 * 128 -> 5 * 5 * 9 * 3 * 128.
static int FixConditionSpells() {
    if (!Ini("FixConditionSpells", 1)) return 0;
    static const uint32_t cases[6] = {0x427275, 0x427741, 0x4279FC, 0x427D8C, 0x42800D, 0x428288};
    int n = 0;
    for (uint32_t c : cases) {
        const uint8_t lea9[3] = {0x8D, 0x04, 0xC0}, imul[6] = {0x69, 0xC0, 0x30, 0x2A, 0x00, 0x00};
        if (IsBadReadPtr((void*)c, 0x30) || *(uint8_t*)c != 0x4E || memcmp((void*)(c + 0x13), lea9, 3) || memcmp((void*)(c + 0x16), lea9, 3) || memcmp((void*)(c + 0x22), imul, 6)) continue;
        const uint8_t sib3 = 0x40; const uint32_t hour = 3600;
        if (Patch(c + 0x18, &sib3, 1) && Patch(c + 0x24, &hour, 4)) n++;
    }
    return n;
}

//  SpellCostsFromTxt (default 1): spells cost what MM6's own table in MM6.exe says (0x4BDD70: 0xE bytes a spell, the
//  points at Normal / Expert / Master as i2 at +0, +2, +4), not what Data\Spells.txt says (Static Charge at Expert was
//  wrong there). Once MM6 has read Spells.txt (0x56ABD0: 0x1C bytes a spell, its name first, the three costs as bytes at
//  +0x19 - 0x1B) its costs are copied into that table - so the costs in Spells.txt (and in mods) are the ones used.
static DWORD WINAPI SpellCostThread(LPVOID) {
    for (int tries = 0; tries < 600; tries++) {                     // (up to 10 minutes for the game to load)
        Sleep(1000);
        if (IsBadReadPtr((void*)0x56ABD0, 100 * 0x1C) || IsBadReadPtr((void*)0x4BDD70, 100 * 0xE)) continue;
        const uint8_t* t = (const uint8_t*)0x56ABD0;
        uint32_t name1 = *(const uint32_t*)(t + 0x1C);
        if (!name1 || IsBadReadPtr((void*)(uintptr_t)name1, 1)) continue;          // (not read yet)
        int changed = 0, ok = 0;
        for (int i = 1; i <= 99; i++) {
            const uint8_t* e = t + i * 0x1C; int16_t c[3] = {e[0x19], e[0x1A], e[0x1B]};
            if (!c[0] && !c[1] && !c[2]) continue;                      // (an empty line: left alone)
            int16_t* d = (int16_t*)(0x4BDD70 + i * 0xE); ok++;
            if (memcmp(d, c, 6)) { Patch((uintptr_t)d, c, 6); changed++; }
        }
        Log("fix: spell costs from Spells.txt - %d spells read, %d costs changed (SpellCostsFromTxt)", ok, changed);
        return 0;
    }
    return 0;
}
static bool FixSpellCosts() {
    if (!Ini("SpellCostsFromTxt", 1)) return false;
    HANDLE h = CreateThread(NULL, 0, SpellCostThread, NULL, 0, NULL); if (h) CloseHandle(h); return h != NULL;
}
//  FixTownPortal (default 1): Town Portal at Master took the caster's turn (recovery) as soon as the town list opened,
//  even when it was closed without going anywhere, and saved the game twice on the way (once even when the town was
//  the map the party was on). Now the recovery MM6 works out at the cast (0x425E00, the Master branch) is kept back
//  and given when a town is picked (0x42E789, where MM6 takes the 20 spell points); the first save (0x42E642) is gone
//  - MM6 still saves where it changes the map. Not in turn-based mode (left as MM6 has it there).
extern "C" { int32_t MM6DX9_tpRecov = 0; uint32_t MM6DX9_tpWho = 0; void MM6DX9_TpCastStub(); }
asm(".globl _MM6DX9_TpCastStub\n"
    "_MM6DX9_TpCastStub:\n"
    "  movl $1, 0x24(%esp)\n"                // (MM6's own instruction)
    "  movl $0, _MM6DX9_tpWho\n"
    "  testb $0x20, 8(%ebx)\n"               // (no recovery for this cast anyway)
    "  jnz 1f\n"
    "  cmpl $0, 0x908E30\n"                  // (turn-based)
    "  jne 1f\n"
    "  movl 0x9C(%esp), %eax\n"
    "  movl %eax, _MM6DX9_tpRecov\n"
    "  movzbl 2(%ebx), %eax\n"
    "  incl %eax\n"
    "  movl %eax, _MM6DX9_tpWho\n"
    "  movl $0, 0x9C(%esp)\n"
    "1:\n"
    "  pushl $0x425CE9\n"
    "  ret\n");
typedef int (__attribute__((thiscall)) *SpendSP_t)(void*, int);
typedef void (__attribute__((thiscall)) *SetRecov_t)(void*, int);
static int __attribute__((thiscall)) TpSpend(void* pl, int sp) {
    int r = ((SpendSP_t)0x421F30)(pl, sp);
    uint32_t who = MM6DX9_tpWho; MM6DX9_tpWho = 0;
    if (who && who <= 4 && pl == (void*)(0x908F34 + (who - 1) * 0x161C)) {
        int v = (int)((double)*(float*)0x61080C * (double)(MM6DX9_tpRecov > 0 ? MM6DX9_tpRecov : 0) * *(double*)0x4B9318);
        ((SetRecov_t)0x482C80)(pl, v);
        Log("Town Portal: town picked - player %u's recovery given now (%d)", who, v);
    }
    return r;
}
static bool FixTownPortal() {
    if (!Ini("FixTownPortal", 1)) return false;
    const uint8_t a[8] = {0xC7, 0x44, 0x24, 0x24, 0x01, 0x00, 0x00, 0x00}, b[5] = {0xE8, 0xA2, 0x37, 0xFF, 0xFF},
                  c[9] = {0x33, 0xD2, 0x8B, 0xCB, 0xE8, 0xD9, 0x0C, 0x02, 0x00};
    if (IsBadReadPtr((void*)0x425E00, 16) || memcmp((void*)0x425E00, a, 8) || *(uint8_t*)0x425E08 != 0xE9) return false;
    if (memcmp((void*)0x42E789, b, 5) || memcmp((void*)0x42E63E, c, 9) || *(uint32_t*)0x42E785 != 0x00908F34) return false;
    uint8_t call[5]; call[0] = 0xE8; *(int32_t*)(call + 1) = (int32_t)((uintptr_t)(void*)TpSpend - (0x42E789 + 5));
    const uint8_t nop5[5] = {0x90, 0x90, 0x90, 0x90, 0x90};
    return JmpAt(0x425E00, (void*)MM6DX9_TpCastStub, 8) && Patch(0x42E789, call, 5) && Patch(0x42E642, nop5, 5);
}
//  FixAOEParalyzed (default 1): area spells (Fireball, Meteor Shower...) left paralyzed monsters unhurt. MM6's blast
//  (0x430CD9) asks 0x409170 whether a monster can be hit, and that also says no for a paralyzed one; here it says no
//  only for one that is dying, dead, gone or turned to stone.
static int __attribute__((thiscall)) AoeCanHit(void* m) {
    const uint8_t* p = (const uint8_t*)m; int16_t st = *(const int16_t*)(p + 0xA0);
    if (st == 4 || st == 5 || st == 11) return 0;
    if (*(const int64_t*)(p + 0x114) > 0) return 0;                      // (Stoned - spell buff 5)
    return 1;
}
static bool FixAOEParalyzed() {
    if (!Ini("FixAOEParalyzed", 1)) return false;
    const uint8_t want[11] = {0x8D, 0x8B, 0x7E, 0xFF, 0xFF, 0xFF, 0xE8, 0x92, 0x84, 0xFD, 0xFF};
    if (IsBadReadPtr((void*)0x430CD3, 11) || memcmp((void*)0x430CD3, want, 11) || *(uint32_t*)0x409170 != 0x0118818B) return false;
    uint8_t call[5]; call[0] = 0xE8; *(int32_t*)(call + 1) = (int32_t)((uintptr_t)(void*)AoeCanHit - (0x430CD9 + 5));
    return Patch(0x430CD9, call, 5);
}
//  FixRecoveryEnchant (default 1): the "of Recovery" enchantment (Spcitems.txt bonus 17) did nothing - MM6 never asks
//  for it. Now every recovery a player is given (MM6's 0x482C80, the one place recovery is set: attacks, spells, being
//  hit) is IncreaseRecoveryRateStrength % shorter (default 10) while an unbroken "of Recovery" item is worn.
extern "C" int MM6DX9_RecovAdj(const uint8_t* pl, int d) {
    static int str = -1; if (str < 0) { str = Ini("IncreaseRecoveryRateStrength", 10); if (str > 100) str = 100; }
    if (d <= 0 || !str) return d;
    for (int slot = 0; slot < 16; slot++) {
        int idx = *(const int32_t*)(pl + 0x1428 + slot * 4); if (idx <= 0 || idx > 138) continue;
        const uint8_t* it = pl + 0x144 + (idx - 1) * 0x1C;
        if (*(const int32_t*)(it + 0xC) == 17 && !(*(const uint32_t*)(it + 0x14) & 2)) return d * (100 - str) / 100;
    }
    return d;
}
extern "C" void MM6DX9_RecovStub();
asm(".globl _MM6DX9_RecovStub\n"
    "_MM6DX9_RecovStub:\n"
    "  pushl %ecx\n"
    "  pushl 8(%esp)\n"                      // (the recovery)
    "  pushl %ecx\n"                         // (the player)
    "  call _MM6DX9_RecovAdj\n"
    "  addl $8, %esp\n"
    "  popl %ecx\n"
    "  movl %eax, 4(%esp)\n"
    "  testl %eax, %eax\n"                   // (MM6's own: mov eax,[esp+4]; test eax,eax)
    "  pushl $0x482C86\n"
    "  ret\n");
static bool FixRecoveryEnchant() {
    if (!Ini("FixRecoveryEnchant", 1)) return false;
    const uint8_t want[8] = {0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0, 0x7D, 0x02};
    if (IsBadReadPtr((void*)0x482C80, 8) || memcmp((void*)0x482C80, want, 8)) return false;
    return JmpAt(0x482C80, (void*)MM6DX9_RecovStub, 6);
}

//  FixInactivePlayersActing (default 1): a character still recovering (or picked by clicking its portrait while it
//  was) could attack - MM6's attack key (message 0x17, 0x42C4FB) only asks whether anyone is selected. Now, if the
//  selected one is still recovering, the next ready character is selected (MM6's own 0x487780) and attacks; if no one
//  is ready, nothing happens. Turn-based mode is left as MM6 has it (it picks who acts itself).
extern "C" void MM6DX9_AttackStub();
asm(".globl _MM6DX9_AttackStub\n"
    "_MM6DX9_AttackStub:\n"
    "  cmpl $0, 0x908E30\n"
    "  jne 2f\n"
    "  movl 0x4D50E8, %eax\n"
    "  movl 0x944C64(,%eax,4), %eax\n"
    "  testl %eax, %eax\n"
    "  jz 3f\n"
    "  cmpw $0, 0x137C(%eax)\n"
    "  je 2f\n"
    "  movl $0x908C70, %ecx\n"
    "  movl $0x487780, %eax\n"
    "  call *%eax\n"
    "  testl %eax, %eax\n"
    "  jz 3f\n"
    "  movl %eax, 0x4D50E8\n"
    "2:\n"
    "  xorl %ecx, %ecx\n"                    // (MM6's own: the attack)
    "  movl $0x429EC0, %eax\n"
    "  call *%eax\n"
    "3:\n"
    "  pushl $0x42F505\n"
    "  ret\n");
static bool FixInactiveAttack() {
    if (!Ini("FixInactivePlayersActing", 1)) return false;
    const uint8_t want[12] = {0x33, 0xC9, 0xE8, 0xBE, 0xD9, 0xFF, 0xFF, 0xE9, 0xFE, 0x2F, 0x00, 0x00};
    if (IsBadReadPtr((void*)0x42C4FB, 12) || memcmp((void*)0x42C4FB, want, 12)) return false;
    return JmpAt(0x42C4FB, (void*)MM6DX9_AttackStub, 7);
}
//  FixInfiniteScrolls (default 1): a character still recovering could read scroll after scroll - MM6's scroll use
//  (0x4596E8) only asks whether the reader's condition lets it act (0x4876E0), not whether it has recovered. Now a
//  recovering reader is refused with MM6's own "can't" sound (0x459EE5), the scroll staying on the cursor. Turn-based
//  mode is left as MM6 has it.
extern "C" void MM6DX9_ScrollStub();
asm(".globl _MM6DX9_ScrollStub\n"
    "_MM6DX9_ScrollStub:\n"
    "  cmpl $0, 0x908E30\n"
    "  jne 1f\n"
    "  cmpw $0, 0x137C(%esi)\n"
    "  je 1f\n"
    "  pushl $0x459EE5\n"
    "  ret\n"
    "1:\n"
    "  movl %esi, %ecx\n"                    // (MM6's own: can this one act?)
    "  movl $0x4876E0, %eax\n"
    "  call *%eax\n"
    "  pushl $0x4596EF\n"
    "  ret\n");
static bool FixScrolls() {
    if (!Ini("FixInfiniteScrolls", 1)) return false;
    const uint8_t want[15] = {0x8B, 0xCE, 0xE8, 0xF1, 0xDF, 0x02, 0x00, 0x85, 0xC0, 0x0F, 0x84, 0xBB, 0x03, 0x00, 0x00};
    const uint8_t snd[4] = {0x6A, 0x00, 0x6A, 0x00};
    if (IsBadReadPtr((void*)0x4596E8, 15) || memcmp((void*)0x4596E8, want, 15) || memcmp((void*)0x459EE5, snd, 4) ||
        *(uint32_t*)0x459EFF != 0x5B5D5E5F) return false;
    return JmpAt(0x4596E8, (void*)MM6DX9_ScrollStub, 7);
}
//  FixQuickSpellCost (default 1): the Quick Spell key checked the spell points against the wrong school's mastery for
//  the last spell of each school (Incinerate, Starburst, Lloyd's Beacon, Mass Distortion, Resurrection, Telekinesis,
//  Power Cure, Divine Intervention, Dark Containment) - MM6 (0x42B18D) worked out the school as spell / 11 instead of
//  (spell - 1) / 11, so it read the next school's skill: the key could refuse a spell the character had the points
//  for, or try one it hadn't. Now the school is the spell's own.
extern "C" void MM6DX9_QuickSpellStub();
asm(".globl _MM6DX9_QuickSpellStub\n"
    "_MM6DX9_QuickSpellStub:\n"
    "  movzbl %bl, %ecx\n"                   // (the quick spell, 1 - 99)
    "  leal -1(%ecx), %eax\n"
    "  pushl %ecx\n"
    "  xorl %edx, %edx\n"
    "  movl $11, %ecx\n"
    "  divl %ecx\n"
    "  popl %ecx\n"
    "  leal 0xC(%eax), %edx\n"               // (its school's skill: 12 = Fire ...)
    "  testb %bl, %bl\n"
    "  pushl $0x42B1A4\n"
    "  ret\n");
static bool FixQuickSpell() {
    if (!Ini("FixQuickSpellCost", 1)) return false;
    const uint8_t want[23] = {0x8B, 0xCB, 0x81, 0xE1, 0xFF, 0x00, 0x00, 0x00, 0xF7, 0xE9, 0xD1, 0xFA, 0x8B, 0xC2,
                              0xC1, 0xE8, 0x1F, 0x84, 0xDB, 0x8D, 0x54, 0x02, 0x0C};
    if (IsBadReadPtr((void*)0x42B18D, 25) || memcmp((void*)0x42B18D, want, 23) || *(uint16_t*)0x42B1A4 != 0x840F) return false;
    return JmpAt(0x42B18D, (void*)MM6DX9_QuickSpellStub, 8);
}
//  FixParalyze (default 1): Paralyze did nothing when cast by monsters. Two holes in MM6.exe: a monster's spell switch
//  (0x43EC4A, table 0x43F9F0) sends spell 86 to "do nothing", and when the spell's object (8080) hits a character,
//  MM6 only knows what to do with it against a monster (0x45D7A2). Now a monster casts it as the projectile every other
//  bolt spell is (the case spell 4 uses), and a character it hits gets MM6's own monster-paralyze effect (DoBadThing
//  0x480010, thing 12 - with its own chance to resist).
extern "C" void MM6DX9_ParaStub();
asm(".globl _MM6DX9_ParaStub\n"
    "_MM6DX9_ParaStub:\n"
    "  cmpl $4, %edx\n"                      // (a character hit)
    "  jne 1f\n"
    "  cmpw $0x1F90, %cx\n"                  // (by Paralyze)
    "  jne 1f\n"
    "  pushal\n"
    "  movl %edi, %eax\n"
    "  sarl $3, %eax\n"
    "  cmpl $3, %eax\n"
    "  ja 2f\n"
    "  movl 0x944C68(,%eax,4), %ecx\n"
    "  testl %ecx, %ecx\n"
    "  jz 2f\n"
    "  pushl $12\n"
    "  movl $0x480010, %eax\n"
    "  call *%eax\n"
    "2:\n"
    "  popal\n"
    "1:\n"
    "  movl $1, 0x1C(%esp)\n"                // (MM6's own instructions)
    "  cmpl $3, %edx\n"
    "  jne 3f\n"
    "  pushl $0x45D7B3\n"
    "  ret\n"
    "3:\n"
    "  pushl $0x45C760\n"
    "  ret\n");
static bool FixParalyze() {
    if (!Ini("FixParalyze", 1)) return false;
    const uint8_t want[17] = {0x83, 0xFA, 0x03, 0xC7, 0x44, 0x24, 0x1C, 0x01, 0x00, 0x00, 0x00, 0x0F, 0x85, 0xAD, 0xEF, 0xFF, 0xFF};
    if (IsBadReadPtr((void*)0x45D7A2, 17) || memcmp((void*)0x45D7A2, want, 17) || *(uint16_t*)0x45D796 != 0x1F90 /* (9.32: was read one byte off - the fix never went in) */) return false;
    uint8_t* tab = (uint8_t*)0x43F9F0;                                    // (index spell - 2)
    if (tab[84] != 11 || tab[2] != 1 || *(uint32_t*)(0x43F9C0 + 4) != 0x43ECD8) return false;
    if (*(uint32_t*)0x48199B != 0x00A0C481) return false;                 // (DoBadThing ends add esp,0xA0 / ret 4)
    const uint8_t one = 1;
    return Patch((uintptr_t)(tab + 84), &one, 1) && JmpAt(0x45D7A2, (void*)MM6DX9_ParaStub, 5);
}
//  FixFingerOfDeath (default 1): a monster killed by Finger of Death gave no experience. Its kill (0x45D659) calls
//  MM6's monster death (0x403050) directly, skipping the experience every other kill gets (0x431A7D: the monster's
//  Monsters.txt experience, 0x56C1C0 + 0x48 per kind, given by AddKillExp 0x421520). Now, when a character's Finger of
//  Death kills, that experience is given first, the same way.
extern "C" void MM6DX9_FodStub();
asm(".globl _MM6DX9_FodStub\n"
    "_MM6DX9_FodStub:\n"
    "  movl 0x4C(%esi), %eax\n"              // (who cast it)
    "  andl $7, %eax\n"
    "  cmpl $4, %eax\n"
    "  jne 1f\n"
    "  pushl %edi\n"
    "  imull $0x224, %edi, %eax\n"
    "  movzbl 0x56F4AC(%eax), %eax\n"        // (the monster's kind, +0x34)
    "  leal (%eax,%eax,8), %eax\n"
    "  movl 0x56C1C0(,%eax,8), %ecx\n"
    "  movl $0x421520, %eax\n"
    "  call *%eax\n"
    "  popl %edi\n"
    "1:\n"
    "  movl %edi, %ecx\n"                    // (MM6's own: the monster dies)
    "  movl $0x403050, %eax\n"
    "  call *%eax\n"
    "  pushl $0x45D6B0\n"
    "  ret\n");
static bool FixFingerOfDeath() {
    if (!Ini("FixFingerOfDeath", 1)) return false;
    const uint8_t want[9] = {0x8B, 0xCF, 0xE8, 0xF0, 0x59, 0xFA, 0xFF, 0xEB, 0x4E};
    const uint8_t exp[9] = {0x8A, 0x46, 0x34, 0x8D, 0x04, 0xC0, 0x8B, 0x0C, 0xC5};   // (0x431A7F: MM6's own lookup)
    if (IsBadReadPtr((void*)0x45D659, 9) || memcmp((void*)0x45D659, want, 9) || memcmp((void*)0x431A7F, exp, 9) ||
        *(uint32_t*)0x431A88 != 0x0056C1C0) return false;
    return JmpAt(0x45D659, (void*)MM6DX9_FodStub, 7);
}
//  FixEnchantResist (default 1): a weapon's elemental enchantment (of Cold / Frost / Ice, of Sparks / Lightning /
//  Thunderbolts, of Fire / Flame / Infernos, of Poison / Venom / Acid, of the Dragon) took its damage straight off
//  the monster's hit points - a fire-proof monster burned like any other. MM6 does it in two switches, melee (0x431032)
//  and arrows (0x431631), each case taking the damage off HP and noting its effect (5 cold, 6 electricity, 7 poison,
//  8 fire). Now the hit points before the switch are kept, and after it (0x431237 / 0x431826) the damage the
//  enchantment did is given back and dealt again through MM6's own CalcDamageToMonster (0x421DC0) with its element -
//  the monster's resistance (or immunity) to it counts.
extern "C" { int32_t MM6DX9_encHP = 0, MM6DX9_encN = 0, MM6DX9_encOn = 0;
             void MM6DX9_EncMeleeA(); void MM6DX9_EncMeleeB(); void MM6DX9_EncArrowA(); void MM6DX9_EncArrowB(); }
typedef int (__attribute__((thiscall)) *CalcDmgMon_t)(void*, void*, int, int);
extern "C" void MM6DX9_EncAfter(uint8_t* mon, int n, const int32_t* end) {
    MM6DX9_encOn = 0;
    if (n <= MM6DX9_encN || n > 8) return;
    int kind; switch (end[-1]) { case 5: kind = 4; break; case 6: kind = 3; break; case 7: kind = 5; break; case 8: kind = 2; break; default: return; }
    int hp = *(int16_t*)(mon + 0x28), d = MM6DX9_encHP - hp;
    if (d <= 0) return;
    int r = ((CalcDmgMon_t)0x421DC0)((void*)0x4D51D8, mon, kind, d);
    if (r < 0) r = 0;
    *(int16_t*)(mon + 0x28) = (int16_t)(MM6DX9_encHP - r);
}
asm(".globl _MM6DX9_EncMeleeA\n"
    "_MM6DX9_EncMeleeA:\n"
    "  movswl 0x28(%esi), %eax\n"
    "  movl %eax, _MM6DX9_encHP\n"
    "  movl %ebp, _MM6DX9_encN\n"             // (effects noted so far)
    "  movl $1, _MM6DX9_encOn\n"
    "  movl 0x134(%ecx), %eax\n"              // (MM6's own: the enchantment)
    "  pushl $0x431038\n"
    "  ret\n"
    ".globl _MM6DX9_EncMeleeB\n"
    "_MM6DX9_EncMeleeB:\n"
    "  cmpl $0, _MM6DX9_encOn\n"
    "  je 1f\n"
    "  pushal\n"
    "  pushl %edi\n  pushl %ebp\n  pushl %esi\n"
    "  call _MM6DX9_EncAfter\n"
    "  addl $12, %esp\n"
    "  popal\n"
    "1:\n"
    "  movl 0x1C(%esp), %ecx\n  movl 0x24(%esp), %eax\n"    // (MM6's own)
    "  pushl $0x43123F\n"
    "  ret\n"
    ".globl _MM6DX9_EncArrowA\n"
    "_MM6DX9_EncArrowA:\n"
    "  movswl 0x28(%esi), %eax\n"
    "  movl %eax, _MM6DX9_encHP\n"
    "  movl %edi, _MM6DX9_encN\n"
    "  movl $1, _MM6DX9_encOn\n"
    "  movl 0x30(%ebp), %ebp\n  leal -4(%ebp), %eax\n"      // (MM6's own)
    "  pushl $0x431637\n"
    "  ret\n"
    ".globl _MM6DX9_EncArrowB\n"
    "_MM6DX9_EncArrowB:\n"
    "  cmpl $0, _MM6DX9_encOn\n"
    "  je 1f\n"
    "  leal 0x2C(%esp,%edi,4), %eax\n"        // (just past the last noted effect)
    "  pushal\n"
    "  pushl %eax\n  pushl %edi\n  pushl %esi\n"
    "  call _MM6DX9_EncAfter\n"
    "  addl $12, %esp\n"
    "  popal\n"
    "1:\n"
    "  movl 0x14(%esp), %eax\n  testl %eax, %eax\n"         // (MM6's own)
    "  pushl $0x43182C\n"
    "  ret\n");
static bool FixEnchantResist() {
    if (!Ini("FixEnchantResist", 1)) return false;
    const uint8_t ma[6] = {0x8B, 0x81, 0x34, 0x01, 0x00, 0x00}, mb[8] = {0x8B, 0x4C, 0x24, 0x1C, 0x8B, 0x44, 0x24, 0x24},
                  aa[6] = {0x8B, 0x6D, 0x30, 0x8D, 0x45, 0xFC}, ab[8] = {0x8B, 0x44, 0x24, 0x14, 0x85, 0xC0, 0x0F, 0x84},
                  sub[6] = {0x2B, 0xC2, 0x66, 0x01, 0x46, 0x28};
    if (IsBadReadPtr((void*)0x431032, 8) || memcmp((void*)0x431032, ma, 6) || memcmp((void*)0x431237, mb, 8) ||
        memcmp((void*)0x431631, aa, 6) || memcmp((void*)0x431826, ab, 8) || memcmp((void*)0x431231, sub, 6) ||
        memcmp((void*)0x431820, sub, 6) || *(uint8_t*)0x421DC0 == 0xE9) return false;
    return JmpAt(0x431032, (void*)MM6DX9_EncMeleeA, 6) && JmpAt(0x431237, (void*)MM6DX9_EncMeleeB, 8) &&
           JmpAt(0x431631, (void*)MM6DX9_EncArrowA, 6) && JmpAt(0x431826, (void*)MM6DX9_EncArrowB, 6);
}
//  FixEvtNoPlayer (default 1): with no character ready, an event (a fountain, a well, a barrel...) used a random
//  character - but MM6 picked a new one for every command (Compare 0x43D12B, Set 0x43D238, Add 0x43D320, Subtract
//  0x43D408). A fountain asked one character whether it had drunk and gave the drink, and its "has drunk" mark, to
//  another - so it could be drunk from over and over. Now one random character is picked per event (the pick holds for
//  the commands that follow it within half a second, the time an event takes to run).
extern "C" int MM6DX9_EvtRand() {
    static int pick = 0; static DWORD at = 0;
    DWORD now = GetTickCount();
    if (!at || now - at > 500) pick = ((int (*)())0x4AE22B)();
    at = now ? now : 1;
    return pick;
}
static bool FixEvtNoPlayer() {
    if (!Ini("FixEvtNoPlayer", 1)) return false;
    const uintptr_t at[4] = {0x43D12B, 0x43D238, 0x43D320, 0x43D408};
    for (uintptr_t a : at)
        if (IsBadReadPtr((void*)a, 10) || *(uint8_t*)a != 0xE8 || a + 5 + *(int32_t*)(a + 1) != 0x4AE22B ||
            *(uint32_t*)(a + 5) != 0x00000325) return false;
    for (uintptr_t a : at) {
        uint8_t call[5]; call[0] = 0xE8; *(int32_t*)(call + 1) = (int32_t)((uintptr_t)(void*)MM6DX9_EvtRand - (a + 5));
        if (!Patch(a, call, 5)) return false;
    }
    return true;
}
//  FixChestNoPlayer (default 1): with every character still recovering, chests couldn't be opened - MM6's chest open
//  (0x41E4F0, called from the event command at 0x43DD23) gives up when no character is selected. Now the first
//  character whose condition lets it act is selected first (as if its portrait were clicked - it can't attack or read
//  scrolls until it has recovered, v9.12 / v9.13), then the chest opens as usual: that character takes the items and
//  faces any trap.
typedef int (__attribute__((thiscall)) *PlFn_t)(void*);
typedef int (__attribute__((thiscall)) *ChestOpen_t)(int);
static int __attribute__((thiscall)) ChestWrap(int chest) {
    if (*(volatile uint32_t*)0x4D50E8 == 0)
        for (int i = 1; i <= 4; i++) {
            void* pl = *(void**)(0x944C64 + i * 4);
            if (pl && ((PlFn_t)0x4876E0)(pl)) { *(volatile uint32_t*)0x4D50E8 = i; Log("chest: no one ready - player %d opens it", i); break; }
        }
    return ((ChestOpen_t)0x41E4F0)(chest);
}
static bool FixChestNoPlayer() {
    if (!Ini("FixChestNoPlayer", 1)) return false;
    const uint8_t want[5] = {0xE8, 0xC8, 0x07, 0xFE, 0xFF}, fn[8] = {0x83, 0xEC, 0x34, 0xA1, 0xC8, 0x45, 0x4D, 0x00};
    if (IsBadReadPtr((void*)0x43DD23, 5) || memcmp((void*)0x43DD23, want, 5) || memcmp((void*)0x41E4F0, fn, 8) ||
        *(uint32_t*)0x41E540 != 0x004D50E8) return false;
    uint8_t call[5]; call[0] = 0xE8; *(int32_t*)(call + 1) = (int32_t)((uintptr_t)(void*)ChestWrap - (0x43DD23 + 5));
    return Patch(0x43DD23, call, 5);
}
//  FixHitSwitch (default 1): a character hit by a monster lost the selection to the next character even when its
//  Endurance took the hit recovery away completely. MM6's recovery setter (0x482C80) picks the next ready character
//  whenever the one it is given is selected, recovering or not (0x482C9E). Now the selection only moves on if the
//  character is actually recovering.
extern "C" void MM6DX9_HitSwStub();
asm(".globl _MM6DX9_HitSwStub\n"
    "_MM6DX9_HitSwStub:\n"
    "  cmpw $0, 0x137C(%ecx)\n"
    "  je 1f\n"
    "  movl 0x4D50E8, %eax\n"               // (MM6's own: is it the selected one?)
    "  cmpl %ecx, 0x944C64(,%eax,4)\n"
    "  jne 1f\n"
    "  pushl $0x482CAC\n"
    "  ret\n"
    "1:\n"
    "  pushl $0x482CBB\n"
    "  ret\n");
static bool FixHitSwitch() {
    if (!Ini("FixHitSwitch", 1)) return false;
    const uint8_t want[14] = {0xA1, 0xE8, 0x50, 0x4D, 0x00, 0x39, 0x0C, 0x85, 0x64, 0x4C, 0x94, 0x00, 0x75, 0x0F};
    if (IsBadReadPtr((void*)0x482C9E, 14) || memcmp((void*)0x482C9E, want, 14) || *(uint8_t*)0x482CBB != 0xB8) return false;
    return JmpAt(0x482C9E, (void*)MM6DX9_HitSwStub, 5);
}

//  FixSmackVolume (default 1): videos (Smacker .smk) played at full loudness whatever the Sound volume was set to -
//  MM6 never tells Smacker a volume. Now every video MM6 opens (SmackOpen, IAT 0x4B92C0) gets the Sound volume
//  (0x6107E3, 0 - 9) through Smacker's own SmackVolumePan.
typedef void* (WINAPI* SmackOpen_t)(const char*, unsigned, int);
typedef void (WINAPI* SmackVolPan_t)(void*, unsigned, unsigned, unsigned);
static SmackOpen_t smkOpen; static SmackVolPan_t smkVol;
static void* WINAPI SmkOpen(const char* name, unsigned flags, int extra) {
    void* smk = smkOpen(name, flags, extra);
    if (smk && smkVol) {
        int v = *(volatile int32_t*)0x6107E3; if (v < 0) v = 0; if (v > 9) v = 9;
        smkVol(smk, 0xFE000, (unsigned)(v * 32768 / 9), 32768);
    }
    return smk;
}
static bool FixSmackVolume() {
    if (!Ini("FixSmackVolume", 1)) return false;
    HMODULE h = GetModuleHandleA("smackw32.dll");
    if (!h) return false;
    smkVol = (SmackVolPan_t)GetProcAddress(h, "_SmackVolumePan@16");
    void* cur = *(void**)0x4B92C0;
    if (!smkVol || cur != (void*)GetProcAddress(h, "_SmackOpen@12")) return false;
    return SetIat(0x4B92C0, (void*)SmkOpen, (void**)&smkOpen);
}
//  FixTownPortalPause (default 1): the game ran on while the Town Portal town list was open - monsters kept
//  attacking. Now opening it (message 0xC3, 0x42F138) pauses the game logic with MM6's own PauseTime (0x420DB0 on
//  0x4D5180), if it wasn't paused already, and closing that window (MM6's window close 0x4190D0, window id 0xC3 at
//  +0x1C) resumes it (0x420DF0).
extern "C" { int32_t MM6DX9_encPaused = 0; }
extern "C" void MM6DX9_OnWinClose(const uint8_t* win);
extern "C" { int32_t MM6DX9_tpPaused = 0; void MM6DX9_TpOpenStub(); void MM6DX9_WinCloseStub(); void MM6DX9_TpPickStub(); }
asm(".globl _MM6DX9_TpOpenStub\n"
    "_MM6DX9_TpOpenStub:\n"
    "  cmpl $0, 0x4D5184\n"                 // (already paused)
    "  jne 1f\n"
    "  pushal\n"
    "  movl $0x4D5180, %ecx\n"
    "  movl $0x420DB0, %eax\n"
    "  call *%eax\n"
    "  popal\n"
    "  movl $1, _MM6DX9_tpPaused\n"
    "1:\n"
    "  pushl $0xC3\n"                       // (MM6's own: push 0xC3; jmp 0x42DFE3)
    "  pushl $0x42DFE3\n"
    "  ret\n"
    ".globl _MM6DX9_WinCloseStub\n"
    "_MM6DX9_WinCloseStub:\n"
    "  pushal\n"
    "  pushl %ecx\n"
    "  call _MM6DX9_OnWinClose\n"
    "  addl $4, %esp\n"
    "  popal\n"
    "  pushl %ebx\n  pushl %ebp\n  movl %ecx, %ebx\n  xorl %ebp, %ebp\n"      // (MM6's own)
    "  pushl $0x4190D6\n"
    "  ret\n"
    ".globl _MM6DX9_TpPickStub\n"           // (a town picked, 0x42E5E3: resume now too, whatever closes the list later)
    "_MM6DX9_TpPickStub:\n"
    "  cmpl $0, _MM6DX9_tpPaused\n"
    "  je 1f\n"
    "  movl $0, _MM6DX9_tpPaused\n"
    "  pushal\n"
    "  movl $0x4D5180, %ecx\n"
    "  movl $0x420DF0, %eax\n"
    "  call *%eax\n"
    "  popal\n"
    "1:\n"
    "  movl 0x10(%esp), %eax\n  cmpl $5, %eax\n"           // (MM6's own)
    "  pushl $0x42E5EA\n"
    "  ret\n");
extern "C" void MM6DX9_OnWinClose(const uint8_t* win) {
    if (!win) return;
    bool resume = false;
    if (MM6DX9_tpPaused && *(const int32_t*)(win + 0x1C) == 0xC3) { MM6DX9_tpPaused = 0; resume = true; }
    if (MM6DX9_encPaused && (*(const int32_t*)(win + 0x18) == 31 || *(volatile int32_t*)0x4BCDD8 != 0x67)) { MM6DX9_encPaused = 0; resume = true; }
    if (resume) ((void (__attribute__((thiscall)) *)(void*))0x420DF0)((void*)0x4D5180);
}
static bool winCloseHooked = false;
static bool HookWinClose() {
    if (winCloseHooked) return true;
    const uint8_t b[6] = {0x53, 0x55, 0x8B, 0xD9, 0x33, 0xED}, pz[6] = {0x56, 0x8B, 0xF1, 0x57, 0x33, 0xFF}, wid[6] = {0x89, 0x5E, 0x1C, 0x89, 0x4E, 0x18};
    if (IsBadReadPtr((void*)0x4190D0, 6) || memcmp((void*)0x4190D0, b, 6) || memcmp((void*)0x420DB0, pz, 6) ||
        memcmp((void*)0x420DF0, pz, 6) || memcmp((void*)0x4193C7, wid, 6)) return false;
    return winCloseHooked = JmpAt(0x4190D0, (void*)MM6DX9_WinCloseStub, 6);
}
static bool FixTownPortalPause() {
    if (!Ini("FixTownPortalPause", 1)) return false;
    const uint8_t a[10] = {0x68, 0xC3, 0x00, 0x00, 0x00, 0xE9, 0xA1, 0xEE, 0xFF, 0xFF}, b[6] = {0x53, 0x55, 0x8B, 0xD9, 0x33, 0xED}, wid[3] = {0x89, 0x5E, 0x1C},
                  pz[6] = {0x56, 0x8B, 0xF1, 0x57, 0x33, 0xFF};
    if (IsBadReadPtr((void*)0x42F138, 10) || memcmp((void*)0x42F138, a, 10) || memcmp((void*)0x4190D0, b, 6) ||
        memcmp((void*)0x420DB0, pz, 6) || memcmp((void*)0x420DF0, pz, 6) || memcmp((void*)0x4193C7, wid, 3)) return false;
    const uint8_t pk[7] = {0x8B, 0x44, 0x24, 0x10, 0x83, 0xF8, 0x05};
    if (memcmp((void*)0x42E5E3, pk, 7)) return false;
    return JmpAt(0x42F138, (void*)MM6DX9_TpOpenStub, 5) && HookWinClose() && JmpAt(0x42E5E3, (void*)MM6DX9_TpPickStub, 7);
}
//  FixDualWeaponsRecovery (default 1): a character with a weapon in the second hand recovered much slower than with one
//  weapon - MM6's attack delay (0x481A80) takes the slower of the two weapons, and then (0x481C6A) also adds the
//  second-hand item's recovery as if it were a shield's, which it only zeroes or halves for a shield (0x481C79: jne
//  past that). Now a second-hand weapon adds nothing there (it goes to MM6's own "xor ebp,ebp" at 0x481C80) - the
//  delay is the slower weapon's, as dual wielding was meant to work. Shields are unchanged.
static bool FixDualWield() {
    if (!Ini("FixDualWeaponsRecovery", 1)) return false;
    const uint8_t want[11] = {0x80, 0xB8, 0x28, 0x0C, 0x56, 0x00, 0x04, 0x75, 0x17, 0xF6, 0xC1};
    const uint8_t zero[4] = {0x33, 0xED, 0xEB, 0x0E};
    if (IsBadReadPtr((void*)0x481C72, 11) || memcmp((void*)0x481C72, want, 11) || memcmp((void*)0x481C80, zero, 4)) return false;
    const uint8_t rel = 0x05;
    return Patch(0x481C7A, &rel, 1);
}

//  FixWeaponNPCDelay (default 1): the Armsmaster (+2) and Weaponsmaster (+3) followers raise weapon skills (MM6's own
//  0x483930 adds them), but the attack delay (0x481E1B) took the weapon skill without them, so they didn't speed up
//  attacks. Now the same bonus is added there.
extern "C" int MM6DX9_WeaponNPC(int skill) {
    typedef int (__attribute__((thiscall)) *HasNPC_t)(int);
    if (((HasNPC_t)0x467F30)(0xF)) skill += 2;
    if (((HasNPC_t)0x467F30)(0x10)) skill += 3;
    return skill;
}
extern "C" void MM6DX9_WeaponNPCStub();
asm(".globl _MM6DX9_WeaponNPCStub\n"
    "_MM6DX9_WeaponNPCStub:\n"
    "  andl $0x3F, %eax\n"
    "  pushl %ecx\n  pushl %edx\n"
    "  pushl %eax\n"
    "  call _MM6DX9_WeaponNPC\n"
    "  addl $4, %esp\n"
    "  popl %edx\n  popl %ecx\n"
    "  movl %eax, %edi\n"                    // (MM6's own: the skill into edi)
    "  pushl $0x481E26\n"
    "  ret\n");
static bool FixWeaponNPCDelay() {
    if (!Ini("FixWeaponNPCDelay", 1)) return false;
    const uint8_t want[7] = {0x83, 0xE0, 0x3F, 0x8B, 0xF8, 0xEB, 0x04};
    const uint8_t npc[10] = {0xB9, 0x0F, 0x00, 0x00, 0x00, 0x89, 0x5C, 0x24, 0x10, 0x33};
    if (IsBadReadPtr((void*)0x481E1B, 7) || memcmp((void*)0x481E1B, want, 7) || memcmp((void*)0x483939, npc, 10)) return false;
    return JmpAt(0x481E1B, (void*)MM6DX9_WeaponNPCStub, 5);
}
//  FixStarburst (default 1): Starburst and Meteor Shower came down on the targeted monster however far away it was -
//  any monster the party could see. Now a monster farther than an arrow reaches (5120, the range MM6's own attack
//  uses to find a target, 0x42A01A) isn't used as the spot: the spell falls where MM6 puts it with no monster
//  targeted, in front of the party (Meteor 0x423D9C -> 0x423DDD, Starburst 0x424B16 -> 0x424B57).
extern "C" int MM6DX9_TooFar(int target) {
    const uint8_t* m = (const uint8_t*)(0x56F478 + (target >> 3) * 0x224);
    double dx = *(const int16_t*)(m + 0x7E) - *(const int32_t*)0x908C98, dy = *(const int16_t*)(m + 0x80) - *(const int32_t*)0x908C9C,
           dz = *(const int16_t*)(m + 0x82) - *(const int32_t*)0x908CA0;
    return dx * dx + dy * dy + dz * dz > 5120.0 * 5120.0;
}
extern "C" void MM6DX9_MeteorStub(); extern "C" void MM6DX9_StarburstStub();
#define FAR_STUB(name, on, off) \
    ".globl _" name "\n_" name ":\n" \
    "  movl %ecx, 0x30(%esp)\n" \
    "  cmpl $3, %ecx\n" \
    "  jne 2f\n" \
    "  pushl %eax\n  pushl %eax\n  call _MM6DX9_TooFar\n  addl $4, %esp\n  testl %eax, %eax\n  popl %eax\n" \
    "  jnz 3f\n" \
    "  pushl $" on "\n  ret\n" \
    "3:\n  movl $0, 0x30(%esp)\n" \
    "2:\n  pushl $" off "\n  ret\n"
asm(FAR_STUB("MM6DX9_MeteorStub", "0x423DA5", "0x423DDD") FAR_STUB("MM6DX9_StarburstStub", "0x424B1F", "0x424B57"));
static bool FixStarburst() {
    if (!Ini("FixStarburst", 1)) return false;
    const uint8_t m[9] = {0x83, 0xF9, 0x03, 0x89, 0x4C, 0x24, 0x30, 0x75, 0x38};
    if (IsBadReadPtr((void*)0x423D9C, 9) || memcmp((void*)0x423D9C, m, 9) || memcmp((void*)0x424B16, m, 9) ||
        *(uint32_t*)0x423DB8 != 0x0056F4F6 || *(uint32_t*)0x424B32 != 0x0056F4F6 || *(uint32_t*)0x42A01B != 0x1400) return false;
    return JmpAt(0x423D9C, (void*)MM6DX9_MeteorStub, 5) && JmpAt(0x424B16, (void*)MM6DX9_StarburstStub, 5);
}

//  FixMovieSkip (default 1): the ending movies, and the intro on the first start, couldn't be skipped - MM6's Esc
//  (0x430249) does nothing until an options bit (0x6107D8 & 0x4000) is set, which happens only later. Now Esc also
//  works while a movie is playing (0x9DE364, MM6's playing movie), so it ends the movie as it does after that bit.
extern "C" void MM6DX9_EscStub();
asm(".globl _MM6DX9_EscStub\n"
    "_MM6DX9_EscStub:\n"
    "  movl 0x6107D8, %eax\n"
    "  testb $0x40, %ah\n"
    "  jnz 1f\n"
    "  cmpl $0, 0x9DE364\n"
    "  jne 1f\n"
    "  pushl $0x43058A\n"
    "  ret\n"
    "1:\n"
    "  pushl $0x430257\n"
    "  ret\n");
static bool FixMovieSkip() {
    if (!Ini("FixMovieSkip", 1)) return false;
    const uint8_t want[14] = {0xA1, 0xD8, 0x07, 0x61, 0x00, 0xF6, 0xC4, 0x40, 0x0F, 0x84, 0x33, 0x03, 0x00, 0x00};
    const uint8_t set[5] = {0xA3, 0x38, 0xE3, 0x9D, 0x00};
    if (IsBadReadPtr((void*)0x430249, 24) || memcmp((void*)0x430249, want, 14) || memcmp((void*)0x43025C, set, 5) ||
        *(uint32_t*)0x4A5A62 != 0x009DE338) return false;
    return JmpAt(0x430249, (void*)MM6DX9_EscStub, 8);
}
//  FixShopNoPlayer (default 1): clicking in a shop's identify / repair / sell screen with no character selected made
//  MM6 (0x4A4CA0) read the player pointer for "character 0", past the start of its list (0x944C64[0]), and use it.
//  Now that click does nothing until a character is selected.
// 9.54 FixDeadPlayerIdentifyItem (1 by default): an asleep, paralyzed, unconscious, dead, stoned or eradicated
//  character could identify and repair items in shops (house screens 4 and 5 - 0x9DDD8C). Not any more: the click
//  does nothing for them (conditions: int64 each at +0x1380 of the character, 0x944C64 the four).
extern "C" int __cdecl MM6DX9_ShopActor() {
    static int on = -1; if (on < 0) on = Ini("FixDeadPlayerIdentifyItem", 1); if (!on) return 1;
    int hs = *(volatile int32_t*)0x9DDD8C; if (hs != 4 && hs != 5) return 1;
    int cur = *(volatile int32_t*)0x4D50E8; if (cur < 1 || cur > 4) return 1;
    const uint8_t* pl = *(const uint8_t**)(uintptr_t)(0x944C64 + cur * 4); if (!pl || IsBadReadPtr(pl, 0x1400)) return 1;
    for (int c : {2, 12, 13, 14, 15, 16}) if (*(const int64_t*)(pl + 0x1380 + c * 8)) return 0;
    return 1;
}
extern "C" void MM6DX9_ShopStub();
asm(".globl _MM6DX9_ShopStub\n"
    "_MM6DX9_ShopStub:\n"
    "  movl 0x4D50E8, %eax\n"
    "  testl %eax, %eax\n"
    "  jnz 1f\n"
    "  ret\n"
    "1:\n"
    "  pushl %ecx\n  pushl %edx\n  call _MM6DX9_ShopActor\n  popl %edx\n  popl %ecx\n"
    "  testl %eax, %eax\n  jnz 2f\n  ret\n2:\n"
    "  pushl $0x4A4CA5\n"
    "  ret\n");
static bool FixShopNoPlayer() {
    if (!Ini("FixShopNoPlayer", 1)) return false;
    const uint8_t want[12] = {0xA1, 0xE8, 0x50, 0x4D, 0x00, 0x83, 0xEC, 0x68, 0x53, 0x55, 0x8B, 0x2C};
    if (IsBadReadPtr((void*)0x4A4CA0, 12) || memcmp((void*)0x4A4CA0, want, 12) || *(uint8_t*)0x4A4CC9 != 0xC3) return false;
    return JmpAt(0x4A4CA0, (void*)MM6DX9_ShopStub, 5);
}
//  FixBuffTimeText (default 1): buff (and other) durations were written oddly - MM6's duration text (0x41A2F0) leaves
//  minutes out when there are days, but puts seconds in whenever there are no hours, so 1 day 5 minutes 30 seconds
//  read "1 day 30 seconds". Now seconds are left out when there are days too (0x41A4DA), as minutes are.
extern "C" void MM6DX9_TimeTextStub();
asm(".globl _MM6DX9_TimeTextStub\n"
    "_MM6DX9_TimeTextStub:\n"
    "  orl 0x30(%esp), %ebp\n"              // (MM6's own: hours)
    "  orl %ebx, %ebp\n"                    // (and days)
    "  jnz 1f\n"
    "  pushl $0x41A4E0\n"
    "  ret\n"
    "1:\n"
    "  pushl $0x41A538\n"
    "  ret\n");
static bool FixBuffTimeText() {
    if (!Ini("FixBuffTimeText", 1)) return false;
    const uint8_t want[6] = {0x0B, 0x6C, 0x24, 0x30, 0x75, 0x58}, days[4] = {0x85, 0xDB, 0x75, 0x58};
    if (IsBadReadPtr((void*)0x41A4DA, 6) || memcmp((void*)0x41A4DA, want, 6) || memcmp((void*)0x41A470, days, 4) ||
        *(uint32_t*)0x41A3B1 != 0x0056B914) return false;
    return JmpAt(0x41A4DA, (void*)MM6DX9_TimeTextStub, 6);
}
//  FixEnchantItemPause (default 1): the game ran on while the item screen of Enchant Item (and the other item spells)
//  was open. That window (type 31, MM6's window maker 0x419320 -> 0x4194E3) never paused, unlike its neighbour type 27
//  (0x4194B1, which calls PauseTime). Now opening it pauses the game logic (0x420DB0), if it wasn't paused, and
//  closing it (0x4190D0) resumes it.
extern "C" void MM6DX9_ItemSpellStub();
asm(".globl _MM6DX9_ItemSpellStub\n"
    "_MM6DX9_ItemSpellStub:\n"
    "  cmpl $0, 0x4D5184\n"
    "  jne 1f\n"
    "  pushal\n"
    "  movl $0x4D5180, %ecx\n"
    "  movl $0x420DB0, %eax\n"
    "  call *%eax\n"
    "  popal\n"
    "  movl $1, _MM6DX9_encPaused\n"
    "1:\n"
    "  pushl $0x4BD974\n"                   // (MM6's own)
    "  pushl $0x4194E8\n"
    "  ret\n");
static bool FixEnchantItemPause() {
    if (!Ini("FixEnchantItemPause", 1)) return false;
    const uint8_t want[10] = {0x68, 0x74, 0xD9, 0x4B, 0x00, 0xB9, 0x10, 0x61, 0x6A, 0x00};
    const uint8_t scr[5] = {0xB8, 0x67, 0x00, 0x00, 0x00};
    if (IsBadReadPtr((void*)0x4194E3, 10) || memcmp((void*)0x4194E3, want, 10) || memcmp((void*)0x41954F, scr, 5)) return false;
    if (!HookWinClose()) return false;
    return JmpAt(0x4194E3, (void*)MM6DX9_ItemSpellStub, 5);
}
//  FixRestWaitRecovery (default 1): waiting on the Rest screen (Wait 5 minutes / 1 hour / until dawn) moved the clock
//  but left every character's recovery where it was. MM6's wait (0x41D330) moves time in 6-minute steps with AddTime
//  (0x487980, minutes in ecx; calls at 0x41D345 and 0x41D40B), while recovery only runs down with the game's
//  real-time ticks, which stand still on the Rest screen. Now each step also takes the time waited off every
//  character's recovery. Recovery is kept in game-time ticks (MM6 sets it as the delay x 2.1333, 0x4B9318, and the
//  real-time countdown takes elapsed ticks off it), 256 to a game minute.
static void __attribute__((thiscall)) RestAddTime(int minutes) {
    ((void (__attribute__((thiscall)) *)(int))0x487980)(minutes);
    if (minutes <= 0) return;
    int d = minutes * 256;
    for (int i = 0; i < 4; i++) {
        uint16_t* r = (uint16_t*)(0x908F34 + i * 0x161C + 0x137C);
        *r = *r > d ? (uint16_t)(*r - d) : 0;
    }
}
static bool FixRestWaitRecovery() {
    if (!Ini("FixRestWaitRecovery", 1)) return false;
    const uintptr_t at[2] = {0x41D345, 0x41D40B};
    for (uintptr_t a : at)
        if (IsBadReadPtr((void*)a, 5) || *(uint8_t*)a != 0xE8 || a + 5 + *(int32_t*)(a + 1) != 0x487980) return false;
    if (*(uint32_t*)0x41D332 != 0x004CB684) return false;
    for (uintptr_t a : at) {
        uint8_t call[5]; call[0] = 0xE8; *(int32_t*)(call + 1) = (int32_t)((uintptr_t)(void*)RestAddTime - (a + 5));
        if (!Patch(a, call, 5)) return false;
    }
    return true;
}
//  FixTurnBasedTime (default 1): a turn-based round moved the clock twice as far as the same recovery takes in real
//  time. MM6 keeps recovery in game-time ticks as delay x 2.1333 (0x4B9318), so a round of 100 delay is 213.3 ticks,
//  but the turn-based round adds 426.67 ticks (0x4B9370, used only at 0x406742). Now it adds 213.33.
static bool FixTurnBasedTime() {
    if (!Ini("FixTurnBasedTime", 1)) return false;
    if (IsBadReadPtr((void*)0x4B9370, 4) || *(uint32_t*)0x4B9370 != 0x43D55555U /* (426.67 as its bits: compared as a float with x87 excess precision it never matched - 9.31 logged it as left alone) */ || *(uint32_t*)0x406744 != 0x004B9370 ||
        *(double*)0x4B9318 < 2.13 || *(double*)0x4B9318 > 2.14) return false;
    const uint32_t half = 0x43555555U;                 // (213.33)
    return Patch(0x4B9370, &half, 4);
}

// =============================== 9.49: more of GrayFace's patch, rebuilt (from his read-me and MM6.exe only)
// KeepCurrentDirectory (0 by default): MM6 opens its files by names relative to the current folder - started from a
//  shortcut or another program's folder it found nothing. The current folder is set to the game's (1 leaves it).
static bool FixCurrentDirectory() {
    if (Ini("KeepCurrentDirectory", 0)) return false;
    std::string d = Dir(); if (d.size() > 3 && d.back() == '\\') d.pop_back();
    return SetCurrentDirectoryA(d.c_str()) != 0;
}
// NoCD (1 by default): MM6 looks for its CD - a drive with anims\Anims2.vid (0x456DD0, called for each CD drive from
//  0x4571DA). With Anims\Anims2.vid in the game's folder the check says yes at once.
static bool FixNoCD() {
    if (!Ini("NoCD", 1)) return false;
    if (GetFileAttributesA((Dir() + "Anims\\Anims2.vid").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    const uint8_t want[6] = {0x81, 0xEC, 0x14, 0x02, 0x00, 0x00};
    if (IsBadReadPtr((void*)0x456DD0, 6) || memcmp((void*)0x456DD0, want, 6)) return false;
    const uint8_t yes[3] = {0xB0, 0x01, 0xC3};   // mov al,1 / ret
    return Patch(0x456DD0, yes, 3);
}
// DataFiles (1 by default): a file in DataFiles\ is used instead of the same file in icons.lod (text tables, events
//  .evt / .str and other data - not pictures). MM6 loads every data file through 0x40C1A0 (thiscall archive, name,
//  how: 0 MM6's own memory block - 0x421390 on 0x5FCB50 - or 1 the C library's malloc 0x4AE753).
static int dataFilesOn = -1;
extern "C" void* __cdecl MM6DX9_DataFile(void* lod, const char* name, int how) {
    if (dataFilesOn < 0) dataFilesOn = Ini("DataFiles", 1);
    if (!dataFilesOn || lod != (void*)0x4CB6D0 || !name || IsBadReadPtr(name, 1)) return nullptr;
    std::string n(name, strnlen(name, 64)); if (n.empty() || n.find_first_of("\\/:") != std::string::npos) return nullptr;
    std::string path = Dir() + "DataFiles\\" + n;
    HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return nullptr;
    DWORD sz = GetFileSize(f, NULL), got = 0;
    if (sz == INVALID_FILE_SIZE || sz > (64u << 20)) { CloseHandle(f); return nullptr; }
    void* mem;
    if (how) mem = ((void* (__cdecl*)(size_t))0x4AE753)(sz + 1);
    else mem = ((void* (__attribute__((thiscall))*)(void*, int, int, const char*))0x421390)((void*)0x5FCB50, 0, (int)sz + 1, name);
    if (!mem) { CloseHandle(f); return nullptr; }
    bool ok = ReadFile(f, mem, sz, &got, NULL) && got == sz; CloseHandle(f);
    ((char*)mem)[sz] = 0;
    if (!ok) return nullptr;   // (the memory stays MM6's - a rare read failure, the archive's copy is used)
    static int said = 0; if (said++ < 40) Log("DataFiles: %s from DataFiles\\ (%lu bytes)", n.c_str(), (unsigned long)sz);
    return mem;
}
extern "C" void MM6DX9_DataStub();
asm(".globl _MM6DX9_DataStub\n"
    "_MM6DX9_DataStub:\n"            // thiscall (name, how) - ret 8
    "  pushl %ecx\n"
    "  pushl 12(%esp)\n"              // how
    "  pushl 12(%esp)\n"              // name
    "  pushl %ecx\n"
    "  call _MM6DX9_DataFile\n"
    "  addl $12,%esp\n"
    "  popl %ecx\n"
    "  testl %eax,%eax\n"
    "  jz 1f\n"
    "  ret $8\n"
    "1:\n"
    "  pushl $-1\n  pushl $0x4B8B08\n"   // (MM6's own first 7 bytes)
    "  pushl $0x40C1A7\n  ret\n");
static bool FixDataFiles() {
    const uint8_t want[7] = {0x6A, 0xFF, 0x68, 0x08, 0x8B, 0x4B, 0x00};
    if (!Ini("DataFiles", 1) || IsBadReadPtr((void*)0x40C1A0, 7) || memcmp((void*)0x40C1A0, want, 7)) return false;
    return JmpAt(0x40C1A0, (void*)MM6DX9_DataStub, 7);
}
// MouseCursorArrow / MouseCursorTarget: Data\MouseCursorArrow.cur and Data\MouseCursorTarget.cur are used for MM6's
//  "Arrow" and "Target" cursors if they are there (MM6 loads them with LoadCursorA - import 0x4B9194 - at 0x45AAC5).
typedef HCURSOR (WINAPI* LoadCursor_t)(HINSTANCE, LPCSTR); static LoadCursor_t realLoadCursor = nullptr;
static HCURSOR WINAPI Hk_LoadCursor(HINSTANCE h, LPCSTR name) {
    if ((uintptr_t)name > 0xFFFF && !IsBadReadPtr(name, 1)) {
        const char* which = !_stricmp(name, "Arrow") ? "Arrow" : !_stricmp(name, "Target") ? "Target" : nullptr;
        if (which) {
            static HCURSOR own[2] = {}; static bool tried[2] = {}; int i = which[0] == 'T';
            if (!tried[i]) { tried[i] = true; own[i] = (HCURSOR)LoadImageA(NULL, (Dir() + "Data\\MouseCursor" + which + ".cur").c_str(), IMAGE_CURSOR, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE);
                if (own[i]) Log("cursor: Data\\MouseCursor%s.cur in use", which); }
            if (own[i]) return own[i];
        }
    }
    return realLoadCursor(h, name);
}
static bool HookCursors() {
    bool a = GetFileAttributesA((Dir() + "Data\\MouseCursorArrow.cur").c_str()) != INVALID_FILE_ATTRIBUTES, t = GetFileAttributesA((Dir() + "Data\\MouseCursorTarget.cur").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!a && !t) return false;
    return SetIat(0x4B9194, (void*)Hk_LoadCursor, (void**)&realLoadCursor);
}
// CheckFreeSpace (1 by default): before saving (Save Game's save: 0x42B4A3 calls 0x44FEF0, ecx the slot) the game's
//  drive is checked - with too little room MM6 would write a broken save over the old one. Then nothing is saved and
//  MM6 says so on its status line (ShowStatusText 0x442BD0, fastcall text, seconds; NeedRedraw 0x52D29C).
extern "C" int __cdecl MM6DX9_RoomToSave() {
    ULARGE_INTEGER freeB; std::string d = Dir();
    if (!GetDiskFreeSpaceExA(d.c_str(), &freeB, NULL, NULL)) return 1;
    uint64_t need = 8ull << 20;                               // (MM6 writes the new save beside the old, then swaps)
    WIN32_FILE_ATTRIBUTE_DATA fa; if (GetFileAttributesExA((d + "saves\\autosave.mm6").c_str(), GetFileExInfoStandard, &fa)) need = std::max<uint64_t>(need, ((uint64_t)fa.nFileSizeLow) * 3);
    if (freeB.QuadPart >= need) return 1;
    static char msg[] = "Not enough free disk space to save the game!";
    ((void (__attribute__((fastcall))*)(const char*, int))0x442BD0)(msg, 4);
    *(volatile int32_t*)0x52D29C = 1;
    Log("CheckFreeSpace: %llu MB free, %llu MB needed - not saved", (unsigned long long)(freeB.QuadPart >> 20), (unsigned long long)(need >> 20));
    return 0;
}
extern "C" void MM6DX9_SaveStub();
asm(".globl _MM6DX9_SaveStub\n"
    "_MM6DX9_SaveStub:\n"
    "  pushl %ecx\n"
    "  call _MM6DX9_RoomToSave\n"
    "  popl %ecx\n"
    "  testl %eax,%eax\n"
    "  jz 1f\n"
    "  movl $0x44FEF0,%eax\n  jmp *%eax\n"
    "1:\n  ret\n");
static bool FixCheckFreeSpace() {
    if (!Ini("CheckFreeSpace", 1) || IsBadReadPtr((void*)0x42B4A3, 5) || *(uint8_t*)0x42B4A3 != 0xE8 || 0x42B4A8 + *(int32_t*)0x42B4A4 != 0x44FEF0) return false;
    uint8_t b[5] = {0xE8}; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)MM6DX9_SaveStub - 0x42B4A8);
    return Patch(0x42B4A3, b, 5);
}


// PlaceChestItemsVertically (1 by default): an item put into a chest without a place picked (MM6's 0x41DFD0 with cell
//  -1) goes down the columns, not along the rows - as in the backpack (PlaceItemsVertically). MM6 tries the cells in
//  order with 0x41DE90 (fastcall cell, item number; the chest from the open dialog [0x4D50BC]+0x1C) - here column by
//  column; the rest of MM6's routine (0x41E09D on) is its own.
extern "C" int __cdecl MM6DX9_ChestCell(int n, int w, int item) {
    if (w <= 0 || n <= 0 || n % w) return -2;                 // (-2: MM6's own order)
    int h = n / w, dlg = *(volatile int32_t*)0x4D50BC; if (!dlg || IsBadReadPtr((void*)(uintptr_t)(dlg + 0x1C), 4)) return -2;
    int param = *(int32_t*)(uintptr_t)(dlg + 0x1C);
    typedef int (__attribute__((fastcall))* Fits_t)(int, int, int);
    for (int c = 0; c < w; c++) for (int r = 0; r < h; r++) if (((Fits_t)0x41DE90)(r * w + c, item, param)) return r * w + c;
    return -1;
}
extern "C" void MM6DX9_ChestVertStub();
asm(".globl _MM6DX9_ChestVertStub\n"
    "_MM6DX9_ChestVertStub:\n"       // at 0x41E073: edi = cells, [esp+0x14] = width, [esp+0x10] -> the item
    "  movl 0x10(%esp),%eax\n"
    "  pushl (%eax)\n"
    "  pushl 0x18(%esp)\n"
    "  pushl %edi\n"
    "  call _MM6DX9_ChestCell\n"
    "  addl $12,%esp\n"
    "  cmpl $-2,%eax\n"
    "  je 3f\n"
    "  cmpl $-1,%eax\n"
    "  je 2f\n"
    "  movl %eax,%ebp\n"
    "  xorl %esi,%esi\n"
    "  cmpl %esi,%edi\n"
    "  jne 4f\n"
    "  incl %esi\n"
    "4:\n  pushl $0x41E09D\n  ret\n"
    "2:\n  movl %edi,%esi\n  pushl $0x41E09D\n  ret\n"
    "3:\n  xorl %esi,%esi\n  testl %edi,%edi\n"   // (MM6's own 6 bytes, then its loop)
    "  jle 5f\n  pushl $0x41E079\n  ret\n"
    "5:\n  pushl $0x41E09D\n  ret\n");
static bool FixChestVertical() {
    const uint8_t want[6] = {0x33, 0xF6, 0x85, 0xFF, 0x7E, 0x24};
    if (!Ini("PlaceChestItemsVertically", 1) || IsBadReadPtr((void*)0x41E073, 6) || memcmp((void*)0x41E073, want, 6)) return false;
    return JmpAt(0x41E073, (void*)MM6DX9_ChestVertStub, 6);
}
// PostponeIntro (1 by default): with NoIntro = 1 the intro movie is shown when New Game is clicked (the title's New
//  button sets MainMenuCode 0x5F811C to 1 at 0x42FE4D), once per start of the game. 0 leaves it out altogether.
extern "C" void __cdecl MM6DX9_NewGameIntro() {
    static bool shown = false; if (shown) return; shown = true;
    typedef void (__attribute__((fastcall))* Movie_t)(const char*, int, int);
    Log("PostponeIntro: the intro movie on New Game");
    ((Movie_t)0x4A59A0)((const char*)0x4C4ACC, 0, 1);
}
extern "C" void MM6DX9_NewGameStub();
asm(".globl _MM6DX9_NewGameStub\n"
    "_MM6DX9_NewGameStub:\n"
    "  pushal\n  call _MM6DX9_NewGameIntro\n  popal\n"
    "  movl $1,0x5F811C\n"
    "  pushl $0x42FE57\n  ret\n");
static bool FixPostponeIntro() {
    if (!Ini("NoIntro", 0) || !Ini("PostponeIntro", 1)) return false;
    const uint8_t want[10] = {0xC7, 0x05, 0x1C, 0x81, 0x5F, 0x00, 0x01, 0x00, 0x00, 0x00};
    if (IsBadReadPtr((void*)0x42FE4D, 10) || memcmp((void*)0x42FE4D, want, 10)) return false;
    return JmpAt(0x42FE4D, (void*)MM6DX9_NewGameStub, 5);
}


// FixSFT (1 by default): sprite animations - a frame's time is counted in MM6's frame table (0x444130: the time into
//  the group, then "while t > frame time: next") with > where >= belongs, so the first frame was shown a step longer
//  and the last a step shorter. 0x44416E jle -> jl, 0x44417B jg -> jge.
static bool FixSFT() {
    if (!Ini("FixSFT", 1) || IsBadReadPtr((void*)0x44416E, 16) || *(uint16_t*)0x44416E != 0x0D7E || *(uint16_t*)0x44417B != 0xF37F) return false;
    const uint8_t a = 0x7C, b = 0x7D; return Patch(0x44416E, &a, 1) && Patch(0x44417B, &b, 1);
}
// FixHouseAnimationRestart (1 by default): clicking a topic in a house started its animation again from the start
//  (the topic code 0x4966xx-0x496Cxx calls RestartHouseMovie 0x4A68B0, ecx 0x9DE330). While the house's movie is
//  running (+0x34, its Smacker handle, set) those calls leave it playing.
extern "C" void MM6DX9_HouseMovieStub();
asm(".globl _MM6DX9_HouseMovieStub\n"
    "_MM6DX9_HouseMovieStub:\n"
    "  movl (%esp),%eax\n"
    "  cmpl $0x496000,%eax\n  jb 1f\n"
    "  cmpl $0x497000,%eax\n  jae 1f\n"
    "  movl 0x34(%ecx),%eax\n  testl %eax,%eax\n  jz 1f\n"
    "  ret\n"
    "1:\n  pushl %esi\n  movl %ecx,%esi\n  pushl $1\n"   // (MM6's own 5 bytes)
    "  pushl $0x4A68B5\n  ret\n");
static bool FixHouseAnimationRestart() {
    const uint8_t want[5] = {0x56, 0x8B, 0xF1, 0x6A, 0x01};
    if (!Ini("FixHouseAnimationRestart", 1) || IsBadReadPtr((void*)0x4A68B0, 5) || memcmp((void*)0x4A68B0, want, 5)) return false;
    return JmpAt(0x4A68B0, (void*)MM6DX9_HouseMovieStub, 5);
}
// Black potions (FixBlackPotion, 1 by default): a black potion a character had already drunk (its flag in the
//  character, +0x128..+0x140) did nothing and was gone. Now it is not used up: MM6's "can not be used that way"
//  (0x459A65 - its status line and face, the potion stays in the hand).
#define BP_STUB(name, off, cont) \
    "  .globl _" name "\n_" name ":\n  cmpl %ebp," off "(%esi)\n  je 1f\n  pushl $0x459A65\n  ret\n1:\n  pushl $" cont "\n  ret\n"
extern "C" { void MM6DX9_Bp0(); void MM6DX9_Bp1(); void MM6DX9_Bp2(); void MM6DX9_Bp3(); void MM6DX9_Bp4(); void MM6DX9_Bp5(); void MM6DX9_Bp6(); }
asm(BP_STUB("MM6DX9_Bp0", "0x128", "0x459565") BP_STUB("MM6DX9_Bp1", "0x12C", "0x459590") BP_STUB("MM6DX9_Bp2", "0x130", "0x4595BB")
    BP_STUB("MM6DX9_Bp3", "0x134", "0x4595E6") BP_STUB("MM6DX9_Bp4", "0x138", "0x459638") BP_STUB("MM6DX9_Bp5", "0x13C", "0x45964F")
    BP_STUB("MM6DX9_Bp6", "0x140", "0x45967A"));
static int FixBlackPotion() {
    if (!Ini("FixBlackPotion", 1)) return 0;
    struct S { uintptr_t at; uint32_t off; void (*fn)(); } s[7] = {{0x45955D, 0x128, MM6DX9_Bp0}, {0x459588, 0x12C, MM6DX9_Bp1}, {0x4595B3, 0x130, MM6DX9_Bp2},
        {0x4595DE, 0x134, MM6DX9_Bp3}, {0x459630, 0x138, MM6DX9_Bp4}, {0x459647, 0x13C, MM6DX9_Bp5}, {0x459672, 0x140, MM6DX9_Bp6}};
    int n = 0;
    for (auto& x : s) {
        if (IsBadReadPtr((void*)x.at, 8) || *(uint16_t*)x.at != 0xAE39 || *(uint32_t*)(x.at + 2) != x.off || *(uint8_t*)(x.at + 6) != 0x75) continue;
        if (JmpAt(x.at, (void*)x.fn, 8)) n++;
    }
    return n;
}


// 9.55: analog movement from the controller (ddraw.dll's MM6DX9_PadMoveF / R / On: the left stick, forward and right,
//  -1..1). While the stick is used MM6 is given only "forward" (walking or running as it would); here, after MM6's
//  movement actions are summed (outdoors 0x465B14: x speed [esp+0x10], y speed in ebp, facing in ebx; indoors 0x4643FA:
//  x in ebx, y in ebp, facing in edi), that forward speed is turned to the stick's direction and scaled by how far it
//  is pushed - any direction, any speed, as in a modern game. Backwards uses MM6's own backward rate (0x6296CC against
//  0x6296C8), sideways its half speed.
static volatile float* pmF = nullptr; static volatile float* pmR = nullptr; static volatile long* pmOn = nullptr; static bool pmTried = false;
extern "C" __declspec(dllexport) void __cdecl MM6DX9_Analog(int* vx, int* vy, int dir) {
    static DWORD pmAt = 0;   // (9.86: tried again every 2 s until found - once only could miss ours for the whole game)
    if (!pmF && GetTickCount() - pmAt > 2000) { pmAt = GetTickCount(); HMODULE d = GetModuleHandleA("ddraw.dll");
        if (d) { pmF = (volatile float*)GetProcAddress(d, "MM6DX9_PadMoveF"); pmR = (volatile float*)GetProcAddress(d, "MM6DX9_PadMoveR"); pmOn = (volatile long*)GetProcAddress(d, "MM6DX9_PadMoveOn"); } }
    if (!pmF || !pmR || !pmOn || !*pmOn) return;
    double x = *vx, y = *vy, mag = sqrt(x * x + y * y);
    if (mag < 1) return;                                      // (MM6 did not move - blocked, or no forward)
    float f = *pmF, r = *pmR;
    float fc8 = *(volatile float*)0x6296C8, fcc = *(volatile float*)0x6296CC;
    double back = (fc8 > 0 && fcc > 0) ? fcc / fc8 : 1.0;
    double lf = f >= 0 ? f * mag : f * mag * back;           // along the facing
    double ll = -r * mag * 0.5;                               // to the left (MM6 strafes at half speed)
    double a = (dir & 2047) * 3.14159265358979 / 1024, c = cos(a), s = sin(a);
    *vx = (int)lround(lf * c - ll * s); *vy = (int)lround(lf * s + ll * c);
}

// 9.64: GrayFace's "Fly in Z axis with mouse" (MM6Patch Hooks.pas MouseLookFlyProc, GPL - ported): flying in mouse look,
//  moving goes where the view points - up when looking up, down when looking down - not only flat. The speed along the
//  look is split into the flat part and the height part (sin of the look angle x the frame's time / 128), the height
//  kept under MM6's ceiling of the sky (0x465243) and, under a ceiling, the party lands as he has it. MM6.ini
//  MouseLookFly (1, his name and default).
extern "C" __declspec(dllexport) void __cdecl MM6DX9_FlyCore(int* vx, int* vy, int32_t* z, int32_t* z2, int32_t hasCeil, int32_t ceilH) {
    static int on = -1; if (on < 0) on = Ini("MouseLookFly", 1) ? 1 : 0;
    if (!on || (*vx == 0 && *vy == 0) || *(volatile int32_t*)0x908CE8 == 0) return;
    static volatile long* ml = nullptr; static bool tried = false;
    static DWORD mlAt = 0; (void)tried;   // (9.86: again every 2 s until found)
    if (!ml && GetTickCount() - mlAt > 2000) { mlAt = GetTickCount(); HMODULE d = GetModuleHandleA("ddraw.dll"); if (d) ml = (volatile long*)GetProcAddress(d, "MM6DX9_MouseLookOn"); }
    if (!ml || !*ml) return;
    double a = *(volatile int32_t*)0x908CA4 * 3.14159265358979 / 1024, x = cos(a), y = sin(a);
    double f = x * *vx + y * *vy, b = *(volatile int32_t*)0x908CA8 * 3.14159265358979 / 1024;
    int dz = (int)lround(f * sin(b) * *(volatile int32_t*)0x4D519C / 128);
    if (dz > 0 && *z + dz > *(volatile int32_t*)0x465243) dz = 0;
    f *= cos(b) - 1;
    *vx += (int)lround(x * f); *vy += (int)lround(y * f);
    *z += dz; *z2 += dz;
    int32_t ph = *(volatile int32_t*)0x908C70;
    if (hasCeil && *z < ceilH && *z + ph >= ceilH) {
        int32_t nz = ceilH - ph - 1;
        *(volatile int32_t*)0x908CA0 = nz; *z = nz; *z2 = nz; *(volatile int32_t*)0x908CD4 = nz;
        *(volatile int32_t*)0x908CE8 = 0; *(volatile int32_t*)0x90E838 |= 1;
        *vx = 0; *vy = 0;
    }
}
// (9.81: the hook's entry - MM6's frame at 0x465B14: [esp+0x8C] at the call = MM6's esp + 0x88; the rebuilt movement
//  in MM6Rebuilt.dll calls MM6DX9_FlyCore with its own variables)
extern "C" void __cdecl MM6DX9_Fly(int* vx, int* vy, char* st) {
    char* ebp = st + 0x88;
    MM6DX9_FlyCore(vx, vy, (int32_t*)(ebp - 0x6C), (int32_t*)(ebp - 0x60), *(int32_t*)(ebp - 0x24), *(int32_t*)(ebp - 0x3C));
}

// 9.64: more of GrayFace's fixes, his addresses and values (MM6Patch Hooks.pas, GPL - ported), each checked against
//  MM6.exe's bytes first: small corrections to MM6.exe itself.
extern "C" void MM6DX9_SmoothTurnDef();
asm(".globl _MM6DX9_SmoothTurnDef\n_MM6DX9_SmoothTurnDef:\n  movl $3,%edx\n  movb %al,0x6107F0\n  ret\n");
static int FixGrayFaceSmall() {
    struct B { uintptr_t at; uint8_t n; uint8_t old[6]; uint8_t nw[6]; const char* what; };
    static const B bs[] = {
        {0x42AF6B, 1, {0x0A}, {0x02}, "snow pushed sideways too much by strafing"},
        {0x42AFD3, 1, {0xF6}, {0xFE}, "snow pushed sideways too much by strafing"},
        {0x433A52, 4, {0,0,0x40,0x1F}, {0xFF,0xFF,0xFF,0x7F}, "view distance in dungeons"},
        {0x433ACE, 4, {0,0,0x40,0x1F}, {0xFF,0xFF,0xFF,0x7F}, "view distance in dungeons"},
        {0x444CF5, 1, {0x7F}, {0x7D}, "TFT.bin animation (first frame too long, last too short)"},
        {0x41140E, 5, {0xE8,0xAD,0xE6,0x01,0x00}, {0x90,0x90,0x90,0x90,0x90}, "time resumed when the mouse left the window with the right button held"},
        {0x493883, 1, {0xFD}, {0xED}, "integer overflow crash indoors"},
        {0x48BF32, 1, {0x00}, {0x01}, "DLV search in games.lod"},
        {0x46DB57, 1, {0x00}, {0x01}, "ODM search in games.lod"},
        {0x416713, 1, {0x01}, {0x03}, "broken and unidentified items shown in red"},
        {0x440687, 1, {0x48}, {0x33}, "evt commands on some skills"},
        {0x441213, 1, {0x34}, {0x2A}, "evt commands on some skills"},
        {0x442043, 1, {0x34}, {0x2A}, "evt commands on some skills"},
        {0x442B35, 1, {0x30}, {0x26}, "evt commands on some skills"},
        {0x46887B, 4, {0x8F,0x01,0,0}, {0x8E,0x01,0,0}, "npcdata.txt read out of bounds"},
        {0x46845F, 4, {0xF0,0x13,0x4C,0x00}, {0xEC,0x13,0x4C,0x00}, "trans.txt read out of bounds"},
        {0x46810F, 4, {0x04,0x88,0x6A,0x00}, {0x00,0x88,0x6A,0x00}, "scroll.txt read out of bounds"},
        {0x46903B, 4, {0x18,0x01,0,0}, {0x17,0x01,0,0}, "npcnews.txt read out of bounds"},
        {0x453F9A, 5, {0xE8,0x91,0x09,0x00,0x00}, {0x90,0x90,0x90,0x90,0x90}, "the map cleared twice"},
        {0x453C4A, 5, {0xE8,0xE1,0x0C,0x00,0x00}, {0x90,0x90,0x90,0x90,0x90}, "the map cleared twice"},
        {0x48B5F1, 5, {0xE8,0x5D,0x31,0x02,0x00}, {0x90,0x90,0x90,0x90,0x90}, "memory leak (unused malloc)"},
        {0x4A6D02, 6, {0x81,0xE7,0xFF,0xBF,0xFF,0xFF}, {0x90,0x90,0x90,0x90,0x90,0x90}, "end game movies could not be skipped"},
        {0x457BA4, 2, {0x74,0x05}, {0x90,0x90}, "intro movies could not be skipped on the first start"},
        {0x459703, 1, {0x74}, {0xEB}, "scrolls: choose the target when right-clicking a portrait"},
        {0x42E642, 5, {0xE8,0xD9,0x0C,0x02,0x00}, {0x90,0x90,0x90,0x90,0x90}, "Town Portal autosaved even within a map"},
    };
    int n = 0;
    for (auto& b : bs) {
        if (IsBadReadPtr((void*)b.at, b.n) || memcmp((void*)b.at, b.old, b.n)) continue;
        if (Patch(b.at, b.nw, b.n)) n++;
    }
    const uint8_t st[5] = {0xA2, 0xF0, 0x07, 0x61, 0x00};    // (smooth turning by default, when not yet chosen)
    if (!IsBadReadPtr((void*)0x457B68, 5) && !memcmp((void*)0x457B68, st, 5)) {
        uint8_t c[5] = {0xE8}; *(int32_t*)(c + 1) = (int32_t)((uintptr_t)MM6DX9_SmoothTurnDef - (0x457B68 + 5));
        if (Patch(0x457B68, c, 5)) n++;
    }
    return n;
}

// 9.65: the rest of GrayFace's MM6.exe fixes that are hooks (MM6Patch Hooks.pas, GPL-2.0-or-later, Sergey Rozhenko -
//  ported: the same addresses, the same logic, written again as GCC assembly). Every place is checked against
//  MM6.exe's original bytes before it is written; a place that differs is left alone.
extern "C" { int32_t MM6DX9_TravelGold = 0; int32_t MM6DX9_JumpLim = 0; int32_t MM6DX9_JumpDownLimit = 500; }
extern "C" void* __cdecl MM6DX9_PrismAlloc(uint32_t size, uint32_t unk) {   // (A beam of Prismatic Light that never went away)
    typedef void* (__cdecl *F)(uint32_t, uint32_t); void* r = ((F)0x4AE765)(size, unk);
    if (r) memset(r, 0, size); return r;
}
extern "C" void GF_Facet(); extern "C" void GF_Facet2(); extern "C" void GF_Facet3(); extern "C" void GF_NoVertexFacet();
extern "C" void GF_DoorState(); extern "C" void GF_FreeSounds(); extern "C" void GF_ExitCrash(); extern "C" void GF_GlobalTxt();
extern "C" void GF_IntroStr(); extern "C" void GF_Dragon(); extern "C" void GF_CanSell(); extern "C" void GF_CanSell2();
extern "C" void GF_TravelGold1(); extern "C" void GF_TravelGold2(); extern "C" void GF_TravelWalk(); extern "C" void GF_Lloyd();
extern "C" void GF_TPSave(); extern "C" void GF_HiveSave(); extern "C" void GF_Charm(); extern "C" void GF_BuyNoMember();
extern "C" void GF_JumpDown1(); extern "C" void GF_JumpDown2(); extern "C" void GF_SmallSprites();
asm(".data\n"
    "gfDragStd: .long 0x4046F0\n gfSave: .long 0x44F320\n gfClearLevel: .long 0x454930\n gfStd4AF2CC: .long 0x4AF2CC\n"
    "gfStd4A4C30: .long 0x4A4C30\n gfStd487680: .long 0x487680\n gfStd4453E0: .long 0x4453E0\n"
    ".text\n"
    // facet ray checks: the vertex after the last of 20 is the first, not past the end
    ".globl _GF_Facet\n_GF_Facet:\n  cmpl $19,%eax\n  jl 1f\n  addw (%ebx),%dx\n  ret\n1: addw 2(%ebx,%eax,2),%dx\n  ret\n"
    ".globl _GF_Facet2\n_GF_Facet2:\n  cmpl $19,%eax\n  jl 1f\n  movw (%edi),%dx\n  ret\n1: movw 2(%edi,%eax,2),%dx\n  ret\n"
    ".globl _GF_Facet3\n_GF_Facet3:\n  xorl %edx,%edx\n  cmpl $19,%ecx\n  jl 1f\n  movw -0xA0(%eax),%dx\n  ret\n1: movw -0x78(%eax),%dx\n  ret\n"
    // facets with no vertexes
    ".globl _GF_NoVertexFacet\n_GF_NoVertexFacet:\n  movb 0x4d(%ecx),%al\n  testb %al,%al\n  jnz 1f\n  popl %eax\n  pushl $0x48C6DF\n  ret\n1: movb 0x4c(%ecx),%al\n  cmpb $3,%al\n  ret\n"
    // door state switch with parameter 3 (toggle) went the wrong way
    ".globl _GF_DoorState\n_GF_DoorState:\n  shll $4,%ecx\n  addl %edx,%ecx\n  cmpl $3,%edi\n  jnz 1f\n  movw 0x4c(%ecx),%ax\n  xorl %edi,%edi\n  decw %ax\n  jz 1f\n  decw %ax\n  jz 1f\n  incl %edi\n1: ret\n"
    // crash when moving between maps: the level cleared before its sounds are freed
    ".globl _GF_FreeSounds\n_GF_FreeSounds:\n  call *gfClearLevel\n  movl $0x9CF700,%ecx\n  ret\n"
    // crash on exit
    ".globl _GF_ExitCrash\n_GF_ExitCrash:\n  movl 0x9DE384,%eax\n  cmpl 0x9DE388,%eax\n  jz 1f\n  pushl %eax\n  call *%esi\n1: ret\n"
    // global.txt read past its end
    ".globl _GF_GlobalTxt\n_GF_GlobalTxt:\n  cmpl 0x4456C5,%edi\n  jge 1f\n  jmp *gfStd4AF2CC\n1: ret\n"
    // intro.str read past its end
    ".globl _GF_IntroStr\n_GF_IntroStr:\n  movl 0x18(%esp),%eax\n  decl %eax\n  xorl %ecx,%ecx\n  ret\n"
    // blasters, Acid Burst, Blades, Flying Fist, Toxic Cloud, Shrapmetal could not hit rats (and other small monsters)
    ".globl _GF_Dragon\n_GF_Dragon:\n  movswl (%ebx),%eax\n"
    "  cmpl $102,%eax\n  jz 1f\n  cmpl $30,%eax\n  jz 1f\n  cmpl $39,%eax\n  jz 1f\n  cmpl $76,%eax\n  jz 1f\n  cmpl $90,%eax\n  jz 1f\n  cmpl $92,%eax\n  jz 1f\n"
    "  jmp *gfDragStd\n"
    "1: movl 0x908C70,%eax\n  pushl %eax\n  sarl $1,%eax\n  leal (%eax,%eax,2),%eax\n  movl %eax,0x908C70\n"
    "  pushl 12(%esp)\n  pushl 12(%esp)\n  call *gfDragStd\n  popl %ecx\n  movl %ecx,0x908C70\n  ret $8\n"
    // shops bought blasters (items worth 0 in items.txt)
    ".globl _GF_CanSell\n_GF_CanSell:\n  cmpl $3,0x28(%esp)\n  jnz 1f\n  movl 0x41C4F5,%ecx\n  cmpl $0,0x10(%ecx,%eax)\n  jnz 1f\n  movl $0x4851F1,(%esp)\n"
    "1: movl 0x24(%esp),%eax\n  leal (%eax,%eax,2),%eax\n  ret\n"
    ".globl _GF_CanSell2\n_GF_CanSell2:\n  movl (%ecx),%eax\n  leal (%eax,%eax,4),%eax\n  shll $3,%eax\n  addl 0x41C4F5,%eax\n  cmpl $0,0x10(%eax)\n  jz 1f\n  jmp *gfStd4A4C30\n1: xorl %eax,%eax\n  ret\n"
    // travelling: the gold taken after the autosave, not before (loading the autosave gave it back)
    ".globl _GF_TravelGold1\n_GF_TravelGold1:\n  movl %ecx,_MM6DX9_TravelGold\n  xorl %ecx,%ecx\n  jmp *gfStd487680\n"
    ".globl _GF_TravelGold2\n_GF_TravelGold2:\n  movl _MM6DX9_TravelGold,%eax\n  subl %eax,0x908D50\n  movl $0,_MM6DX9_TravelGold\n  movl 0x4D50C4,%eax\n  ret\n"
    // no "walk to ..." travel dialog while flying
    ".globl _GF_TravelWalk\n_GF_TravelWalk:\n  testb $0x8C,%cl\n  jnz 1f\n  movl 0x908CE8,%edx\n  testl %edx,%edx\n  jz 2f\n1: movl $0x45C60B,(%esp)\n2: ret\n"
    // Lloyd's Beacon autosave: spell points and the turn taken after it, not saved already spent
    ".globl _GF_Lloyd\n_GF_Lloyd:\n  movw 0x137C(%esi),%ax\n  pushl %eax\n  movw $0,0x137C(%esi)\n  movl 0x1418(%esi),%eax\n  pushl %eax\n  addl 0x4CAF10,%eax\n  movl %eax,0x1418(%esi)\n"
    "  call *gfSave\n  popl %eax\n  movl %eax,0x1418(%esi)\n  popl %eax\n  movw %ax,0x137C(%esi)\n  ret\n"
    // Town Portal autosave: the turn taken after it
    ".globl _GF_TPSave\n_GF_TPSave:\n  pushl %edx\n  xorl %eax,%eax\n  movb 0x4D59B8,%al\n  movl $0x161C,%edi\n  mull %edi\n  popl %edx\n  leal 0x908F34+0x137C(%eax),%edi\n  movw (%edi),%ax\n  pushl %eax\n  movw $0,(%edi)\n"
    "  call *gfSave\n  popl %eax\n  movw %ax,(%edi)\n  ret\n"
    // quick save did not work in the Hive after the reactor
    ".globl _GF_HiveSave\n_GF_HiveSave:\n  xorl %ebp,%ebp\n  cmpl $1,%ebx\n  jz 1f\n  movl $0x44F3D4,(%esp)\n1: ret\n"
    // Charm at Master: the wrong duration (runs MM6's 7 bytes, then his check)
    ".globl _GF_Charm\n_GF_Charm:\n  cmpl $2,%esi\n  movl %eax,0x7c(%esp)\n  jz 1f\n  cmpl $3,%esi\n  jnz 1f\n  leal (%eax,%eax),%eax\n1: pushl $0x4235BE\n  ret\n"
    // buy dialog read out of bounds with no active character
    ".globl _GF_BuyNoMember\n_GF_BuyNoMember:\n  testb %dl,%dl\n  jge 1f\n  xorl %edx,%edx\n1: pushl $1\n  movl %edx,%esi\n  pushl %edi\n  pushl $0x489CFF\n  ret\n"
    // monsters no longer walk off ledges into lava and pits (MM6.ini MonsterJumpDownLimit, 500)
    ".globl _GF_JumpDown1\n_GF_JumpDown1:\n  movl %ebx,%eax\n  subl _MM6DX9_JumpDownLimit,%eax\n  cmpb $0,0x3b(%esi)\n  jz 1f\n  movl $-30000,%eax\n1: movl %eax,_MM6DX9_JumpLim\n  cmpw $1,0xa2(%esi)\n  ret\n"
    ".globl _GF_JumpDown2\n_GF_JumpDown2:\n  cmpl $0xFFFF8AD0,%eax\n  jz 1f\n  cmpl _MM6DX9_JumpLim,%eax\n  jg 1f\n  cmpl %eax,%eax\n1: ret\n"
    // crash with tiny sprite scales (mm6hd.lua)
    ".globl _GF_SmallSprites\n_GF_SmallSprites:\n  cmpl $2,%edx\n  jle 1f\n  jmp *gfStd4453E0\n1: movl $0x4918CF,(%esp)\n  ret\n"
);
static int FixGrayFaceHooks(int* total) {
    struct H { uintptr_t at; uint8_t n; uint8_t old[9]; void* fn; bool jmp; const char* key; };
    #define F2 {0x66,0x8B,0x54,0x47,0x02}
    #define F1 {0x66,0x03,0x54,0x43,0x02}
    const H hs[] = {
        {0x46741E, 5, F2, (void*)GF_Facet2, false, nullptr}, {0x46742C, 5, F1, (void*)GF_Facet, false, nullptr},
        {0x467441, 5, F2, (void*)GF_Facet2, false, nullptr}, {0x467450, 5, F1, (void*)GF_Facet, false, nullptr},
        {0x4674F5, 5, F2, (void*)GF_Facet2, false, nullptr}, {0x467503, 5, F1, (void*)GF_Facet, false, nullptr},
        {0x467518, 5, F2, (void*)GF_Facet2, false, nullptr}, {0x467527, 5, F1, (void*)GF_Facet, false, nullptr},
        {0x4675C4, 5, F2, (void*)GF_Facet2, false, nullptr}, {0x4675D3, 5, F1, (void*)GF_Facet, false, nullptr},
        {0x4675E8, 5, F2, (void*)GF_Facet2, false, nullptr}, {0x4675F7, 5, F1, (void*)GF_Facet, false, nullptr},
        {0x45E444, 6, {0x33,0xD2,0x66,0x8B,0x50,0x88}, (void*)GF_Facet3, false, nullptr},
        {0x45E460, 6, {0x33,0xD2,0x66,0x8B,0x50,0x88}, (void*)GF_Facet3, false, nullptr},
        {0x48C4E8, 5, {0x8A,0x41,0x4C,0x3C,0x03}, (void*)GF_NoVertexFacet, false, nullptr},
        {0x43FCBA, 5, {0xC1,0xE1,0x04,0x03,0xCA}, (void*)GF_DoorState, false, nullptr},
        {0x4566EF, 5, {0xB9,0x00,0xF7,0x9C,0x00}, (void*)GF_FreeSounds, false, nullptr},
        {0x48FFF0, 9, {0x8B,0x0D,0x84,0xE3,0x9D,0x00,0x51,0xFF,0xD6}, (void*)GF_ExitCrash, false, nullptr},
        {0x4456B8, 5, {0xE8,0x0F,0x9C,0x06,0x00}, (void*)GF_GlobalTxt, false, nullptr},
        {0x452DF4, 6, {0x8B,0x44,0x24,0x14,0x33,0xC9}, (void*)GF_IntroStr, false, nullptr},
        {0x422790, 5, {0xE8,0x5B,0x1F,0xFE,0xFF}, (void*)GF_Dragon, false, "FixDragonTargeting"},
        {0x48519A, 7, {0x8B,0x44,0x24,0x20,0x8D,0x04,0x40}, (void*)GF_CanSell, false, "FixShopsBuyingBlasters"},
        {0x4A53C9, 5, {0xE8,0x62,0xF8,0xFF,0xFF}, (void*)GF_CanSell2, false, "FixShopsBuyingBlasters"},
        {0x49D6E5, 5, {0xE8,0x96,0x9F,0xFE,0xFF}, (void*)GF_TravelGold1, false, "FixTravelGold"},
        {0x49D8D8, 5, {0xA1,0xC4,0x50,0x4D,0x00}, (void*)GF_TravelGold2, false, "FixTravelGold"},
        {0x45C5E0, 5, {0xF6,0xC1,0x8C,0x75,0x26}, (void*)GF_TravelWalk, false, nullptr},
        {0x42E2CF, 5, {0xE8,0x4C,0x10,0x02,0x00}, (void*)GF_Lloyd, false, nullptr},
        {0x42E6BA, 5, {0xE8,0x61,0x0C,0x02,0x00}, (void*)GF_TPSave, false, nullptr},
        {0x44F39E, 6, {0x33,0xED,0x3B,0xDD,0x74,0x30}, (void*)GF_HiveSave, false, nullptr},
        {0x4235B7, 7, {0x83,0xFE,0x02,0x89,0x44,0x24,0x7C}, (void*)GF_Charm, true, "FixCharm"},
        {0x489CFA, 5, {0x6A,0x01,0x8B,0xF2,0x57}, (void*)GF_BuyNoMember, true, nullptr},
        {0x4608EB, 8, {0x66,0x83,0xBE,0xA2,0x00,0x00,0x00,0x01}, (void*)GF_JumpDown1, false, "NoMonsterJumpDown"},
        {0x461019, 5, {0x3D,0xD0,0x8A,0xFF,0xFF}, (void*)GF_JumpDown2, false, "NoMonsterJumpDown"},
        {0x46104D, 5, {0x3D,0xD0,0x8A,0xFF,0xFF}, (void*)GF_JumpDown2, false, "NoMonsterJumpDown"},
        {0x490BA2, 5, {0xE8,0x39,0x48,0xFB,0xFF}, (void*)GF_SmallSprites, false, nullptr},
        {0x4AEBAB, 5, {0xE8,0xB5,0xFB,0xFF,0xFF}, (void*)MM6DX9_PrismAlloc, false, nullptr},
    };
    #undef F1
    #undef F2
    MM6DX9_JumpDownLimit = Ini("MonsterJumpDownLimit", 500);
    int n = 0; *total = (int)(sizeof hs / sizeof hs[0]);
    for (auto& h : hs) {
        if (h.key && !Ini(h.key, 1)) continue;
        if (h.key && !strcmp(h.key, "NoMonsterJumpDown") && !Ini("NoMonsterJumpDown", 1)) continue;
        if (IsBadReadPtr((void*)h.at, h.n) || memcmp((void*)h.at, h.old, h.n)) continue;
        uint8_t b[9]; memset(b, 0x90, sizeof b); b[0] = h.jmp ? 0xE9 : 0xE8; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)h.fn - (h.at + 5));
        if (Patch(h.at, b, h.n)) n++;
    }
    return n;
}

// 9.67: GrayFace's timer fix (MM6Patch Hooks.pas "Fix timers", GPL-2.0-or-later, Sergey Rozhenko - ported). MM6's map
//  timers (refills, wells, daily events): visiting a map before a timer's period was over started its countdown again,
//  and coming back late in the game let wells be used a great many times. His fix keeps, per map, when each kind of
//  periodic timer (yearly, monthly, weekly, daily) last ran - in the map's own saved header (the reserved bytes after
//  its last visit time, MM6's location data at 0x5F7D74 indoors / 0x689C78 outdoors), so it is in the save game with
//  no new file - and sets each timer from that; daily timers at a set hour run at that hour; a timer that fell behind
//  runs once and is set from now, not over and over. MM6.ini FixTimers (1, his name and default).
#pragma pack(push, 1)
struct GTimer { int16_t ev, line, ivLeft, iv, yr, mo, wk, hr, mi, se, cmd, pad; int64_t trig; };
struct GMapExtra { uint64_t lastVisit; char sky[12]; int32_t dayBits, fog1, fog2, bits, ceil; uint32_t lastPeriodic[4]; };
#pragma pack(pop)
static const int64_t gtPeriod[4] = {123863040, 10321920, 2580480, 368640};   // (year 336 days, month 28, week 7, day - 256 a minute)
static inline GMapExtra* GMe() { return *(volatile int32_t*)0x6107D4 == 1 ? (GMapExtra*)0x5F7D74 : (GMapExtra*)0x689C78; }
static inline int64_t GNow() { return *(volatile int64_t*)0x908D08; }
static int GKind(GTimer* t) { if (t->yr) return 0; if (t->mo) return 1; if (t->wk) return 2; return 3; }
static int64_t GPeriodic(int i, bool first) {
    GMapExtra* m = GMe(); int64_t r = m->lastPeriodic[i]; int64_t time = (int64_t)m->lastVisit;
    if (time == 0 && r == 0) return 0;
    if (!first) time = GNow();
    while (r + 0x100000000LL < time) r += 0x100000000LL;
    return r;
}
extern "C" __attribute__((regparm(3))) void MM6DX9_TimerSet(uint32_t lo, uint32_t hi, GTimer* t) {
    int64_t time = (int64_t)(((uint64_t)hi << 32) | lo); int i = GKind(t); int64_t period = gtPeriod[i];
    if (t->cmd == 0x26) t->trig = GPeriodic(i, false) + period;
    else if (i == 3) {                                          // (daily, at a set time of day)
        t->trig = (t->hr * 60 + t->mi) * 256 + t->se * 256 / 60 + time - time % period;
        if (t->trig <= time) t->trig += period;
    } else t->trig = time + period;
}
extern "C" __attribute__((regparm(3))) uint32_t MM6DX9_TimerUpd(uint32_t eax, uint32_t, GTimer* t) {
    GMe()->lastPeriodic[GKind(t)] = (uint32_t)GNow(); return eax;
}
extern "C" void __cdecl MM6DX9_TimerValidate() {             // (a save made without the fix, or a timer new to the map)
    GMapExtra* m = GMe();
    for (int i = 0; i < 4; i++)
        if (m->lastVisit == 0 || (int64_t)m->lastVisit - GPeriodic(i, true) > gtPeriod[i]) m->lastPeriodic[i] = (uint32_t)m->lastVisit;
}
extern "C" void GF_TimerRetrig(); extern "C" void GF_TimerSetup1(); extern "C" void GF_TimerSetup2(); extern "C" void GF_TimerValidate();
asm(".globl _GF_TimerRetrig\n_GF_TimerRetrig:\n"
    "  leal -4(%esi),%ecx\n  cmpw $0x26,0x14(%ecx)\n  jz 3f\n"
    "  cmpl %ebp,4(%esi)\n  jnz 4f\n  cmpw %bp,8(%esi)\n  jnz 4f\n"
    "  movl 0x908D08,%eax\n  movl 0x908D0C,%edx\n  call _MM6DX9_TimerSet\n  ret\n"          // (daily at a set time)
    "3: pushl %edx\n  call _MM6DX9_TimerUpd\n  popl %edx\n"
    "4: cmpl 0x908D0C,%edx\n  ja 6f\n  jb 5f\n  cmpl 0x908D08,%eax\n  jae 6f\n"
    "5: movl 0x908D08,%eax\n  movl 0x908D0C,%edx\n  movl $0x43E939,(%esp)\n"               // (fell behind: from now)
    "6: movl %eax,0x14(%esi)\n  movl %edx,0x18(%esi)\n  ret\n"
    ".globl _GF_TimerSetup1\n_GF_TimerSetup1:\n"
    "  testl %ebp,%ebp\n  jnz 1f\n  testl %edi,%edi\n  jnz 1f\n  pushl $0x439BC0\n  ret\n"
    "1: movl %ebp,%eax\n  movl %edi,%edx\n  movl %esi,%ecx\n  call _MM6DX9_TimerSet\n  pushl $0x439DB3\n  ret\n"
    ".globl _GF_TimerSetup2\n_GF_TimerSetup2:\n"
    "  movl 0x908D08,%eax\n  movl 0x908D0C,%edx\n  movl %esi,%ecx\n  call _MM6DX9_TimerSet\n  pushl $0x439DB3\n  ret\n"
    ".globl _GF_TimerValidate\n_GF_TimerValidate:\n"
    "  pushal\n  call _MM6DX9_TimerValidate\n  popal\n  movl 0x54F044,%eax\n  pushl $0x439945\n  ret\n");
static int FixTimers() {
    if (!Ini("FixTimers", 1)) return 0;
    const uint8_t r[6] = {0x89,0x46,0x14,0x89,0x56,0x18}, s1[8] = {0x2B,0xCD,0x1B,0xD7,0x89,0x4C,0x24,0x38},
                  s2[8] = {0x0F,0xBF,0x46,0x10,0x0F,0xBF,0x56,0x0E}, v[5] = {0xA1,0x44,0xF0,0x54,0x00};
    if (IsBadReadPtr((void*)0x439940, 0x5100) || memcmp((void*)0x43E9AC, r, 6) || memcmp((void*)0x439B0D, s1, 8) ||
        memcmp((void*)0x439CE0, s2, 8) || memcmp((void*)0x439940, v, 5)) return 0;          // (all four or none)
    uint8_t c[6] = {0xE8, 0, 0, 0, 0, 0x90}; *(int32_t*)(c + 1) = (int32_t)((uintptr_t)GF_TimerRetrig - (0x43E9AC + 5));
    int n = 0;
    if (Patch(0x43E9AC, c, 6)) n++;
    if (JmpAt(0x439B0D, (void*)GF_TimerSetup1, 8)) n++;
    if (JmpAt(0x439CE0, (void*)GF_TimerSetup2, 8)) n++;
    if (JmpAt(0x439940, (void*)GF_TimerValidate, 5)) n++;
    return n;
}
extern "C" void MM6DX9_AnalogOut(); extern "C" void MM6DX9_AnalogIn();
asm(".globl _MM6DX9_AnalogOut\n"
    "_MM6DX9_AnalogOut:\n"            // outdoors at 0x465B14
    "  pushal\n"
    "  leal 8(%esp),%ecx\n"          // (the saved ebp: y)
    "  leal 0x30(%esp),%eax\n"       // ([esp+0x10] of MM6: x)
    "  pushl %ebx\n  pushl %ecx\n  pushl %eax\n"
    "  call _MM6DX9_Analog\n"
    "  addl $12,%esp\n"
    "  leal 32(%esp),%eax\n"        // (9.64: GrayFace's mouse-look flying - MM6's stack here)
    "  leal 8(%esp),%ecx\n  leal 0x30(%esp),%edx\n"
    "  pushl %eax\n  pushl %ecx\n  pushl %edx\n"
    "  call _MM6DX9_Fly\n"
    "  addl $12,%esp\n"
    "  popal\n"
    "  movl %ebp,0x14(%esp)\n"
    "  movl 0x1c(%esp),%esi\n  movl 0x34(%esp),%eax\n"   // (MM6's own 8 bytes)
    "  pushl $0x465B1C\n  ret\n"
    ".globl _MM6DX9_AnalogIn\n"
    "_MM6DX9_AnalogIn:\n"             // indoors at 0x4643FA
    "  pushal\n"
    "  leal 16(%esp),%eax\n"         // (the saved ebx: x)
    "  leal 8(%esp),%ecx\n"          // (the saved ebp: y)
    "  pushl %edi\n  pushl %ecx\n  pushl %eax\n"
    "  call _MM6DX9_Analog\n"
    "  addl $12,%esp\n"
    "  popal\n"
    "  movl %ebx,0x18(%esp)\n  movl %ebp,0x1c(%esp)\n"
    "  movl 0x2c(%esp),%eax\n  movl %edi,0x908CA4\n"     // (MM6's own 10 bytes)
    "  pushl $0x464404\n  ret\n");

// 9.71: GrayFace's engine. The same ddraw.dll and the same data feel right with his MM6patch.dll and wrong with MM6 DX9's
//  patch, after everything about timing, turning, moving and looking was ported from his source - so his DLL itself now
//  runs the game (MM6.ini, his settings, all his hooks: GPL-2.0-or-later, Sergey Rozhenko, his source at
//  github.com/GrayFace/Misc), loaded by this one first, and this one adds on top only what his does not have and that
//  touches none of his places: the controller's analog movement and right-stick look. MM6 DX9's ddraw.dll treats the
//  game as running his patch (his mouse look, his keys, his mouse points). MM6_DX9.ini [General] GrayFaceEngine = 0: MM6
//  DX9's own patch alone, as before. Needs his MM6patch.dll (kept as MM6patch.dll.grayface - ddraw.dll puts it back).
extern "C" __declspec(dllexport) int MM6DX9_Hybrid() { return g_hybrid ? 1 : 0; }
// 9.73: his engine is inside MM6DX9.dll (resource 300: his MM6patch.dll 2.5.7, unchanged; 301: his Data\00 add.icons.lod).
//  Put next to MM6.exe when not there (a copy of his you already have is used first - MM6patch.dll or the
//  MM6patch.dll.grayface kept aside), so the game always runs on his engine, nothing to download or keep.
static HMODULE g_self = nullptr;
// 9.81: MM6Rebuilt.dll - the game's own functions rebuilt in C (from the decompile; kept private, not in this package):
//  when it is next to MM6.exe it is loaded here, after all of this patch's fixes are in place, and puts its functions in
//  place of MM6's (now: the party's movement outdoors, 0x464E40, with this patch's movement fixes written into it -
//  checked byte for byte against MM6's own code with these fixes on the game's memory). MM6_DX9.ini [General]
//  Rebuilt = 0: MM6's own code.
static void LoadRebuilt() {
    std::string f = Dir() + "MM6Rebuilt.dll";
    if (GetFileAttributesA(f.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    if (!GetPrivateProfileIntA("General", "Rebuilt", 1, (Dir() + "MM6_DX9.ini").c_str())) { Log("rebuilt: MM6Rebuilt.dll there, not used (MM6_DX9.ini [General] Rebuilt = 0)"); return; }
    HMODULE h = LoadLibraryA(f.c_str());
    typedef int (__cdecl* Inst)(HMODULE, char*, int);
    Inst in = h ? (Inst)GetProcAddress(h, "MM6R_Install") : nullptr;
    if (!in) { Log("rebuilt: MM6Rebuilt.dll could not be loaded (error %lu) - MM6's own code", GetLastError()); return; }
    char msg[512] = ""; int n = in(g_self, msg, sizeof msg);
    Log("rebuilt: %d of MM6's functions replaced by MM6Rebuilt.dll's - %s", n, msg);
}
static int IsHisPatch(const std::string& f) {   // (1 his, 0 MM6 DX9's own under that name, -1 none)
    HANDLE h = CreateFileA(f.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    int his = 0; DWORD sz = GetFileSize(h, NULL), got = 0;
    if (sz && sz < (64u << 20)) { std::vector<char> b(sz); if (ReadFile(h, b.data(), sz, &got, NULL) && got == sz) { static const char m[] = "MM6DX9-OWNPATCH"; his = std::search(b.begin(), b.end(), m, m + sizeof m - 1) == b.end() ? 1 : 0; } }
    CloseHandle(h); return his;
}
static bool LoadGrayFaceEngine() {
    return false;   // (9.74: his DLL is not used any more - his mouse look and movement are built into this patch)
    if (!GetPrivateProfileIntA("General", "GrayFaceEngine", 0, (Dir() + "MM6_DX9.ini").c_str())) return false;   // (9.74: off - his DLL is no longer used)
    std::string gf = Dir() + "MM6patch.dll", kept = gf + ".grayface";
    const char* from = "yours";
    if (IsHisPatch(gf) != 1) {
        if (IsHisPatch(kept) == 1 && CopyFileA(kept.c_str(), gf.c_str(), FALSE)) from = "yours (MM6patch.dll.grayface)";
        else { Log("engine: GrayFace's MM6patch.dll could not be put next to MM6.exe (error %lu) - MM6 DX9's own patch alone", GetLastError()); return false; }
    }
    std::string lod = Dir() + "Data\\00 add.icons.lod";
    // free mouse look on (his MouseLook, the middle button still switches it) - once, so a later choice of yours stays
    std::string mi = Dir() + "MM6.ini", di = Dir() + "MM6_DX9.ini";
    if (!GetPrivateProfileIntA("General", "FreeLookSet", 0, di.c_str())) {
        WritePrivateProfileStringA("Settings", "MouseLook", "1", mi.c_str());
        if (GetPrivateProfileIntA("Settings", "AlwaysStrafe", -1, mi.c_str()) < 0) WritePrivateProfileStringA("Settings", "AlwaysStrafe", "1", mi.c_str());
        WritePrivateProfileStringA("General", "FreeLookSet", "1", di.c_str());
        Log("engine: free mouse look on (MM6.ini MouseLook = 1; middle button toggles), strafing on the side keys (AlwaysStrafe)");
    }
    HMODULE h = LoadLibraryA(gf.c_str());
    if (h) Log("engine: GrayFace's MM6patch.dll loaded - %s", from);
    return h != NULL;
}
extern "C" void MM6DX9_AnalogOut2();
asm(".globl _MM6DX9_AnalogOut2\n"
    "_MM6DX9_AnalogOut2:\n"           // outdoors at 0x465B1C, after GrayFace's hook at 0x465B14 (mov [0x908CA4], ebx)
    "  pushal\n"
    "  leal 8(%esp),%ecx\n"          // (the saved ebp: y)
    "  leal 0x30(%esp),%eax\n"       // ([esp+0x10] of MM6: x)
    "  pushl %ebx\n  pushl %ecx\n  pushl %eax\n"
    "  call _MM6DX9_Analog\n"
    "  addl $12,%esp\n"
    "  popal\n"
    "  movl %ebx,0x908CA4\n"
    "  pushl $0x465B22\n  ret\n");
static int FixAnalogMove() {
    int n = 0;
    const uint8_t wo[8] = {0x8B, 0x74, 0x24, 0x1C, 0x8B, 0x44, 0x24, 0x34};
    const uint8_t w2[6] = {0x89, 0x1D, 0xA4, 0x8C, 0x90, 0x00};
    if (!IsBadReadPtr((void*)0x465B14, 8) && !memcmp((void*)0x465B14, wo, 8)) { if (JmpAt(0x465B14, (void*)MM6DX9_AnalogOut, 8)) n++; }
    else if (!IsBadReadPtr((void*)0x465B1C, 6) && !memcmp((void*)0x465B1C, w2, 6) && JmpAt(0x465B1C, (void*)MM6DX9_AnalogOut2, 6)) n++;   // (9.71: after GrayFace's hook)
    const uint8_t wi[10] = {0x8B, 0x44, 0x24, 0x2C, 0x89, 0x3D, 0xA4, 0x8C, 0x90, 0x00};
    if (!IsBadReadPtr((void*)0x4643FA, 10) && !memcmp((void*)0x4643FA, wi, 10)) {
        uint8_t b[10] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90}; *(int32_t*)(b + 1) = (int32_t)((uintptr_t)MM6DX9_AnalogIn - (0x4643FA + 5));
        if (Patch(0x4643FA, b, 10)) n++;
    }
    return n;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        g_self = self;
        volatile const char* keep = MARK; (void)keep;
        AddVectoredExceptionHandler(1, CrashVeh);                      // (8.94)
        if (LoadGrayFaceEngine()) {                                     // (9.71)
            g_hybrid = true;
            Log("engine: GrayFace's MM6patch.dll runs the game (GrayFaceEngine) - his timing, movement, turning, mouse look, keys and fixes; MM6 DX9's own additions go on top where they touch none of his");
        }
        // 9.72: on GrayFace's engine, everything of MM6 DX9's that he has too (his timing and moving, his fixes - MM6 DX9's
        //  were rebuilt from his read-me) is left to him; what only MM6 DX9 has goes on top: moved keys (MM6.ini [Controls]),
        //  ExeMods, MMExtension's map-script call, the controller's analog movement and look, the extra memory, chests
        //  filled down the columns, sprite frames' own times, house animations kept, the timers / hook fixes he has not.
        const bool own = !g_hybrid;
        if (own) Log(FixCurrentDirectory() ? "the current folder is the game's (KeepCurrentDirectory = 0)" : "the current folder left as it was (KeepCurrentDirectory)");
        if (own) Log(FixNoCD() ? "no CD needed - Anims\\Anims2.vid is in the game's folder (NoCD)" : "CD check as MM6 has it (NoCD = 0, or no Anims\\Anims2.vid)");
        if (own) Log(FixDataFiles() ? "DataFiles\\ files are used before icons.lod's (DataFiles)" : "DataFiles off (DataFiles = 0, or MM6's loader not as expected)");
        if (own) Log(HookCursors() ? "cursors: Data\\MouseCursorArrow.cur / MouseCursorTarget.cur used" : "cursors: MM6's own (no Data\\MouseCursor*.cur)");
        Log(FixChestVertical() ? "items go into chests down the columns (PlaceChestItemsVertically)" : "items go into chests along the rows, as MM6 has it");
        if (own) Log(FixPostponeIntro() ? "the intro movie is shown on New Game (NoIntro + PostponeIntro)" : "intro movie: not moved to New Game (NoIntro = 0 or PostponeIntro = 0)");
        Log(FixSFT() ? "fix: sprite animation frames each get their own time (FixSFT)" : "sprite animation timing as MM6 has it");
        Log(FixHouseAnimationRestart() ? "fix: a house's animation keeps playing when a topic is clicked (FixHouseAnimationRestart)" : "house animations restart on topics, as MM6 has it");
        if (own) Log("fix: a black potion already drunk is not used up - %d of 7 (FixBlackPotion)", FixBlackPotion());
        Log("controller: analog movement in any direction at any speed - %d of 2 places (outdoors, indoors)", FixAnalogMove());
        if (own) Log(FixCheckFreeSpace() ? "saving checks the free disk space first (CheckFreeSpace)" : "saving without a disk space check (CheckFreeSpace = 0, or not as expected)");
        Log(HookEvtRunner() ? "MM6's map-script runner (0x43C7C0): a proper call in place for MMExtension" : "MM6's map-script runner (0x43C7C0) not as expected - left alone");
        InitializeCriticalSection(&spCs);
        if (!own) {}
        // 9.75: walking stuttered while looking around standing was smooth: MM6's frame timer reads GetTickCount, which
        //  moves in 15.6 ms steps, and its step for the frame (0x4D51A0) is whole 1/128 s ticks - at an even frame rate the
        //  party moved 2, 2, 4, 2, 0... ticks' worth a frame, uneven steps you see only while moving. Back to MM6 DX9's
        //  precise clock (microseconds) and each frame's exact time as the step (SmoothMotion), with his double speed /
        //  turn-based logic inside it. MM6.ini GrayFaceTiming = 1: MM6's own coarse timer, as under his patch.
        else if (Ini("GrayFaceTiming", 0)) {
            Log(HookSpeedLikeGrayFace() ? "timing: as under GrayFace's patch - MM6's own clock and frame timer, his double speed / turn-based speed hook (GrayFaceTiming)" : "timing: MM6's own; the frame timer not as expected - no double speed");
        } else {
            Log(HookTimers() ? "MM6's clock taken - precise to the microsecond instead of 15.6 ms steps (double speed on F2 possible)" : "MM6's clock imports not as expected - no double speed");
            Log(HookFrameTimer() ? "smooth motion: MM6's frame timer gives each frame its exact time (SmoothMotion)" : "smooth motion: MM6's frame timer left as it is (SmoothMotion = 0, or not as expected)");
        }
        if (own) TurnSpeedApply(); Log("turning speed: %d %% (double speed %d %%) - TurnSpeedNormal / TurnSpeedDouble", Ini("TurnSpeedNormal", 100), Ini("TurnSpeedDouble", 120));
        if (own) Log(HookMusic() ? "music: from files (Music\\N.mp3 / Sounds\\N.mp3) instead of the CD" : "music: the CD calls left as MM6 has them");
        if (own) Log(HookArchives() ? "archives: Data\\*.<archive>.lod looked in first (mods, map fixes)" : "archives: MM6's archive lookup not as expected - extra archives not used");
        if (own) Log(FixWaterWalk() ? "fix: Water Walk takes its spell point every 20 minutes (FixWaterWalkManaDrain)" : "fix: Water Walk drain left as MM6 has it");
        if (own) Log(FixBuffs() ? "fix: a stronger buff replaces a weaker, longer one (FixStrongerBuffs)" : "fix: buffs left as MM6 has them");
        if (own) Log(FixScholar() ? "fix: a Scholar in the party gives +5 %% experience (FixScholar)" : "fix: Scholar left as MM6 has it");
        if (own) Log(FixMonsterSpells() ? "fix: monsters' spells do their own kind of damage, not always Fire (FixMonsterSpells)" : "fix: monster spell damage left as MM6 has it");
        if (own) { int c = FixConditionSpells(); Log("fix: condition cures reach back 1 hour / 1 day per skill point at Expert / Master - %d of 6 spells (FixConditionSpells)", c); }
        if (own) Log(FixTownPortal() ? "fix: Town Portal takes the turn only when a town is picked, no extra save (FixTownPortal)" : "fix: Town Portal left as MM6 has it");
        if (own) Log(FixAOEParalyzed() ? "fix: area spells hurt paralyzed monsters (FixAOEParalyzed)" : "fix: area spells left as MM6 has them");
        if (own) Log(FixRecoveryEnchant() ? "fix: the \"of Recovery\" enchantment shortens recovery (FixRecoveryEnchant, IncreaseRecoveryRateStrength)" : "fix: \"of Recovery\" left as MM6 has it");
        if (own) Log(FixInactiveAttack() ? "fix: a recovering character can't attack - the next ready one does (FixInactivePlayersActing)" : "fix: attack key left as MM6 has it");
        if (own) Log(FixScrolls() ? "fix: a recovering character can't read scrolls (FixInfiniteScrolls)" : "fix: scrolls left as MM6 has them");
        if (own) Log(FixQuickSpell() ? "fix: the Quick Spell key checks the spell's own school (FixQuickSpellCost)" : "fix: Quick Spell check left as MM6 has it");
        if (own) Log(FixParalyze() ? "fix: monsters' Paralyze works on the party (FixParalyze)" : "fix: monsters' Paralyze left as MM6 has it");
        if (own) Log(FixFingerOfDeath() ? "fix: Finger of Death kills give experience (FixFingerOfDeath)" : "fix: Finger of Death left as MM6 has it");
        if (own) Log(FixEnchantResist() ? "fix: weapon enchantments' fire / cold / electricity / poison damage meets monsters' resistances (FixEnchantResist)" : "fix: weapon enchantment damage left as MM6 has it");
        if (own) Log(FixEvtNoPlayer() ? "fix: with no one ready, an event uses one character throughout (FixEvtNoPlayer)" : "fix: events with no one ready left as MM6 has them");
        if (own) Log(FixChestNoPlayer() ? "fix: chests open with no one ready (FixChestNoPlayer)" : "fix: chests left as MM6 has them");
        if (own) Log(FixHitSwitch() ? "fix: a hit with no recovery doesn't move the selection (FixHitSwitch)" : "fix: hit selection left as MM6 has it");
        if (own) Log(FixSmackVolume() ? "fix: videos play at the Sound volume (FixSmackVolume)" : "fix: video volume left as MM6 has it (or smackw32.dll not loaded yet)");
        if (own) Log(FixTownPortalPause() ? "fix: the game is paused while the Town Portal list is open (FixTownPortalPause)" : "fix: Town Portal pause left as MM6 has it");
        if (own) Log(FixDualWield() ? "fix: a second-hand weapon doesn't add its recovery again (FixDualWeaponsRecovery)" : "fix: dual wielding left as MM6 has it");
        if (own) Log(FixWeaponNPCDelay() ? "fix: Armsmaster / Weaponsmaster speed up attacks (FixWeaponNPCDelay)" : "fix: weapon NPCs and attack delay left as MM6 has them");
        if (own) Log(FixStarburst() ? "fix: Starburst / Meteor Shower don't target monsters beyond arrow range (FixStarburst)" : "fix: Starburst / Meteor Shower left as MM6 has them");
        if (own) Log(FixMovieSkip() ? "fix: Esc skips the ending movies and the first intro (FixMovieSkip)" : "fix: movie skipping left as MM6 has it");
        if (own) Log(FixShopNoPlayer() ? "fix: shop item screens need a selected character (FixShopNoPlayer)" : "fix: shop item screens left as MM6 has them");
        if (own) Log(FixBuffTimeText() ? "fix: durations with days leave seconds out (FixBuffTimeText)" : "fix: duration text left as MM6 has it");
        if (own) Log(FixEnchantItemPause() ? "fix: the game pauses on the item spell screen (FixEnchantItemPause)" : "fix: item spell screen left as MM6 has it");
        if (own) Log(FixRestWaitRecovery() ? "fix: waiting on the Rest screen lets characters recover (FixRestWaitRecovery)" : "fix: Rest screen waiting left as MM6 has it");
        if (own) Log(FixTurnBasedTime() ? "fix: a turn-based round moves the clock as far as its recovery takes in real time (FixTurnBasedTime)" : "fix: turn-based time left as MM6 has it");
        if (own) if (!FixSpellCosts()) Log("fix: spell costs left as MM6.exe has them");
        { int k = HookKeys(); Log(k > 0 ? "keys: %d moved key(s) from MM6.ini [Controls] in use (movement, controller buttons)" : k == 0 ? "keys: MM6's own keys (no moved keys in MM6.ini [Controls])" : "keys: MM6's key imports not as expected - moved keys not used", k); }
        Log("right button as Esc in houses / talks / entrances / messages: %s (ExitDialogsWithRightButton); simple messages closed only by Esc, Enter, Space or a click: %s (DontSkipSimpleMessage)", exitRmb > 0 ? "on" : "off", keepMsg > 0 ? "on" : "off");
        if (own) { int mb = MorePoolMemory(); if (mb > 0) Log("memory: MM6's memory block %d MB instead of 25 MB (MemoryPoolMB)", mb); else Log(mb == 0 ? "memory: MM6's own 25 MB block (MemoryPoolMB)" : "memory: MM6's memory block not as expected (or no room) - left at 25 MB"); }
        MoreMemoryHacks();
        if (own) Log((keysHooked = HookKeysProc()) ? "mouse look: GrayFace's, from MM6's main loop before its keys (0x453AD3) - cursor or raw (MouseSensitivityDirectMul), his sensitivity, limits and rounding" : "mouse look: MM6's main loop not as expected at 0x453AD3");
        lookHooked = HookLook(); Log(lookHooked ? "mouse / controller look: put into MM6's facing on MM6's own thread, right before its movement (nothing lost)" : "mouse / controller look: MM6's movement calls not as expected - written from outside as before");
        if (own) { int r = FixAlwaysRun(); Log(r == 1 ? "running: the party runs, Shift walks (AlwaysRun%s)" : r == 0 ? "running: the party walks, Shift runs (AlwaysRun = 0)%s" : "running: MM6's running code not as expected - left alone%s", Ini("CapsLockToggleRun", 0) ? "; Caps Lock turns it around (CapsLockToggleRun)" : ""); }
        if (own) Log(FixBlasterRecovery() ? "fix: bows and blasters keep a least recovery of %d (BlasterRecovery)" : "fix: bow / blaster recovery left as MM6 has it", Ini("BlasterRecovery", 5));
        if (own) Log("turn-based: monsters' turn x%d, party's x%d (TurnBasedSpeed / TurnBasedPartySpeed; needs SmoothMotion)", Ini("TurnBasedSpeed", 1), Ini("TurnBasedPartySpeed", 1));
        if (own) Log(FixReputationNumber() ? "the stats screen shows reputation with its number (ReputationNumber)" : "reputation shown as MM6 has it");
        if (own) Log("wands: %d of 3 places - an empty wand breaks and stays (KeepEmptyWands)", FixKeepEmptyWands());
        if (own) Log(FixConditionPriorities() ? "fix: the faces show the most severe condition (FixConditionPriorities)" : "faces show conditions in MM6's order");
        if (own) Log(FixNoDeathMovie() ? "death movie left out (NoDeathMovie)" : "death movie as MM6 has it (NoDeathMovie = 0)");
        if (own) { int n = FixNoIntro(); Log("intro: %s%s", n & 1 ? "the intro movie left out (NoIntro)" : "the intro movie plays (NoIntro = 0)", n & 2 ? ", the logos too (NoIntroLogos)" : ""); }
        if (own) Log(FixWinScreenDelay() ? "the winning screen takes input after %d ms (WinScreenDelay; MM6: 5000)" : "winning screen delay as MM6 has it", Ini("WinScreenDelay", 500));
        if (own) Log(FixNoPlayerSwap() ? "fix: Ctrl + click no longer swaps characters (NoPlayerSwap)" : "Ctrl + click swaps characters as MM6 has it");
        if (own) { int n = FixTimers(); Log(n == 4 ? "fix: GrayFace's timer fix - map refills, wells and daily events keep their countdown across visits, kept in the save (FixTimers)" : "fix: map timers left as MM6 has them (FixTimers = 0, or not as expected - %d of 4)", n); }
        if (own) { int t = 0, n = FixGrayFaceHooks(&t); Log("fix: %d of %d of GrayFace's hook fixes (facet bounds, facets without vertexes, door toggle, map change and exit crashes, global.txt / intro.str bounds, blasters and spells hitting rats, shops buying blasters, travel gold, flying travel dialog, Lloyd / Town Portal autosaves, Hive quick save, Charm at Master, buying with no one active, monsters walking into lava, tiny sprite crash, Prismatic Light beam)", n, t); }
        if (own) { int n = FixGrayFaceSmall(); Log("fix: %d of 26 of GrayFace's small MM6.exe fixes (snow and strafing, dungeon view distance, TFT animation, right button and time, indoor overflow crash, games.lod search, red broken items, evt skills, txt bounds, map cleared twice, leak, unskippable movies, scroll targets, Town Portal autosave, smooth turning default)", n); }
        if (own) { int n = g_fixMoveN = FixMovement(); Log(n ? "fix: GrayFace's movement rounding fix - the party, monsters and flying objects keep what is below a unit from frame to frame, the jump lowered to match (FixMovement, %d of 38 places)" : "fix: movement rounding left as MM6 has it (FixMovement = 0, or not as expected)", n); }
        if (own) Log(FixPlaceItemsVertically() ? "items go into the backpack down the columns (PlaceItemsVertically)" : "items go into the backpack along the rows, as MM6 has it");
        if (own) Log(FixSmoothTurn() ? "turning: smooth (keys, controller, mouse look - SmoothTurn)" : "turning: MM6's own turn steps (SmoothTurn = 0, or MM6 not as expected)");
        if (own) Log(HookStrafe() ? "strafing: %s; in mouse look %s (AlwaysStrafe / NormalStrafe)" : "strafing: MM6's key handler not as expected - as MM6 has it%s%s", strafeAlways ? "left / right step sideways, Ctrl turns" : "left / right turn, Ctrl steps sideways", strafeAlways || !strafeNormal ? "always sideways" : "as the keys");
        if (own) LoadRebuilt();
        if (HookAfterLoad()) Log("MM6.exe 1.2 as expected - ExeMods loaded right after this patch");
        else Log("MM6.exe not as expected at 0x4B8DEA - ExeMods not loaded by this patch");
    }
    return TRUE;
}
