// 4.79: a crash log of our own - MM6_DX9_crash.log next to MM6.exe.
// When the game dies with an unhandled exception (an access violation and the like), this writes what is needed to
// find the cause: the exception and where it happened (module + offset, e.g. MM6.exe+0x8A3C1 or d3d9.dll+0x1F00), the
// registers, the call stack (frame chain and return addresses found on the stack, each as module + offset), what the
// game was doing (screen, map, graphics mode, controller / menus) and the last lines MM6 DX9 noted before it - plus
// the loaded modules with their versions' places. Then it passes the crash on to the handler that was there before
// (MMExtension's ErrorLog.txt, Windows' report), so nothing else changes.
// Our handler is put back in front now and then: GrayFace's patch and MMExtension install theirs after we start.
#include "common.h"
#include <tlhelp32.h>
#include <string>
extern "C" const char g_marker[];


// ---------------------------------------------------------------- the last lines (Log and the render log)
static CRITICAL_SECTION ringCs; static bool ringInit = false;
static char ring[96][240]; static int ringPos = 0, ringN = 0;
void Crash_Note(const char* s) {
    if (!ringInit) return;
    EnterCriticalSection(&ringCs);
    SYSTEMTIME t; GetLocalTime(&t);
    snprintf(ring[ringPos], sizeof ring[0], "%02d:%02d:%02d.%03d %s", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, s);
    ringPos = (ringPos + 1) % 96; if (ringN < 96) ringN++;
    LeaveCriticalSection(&ringCs);
}

// ---------------------------------------------------------------- module + offset
static bool ModuleOf(uintptr_t a, char* name, size_t n, uintptr_t& base) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) || !m) return false;
    char p[MAX_PATH]; if (!GetModuleFileNameA(m, p, MAX_PATH)) return false;
    const char* s = strrchr(p, '\\'); s = s ? s + 1 : p;
    snprintf(name, n, "%s", s); base = (uintptr_t)m;
    return true;
}
static std::string Where(uintptr_t a) {
    char nm[MAX_PATH], b[MAX_PATH + 48]; uintptr_t base = 0;
    if (ModuleOf(a, nm, sizeof nm, base)) snprintf(b, sizeof b, "%08X  %s+0x%X", (unsigned)a, nm, (unsigned)(a - base));
    else snprintf(b, sizeof b, "%08X  (no module)", (unsigned)a);
    return b;
}
static bool Readable(uintptr_t a, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void*)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return a + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static bool Executable(uintptr_t a) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void*)a, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    return (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}
static const char* CodeName(DWORD c) {
    switch (c) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation (memory that may not be read / written)";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds exceeded";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned data";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "float division by zero";
    case EXCEPTION_FLT_INVALID_OPERATION: return "invalid float operation";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error (a file could not be read)";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case 0xC0000409: return "stack buffer overrun / fail fast";
    case 0xC0000374: return "heap corruption";
    case 0xE06D7363: return "C++ exception";
    }
    return "unknown";
}

// ---------------------------------------------------------------- the log
static LPTOP_LEVEL_EXCEPTION_FILTER prevFilter = nullptr;
static volatile LONG inCrash = 0;
static void W(FILE* f, const char* fmt, ...) { va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); }

