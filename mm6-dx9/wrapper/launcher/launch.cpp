#include <functional>
// launch.exe - starts Might and Magic VI with the Direct3D 9 / controller layer.
// The layer (ddraw.dll) is embedded in this exe and is installed next to MM6.exe
// automatically; any other ddraw.dll already there is kept as ddraw.dll.original.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <urlmon.h>
#include <wininet.h>
#include <string>
#include <math.h>
#include "laa.h"
#include <vector>
#include <algorithm>
#include <zlib.h>
#include <cstdint>

static const char* MARKER = "MM6DX9-WRAPPER";
static const char* TITLE = "Might and Magic VI - DX9 launcher";

static std::string Dir() {
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0;
    return p;
}
static bool Exists(const std::string& f) { return GetFileAttributesA(f.c_str()) != INVALID_FILE_ATTRIBUTES; }

static bool ReadFile(const std::string& f, std::vector<char>& out) {
    HANDLE h = CreateFileA(f.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD sz = GetFileSize(h, NULL), rd = 0;
    out.resize(sz);
    BOOL ok = ::ReadFile(h, out.data(), sz, &rd, NULL);
    CloseHandle(h);
    return ok && rd == sz;
}

static bool Contains(const std::vector<char>& d, const char* s) {
    size_t n = strlen(s);
    if (d.size() < n) return false;
    for (size_t i = 0; i + n <= d.size(); i++) if (!memcmp(&d[i], s, n)) return true;
    return false;
}

// Writes an embedded resource to a file if it's missing or different. 0 ok, 1 needs admin, 2 error
static int WriteResource(int id, const std::string& target, std::string& err) {
    HRSRC r = FindResourceA(NULL, MAKEINTRESOURCEA(id), (LPCSTR)RT_RCDATA);
    if (!r) { err = "An embedded file is missing from launch.exe."; return 2; }
    DWORD sz = SizeofResource(NULL, r);
    const char* data = (const char*)LockResource(LoadResource(NULL, r));
    std::vector<char> cur;
    if (ReadFile(target, cur) && cur.size() == sz && !memcmp(cur.data(), data, sz)) return 0;
    HANDLE h = CreateFileA(target.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE && (GetLastError() == ERROR_SHARING_VIOLATION || GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_USER_MAPPED_FILE)) {
        // 9.30: in use (an MM6.exe still running, a virus scanner) or read-only - the old copy moved aside, a new one written
        std::string old = target + ".old"; SetFileAttributesA(target.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileA(old.c_str());
        if (MoveFileExA(target.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) h = CreateFileA(target.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED) return 1;
        err = "Could not write " + target + " (error " + std::to_string(e) + ")."; return 2;
    }
    DWORD wr = 0; WriteFile(h, data, sz, &wr, NULL); CloseHandle(h);
    if (wr != sz) { err = "Could not write " + target + " completely."; return 2; }
    return 0;
}

// The Graphics Enhancer's Full HD world is fixed at 1920x1080 in Scripts\Modules\MM6GE_57_FullHD.lua. Its native
// DLLs take any size up to a 4096-pixel row pitch and 1592 rows, so the line is extended to read the size chosen in
// MM6 DX9's Graphics tab (MM6DX9Bridge.cfg: FullHDHeight=1440 -> 2560x1440, row pitch 4096). Backup: *.lua.orig.
static const char* FHD_LINE = "local W, H, SHIFT = 1920, 1080, 11";
static const char* FHD_MARK_ANY = "-- MM6 DX9: Full HD size";
static const char* FHD_MARK = "-- MM6 DX9: Full HD size v3";
static int PatchFullHDSize(const std::string& dir) {
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;                                   // no enhancer: nothing to do
    std::string t(d.begin(), d.end());
    if (t.find(FHD_MARK) != std::string::npos) return 0;              // done before
    size_t old = t.find(FHD_MARK_ANY);                                // an older version (2.2 - 2.8): two lines
    if (old != std::string::npos) {
        size_t e1 = t.find('\n', old), e2 = e1 == std::string::npos ? e1 : t.find('\n', e1 + 1);
        if (e2 == std::string::npos) return 0;
        t.erase(old, e2 + 1 - old);
    }
    size_t at = t.find(FHD_LINE);
    if (at == std::string::npos) return 0;                            // another version: leave it alone
    size_t eol = t.find('\n', at);
    if (eol == std::string::npos) return 0;
    bool crlf = eol > 0 && t[eol - 1] == '\r';
    // The enhancer's Full HD DLL takes up to 4096 pixels per row and 1592 rows: 2560x1440 and 2816x1584 fit, 4K does not.
    // WorldWidth / WorldHeight: written by launch.exe from Full HD resolution (height) and Aspect ratio (width).
    std::string add = std::string(FHD_MARK) + " (MM6DX9Bridge.cfg WorldWidth x WorldHeight, set by launch.exe)\n"
        "do local f = io.open(AppPath .. \"MM6DX9Bridge.cfg\", \"r\"); if f then local c = f:read(\"*a\") or \"\"; f:close();"
        " local w, h = tonumber(c:match(\"WorldWidth%s*=%s*(%d+)\")), tonumber(c:match(\"WorldHeight%s*=%s*(%d+)\"));"
        " if not (w and h) then h = tonumber(c:match(\"FullHDHeight%s*=%s*(%d+)\")); w = h == 1440 and 2560 or h == 1584 and 2816 or nil end;"
        " if w and h and w <= 4096 and h >= 480 and h <= 1592 and w * 3 >= h * 4 then W, H, SHIFT = w, h, w > 2048 and 12 or 11 end end end\n";
    if (crlf) for (size_t p = 0; (p = add.find('\n', p)) != std::string::npos; p += 2) add.insert(p, "\r");
    t.insert(eol + 1, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// The Graphics Enhancer's 3D decorations (Scripts\Modules\MM6GE_36_Ships3D.lua) get the extra kinds listed in
// MM6DX9_3D_Kinds.lua (from MM6_3D_Decorations.zip): one line before its dungeon-torch entry, which must stay last.
// Without that file the line does nothing. Backup: *.lua.orig.
static int PatchShips3DKinds(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: more decorations as 3D models";
    static const char* BEFORE = "-- dungeon wall torches (DecList";
    std::string f = dir + "Scripts\\Modules\\MM6GE_36_Ships3D.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    size_t at = t.find(BEFORE);
    if (at == std::string::npos || (at > 0 && t[at - 1] != '\n')) return 0;
    bool crlf = at > 1 && t[at - 2] == '\r';
    std::string add = std::string(MARK) + " (Scripts\\Modules\\MM6DX9_3D_Kinds.lua)\n"
        "do local ok, extra = pcall(require, \"MM6DX9_3D_Kinds\"); if ok and type(extra) == \"table\" then"
        " for _, k in ipairs(extra) do KINDS[#KINDS + 1] = k end end end\n";
    if (crlf) for (size_t p = 0; (p = add.find('\n', p)) != std::string::npos; p += 2) add.insert(p, "\r");
    t.insert(at, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// The Graphics Enhancer shows a few in-game menus over the HD world, filling the whole window (MENU_SCREENS in
// MM6GE_57_FullHD.lua). The others came out as MM6's 4:3 picture with black bars beside it. One line after that table
// adds the remaining in-game menus (quests / map / notes, rest, spellbook, inventory in shops and chests, map
// entrance, messages, target and item spells, key config, video options, quick reference), laid over the last HD
// world like the character screen. Clicks are unchanged: the 4:3 menu stays where MM6 expects it. Backup: *.lua.orig.
static int PatchMenuScreens(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: more in-game menus over the HD world";
    static const char* AFTER = "local MENU_SCREENS = {";
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    size_t at = t.find(AFTER);
    if (at == std::string::npos) return 0;
    size_t close = t.find('}', at);                                    // the table ends at its first closing brace
    if (close == std::string::npos) return 0;
    size_t eol = t.find('\n', close);
    if (eol == std::string::npos) return 0;
    bool crlf = eol > 0 && t[eol - 1] == '\r';
    std::string add = std::string(MARK) + " (no black bars beside them)\n"
        "for _, s in ipairs({3, 5, 8, 14, 15, 18, 19, 20, 22, 23, 26, 28, 103, 104}) do"
        " if MENU_SCREENS[s] == nil then MENU_SCREENS[s] = \"world\" end end\n";
    if (crlf) for (size_t p = 0; (p = add.find('\n', p)) != std::string::npos; p += 2) add.insert(p, "\r");
    t.insert(eol + 1, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// The 3D world on the graphics card (MM6 DX9's ddraw.dll): right before the enhancer shows a Full HD game frame, the
// bridge script fills its HD world with a key colour (Bridge.mm6dx9WorldKey, only set when that mode is on); the GPU
// world is drawn where the key is. One line before FHD_Present in MM6GE_57_FullHD.lua. Backup: *.lua.orig.
static int PatchWorldKey(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: 3D world on the graphics card";
    static const char* AT = "local us = st.dll.FHD_Present(rU4(HWND), rU4(BUFFER_PTR), rI4(SCREEN_PITCH))";
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    size_t at = t.find(AT);
    if (at == std::string::npos) return 0;
    size_t bol = t.rfind('\n', at); bol = bol == std::string::npos ? 0 : bol + 1;
    std::string indent = t.substr(bol, at - bol);
    if (indent.find_first_not_of(" \t") != std::string::npos) return 0;
    bool crlf = bol > 1 && t[bol - 2] == '\r';
    std::string nl = crlf ? "\r\n" : "\n";
    std::string add = indent + MARK + nl + indent + "if Bridge.mm6dx9WorldKey then pcall(Bridge.mm6dx9WorldKey, st.hdColor, W, H, HD_FRAME.pitch) end" + nl;
    t.insert(bol, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.25: the enhancer's menus (game menu "Saved game" picture, talk / house pages) take the world from MM6's 640x480
// frame, where the GPU world is not drawn: after it copies that frame, ddraw.dll pastes its own world picture in
static int PatchWorldShot(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: world picture for the menus";
    static const char* AT = "Bridge.fastCopy(st.background,buffer,st.bytes)";
    std::string f = dir + "Scripts\\Modules\\MM6GE_26_PauseControlsLoadSave.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    size_t at = t.find(AT);
    if (at == std::string::npos) return 0;
    size_t eol = t.find('\n', at); if (eol == std::string::npos) return 0;
    size_t bol = t.rfind('\n', at); bol = bol == std::string::npos ? 0 : bol + 1;
    std::string indent = t.substr(bol, at - bol);
    if (indent.find_first_not_of(" \t") != std::string::npos) return 0;
    bool crlf = eol > 0 && t[eol - 1] == '\r';
    std::string nl = crlf ? "\r\n" : "\n";
    std::string add = indent + MARK + nl + indent + "if Bridge.mm6dx9WorldShot then pcall(Bridge.mm6dx9WorldShot, st.background) end" + nl;
    t.insert(eol + 1, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.36: right after the enhancer showed a game frame its HD world is put back (MM6DX9_WorldUnkey): left in the key colour,
// its menus showed purple beside their panels
static int PatchWorldUnkey(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: HD world back after the frame";
    static const char* AT = "local us = st.dll.FHD_Present(rU4(HWND), rU4(BUFFER_PTR), rI4(SCREEN_PITCH))";
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    size_t at = t.find(AT);
    if (at == std::string::npos) return 0;
    size_t eol = t.find('\n', at); if (eol == std::string::npos) return 0;
    size_t bol = t.rfind('\n', at); bol = bol == std::string::npos ? 0 : bol + 1;
    std::string indent = t.substr(bol, at - bol);
    if (indent.find_first_not_of(" \t") != std::string::npos) return 0;
    bool crlf = eol > 0 && t[eol - 1] == '\r';
    std::string nl = crlf ? "\r\n" : "\n";
    std::string add = indent + MARK + nl + indent + "if Bridge.mm6dx9WorldUnkey then pcall(Bridge.mm6dx9WorldUnkey) end" + nl;
    t.insert(eol + 1, add);
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.65: the enhancer's Kodex screens (character pages, spellbook, quests, notes, map, calendar, rest, chests -
// MM6GE_64_CharScreen.lua) in MM6 DX9's style: blue glass, black panels, blue grid lines, gold outer trim. The colours
// are switched in that file (kodex_style.inc, made by kodex_style_gen.py), each only where the original text is found;
// the file reads MM6DX9Bridge.cfg HudStyle=1 when it loads, so HudStyle=0 gives back the enhancer's own look.
// Backup: *.lua.orig.
#include "kodex_style.inc"
static int PatchKodexStyle(const std::string& dir) {
    std::string f = dir + "Scripts\\Modules\\MM6GE_64_CharScreen.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(KODEX_MARK) != std::string::npos) return 0;
    // 4.67: changed by an older MM6 DX9 (another look): started again from the enhancer's own file (*.orig)
    if (t.find("-- MM6 DX9: HUD style v") != std::string::npos) {
        std::vector<char> o;
        if (!ReadFile(f + ".orig", o)) return 0;
        std::string ot(o.begin(), o.end());
        if (ot.find("-- MM6 DX9: HUD style v") != std::string::npos) return 0;
        t.swap(ot);
    }
    bool crlf = t.find("\r\n") != std::string::npos;
    auto nl = [&](std::string x) { if (crlf) for (size_t p = 0; (p = x.find('\n', p)) != std::string::npos; p += 2) x.insert(p, "\r"); return x; };
    int n = 0;
    for (auto& pr : KODEX_PAIRS) {
        std::string a = nl(pr[0]), b = nl(pr[1]);
        if (t.find(a) == std::string::npos) continue;
        for (size_t p = 0; (p = t.find(a, p)) != std::string::npos; p += b.size()) t.replace(p, a.size(), b);
        n++;
    }
    if (t.find(KODEX_MARK) == std::string::npos) return 0;            // (the first change carries the mark: another version)
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    (void)n;
    return 0;
}

// 5.69: MM6 DX9's own menus as buttons in the Graphics Enhancer's game menu (Experimental) - v1, undone by v2.
// 5.71 (v2): MM6 DX9's settings themselves in the game menu's pages instead: a "dx9set" row kind (label, value,
// arrows; the values and steps come from the bridge script - Bridge.mm6dx9Settings / mm6dx9SetStep), the rows added to
// whatever page they belong on, and a new page "Controller". All places must match exactly, else nothing is changed.
// Backup: *.lua.orig.
static int PatchGameMenuDx9(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: its settings v2";
    static const char* V1MARK = "-- MM6 DX9: its menus v1";
    static const char* V1[][2] = {
        {"  test = {sub = \"Graphics Enhancer\", rows = {\"nightSystem\", \"weather\", \"timeTest\", \"skyTest\"}},",
         "  test = {sub = \"Graphics Enhancer\", rows = {\"nightSystem\", \"weather\", \"timeTest\", \"skyTest\",  -- MM6 DX9: its menus v1\n    {head = \"MM6 DX9\", requires = \"MM6DX9Bridge\"},\n    {dx9 = 1, label = \"MM6 DX9 menu\", help = \"MM6 DX9's own menu: display, controller, graphics and more.\", requires = \"MM6DX9Bridge\"},\n    {dx9 = 2, label = \"Controller & display\", help = \"MM6 DX9: the controller's buttons, combos, resolution, frame rate, RTX Remix.\", requires = \"MM6DX9Bridge\"},\n    {dx9 = 3, label = \"Graphics (MM6 DX9)\", help = \"MM6 DX9: the 3D world on the graphics card, water, sky, weather and the Graphics Enhancer's settings it uses.\", requires = \"MM6DX9Bridge\"}}},"},
        {"      elseif r.key then out[#out + 1] = {kind = \"row\", key = r.key} end",
         "      elseif r.key then out[#out + 1] = {kind = \"row\", key = r.key}\n      elseif r.dx9 then out[#out + 1] = {kind = \"dx9\", op = r.dx9, label = r.label, help = r.help} end"},
        {"      elseif it.kind == \"keyrow\" then",
         "      elseif it.kind == \"dx9\" then\n        local hov = inRect(G.mx, G.my, r)\n        if hov then U.roundRect(r[1], r[2], r[3], r[4], 4, C.pillOn, C.gold) end\n        U.text(f, it.label, r[1] + 8, y + 3, hov and C.goldHi or C.cream)\n        U.text(f, \"Open\", VAL.centre, y + 3, hov and C.goldHi or C.cream, \"m\")\n        G.hits[#G.hits + 1] = {r[1], r[2], r[3], r[4], \"dx9\", it.op}\n        if hov then hoverHelp = {it.label, it.help} end\n      elseif it.kind == \"keyrow\" then"},
        {"  elseif kind == \"key\" then\n    G.capture = not right and h[6] or nil",
         "  elseif kind == \"dx9\" then\n    if not right and Bridge.mm6dx9OpenMenu then pcall(Bridge.mm6dx9OpenMenu, h[6]) end\n  elseif kind == \"key\" then\n    G.capture = not right and h[6] or nil"},
    };
    static const char* PAIRS[][2] = {
        {"  {id = \"keys\", label = \"Key bindings\"},",
         "  {id = \"keys\", label = \"Key bindings\"},\n  {id = \"pad\", label = \"Controller\"},  -- MM6 DX9: its settings v2"},
        {"  keys = {sub = \"MM6\"},",
         "  keys = {sub = \"MM6\"},\n  pad = {sub = \"MM6 DX9\", rows = {}},"},
        {"      elseif r.key then out[#out + 1] = {kind = \"row\", key = r.key} end\n    end\n  end\n  return out\nend",
         "      elseif r.key then out[#out + 1] = {kind = \"row\", key = r.key} end\n    end\n  end\n  if Bridge.mm6dx9Settings then                      -- (MM6 DX9's own settings on this page)\n    local okS, list = pcall(Bridge.mm6dx9Settings, cat)\n    if okS and type(list) == \"table\" then for _, e in ipairs(list) do out[#out + 1] = e end end\n  end\n  return out\nend"},
        {"      elseif it.kind == \"keyrow\" then",
         "      elseif it.kind == \"dx9set\" then\n        local hov = inRect(G.mx, G.my, r)\n        if hov then U.roundRect(r[1], r[2], r[3], r[4], 4, C.pillOn, C.gold) end\n        U.text(f, it.label, r[1] + 8, y + 3, hov and C.goldHi or C.cream)\n        local v = tostring(it.value or \"\")\n        local vw = VAL.right - VAL.left - 24\n        while #v > 4 and U.textWidth(f, v) > vw do v = v:sub(1, #v - 2) end\n        if v ~= tostring(it.value or \"\") then v = v .. \"..\" end\n        U.text(f, v, VAL.centre, y + 3, hov and C.goldHi or C.cream, \"m\")\n        local ac = hov and C.goldHi or C.goldDk\n        chevron(U, VAL.left, y + 9, -1, ac)\n        chevron(U, VAL.right, y + 9, 1, ac)\n        G.hits[#G.hits + 1] = {r[1], r[2], r[3], r[4], \"dx9set\", it.id, VAL.left}\n        if hov then hoverHelp = {it.label, (it.help ~= \"\" and it.help or nil)} end\n      elseif it.kind == \"keyrow\" then"},
        {"  elseif kind == \"key\" then\n    G.capture = not right and h[6] or nil",
         "  elseif kind == \"dx9set\" then\n    local dir = (right or math.abs(G.mx - (h[7] or -99) + 2) <= 8) and -1 or 1\n    if Bridge.mm6dx9SetStep then pcall(Bridge.mm6dx9SetStep, h[6], dir) end\n    G.dirty = true\n  elseif kind == \"key\" then\n    G.capture = not right and h[6] or nil"},
    };
    std::string f = dir + "Scripts\\Modules\\MM6GE_65_GameMenu.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    auto nl = [&](std::string x) { if (crlf) for (size_t p = 0; (p = x.find('\n', p)) != std::string::npos; p += 2) x.insert(p, "\r"); return x; };
    if (t.find(V1MARK) != std::string::npos) {           // (5.69's buttons taken out again first)
        for (auto& pr : V1) { std::string a = nl(pr[0]), b = nl(pr[1]); size_t p = t.find(b); if (p == std::string::npos) return 0; t.replace(p, b.size(), a); }
    }
    for (auto& pr : PAIRS) {
        std::string a = nl(pr[0]);
        size_t p = t.find(a);
        if (p == std::string::npos || t.find(a, p + 1) != std::string::npos) return 0;
    }
    for (auto& pr : PAIRS) { std::string a = nl(pr[0]), b = nl(pr[1]); size_t p = t.find(a); t.replace(p, a.size(), b); }
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 5.86: the game menu's save / load page: its Save / Load button was lit all the time and Cancel only got a gold rim
// under the pointer - both lit (filled and gold) only under the pointer now, as the other buttons. Exact match only.
// Backup: *.lua.orig.
static int PatchSaveLoadButtons(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: save / load buttons lit under the pointer v1";
    static const char* A = "      U.roundRect(r[1], r[2], r[3], r[4], 4, b[3] and C.pillOn or C.pill, (hov or b[3]) and C.goldHi or C.goldDk)\n      U.text(small, b[2], floor((r[1] + r[3]) / 2), r[2] + 4, (hov or b[3]) and C.goldHi or C.cream, \"m\")";
    static const char* B = "      -- MM6 DX9: save / load buttons lit under the pointer v1\n      U.roundRect(r[1], r[2], r[3], r[4], 4, hov and C.pillOn or C.pill, hov and C.goldHi or C.goldDk)\n      U.text(small, b[2], floor((r[1] + r[3]) / 2), r[2] + 4, hov and C.goldHi or C.cream, \"m\")";
    std::string f = dir + "Scripts\\Modules\\MM6GE_65_GameMenu.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    auto nl = [&](std::string x) { if (crlf) for (size_t p = 0; (p = x.find('\n', p)) != std::string::npos; p += 2) x.insert(p, "\r"); return x; };
    std::string a = nl(A), b = nl(B);
    size_t p = t.find(a);
    if (p == std::string::npos || t.find(a, p + 1) != std::string::npos) return 0;
    t.replace(p, a.size(), b);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 5.87: the save page - a name typed for a save: emptied with Backspace, it showed the slot's old name again, and with
// MM6's blinking caret the old name kept coming back ("blinking"). The name being typed stays as typed (empty too) with a
// steady caret. All places must match exactly. Backup: *.lua.orig.
static int PatchSaveNameEdit(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: the name being typed stays v1";
    static const char* PAIRS[][2] = {
        {"        local typed = L.rows[i - mmTop]               -- (MM6's own text while a name is typed)\n        if on and L.caret and typed and L.caret == i - mmTop then name = typed[1] end\n        if name == \"\" then name = T(\"Empty\") end\n        local w = U.text(f, name, r[1] + 8, y + 3, on and C.goldHi or (hov and C.goldHi or C.cream))\n        if on and L.caret == i - mmTop then U.fill(r[1] + 9 + w, y + 15, r[1] + 15 + w, y + 16, C.goldHi) end",
         "        local typed = L.rows[i - mmTop]               -- (MM6's own text while a name is typed)\n        -- MM6 DX9: the name being typed stays v1 (emptied, it was shown as the old name again; MM6's caret blinks -\n        -- each time it was off the old name came back)\n        if on and L.caret == i - mmTop then G.lsEditRow, G.lsEditText = i, typed and typed[1] or \"\" end\n        local editing = on and G.lsEditRow == i\n        if editing then name = (L.caret == i - mmTop) and (typed and typed[1] or \"\") or (typed and typed[1] or G.lsEditText or \"\") end\n        if name == \"\" and not editing then name = T(\"Empty\") end\n        local w = U.text(f, name, r[1] + 8, y + 3, on and C.goldHi or (hov and C.goldHi or C.cream))\n        if editing then U.fill(r[1] + 9 + w, y + 15, r[1] + 15 + w, y + 16, C.goldHi) end"},
        {"    local count, sel, mmTop = L.count or 0, L.selAbs, L.mmTop or 0\n",
         "    local count, sel, mmTop = L.count or 0, L.selAbs, L.mmTop or 0\n    if G.lsEditRow ~= nil and G.lsEditRow ~= sel then G.lsEditRow, G.lsEditText = nil, nil end\n"},
        {"  if not G.ls then                                    -- (a new window: the view around the chosen one)\n",
         "  if not G.ls then                                    -- (a new window: the view around the chosen one)\n    G.lsEditRow, G.lsEditText = nil, nil\n"},
    };
    std::string f = dir + "Scripts\\Modules\\MM6GE_65_GameMenu.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    auto nl = [&](std::string x) { if (crlf) for (size_t p = 0; (p = x.find('\n', p)) != std::string::npos; p += 2) x.insert(p, "\r"); return x; };
    for (auto& pr : PAIRS) { std::string a = nl(pr[0]); size_t p = t.find(a); if (p == std::string::npos || t.find(a, p + 1) != std::string::npos) return 0; }
    for (auto& pr : PAIRS) { std::string a = nl(pr[0]), b = nl(pr[1]); size_t p = t.find(a); t.replace(p, a.size(), b); }
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 5.92: the game menu's settings pages (below SETTINGS) open as soon as the pointer (or the D-pad) is on them - no
// click needed; "Sound & controls" (MM6's own window) still opens with a click. Exact match only. Backup: *.lua.orig.
static int PatchGameMenuHoverPages(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: settings pages open under the pointer v1";
    static const char* A = "      local on = n.id == G.cat\n      local hov = inRect(G.mx, G.my, r)\n";
    static const char* B = "      local on = n.id == G.cat\n      local hov = inRect(G.mx, G.my, r)\n      -- MM6 DX9: settings pages open under the pointer v1 (the ones below SETTINGS without an action of MM6's own)\n      if not G.setHead then G.setHead = 99; for k, m in ipairs(NAV) do if m.head == \"SETTINGS\" then G.setHead = k end end end\n      if hov and not on and not n.action and i > G.setHead and not G.ls and not G.ctrl then G.cat, G.capture, G.dirty = n.id, nil, true; on = true end\n";
    std::string f = dir + "Scripts\\Modules\\MM6GE_65_GameMenu.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    auto nl = [&](std::string x) { if (crlf) for (size_t p = 0; (p = x.find('\n', p)) != std::string::npos; p += 2) x.insert(p, "\r"); return x; };
    std::string a = nl(A), b = nl(B);
    size_t p = t.find(a);
    if (p == std::string::npos || t.find(a, p + 1) != std::string::npos) return 0;
    t.replace(p, a.size(), b);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 5.57: the chest window's "Loot All" (MM6GE_64_CharScreen.lua) was drawn lit all the time: drawn like Close now - the
// bridge script lights it while the pointer is on it. Only on an exact match of the two lines. Backup: *.lua.orig.
static int PatchLootButton(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: Loot All lit only under the pointer";
    static const char* A1 = "    roundRect(lx, b.y, lx + 119, b.y + b.h - 1, 4, C.pillOn, C.goldHi)";
    static const char* A2 = "    text(small, K.lootLabel, lx + 60, b.y + 4, C.goldHi, \"m\")";
    std::string f = dir + "Scripts\\Modules\\MM6GE_64_CharScreen.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    std::string nl = crlf ? "\r\n" : "\n";
    std::string old = std::string(A1) + nl + A2;
    size_t p = t.find(old);
    if (p == std::string::npos || t.find(old, p + 1) != std::string::npos) return 0;
    std::string neu = std::string("    ") + MARK + nl +
        "    roundRect(lx, b.y, lx + 119, b.y + b.h - 1, 4, C.pill, C.goldDk)" + nl +
        "    text(small, K.lootLabel, lx + 60, b.y + 4, C.cream, \"m\")";
    t.replace(p, old.size(), neu);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.78: opening the game menu (or another screen of the enhancer) glitched: for its first frames the enhancer had no
// picture of its own yet and let GrayFace show MM6's old 640x480 screen. Now the last picture stays up meanwhile
// (Bridge.mm6dx9HoldFrame, set by the bridge script: a screen other than the game view, and an enhancer picture shown
// less than 0.4 s ago). One line in MM6GE_57_FullHD.lua. Backup: *.lua.orig.
static int PatchMenuHold(const std::string& dir) {
    // v2 (4.85): also in the game view and during map loading (the loading flag is handed over)
    // v3 (4.86): also while the enhancer's new game menu / character pages are not drawn yet - MM6's old Escape menu
    //            (with its floppy disk) or old character screen showed in their first frames
    static const char* MARK = "-- MM6 DX9: hold the last picture v3";
    static const char* AT = "    if presentTitle() then return 1 end";
    static const char* AT2 = "    local backdrop, dk, glass";
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    std::string nl = crlf ? "\r\n" : "\n";
    // the lines of 4.78 / 4.85 out first (each: the mark line and the line after it)
    for (size_t o; (o = t.find("    -- MM6 DX9: hold the last picture")) != std::string::npos; ) {
        size_t e1 = t.find('\n', o); if (e1 == std::string::npos) break;
        size_t e2 = t.find('\n', e1 + 1); if (e2 == std::string::npos) break;
        t.erase(o, e2 + 1 - o);
    }
    size_t at2 = t.find(AT2);
    if (at2 == std::string::npos) return 0;
    t.insert(at2, std::string("    -- MM6 DX9: hold the last picture (menus)") + nl +
        "    if Bridge.mm6dx9HoldMenu then local okH, hold = pcall(Bridge.mm6dx9HoldMenu); if okH and hold then return 1 end end" + nl);
    size_t at = t.find(AT);
    if (at == std::string::npos) return 0;
    t.insert(at, std::string("    ") + MARK + nl +
        "    if Bridge.mm6dx9HoldFrame then local okH, hold = pcall(Bridge.mm6dx9HoldFrame, loading); if okH and hold then return 1 end end" + nl);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.69: the enhancer's game menu (Escape, MM6GE_65_GameMenu.lua) shows the controller's buttons while it is used
// (MM6DX9PadUI, set by the bridge script). Backup: *.lua.orig.
static int PatchGameMenuPrompts(const std::string& dir) {
    std::string f = dir + "Scripts\\Modules\\MM6GE_65_GameMenu.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MENU_MARK) != std::string::npos) return 0;
    bool crlf = t.find("\r\n") != std::string::npos;
    auto nl = [&](std::string x) { if (crlf) for (size_t p = 0; (p = x.find('\n', p)) != std::string::npos; p += 2) x.insert(p, "\r"); return x; };
    for (auto& pr : MENU_PAIRS) {
        std::string a = nl(pr[0]), b = nl(pr[1]);
        size_t p = t.find(a); if (p != std::string::npos) t.replace(p, a.size(), b);
    }
    if (t.find(MENU_MARK) == std::string::npos) return 0;
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.29: the enhancer's Full HD world drawn on the graphics card (MM6DX9_HDWorld) instead of by MM6 on the CPU: one line
// before MM6's outdoor HD render; when ddraw.dll did it, the CPU render is skipped
static int PatchHDWorld(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: Full HD world on the graphics card (2)";
    static const char* OLDMARK = "-- MM6 DX9: Full HD world on the graphics card\n";
    static const char* AT = "st.dll.FHD_Patch(1)";
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    {   // 4.29's line (one comment + one code line): replaced
        size_t o = t.find("-- MM6 DX9: Full HD world on the graphics card");
        if (o != std::string::npos) {
            size_t b0 = t.rfind('\n', o); b0 = b0 == std::string::npos ? 0 : b0 + 1;
            size_t e1 = t.find('\n', o), e2 = e1 == std::string::npos ? e1 : t.find('\n', e1 + 1);
            if (e2 != std::string::npos) t.erase(b0, e2 + 1 - b0);
        }
    }
    (void)OLDMARK;
    size_t at = t.find(AT);
    if (at == std::string::npos) return 0;
    size_t ctx = t.rfind("if st.inWorld then", at);
    if (ctx == std::string::npos || at - ctx > 120) return 0;            // not the outdoor render: another version
    size_t bol = t.rfind('\n', at); bol = bol == std::string::npos ? 0 : bol + 1;
    std::string indent = t.substr(bol, at - bol);
    if (indent.find_first_not_of(" \t") != std::string::npos) return 0;
    bool crlf = bol > 1 && t[bol - 2] == '\r';
    std::string nl = crlf ? "\r\n" : "\n";
    // r = 1: drawn on the card (MM6's CPU render skipped); r = 2: drawn on the CPU but the GPU world is what is shown:
    // either way the enhancer's CPU effects on this HD picture would never be seen - skipped (hdEffectsOK)
    std::string add = indent + MARK + nl + indent + "if Bridge.mm6dx9HDWorld then local r = Bridge.mm6dx9HDWorld(W, H, HD_FRAME.pitch, st.hdColor, st.hdDepth); "
        "if r then Bridge.hdEffectsOK = false end; if r == 1 then return 0, false end end" + nl;
    t.insert(bol, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 4.56: indoors too - the enhancer's indoor Full HD view (hdIndoorBands: MM6's BSP renderer called band by band on the
// CPU) is drawn by ddraw.dll on the graphics card when it can: one line after the horizon row is known; the enhancer's
// own bookkeeping (st.indoor: horizon and camera, used after the view for MM6's 640 buffers) is kept. Only when the
// function looks as expected (version check by its own lines), else nothing is changed.
static int PatchHDWorldIndoor(const std::string& dir) {
    static const char* MARK = "-- MM6 DX9: indoor Full HD world on the graphics card (1)";
    std::string f = dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    if (t.find(MARK) != std::string::npos) return 0;
    size_t fn = t.find("hdIndoorBands = function(def, block)");
    if (fn == std::string::npos) return 0;
    size_t at = t.find("local cyhd = ", fn);
    size_t cam = t.find("local camSave", fn), loop = t.find("for y0 = 0, H - 1", fn);
    if (at == std::string::npos || cam == std::string::npos || loop == std::string::npos || !(cam < at && at < loop) || at - fn > 2500) return 0;
    size_t bol = t.rfind('\n', at); bol = bol == std::string::npos ? 0 : bol + 1;
    std::string indent = t.substr(bol, at - bol);
    if (indent.find_first_not_of(" \t") != std::string::npos) return 0;
    size_t eol = t.find('\n', at); if (eol == std::string::npos) return 0;
    bool crlf = eol > 0 && t[eol - 1] == '\r';
    std::string nl = crlf ? "\r\n" : "\n";
    std::string add = indent + MARK + nl + indent + "if Bridge.mm6dx9HDWorld then local r = Bridge.mm6dx9HDWorld(W, H, HD_FRAME.pitch, st.hdColor, st.hdDepth); "
        "if r then Bridge.hdEffectsOK = false end; if r == 1 then st.indoor = {cy = cyhd, cam = camSave}; return true, 0 end end" + nl;
    t.insert(eol + 1, add);
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    return 0;
}

// 0 = ok, 1 = needs admin rights, 2 = other error
static int Install(const std::string& dir, std::string& err) {
    // Lets MM6 use 4 GB of memory instead of 2 GB (needed for the HD sprites and textures).
    {
        int on = GetPrivateProfileIntA("General", "LargeAddressAware", 1, (dir + "MM6_DX9.ini").c_str());
        int lr = LAA_Set(dir + "MM6.exe", on != 0, err);
        if (lr) return lr;
    }
    // With GrayFace's patch + MMExtension: the Graphics tab talks to the MM6 Graphics Enhancer
    // through this script.
    if (Exists(dir + "MM6patch.dll") && Exists(dir + "Scripts\\General")) {
        int rr = WriteResource(102, dir + "Scripts\\General\\MM6DX9Bridge.lua", err);
        if (rr) return rr;
        if (PatchFullHDSize(dir)) return 1;
        if (PatchShips3DKinds(dir)) return 1;
        if (PatchMenuScreens(dir)) return 1;
        if (PatchWorldKey(dir)) return 1;
        if (PatchWorldShot(dir)) return 1;
        if (PatchHDWorld(dir)) return 1;
        if (PatchHDWorldIndoor(dir)) return 1;
        if (PatchWorldUnkey(dir)) return 1;
        if (PatchKodexStyle(dir)) return 1;
        if (PatchGameMenuPrompts(dir)) return 1;
        if (PatchLootButton(dir)) return 1;
        if (PatchGameMenuDx9(dir)) return 1;
        if (PatchSaveLoadButtons(dir)) return 1;
        if (PatchSaveNameEdit(dir)) return 1;
        if (PatchGameMenuHoverPages(dir)) return 1;
        if (PatchMenuHold(dir)) return 1;
        // DxWrapper: GrayFace's DirectDraw output -> Direct3D 9 (used by ddraw.dll when "Graphics output" is Direct3D 9)
        rr = WriteResource(103, dir + "dxwrapper.dll", err); if (rr) return rr;
        rr = WriteResource(105, dir + "dxwrapper_License.txt", err); if (rr) return rr;
        if (!Exists(dir + "dxwrapper.ini")) { rr = WriteResource(104, dir + "dxwrapper.ini", err); if (rr) return rr; }
    }
    HRSRC r = FindResourceA(NULL, MAKEINTRESOURCEA(101), (LPCSTR)RT_RCDATA);
    if (!r) { err = "The embedded ddraw.dll is missing from launch.exe."; return 2; }
    DWORD sz = SizeofResource(NULL, r);
    const char* data = (const char*)LockResource(LoadResource(NULL, r));
    std::string target = dir + "ddraw.dll";

    std::vector<char> cur;
    if (ReadFile(target, cur)) {
        if (cur.size() == sz && !memcmp(cur.data(), data, sz)) return 0;     // already up to date
        if (!Contains(cur, MARKER)) {                                          // someone else's ddraw.dll
            std::string bak = dir + "ddraw.dll.original";
            if (!Exists(bak) && !MoveFileA(target.c_str(), bak.c_str()))
                return GetLastError() == ERROR_ACCESS_DENIED ? 1 : (err = "Could not rename the existing ddraw.dll.", 2);
        }
    }
    HANDLE h = CreateFileA(target.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED) return 1;
        if (e == ERROR_SHARING_VIOLATION) { err = "ddraw.dll is in use. Close Might and Magic VI and try again."; return 2; }
        err = "Could not write ddraw.dll (error " + std::to_string(e) + ")."; return 2;
    }
    DWORD wr = 0; WriteFile(h, data, sz, &wr, NULL); CloseHandle(h);
    if (wr != sz) { err = "Could not write ddraw.dll completely (disk full?)."; return 2; }
    return 0;
}

static bool RunElevatedInstall() {
    char self[MAX_PATH]; GetModuleFileNameA(NULL, self, MAX_PATH);
    SHELLEXECUTEINFOA si = {sizeof si};
    si.fMask = SEE_MASK_NOCLOSEPROCESS; si.lpVerb = "runas"; si.lpFile = self;
    si.lpParameters = "--install-only"; si.nShow = SW_HIDE;
    if (!ShellExecuteExA(&si) || !si.hProcess) return false;
    WaitForSingleObject(si.hProcess, 60000);
    DWORD code = 1; GetExitCodeProcess(si.hProcess, &code); CloseHandle(si.hProcess);
    return code == 0;
}

// ---- display mode for the game (MM6_DX9.ini [Display], chosen in the pause menu) ----
// Set here, before MM6 opens its window and its Direct3D / OpenGL output, and kept while the game runs: switching it
// under the running game made the picture flicker and could crash. Windows puts the desktop mode back when this
// process ends; it is also restored explicitly when the game exits.
struct Mon { HMONITOR h; RECT rc, work; bool primary; char dev[32]; };
static BOOL CALLBACK MonEnum(HMONITOR h, HDC, LPRECT, LPARAM lp) {
    MONITORINFOEXA mi; mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(h, &mi)) {
        Mon m; m.h = h; m.rc = mi.rcMonitor; m.work = mi.rcWork; m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        strncpy(m.dev, mi.szDevice, sizeof m.dev); m.dev[sizeof m.dev - 1] = 0;
        ((std::vector<Mon>*)lp)->push_back(m);
    }
    return TRUE;
}
static std::vector<Mon> Monitors() {
    std::vector<Mon> v; EnumDisplayMonitors(NULL, NULL, MonEnum, (LPARAM)&v);
    std::stable_sort(v.begin(), v.end(), [](const Mon& a, const Mon& b) {
        if (a.primary != b.primary) return a.primary;
        return a.rc.left != b.rc.left ? a.rc.left < b.rc.left : a.rc.top < b.rc.top; });
    return v;
}
// ---- keeping every settings file in line with the current settings (run before each start) ----
static std::string g_syncLog;
// 7.58: the Graphics Enhancer switched off (or on again) - MM6 DX9 shows the world without it (MM6's own frame, the GPU
//  world in its 3D view). Its loader, Scripts\General\MM6GraphicsEnhancer.lua, is renamed to .lua.off; nothing is
//  deleted. [General] Enhancer = 0 (the default from 7.58) off, 1 on.
static void SetEnhancer(const std::string& dir, bool on) {
    std::string f = dir + "Scripts\\General\\MM6GraphicsEnhancer.lua", off = f + ".off";
    if (on && !Exists(f) && Exists(off)) { if (MoveFileExA(off.c_str(), f.c_str(), 0)) g_syncLog += "Graphics Enhancer: switched on ([General] Enhancer = 1)\r\n"; }
    else if (!on && Exists(f)) { DeleteFileA(off.c_str()); if (MoveFileExA(f.c_str(), off.c_str(), 0)) g_syncLog += "Graphics Enhancer: switched off - MM6 DX9 draws without it ([General] Enhancer = 0; its loader kept as MM6GraphicsEnhancer.lua.off)\r\n"; }
    // 7.90: the enhancer's texture archive holds every texture at 4 times MM6's size, and the enhancer changes MM6's own
    //  drawing to match. The game loads the archive whether the enhancer runs or not: without it MM6's drawing put a
    //  quarter of each 4x picture on every wall and every ground tile - walls and ground blown up, glitchy. While the
    //  enhancer is off the archive is kept as <name>.mm6dx9 (the game does not load it; MM6 DX9's GPU world still reads
    //  it from there); back under its own name when the enhancer is switched on.
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + (on ? "Data\\*.bitmaps.lod.mm6dx9" : "Data\\*.bitmaps.lod")).c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        std::vector<std::string> names;
        do { std::string n = fd.cFileName, l = n; for (auto& c : l) c = (char)tolower((unsigned char)c); if (l.find("graphicsenhancer") != std::string::npos) names.push_back(n); } while (FindNextFileA(h, &fd));
        FindClose(h);
        for (auto& n : names) {
            std::string a = dir + "Data\\" + n, b = on ? a.substr(0, a.size() - 7) : a + ".mm6dx9";
            if (Exists(b)) continue;
            if (MoveFileExA(a.c_str(), b.c_str(), 0)) g_syncLog += std::string("Graphics Enhancer's 4x texture archive ") + (on ? "back for the game: " : "kept from the game while the enhancer is off (MM6's own drawing would show it 4x too big): ") + n + "\r\n";
        }
    }
}

// 7.57: the Graphics Enhancer's menu without the settings that do nothing while MM6 DX9 draws the world (its own
//  picture of the world is replaced, so its effects on that picture are never seen): view range (kept at maximum),
//  terrain detail, edge smoothing, supersampling, its renderer and the renderer's texture filter and clouds, cloud
//  shadows, god rays, lens flare, ambient particles, model shadows, ambient occlusion, water reflections, waves,
//  morning mist, wildlife, true perspective, the sky test and the Full HD switch (MM6 DX9 needs it on). Taken out of the
//  menu's row lists (MM6GraphicsEnhancerMenu.lua, one block after its lists); put back when the GPU world is off.
static int PatchGeMenuUnused(const std::string& dir, bool on) {
    static const char* MARK = "-- MM6 DX9: settings that do nothing while MM6 DX9 draws the world";
    static const char* END = "-- MM6 DX9: (end)";
    static const char* AT = "local MODS_TAB = 4";
    std::string f = dir + "Scripts\\Global\\MM6GraphicsEnhancerMenu.lua";
    std::vector<char> d;
    if (!ReadFile(f, d)) return 0;
    std::string t(d.begin(), d.end());
    size_t m = t.find(MARK);
    bool crlf = t.find("\r\n") != std::string::npos; std::string nl = crlf ? "\r\n" : "\n";
    if (m != std::string::npos) {                                         // (taken out first: on - written again below)
        size_t e = t.find(END, m); if (e == std::string::npos) return 0;
        e = t.find('\n', e); e = e == std::string::npos ? t.size() : e + 1;
        t.erase(m, e - m);
    }
    if (on) {
        size_t at = t.find(AT); if (at == std::string::npos) return 0;
        size_t eol = t.find('\n', at); if (eol == std::string::npos) return 0;
        std::string add = std::string(MARK) + nl +
            "do local drop = {fullHD = 1, renderer = 1, texFilter = 1, clouds3D = 1, clouds2D = 1, viewRange = 1, terrainLOD = 1, edgeAA = 1," + nl +
            "  supersampling = 1, cloudShadows = 1, godRays = 1, lensFlare = 1, ambientParticles = 1, modelShadows = 1, ambientOcclusion = 1," + nl +
            "  waterReflections = 1, waves = 1, morningMist = 1, wildlife = 1, truePerspective = 1, skyTest = 1}" + nl +
            "  for _, list in ipairs({MAIN_ROWS, FEATURE_ROWS, EXPERIMENTAL_ROWS}) do" + nl +
            "    for i = #list, 1, -1 do if list[i].Key and drop[list[i].Key] then table.remove(list, i) end end" + nl +
            "  end" + nl + "end" + nl + END + nl;
        t.insert(eol + 1, add);
    }
    std::string orig(d.begin(), d.end()); if (t == orig) return 0;
    std::string bak = f + ".orig";
    if (!Exists(bak) && !CopyFileA(f.c_str(), bak.c_str(), TRUE)) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? 1 : 0;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp.c_str());
    else g_syncLog += on ? "Graphics Enhancer menu: settings that do nothing with MM6 DX9's world taken out\r\n" : "Graphics Enhancer menu: all its settings back (GPU world off)\r\n";
    return 0;
}

// "Key=value" lines of a file without sections (the Graphics Enhancer's ini, MM6DX9Bridge.cfg): sets one key,
// keeps the file's line endings and everything else. Returns true when the file changed.
static bool KvSet(std::string& t, const std::string& key, const std::string& val) {
    std::string nl = t.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    size_t p = 0;
    while (p < t.size()) {
        size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
        size_t a = p; while (a < e && (t[a] == ' ' || t[a] == '\t')) a++;
        if (e - a > key.size() && !_strnicmp(t.c_str() + a, key.c_str(), key.size())) {
            size_t q = a + key.size(); while (q < e && (t[q] == ' ' || t[q] == '\t')) q++;
            if (q < e && t[q] == '=') {
                size_t ve = e; if (ve > p && t[ve - 1] == '\r') ve--;
                std::string cur = t.substr(q + 1, ve - q - 1);
                while (!cur.empty() && (cur[0] == ' ' || cur[0] == '\t')) cur.erase(0, 1);
                while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t')) cur.pop_back();
                if (cur == val) return false;
                t.replace(a, ve - a, key + "=" + val);
                return true;
            }
        }
        p = e + 1;
    }
    if (!t.empty() && t.back() != '\n') t += nl;
    t += key + "=" + val + nl;
    return true;
}
static bool KvGet(const std::string& t, const std::string& key, std::string& val) {
    size_t p = 0;
    while (p < t.size()) {
        size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
        size_t a = p; while (a < e && (t[a] == ' ' || t[a] == '\t')) a++;
        if (e - a > key.size() && !_strnicmp(t.c_str() + a, key.c_str(), key.size())) {
            size_t q = a + key.size(); while (q < e && (t[q] == ' ' || t[q] == '\t')) q++;
            if (q < e && t[q] == '=') {
                size_t ve = e; if (ve > p && t[ve - 1] == '\r') ve--;
                val = t.substr(q + 1, ve - q - 1);
                while (!val.empty() && (val[0] == ' ' || val[0] == '\t')) val.erase(0, 1);
                while (!val.empty() && (val.back() == ' ' || val.back() == '\t' || val.back() == '\r')) val.pop_back();
                return true;
            }
        }
        p = e + 1;
    }
    return false;
}
static bool SaveText(const std::string& f, const std::string& t) {
    std::string tmp = f + ".new";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0; BOOL ok = WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h);
    if (!ok || wr != t.size() || !MoveFileExA(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileA(tmp.c_str()); return false; }
    return true;
}
static void IniSet(const std::string& file, const char* sec, const char* key, const char* val) {
    char cur[256]; GetPrivateProfileStringA(sec, key, "\x01", cur, sizeof cur, file.c_str());
    if (!strcmp(cur, val)) return;
    WritePrivateProfileStringA(sec, key, val, file.c_str());
    g_syncLog += file.substr(file.find_last_of("\\/") + 1) + ": " + key + " = " + val + "\r\n";
}
static void IniSet(const std::string& file, const char* sec, const char* key, const char* val);
// With GrayFace's patch, MM6.ini no longer decides the window / full screen size: MM6 DX9's settings
// (MM6_DX9.ini [Display], pause menu > Options) are written into it before every start. Backup: MM6.ini.orig.
static void ApplyGrayFaceIni(const std::string& dir, double ratio) {
    std::string ini = dir + "MM6_DX9.ini", gf = dir + "MM6.ini";
    if (!Exists(gf)) return;
    if (!Exists(gf + ".orig")) CopyFileA(gf.c_str(), (gf + ".orig").c_str(), TRUE);
    int w = GetPrivateProfileIntA("Display", "WindowWidth", 0, ini.c_str());
    int h = GetPrivateProfileIntA("Display", "WindowHeight", 0, ini.c_str());
    std::vector<Mon> v = Monitors();
    int mon = GetPrivateProfileIntA("Display", "Monitor", 0, ini.c_str());
    RECT wa = {0, 0, 1920, 1040};
    if (!v.empty()) wa = v[(mon >= 0 && mon < (int)v.size()) ? mon : 0].work;
    // the frame's real size at the display's scaling (a fixed 16 x 40 put the window's bottom below the screen at 125%)
    RECT fr = {0, 0, 640, 480}; int fw = 16, fh = 40;
    if (AdjustWindowRectEx(&fr, WS_OVERLAPPEDWINDOW, FALSE, 0)) { fw = (fr.right - fr.left) - 640; fh = (fr.bottom - fr.top) - 480; }
    int aw = wa.right - wa.left - fw, ah = wa.bottom - wa.top - fh;
    if (w < 640 || h < 480) {                         // Fit to screen: the biggest window of the game's shape that fits
        h = ah & ~1;
        if ((int)(h * ratio) > aw) h = ((int)(aw / ratio)) & ~1;
        if (h < 480) h = 480;
    }
    // a size bigger than the screen (e.g. 4K on a 1200-line display): the biggest window that fits; the picture is
    // drawn at the chosen size (WindowRenderHeight, used like Render resolution) and scaled into it
    int chosenH = h;
    if (h > ah && ah >= 480) { h = ah & ~1; if ((int)(h * ratio) > aw) h = ((int)(aw / ratio)) & ~1; }
    WritePrivateProfileStringA("Display", "WindowRenderHeight", chosenH > h ? std::to_string(chosenH).c_str() : "0", ini.c_str());
    if (chosenH > h) g_syncLog += "window: " + std::to_string(chosenH) + " lines do not fit the screen - window " + std::to_string(h) + " lines, picture drawn at " + std::to_string(chosenH) + "\r\n";
    // the window has the same shape as the 3D world: the enhancer's interface and the mouse positions MM6 / GrayFace
    // work out then land on the same spot (a different shape moved the click areas off the icons)
    int w2 = ((int)(h * ratio + 4) / 8) * 8;
    if (w2 > aw && aw > 0) { w2 = aw; h = (int)(aw / ratio); }
    if (w2 != w) g_syncLog += "window " + std::to_string(w) + " x " + std::to_string(h) + " -> " + std::to_string(w2) + " x " + std::to_string(h) + " (same shape as the 3D world)\r\n";
    w = w2;
    char b[16];
    snprintf(b, sizeof b, "%d", w); IniSet(gf, "Settings", "WindowWidth", b);
    snprintf(b, sizeof b, "%d", h); IniSet(gf, "Settings", "WindowHeight", b);
    // full screen never changes the resolution by itself (that is "Resolution" in the menu, set by launch.exe)
    if (GetPrivateProfileIntA("Settings", "BorderlessFullscreen", 1, gf.c_str()) == 0) IniSet(gf, "Settings", "BorderlessFullscreen", "1");
}
// The screen shape the game will really have: a chosen fixed aspect ratio picks a display mode of that shape on the
// chosen display (written as "Resolution"); "Like the screen" / no such mode: the display's own shape.
static double ScreenRatio(const std::string& ini, std::string& note) {
    static const double fixedR[6] = {0, 4.0 / 3, 16.0 / 10, 16.0 / 9, 64.0 / 27, 32.0 / 9};
    std::vector<Mon> v = Monitors();
    int mon = GetPrivateProfileIntA("Display", "Monitor", 0, ini.c_str());
    const char* dev = v.empty() ? NULL : v[(mon >= 0 && mon < (int)v.size()) ? mon : 0].dev;
    DEVMODEA cur = {}; cur.dmSize = sizeof cur; EnumDisplaySettingsA(dev, ENUM_REGISTRY_SETTINGS, &cur);
    int rw = GetPrivateProfileIntA("Display", "ResolutionWidth", 0, ini.c_str()), rh = GetPrivateProfileIntA("Display", "ResolutionHeight", 0, ini.c_str());
    if (rw < 640 || rh < 480) { rw = cur.dmPelsWidth; rh = cur.dmPelsHeight; }
    double scr = rh > 0 ? (double)rw / rh : 16.0 / 9;
    int asp = GetPrivateProfileIntA("Display", "AspectRatio", 0, ini.c_str());
    // 8.67: a fixed aspect ratio is only for the Graphics Enhancer's world (GrayFace's patch draws it at that shape).
    //  Without the Enhancer MM6 DX9 draws everything - the world, the HUD, every redrawn screen - at the screen's own
    //  resolution and shape; a fixed one only switched the display to a mode of that shape (4:3 picked 1920x1440 on a
    //  2560x1440 screen: the whole game at 4:3). Not used then: the setting is cleared, and the display mode it chose.
    std::string gdir = ini.substr(0, ini.find_last_of("\\/") + 1);
    bool geOn = GetPrivateProfileIntA("General", "Enhancer", 0, ini.c_str()) != 0 && GetFileAttributesA((gdir + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (asp >= 1 && asp <= 5 && !geOn) {
        static const char* nm[6] = {"", "4:3", "16:10", "16:9", "21:9", "32:9"};
        note += std::string("Aspect ratio ") + nm[asp] + " cleared: without the Graphics Enhancer the game is drawn at the screen's own shape and resolution\r\n";
        IniSet(ini, "Display", "AspectRatio", "0");
        IniSet(ini, "Display", "ResolutionWidth", "0"); IniSet(ini, "Display", "ResolutionHeight", "0"); IniSet(ini, "Display", "RefreshRate", "0");
        rw = cur.dmPelsWidth; rh = cur.dmPelsHeight; return rh > 0 ? (double)rw / rh : 16.0 / 9;
    }
    if (!geOn) {   // (8.67: a display mode of another shape than the screen's - left from such a choice - back to the screen's own)
        int dw = cur.dmPelsWidth, dh = cur.dmPelsHeight, sw0 = GetPrivateProfileIntA("Display", "ResolutionWidth", 0, ini.c_str()), sh0 = GetPrivateProfileIntA("Display", "ResolutionHeight", 0, ini.c_str());
        if (sw0 >= 640 && sh0 >= 480 && dh > 0 && fabs((double)sw0 / sh0 - (double)dw / dh) > 0.02) {
            note += "Resolution " + std::to_string(sw0) + " x " + std::to_string(sh0) + " is not the screen's shape (" + std::to_string(dw) + " x " + std::to_string(dh) + "): the screen's own used\r\n";
            IniSet(ini, "Display", "ResolutionWidth", "0"); IniSet(ini, "Display", "ResolutionHeight", "0"); IniSet(ini, "Display", "RefreshRate", "0");
            return dh > 0 ? (double)dw / dh : 16.0 / 9;
        }
    }
    if (asp < 1 || asp > 5) return scr;
    double want = fixedR[asp];
    if (fabs(scr - want) < 0.02) return want;
    // a display mode of that shape (largest, at its highest refresh rate)
    DEVMODEA dm = {}; dm.dmSize = sizeof dm; int bw = 0, bh = 0, bhz = 0;
    for (DWORD i = 0; EnumDisplaySettingsA(dev, i, &dm); i++) {
        if (dm.dmBitsPerPel != 32 || dm.dmPelsHeight < 480 || fabs((double)dm.dmPelsWidth / dm.dmPelsHeight - want) > 0.02) continue;
        if ((int)dm.dmPelsWidth > bw || ((int)dm.dmPelsWidth == bw && (int)dm.dmDisplayFrequency > bhz))
            { bw = dm.dmPelsWidth; bh = dm.dmPelsHeight; bhz = dm.dmDisplayFrequency; }
    }
    if (!bw) { note = "Aspect ratio: the display has no mode of that shape, using its own shape\r\n"; return scr; }
    char b[16];
    snprintf(b, sizeof b, "%d", bw); IniSet(ini, "Display", "ResolutionWidth", b);
    snprintf(b, sizeof b, "%d", bh); IniSet(ini, "Display", "ResolutionHeight", b);
    snprintf(b, sizeof b, "%d", bhz); IniSet(ini, "Display", "RefreshRate", b);
    return want;
}
// lines of the game's picture on screen: the window's height in a window (MM6.ini WindowHeight as MM6 DX9 sets it),
// else the display mode launch.exe will set (Resolution) or the chosen display's current one
static int DisplayHeight(const std::string& ini, const std::string& dir) {
    int full = GetPrivateProfileIntA("Display", "GrayFaceFullscreen", -1, ini.c_str());
    int winH = GetPrivateProfileIntA("Display", "WindowHeight", 0, ini.c_str());
    if (full == 0 && winH >= 480) return winH;
    int rh = GetPrivateProfileIntA("Display", "ResolutionHeight", 0, ini.c_str());
    if (rh >= 480) return rh;
    std::vector<Mon> v = Monitors();
    int mon = GetPrivateProfileIntA("Display", "Monitor", 0, ini.c_str());
    DEVMODEA cur = {}; cur.dmSize = sizeof cur;
    const char* dev = v.empty() ? NULL : v[(mon >= 0 && mon < (int)v.size()) ? mon : 0].dev;
    if (EnumDisplaySettingsA(dev, ENUM_REGISTRY_SETTINGS, &cur) && cur.dmPelsHeight >= 480) return cur.dmPelsHeight;
    (void)dir;
    return 1080;
}
static void SyncIniFiles(const std::string& dir, bool companion) {
    std::string ini = dir + "MM6_DX9.ini";
    // 1. MM6 DX9's own settings: the bridge's file gets every key (Force Full HD on, 1920x1080 unless more was chosen)
    std::string cfgF = dir + "MM6DX9Bridge.cfg", cfg; std::vector<char> c;
    if (ReadFile(cfgF, c)) cfg.assign(c.begin(), c.end());
    std::string force = "1", hgt = "0", v;
    if (KvGet(cfg, "Force1080p", v)) force = v == "0" ? "0" : "1";
    if (KvGet(cfg, "FullHDHeight", v) && (v == "1080" || v == "1440" || v == "1584" || v == "0" || v == "480")) hgt = v;
    // 4.1: "Match the display" (FullHDHeight=0) is the default - switched once for older settings
    if (companion && GetPrivateProfileIntA("Display", "MatchDisplayDone", 0, ini.c_str()) == 0) {
        hgt = "0"; WritePrivateProfileStringA("Display", "MatchDisplayDone", "1", ini.c_str());
    }
    // One shape for everything: display mode, window and the enhancer's 3D world (with its interface on top). The
    // enhancer places its interface by the world's shape while MM6 / GrayFace turn mouse positions into game positions
    // by the window's shape: only when both are the same do clicks land on the icons.
    std::string note;
    double ratio = companion ? ScreenRatio(ini, note) : 16.0 / 9;
    g_syncLog += note;
    // a window of a chosen size (Window size 640x480 ... 3840x2160): the game takes the window's shape
    if (companion && GetPrivateProfileIntA("Display", "GrayFaceFullscreen", -1, ini.c_str()) == 0) {
        int cw = GetPrivateProfileIntA("Display", "WindowWidth", 0, ini.c_str()), chh = GetPrivateProfileIntA("Display", "WindowHeight", 0, ini.c_str());
        int asp = GetPrivateProfileIntA("Display", "AspectRatio", 0, ini.c_str());
        if (cw >= 640 && chh >= 480 && asp >= 1 && asp <= 5) g_syncLog += "window " + std::to_string(chh) + " lines in the chosen aspect ratio\r\n";   // (4.21: the aspect ratio wins)
        else if (cw >= 640 && chh >= 480) { ratio = (double)cw / chh; g_syncLog += "window " + std::to_string(cw) + " x " + std::to_string(chh) + ": the game takes its shape\r\n"; }
    }
    if (ratio < 4.0 / 3) ratio = 4.0 / 3;
    if (ratio > 32.0 / 9) ratio = 32.0 / 9;
    // the 3D world: height from "Full HD resolution", width from the shape. The enhancer's Full HD DLL takes up to 4096
    // pixels per row and 1592 rows, not narrower than 4:3.
    int wh = atoi(hgt.c_str());
    if (wh <= 0) {
        // "Match the display": as many lines as the picture really has on screen - the display mode the game runs in
        // (Resolution, else the display's own), or the window's height in a window; the enhancer takes up to 1584
        wh = DisplayHeight(ini, dir);
        int rh = GetPrivateProfileIntA("Display", "RenderHeight", 0, ini.c_str());
        if (rh >= 480 && rh <= 4320) wh = rh;                     // Render resolution chosen: the world follows it
        if (wh > 1584) wh = 1584;
        if (wh < 480) wh = 480;
        wh &= ~1;
        g_syncLog += "Full HD resolution: match the display - " + std::to_string(wh) + " lines\r\n";
    }
    int ww = ((int)(wh * ratio + 4) / 8) * 8;
    if (ww > 4096) { ww = 4096; wh = ((int)(4096 / ratio) / 2) * 2; }
    if (ww * 3 < wh * 4) ww = ((wh * 4 / 3 + 7) / 8) * 8;
    bool ch = KvSet(cfg, "Force1080p", force); ch |= KvSet(cfg, "FullHDHeight", hgt);
    // 4.65: the enhancer's Kodex screens in MM6 DX9's style (blue glass, black panels, gold trim) - read by the file itself
    ch |= KvSet(cfg, "HudStyle", GetPrivateProfileIntA("Display", "HudStyle", 1, ini.c_str()) ? "1" : "0");
    ch |= KvSet(cfg, "WorldWidth", std::to_string(ww)); ch |= KvSet(cfg, "WorldHeight", std::to_string(wh));
    // Graphics output Direct3D 9 / RTX Remix with "Enhancer HD world: Direct3D 9 only": the enhancer's OpenGL renderer
    // stays off. Default (3.6): the graphics card keeps drawing the HD world - without it the card's texture / edge
    // smoothing is gone and the effects run on the CPU (stutter while moving)
    std::string wasNoGpu; bool hadNoGpu = KvGet(cfg, "NoGpuRenderer", wasNoGpu) && wasNoGpu == "1";
    // RTX Remix (Graphics output 2) sees only Direct3D 9: the enhancer's OpenGL window would stay invisible to it, so
    // there its frames always go through Direct3D 9 (into DxWrapper's device, the one Remix captures)
    // 4.2: window or full screen, only Direct3D 9 draws (DirectX9Output 1 or 2; an old 0 becomes 1)
    // 8.76: launch.exe --rtx / --normal sets the graphics output before the start (a shortcut for each mode)
    { const char* cl = GetCommandLineA();
      if (companion && strstr(cl, "--rtx")) WritePrivateProfileStringA("General", "DirectX9Output", "2", ini.c_str());
      else if (companion && strstr(cl, "--normal")) WritePrivateProfileStringA("General", "DirectX9Output", "1", ini.c_str()); }
    int dxo = companion ? GetPrivateProfileIntA("General", "DirectX9Output", 1, ini.c_str()) : 0;
    g_syncLog += std::string("Graphics output: ") + (dxo == 2 ? "RTX (RTX Remix's d3d9.dll)" : "Normal (Direct3D 9)") + " - MM6_DX9.ini [General] DirectX9Output=" + std::to_string(dxo) + " (" + ini + ")\r\n";
    if (companion && dxo != 2 && dxo != 1) { dxo = 1; WritePrivateProfileStringA("General", "DirectX9Output", "1", ini.c_str()); g_syncLog += "Graphics output: Direct3D 9 (DirectDraw is no longer used)\r\n"; }
    bool remix = dxo == 2;
    // the 3D world on the graphics card (ddraw.dll, Direct3D 9): the enhancer's frames must come through Direct3D 9 too
    // 4.25: RTX mode always has the GPU world (RTX Remix can only path-trace real 3D geometry; without it the enhancer's
    // own flat picture was shown - "RTX not working"); a GPU world switched off by 4.24's crash guard comes back once
    if (companion && GetPrivateProfileIntA("General", "GpuWorldBack425", 0, ini.c_str()) == 0) {
        WritePrivateProfileStringA("General", "GpuWorldBack425", "1", ini.c_str());
        if (GetPrivateProfileIntA("General", "GpuWorld", 1, ini.c_str()) == 0) { WritePrivateProfileStringA("General", "GpuWorld", "1", ini.c_str()); g_syncLog += "GPU world: back on\r\n"; }
    }
    if (remix && GetPrivateProfileIntA("General", "GpuWorld", 1, ini.c_str()) == 0) { WritePrivateProfileStringA("General", "GpuWorld", "1", ini.c_str()); g_syncLog += "RTX mode: GPU world on (RTX Remix needs the 3D geometry)\r\n"; }
    bool gpuWorld = dxo != 0 && GetPrivateProfileIntA("General", "GpuWorld", 1, ini.c_str()) != 0;
    bool d3dOnly = companion;                 // the enhancer's OpenGL renderer stays off: only Direct3D 9 draws
    if (companion && Exists(dir + "Scripts\\Global")) PatchGeMenuUnused(dir, gpuWorld);   // (7.57)
    // (7.77: in the regular Direct3D 9 mode too - MM6 DX9 shows the world without the enhancer there as in RTX mode)
    const bool noGeWorld = GetPrivateProfileIntA("Display", "NoEnhancerWorld", 1, ini.c_str()) != 0;
    if (companion && gpuWorld && (remix || noGeWorld)) SetEnhancer(dir, GetPrivateProfileIntA("General", "Enhancer", 0, ini.c_str()) != 0);   // (7.58)
    else if (companion) SetEnhancer(dir, true);                       // (without the GPU world the enhancer draws the world)
    // 7.77: MM6 DX9 shows the picture itself (no enhancer): DxWrapper's device gets the same fixed back buffer at the
    //  screen's size and depth buffer in the regular mode as in RTX mode
    const bool ownFrame = remix || (companion && gpuWorld && noGeWorld && GetPrivateProfileIntA("General", "Enhancer", 0, ini.c_str()) == 0);
    ch |= KvSet(cfg, "NoGpuRenderer", d3dOnly ? "1" : "0");
    ch |= KvSet(cfg, "Remix", remix ? "1" : "0");
    ch |= KvSet(cfg, "GpuWorld", gpuWorld ? "1" : "0");
    // frame rate: unlocked unless VSync is on (the bridge tells the enhancer's OpenGL renderer)
    int vsync = GetPrivateProfileIntA("Display", "VSync", 0, ini.c_str()) != 0;
    ch |= KvSet(cfg, "VSync", vsync ? "1" : "0");
    if (companion && ch && SaveText(cfgF, cfg))
        g_syncLog += "MM6DX9Bridge.cfg: Force1080p = " + force + ", FullHDHeight = " + hgt + ", 3D world " + std::to_string(ww) + " x " + std::to_string(wh) + "\r\n";
    if (!companion) return;
    // 2. GrayFace's MM6.ini: window size (of the same shape) and full screen kind; also makes MM6.ini.orig
    ApplyGrayFaceIni(dir, ratio);
    // "Stretch to fill": GrayFace's stretch limits for its 4:3 picture (off = the values of the original MM6.ini).
    // Not with the Full HD world: the enhancer draws its interface at the 4:3 place, a stretched GrayFace picture would
    // put the click areas somewhere else.
    std::string geF = dir + "Data\\MM6GraphicsEnhancer.ini", ge; c.clear();
    if (ReadFile(geF, c)) ge.assign(c.begin(), c.end());
    std::string fhd; bool fullHD = force == "1" || (KvGet(ge, "FullHD", fhd) && fhd == "1");
    {
        std::string gf = dir + "MM6.ini", org = gf + ".orig";
        // (4.19: "Stretch to screen" is one of the Resolution choices and is used as chosen, also with the Full HD world)
        bool st = GetPrivateProfileIntA("Display", "Stretch", 0, ini.c_str()) != 0;
        // 7.78: without the Graphics Enhancer MM6's own 640x480 pictures (menus, character pages, houses) fill the whole
        //  screen at its shape, whatever the screen's aspect ratio (7.76 kept them at 4:3 with bars at the sides).
        //  [Display] StretchNoEnhancer = 0 keeps them at 4:3.
        if (GetPrivateProfileIntA("General", "Enhancer", 0, ini.c_str()) == 0) {
            bool want = GetPrivateProfileIntA("Display", "StretchNoEnhancer", 1, ini.c_str()) != 0;
            if (want != st) g_syncLog += std::string("Without the Graphics Enhancer: MM6's own screens ") + (want ? "fill the whole screen" : "keep their 4:3 shape") + " ([Display] StretchNoEnhancer)\r\n";
            st = want;
        }
        // (4.60: kept with the enhancer's Full HD world too - ddraw.dll moves the clicks on its 4:3 screens to match)
        if (st && fullHD) g_syncLog += "Stretch to screen: on - clicks on the Graphics Enhancer's screens are matched by MM6 DX9\r\n";
        static const char* keys[4] = {"StretchWidth", "StretchWidthFull", "StretchHeight", "StretchHeightFull"};
        static const char* defs[4] = {"1", "1", "1", "1.067"};
        for (int i = 0; i < 4; i++) {
            char v0[32]; GetPrivateProfileStringA("Settings", keys[i], defs[i], v0, sizeof v0, Exists(org) ? org.c_str() : gf.c_str());
            if (st && atof(v0) < 4) strcpy(v0, "4");
            if (Exists(gf)) IniSet(gf, "Settings", keys[i], v0);
        }
        // 7.80: GrayFace's own mouse look off while MM6 DX9's is on ([Controls] MouseLook, default on) - both answered
        //  the middle button and Caps Lock, and GrayFace's, reading the mouse through the point MM6 DX9 moves for the
        //  whole-screen view, saw it always off centre: the view spun round on its own
        if (Exists(gf)) {
            bool own = GetPrivateProfileIntA("Controls", "MouseLook", 1, ini.c_str()) != 0;
            for (const char* k : {"MouseLook", "CapsLockToggleMouseLook"}) {
                char v0[16]; GetPrivateProfileStringA("Settings", k, "1", v0, sizeof v0, Exists(org) ? org.c_str() : gf.c_str());
                IniSet(gf, "Settings", k, own ? "0" : v0);
            }
            if (own) g_syncLog += "GrayFace's mouse look: off (MM6 DX9's own mouse look is used - [Controls] MouseLook)\r\n";
        }
    }
    // 2b. RTX mode: RTX Remix's rtx.conf next to MM6.exe - the settings MM6 DX9's picture needs, added when missing
    //     (the player's own values are kept): orthographic draws are interface (the frame with the HUD is drawn so,
    //     over the path-traced 3D world), and a light when the scene has none (MM6 gives Remix no lights)
    if (companion && GetPrivateProfileIntA("General", "DirectX9Output", 1, ini.c_str()) == 2) {
        std::string rf = dir + "rtx.conf", rt; std::vector<char> rc;
        if (ReadFile(rf, rc)) rt.assign(rc.begin(), rc.end());
        std::string add; bool changed = false;
        if (rt.find("rtx.orthographicIsUI") == std::string::npos) add += "rtx.orthographicIsUI = True\r\n";
        if (rt.find("rtx.fallbackLightMode") == std::string::npos) add += "rtx.fallbackLightMode = 1\r\n";
        // 4.30 (RTX Remix's option list): screen-space (pre-transformed) draws are interface only with
        // rtx.preTransformedVerticesIsUI (default off) - the HUD is drawn so; the sky dome is told apart by its depth
        // range (rtx.skyMinZThreshold, default 1: a draw with viewport min depth 1 is sky). 4.24's rtx.skyAutoDetect = 1
        // (sky by camera position) also took the HUD - drawn without a camera - for sky, behind the world: it is set back
        // to 0 (only the line launch.exe wrote).
        auto setLine = [&](const std::string& key, const std::string& val) {
            size_t p = rt.find(key);
            while (p != std::string::npos && p > 0 && rt[p - 1] != '\n') p = rt.find(key, p + 1);   // at a line start
            if (p == std::string::npos) { add += key + " = " + val + "\r\n"; return; }
            size_t e = rt.find('\n', p); if (e == std::string::npos) e = rt.size();
            std::string line = rt.substr(p, e - p); while (!line.empty() && (line.back() == '\r')) line.pop_back();
            std::string want = key + " = " + val;
            if (line != want) { rt.replace(p, line.size(), want); changed = true; g_syncLog += "rtx.conf: " + want + "\r\n"; }
        };
        setLine("rtx.preTransformedVerticesIsUI", "True");
        // 4.82 (RTX Remix's option list): keep instances and their acceleration structures a few frames (the GPU world
        // draws the same scene every frame - less rebuilding), a longer light history for calmer lighting (less
        // shimmering), Reflex and DLSS frame generation for smoother motion (frame generation needs an RTX 40 / 50
        // card; Remix leaves it off otherwise). Only written when the line is not there - your own choices stay.
        auto addIfMissing = [&](const char* key, const char* val) { if (rt.find(key) == std::string::npos) add += std::string(key) + " = " + val + "\r\n"; };
        // (4.84: NOT the instances / BLAS - kept 4 frames, every moving sprite (a walking peasant) showed its places of
        //  the last frames as well: doubled, stuttering people. 4.82's lines are set back to RTX Remix's 1.)
        if (rt.find("rtx.numFramesToKeepInstances = 4") != std::string::npos) setLine("rtx.numFramesToKeepInstances", "1");
        if (rt.find("rtx.numFramesToKeepBLAS = 4") != std::string::npos) setLine("rtx.numFramesToKeepBLAS", "1");
        addIfMissing("rtx.di.maxHistoryLength", "8");
        addIfMissing("rtx.isReflexEnabled", "True");
        addIfMissing("rtx.dlfg.enable", "True");
        // 7.22: the shader-pack look (bright sunlit scenes, a soft glow round the light, rich colour): RTX Remix's bloom
        //  and its local tonemapping (bright skies and dark shade both keep their detail), the colours a little richer.
        //  Only written when not there - your own values stay. (Remix's quality presets untouched.)
        addIfMissing("rtx.bloom.burnIntensity", "1.2");
        // 7.23: Remix's colour grading is only used when switched on (7.22's saturation did nothing): on, richer colour,
        //  a touch more contrast, a little warmer; the local tonemapper's local contrast boost on (crisper, deeper light)
        setLine("rtx.tonemap.colorGradingEnabled", "True");
        setLine("rtx.tonemap.saturation", "1.25");
        setLine("rtx.tonemap.contrast", "1.08");
        setLine("rtx.tonemap.colorBalance", "1.04, 1.0, 0.94");
        setLine("rtx.localtonemap.boostLocalContrast", "True");
        addIfMissing("rtx.localtonemap.exposure", "0.85");
        // 7.24 (the render log): RTX Remix's own saved choices (user.conf) had "Enable enhanced assets" off -
        //  rtx.enableReplacementAssets = False - so no mod is used: the water's material (rtx-remix\mods\MM6DX9Water)
        //  was in place but never applied. Switched on there (only that line). And in rtx.conf: bloom on (it was off),
        //  reflections on the surfaces seen (PSRR - off, so water and wet stone mirrored nothing).
        setLine("rtx.bloom.enable", "True");
        setLine("rtx.enablePSRR", "True");
        // 7.48: the grain on the water (bright and dark dots over the shallows and the wet sand): RTX Remix picks for each
        //  pixel either the water's reflection or what is seen through it, and keeps the reflection at least 30% of the
        //  time however faint it really is (looking down into shallow water it is only 2 - 6%) - so a third of the pixels
        //  showed sky and the rest the bed: salt and pepper the denoiser cannot smooth without Ray Reconstruction. A
        //  reflection weaker than 12% is now left out there, and a weak one is picked less often; at a low angle (the
        //  water further off, where the reflection is strong) it is picked as before - the sky and shores still mirrored.
        setLine("rtx.translucentSpecularLobeSamplingProbabilityZeroThreshold", "0.12");
        setLine("rtx.minTranslucentSpecularLobeSamplingProbability", "0.1");
        // 7.49: RTX Remix's own caches made use of (its geometry kept between frames instead of built again):
        //  - the ray tracing data (BLAS) of a mesh kept 30 frames after it was last drawn, not 1: a tree, a monster or a
        //    patch of grass that leaves the view and comes back (turning round, the in-view-only animation) is not built
        //    again - the stutter when turning goes;
        //  - large meshes that stay the same (the ground, the far water, the kept grass, the trees) get Remix's compact,
        //    built-once data from 2000 triangles (was 10000) - less memory, less work every frame;
        //  - the scene kept for 30 frames without a 3D view (a menu, a dialog, a loading picture) instead of cleared at
        //    once - closing a menu no longer rebuilds the whole world.
        setLine("rtx.numFramesToKeepBLAS", "30");
        setLine("rtx.staticBlas.enable", "True");
        setLine("rtx.staticBlas.minPrims", "2000");
        setLine("rtx.sceneKeepAliveFrames", "30");
        if (GetPrivateProfileIntA("Display", "RtxRealWater", 1, ini.c_str())) {
            std::string uf = dir + "user.conf"; std::vector<char> uc;
            if (ReadFile(uf, uc)) {
                std::string ut(uc.begin(), uc.end()); const std::string key = "rtx.enableReplacementAssets";
                size_t p = 0; bool found = false, uch = false;
                while ((p = ut.find(key, p)) != std::string::npos) {
                    if (p == 0 || ut[p - 1] == '\n') {
                        size_t e = ut.find('\n', p); if (e == std::string::npos) e = ut.size();
                        std::string line = ut.substr(p, e - p); while (!line.empty() && line.back() == '\r') line.pop_back();
                        found = true;
                        if (line.find("False") != std::string::npos || line.find("false") != std::string::npos) { ut.replace(p, line.size(), key + " = True"); uch = true; }
                        break;
                    }
                    p += key.size();
                }
                (void)found;
                if (uch && SaveText(uf, ut)) g_syncLog += "user.conf: rtx.enableReplacementAssets = True (RTX Remix's enhanced assets on - the water's material)\r\n";
            }
        }
        // 4.93: the weather's fog (Direct3D 9 fog, set by the GPU world) becomes RTX Remix's volumetric fog
        addIfMissing("rtx.volumetrics.enableFogRemap", "True");
        addIfMissing("rtx.volumetrics.enableFogColorRemap", "True");
        // 5.00: water tagged "Animated Water" (ALT+X) gets moving wave normals - reflective, rippled water
        // 7.01: no - the water without reflections (its wave normals glinted): off unless [Display] WaterReflections = 1
        setLine("rtx.opaqueMaterial.layeredWaterNormalEnable", GetPrivateProfileIntA("Display", "WaterReflections", 0, ini.c_str()) ? "True" : "False");
        // 5.08: the sky dome told apart by its own camera (the eye at its centre, no depth test) - the HUD is a screen-space
        //  draw now (interface, rtx.preTransformedVerticesIsUI), so it is no longer taken for sky as with 4.24's mode 1
        // 5.13 (RTX Remix's option list): the sky also by draw order - MM6 DX9 draws it as the first 5 draw calls of
        //  every frame (rtx.skyDrawcallIdThreshold) - and shown by direction from the sky probe, so it is there
        //  wherever no world is (rtx.skyUseProbeForPrimaryRays; the flat clear colour showed instead)
        setLine("rtx.skyDrawcallIdThreshold", "5");
        setLine("rtx.skyUseProbeForPrimaryRays", "True");
        setLine("rtx.fogIgnoreSky", "True");
        // 5.49: the sky also told apart by its camera - the sky dome is drawn round its own camera (at the centre of the
        //  world, no depth test, the frame's first draws), the world round the party's: RTX Remix's "first seen camera
        //  position is the sky camera" (1). The HUD is a screen-space draw (interface) and not taken for sky. The depth
        //  range (rtx.skyMinZThreshold) and draw order (rtx.skyDrawcallIdThreshold) stay as well.
        //  MM6_DX9.ini [Display] RtxSkyAutoDetect = 0 / 1 / 2 (1 by default).
        { int sad = GetPrivateProfileIntA("Display", "RtxSkyAutoDetect", 1, ini.c_str()); sad = sad < 0 ? 0 : sad > 2 ? 2 : sad;
          setLine("rtx.skyAutoDetect", std::to_string(sad)); }
        setLine("rtx.skyForceAutoDetectedToReproject", "False");
        // 6.96: not every surface a mirror. MM6's own textures (stone, wood, earth, cloth...) are RTX Remix "legacy
        //  materials" with its default roughness 0.7 and metallic 0.1 - every wall and floor came out glossy, reflecting
        //  the world. Rough and not metal now: matte stone and wood. The water is a translucent material of its own
        //  (rtx.translucentMaterial) and keeps its reflections and see-through. MM6_DX9.ini [Display] RtxRoughness =
        //  0 ... 100 (percent, 95; 6.97); the lines are only written by MM6 DX9 (a line you set yourself without the marker stays).
        {
            int rp = GetPrivateProfileIntA("Display", "RtxRoughness", 95, ini.c_str()); rp = rp < 0 ? 0 : rp > 100 ? 100 : rp;
            char rv[16]; snprintf(rv, sizeof rv, "%.2f", rp / 100.0);
            bool mine = rt.find("# MM6 DX9 6.96: surfaces") != std::string::npos;
            if (mine || rt.find("rtx.legacyMaterial.roughnessConstant") == std::string::npos) {
                if (!mine) add += "# MM6 DX9 6.96: surfaces rough and not metal (MM6_DX9.ini [Display] RtxRoughness)\r\n";
                setLine("rtx.legacyMaterial.roughnessConstant", rv);
                setLine("rtx.legacyMaterial.metallicConstant", "0.0");
            }
            // 6.97: the ground - textures tagged as terrain (ALT+X, "Terrain") are baked by RTX Remix into one terrain
            //  texture with a material of its own (rtx.terrainBaker.material.properties: roughness 0.7, metallic 0.1 by
            //  default), not the one above: the roads and meadows still shone and reflected. Fully rough, no metal: the
            //  ground takes light and shade but reflects nothing. [Display] RtxGroundRoughness (percent, 100)
            int gp = GetPrivateProfileIntA("Display", "RtxGroundRoughness", 100, ini.c_str()); gp = gp < 0 ? 0 : gp > 100 ? 100 : gp;
            char gv[16]; snprintf(gv, sizeof gv, "%.2f", gp / 100.0);
            bool mineG = rt.find("# MM6 DX9 6.97: ground") != std::string::npos;
            if (mineG || rt.find("rtx.terrainBaker.material.properties.roughnessConstant") == std::string::npos) {
                if (!mineG) add += "# MM6 DX9 6.97: ground matte (MM6_DX9.ini [Display] RtxGroundRoughness)\r\n";
                setLine("rtx.terrainBaker.material.properties.roughnessConstant", gv);
                setLine("rtx.terrainBaker.material.properties.metallicConstant", "0.0");
            }
        }
        // 6.62: 6.60 / 6.61 undone. Their "RTX speed" wrote RTX Remix's graphics preset and DLSS lines into rtx.conf -
        //  and changed them in user.conf (the ALT+X menu's saved choices): the preset turned off RTX Remix's translucent
        //  blending (the sea no longer see-through). The lines are taken out of rtx.conf again; in user.conf what they
        //  set is put back to RTX Remix's defaults (preset: High where 6.60 had set Low / Medium or 6.61 had taken it
        //  out; DLSS: on, automatic). Done once ([Setup] Undo660 in MM6_DX9.ini).
        if (!GetPrivateProfileIntA("Setup", "Undo660", 0, ini.c_str())) {
            bool touched = GetPrivateProfileIntA("Setup", "RtxPerfWritten", 0, ini.c_str()) != 0 || GetPrivateProfileIntA("Setup", "RtxPresetUndone", 0, ini.c_str()) != 0;
            auto lineOf = [](const std::string& t, const std::string& key, size_t& p0, size_t& p1) {
                size_t p = 0;
                while ((p = t.find(key, p)) != std::string::npos) {
                    size_t ke = t.find_first_of(" =\t", p);
                    if ((p == 0 || t[p - 1] == '\n') && ke != std::string::npos && t.compare(p, ke - p, key) == 0) {
                        p0 = p; size_t e = t.find('\n', p); p1 = e == std::string::npos ? t.size() : e + 1; return true;
                    }
                    p += key.size();
                }
                return false;
            };
            auto valueOf = [](const std::string& line) { size_t q = line.find('='); std::string v = q == std::string::npos ? "" : line.substr(q + 1); while (!v.empty() && (v[0] == ' ' || v[0] == '\t')) v.erase(0, 1); while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back(); return v; };
            for (const char* k : {"rtx.graphicsPreset", "rtx.dlssPreset", "rtx.qualityDLSS"}) {
                size_t p0, p1;
                while (lineOf(rt, k, p0, p1)) { rt.erase(p0, p1 - p0); changed = true; g_syncLog += std::string("rtx.conf: ") + k + " taken out (6.60 undone)\r\n"; }
            }
            if (touched) {
                std::string uf = dir + "user.conf", ut; std::vector<char> uc;
                if (ReadFile(uf, uc)) {
                    ut.assign(uc.begin(), uc.end()); bool uch = false;
                    auto put = [&](const char* k, const char* v, bool onlyIf23) {
                        size_t p0, p1;
                        if (lineOf(ut, k, p0, p1)) {
                            std::string line = ut.substr(p0, p1 - p0), cur = valueOf(line);
                            if (onlyIf23 && cur != "2" && cur != "3") return;
                            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
                            std::string want = std::string(k) + " = " + v;
                            if (line != want) { ut.replace(p0, line.size(), want); uch = true; g_syncLog += "user.conf: " + want + " (6.60 undone)\r\n"; }
                        } else if (!strcmp(k, "rtx.graphicsPreset") && GetPrivateProfileIntA("Setup", "RtxPresetUndone", 0, ini.c_str())) {
                            if (!ut.empty() && ut.back() != '\n') ut += "\r\n";
                            ut += std::string(k) + " = " + v + "\r\n"; uch = true; g_syncLog += "user.conf: " + std::string(k) + " = " + v + " (6.60 undone)\r\n";
                        }
                    };
                    put("rtx.graphicsPreset", "1", true);
                    put("rtx.dlssPreset", "1", false);
                    put("rtx.qualityDLSS", "4", false);
                    if (uch) SaveText(uf, ut);
                }
            }
            for (const char* k : {"RtxPerfWritten", "RtxPresetUndone"}) WritePrivateProfileStringA("Setup", k, NULL, ini.c_str());
            WritePrivateProfileStringA("Display", "RtxPerformance", NULL, ini.c_str());
            WritePrivateProfileStringA("Display", "Statistics", NULL, ini.c_str());
            WritePrivateProfileStringA("Display", "LoadScreenNew", NULL, ini.c_str());
            WritePrivateProfileStringA("Setup", "Undo660", "1", ini.c_str());
        }
        if (!add.empty()) {
            if (!rt.empty() && rt.back() != '\n') rt += "\r\n";
            rt += "# MM6 DX9 (launch.exe): the HUD is a screen-space draw (interface); a fallback light while MM6 gives none\r\n" + add;
            g_syncLog += "rtx.conf: " + add;
            changed = true;
        }
        if (changed) SaveText(rf, rt);
    }
    // 3. DxWrapper: always Direct3D 9 conversion, hooked on Windows' own ddraw.dll (MM6 DX9's ddraw.dll loads it only
    //    when "Graphics output" is Direct3D 9)
    if (Exists(dir + "dxwrapper.ini")) {
        IniSet(dir + "dxwrapper.ini", "Compatibility", "Dd7to9", "1");
        IniSet(dir + "dxwrapper.ini", "ddraw", "DdrawHookSystem32", "1");
        {   // (8.87: MM6 DX9's own patch makes no window of its own - DxWrapper's borderless full screen then)
            bool ownP = GetPrivateProfileIntA("General", "OwnPatch", 0, ini.c_str()) != 0;
            IniSet(dir + "dxwrapper.ini", "Dd7to9", "EnableWindowMode", ownP ? "1" : "0");
            IniSet(dir + "dxwrapper.ini", "Dd7to9", "FullscreenWindowMode", ownP ? "1" : "0");
        }
        // RTX Remix (Graphics output 2): DxWrapper must take the d3d9.dll next to MM6.exe, never System32's
        IniSet(dir + "dxwrapper.ini", "d3d9", "D3d9HookSystem32", GetPrivateProfileIntA("General", "DirectX9Output", 0, ini.c_str()) == 2 ? "0" : "1");   // (8.73: back to Windows' own in the regular mode)
        // frame rate: ForceVsyncMode=1 stops DxWrapper's own wait for the display on every flip (its emulation of
        // DirectDraw's DDFLIP_WAIT) - with EnableVSync=0 the frames go out unlocked, with 1 at the refresh rate
        IniSet(dir + "dxwrapper.ini", "d3d9", "ForceVsyncMode", "1");
        IniSet(dir + "dxwrapper.ini", "d3d9", "EnableVSync", vsync ? "1" : "0");
        IniSet(dir + "dxwrapper.ini", "d3d9", "LimitPerFrameFPS", "0");
        IniSet(dir + "dxwrapper.ini", "Dd7to9", "DdrawAutoFrameSkip", "0");
        // RTX Remix: one fixed back buffer at the display's resolution (MM6's 640x480 picture scaled into it, 4:3 kept).
        // A back buffer of the game's 640x480 mode - or one that changes with the window - left Remix showing a frozen
        // 640x480 picture in the middle of the screen.
        // RTX mode: one fixed back buffer exactly the size the picture has on screen - the window's client area in a
        // window, the display mode in full screen - at any resolution. (4.3 used the desktop's size: in a smaller window
        // RTX Remix showed only black.) The window is never resized while RTX Remix runs.
        int pw = 0, ph = 0;
        if (ownFrame) {
            int full = GetPrivateProfileIntA("Display", "GrayFaceFullscreen", -1, ini.c_str());
            std::string gf = dir + "MM6.ini";
            if (full == 0) { pw = GetPrivateProfileIntA("Settings", "WindowWidth", 0, gf.c_str()); ph = GetPrivateProfileIntA("Settings", "WindowHeight", 0, gf.c_str()); }
            if (pw < 640 || ph < 480) {
                pw = GetPrivateProfileIntA("Display", "ResolutionWidth", 0, ini.c_str()); ph = GetPrivateProfileIntA("Display", "ResolutionHeight", 0, ini.c_str());
                if (pw < 640 || ph < 480) {
                    std::vector<Mon> v = Monitors();
                    int mon = GetPrivateProfileIntA("Display", "Monitor", 0, ini.c_str());
                    DEVMODEA cur = {}; cur.dmSize = sizeof cur;
                    const char* dev = v.empty() ? NULL : v[(mon >= 0 && mon < (int)v.size()) ? mon : 0].dev;
                    if (EnumDisplaySettingsA(dev, ENUM_CURRENT_SETTINGS, &cur)) { pw = cur.dmPelsWidth; ph = cur.dmPelsHeight; }
                }
            }
            // Render resolution (480p ... 4K): RTX Remix draws with that many lines, the shape of the screen / window
            // 4.21b: NOT scaled by Render resolution any more. RTX Remix shows its back buffer 1:1 - one bigger than the
            // screen came out zoomed in (only its top-left part, the rest cut off), a smaller one left black edges.
            // RTX Remix's own resolution (DLSS / upscaler, ALT+X) sets how many pixels it really renders.
            int rh = GetPrivateProfileIntA("Display", "RenderHeight", 0, ini.c_str());
            if (rh >= 480 && rh != ph) g_syncLog += "RTX mode: Resolution " + std::to_string(rh) + " lines - RTX Remix draws at the " + (full == 0 ? std::string("window's") : std::string("screen's")) + " size; set its render resolution with ALT+X (DLSS)\r\n";
            // 8.73: never larger than the monitor (a 7680x1440 picture - three screens wide, from a stored window or
            //  resolution size - reached DxWrapper; RTX Remix shows its picture 1:1 and the world came out broken)
            {
                std::vector<Mon> v = Monitors(); int mon = GetPrivateProfileIntA("Display", "Monitor", 0, ini.c_str());
                const char* dev = v.empty() ? NULL : v[(mon >= 0 && mon < (int)v.size()) ? mon : 0].dev;
                DEVMODEA cur = {}; cur.dmSize = sizeof cur;
                if (EnumDisplaySettingsA(dev, ENUM_CURRENT_SETTINGS, &cur) && cur.dmPelsWidth >= 640 && cur.dmPelsHeight >= 480 && (pw > (int)cur.dmPelsWidth || ph > (int)cur.dmPelsHeight || (full != 0 && pw > 0 && (pw != (int)cur.dmPelsWidth || ph != (int)cur.dmPelsHeight) && GetPrivateProfileIntA("Display", "ResolutionWidth", 0, ini.c_str()) <= 0))) {
                    g_syncLog += "Direct3D 9 picture " + std::to_string(pw) + " x " + std::to_string(ph) + " does not fit the screen - " + std::to_string(cur.dmPelsWidth) + " x " + std::to_string(cur.dmPelsHeight) + " used\r\n";
                    pw = cur.dmPelsWidth; ph = cur.dmPelsHeight;
                }
            }
            if (pw < 640 || ph < 480) { pw = ph = 0; }
            else g_syncLog += std::string(remix ? "RTX mode" : "Direct3D 9 mode") + ": Direct3D 9 picture " + std::to_string(pw) + " x " + std::to_string(ph) + (full == 0 ? " (window)" : " (full screen)") + "\r\n";
        }
        char nb[16];
        IniSet(dir + "dxwrapper.ini", "Dd7to9", "DdrawUseNativeResolution", ownFrame && !pw ? "1" : "0");
        snprintf(nb, sizeof nb, "%d", pw); IniSet(dir + "dxwrapper.ini", "Dd7to9", "DdrawOverrideWidth", nb);
        snprintf(nb, sizeof nb, "%d", ph); IniSet(dir + "dxwrapper.ini", "Dd7to9", "DdrawOverrideHeight", nb);
        // 4.61: "Stretch to screen" - MM6's 640x480 screens (title, menus GrayFace shows) are scaled up to fill the whole
        // picture at its resolution, as GrayFace's own stretch does (and as its mouse mapping expects)
        bool stretchOn = GetPrivateProfileIntA("Display", "Stretch", 0, ini.c_str()) != 0;
        if (GetPrivateProfileIntA("General", "Enhancer", 0, ini.c_str()) == 0) stretchOn = GetPrivateProfileIntA("Display", "StretchNoEnhancer", 1, ini.c_str()) != 0;   // (7.78)
        IniSet(dir + "dxwrapper.ini", "Dd7to9", "DdrawMaintainAspectRatio", ownFrame && !stretchOn ? "1" : "0");
        if (remix) g_syncLog += std::string("RTX mode: MM6's 640x480 screens scaled to the full picture") + (stretchOn ? " (stretched to fill)\r\n" : " (4:3 kept)\r\n");
        // the GPU world needs a depth buffer in DxWrapper's device (RTX Remix draws it there): D24S8
        IniSet(dir + "dxwrapper.ini", "Dd7to9", "DdrawOverrideStencilFormat", ownFrame && gpuWorld ? "75" : "0");
    }
    // 4. the Graphics Enhancer's ini (read once at start): with Force Full HD on, start straight in the Full HD world
    //    (New HUD, HD textures, graphics card renderer; supersampling off, it does nothing in Full HD)
    // (also with the 3D world on the graphics card: it is drawn under the Full HD frame)
    bool worldOn = companion && GetPrivateProfileIntA("General", "GpuWorld", 1, ini.c_str()) != 0;
    if ((force == "1" || worldOn) && !ge.empty() && Exists(dir + "Scripts\\Modules\\MM6GE_57_FullHD.lua")) {
        std::string before = ge;
        KvSet(ge, "NewHUD", "1"); KvSet(ge, "FullHD", "1"); KvSet(ge, "TexturesHD", "1"); KvSet(ge, "Supersampling", "0");
        std::string r;
        if (d3dOnly) KvSet(ge, "Renderer", "0");                           // Direct3D 9 only
        else if (!KvGet(ge, "Renderer", r) || (hadNoGpu && r == "0")) KvSet(ge, "Renderer", "1");   // back on after 3.5 turned it off
        if (ge != before && SaveText(geF, ge)) g_syncLog += "MM6GraphicsEnhancer.ini: NewHUD, FullHD, TexturesHD = 1, Supersampling = 0\r\n";
    }
    // 7.10: the render distance - the whole area. The 3D world on the graphics card (Direct3D 9 and RTX Remix) draws
    //  the whole map (terrain, water, trees, buildings, people) out to 320000 units; MM6's own engine (what it sees,
    //  lights, picks and moves) is set to the enhancer's widest view, Maximum (31232, its limit - 32768 would overflow
    //  MM6's 16.16 sums). MM6_DX9.ini [Display] FullViewDistance = 0 leaves the enhancer's own setting.
    if (companion && !ge.empty() && GetPrivateProfileIntA("Display", "FullViewDistance", 1, ini.c_str())) {
        std::string vr;
        if (!KvGet(ge, "ViewRange", vr) || vr != "2") {
            KvSet(ge, "ViewRange", "2");
            if (SaveText(geF, ge)) g_syncLog += "MM6GraphicsEnhancer.ini: ViewRange = 2 (Maximum - the render distance the whole area)\r\n";
        }
    }
    // 4.35: the enhancer's profile for the GPU world / RTX Remix. With the 3D world on the graphics card the enhancer's own
    // HD picture is never shown, so its CPU effects on it only cost time - and some disagree with the Direct3D 9 / RTX
    // world: View shear tilts the enhancer's camera (clicks then miss what the GPU world shows), its 2D shadows, AO,
    // god rays, lens flare and reflections are what RTX Remix does for real. They are switched off while the GPU world is
    // on; the player's own values are kept in MM6_DX9.ini [GraphicsEnhancerSaved] and put back when it is switched off.
    // Kept: Full HD, New HUD, HD textures, weather, view range, everything of the interface and gameplay.
    if (companion && !ge.empty()) {
        static const char* keys[][2] = {
            {"EdgeAA", "0"}, {"CloudShadows", "0"}, {"GodRays", "0"}, {"LensFlare", "0"}, {"AmbientParticles", "0"},
            {"ModelShadows", "0"}, {"Wildlife", "0"}, {"Grass", "0"}, {"AmbientOcclusion", "0"}, {"WaterReflections", "0"},
            {"MorningMist", "0"}, {"Waves", "0"}, {"ViewShear", "0"}, {"Supersampling", "0"}};
        std::string before = ge, changed;
        for (auto& k : keys) {
            char saved[32]; GetPrivateProfileStringA("GraphicsEnhancerSaved", k[0], "\x01", saved, sizeof saved, ini.c_str());
            bool haveSaved = saved[0] != 1;
            std::string cur; bool haveCur = KvGet(ge, k[0], cur);
            if (worldOn) {
                if (haveCur && cur != k[1]) {
                    if (!haveSaved) WritePrivateProfileStringA("GraphicsEnhancerSaved", k[0], cur.c_str(), ini.c_str());
                    KvSet(ge, k[0], k[1]); changed += std::string(k[0]) + " ";
                }
            } else if (haveSaved) {
                KvSet(ge, k[0], saved); WritePrivateProfileStringA("GraphicsEnhancerSaved", k[0], NULL, ini.c_str());
                changed += std::string(k[0]) + "=" + saved + " ";
            }
        }
        if (ge != before && SaveText(geF, ge))
            g_syncLog += worldOn ? "MM6GraphicsEnhancer.ini: GPU world / RTX profile - off: " + changed + "(your values kept in MM6_DX9.ini)\r\n"
                                 : "MM6GraphicsEnhancer.ini: your own values back: " + changed + "\r\n";
    }
}
static void WriteSyncLog(const std::string& dir) {
    std::string t = "MM6 DX9 launcher - settings files brought in line before the last start\r\n";
    t += g_syncLog.empty() ? "(nothing needed changing)\r\n" : g_syncLog;
    SaveText(dir + "MM6_DX9_launch.log", t);
}
static std::string g_modeDev;
static bool SetGameDisplayMode(const std::string& ini, bool companion) {
    int w = GetPrivateProfileIntA("Display", "ResolutionWidth", 0, ini.c_str());
    int h = GetPrivateProfileIntA("Display", "ResolutionHeight", 0, ini.c_str());
    int hz = GetPrivateProfileIntA("Display", "RefreshRate", 0, ini.c_str());
    int mon = GetPrivateProfileIntA("Display", "Monitor", 0, ini.c_str());
    int full = GetPrivateProfileIntA("Display", "GrayFaceFullscreen", -1, ini.c_str());
    bool hi = GetPrivateProfileIntA("Display", "HighestRefreshRate", 1, ini.c_str()) != 0;
    if (!companion || full == 0) return false;                             // DX9 mode: its own exclusive full screen
    std::vector<Mon> v = Monitors();
    if (v.empty()) return false;
    if (mon < 0 || mon >= (int)v.size()) mon = 0;
    DEVMODEA cur = {}; cur.dmSize = sizeof cur;
    if (!EnumDisplaySettingsA(v[mon].dev, ENUM_CURRENT_SETTINGS, &cur)) return false;
    if (w < 640 || h < 480) {                                              // desktop resolution: only the refresh rate may change
        if (!hi) return false;
        w = cur.dmPelsWidth; h = cur.dmPelsHeight; hz = 0;
    }
    // no rate chosen ("Highest refresh rate"): the highest this display offers at that size
    if (hz <= 1 && hi) {
        DEVMODEA e = {}; e.dmSize = sizeof e;
        for (DWORD i = 0; EnumDisplaySettingsA(v[mon].dev, i, &e); i++)
            if ((int)e.dmPelsWidth == w && (int)e.dmPelsHeight == h && e.dmBitsPerPel == 32 && (int)e.dmDisplayFrequency > hz) hz = e.dmDisplayFrequency;
    }
    if ((int)cur.dmPelsWidth == w && (int)cur.dmPelsHeight == h
        && (hz <= 1 || abs((int)cur.dmDisplayFrequency - hz) <= 1)) return false;   // already so
    g_syncLog += "display: " + std::to_string(w) + " x " + std::to_string(h) + " at " + std::to_string(hz) + " Hz (was "
               + std::to_string(cur.dmDisplayFrequency) + " Hz)\r\n";
    DEVMODEA dm = {}; dm.dmSize = sizeof dm;
    dm.dmPelsWidth = w; dm.dmPelsHeight = h; dm.dmBitsPerPel = 32; dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    if (hz > 1) { dm.dmDisplayFrequency = hz; dm.dmFields |= DM_DISPLAYFREQUENCY; }
    LONG cr = ChangeDisplaySettingsExA(v[mon].dev, &dm, NULL, CDS_FULLSCREEN, NULL);
    if (cr != DISP_CHANGE_SUCCESSFUL && hz > 1) {               // that rate not taken: the size at the display's rate
        dm.dmFields &= ~DM_DISPLAYFREQUENCY; cr = ChangeDisplaySettingsExA(v[mon].dev, &dm, NULL, CDS_FULLSCREEN, NULL);
    }
    if (cr != DISP_CHANGE_SUCCESSFUL) {
        g_syncLog += "display: " + std::to_string(w) + " x " + std::to_string(h) + " could not be set (" + std::to_string(cr)
                   + ") - the desktop mode stays; RTX mode still draws its picture at that size and scales it\r\n";
        return false;
    }
    g_modeDev = v[mon].dev;
    Sleep(300);
    return true;
}

// ---- crash guard ----
// If the game crashes (GrayFace's patch writes ErrorLog.txt, or MM6 ends with an exception code) while the 2560x1440
// Full HD world or a custom display mode was in use, those are set back so the next start works.
static FILETIME FileTimeOf(const std::string& f) {
    FILETIME t = {}; WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExA(f.c_str(), GetFileExInfoStandard, &a)) t = a.ftLastWriteTime;
    return t;
}
static bool g_ownPatchRun = false;   // (8.89: this start runs with MM6 DX9's own patch - only then is it judged afterwards)
static void SetOwnPatch(const std::string& dir);
static void CrashGuard(const std::string& dir, DWORD code, FILETIME logBefore, bool modeSet) {
    FILETIME logAfter = FileTimeOf(dir + "ErrorLog.txt");
    // (4.25: a crash is the game ending with an error code - ErrorLog.txt alone is also written for a script message
    //  while the game keeps running, and that switched the GPU world, and with it RTX, off)
    bool crashed = code >= 0xC0000000 && code != 0xC000013A;
    (void)logAfter;
    // 8.88: MM6 DX9's own patch (testing) - switched back to GrayFace's by itself when the game crashed with it, or when
    //  it could not load MMExtension (the bridge runs in it); the next start has GrayFace's patch again
    {
        std::string ini = dir + "MM6_DX9.ini";
        if (g_ownPatchRun && GetPrivateProfileIntA("General", "OwnPatch", 0, ini.c_str())) {   // (8.89: only a start that ran with it - switched on in the settings during a game, it is used from the next)
            std::vector<char> pl; std::string why;
            // 9.30: one crash no longer sends it back for good (any crash did - the game was left on GrayFace's patch ever
            //  after): only three starts in a row that crash with it; a start that ends normally clears the count
            int nc = GetPrivateProfileIntA("General", "OwnPatchCrashes", 0, ini.c_str());
            if (crashed) { nc++; WritePrivateProfileStringA("General", "OwnPatchCrashes", std::to_string(nc).c_str(), ini.c_str()); }
            else if (nc) WritePrivateProfileStringA("General", "OwnPatchCrashes", "0", ini.c_str());
            if (crashed && nc >= 3) why = "the game crashed with it 3 starts in a row";
            else if (crashed) {
                FILE* lg = fopen((dir + "MM6_DX9_launch.log").c_str(), "ab");
                if (lg) { fprintf(lg, "MM6 DX9 Patch: the game crashed (%d of 3 in a row before GrayFace's is put back) - kept\r\n", nc); fclose(lg); }
            }
            else if (!ReadFile(dir + "MM6_DX9_patch.log", pl)) why = "it did not run (no MM6_DX9_patch.log)";
            else { std::string t(pl.begin(), pl.end()); if (t.find("MMExtension.dll loaded") == std::string::npos) why = "it could not load MMExtension"; }
            if (!why.empty()) {
                WritePrivateProfileStringA("General", "OwnPatch", "0", ini.c_str());
                FILE* lg = fopen((dir + "MM6_DX9_launch.log").c_str(), "ab");
                if (lg) { fprintf(lg, "MM6 DX9 Patch: switched back to GrayFace's by itself - %s (MM6_DX9_patch.log; [General] OwnPatch = 0 now)\r\n", why.c_str()); fclose(lg); }
                SetOwnPatch(dir);
                if (crashed) return;                                    // (the patch was the newest thing - nothing else switched off)
            }
        }
    }
    if (!crashed) return;
    std::string cfg = dir + "MM6DX9Bridge.cfg", ini = dir + "MM6_DX9.ini", what;
    std::vector<char> c;
    if (ReadFile(cfg, c)) {
        std::string t(c.begin(), c.end());
        std::string hv;
        if (KvGet(t, "FullHDHeight", hv) && hv != "1080" && KvSet(t, "FullHDHeight", "1080")) {
            HANDLE h = CreateFileA(cfg.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(h, t.data(), (DWORD)t.size(), &wr, NULL); CloseHandle(h); }
            what += "  - Full HD resolution: back to 1920x1080 (was " + std::string(hv == "1584" ? "2816x1584" : hv == "1440" ? "2560x1440" : hv == "480" ? "640x480" : "Match the display") + ")\n";
        }
    }
    // Only Direct3D 9 draws (4.2) - after a crash the newest, experimental part is switched off instead: the 3D world
    // on the graphics card (pause menu > Options turns it back on)
    if (Exists(dir + "MM6patch.dll") && GetPrivateProfileIntA("General", "GpuWorld", 1, ini.c_str()) != 0
        && GetPrivateProfileIntA("General", "DirectX9Output", 1, ini.c_str()) != 2) {   // (RTX mode needs it)
        WritePrivateProfileStringA("General", "GpuWorld", "0", ini.c_str());
        what += "  - 3D world on the graphics card: off (MM6's own picture, still through Direct3D 9)\n";
    }
    if (modeSet) {
        WritePrivateProfileStringA("Display", "ResolutionWidth", "0", ini.c_str());
        WritePrivateProfileStringA("Display", "ResolutionHeight", "0", ini.c_str());
        WritePrivateProfileStringA("Display", "RefreshRate", "0", ini.c_str());
        WritePrivateProfileStringA("Display", "HighestRefreshRate", "0", ini.c_str());
        what += "  - Display resolution and refresh rate: back to your desktop settings\n";
    }
    // 4.79: MM6 DX9's own crash log (ddraw.dll writes it when the game dies): where it happened and what it was doing
    bool crashLog = false;
    {
        FILETIME ft = FileTimeOf(dir + "MM6_DX9_crash.log"), now; GetSystemTimeAsFileTime(&now);
        ULARGE_INTEGER a, b; a.LowPart = ft.dwLowDateTime; a.HighPart = ft.dwHighDateTime; b.LowPart = now.dwLowDateTime; b.HighPart = now.dwHighDateTime;
        crashLog = a.QuadPart && b.QuadPart >= a.QuadPart && b.QuadPart - a.QuadPart < 10ULL * 60 * 10000000;   // written in the last 10 minutes
    }
    std::string files = crashLog ? "MM6_DX9_crash.log, ErrorLog.txt and MM6_DX9_render.log" : "ErrorLog.txt and MM6_DX9_render.log";
    if (what.empty()) {
        if (crashLog) MessageBoxA(NULL, ("Might and Magic VI closed with an error.\n\nWhere it happened and what the game was doing is in MM6_DX9_crash.log next to MM6.exe. "
                                         "Please send " + files + ".").c_str(), TITLE, MB_ICONWARNING);
        return;
    }
    MessageBoxA(NULL, ("Might and Magic VI closed with an error. To make sure the next start works, these settings were set back:\n\n"
                       + what + "\nYou can choose them again in the pause menu. If it happens again, please send " + files + ".").c_str(),
                TITLE, MB_ICONWARNING);
}

// 6.59: first-start setup for the full release. MMExtension (GrayFace's stand-alone build, which he lets mods ship)
// comes in the zip; GrayFace's patch is downloaded from his official GitHub release and its installer run, when the
// player says yes; the Graphics Enhancer (DharmaCore) is not ours to ship - one notice says where it fits in.
static const char* GF_PATCH_URL = "https://github.com/GrayFace/Misc/releases/download/MM6Patch-2.5.7/MM6.Patch.v2.5.7.exe";
static bool EnhancerPresent(const std::string& dir) {
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((dir + "Scripts\\Modules\\MM6GE_*.lua").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h); return true;
}
static void FirstRunSetup(const std::string& dir) {
    std::string ini = dir + "MM6_DX9.ini";
    if (!Exists(dir + "MM6patch.dll") && !GetPrivateProfileIntA("Setup", "SkipPatchOffer", 0, ini.c_str())) {
        int a = MessageBoxA(NULL,
            "GrayFace's MM6 patch is not installed in this folder. MM6 DX9 and MMExtension need it.\n\n"
            "Download it now from GrayFace's official GitHub page and run its installer?\n"
            "(github.com/GrayFace/Misc - MM6 Patch v2.5.7, about 7 MB)\n\n"
            "Yes = download and install    No = start without it    Cancel = don't ask again",
            TITLE, MB_YESNOCANCEL | MB_ICONQUESTION);
        if (a == IDCANCEL) WritePrivateProfileStringA("Setup", "SkipPatchOffer", "1", ini.c_str());
        if (a == IDYES) {
            char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
            std::string f = std::string(tmp) + "MM6.Patch.v2.5.7.exe";
            DeleteUrlCacheEntryA(GF_PATCH_URL);
            if (URLDownloadToFileA(NULL, GF_PATCH_URL, f.c_str(), 0, NULL) != S_OK || !Exists(f)) {
                MessageBoxA(NULL, "The download did not work (no internet, or GitHub could not be reached).\n\n"
                                  "Get \"MM6.Patch.v2.5.7.exe\" yourself from github.com/GrayFace/Misc/releases (or grayface.github.io/mm), "
                                  "install it into this folder, then start launch.exe again.", TITLE, MB_ICONWARNING);
            } else {
                MessageBoxA(NULL, ("GrayFace's patch installer opens now. If it asks for the game folder, choose:\n\n" + dir).c_str(),
                            TITLE, MB_ICONINFORMATION);
                SHELLEXECUTEINFOA si = {sizeof si};
                si.fMask = SEE_MASK_NOCLOSEPROCESS; si.lpVerb = "open"; si.lpFile = f.c_str(); si.lpDirectory = dir.c_str(); si.nShow = SW_SHOWNORMAL;
                if (ShellExecuteExA(&si) && si.hProcess) { WaitForSingleObject(si.hProcess, INFINITE); CloseHandle(si.hProcess); }
                if (!Exists(dir + "MM6patch.dll"))
                    MessageBoxA(NULL, ("GrayFace's patch is still not in the game folder:\n" + dir + "\n\nRun the installer again and choose that folder.").c_str(),
                                TITLE, MB_ICONWARNING);
            }
        }
    }
    if (Exists(dir + "MM6patch.dll") && !Exists(dir + "ExeMods\\MMExtension.dll") && !GetPrivateProfileIntA("Setup", "MMExtNotice", 0, ini.c_str())) {
        MessageBoxA(NULL, "MMExtension is not in the game folder.\n\nCopy the \"ExeMods\" and \"Scripts\" folders from MM6_DX9_Full.zip next to MM6.exe "
                          "(let them merge), then start launch.exe again.", TITLE, MB_ICONINFORMATION);
        WritePrivateProfileStringA("Setup", "MMExtNotice", "1", ini.c_str());
    }
    if (Exists(dir + "ExeMods\\MMExtension.dll") && !EnhancerPresent(dir) && !GetPrivateProfileIntA("Setup", "EnhancerNotice", 0, ini.c_str())) {
        MessageBoxA(NULL, "Optional: DharmaCore's MM6 Graphics Enhancer is not installed.\n\n"
                          "The game runs without it. With it you also get its Full HD world, HD textures, 3D ships and barrels, its new "
                          "HUD and the HD Upscaler. Install it from its own page, then start launch.exe again.\n\n(This message is shown once.)",
                    TITLE, MB_ICONINFORMATION);
        WritePrivateProfileStringA("Setup", "EnhancerNotice", "1", ini.c_str());
    }
}

// 8.87: MM6 DX9's own MM6patch.dll (patch\mm6dx9patch.cpp, written from scratch) instead of GrayFace's - [General]
//  OwnPatch = 1. GrayFace's is kept as MM6patch.dll.grayface and put back with OwnPatch = 0 (the default).
static bool IsOwnPatch(const std::string& f) {
    std::vector<char> b; if (!ReadFile(f, b)) return false;
    static const char m[] = "MM6DX9-OWNPATCH";
    return std::search(b.begin(), b.end(), m, m + sizeof m - 1) != b.end();
}
static void SetOwnPatch(const std::string& dir) {
    std::string ini = dir + "MM6_DX9.ini", p = dir + "MM6patch.dll", gf = p + ".grayface", err;
    // 8.90: on by itself the first time (the setting was never written) - a failed start puts GrayFace's back (OwnPatch = 0)
    if (GetPrivateProfileIntA("General", "OwnPatchTried", 0, ini.c_str()) < 10) { WritePrivateProfileStringA("General", "OwnPatchTried", "10", ini.c_str()); WritePrivateProfileStringA("General", "OwnPatchCrashes", "0", ini.c_str());   /* (9.30: on again - an earlier crash had put GrayFace's back for good) */   /* (8.91: once more with the CD fix) */ WritePrivateProfileStringA("General", "OwnPatch", "1", ini.c_str()); g_syncLog += "MM6 DX9 Patch: switched on by itself for testing (first start with it)\r\n"; }
    bool own = GetPrivateProfileIntA("General", "OwnPatch", 0, ini.c_str()) != 0;
    g_syncLog += std::string("MM6 DX9 Patch: [General] OwnPatch = ") + (own ? "1" : "0") + "; MM6patch.dll " + (Exists(p) ? (IsOwnPatch(p) ? "is MM6 DX9's" : "is GrayFace's") : "missing") + (Exists(gf) ? ", GrayFace's kept as MM6patch.dll.grayface" : "") + "\r\n";
    if (own) {
        if (Exists(p) && !IsOwnPatch(p)) { if (Exists(gf)) DeleteFileA(gf.c_str()); if (!MoveFileExA(p.c_str(), gf.c_str(), MOVEFILE_REPLACE_EXISTING)) { g_syncLog += "MM6 DX9 Patch: GrayFace's MM6patch.dll could not be put aside (error " + std::to_string(GetLastError()) + ") - kept\r\n"; return; } }
        // 8.91: no CD - MM6 reads mm6.ini [settings] use_cd at its start (1 = look for disk 2's Anims2.vid on a CD drive,
        //  "Please insert disk 2" if none); 0 = no CD check, its videos from the game folder's Anims (where it looks first)
        if (Exists(dir + "Anims\\Anims2.vid")) { WritePrivateProfileStringA("Settings", "use_cd", "0", (dir + "MM6.ini").c_str()); g_syncLog += "MM6 DX9 Patch: no CD needed (MM6.ini use_cd = 0 - the videos are in Anims)\r\n"; }
        else g_syncLog += "MM6 DX9 Patch: Anims\\Anims2.vid is not in the game folder - MM6 asks for disk 2 (copy Anims2.vid from the CD into Anims)\r\n";
        int wr = WriteResource(106, p, err);
        if (wr == 1) err = "the file is in use or protected (is MM6.exe still running?)";
        if (wr == 0 && (g_ownPatchRun = IsOwnPatch(p), true)) g_syncLog += "MM6 DX9 Patch: MM6 DX9's own MM6patch.dll in use (GrayFace's kept as MM6patch.dll.grayface; [General] OwnPatch = 0 puts it back)\r\n";
        else g_syncLog += "MM6 DX9 Patch: could not be written - " + err + "\r\n";
    } else if (Exists(gf) && (!Exists(p) || IsOwnPatch(p))) {
        DeleteFileA(p.c_str());
        if (MoveFileExA(gf.c_str(), p.c_str(), 0)) g_syncLog += "MM6 DX9 Patch: GrayFace's MM6patch.dll back ([General] OwnPatch = 0)\r\n";
    }
}
// 8.85: the Graphics Enhancer retired. Everything of it MM6 DX9 still uses is in MM6_DX9_Assets (taken in by
//  MakeAssetsFolder; every other Data\MM6GraphicsEnhancer-* file kept in MM6_DX9_Assets\Enhancer); then the Enhancer's
//  scripts and files are moved out of the game into MM6_DX9_Enhancer_Backup (same folders inside) - nothing deleted.
//  A file is only moved when MM6 DX9's copy of it is there. [General] RemoveEnhancer = 0 keeps the Enhancer;
//  RestoreEnhancer = 1 puts every backed-up file back (once).
static void RetireEnhancer(const std::string& dir) {
    std::string ini = dir + "MM6_DX9.ini", bk = dir + "MM6_DX9_Enhancer_Backup\\", a = dir + "MM6_DX9_Assets\\";
    auto lower = [](std::string x) { for (auto& c : x) c = (char)tolower((unsigned char)c); return x; };
    auto mkdirs = [](const std::string& path) { for (size_t i = 3; i < path.size(); i++) if (path[i] == '\\') CreateDirectoryA(path.substr(0, i).c_str(), NULL); };
    if (GetPrivateProfileIntA("General", "RestoreEnhancer", 0, ini.c_str())) {
        int n = 0;
        std::function<void(const std::string&)> back = [&](const std::string& rel) {
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((bk + rel + "*").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return;
            do { std::string nm = fd.cFileName; if (nm == "." || nm == "..") continue;
                 if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { back(rel + nm + "\\"); continue; }
                 std::string to = dir + rel + nm; mkdirs(to); if (!Exists(to) && MoveFileExA((bk + rel + nm).c_str(), to.c_str(), 0)) n++;
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        };
        back("");
        WritePrivateProfileStringA("General", "RestoreEnhancer", "0", ini.c_str());
        WritePrivateProfileStringA("General", "RemoveEnhancer", "0", ini.c_str());
        g_syncLog += "Graphics Enhancer: " + std::to_string(n) + " files put back from MM6_DX9_Enhancer_Backup ([General] RestoreEnhancer; RemoveEnhancer = 0 now - Enhancer = 1 switches it on)\r\n";
        return;
    }
    if (!GetPrivateProfileIntA("General", "RemoveEnhancer", 1, ini.c_str())) return;
    if (GetPrivateProfileIntA("General", "Enhancer", 0, ini.c_str())) return;              // (switched on: it stays)
    CreateDirectoryA((a + "Enhancer").c_str(), NULL);
    int moved = 0, kept = 0, held = 0;
    auto moveOut = [&](const std::string& rel) {                                            // rel: under the game folder
        std::string from = dir + rel, to = bk + rel;
        if (!Exists(from)) return;
        mkdirs(to); if (Exists(to)) DeleteFileA(to.c_str());
        if (MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED)) moved++;
    };
    auto list = [&](const std::string& pat) { std::vector<std::string> v; WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((dir + pat).c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) { do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) v.push_back(fd.cFileName); while (FindNextFileA(h, &fd)); FindClose(h); } return v; };
    auto keep = [&](const std::string& from, const std::string& to) {                       // MM6 DX9's own copy (a hard link where it can)
        if (Exists(to)) return true;
        if (CreateHardLinkA(to.c_str(), from.c_str(), NULL) || CopyFileA(from.c_str(), to.c_str(), TRUE)) { kept++; return true; }
        return false;
    };
    // the Enhancer's data files: every one kept in MM6_DX9_Assets\Enhancer (its programs left out - MM6 DX9 does not run them)
    for (auto& nm : list("Data\\MM6GraphicsEnhancer*")) {
        std::string lo = lower(nm), from = dir + "Data\\" + nm;
        bool program = lo.size() > 4 && lo.compare(lo.size() - 4, 4, ".dll") == 0;
        bool lod = lo.find(".lod") != std::string::npos;
        if (!program && !lod && !keep(from, a + "Enhancer\\" + nm)) { held++; continue; }
        if (lod) { std::string base = nm; if (lo.size() > 7 && lo.compare(lo.size() - 7, 7, ".mm6dx9") == 0) base = nm.substr(0, nm.size() - 7);
                   if (!keep(from, a + "Textures\\" + base)) { held++; continue; } }
        moveOut("Data\\" + nm);
    }
    // its other files in Data: the HD archives, weather sounds and pictures, its logs
    for (const char* pat : {"Data\\zz_MM6GraphicsEnhancer*", "Data\\hd.bitmaps.lod*", "Data\\hd.sprites.lod", "Data\\MM6GE_*"}) for (auto& nm : list(pat)) {
        std::string lo = lower(nm);
        if (lo.find(".lod") != std::string::npos) { std::string base = nm; if (lo.size() > 7 && lo.compare(lo.size() - 7, 7, ".mm6dx9") == 0) base = nm.substr(0, nm.size() - 7);
            if (!keep(dir + "Data\\" + nm, a + "Textures\\" + base)) { held++; continue; } }
        moveOut("Data\\" + nm);
    }
    for (const char* pat : {"Data\\rain*.wav", "Data\\heavyrain*.wav", "Data\\thunder*.wav", "Data\\sandstorm*.wav"}) for (auto& nm : list(pat)) {
        if (!keep(dir + "Data\\" + nm, a + "Sounds\\" + nm)) { held++; continue; }
        moveOut("Data\\" + nm);
    }
    for (const char* nm : {"stormmist.pgm", "sandstorm_overlay.ppm"}) moveOut(std::string("Data\\") + nm);
    // its scripts: the loader, the title overlay, its menu and every module (the 3D objects' data is in MM6_DX9_Assets\Objects)
    bool objectsKept = true;
    for (auto& nm : list("Scripts\\Modules\\MM6GE_36_*3DData.lua")) objectsKept = objectsKept && Exists(a + "Objects\\" + nm);
    if (objectsKept) {
        for (const char* f : {"Scripts\\General\\MM6GraphicsEnhancer.lua", "Scripts\\General\\MM6GraphicsEnhancer.lua.off", "Scripts\\General\\MM6GraphicsEnhancerTitleOverlay.lua", "Scripts\\Global\\MM6GraphicsEnhancerMenu.lua"}) moveOut(f);
        for (auto& nm : list("Scripts\\Modules\\MM6GE_*")) moveOut("Scripts\\Modules\\" + nm);
    } else held++;
    WritePrivateProfileStringA("Setup", "EnhancerNotice", "1", ini.c_str());               // (no "not installed" note for it)
    if (moved || held) g_syncLog += "Graphics Enhancer retired: " + std::to_string(moved) + " of its files moved to MM6_DX9_Enhancer_Backup, " + std::to_string(kept) + " kept for MM6 DX9 in MM6_DX9_Assets" +
        (held ? ", " + std::to_string(held) + " left where they are (MM6 DX9's copy could not be made)" : "") + " - [General] RestoreEnhancer = 1 puts them back\r\n";
}
// 8.46: the folder for assets the player adds (MM6 DX9 brings no sound or picture files of its own): made once, with a
//  note of what goes where
// 8.99: MM6 DX9's own look, free to share - sounds (rain, storm, thunder, surf, river, ducks, birds) and HUD pictures
//  (button icons, magnifiers, the clock's day / night window), all made for MM6 DX9 (assetgen\*.py) - carried inside
//  launch.exe and written to MM6_DX9_Data next to MM6.exe, each file only when it is missing or different.
static void ExtractOwnData(const std::string& dir) {
    HRSRC r = FindResourceA(NULL, MAKEINTRESOURCEA(107), (LPCSTR)RT_RCDATA); if (!r) return;
    DWORD sz = SizeofResource(NULL, r); const uint8_t* p = (const uint8_t*)LockResource(LoadResource(NULL, r));
    if (!p || sz < 8 || memcmp(p, "MM6P", 4)) return;
    auto u16 = [&](size_t o) { return (uint32_t)(p[o] | p[o + 1] << 8); };
    auto u32 = [&](size_t o) { return (uint32_t)(p[o] | p[o + 1] << 8 | p[o + 2] << 16 | (uint32_t)p[o + 3] << 24); };
    uint32_t n = u32(4); size_t o = 8; int wrote = 0, same = 0, bad = 0;
    std::string base = dir + "MM6_DX9_Data\\"; CreateDirectoryA(base.c_str(), NULL);
    for (uint32_t i = 0; i < n && o + 2 <= sz; i++) {
        uint32_t nl = u16(o); o += 2; if (o + nl + 12 > sz) break;
        std::string name((const char*)p + o, nl); o += nl;
        uint32_t raw = u32(o), crc = u32(o + 4), zs = u32(o + 8); o += 12; if (o + zs > sz) break;
        std::string to = base + name;
        for (size_t k = base.size(); k < to.size(); k++) if (to[k] == '\\') CreateDirectoryA(to.substr(0, k).c_str(), NULL);
        std::vector<char> cur;
        if (ReadFile(to, cur) && cur.size() == raw && (uint32_t)crc32(0, (const Bytef*)cur.data(), (uInt)cur.size()) == crc) { same++; o += zs; continue; }
        std::vector<uint8_t> out(raw); uLongf ol = raw;
        if (uncompress(out.data(), &ol, p + o, zs) != Z_OK || ol != raw) { bad++; o += zs; continue; }
        o += zs;
        HANDLE h = CreateFileA(to.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) { bad++; continue; }
        DWORD wr = 0; WriteFile(h, out.data(), raw, &wr, NULL); CloseHandle(h); if (wr == raw) wrote++; else bad++;
    }
    g_syncLog += "MM6 DX9's own sounds and pictures (MM6_DX9_Data): " + std::to_string(wrote) + " written, " + std::to_string(same) + " already there" + (bad ? ", " + std::to_string(bad) + " could not be written" : std::string()) + "\r\n";
}
// 9.01: RTX Remix installed by itself. When its files are not next to MM6.exe (d3d9.dll and the .trex folder),
//  launch.exe asks GitHub for NVIDIA's newest RTX Remix runtime release (github.com/NVIDIAGameWorks/rtx-remix), downloads
//  its zip (a small window shows how far), unpacks it with Windows' own tar.exe and copies it in: d3d9.dll (any other
//  d3d9.dll kept as d3d9.dll.before-remix), the .trex folder, and the release's other files only where none are there
//  yet (your rtx.conf / dxvk.conf / user.conf are never replaced). MM6_DX9.ini [General] AutoInstallRemix = 0: never.
//  A failed try is not repeated the same day.
struct DlProgress : public IBindStatusCallback {
    HWND w; DWORD last = 0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == IID_IUnknown || r == IID_IBindStatusCallback) { *p = this; return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE OnStartBinding(DWORD, IBinding*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPriority(LONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OnLowResource(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnProgress(ULONG done, ULONG total, ULONG, LPCWSTR) override {
        if (GetTickCount() - last > 200) {
            last = GetTickCount(); char t[200];
            if (total) snprintf(t, sizeof t, "Installing RTX Remix (NVIDIA's path tracer) for MM6 DX9...\n\nDownloading: %lu of %lu MB", done >> 20, total >> 20);
            else snprintf(t, sizeof t, "Installing RTX Remix (NVIDIA's path tracer) for MM6 DX9...\n\nDownloading: %lu MB", done >> 20);
            SetWindowTextA(GetDlgItem(w, 1), t);
        }
        MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnStopBinding(HRESULT, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetBindInfo(DWORD*, BINDINFO*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDataAvailable(DWORD, DWORD, FORMATETC*, STGMEDIUM*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnObjectAvailable(REFIID, IUnknown*) override { return S_OK; }
};
static std::string HttpGet(const char* url) {
    std::string out; HINTERNET in = InternetOpenA("MM6DX9-launch", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0); if (!in) return out;
    HINTERNET h = InternetOpenUrlA(in, url, "Accept: application/vnd.github+json\r\n", (DWORD)-1, INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    if (h) { char b[8192]; DWORD n = 0; while (InternetReadFile(h, b, sizeof b, &n) && n) out.append(b, n); InternetCloseHandle(h); }
    InternetCloseHandle(in); return out;
}
static bool RunWait(const std::string& cmd, DWORD ms) {
    STARTUPINFOA si = {sizeof si}; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi;
    std::vector<char> c(cmd.begin(), cmd.end()); c.push_back(0);
    if (!CreateProcessA(NULL, c.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return false;
    DWORD r = WaitForSingleObject(pi.hProcess, ms), code = 1; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return r == WAIT_OBJECT_0 && code == 0;
}
static int CopyTree(const std::string& from, const std::string& to, bool overwrite) {
    CreateDirectoryA(to.c_str(), NULL); int n = 0;
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((from + "\\*").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        std::string nm = fd.cFileName; if (nm == "." || nm == "..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) n += CopyTree(from + "\\" + nm, to + "\\" + nm, overwrite);
        else if (CopyFileA((from + "\\" + nm).c_str(), (to + "\\" + nm).c_str(), !overwrite)) n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h); return n;
}
static std::string FindDirWith(const std::string& root, const char* file, int depth) {
    if (Exists(root + "\\" + file)) return root;
    if (depth <= 0) return "";
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((root + "\\*").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return "";
    std::string got;
    do { std::string nm = fd.cFileName; if (nm != "." && nm != ".." && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { got = FindDirWith(root + "\\" + nm, file, depth - 1); if (!got.empty()) break; } } while (FindNextFileA(h, &fd));
    FindClose(h); return got;
}
static bool RemixThere(const std::string& dir) {   // (its bridge d3d9.dll next to MM6.exe, its runtime in .trex)
    return Exists(dir + "d3d9.dll") && (Exists(dir + ".trex\\NvRemixBridge.exe") || Exists(dir + ".trex\\d3d9.dll"));
}
static bool CanWriteDir(const std::string& dir) {
    std::string t = dir + "mm6dx9_write_test.tmp";
    HANDLE h = CreateFileA(t.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h); return true;
}
static void InstallRemix(const std::string& dir, bool elevated = false) {
    std::string ini = dir + "MM6_DX9.ini";
    if (!GetPrivateProfileIntA("General", "AutoInstallRemix", 1, ini.c_str())) return;
    if (RemixThere(dir)) return;
    // (9.07: the files go right next to MM6.exe; a protected folder - Program Files - asks for administrator rights once,
    //  for this alone: the same launch.exe again, elevated, with --install-remix)
    if (!elevated && !CanWriteDir(dir)) {
        char self[MAX_PATH]; GetModuleFileNameA(NULL, self, MAX_PATH);
        SHELLEXECUTEINFOA si = {sizeof si}; si.fMask = SEE_MASK_NOCLOSEPROCESS; si.lpVerb = "runas"; si.lpFile = self;
        si.lpParameters = "--install-remix"; si.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExA(&si) && si.hProcess) { WaitForSingleObject(si.hProcess, 30 * 60000); CloseHandle(si.hProcess); }
        g_syncLog += RemixThere(dir) ? "RTX Remix: installed next to MM6.exe (with administrator rights - the game folder is protected)\r\n"
                                                                : "RTX Remix: not installed - the game folder is protected and administrator rights were not given\r\n";
        return;
    }
    SYSTEMTIME st; GetLocalTime(&st); char today[16]; snprintf(today, sizeof today, "%04d%02d%02d", st.wYear, st.wMonth, st.wDay);
    char tried[32] = {}; GetPrivateProfileStringA("General", "RemixInstallTried", "", tried, sizeof tried, ini.c_str());
    if (!elevated && !strcmp(tried, today)) { g_syncLog += "RTX Remix: not installed - today's try failed (MM6_DX9_launch.log); tried again tomorrow\r\n"; return; }
    WritePrivateProfileStringA("General", "RemixInstallTried", today, ini.c_str());
    // the newest release and its runtime zip
    std::string js = HttpGet("https://api.github.com/repos/NVIDIAGameWorks/rtx-remix/releases/latest"), url, tag;
    { size_t t = js.find("\"tag_name\""); if (t != std::string::npos) { size_t a = js.find('"', js.find(':', t) + 1), b = a == std::string::npos ? a : js.find('"', a + 1); if (b != std::string::npos) tag = js.substr(a + 1, b - a - 1); } }
    for (size_t p = 0; (p = js.find("\"browser_download_url\"", p)) != std::string::npos; p++) {
        size_t a = js.find('"', js.find(':', p) + 1), b = a == std::string::npos ? a : js.find('"', a + 1); if (b == std::string::npos) break;
        std::string u = js.substr(a + 1, b - a - 1), l = u; for (auto& c : l) c = (char)tolower((unsigned char)c);
        size_t sl = l.rfind('/'); std::string fn = sl == std::string::npos ? l : l.substr(sl + 1);
        if (fn.size() < 5 || fn.compare(fn.size() - 4, 4, ".zip") || fn.find("remix") == std::string::npos) continue;
        if (fn.find("debug") != std::string::npos || fn.find("symbol") != std::string::npos || fn.find("pdb") != std::string::npos || fn.find("toolkit") != std::string::npos || fn.find("source") != std::string::npos) continue;
        // (9.07: MM6 is a 32-bit game: the build "for x86 games" - never the arm64 or x64 ones)
        if (fn.find("arm64") != std::string::npos || fn.find("x64-games") != std::string::npos || fn.find("for-x64") != std::string::npos) continue;
        bool x86 = fn.find("x86") != std::string::npos, rel = fn.find("release") != std::string::npos;
        if (x86 && rel) { url = u; break; }
        if (url.empty() || x86) url = u;
    }
    if (url.empty()) { g_syncLog += "RTX Remix: not installed - GitHub's release list could not be read (no internet?)\r\n"; return; }
    char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
    std::string zip = std::string(tmp) + "mm6dx9_remix.zip", un = std::string(tmp) + "mm6dx9_remix";
    HWND w = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "STATIC", "MM6 DX9", WS_POPUP | WS_BORDER | WS_VISIBLE, (GetSystemMetrics(SM_CXSCREEN) - 460) / 2, (GetSystemMetrics(SM_CYSCREEN) - 110) / 2, 460, 110, NULL, NULL, NULL, NULL);
    HWND t = CreateWindowExA(0, "STATIC", "Installing RTX Remix (NVIDIA's path tracer) for MM6 DX9...", WS_CHILD | WS_VISIBLE, 16, 16, 428, 80, w, (HMENU)1, NULL, NULL);
    SendMessageA(t, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE); UpdateWindow(w);
    DlProgress pr; pr.w = w; DeleteFileA(zip.c_str());
    HRESULT hr = URLDownloadToFileA(NULL, url.c_str(), zip.c_str(), 0, &pr);
    std::string why;
    if (hr != S_OK || !Exists(zip)) why = "the download failed";
    else {
        SetWindowTextA(t, "Installing RTX Remix (NVIDIA's path tracer) for MM6 DX9...\n\nUnpacking...");
        MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
        RunWait("cmd.exe /c rmdir /s /q \"" + un + "\"", 60000); CreateDirectoryA(un.c_str(), NULL);
        char sys[MAX_PATH]; GetSystemDirectoryA(sys, MAX_PATH);
        if (!RunWait("\"" + std::string(sys) + "\\tar.exe\" -xf \"" + zip + "\" -C \"" + un + "\"", 600000)
            && !RunWait("powershell.exe -NoProfile -Command \"Expand-Archive -LiteralPath '" + zip + "' -DestinationPath '" + un + "' -Force\"", 600000)) why = "the zip could not be unpacked";
        else {
            std::string root = FindDirWith(un, "d3d9.dll", 3);
            if (root.empty() || !Exists(root + "\\.trex")) why = "the zip has no d3d9.dll with a .trex folder";
            else {
                if (Exists(dir + "d3d9.dll")) MoveFileExA((dir + "d3d9.dll").c_str(), (dir + "d3d9.dll.before-remix").c_str(), MOVEFILE_REPLACE_EXISTING);
                int n = CopyFileA((root + "\\d3d9.dll").c_str(), (dir + "d3d9.dll").c_str(), FALSE) ? 1 : 0;
                n += CopyTree(root + "\\.trex", dir + ".trex", true);
                n += CopyTree(root, dir.substr(0, dir.size() - 1), false);           // (the rest only where nothing is there)
                if (!RemixThere(dir)) why = "the files could not be copied (folder write protected? run launch.exe as administrator once)";
                else g_syncLog += "RTX Remix: " + (tag.empty() ? std::string("the newest runtime") : tag) + " installed next to MM6.exe (" + std::to_string(n) + " files) - choose RTX in the settings\r\n";
            }
        }
    }
    DestroyWindow(w);
    DeleteFileA(zip.c_str()); RunWait("cmd.exe /c rmdir /s /q \"" + un + "\"", 60000);
    if (!why.empty()) g_syncLog += "RTX Remix: not installed - " + why + " (" + url + ")\r\n";
    else WritePrivateProfileStringA("General", "RemixInstallTried", "", ini.c_str());
}
static void MakeAssetsFolder(const std::string& dir) {
    std::string a = dir + "MM6_DX9_Assets", sd = a + "\\Sounds", note = a + "\\READ ME.txt";
    CreateDirectoryA(a.c_str(), NULL); CreateDirectoryA(sd.c_str(), NULL);
    // 8.47: the Graphics Enhancer's look - its HD textures and sprites, grass, reeds, 3D objects' data and weather
    //  sounds - taken into MM6 DX9's own folder, so the game keeps that look without the Enhancer installed. Each file
    //  once, only when MM6 DX9's folder does not have it yet; a hard link where the drive allows it (no second copy on
    //  the disk), else a copy. The Enhancer's own files stay where they are.
    {
        const char* subs[] = {"\\Textures", "\\World", "\\Objects", "\\Sounds", "\\Hud", "\\Menus"};
        for (const char* sb : subs) CreateDirectoryA((a + sb).c_str(), NULL);
        int n = 0;
        auto take = [&](const std::string& from, const std::string& to) {
            if (GetFileAttributesA(from.c_str()) == INVALID_FILE_ATTRIBUTES || GetFileAttributesA(to.c_str()) != INVALID_FILE_ATTRIBUTES) return;
            if (CreateHardLinkA(to.c_str(), from.c_str(), NULL) || CopyFileA(from.c_str(), to.c_str(), TRUE)) n++;
        };
        auto each = [&](const std::string& pat, const std::string& fromDir, const std::string& toDir, bool strip) {
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((fromDir + pat).c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE) return;
            do {
                std::string nm = fd.cFileName, lo = nm; for (char& c : lo) c = (char)tolower((unsigned char)c);
                if (lo == "bitmaps.lod" || lo == "00 patch.bitmaps.lod" || lo == "00 patch.bitmaps.lod.mm6dx9") continue;
                std::string out = nm;
                if (strip && lo.size() > 7 && lo.compare(lo.size() - 7, 7, ".mm6dx9") == 0) out = nm.substr(0, nm.size() - 7);
                take(fromDir + nm, toDir + out);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        };
        std::string data = dir + "Data\\";
        each("*.bitmaps.lod", data, a + "\\Textures\\", false);
        each("*.bitmaps.lod.mm6dx9", data, a + "\\Textures\\", true);
        take(data + "hd.sprites.lod", a + "\\Textures\\hd.sprites.lod");
        take(data + "MM6GraphicsEnhancer-HDSprites.tsv", a + "\\Textures\\HDSprites.tsv");
        take(data + "MM6GraphicsEnhancer-TextureToggle.tsv", a + "\\Textures\\TextureToggle.tsv");
        take(data + "MM6GraphicsEnhancer-Grass.bin", a + "\\World\\Grass.bin");
        take(data + "MM6GraphicsEnhancer-Reeds.bin", a + "\\World\\Reeds.bin");
        each("MM6GE_36_*3DData.lua", dir + "Scripts\\Modules\\", a + "\\Objects\\", false);
        for (const char* w : {"rain.wav", "heavyrain.wav", "rain_indoor.wav", "heavyrain_indoor.wav"}) take(data + w, a + "\\Sounds\\" + w);
        each("thunder*.wav", data, a + "\\Sounds\\", false);
        take(data + "MM6GraphicsEnhancer-Beach.wav", a + "\\Sounds\\beach.wav");          // (8.52: the shore)
        take(data + "MM6GraphicsEnhancer-River.wav", a + "\\Sounds\\river.wav");
        for (const char* nm : {"Birds", "Ducks", "Dragonfly", "Lily", "Whale"}) take(data + "MM6GraphicsEnhancer-" + nm + ".bin", a + "\\World\\" + nm + ".bin");   // (8.54: the wildlife)
        take(data + "MM6GraphicsEnhancer-Ducks.wav", a + "\\Sounds\\ducks.wav"); take(data + "MM6GraphicsEnhancer-BirdChirp2.wav", a + "\\Sounds\\birdchirp.wav");
        take(data + "MM6GraphicsEnhancer-BirdFlutter.wav", a + "\\Sounds\\birdflutter.wav"); take(data + "MM6GraphicsEnhancer-BirdChirp3.wav", a + "\\Sounds\\birdchirp2.wav");
        // (8.62: the HUD's painted pictures: buff medallions, buff pins, the clock's day / night window)
        for (const char* k : {"angel", "cold", "elec", "eye", "feather", "fire", "fly", "magic", "poison", "water"}) take(data + "MM6GraphicsEnhancer-Buff-" + k + "-1.r565", a + "\\Hud\\Buff-" + k + "-1.r565");
        for (const char* k : {"angel", "bless", "cold", "elec", "feather", "fire", "fly", "haste", "heroism", "magic", "poison", "shield", "stoneskin", "torch", "water", "wizardeye"}) take(data + "MM6GraphicsEnhancer-HudBG3-Pin-" + k + ".r565", a + "\\Hud\\HudBG3-Pin-" + k + ".r565");
        take(data + "MM6GraphicsEnhancer-ClockDial.bin", a + "\\Hud\\ClockDial.bin");
        for (const char* nm : {"Title16x9.bin", "Segue16x9.bin"}) take(data + "MM6GraphicsEnhancer-" + nm, a + "\\Menus\\" + nm);   // (8.64: the title screens' painted sides)
        // (8.64: the redrawn spell pictures, the HUD's button pictures and the schools' medallions)
        for (const char* pat : {"MM6GraphicsEnhancer-Spell-*.kic", "MM6GraphicsEnhancer-Ui-*.kic", "MM6GraphicsEnhancer-Journal-School-*.r565"}) {
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((data + pat).c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            do { std::string nm = fd.cFileName; if (nm.size() > 20) take(data + nm, a + "\\Hud\\" + nm.substr(20)); } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        if (n) { FILE* lg = fopen((dir + "MM6_DX9_launch.log").c_str(), "ab"); if (lg) { fprintf(lg, "Assets: %d of the Graphics Enhancer's look files taken into MM6_DX9_Assets\r\n", n); fclose(lg); } }
    }
    FILE* f = fopen(note.c_str(), "wb"); if (!f) return;   // (8.47: rewritten each start - always the current list)
    fputs("MM6 DX9 - assets you add\r\n"
          "=========================\r\n"
          "MM6 DX9 brings its own sounds and HUD pictures (MM6_DX9_Data, used first; [General] EnhancerLook = 1 in MM6_DX9.ini puts the copies here first). Your own sounds here:\r\n\r\n"
          "Sounds\\rain.wav            the rain loop (any PCM WAV; it loops)\r\n"
          "Sounds\\heavyrain.wav       the storm's rain loop (optional)\r\n"
          "Sounds\\rain_indoor.wav     the rain heard from inside (optional)\r\n"
          "Sounds\\thunder*.wav        thunder claps - any number: thunder1.wav, thunder2.wav, ...\r\n"
          "Sounds\\beach.wav         the surf, heard near the sea (played through, then a pause)\r\n"
          "Sounds\\river.wav         a stream, heard near flowing water (it loops)\r\n"
          "Sounds\\ducks.wav, birdchirp.wav, birdflutter.wav   the ducks, resting sparrows, sparrows taking off\r\n"
          "World\\Birds.bin, Ducks.bin, Dragonfly.bin, Lily.bin, Whale.bin   the wildlife's pictures\r\n"
          "Hud\\Buff-*.r565, HudBG3-Pin-*.r565, ClockDial.bin   the HUD's buff medallions and clock window\r\n"
          "Hud\\Spell-*.kic, Ui-*.kic, Journal-School-*.r565   the spell book's pictures, the HUD's buttons\r\n"
          "Menus\\Title16x9.bin, Segue16x9.bin   the painted sides of the title and new game screens\r\n"
          "Textures\\*.bitmaps.lod     HD textures (the 3D world / RTX Remix)\r\n"
          "Textures\\hd.sprites.lod    HD sprites, with Textures\\HDSprites.tsv (name, scale)\r\n"
          "Textures\\TextureToggle.tsv texture name aliases\r\n"
          "World\\Grass.bin, Reeds.bin  the 3D grass and reeds\r\n"
          "Objects\\*3DData.lua        the 3D objects' data\r\n\r\n"
          "launch.exe takes the Graphics Enhancer's own look files into these folders once\r\n"
          "(a hard link, no second copy where the drive allows), so the game keeps its look\r\n"
          "without the Enhancer installed.\r\n\r\n"
          "Without a file here, the same name in the game's Data folder is used (where the\r\n"
          "Graphics Enhancer keeps its own). [Display] WeatherSound = 0 in MM6_DX9.ini turns\r\n"
          "the weather's sound off.\r\n", f);
    fclose(f);
}
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR cmdIn, int) {
    // 4.21: real pixels, like the game (MM6 DX9's ddraw.dll makes it system DPI aware): at 125% / 150% display scaling
    // the work area and window frame are then measured in the same units the game window uses
    {
        HMODULE u = GetModuleHandleA("user32.dll");
        typedef BOOL(WINAPI * Ctx_t)(HANDLE); typedef BOOL(WINAPI * Aw_t)();
        Ctx_t f = (Ctx_t)GetProcAddress(u, "SetProcessDpiAwarenessContext");
        if (!f || !f((HANDLE)(INT_PTR)-2)) if (Aw_t g = (Aw_t)GetProcAddress(u, "SetProcessDPIAware")) g();
    }
    std::string dir = Dir();
    // "--restart <pid>" (from MM6 DX9's settings: mode, display output or resolution changed): wait until that game has
    // ended - and its launch.exe has put the display back - then start as usual with the new settings
    std::string cmdStr = cmdIn ? cmdIn : "";
    size_t rp = cmdStr.find("--restart");
    if (rp != std::string::npos) {
        DWORD pid = (DWORD)strtoul(cmdStr.c_str() + rp + 9, NULL, 10);
        size_t end = cmdStr.find_first_not_of(" 0123456789", rp + 9);
        cmdStr.erase(rp, (end == std::string::npos ? cmdStr.size() : end) - rp);
        if (HANDLE h = pid ? OpenProcess(SYNCHRONIZE, FALSE, pid) : NULL) { WaitForSingleObject(h, 20000); CloseHandle(h); }
        Sleep(1500);
    }
    while (!cmdStr.empty() && cmdStr.back() == ' ') cmdStr.pop_back();
    while (!cmdStr.empty() && cmdStr[0] == ' ') cmdStr.erase(0, 1);
    const char* cmd = cmdStr.c_str();
    bool installOnly = strstr(cmd, "--install-only") != NULL;
    if (strstr(cmd, "--install-remix")) { InstallRemix(dir, true); return RemixThere(dir) ? 0 : 1; }   // (9.07: the elevated copy)
    std::string exe = dir + "MM6.exe";
    if (!Exists(exe)) {
        MessageBoxA(NULL, "MM6.exe was not found.\n\nPut launch.exe in your Might and Magic VI folder, next to MM6.exe, and run it from there.",
                    TITLE, MB_ICONERROR);
        return 1;
    }

    std::string err;
    int r = Install(dir, err);
    if (installOnly) return r;
    if (r == 1) {
        if (!RunElevatedInstall()) {
            MessageBoxA(NULL, "Windows would not let the launcher write ddraw.dll and update MM6.exe (4 GB memory switch) in the game folder.\n\n"
                              "Run launch.exe as administrator once, or move the game to a folder you own (for example C:\\Games).",
                        TITLE, MB_ICONERROR);
            return 1;
        }
    } else if (r == 2) {
        MessageBoxA(NULL, err.c_str(), TITLE, MB_ICONERROR);
        return 1;
    }

    if (rp == std::string::npos) FirstRunSetup(dir);    // (6.59; not again when the settings restart the game)

    // pass through any arguments given to launch.exe; add MM6's own intro-skip switch
    std::string cl = "\"" + exe + "\"";
    if (GetPrivateProfileIntA("General", "SkipIntro", 1, (dir + "MM6_DX9.ini").c_str()) && !strstr(cmd, "-nomovie")) cl += " -nomovie";
    if (*cmd) { cl += " "; cl += cmd; }
    std::vector<char> clbuf(cl.begin(), cl.end()); clbuf.push_back(0);
    bool companion = Exists(dir + "MM6patch.dll") && GetPrivateProfileIntA("General", "Mode", 0, (dir + "MM6_DX9.ini").c_str()) != 1;
    SyncIniFiles(dir, companion);
    MakeAssetsFolder(dir); ExtractOwnData(dir);
    RetireEnhancer(dir);
    InstallRemix(dir);                                                 // (9.01; 9.07: next to MM6.exe, elevated when the folder is protected)
    SetOwnPatch(dir);                                                  // (8.87)                                               // (8.85)
    bool modeSet = SetGameDisplayMode(dir + "MM6_DX9.ini", companion);
    WriteSyncLog(dir);
    FILETIME logBefore = FileTimeOf(dir + "ErrorLog.txt");
    STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi = {};
    if (!CreateProcessA(exe.c_str(), clbuf.data(), NULL, NULL, FALSE, 0, NULL, dir.c_str(), &si, &pi)) {
        DWORD e = GetLastError();
        if (modeSet) ChangeDisplaySettingsExA(g_modeDev.c_str(), NULL, NULL, 0, NULL);
        if (e == ERROR_ELEVATION_REQUIRED) {
            if ((INT_PTR)ShellExecuteA(NULL, "runas", exe.c_str(), *cmd ? cmd : NULL, dir.c_str(), SW_SHOWNORMAL) > 32) return 0;
        }
        MessageBoxA(NULL, ("Could not start MM6.exe (error " + std::to_string(e) + ").").c_str(), TITLE, MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    // stay (invisibly) until the game ends: keeps the display mode, then the crash guard
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess);
    if (modeSet) ChangeDisplaySettingsExA(g_modeDev.c_str(), NULL, NULL, 0, NULL);
    CrashGuard(dir, code, logBefore, modeSet);
    return 0;
}
