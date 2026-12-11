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

BOOL WINAPI DllMain(HINSTANCE, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        volatile const char* keep = MARK; (void)keep;
        if (HookAfterLoad()) Log("MM6.exe 1.2 as expected - ExeMods loaded right after this patch");
        else Log("MM6.exe not as expected at 0x4B8DEA - ExeMods not loaded by this patch");
    }
    return TRUE;
}