static void WriteLog(EXCEPTION_POINTERS* ep) {
    std::string fn = ExeDirPath() + "MM6_DX9_crash.log";
    // the newest crash first in a fresh file; the one before kept as MM6_DX9_crash.old.log
    std::string old = ExeDirPath() + "MM6_DX9_crash.old.log";
    MoveFileExA(fn.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
    FILE* f = fopen(fn.c_str(), "w");
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    EXCEPTION_RECORD* r = ep ? ep->ExceptionRecord : nullptr;
    CONTEXT* c = ep ? ep->ContextRecord : nullptr;
    W(f, "MM6 DX9 crash log - %04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    W(f, "%s | thread %lu%s", g_marker, GetCurrentThreadId(), "");
    W(f, "Please send this file (and ErrorLog.txt, MM6_DX9_render.log) - it shows where the game stopped.");
    W(f, "");
    if (r) {
        W(f, "EXCEPTION  %08X  %s%s", (unsigned)r->ExceptionCode, CodeName(r->ExceptionCode), (r->ExceptionFlags & EXCEPTION_NONCONTINUABLE) ? " (not continuable)" : "");
        W(f, "  at       %s", Where((uintptr_t)r->ExceptionAddress).c_str());
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
            ULONG_PTR k = r->ExceptionInformation[0];
            W(f, "  memory   %s %08X%s", k == 0 ? "reading" : k == 1 ? "writing" : "executing", (unsigned)r->ExceptionInformation[1],
              r->ExceptionInformation[1] < 0x10000 ? "  (a null / near-null pointer)" : "");
        }
        // the code bytes at the place (helps to tell the instruction)
        uintptr_t ip = (uintptr_t)r->ExceptionAddress;
        if (Readable(ip, 16)) {
            char b[80] = {0}; int o = 0;
            for (int i = 0; i < 16; i++) o += snprintf(b + o, sizeof b - o, "%02X ", ((uint8_t*)ip)[i]);
            W(f, "  code     %s", b);
        }
    }
#if defined(_M_IX86) || defined(__i386__)
    if (c) {
        W(f, "");
        W(f, "REGISTERS");
        W(f, "  EAX %08X  EBX %08X  ECX %08X  EDX %08X", (unsigned)c->Eax, (unsigned)c->Ebx, (unsigned)c->Ecx, (unsigned)c->Edx);
        W(f, "  ESI %08X  EDI %08X  EBP %08X  ESP %08X", (unsigned)c->Esi, (unsigned)c->Edi, (unsigned)c->Ebp, (unsigned)c->Esp);
        W(f, "  EIP %08X  EFLAGS %08X", (unsigned)c->Eip, (unsigned)c->EFlags);
        // each register that points into a module
        const struct { const char* n; DWORD v; } regs[] = {{"EAX", c->Eax}, {"EBX", c->Ebx}, {"ECX", c->Ecx}, {"EDX", c->Edx}, {"ESI", c->Esi}, {"EDI", c->Edi}};
        for (auto& g : regs) { char nm[MAX_PATH]; uintptr_t b; if (ModuleOf(g.v, nm, sizeof nm, b)) W(f, "  %s -> %s", g.n, Where(g.v).c_str()); }
        W(f, "");
        W(f, "CALL STACK (frame chain)");
        W(f, "  0  %s", Where(c->Eip).c_str());
        uintptr_t bp = c->Ebp; int n = 1;
        for (; n < 40 && bp && Readable(bp, 8); n++) {
            uintptr_t ret = ((uintptr_t*)bp)[1], next = ((uintptr_t*)bp)[0];
            if (!Executable(ret)) break;
            W(f, " %2d  %s", n, Where(ret).c_str());
            if (next <= bp) break;
            bp = next;
        }
        // 9.83: the stack itself around ESP (every word, with the module a code address is in) and what the memory at EIP
        //  is (free / reserved / committed, its protection and allocation) - a jump into freed hook code shows here
        W(f, "");
        {
            MEMORY_BASIC_INFORMATION mi = {};
            if (VirtualQuery((void*)c->Eip, &mi, sizeof mi))
                W(f, "MEMORY AT EIP  base %08X, allocated at %08X, size %X, state %s, protection %X (allocated as %X), type %s", (unsigned)(uintptr_t)mi.BaseAddress, (unsigned)(uintptr_t)mi.AllocationBase, (unsigned)mi.RegionSize,
                  mi.State == MEM_FREE ? "free" : mi.State == MEM_RESERVE ? "reserved" : mi.State == MEM_COMMIT ? "committed" : "?", (unsigned)mi.Protect, (unsigned)mi.AllocationProtect,
                  mi.Type == MEM_IMAGE ? "image" : mi.Type == MEM_MAPPED ? "mapped" : mi.Type == MEM_PRIVATE ? "private" : "-");
        }
        W(f, "STACK WORDS (ESP-20 .. ESP+9C)");
        for (int i = -8; i < 40; i++) {
            uintptr_t a2 = c->Esp + i * 4;
            if (!Readable(a2, 4)) continue;
            uintptr_t v = *(uintptr_t*)a2;
            W(f, "  ESP%c%04X  %08X%s%s", i < 0 ? '-' : '+', (unsigned)(i < 0 ? -i * 4 : i * 4), (unsigned)v, v >= 0x10000 && Executable(v) ? "  " : "", v >= 0x10000 && Executable(v) ? Where(v).c_str() : "");
        }
        W(f, "");
        W(f, "RETURN ADDRESSES ON THE STACK (from ESP; also where the frame chain is missing)");
        uintptr_t sp = c->Esp; int found = 0;
        for (int i = 0; i < 1024 && found < 48 && Readable(sp + i * 4, 4); i++) {
            uintptr_t v = ((uintptr_t*)sp)[i];
            if (v < 0x10000 || !Executable(v)) continue;
            // a return address: the byte before is (likely) the end of a CALL
            if (!Readable(v - 6, 6)) continue;
            const uint8_t* p = (const uint8_t*)v;
            bool call = p[-5] == 0xE8 || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10);
            if (!call) continue;
            W(f, "  ESP+%04X  %s", i * 4, Where(v).c_str());
            found++;
        }
    }
#endif
    // what the game was doing
    W(f, "");
    W(f, "GAME STATE");
    int scr = Gfx_Screen();
    W(f, "  MM6 screen %d (0 game view, 1 game menu, 3 info pages, 5 rest, 7 character, 8 spellbook, 13 house, -1 unknown)", scr);
    int where = 0, menuCode = 0;
    if (Readable(0x6107D4, 4)) where = *(const int*)0x6107D4;
    if (Readable(0x5F811C, 4)) menuCode = *(const int*)0x5F811C;
    W(f, "  map: %s | main menu code %d%s", where == 1 ? "indoors" : where == 2 ? "outdoors" : "none", menuCode, menuCode == -1 ? " (in the game)" : " (title / main menu)");
    W(f, "  graphics output %s | GPU world %s | RTX menu world %s | HUD style %s | smooth menus %s",
      g_cfg.dx9Output == 2 ? "RTX Remix" : "Direct3D 9", g_cfg.gpuWorld ? "on" : "off", g_cfg.rtxMenuWorld ? "on" : "off", g_cfg.hudStyle ? "on" : "off", g_cfg.smoothMenus ? "on" : "off");
    W(f, "  last enhancer picture %d ms ago | controller %s (%s interface) | MM6 DX9 menu %s",
      GePresent_FrameAge(), Pad_Connected() ? "connected" : "not connected", Pad_InUse() ? "controller" : "keyboard & mouse", Menu_IsOpen() ? "open" : "closed");
    W(f, "  uptime %lu s", (unsigned long)(GetTickCount() / 1000));
    // the last lines
    W(f, "");
    W(f, "LAST LINES BEFORE THE CRASH (MM6 DX9's log and render log, newest last)");
    if (ringInit) {
        int start = (ringPos - ringN + 96) % 96;
        for (int i = 0; i < ringN; i++) W(f, "  %s", ring[(start + i) % 96]);
    }
    // the modules
    W(f, "");
    W(f, "MODULES (base, size, file)");
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32 me; me.dwSize = sizeof me;
        for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me))
            W(f, "  %08X  %8X  %s", (unsigned)(uintptr_t)me.modBaseAddr, (unsigned)me.modBaseSize, me.szExePath);
        CloseHandle(snap);
    }
    fclose(f);
}

static LONG WINAPI Filter(EXCEPTION_POINTERS* ep) {
    if (InterlockedExchange(&inCrash, 1) == 0) {
        WriteLog(ep);
        Diag("CRASH - details in MM6_DX9_crash.log next to MM6.exe");
    }
    if (prevFilter && prevFilter != Filter) return prevFilter(ep);
    return EXCEPTION_CONTINUE_SEARCH;
}

void Crash_Install() {
    if (!ringInit) { InitializeCriticalSection(&ringCs); ringInit = true; }
    LPTOP_LEVEL_EXCEPTION_FILTER p = SetUnhandledExceptionFilter(Filter);
    if (p != Filter) prevFilter = p;
}
// put ours back in front if someone installed theirs since (theirs is called after ours)
void Crash_Tick() {
    static DWORD last = 0; DWORD now = GetTickCount();
    if (now - last < 3000) return;
    last = now;
    LPTOP_LEVEL_EXCEPTION_FILTER p = SetUnhandledExceptionFilter(Filter);
    static int told = 0;
    if (p != Filter && p) { prevFilter = p; if (told++ < 3) Log("crash log: another crash handler was installed - ours goes first, then it"); }
}
