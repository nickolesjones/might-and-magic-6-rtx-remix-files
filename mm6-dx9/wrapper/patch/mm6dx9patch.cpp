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

static const char* MARK = "MM6DX9-OWNPATCH 1";   // (launch.exe tells this DLL from GrayFace's by this text)

static std::string Dir() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0; else p[0] = 0;
    return p;
}
static void Log(const char* fmt, ...) {
    static bool first = true;
    FILE* f = fopen((Dir() + "MM6_DX9_patch.log").c_str(), first ? "wb" : "ab"); if (!f) return;
    if (first) { fprintf(f, "MM6 DX9 Patch (MM6 DX9's own MM6patch.dll) - %s\r\n", MARK); first = false; }
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputs("\r\n", f); fclose(f);
}

extern "C" __declspec(dllexport) int MM6DX9_OwnPatch() { return 1; }   // (8.92: ddraw.dll tells this patch from GrayFace's)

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
    if (code != EXCEPTION_ACCESS_VIOLATION || eip < 0x401000 || eip >= 0x4B9000 || InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    FILE* f = fopen((Dir() + "MM6_DX9_patch.log").c_str(), "ab"); if (!f) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = e->ContextRecord;
    fprintf(f, "CRASH in MM6.exe at %08X - %s %08X\r\n", (unsigned)eip, e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading", (unsigned)e->ExceptionRecord->ExceptionInformation[1]);
    fprintf(f, "  EAX %08lX EBX %08lX ECX %08lX EDX %08lX ESI %08lX EDI %08lX EBP %08lX ESP %08lX\r\n", c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    Dump(f, "code before/at", eip - 48, 64);
    Dump(f, "stack", c->Esp, 256);
    Dump(f, "[ESI]", c->Esi, 64); Dump(f, "[EDI]", c->Edi, 64); Dump(f, "[EBP]", c->Ebp, 32);
    Dump(f, "collision 6A71A0", 0x6A71A0, 0x90);   // (MM6's bounce state: object position, speed, what was hit at 6A7220)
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
typedef BOOL (WINAPI* QPC_t)(LARGE_INTEGER*); typedef DWORD (WINAPI* GTC_t)();
static QPC_t realQPC = nullptr; static GTC_t realGTC = nullptr;
static CRITICAL_SECTION spCs; static int spMul = 1;
static LONGLONG qBaseR = 0, qBaseV = 0; static DWORD tBaseR = 0, tBaseV = 0;
static BOOL WINAPI Hk_QPC(LARGE_INTEGER* p) {
    BOOL r = realQPC(p); if (!r || !p || spMul == 1) { if (r && p && spMul == 1 && qBaseR) { EnterCriticalSection(&spCs); p->QuadPart = qBaseV + (p->QuadPart - qBaseR); LeaveCriticalSection(&spCs); } return r; }
    EnterCriticalSection(&spCs); p->QuadPart = qBaseV + (p->QuadPart - qBaseR) * spMul; LeaveCriticalSection(&spCs); return r;
}
static DWORD WINAPI Hk_GTC() {
    DWORD t = realGTC(); if (!tBaseR) return t;
    EnterCriticalSection(&spCs); DWORD v = tBaseV + (t - tBaseR) * (DWORD)spMul; LeaveCriticalSection(&spCs); return v;
}
extern "C" __declspec(dllexport) void MM6DX9_Speed(int mul) {
    if (mul < 1) mul = 1; if (mul > 4) mul = 4;
    EnterCriticalSection(&spCs);
    LARGE_INTEGER now; realQPC(&now); DWORD t = realGTC();
    // (the time MM6 sees now stays where it is; from here on it runs at the new rate)
    LONGLONG vq = qBaseR ? qBaseV + (now.QuadPart - qBaseR) * spMul : now.QuadPart;
    DWORD vt = tBaseR ? tBaseV + (t - tBaseR) * (DWORD)spMul : t;
    qBaseR = now.QuadPart; qBaseV = vq; tBaseR = t; tBaseV = vt; spMul = mul;
    LeaveCriticalSection(&spCs);
}
extern "C" __declspec(dllexport) int MM6DX9_GetSpeed() { return spMul; }
static bool HookTimers() {
    InitializeCriticalSection(&spCs);
    void** q = (void**)0x4B906C; void** g = (void**)0x4B9080;
    if (IsBadReadPtr(q, 4) || IsBadReadPtr(g, 4) || !*q || !*g) return false;   // (whatever is there - Windows' compatibility layer may stand in between)
    realQPC = (QPC_t)*q; realGTC = (GTC_t)*g;
    DWORD old;
    if (!VirtualProtect(q, 4, PAGE_READWRITE, &old)) return false; *q = (void*)Hk_QPC; VirtualProtect(q, 4, old, &old);
    if (!VirtualProtect(g, 4, PAGE_READWRITE, &old)) return false; *g = (void*)Hk_GTC; VirtualProtect(g, 4, old, &old);
    return true;
}
BOOL WINAPI DllMain(HINSTANCE, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        volatile const char* keep = MARK; (void)keep;
        AddVectoredExceptionHandler(1, CrashVeh);                      // (8.94)
        Log(HookEvtRunner() ? "MM6's map-script runner (0x43C7C0): a proper call in place for MMExtension" : "MM6's map-script runner (0x43C7C0) not as expected - left alone");
        Log(HookTimers() ? "MM6's clock taken (double speed on F2 possible)" : "MM6's clock imports not as expected - no double speed");
        if (HookAfterLoad()) Log("MM6.exe 1.2 as expected - ExeMods loaded right after this patch");
        else Log("MM6.exe not as expected at 0x4B8DEA - ExeMods not loaded by this patch");
    }
    return TRUE;
}
