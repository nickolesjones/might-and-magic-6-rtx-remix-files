// The 3D world on the graphics card (Graphics output Direct3D 9 / RTX Remix, Options > "3D world on the graphics card").
//
// MM6 draws its world on the CPU; RTX Remix (and any Direct3D tool) only ever saw finished pictures. Here the world is
// drawn again as real 3D geometry with Direct3D 9's fixed-function pipeline - world / view / projection matrices,
// textured triangles, depth buffer - into the same device that shows the frame:
//   * outdoors: the 128 x 128 terrain with its tile textures and every model (buildings, bridges, ships ...)
//   * indoors: every facet of the dungeon (rebuilt each frame, so doors move)
//   * monsters, NPCs, decorations (trees, torches ...) and objects (items, spells) as camera-facing sprites with the
//     right animation frame and direction
// All of it is read from the game's memory (the structures MMExtension documents; offsets for MM6) and the textures
// are decoded from BITMAPS.LOD / SPRITES.LOD by name. The camera is MM6's own (party / camera position, direction,
// look angle, view multiplier and projection centre).
// The game still draws its world on the CPU (mouse picking needs its depth buffer), but in the Full HD frame the world
// is keyed out (MM6DX9_WorldKey, called by the bridge script right before the enhancer shows the frame): what is left
// of the frame - the interface - is drawn over the GPU world with alpha. Menus and other screens stay as they were.
// The geometry, texture and camera code is in wlod.h and was checked against the real maps (test/worldtest.cpp).
#define XXH_INLINE_ALL
#include "../third_party/xxhash/xxhash.h"
#include "common.h"
#include "wlod.h"
#include "proctree.h"
#include "upscale.h"
#include <psapi.h>
#include <cstdarg>
#include "dxtc.h"
#include "obj3d.h"
#include "remodel.h"
#include <math.h>
#include <algorithm>
#include <functional>
#include <set>
#include <deque>
#include <unordered_map>

using wl::Get;

// ---------------------------------------------------------------- MM6 memory (MMExtension's structs, MM6 offsets)
namespace mm {
static const uint32_t INDOOR_OR_OUTDOOR = 0x6107D4;                  // 1 indoor, 2 outdoor
static const uint32_t OUTDOOR = 0x6297A8;                                 // outdoor map
static const uint32_t INDOOR = 0x5F7AA8;                                  // indoor map
static const uint32_t BITMAPS_LOD = 0x610AB8, SPRITES_LOD = 0x61AA10;
static const uint32_t TILEBIN = 0x610740;                             // count, then pointer
static const uint32_t SFT = 0x55DD88;
static const uint32_t DECLIST = 0x5E2188, OBJLIST = 0x5F6DF0;         // count, then pointer
static const uint32_t MONSTERS = 0x56F478, MONSTERS_N = 0x5B22F8;
static const uint32_t SPRITES = 0x5B23C8, SPRITES_N = 0x5B23C4;
static const uint32_t OBJECTS = 0x5C9AD8, OBJECTS_N = 0x5E2180;
static const uint32_t PARTY_X = 0x908C98, PARTY_DIR = 0x908CA4, PARTY_LOOK = 0x908CA8;
static const uint32_t CAMERA_X = 0x4D5150, VIEW_MUL = 0x6296F4, CENTER_X = 0x9DE3C0, CENTER_Y = 0x9DE3C4;
}

// memory that can be read (the game's pointers are checked before use)
// (the last readable regions are kept: thousands of checks a frame indoors would otherwise cost milliseconds)
static uintptr_t rgnLo[8], rgnHi[8]; static int rgnNext = 0; static DWORD rgnStamp = 0;
static bool Readable(const void* p, size_t n) {
    if (!p || (uintptr_t)p < 0x10000) return false;
    uintptr_t a = (uintptr_t)p, e = a + n;
    if (e < a) return false;
    DWORD now = GetTickCount();
    if (now - rgnStamp > 500) { memset(rgnHi, 0, sizeof rgnHi); rgnStamp = now; }   // memory can change: forget now and then
    for (int i = 0; i < 8; i++) if (a >= rgnLo[i] && e <= rgnHi[i]) return true;
    uintptr_t lo = 0, hi = 0;
    while (a < e) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery((const void*)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        if (!lo) lo = (uintptr_t)mi.BaseAddress;
        a = hi = (uintptr_t)mi.BaseAddress + mi.RegionSize;
    }
    rgnLo[rgnNext] = lo; rgnHi[rgnNext] = hi; rgnNext = (rgnNext + 1) & 7;
    return true;
}
template <class T> static T Rd(uint32_t a) { T v{}; if (Readable((const void*)(uintptr_t)a, sizeof v)) memcpy(&v, (const void*)(uintptr_t)a, sizeof v); return v; }

// ---------------------------------------------------------------- the game's LOD files (mapped once)
// 4.34: the LOD files are no longer mapped whole into memory - only their directories are read, each picture when it
// is needed. Mapped, the enhancer's 207 MB HD texture archive, its 64 MB HD sprites and MM6's own archives took ~300 MB
// of the 32-bit game's address space; with RTX Remix's bridge and the enhancer that ran it out of memory ("Not enough
// memory resources are available to process this command", MM6patch.dll, ErrorLog.txt 11:42 PM).
static uint8_t lodOpenMark;
struct MappedLod { HANDLE f = INVALID_HANDLE_VALUE; const uint8_t* p = nullptr; std::map<std::string, std::pair<uint64_t, uint32_t>> dir; bool tried = false; };
static MappedLod lodBmp, lodBmpPatch, lodSpr, lodSprPatch;
static wl::Lod palLod; static std::vector<std::vector<uint8_t>> palStore;   // BITMAPS.LOD's palettes (sprites need them)
static std::map<std::string, std::string> texAlias;                   // the enhancer's HD names -> MM6's name
static std::map<std::string, float> geFlow;                             // 5.08: running-water textures, units per second
static std::map<std::string, std::pair<int, int>> geTexSize;         // the enhancer's 3D objects: texture -> size its coordinates use
static bool ReadAt(HANDLE f, uint64_t off, void* dst, uint32_t n) {
    LARGE_INTEGER li; li.QuadPart = (LONGLONG)off;
    if (!SetFilePointerEx(f, li, NULL, FILE_BEGIN)) return false;
    DWORD got = 0; return ReadFile(f, dst, n, &got, NULL) && got == n;
}
// a record of an archive, read into one of 8 buffers used in turn (a result stays valid for the next 7 reads)
static bool LFind(MappedLod& L, const std::string& name, const uint8_t*& r, uint32_t& sz) {
    if (!L.p) return false;
    auto it = L.dir.find(wl::Lower(name));
    if (it == L.dir.end()) return false;
    static std::vector<uint8_t> bufs[8]; static int next = 0;
    std::vector<uint8_t>& b = bufs[next]; next = (next + 1) & 7;
    b.resize(it->second.second);
    if (!ReadAt(L.f, it->second.first, b.data(), it->second.second)) return false;
    r = b.data(); sz = it->second.second;
    return true;
}
// 8.47: the look's assets - the HD textures and sprites, the grass, the reeds, the 3D objects' data - are found in
//  MM6_DX9_Assets (next to MM6.exe) first, then where the Graphics Enhancer keeps them (Data\, Scripts\Modules\): kept
//  in MM6 DX9's own folder they no longer need the Enhancer installed.
//  MM6_DX9_Assets\Textures\  *.bitmaps.lod, hd.sprites.lod, HDSprites.tsv, TextureToggle.tsv
//  MM6_DX9_Assets\World\     Grass.bin, Reeds.bin
//  MM6_DX9_Assets\Objects\   *3DData.lua (the 3D objects' data)
static std::string AssetPath(const char* sub, const char* name, const char* geName) {
    { std::string o = OwnData(sub, name); if (!o.empty()) return o; }   // (8.99)
    std::string a = ExeDirPath() + "MM6_DX9_Assets\\" + sub + "\\" + name;
    if (GetFileAttributesA(a.c_str()) != INVALID_FILE_ATTRIBUTES) return a;
    return GeData(geName);
}
static void OpenLod(MappedLod& L, const char* name) {
    if (L.tried) return;
    L.tried = true;
    std::string p = (strchr(name, ':') ? std::string(name) : ExeDirPath() + "Data\\" + name);   // (8.47: a full path - from the assets folder)
    L.f = CreateFileA(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, NULL);
    if (L.f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER fsz; GetFileSizeEx(L.f, &fsz);
    uint8_t hd[0x120];
    bool ok = ReadAt(L.f, 0, hd, sizeof hd) && !memcmp(hd, "LOD", 3);
    if (ok) {
        uint32_t base = wl::Get<uint32_t>(hd + 0x110), cnt = wl::Get<uint32_t>(hd + 0x11C);
        std::vector<uint8_t> d((size_t)cnt * 32);
        if (cnt > 200000 || base + (uint64_t)cnt * 32 > (uint64_t)fsz.QuadPart || !ReadAt(L.f, base, d.data(), (uint32_t)d.size())) ok = false;
        else for (uint32_t i = 0; i < cnt; i++) {
            const uint8_t* e = d.data() + (size_t)i * 32;
            uint32_t off = wl::Get<uint32_t>(e + 16), n = wl::Get<uint32_t>(e + 20);
            if (base + (uint64_t)off + n > (uint64_t)fsz.QuadPart) continue;
            L.dir[wl::Lower(std::string((const char*)e, strnlen((const char*)e, 16)))] = {base + (uint64_t)off, n};
        }
    }
    if (ok) { L.p = &lodOpenMark; Log("GPU world: %s, %u files", name, (unsigned)L.dir.size()); }
    else { CloseHandle(L.f); L.f = INVALID_HANDLE_VALUE; Log("GPU world: %s could not be read", name); Diag("GPU world: Data\\%s could not be read (the world needs it for textures / sprites)", name); }
}
static void LoadPalettes() {
    static bool done = false;
    if (done || !lodBmp.p) return;
    done = true;
    for (auto& kv : lodBmp.dir) {
        if (kv.first.compare(0, 3, "pal") != 0 || kv.second.second > 4096) continue;
        palStore.emplace_back(kv.second.second);
        if (!ReadAt(lodBmp.f, kv.second.first, palStore.back().data(), kv.second.second)) { palStore.pop_back(); continue; }
    }
    // (pointers after all reads: the vector of buffers no longer moves)
    size_t k = 0;
    for (auto& kv : lodBmp.dir) {
        if (kv.first.compare(0, 3, "pal") != 0 || kv.second.second > 4096) continue;
        if (k < palStore.size()) { palLod.files[kv.first] = {palStore[k].data(), (uint32_t)palStore[k].size()}; k++; }
    }
}
// 4.24: the enhancer's HD pictures. Its HD textures are extra *.bitmaps.lod files in Data (zz_MM6GraphicsEnhancer-
// Test.bitmaps.lod: 256 / 512 / 1024 texel versions of MM6's 128 texel ones), its HD sprites hd.sprites.lod (4x the size;
// MM6GraphicsEnhancer-HDSprites.tsv lists the ones it uses). The pictures come from there; sizes in the world (texture
// repeats, sprite sizes) stay those of MM6's own files, so nothing comes out smaller or bigger - only sharper.
static std::vector<MappedLod*> hdBmp;                                 // the last name first (as the game: later wins)
static MappedLod lodSprHD; static std::map<std::string, float> hdSprites;
static bool hdOn = true;
static void LoadDsft();
static void OpenFiles() {
    OpenLod(lodBmpPatch, "00 patch.bitmaps.lod"); OpenLod(lodBmp, "BITMAPS.LOD"); LoadPalettes();
    OpenLod(lodSprPatch, "00 patch.sprites.lod"); OpenLod(lodSpr, "SPRITES.LOD");
    LoadDsft();
    static bool aliases = false;
    if (aliases) return;
    aliases = true;
    {   // the enhancer's 3D object data: "  NAME = {W, H}," lines of their textures tables
        std::string objDir = ExeDirPath() + "MM6_DX9_Assets\\Objects\\";
        WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((objDir + "*3DData.lua").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) { objDir = ExeDirPath() + "Scripts\\Modules\\"; h = FindFirstFileA((objDir + "MM6GE_36_*3DData.lua").c_str(), &fd); }
        if (h != INVALID_HANDLE_VALUE) {
            do {
                FILE* f = fopen((objDir + fd.cFileName).c_str(), "r");
                if (!f) continue;
                char l[512]; bool inTex = false;
                while (fgets(l, sizeof l, f)) {
                    // 5.08: "flow = {bmps = {A = true, B = true}, speed = 90}" / "flow = {bmp = "A", speed = 90}": the streams
                    // whose texture runs down (the fountain's water) - the GPU world scrolls them itself
                    if (const char* fp = strstr(l, "flow = {")) {
                        float sp = 60; if (const char* s2 = strstr(fp, "speed = ")) sp = (float)atof(s2 + 8);
                        const char* q = fp + 8;
                        while (*q) {
                            char nm2[64];
                            if (sscanf(q, " bmp = \"%63[A-Za-z0-9_]\"", nm2) == 1) { geFlow[wl::Lower(nm2)] = sp; }
                            if (sscanf(q, " %63[A-Za-z0-9_] = true", nm2) == 1) geFlow[wl::Lower(nm2)] = sp;
                            const char* nx = strpbrk(q, ",{"); if (!nx) break; q = nx + 1;
                        }
                        continue;
                    }
                    if (strstr(l, "textures = {")) { inTex = true; continue; }
                    if (!inTex) continue;
                    char nm[64]; int w = 0, hh = 0;
                    if (sscanf(l, " %63[A-Za-z0-9_] = {%d, %d}", nm, &w, &hh) == 3 && w > 0 && hh > 0 && w <= 4096 && hh <= 4096) geTexSize[wl::Lower(nm)] = {w, hh};
                    else if (strchr(l, '}') && !strchr(l, '{')) inTex = false;
                }
                fclose(f);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        if (!geTexSize.empty()) Diag("GPU world: %u texture sizes of the enhancer's 3D objects", (unsigned)geTexSize.size());
    }
    {
        FILE* g = fopen((ExeDirPath() + "Data\\MM6GraphicsEnhancer.ini").c_str(), "r");
        if (g) { char l[256]; while (fgets(l, sizeof l, g)) { int x; if (sscanf(l, " TexturesHD = %d", &x) == 1) hdOn = x != 0; } fclose(g); }
        if (Gfx_Ready()) hdOn = Gfx_Get(4) != 0;
        // (8.47: MM6 DX9's own switch decides when set - [Display] HDTextures = 1 / 0; without the Enhancer they are on)
        { int v = (int)GetPrivateProfileIntA("Display", "HDTextures", -1, (ExeDirPath() + "MM6_DX9.ini").c_str()); if (v >= 0) hdOn = v != 0;
          else if (GetFileAttributesA((ExeDirPath() + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) == INVALID_FILE_ATTRIBUTES) hdOn = true; }
    }
    if (hdOn) {
        std::vector<std::string> names;
        std::vector<std::string> seenN;
        for (const char* pat : {"MM6_DX9_Assets\\Textures\\*.bitmaps.lod", "Data\\*.bitmaps.lod", "Data\\*.bitmaps.lod.mm6dx9"}) {   // (7.90: kept from the game as .mm6dx9 while the enhancer is off; 8.47: the assets folder first)
            std::string dirP = pat; dirP = dirP.substr(0, dirP.rfind('\\') + 1);
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((ExeDirPath() + pat).c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    std::string n = wl::Lower(fd.cFileName), base = n.size() > 7 && n.compare(n.size() - 7, 7, ".mm6dx9") == 0 ? n.substr(0, n.size() - 7) : n;
                    if (std::find(seenN.begin(), seenN.end(), base) != seenN.end()) continue;   // (the same archive in both places: once)
                    if (n != "bitmaps.lod" && n != "00 patch.bitmaps.lod" && (n.size() < 12 || n.compare(n.size() - 11, 11, "bitmaps.lod") == 0 || n.compare(n.size() - 7, 7, ".mm6dx9") == 0)) { seenN.push_back(base); names.push_back(dirP[0] == 'M' ? ExeDirPath() + dirP + fd.cFileName : std::string(fd.cFileName)); }
                } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
        }
        auto fileOf = [](const std::string& x) { size_t k = x.rfind('\\'); return wl::Lower(k == std::string::npos ? x : x.substr(k + 1)); };
        std::sort(names.begin(), names.end(), [&](const std::string& a, const std::string& b) { return fileOf(a) > fileOf(b); });
        for (auto& n : names) { MappedLod* L = new MappedLod; OpenLod(*L, n.c_str()); if (L->p) hdBmp.push_back(L); else delete L; }
        FILE* t = fopen(AssetPath("Textures", "HDSprites.tsv", "MM6GraphicsEnhancer-HDSprites.tsv").c_str(), "r");
        if (t) {
            char l[256];
            while (fgets(l, sizeof l, t)) {
                if (l[0] == '#') continue;
                char a[64]; float k = 0.25f;
                int n = sscanf(l, "%63[^\t\r\n]\t%f", a, &k);
                if (n >= 1 && a[0]) hdSprites[wl::Lower(a)] = n == 2 && k > 0 ? k : 0.25f;
            }
            fclose(t);
            if (!hdSprites.empty()) { std::string sp = AssetPath("Textures", "hd.sprites.lod", "hd.sprites.lod"); OpenLod(lodSprHD, sp.find("MM6_DX9_Assets") != std::string::npos ? sp.c_str() : "hd.sprites.lod"); }
        }
        Diag("GPU world: HD textures from %u extra bitmap archive(s), %u HD sprites%s", (unsigned)hdBmp.size(), (unsigned)hdSprites.size(), lodSprHD.p ? "" : " (hd.sprites.lod not found)");
    } else Diag("GPU world: the enhancer's HD textures are off - MM6's own textures");
    {   // 9.03: MM6 DX9's own textures (its 3D objects' planks, canvas, iron, stones ...) - always there, whatever the HD setting
        WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((ExeDirPath() + "MM6_DX9_Data\\Textures\\*.bitmaps.lod").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) { do { MappedLod* L = new MappedLod; OpenLod(*L, (ExeDirPath() + "MM6_DX9_Data\\Textures\\" + fd.cFileName).c_str());
            if (L->p) { hdBmp.push_back(L); Diag("GPU world: MM6 DX9's own textures from MM6_DX9_Data\\Textures\\%s", fd.cFileName); } else delete L; } while (FindNextFileA(h, &fd)); FindClose(h); }
    }
    FILE* f = fopen(AssetPath("Textures", "TextureToggle.tsv", "MM6GraphicsEnhancer-TextureToggle.tsv").c_str(), "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        char a[64], b[64];
        if (sscanf(line, "%63[^\t]\t%63[^\t\r\n]", a, b) == 2) { texAlias[wl::Lower(b)] = wl::Lower(a); texAlias[wl::Lower(a) + "#hd"] = wl::Lower(b); }
    }
    fclose(f);
}
static bool FindBitmap(const std::string& n, const uint8_t*& r, uint32_t& sz) {
    if (LFind(lodBmpPatch, n, r, sz) || LFind(lodBmp, n, r, sz)) return true;
    auto it = texAlias.find(wl::Lower(n));                            // an alias name of the enhancer: the original
    return it != texAlias.end() && (LFind(lodBmpPatch, it->second, r, sz) || LFind(lodBmp, it->second, r, sz));
}
// the HD picture of a bitmap (by its name, or the enhancer's alias of it)
static bool FindBitmapHD(const std::string& n, const uint8_t*& r, uint32_t& sz) {
    std::string a = wl::Lower(n);
    auto it = texAlias.find(a + "#hd");
    auto it2 = texAlias.find(a);
    for (MappedLod* L : hdBmp) {
        if (LFind(*L, a, r, sz)) return true;
        if (it != texAlias.end() && LFind(*L, it->second, r, sz)) return true;
        if (it2 != texAlias.end() && LFind(*L, it2->second, r, sz)) return true;
    }
    return false;
}
// 4.47: MM6's own sprite frame table (dsft.bin in icons.lod): the scale each frame had before the enhancer changed
// anything. The world size of a sprite is MM6's: its picture's size in SPRITES.LOD times that scale. 4.24-4.46 took
// the size of the picture the game holds in memory times the scale in memory - right where the enhancer loads an HD
// picture and lowers the scale to match (trees), 4x too big where it loads an HD picture and leaves the scale (bats).
static MappedLod lodIcons, lodIconsPatch;
static std::vector<float> dsftScale; static std::vector<std::string> dsftSprite; static std::vector<int16_t> dsftPal;
static void LoadDsft() {
    static bool done = false;
    if (done) return;
    done = true;
    OpenLod(lodIconsPatch, "00 patch.icons.lod"); OpenLod(lodIcons, "icons.lod");
    const uint8_t* r; uint32_t sz;
    if (!LFind(lodIconsPatch, "dsft.bin", r, sz) && !LFind(lodIcons, "dsft.bin", r, sz)) { Diag("GPU world: no dsft.bin in icons.lod - sprite sizes from the game's memory"); return; }
    if (sz < 48) return;
    uint32_t ds = wl::Get<uint32_t>(r + 20), un = wl::Get<uint32_t>(r + 40);
    std::vector<uint8_t> d;
    if (48ull + ds > sz) return;
    if (un && un != ds) { d.resize(un); uLongf n = un; if (uncompress(d.data(), &n, r + 48, ds) != Z_OK || n != un) return; }
    else d.assign(r + 48, r + 48 + ds);
    if (d.size() < 8) return;
    uint32_t nf = wl::Get<uint32_t>(d.data());
    if (nf > 100000 || 8ull + (uint64_t)nf * 56 > d.size()) return;
    dsftScale.resize(nf); dsftSprite.resize(nf); dsftPal.resize(nf);
    for (uint32_t i = 0; i < nf; i++) {
        const uint8_t* f = d.data() + 8 + (size_t)i * 56;
        dsftScale[i] = wl::Get<int32_t>(f + 40) / 65536.0f; dsftPal[i] = wl::Get<int16_t>(f + 48);
        dsftSprite[i] = wl::Lower(std::string((const char*)f + 12, strnlen((const char*)f + 12, 12)));
    }
    Diag("GPU world: MM6's sprite frame table read - %u frames (sprite sizes as in MM6)", nf);
}
// 4.49: icons for the menus (character screen: items, class emblems) - read on the menu's thread with handles of
// its own (LFind's buffers belong to the game thread). MM6's own icons.lod and its patch: no enhancer artwork.
static MappedLod uiIcons, uiIconsPatch;
bool GpuWorld_IconPixels(const std::string& name, std::vector<uint32_t>& px, int& w, int& h) {
    OpenLod(uiIconsPatch, "00 patch.icons.lod"); OpenLod(uiIcons, "icons.lod");
    for (MappedLod* L : {&uiIconsPatch, &uiIcons}) {
        if (!L->p) continue;
        auto it = L->dir.find(wl::Lower(name));
        if (it == L->dir.end() || it->second.second > (8u << 20)) continue;
        std::vector<uint8_t> b(it->second.second);
        if (!ReadAt(L->f, it->second.first, b.data(), (uint32_t)b.size())) continue;
        wl::Image im;
        if (!wl::DecodeBitmap(b.data(), (uint32_t)b.size(), im, true)) continue;
        w = im.w; h = im.h; px.swap(im.px);
        return true;
    }
    return false;
}
// a text file of icons.lod (items.txt: where MM6 draws worn items on the paper doll), unpacked
bool GpuWorld_IconFile(const std::string& name, std::string& out) {
    OpenLod(uiIconsPatch, "00 patch.icons.lod"); OpenLod(uiIcons, "icons.lod");
    for (MappedLod* L : {&uiIconsPatch, &uiIcons}) {
        if (!L->p) continue;
        auto it = L->dir.find(wl::Lower(name));
        if (it == L->dir.end() || it->second.second < 48 || it->second.second > (16u << 20)) continue;
        std::vector<uint8_t> b(it->second.second);
        if (!ReadAt(L->f, it->second.first, b.data(), (uint32_t)b.size())) continue;
        uint32_t ds = wl::Get<uint32_t>(b.data() + 20), un = wl::Get<uint32_t>(b.data() + 40);
        if (48ull + ds > b.size()) continue;
        if (un && un != ds) {
            out.resize(un); uLongf n = un;
            if (uncompress((Bytef*)&out[0], &n, b.data() + 48, ds) != Z_OK) continue;
            out.resize(n);
        } else out.assign((const char*)b.data() + 48, ds);
        return true;
    }
    return false;
}
static bool FindSprite(const std::string& n, const uint8_t*& r, uint32_t& sz) {
    return LFind(lodSprPatch, n, r, sz) || LFind(lodSpr, n, r, sz);
}

// ---------------------------------------------------------------- textures on the device
struct Tex { IDirect3DTexture9* t = nullptr; int w = 0, h = 0; int uw = 0, uh = 0; bool ok = false; bool cut = false;
             std::vector<uint8_t> mask; int mw = 0, mh = 0; float mcu = 0, mcv = 0; float footFx = 0;   // (8.63: footFx - where its foot stands across the picture, from its middle, -0.5 .. 0.5)
                      // 4.88 (sprites): where the picture is solid, by cells
             IDirect3DVertexBuffer9* mesh = nullptr; UINT meshTris = 0; bool meshTried = false; std::vector<wl::Vtx> meshCpu;   // (7.55: its copy, for batching)
             std::string name; pt::Shape shape; bool shapeOk = false;                        // 4.92 (sprites): its name, what its picture looks like
             IDirect3DVertexBuffer9 *treeBark = nullptr, *treeLeaf = nullptr; UINT barkTris = 0, leafTris = 0;   // 4.92: a real tree in its place
             struct Tex *barkTex = nullptr, *leafTex = nullptr; bool treeTried = false;
             IDirect3DVertexBuffer9* treeHang = nullptr; UINT hangTris = 0; struct Tex* hangTex = nullptr;   // 4.94: a spruce's hanging curtains
             wl::Image crown;                                                               // 6.69 (tree sprites): leaves cut from the picture's crown
             struct Tex* foam = nullptr; std::vector<uint8_t> cutMask; uint32_t avgCol = 0; };   // 5.18 (shore tiles): solid land, 32 x 32; 5.42: its land's average colour                                                   // 4.92 (shore tiles): the surf along its shore   // 4.88: its solid shape   // cut: see-through parts (alpha test)   // uw / uh: size in MM6 (repeats, sprite size)
// 4.29: everything held on a device is kept per device - the presenting one (our own / RTX Remix's) and the private
// one that draws the enhancer's Full HD world (hdworld below)
struct Ctx {
    IDirect3DDevice9* m_texDev = nullptr;
    std::map<std::string, Tex> m_texCache;                              // "b:name" bitmaps, "s:name" sprites
    std::vector<Tex*> m_bmpById;                                        // BitmapId -> texture (filled as used)
    std::vector<std::string> m_bmpName;                                 // the name it had then (ids change between maps)
    int m_texRefs = 0;                                                  // device references our textures hold
    IDirect3DVertexBuffer9* m_outVB = nullptr; std::vector<std::pair<int, std::pair<UINT, UINT>>> m_outRanges;   // tex, first vertex, count
    wl::Geo m_outGeo; uint32_t m_outSig = 0;
    IDirect3DVertexBuffer9* m_inVB = nullptr; std::vector<std::pair<int, std::pair<UINT, UINT>>> m_inRanges; uint32_t m_inGen = 0;   // 6.66: the dungeon kept on the card
};
static Ctx ctxMain, ctxHD;
static uint32_t bedTint = 0;                                          // 5.42: the map's shore ground colour (the bed's tint)
static Ctx* C = &ctxMain;
#define texDev (C->m_texDev)
#define texCache (C->m_texCache)
#define bmpById (C->m_bmpById)
#define bmpName (C->m_bmpName)
#define texRefs (C->m_texRefs)
#define outVB (C->m_outVB)
#define outRanges (C->m_outRanges)
#define outGeo (C->m_outGeo)
#define outSig (C->m_outSig)
static D3DCOLOR rsClear; static DWORD rsClearAt;
static int skyPassMode = 0;   // 5.95: 0 normal; 1 the world without its sky (cleared to pure magenta); 2 the sky alone
static bool drawLit = false;                                          // RTX Remix's lights (the presenting device only)
static bool regPass = false;                                          // (8.56: drawing the regular picture of RTX mode on our own device)

// Everything is taken out of the lists first and only then released: each Release of a texture releases a device
// reference, which comes back through the device's (hooked) Release - the lists must already be empty then (4.3: a
// second pass over the same textures released them twice and crashed in DDRAW.dll / d3d9.dll when the device went).
static void GrassReleaseVB(); static void SkyCubeRelease(); static void BedReleaseVB();
// 5.11: the game is closing (its window going): RTX Remix's device is being torn down - our objects are only forgotten
// (the process ends anyway); releasing ~600 of them into a device that is going crashed in d3d9.dll on quitting
bool g_gwForget = false;
#define GWREL(x) do { if (!g_gwForget) (x)->Release(); } while (0)
static size_t texBytesMain = 0;                                       // 5.09: what the presenting device's textures hold in the game's memory
// 8.72: every ReleaseAll empties the texture cache: anything that kept a Tex* of it (the wildlife pictures, the sky's
//  fade, the RTX sky dome) held freed memory and drew with released textures - Windows' d3d9.dll crashed later on
//  (MM6_DX9_crash.log: d3d9.dll writing at 0000000F, letting go of the textures). They look at this count now.
static volatile unsigned g_texGen = 1;
namespace wild { static void Forget(bool mainCtx); }
static void ReleaseAll() {
    g_texGen++; wild::Forget(C == &ctxMain);
    if (C == &ctxMain) texBytesMain = 0;
    GrassReleaseVB(); SkyCubeRelease(); BedReleaseVB();
    std::map<std::string, Tex> old; old.swap(texCache);
    IDirect3DVertexBuffer9* vb = outVB; outVB = nullptr;
    IDirect3DVertexBuffer9* ivb = C->m_inVB; C->m_inVB = nullptr; C->m_inRanges.clear(); C->m_inGen = 0;
    bmpById.clear(); bmpName.clear(); texRefs = 0; outRanges.clear(); outSig = 0;
    for (auto& kv : old) { if (kv.second.t) GWREL(kv.second.t); if (kv.second.mesh) GWREL(kv.second.mesh);
                           if (kv.second.treeBark) GWREL(kv.second.treeBark); if (kv.second.treeLeaf) GWREL(kv.second.treeLeaf); if (kv.second.treeHang) GWREL(kv.second.treeHang); }
    if (vb) GWREL(vb);
    if (ivb) GWREL(ivb);
}
// ---- 4.25: the world picture for the enhancer's menus (game menu's "Saved game" picture, talk / house pages): they
// take it from MM6's own 640x480 frame, where the world is no longer drawn when the graphics card draws it (streaks,
// old pieces). A 640x400 copy of the GPU world is kept (twice a second) and pasted into their copy of that frame.
static IDirect3DDevice9* shotDev = nullptr; static IDirect3DSurface9 *shotRT = nullptr, *shotSys = nullptr;
static std::vector<uint16_t> shotPx; static DWORD shotAt = 0, shotEvery = 500; static bool shotOk = false; static int shotFails = 0;
static CRITICAL_SECTION shotCs; static bool shotCsInit = false;
static void ShotLock(bool on) { if (!shotCsInit) { InitializeCriticalSection(&shotCs); shotCsInit = true; } if (on) EnterCriticalSection(&shotCs); else LeaveCriticalSection(&shotCs); }
void GpuWorld_ReleaseShot() {
    IDirect3DSurface9 *a = shotRT, *b = shotSys; shotRT = shotSys = nullptr; shotDev = nullptr;
    if (a) GWREL(a); if (b) GWREL(b);
}
static int ShotRefs(IDirect3DDevice9* d) { return d == shotDev ? (shotRT ? 1 : 0) + (shotSys ? 1 : 0) : 0; }
void GpuWorld_Snapshot(IDirect3DDevice9* d, IDirect3DSurface9* src, int x0, int y0, int x1, int y1) {
    if (!d || !src || x1 - x0 < 16 || y1 - y0 < 16 || shotFails > 5 || g_cfg.dx9Output == 2) return;   // (RTX: ShotPrivate)
    DWORD now = GetTickCount();
    if (shotOk && now - shotAt < shotEvery) return;
    if (d != shotDev) { GpuWorld_ReleaseShot(); shotDev = d; }
    if (!shotRT && FAILED(d->CreateRenderTarget(640, 400, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &shotRT, NULL))) { shotRT = nullptr; shotFails++; return; }
    if (!shotSys && FAILED(d->CreateOffscreenPlainSurface(640, 400, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &shotSys, NULL))) { shotSys = nullptr; shotFails++; return; }
    RECT r = {x0, y0, x1, y1};
    DWORD t0 = GetTickCount();
    if (FAILED(d->StretchRect(src, &r, shotRT, NULL, D3DTEXF_LINEAR)) || FAILED(d->GetRenderTargetData(shotRT, shotSys))) { shotFails++; return; }
    D3DLOCKED_RECT lr;
    if (FAILED(shotSys->LockRect(&lr, NULL, D3DLOCK_READONLY))) { shotFails++; return; }
    ShotLock(true);
    shotPx.resize(640 * 400);
    for (int y = 0; y < 400; y++) {
        const uint32_t* row = (const uint32_t*)((const uint8_t*)lr.pBits + (size_t)y * lr.Pitch);
        for (int x = 0; x < 640; x++) { uint32_t c = row[x]; shotPx[y * 640 + x] = (uint16_t)(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31)); }
    }
    shotOk = true; shotAt = now; shotFails = 0;
    ShotLock(false);
    shotSys->UnlockRect();
    DWORD took = GetTickCount() - t0;
    shotEvery = took > 8 ? 2000 : 500;                               // a slow read back (RTX Remix): less often
}
static DWORD hdLastOk = 0;                                            // last Full HD world drawn on the card
static void ShotPrivate();                                            // RTX mode: the menu picture from the private device
static bool shotPass = false;
static bool g_ownUpscaled = false;                                    // (7.56: the picture just made is ours: no second smoothing)
static bool pickOnlyPass = false;                                     // (7.52: RTX - the HD world for MM6's mouse only: no picture)                                         // (7.44: drawing that small picture - no grass, reeds, clouds, rain in it)
static bool MenuWorldRtx();
bool Hud_Active();
void GpuWorld_PasteShot(int32_t buf, int32_t w, int32_t h, int32_t pitch) {
    if (!buf || w < 640 || h < 400 || !GpuWorld_Enabled()) return;
    if (pitch <= 0) pitch = w * 2;
    // 4.90: with MM6 DX9's own HUD the menus' picture of the game (the game menu, the pause screen ...) is the world
    // alone, over the whole 640x480 - MM6's original HUD (the bottom bar under row 400 too) showed behind them, darkened
    const int rows = Hud_Active() ? std::min(480, h) : 400;
    // the enhancer's HD world drawn on the card: its own 640 copy of it is right already
    // 4.61: RTX with the world behind menus - the 640 picture's world part becomes the key colour (see-through)
    if (MenuWorldRtx()) {
        if (!Readable((const void*)(uintptr_t)(uint32_t)buf, (size_t)pitch * rows)) return;
        for (int y = 0; y < rows; y++) { uint16_t* r = (uint16_t*)((uint8_t*)(uintptr_t)(uint32_t)buf + (size_t)y * pitch); for (int x = 0; x < 640; x++) r[x] = 0xF81F; }
        return;
    }
    if (hdLastOk && GetTickCount() - hdLastOk < 1000) return;
    // RTX mode: what RTX Remix's back buffer holds is not its picture (4.32: a flat blue "Saved game" picture) - drawn
    // on the private device instead (twice a second)
    if (g_cfg.dx9Output == 2) ShotPrivate();
    ShotLock(true);
    if (shotOk && GetTickCount() - shotAt < 5000 && shotPx.size() == 640 * 400)
        for (int y = 0; y < rows; y++) memcpy((uint8_t*)(uintptr_t)(uint32_t)buf + (size_t)y * pitch, &shotPx[(rows == 400 ? y : y * 400 / rows) * 640], 640 * 2);
    ShotLock(false);
}
int BedVBRefs(IDirect3DDevice9* d);
static bool OwCompile(const char* src, const char* prof, std::vector<char>& out);
namespace fx { static void ShadowRelease(IDirect3DDevice9* d); static int ShadowRefs(IDirect3DDevice9* d); }
static IDirect3DSurface9* ownDS = nullptr; static IDirect3DDevice9* ownDSDev = nullptr; static UINT ownDSW = 0, ownDSH = 0;   // (8.75: the world's own depth buffer)
int AutoVBRefs(IDirect3DDevice9* d); void AutoVBReleaseFor(IDirect3DDevice9* d);   // (9.37)
int GpuWorld_HeldRefs(IDirect3DDevice9* d) { return AutoVBRefs(d) + (ownDS && ownDSDev == d ? 1 : 0) + (d == ctxMain.m_texDev ? ctxMain.m_texRefs + (ctxMain.m_outVB ? 1 : 0) + (ctxMain.m_inVB ? 1 : 0) : 0) + ShotRefs(d) + (d ? BedVBRefs(d) : 0) + fx::ShadowRefs(d); }
static void SkyCubeReleaseFor(IDirect3DDevice9* d);
void GpuWorld_ReleaseFor(IDirect3DDevice9* d) {
    AutoVBReleaseFor(d);
    if (ownDS && ownDSDev == d) { IDirect3DSurface9* x = ownDS; ownDS = nullptr; ownDSDev = nullptr; if (!g_gwForget) { d->SetDepthStencilSurface(NULL); x->Release(); } }
    SkyCubeReleaseFor(d); fx::ShadowRelease(d);
    if (d == shotDev) GpuWorld_ReleaseShot();
    if (d == ctxMain.m_texDev) { Ctx* o = C; C = &ctxMain; texDev = nullptr; ReleaseAll(); C = o; }
}

// HD pictures are made at most 1024 texels (sprites 512) on a side: the game is a 32-bit program and the enhancer
// keeps its own HD copies too - 4.24's full-size copies could run it out of memory
static void Shrink(wl::Image& im, int cap) {
    while (im.w > cap || im.h > cap) {
        int w2 = std::max(1, im.w / 2), h2 = std::max(1, im.h / 2);
        std::vector<uint32_t> o((size_t)w2 * h2);
        for (int y = 0; y < h2; y++)
            for (int x = 0; x < w2; x++) {
                uint32_t a = 0, r = 0, g = 0, b = 0;
                for (int k = 0; k < 4; k++) {
                    int sx = std::min(im.w - 1, x * 2 + (k & 1)), sy = std::min(im.h - 1, y * 2 + (k >> 1));
                    uint32_t c = im.px[(size_t)sy * im.w + sx], ca = c >> 24;
                    a += ca; r += ((c >> 16) & 255) * ca; g += ((c >> 8) & 255) * ca; b += (c & 255) * ca;
                }
                o[(size_t)y * w2 + x] = a ? ((a / 4) << 24 | (r / a) << 16 | (g / a) << 8 | (b / a)) : 0;
            }
        im.px.swap(o); im.w = w2; im.h = h2;
    }
}
// 4.37: MM6's shore tiles (wtrdr*, the enhancer's ge0054-ge0065) are drawn over the water with their cyan (0,252,252)
// parts left out - the water shows there. Drawn as they are, the GPU world had bright cyan bands along every shore.
// Cyan becomes see-through (alpha test); the water itself is laid under those tiles (BuildOutdoor).
static inline bool IsKeyCyan(uint32_t c) { int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255; return r <= 0x40 && g >= 0xB0 && b >= 0xB0 && abs(g - b) <= 0x20; }
// 4.92: the surf along a shore tile's shore: white foam over its water part, its alpha falling with the distance from
// the land - drawn with a moving alpha test, the foam runs up to the shore and draws back (DrawShoreFoam)
static wl::Image FoamImage(const wl::Image& src) {
    wl::Image f; f.w = src.w; f.h = src.h; f.px.assign(src.px.size(), 0);
    const int W = src.w, H = src.h; const int BIG = 1 << 20;
    std::vector<int> d((size_t)W * H);
    for (int i = 0; i < W * H; i++) d[i] = IsKeyCyan(src.px[i]) ? BIG : 0;
    auto D = [&](int x, int y) { return (x < 0 || y < 0 || x >= W || y >= H) ? BIG : d[(size_t)y * W + x]; };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int& v = d[(size_t)y * W + x]; if (!v) continue; v = std::min({v, D(x - 1, y) + 3, D(x, y - 1) + 3, D(x - 1, y - 1) + 4, D(x + 1, y - 1) + 4}); }
    for (int y = H - 1; y >= 0; y--) for (int x = W - 1; x >= 0; x--) { int& v = d[(size_t)y * W + x]; if (!v) continue; v = std::min({v, D(x + 1, y) + 3, D(x, y + 1) + 3, D(x + 1, y + 1) + 4, D(x - 1, y + 1) + 4}); }
    float span = W * 0.07f * 3;                                                // (chamfer units: 3 a pixel; 4.97: a thin line along the shore)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int v = d[(size_t)y * W + x]; if (!v || v >= BIG) continue;
        float t = v / span; if (t >= 1) continue;
        float n = (pt::Hs((uint32_t)(x / 3) * 73856093u ^ (uint32_t)(y / 3) * 19349663u ^ 7u) & 255) / 255.0f * 0.6f + (pt::Hs((uint32_t)x * 83492791u ^ (uint32_t)y * 2654435761u) & 255) / 255.0f * 0.4f;   // ragged, bubbly
        float a = (1 - t) * (0.72f + 0.38f * n);
        if (a < 0.16f) continue;
        float k = 0.86f + 0.14f * n;
        f.px[(size_t)y * W + x] = (uint32_t)std::min(255, (int)(a * 230)) << 24 | (uint32_t)(228 * k) << 16 | (uint32_t)(238 * k) << 8 | (uint32_t)(240 * k);
    }
    for (auto& c : f.px) if (!(c >> 24)) c = 0x00E4EEF0;                         // (white under the see-through too: no dark fringe)
    return f;
}
// 5.14: a shore tile's cut-out edge smoothed: the picture enlarged (to 512) and its see-through mask blurred and made
// sharp again - the shore line curves instead of following the old texels in steps; the land's colours carried out
// under the edge (no blue fringe)
static void SmoothCut(wl::Image& im) {
    if (im.w <= 0 || im.h <= 0) return;
    int s = 1; while (im.w * s < 512 && im.h * s < 512 && s < 8) s *= 2;
    int W = im.w * s, H = im.h * s;
    // the land's colours carried into the see-through texels (a few rounds of neighbours' average)
    std::vector<uint32_t> src = im.px;
    // (5.37: in two sweeps - the nearest land texel's colour carried into every see-through texel; 5.28's rounds of
    //  neighbours' averages were slow on the HD pictures)
    {
        std::vector<int> dist(src.size(), 1 << 28);
        for (size_t k = 0; k < src.size(); k++) if (src[k] >> 24) dist[k] = 0;
        auto relax = [&](int x, int y, int nx2, int ny2, int w8) {
            if (nx2 < 0 || ny2 < 0 || nx2 >= im.w || ny2 >= im.h) return;
            size_t a = (size_t)y * im.w + x, b = (size_t)ny2 * im.w + nx2;
            if (dist[b] + w8 < dist[a]) { dist[a] = dist[b] + w8; src[a] = (src[b] & 0x00FFFFFFu) | (src[a] & 0xFF000000u); }
        };
        for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) { relax(x, y, x - 1, y, 3); relax(x, y, x, y - 1, 3); relax(x, y, x - 1, y - 1, 4); relax(x, y, x + 1, y - 1, 4); }
        for (int y = im.h - 1; y >= 0; y--) for (int x = im.w - 1; x >= 0; x--) { relax(x, y, x + 1, y, 3); relax(x, y, x, y + 1, 3); relax(x, y, x + 1, y + 1, 4); relax(x, y, x - 1, y + 1, 4); }
    }
    std::vector<uint8_t> solid(im.px.size()); for (size_t i = 0; i < im.px.size(); i++) solid[i] = (im.px[i] >> 24) ? 255 : 0;
    // enlarged (bilinear), the mask too
    std::vector<uint32_t> out((size_t)W * H); std::vector<float> m((size_t)W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float fx = (x + 0.5f) / s - 0.5f, fy = (y + 0.5f) / s - 0.5f; int x0 = (int)floorf(fx), y0 = (int)floorf(fy); float ax = fx - x0, ay = fy - y0;
        auto at = [&](int X, int Y) { X = std::max(0, std::min(im.w - 1, X)); Y = std::max(0, std::min(im.h - 1, Y)); return (size_t)Y * im.w + X; };
        size_t i00 = at(x0, y0), i10 = at(x0 + 1, y0), i01 = at(x0, y0 + 1), i11 = at(x0 + 1, y0 + 1);
        float w00 = (1 - ax) * (1 - ay), w10 = ax * (1 - ay), w01 = (1 - ax) * ay, w11 = ax * ay;
        float ch[3];
        for (int c = 0; c < 3; c++) { int sh = 16 - 8 * c; ch[c] = ((src[i00] >> sh) & 255) * w00 + ((src[i10] >> sh) & 255) * w10 + ((src[i01] >> sh) & 255) * w01 + ((src[i11] >> sh) & 255) * w11; }
        out[(size_t)y * W + x] = (uint32_t)ch[0] << 16 | (uint32_t)ch[1] << 8 | (uint32_t)ch[2];
        m[(size_t)y * W + x] = solid[i00] * w00 + solid[i10] * w10 + solid[i01] * w01 + solid[i11] * w11;
    }
    // blurred (two box passes each way, radius about a texel of the old picture) and made sharp at the middle
    int r = std::max(2, W / 40);                                          // (5.26: by the picture's size - HD shore pictures (s 1) were hardly smoothed: ridged edges)
    std::vector<float> t2((size_t)W * H);
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < H; y++) { float acc = 0; for (int x = -r; x <= r; x++) acc += m[(size_t)y * W + std::max(0, std::min(W - 1, x))];
            for (int x = 0; x < W; x++) { t2[(size_t)y * W + x] = acc / (2 * r + 1); acc += m[(size_t)y * W + std::min(W - 1, x + r + 1)] - m[(size_t)y * W + std::max(0, x - r)]; } }
        for (int x = 0; x < W; x++) { float acc = 0; for (int y = -r; y <= r; y++) acc += t2[(size_t)std::max(0, std::min(H - 1, y)) * W + x];
            for (int y = 0; y < H; y++) { m[(size_t)y * W + x] = acc / (2 * r + 1); acc += t2[(size_t)std::min(H - 1, y + r + 1) * W + x] - t2[(size_t)std::max(0, y - r) * W + x]; } }
    }
    for (size_t i = 0; i < out.size(); i++) { int a = (int)((m[i] - 112.0f) * 8.0f); a = std::max(0, std::min(255, a)); out[i] |= (uint32_t)a << 24; }
    im.w = W; im.h = H; im.px.swap(out);
}
// 5.14: a texture compressed (DXT1 when no texel is see-through, else DXT5) with all its levels, kept on disk by its
// pixels (MM6DX9Cache\<hash>.dxc): made once, read back on later loads. In the game's memory: the managed copy, 4 - 8x
// smaller than 32-bit colour.
extern "C" const char g_marker[];
static std::string DxcDir() {
    static std::string d;
    if (d.empty()) {
        d = ExeDirPath() + "MM6DX9Cache\\"; CreateDirectoryA(d.c_str(), NULL);
        // 5.39: a new MM6 DX9 version started with an empty cache. 7.53: no longer - every file is named by the hash of
        //  the very pixels it was made from (and the compressor's own version), so a picture that changed simply gets a
        //  new file and an old file can never be used for it: the cache now stays from version to version (the first
        //  load after an update was as slow as the very first - every texture compressed again). It is emptied only
        //  when its own format changes (kCacheFormat), and kept under 2 GB (the oldest files go first).
        static const char* kCacheFormat = "MM6DX9 texture cache format 3";
        std::string vf = d + "version.txt", had;
        HANDLE f = CreateFileA(vf.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) { char b[128] = {}; DWORD rd = 0; ReadFile(f, b, sizeof b - 1, &rd, NULL); CloseHandle(f); had.assign(b, rd); }
        (void)g_marker;
        if (had == kCacheFormat) {
            struct FI { FILETIME t; uint64_t sz; std::string n; }; std::vector<FI> fs; uint64_t tot = 0;
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((d + "*").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && _stricmp(fd.cFileName, "version.txt")) { uint64_t sz = (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow; fs.push_back({fd.ftLastWriteTime, sz, fd.cFileName}); tot += sz; } } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
            const uint64_t CAP = 2048ull << 20, KEEP = 1536ull << 20;
            if (tot > CAP) {
                std::sort(fs.begin(), fs.end(), [](const FI& a, const FI& b) { return CompareFileTime(&a.t, &b.t) < 0; });
                int n = 0; for (const FI& x : fs) { if (tot <= KEEP) break; if (DeleteFileA((d + x.n).c_str())) { tot -= x.sz; n++; } }
                Diag("GPU world: texture cache past 2 GB - %d of its oldest files removed", n);
            }
            Diag("GPU world: texture cache kept from the last start (%u files, %u MB) - textures made before load from it", (unsigned)fs.size(), (unsigned)(tot >> 20));
        } else {
            int n = 0; WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((d + "*").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && DeleteFileA((d + fd.cFileName).c_str())) n++; } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
            f = CreateFileA(vf.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            if (f != INVALID_HANDLE_VALUE) { DWORD wr = 0; WriteFile(f, kCacheFormat, (DWORD)strlen(kCacheFormat), &wr, NULL); CloseHandle(f); }
            Diag("GPU world: texture cache made new (%d old files removed - %s)", n, had.empty() ? "none before" : "its format changed");
        }
    }
    return d;
}
// 6.93: a pool of worker threads, one per processor core but one (at most 15), made once and kept: the picture work
//  (texture compression, the sky, the sea...) is spread over all the cores without making new threads each time.
//  One job at a time; a second caller meanwhile (another thread) does its rows itself.
// 7.41: the performance log (MM6_DX9_perf.log, every 10 s while the 3D world is drawn): where the time goes - the
//  processor's work in each part of the world's drawing (lap timers on the drawing thread), the graphics card's own time
//  (Direct3D 9 timestamps, when the device has them - RTX Remix path-traces on its own and does not), what is sent from
//  memory to the card each frame (vertices drawn from memory, textures uploaded) and what is drawn from the card, draw
//  calls and triangles, the process's processor use (all threads and the drawing thread), its memory (working set,
//  private, page faults), disk reads / writes and the card's free memory - and, from them, what is the limit (the
//  processor, the card, RTX Remix) and suggestions that keep the look. [Display] PerfLog = 1 (0 = off).
static size_t g_autoHits = 0, g_autoMiss = 0;   // (9.37: lists kept on the card by themselves / still sent from memory)
namespace perf {
enum { S_COLLECT, S_SETUP, S_TERRAIN, S_WATER, S_WAVES, S_SPRITES, S_GRASS, S_REEDS, S_SKY, S_REST, S_HDWORLD, S_PICK, S_N };
static const char* NAMES[S_N] = {"sprites gathered", "map / camera setup", "terrain & buildings", "water (all)", "  of it: moving waves", "sprites, trees, 3D objects", "grass", "reeds", "sky, clouds, weather", "the rest", "Full HD world (private device)", "menu picture (small copy of the world)"};
static double secMs[S_N]; static LARGE_INTEGER qf, lap; static bool on = false; static int frames = 0;
static double upBytes = 0, upCalls = 0, dpCalls = 0, prims = 0, texBytes = 0, texCount = 0, frameMsSum = 0, frameMsWorst = 0, drawMsSum = 0;
static LARGE_INTEGER lastFrame; static DWORD t0 = 0;
static int enabledV = -1;
static bool Enabled() { if (enabledV < 0) enabledV = GetPrivateProfileIntA("Display", "PerfLog", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return enabledV != 0; }
static inline double Now() { LARGE_INTEGER n; QueryPerformanceCounter(&n); if (!qf.QuadPart) QueryPerformanceFrequency(&qf); return n.QuadPart * 1000.0 / qf.QuadPart; }
static double lapAt = 0;
static inline void Lap(int s) { if (!on || C != &ctxMain) return; double n = Now(); secMs[s] += n - lapAt; lapAt = n; }
static inline void Begin() { on = Enabled(); if (on) lapAt = Now(); }
static inline UINT Verts(D3DPRIMITIVETYPE t, UINT n) { return t == D3DPT_TRIANGLELIST ? n * 3 : t == D3DPT_LINELIST ? n * 2 : t == D3DPT_POINTLIST ? n : n + 2; }
static inline void Up(D3DPRIMITIVETYPE t, UINT n, UINT stride) { upCalls++; prims += n; upBytes += (double)Verts(t, n) * stride; }
static inline void Dp(UINT n) { dpCalls++; prims += n; }
}
int PerfLog_Get() { return perf::Enabled() ? 1 : 0; }
void PerfLog_Toggle() { perf::enabledV = perf::Enabled() ? 0 : 1; WritePrivateProfileStringA("Display", "PerfLog", perf::enabledV ? "1" : "0", (ExeDirPath() + "MM6_DX9.ini").c_str()); perf::t0 = 0; }
// 9.78: which drawing sends the vertices from memory - bytes per source line of this file, the biggest in the log
double g_upByLine[12000];
static inline HRESULT PerfUP_(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT n, const void* p, UINT stride, int line) {
    perf::Up(t, n, stride); if (line > 0 && line < 12000 && C == &ctxMain) g_upByLine[line] += (double)perf::Verts(t, n) * stride;
    return d->DrawPrimitiveUP(t, n, p, stride); }
#define PerfUP(d, t, n, p, s) PerfUP_(d, t, n, p, s, __LINE__)
static inline HRESULT PerfDP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT start, UINT n) { perf::Dp(n); return d->DrawPrimitive(t, start, n); }
namespace perf {
// the card's own time (Direct3D 9 timestamps, read a few frames later - never waited for)
struct GQ { IDirect3DQuery9 *dis = nullptr, *a = nullptr, *b = nullptr, *fr = nullptr; bool issued = false; };
static GQ gq[4]; static int gqi = 0; static IDirect3DDevice9* gqDev = nullptr; static bool gqNone = false; static double gpuMsSum = 0; static int gpuN = 0;
static void GpuBegin(IDirect3DDevice9* d) {
    if (!on) return;
    if (gqDev != d) { for (auto& q : gq) { if (q.dis) q.dis->Release(); if (q.a) q.a->Release(); if (q.b) q.b->Release(); if (q.fr) q.fr->Release(); q = GQ(); } gqDev = d; gqNone = false;
        for (auto& q : gq) if (FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &q.dis)) || FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &q.a)) || FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &q.b)) || FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &q.fr))) { gqNone = true; break; } }
    if (gqNone) return;
    GQ& q = gq[gqi];
    if (q.issued) {                                                      // (this slot's last answer, if it is there)
        UINT64 a = 0, b = 0, f = 0; BOOL dj = TRUE;
        if (q.dis->GetData(&dj, sizeof dj, 0) == S_OK && q.a->GetData(&a, sizeof a, 0) == S_OK && q.b->GetData(&b, sizeof b, 0) == S_OK && q.fr->GetData(&f, sizeof f, 0) == S_OK && !dj && f && b > a) { gpuMsSum += (b - a) * 1000.0 / f; gpuN++; }
        q.issued = false;
    }
    q.dis->Issue(D3DISSUE_BEGIN); q.a->Issue(D3DISSUE_END);
}
static void GpuEnd() {
    if (!on || gqNone || !gqDev) return;
    GQ& q = gq[gqi]; q.b->Issue(D3DISSUE_END); q.fr->Issue(D3DISSUE_END); q.dis->Issue(D3DISSUE_END); q.issued = true; gqi = (gqi + 1) % 4;
}
static FILETIME lastKern, lastUser, lastTK, lastTU; static ULONGLONG lastWall = 0; static DWORD lastFaults = 0; static IO_COUNTERS lastIo = {}; static bool first = true, fileStarted = false;
static ULONGLONG Ft(const FILETIME& f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static void FrameEnd(IDirect3DDevice9* d, double drawMs) {
    if (!on) return;
    frames++; drawMsSum += drawMs;
    LARGE_INTEGER n; QueryPerformanceCounter(&n);
    if (lastFrame.QuadPart) { double fm = (n.QuadPart - lastFrame.QuadPart) * 1000.0 / qf.QuadPart; frameMsSum += fm; frameMsWorst = std::max(frameMsWorst, fm); }
    lastFrame = n;
    DWORD now = GetTickCount();
    if (!t0) { t0 = now; FILETIME c, e; GetProcessTimes(GetCurrentProcess(), &c, &e, &lastKern, &lastUser); GetThreadTimes(GetCurrentThread(), &c, &e, &lastTK, &lastTU);
               FILETIME w; GetSystemTimeAsFileTime(&w); lastWall = Ft(w); GetProcessIoCounters(GetCurrentProcess(), &lastIo); return; }
    if (now - t0 < 10000 || frames < 2) return;
    double secs = (now - t0) / 1000.0, F = frames;
    FILETIME c, e, k, u, tk, tu, w; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u); GetThreadTimes(GetCurrentThread(), &c, &e, &tk, &tu); GetSystemTimeAsFileTime(&w);
    double wall = (Ft(w) - lastWall) / 1e7, procCpu = ((Ft(k) - Ft(lastKern)) + (Ft(u) - Ft(lastUser))) / 1e7, thrCpu = ((Ft(tk) - Ft(lastTK)) + (Ft(tu) - Ft(lastTU))) / 1e7;
    SYSTEM_INFO si; GetSystemInfo(&si); int cores = (int)si.dwNumberOfProcessors;
    PROCESS_MEMORY_COUNTERS_EX pm = {}; pm.cb = sizeof pm;
    typedef BOOL(WINAPI * Gpm)(HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD); static Gpm gpm = (Gpm)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
    bool memOk = gpm && gpm(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm);
    IO_COUNTERS io = {}; GetProcessIoCounters(GetCurrentProcess(), &io);
    double frameMs = frameMsSum / std::max(1.0, F - 1), drawCpu = drawMsSum / F, gpuMs = gpuN ? gpuMsSum / gpuN : -1;
    double upMB = upBytes / F / 1048576.0;
    std::string o; char b[512];
    auto L = [&](const char* fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); o += b; o += "\r\n"; };
    SYSTEMTIME st; GetLocalTime(&st);
    L("=== %02d:%02d:%02d - the last %.1f s ===", st.wHour, st.wMinute, st.wSecond, secs);
    L("frames: %d (%.1f a second) - frame time %.1f ms on average, worst %.1f ms", frames, F / secs, frameMs, frameMsWorst);
    L("processor, the 3D world's drawing (this thread): %.2f ms a frame = %.0f%% of the frame", drawCpu, frameMs > 0 ? 100.0 * drawCpu / frameMs : 0);
    int order[S_N]; for (int i = 0; i < S_N; i++) order[i] = i;
    std::sort(order, order + S_N, [&](int x, int y) { return secMs[x] > secMs[y]; });
    for (int i = 0; i < S_N; i++) { int sx = order[i]; if (secMs[sx] / F < 0.005) continue; L("   %-32s %6.2f ms a frame (%4.1f%%)", NAMES[sx], secMs[sx] / F, drawCpu > 0 ? 100.0 * secMs[sx] / F / drawCpu : 0); }
    if (gpuMs >= 0) L("graphics card (Direct3D 9 timestamps, the 3D world): %.2f ms a frame", gpuMs);
    else L("graphics card: %s", gqNone ? "no timestamps from this device (RTX Remix path-traces on its own - its time is the rest of the frame)" : "no answer yet");
    double other = frameMs - drawCpu;
    const char* limit = gpuMs >= 0 ? (gpuMs > drawCpu * 1.2 ? "the graphics card" : "the processor (the drawing thread)") :
                        (g_cfg.dx9Output == 2 ? (other > drawCpu ? "RTX Remix / the graphics card (the frame is mostly outside our drawing)" : "the processor (our drawing)") : (other > drawCpu ? "outside the world's drawing (the game, the enhancer, presenting)" : "the processor (our drawing)"));
    L("the limit: %s", limit);
    L("memory -> card each frame: %.2f MB of vertices drawn from memory in %.0f draws; %.0f draws from the card (kept vertex buffers); %.0f draw calls, %.2f M triangles a frame",
      upMB, upCalls / F, dpCalls / F, (upCalls + dpCalls) / F, prims / F / 1e6);
    L("kept on the card by themselves (AutoKeep): %.0f draws a frame; still sent from memory because they changed: %.0f a frame", g_autoHits / F, g_autoMiss / F);
    {   // 9.78: the biggest senders from memory (gpuworld.cpp line - MM6 DX9's own reference)
        std::vector<std::pair<double, int>> v;
        for (int i = 0; i < 12000; i++) if (g_upByLine[i] > 0) { v.push_back({g_upByLine[i], i}); }
        std::sort(v.rbegin(), v.rend()); std::string o;
        for (size_t i = 0; i < v.size() && i < 8; i++) { char b[64]; snprintf(b, sizeof b, "%sline %d %.2f MB", i ? ", " : "", v[i].second, v[i].first / F / 1048576.0); o += b; }
        if (!o.empty()) L("sent from memory a frame, by source: %s", o.c_str());
        for (double& x : g_upByLine) x = 0;
    }
    g_autoHits = g_autoMiss = 0;
    L("textures uploaded: %.0f (%.1f MB) in these %.0f s", texCount, texBytes / 1048576.0, secs);
    L("processor use: the whole game %.0f%% of the machine (%.1f of %d threads busy), the drawing thread %.0f%% busy", wall > 0 ? 100.0 * procCpu / wall / cores : 0, wall > 0 ? procCpu / wall : 0, cores, wall > 0 ? 100.0 * thrCpu / wall : 0);
    if (memOk) L("memory: working set %lu MB, private %lu MB, page faults %.0f a second", (unsigned long)(pm.WorkingSetSize >> 20), (unsigned long)(pm.PrivateUsage >> 20), (pm.PageFaultCount - lastFaults) / secs);
    L("disk / IO: read %.2f MB/s (%.0f reads/s), written %.2f MB/s (%.0f writes/s)", (io.ReadTransferCount - lastIo.ReadTransferCount) / secs / 1048576.0, (io.ReadOperationCount - lastIo.ReadOperationCount) / secs,
      (io.WriteTransferCount - lastIo.WriteTransferCount) / secs / 1048576.0, (io.WriteOperationCount - lastIo.WriteOperationCount) / secs);
    if (d) L("graphics card memory free (as Direct3D 9 reports it): %u MB", (unsigned)(d->GetAvailableTextureMem() >> 20));
    // suggestions that keep the look
    L("could be faster without changing the look:");
    int ns = 0;
    auto S2 = [&](const char* fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); o += "  - "; o += b; o += "\r\n"; ns++; };
    double share = [&](int x) { return drawCpu > 0 ? secMs[x] / F / drawCpu : 0; }(S_GRASS);
    if (share > 0.25) S2("grass is %.0f%% of the drawing: its swaying could move on the card (a vertex shader / kept buffer with the sway as a transform) instead of being rebuilt", share * 100);
    if (drawCpu > 0 && secMs[S_WAVES] / F / drawCpu > 0.2) S2("the moving waves are %.0f%%: the wave mesh could be kept on the card and moved by a vertex shader (Direct3D 9) - RTX Remix needs the moved points, so there only a coarser update rate helps", 100.0 * secMs[S_WAVES] / F / drawCpu);
    if (upMB > 1.0) S2("%.1f MB of vertices are sent from memory every frame: what does not move between updates could stay in kept vertex buffers on the card", upMB);
    if ((upCalls + dpCalls) / F > 1500) S2("%.0f draw calls a frame: objects with the same texture could be merged into fewer calls", (upCalls + dpCalls) / F);
    if (texBytes / secs > 8 * 1048576.0) S2("textures uploaded at %.0f MB/s: they could be made ahead (worker threads) or kept between maps", texBytes / secs / 1048576.0);
    if (memOk && (pm.PageFaultCount - lastFaults) / secs > 5000) S2("%.0f page faults a second: memory is being touched widely - fewer temporary buffers made and freed per frame", (pm.PageFaultCount - lastFaults) / secs);
    if (wall > 0 && thrCpu / wall > 0.9 && procCpu / wall < cores * 0.3) S2("the drawing thread is %.0f%% busy while the machine is mostly idle: more of the per-frame building could go to the worker threads", 100.0 * thrCpu / wall);
    if (g_cfg.dx9Output == 2 && other > drawCpu * 2) S2("most of the frame (%.1f of %.1f ms) is RTX Remix: its own settings decide that (ALT+X - DLSS / ray reconstruction, the denoiser); fewer, larger triangles near you (grass, waves) also make its rebuilds cheaper", other, frameMs);
    if (g_cfg.dx9Output == 2) {                                         // (7.42: RTX Remix's own saved choices, read from its user.conf)
        static int ups = -2;
        if (ups == -2) { ups = -1; if (FILE* f = fopen((ExeDirPath() + "user.conf").c_str(), "r")) { char ln[256]; while (fgets(ln, sizeof ln, f)) { int v; if (sscanf(ln, " rtx.upscalerType = %d", &v) == 1) ups = v; } fclose(f); } }
        if (ups == 0 && other > drawCpu) S2("RTX Remix draws every pixel itself (upscaler: none, rtx.upscalerType = 0): DLSS (ALT+X, Upscaler: DLSS, Quality) path-traces fewer pixels and rebuilds the picture almost the same - usually the largest single speed-up");
    }
    if (!ns) L("  - nothing stands out");
    o += "\r\n";
    std::string fn = ExeDirPath() + "MM6_DX9_perf.log";
    if (FILE* f = fopen(fn.c_str(), fileStarted ? "ab" : "wb")) {
        if (!fileStarted) { const char* hd = "MM6 DX9 performance log - every 10 s while the 3D world is drawn ([Display] PerfLog = 0 to switch off)\r\n\r\n"; fwrite(hd, 1, strlen(hd), f); }
        fwrite(o.data(), 1, o.size(), f); fclose(f); fileStarted = true;
    }
    // next period
    for (double& v : secMs) v = 0;
    frames = 0; upBytes = upCalls = dpCalls = prims = texBytes = texCount = frameMsSum = frameMsWorst = drawMsSum = 0; gpuMsSum = 0; gpuN = 0;
    t0 = now; lastKern = k; lastUser = u; lastTK = tk; lastTU = tu; lastWall = Ft(w); lastIo = io; if (memOk) lastFaults = pm.PageFaultCount;
}
}
namespace wpool {
static CRITICAL_SECTION cs; static bool init = false; static HANDLE sem = 0, done = 0; static int nw = 0;
static std::function<void(int)>* job = nullptr; static volatile LONG next = 0, rows = 0, active = 0;
static DWORD WINAPI Worker(LPVOID) {
    for (;;) {
        WaitForSingleObject(sem, INFINITE);
        for (;;) { LONG y = InterlockedIncrement(&next) - 1; if (y >= rows) break; (*job)((int)y); }
        if (InterlockedDecrement(&active) == 0) SetEvent(done);
    }
}
static void Start() {
    if (init) return; init = true;
    InitializeCriticalSection(&cs);
    SYSTEM_INFO si; GetSystemInfo(&si);
    int n = std::max(0, std::min(15, (int)si.dwNumberOfProcessors - 1));
    sem = CreateSemaphoreA(NULL, 0, 64, NULL); done = CreateEventA(NULL, FALSE, FALSE, NULL);
    for (int i = 0; i < n && sem && done; i++) { HANDLE h = CreateThread(NULL, 64 * 1024, Worker, NULL, 0, NULL); if (h) { SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(h); nw++; } }
    Diag("Worker threads: %d (of %lu processor cores) for textures, sky and water pictures", nw, (unsigned long)si.dwNumberOfProcessors);
}
static void Rows(int H, std::function<void(int)> fn) {
    Start();
    if (nw == 0 || H < 2 || !TryEnterCriticalSection(&cs)) { for (int y = 0; y < H; y++) fn(y); return; }
    job = &fn; next = 0; rows = H; active = nw; ResetEvent(done);
    ReleaseSemaphore(sem, nw, NULL);
    for (;;) { LONG y = InterlockedIncrement(&next) - 1; if (y >= rows) break; fn((int)y); }
    WaitForSingleObject(done, INFINITE);
    job = nullptr;
    LeaveCriticalSection(&cs);
}
}  // namespace wpool
// 6.95: the newer processor's instructions (AVX2 / FMA: 256-bit vectors) where the processor has them - the hot loops
//  are built twice, for it and for any SSE2 processor, and the right one is picked when the game starts
static bool CpuAvx2() {
    static int v = -1;
    if (v < 0) {
        __builtin_cpu_init();
        v = (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && GetPrivateProfileIntA("General", "UseAVX2", 1, (ExeDirPath() + "MM6_DX9.ini").c_str())) ? 1 : 0;
        Diag("Processor: AVX2 / FMA %s (texture compression and picture work built for it as well)", v ? "used" : "not used (not there, or [General] UseAVX2=0)");
    }
    return v == 1;
}
static inline __attribute__((always_inline)) void CompressRowBody(const uint32_t* px, int w, int h, int by, int bw, bool dxt5, uint8_t* o) {
    for (int bx = 0; bx < bw; bx++) {
        uint32_t blk[16];
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) blk[y * 4 + x] = px[(size_t)std::min(h - 1, by * 4 + y) * w + std::min(w - 1, bx * 4 + x)];
        if (dxt5) { dxtc::AlphaBlock(blk, o); dxtc::ColourBlock(blk, o + 8); o += 16; }
        else { dxtc::ColourBlock(blk, o); o += 8; }
    }
}
__attribute__((target("avx2,fma"), optimize("O3"), force_align_arg_pointer)) static void CompressRowAvx2(const uint32_t* px, int w, int h, int by, int bw, bool dxt5, uint8_t* o) { CompressRowBody(px, w, h, by, bw, dxt5, o); }
__attribute__((optimize("O3"))) static void CompressRowBase(const uint32_t* px, int w, int h, int by, int bw, bool dxt5, uint8_t* o) { CompressRowBody(px, w, h, by, bw, dxt5, o); }
// DXT compression of one level, its block rows over the worker threads (large pictures)
static void CompressPar(const uint32_t* px, int w, int h, bool dxt5, std::vector<uint8_t>& out) {
    int bw = (w + 3) / 4, bh = (h + 3) / 4, bs = dxt5 ? 16 : 8;
    if ((size_t)w * h < 128 * 128) { dxtc::Compress(px, w, h, dxt5, out); return; }
    size_t base = out.size(); out.resize(base + (size_t)bw * bh * bs);
    uint8_t* o0 = out.data() + base;
    const bool avx2 = CpuAvx2();
    wpool::Rows(bh, [&](int by) {
        uint8_t* o = o0 + (size_t)by * bw * bs;
        if (avx2) CompressRowAvx2(px, w, h, by, bw, dxt5, o); else CompressRowBase(px, w, h, by, bw, dxt5, o);
    });
}
static bool UploadDXT(Tex& t, const wl::Image& im) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } };
    const uint32_t ver = 2; mix(&ver, 4); mix(&im.w, 4); mix(&im.h, 4); mix(im.px.data(), im.px.size() * 4);
    bool dxt5 = false; for (uint32_t c : im.px) if ((c >> 24) != 255) { dxt5 = true; break; }
    int levels = 1; for (int w = im.w, hh = im.h; w > 1 || hh > 1; w = std::max(1, w / 2), hh = std::max(1, hh / 2)) levels++;
    std::vector<uint8_t> data;
    char fn[64]; snprintf(fn, sizeof fn, "%016llx.dxc", (unsigned long long)h);
    std::string path = DxcDir() + fn;
    bool fromDisk = false;
    if (g_cfg.texDiskCache) {
        HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            uint32_t hd[5] = {}; DWORD rd = 0; size_t want = 0;
            if (ReadFile(f, hd, sizeof hd, &rd, NULL) && rd == sizeof hd && hd[0] == 0x43584444u && (int)hd[1] == im.w && (int)hd[2] == im.h && (int)hd[3] == levels && hd[4] == (dxt5 ? 5u : 1u)) {
                for (int l = 0, w = im.w, hh = im.h; l < levels; l++, w = std::max(1, w / 2), hh = std::max(1, hh / 2)) want += dxtc::LevelBytes(w, hh, dxt5);
                data.resize(want);
                if (ReadFile(f, data.data(), (DWORD)want, &rd, NULL) && rd == want) fromDisk = true;
            }
            CloseHandle(f);
        }
    }
    if (!fromDisk) {
        data.clear();
        std::vector<uint32_t> cur = im.px, nxt; int w = im.w, hh = im.h;
        for (int l = 0; l < levels; l++) {
            CompressPar(cur.data(), w, hh, dxt5, data);
            if (l + 1 < levels) { int w2, h2; dxtc::Half(cur, w, hh, nxt, w2, h2); cur.swap(nxt); w = w2; hh = h2; }
        }
        if (g_cfg.texDiskCache) {
            HANDLE f = CreateFileA((path + ".tmp").c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            if (f != INVALID_HANDLE_VALUE) {
                uint32_t hd[5] = {0x43584444u, (uint32_t)im.w, (uint32_t)im.h, (uint32_t)levels, dxt5 ? 5u : 1u}; DWORD wr = 0;
                bool ok = WriteFile(f, hd, sizeof hd, &wr, NULL) && WriteFile(f, data.data(), (DWORD)data.size(), &wr, NULL) && wr == data.size();
                CloseHandle(f);
                if (ok) MoveFileExA((path + ".tmp").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFileA((path + ".tmp").c_str());
            }
        }
    }
    IDirect3DTexture9* tx = nullptr;
    if (FAILED(texDev->CreateTexture(im.w, im.h, levels, 0, dxt5 ? D3DFMT_DXT5 : D3DFMT_DXT1, D3DPOOL_MANAGED, &tx, NULL)) || !tx) return false;
    size_t off = 0;
    for (int l = 0, w = im.w, hh = im.h; l < levels; l++, w = std::max(1, w / 2), hh = std::max(1, hh / 2)) {
        size_t lb = dxtc::LevelBytes(w, hh, dxt5); int rows = (hh + 3) / 4, rowB = (int)(lb / rows);
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(tx->LockRect(l, &lr, NULL, 0))) { for (int r = 0; r < rows; r++) memcpy((uint8_t*)lr.pBits + (size_t)r * lr.Pitch, data.data() + off + (size_t)r * rowB, rowB); tx->UnlockRect(l); }
        off += lb;
    }
    t.t = tx;
    if (C == &ctxMain) texBytesMain += data.size();
    static int nDisk = 0, nMade = 0; (fromDisk ? nDisk : nMade)++;
    static DWORD lastD = 0; DWORD nw = GetTickCount();
    if (nw - lastD > 10000) { lastD = nw; Diag("GPU world: compressed textures - %d from the disk cache, %d made (DXT1 / DXT5, 4 - 8x less memory)", nDisk, nMade); }
    return true;
}
// 6.78: monsters, people and every other sprite smoother - MM6's sprites are small palette pictures, enlarged on screen
//  they showed every pixel as a block with stairs along every edge. Before going to the card each one is enlarged 2x or
//  4x (to at most 512) by Scale2x (it follows the picture's diagonal edges instead of making blocks: exact colours, as
//  in a palette picture), its colours then softened across the remaining steps (only among solid texels, so the
//  background does not bleed in) and its outline smoothed from the enlarged see-through (soft, round edges in place of
//  steps). Everything measured from the picture (its solid shape, a tree's colours) is still taken from the original.
//  [Display] SmoothSprites = 0 turns it off.
static void Scale2x(wl::Image& im) {
    int w = im.w, h = im.h; wl::Image o; o.w = w * 2; o.h = h * 2; o.px.resize((size_t)o.w * o.h);
    auto P = [&](int x, int y) { x = std::max(0, std::min(w - 1, x)); y = std::max(0, std::min(h - 1, y)); return im.px[(size_t)y * w + x]; };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint32_t E = P(x, y), B = P(x, y - 1), D = P(x - 1, y), F = P(x + 1, y), H = P(x, y + 1);
        uint32_t e0 = E, e1 = E, e2 = E, e3 = E;
        if (B != H && D != F) { if (D == B) e0 = D; if (B == F) e1 = F; if (D == H) e2 = D; if (H == F) e3 = F; }
        size_t i = (size_t)(y * 2) * o.w + x * 2;
        o.px[i] = e0; o.px[i + 1] = e1; o.px[i + o.w] = e2; o.px[i + o.w + 1] = e3;
    }
    im = std::move(o);
}
static bool SmoothSpritesOn() {
    static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "SmoothSprites", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    return v == 1;
}
static inline __attribute__((always_inline)) bool SmoothSpriteBody(const wl::Image& src, wl::Image& im) {
    int big = std::max(src.w, src.h);
    if (big < 8 || big > 300) return false;                              // (already large: the enhancer's HD pictures)
    int f = big * 4 <= 512 ? 4 : big * 2 <= 512 ? 2 : 1;
    if (f < 2) return false;
    im = src;
    for (auto& c : im.px) if ((c >> 24) < 0x80) c = 0; else c |= 0xFF000000u;   // (clean see-through for exact matches)
    Scale2x(im); if (f == 4) Scale2x(im);
    const int w = im.w, h = im.h; const size_t N = (size_t)w * h;
    std::vector<float> a(N), r(N), g(N), b(N);
    for (size_t i = 0; i < N; i++) { uint32_t c = im.px[i]; a[i] = c >> 24 ? 1.0f : 0.0f; r[i] = ((c >> 16) & 255) * a[i]; g[i] = ((c >> 8) & 255) * a[i]; b[i] = (c & 255) * a[i]; }
    auto Blur = [&](std::vector<float>& v) {                                // [1 2 1] across, then down
        std::vector<float> t(N);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { size_t i = (size_t)y * w + x; t[i] = (v[i] * 2 + v[i - (x > 0)] + v[i + (x < w - 1)]) * 0.25f; }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { size_t i = (size_t)y * w + x; v[i] = (t[i] * 2 + t[i - (y > 0 ? w : 0)] + t[i + (y < h - 1 ? w : 0)]) * 0.25f; }
    };
    std::vector<float> ba = a, br = r, bg = g, bb = b;
    int passes = f == 4 ? 2 : 1;
    for (int k = 0; k < passes; k++) { Blur(ba); Blur(br); Blur(bg); Blur(bb); }
    for (size_t i = 0; i < N; i++) {
        float al = ba[i];
        // the outline: the softened see-through made into a smooth, narrow edge
        float e = std::max(0.0f, std::min(1.0f, (al - 0.30f) / 0.40f)); e = e * e * (3 - 2 * e);
        float cr, cg, cb;
        if (al > 0.02f) { cr = br[i] / al; cg = bg[i] / al; cb = bb[i] / al; } else { cr = cg = cb = 0; }
        if (a[i] > 0) {                                                     // (a solid texel keeps some of its own detail)
            cr = cr * 0.6f + r[i] * 0.4f; cg = cg * 0.6f + g[i] * 0.4f; cb = cb * 0.6f + b[i] * 0.4f;
        }
        uint32_t A = (uint32_t)(e * 255 + 0.5f);
        im.px[i] = A << 24 | (uint32_t)std::min(255.0f, cr + 0.5f) << 16 | (uint32_t)std::min(255.0f, cg + 0.5f) << 8 | (uint32_t)std::min(255.0f, cb + 0.5f);
    }
    return true;
}
static bool CpuAvx2();
__attribute__((target("avx2,fma"), optimize("O3"), force_align_arg_pointer)) static bool SmoothSpriteAvx2(const wl::Image& src, wl::Image& im) { return SmoothSpriteBody(src, im); }
__attribute__((optimize("O3"))) static bool SmoothSpriteBase(const wl::Image& src, wl::Image& im) { return SmoothSpriteBody(src, im); }
static bool SmoothSprite(const wl::Image& src, wl::Image& im) { return CpuAvx2() ? SmoothSpriteAvx2(src, im) : SmoothSpriteBase(src, im); }
// 7.11: realistic ground. The map's ground tiles (grass, dirt, sand, rock, snow, swamp - the tiles BuildOutdoor
//  lays) are made anew when they are loaded: enlarged smoothly (Catmull-Rom - no square texels), then given the fine
//  detail of the real thing, by what the tile is (its average colour): grass - fine blades in all directions, lighter
//  and yellower tips, darker roots between; sand - grain, tiny shell and pebble specks, wind ripples; dirt - clods and
//  small stones, lit from above, a dry crack or two; rock - grit and fine cracks; snow - soft crust sparkle. The detail
//  repeats with the tile (no seams), keeps the tile's own colours and its pattern, and is lit a little from above
//  (relief). A shore tile keeps its see-through water part. [Display] RealGround = 0 for the tiles as they were.
// 7.38: only what is in view is animated - the view's six planes (from the camera of this frame's world draw); a thing
//  (a sphere) entirely outside them is not moved, built or drawn this frame. A margin so nothing pops at the edges.
static bool AnimInViewOnly() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "AnimateInViewOnly", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return v != 0; }   // ([Display] AnimateInViewOnly)
static float g_fr[6][4]; static bool g_frOk = false;
static void SetFrustum(const wl::Mat& V, const wl::Mat& P0) {
    // 9.35: a wider view than the picture's for the animated things (twice the field of view's tangent, about 19 degrees
    //  more each side): they are made for a view a little turned already - looking around no longer makes them again
    //  every frame (it did as soon as the view turned 2 degrees: the waves, reeds, fish and the swaying grass rebuilt -
    //  and handed to RTX Remix as new geometry - every frame while the mouse moved: the choppy looking around)
    wl::Mat P = P0; for (int i = 0; i < 4; i++) { P.m[i][0] *= 0.5f; P.m[i][1] *= 0.5f; }
    float M[4][4]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float a = 0; for (int k = 0; k < 4; k++) a += V.m[i][k] * P.m[k][j]; M[i][j] = a; }
    auto col = [&](int j, float* o) { for (int i = 0; i < 4; i++) o[i] = M[i][j]; };
    float c0[4], c1[4], c2[4], c3[4]; col(0, c0); col(1, c1); col(2, c2); col(3, c3);
    for (int i = 0; i < 4; i++) { g_fr[0][i] = c3[i] + c0[i]; g_fr[1][i] = c3[i] - c0[i]; g_fr[2][i] = c3[i] + c1[i]; g_fr[3][i] = c3[i] - c1[i]; g_fr[4][i] = c2[i]; g_fr[5][i] = c3[i] - c2[i]; }
    for (auto& pl : g_fr) { float l = sqrtf(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]); if (l > 1e-9f) for (float& v : pl) v /= l; }
    g_frOk = true;
}
static bool InView(float x, float y, float z, float r) {
    if (!g_frOk || !AnimInViewOnly()) return true;
    for (int i = 0; i < 5; i++) if (g_fr[i][0] * x + g_fr[i][1] * y + g_fr[i][2] * z + g_fr[i][3] < -(r + 120.0f)) return false;   // (not the far plane)
    return true;
}
// 7.40: no needless work every frame - the animated things (swaying grass, reeds, waves, fish) are made again at most
//  30 times a second, or at once when you turn or move (so nothing lags behind the view); in the frames between they are
//  drawn as made. [Display] AnimRate = 30 (updates a second; 0 = every frame)
struct AnimClock { DWORD at = 0; float yaw = 1e9f, x = 1e9f, y = 1e9f; };
static float g_animYaw = 0, g_animX = 0, g_animY = 0;
static bool AnimDue(AnimClock& c) {
    static int rate = -1; if (rate < 0) rate = std::max(0, std::min(240, (int)GetPrivateProfileIntA("Display", "AnimRate", 30, (ExeDirPath() + "MM6_DX9.ini").c_str())));
    DWORD now = GetTickCount();
    bool due = rate == 0 || now - c.at >= (DWORD)(1000 / std::max(1, rate)) || fabsf(remainderf(g_animYaw - c.yaw, 6.2831853f)) > 0.30f || fabsf(g_animX - c.x) + fabsf(g_animY - c.y) > 320.0f;   // (9.44: 48 -> 320 units: running moves ~40 a frame - the waves, reeds, fish and swaying grass were made again every frame while walking, the stutter of moving; they are made 30 times a second anyway, and reach far past 320)
    if (due) { c.at = now; c.yaw = g_animYaw; c.x = g_animX; c.y = g_animY; }
    return due;
}
static bool g_groundUp = false;                                         // (set while BuildOutdoor loads the ground tiles)
static bool RealGroundOn() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "RealGround", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return v != 0; }
static inline float GHash(int x, int y, uint32_t s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + s * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0f; }
static void GroundEnhanceMake(const wl::Image& src, wl::Image& out, bool cut);
static std::string DxcDir();
// 7.53: the real ground tiles (1 - 2 seconds each to make, several a map) kept on disk too, by the hash of the picture
//  they are made from - the next load of the map reads them back in a few milliseconds
static void GroundEnhance(const wl::Image& src, wl::Image& out, bool cut) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } };
    const uint32_t ver = 737; mix(&ver, 4); mix(&src.w, 4); mix(&src.h, 4); uint8_t c8 = cut; mix(&c8, 1); mix(src.px.data(), src.px.size() * 4);
    char fn[64]; snprintf(fn, sizeof fn, "%016llx.gre", (unsigned long long)h);
    std::string path = DxcDir() + fn;
    if (g_cfg.texDiskCache) {
        HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            int32_t wh[2] = {}; DWORD rd = 0; bool ok = false;
            if (ReadFile(f, wh, 8, &rd, NULL) && rd == 8 && wh[0] > 0 && wh[1] > 0 && wh[0] <= 4096 && wh[1] <= 4096) {
                out.w = wh[0]; out.h = wh[1]; out.px.resize((size_t)wh[0] * wh[1]);
                ok = ReadFile(f, out.px.data(), (DWORD)(out.px.size() * 4), &rd, NULL) && rd == out.px.size() * 4;
            }
            CloseHandle(f);
            if (ok) return;
        }
    }
    GroundEnhanceMake(src, out, cut);
    if (g_cfg.texDiskCache) {
        HANDLE f = CreateFileA((path + ".tmp").c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            int32_t wh[2] = {out.w, out.h}; DWORD wr = 0;
            bool ok = WriteFile(f, wh, 8, &wr, NULL) && WriteFile(f, out.px.data(), (DWORD)(out.px.size() * 4), &wr, NULL) && wr == out.px.size() * 4;
            CloseHandle(f);
            if (ok) MoveFileExA((path + ".tmp").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFileA((path + ".tmp").c_str());
        }
    }
}
static void GroundEnhanceMake(const wl::Image& src, wl::Image& out, bool cut) {
    const int sw = src.w, sh = src.h;
    int S = sw <= 128 ? sw * 4 : sw <= 256 ? sw * 4 : sw <= 512 ? sw * 2 : sw; S = std::min(S, 1024);
    int SH = std::max(1, sh * S / sw);
    out.w = S; out.h = SH; out.px.assign((size_t)S * SH, 0);
    // what the tile is
    double R = 0, G = 0, B = 0, N = 0;
    for (size_t i = 0; i < src.px.size(); i += 3) { uint32_t c = src.px[i]; if ((c >> 24) < 0x80) continue; R += (c >> 16) & 255; G += (c >> 8) & 255; B += c & 255; N++; }
    if (N < 1) { out = src; return; }
    R /= N; G /= N; B /= N; double L = (R + G + B) / 3;
    int mat = 0;                                                        // 0 generic, 1 grass, 2 sand, 3 dirt, 4 rock, 5 snow
    if (L > 200 && fabs(R - B) < 30) mat = 5;
    else if (G > R * 1.05 && G > B * 1.1) mat = 1;
    else if (R > B * 1.25 && L > 135) mat = 2;
    else if (R > B * 1.12) mat = 3;
    else if (fabs(R - G) < 18 && fabs(G - B) < 22) mat = 4;
    auto at = [&](int x, int y) -> uint32_t { x = ((x % sw) + sw) % sw; y = ((y % sh) + sh) % sh; return src.px[(size_t)y * sw + x]; };
    auto cr = [](float p0, float p1, float p2, float p3, float t) { return p1 + 0.5f * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0))); };
    std::vector<float> hgt((size_t)S * SH);
    std::vector<float> col((size_t)S * SH * 4);
    wpool::Rows(SH, [&](int y) {
        for (int x = 0; x < S; x++) {
            float fx = (x + 0.5f) * sw / (float)S - 0.5f, fy = (y + 0.5f) * sh / (float)SH - 0.5f;
            int ix = (int)floorf(fx), iy = (int)floorf(fy); float tx = fx - ix, ty = fy - iy;
            float ch[4];
            for (int k = 0; k < 4; k++) {
                int sft = k == 3 ? 24 : 16 - k * 8;
                float rows[4];
                for (int j = 0; j < 4; j++) {
                    float p[4]; for (int i = 0; i < 4; i++) p[i] = (float)((at(ix - 1 + i, iy - 1 + j) >> sft) & 255);
                    rows[j] = k == 3 ? p[1] + (p[2] - p[1]) * tx : cr(p[0], p[1], p[2], p[3], tx);
                }
                ch[k] = k == 3 ? rows[1] + (rows[2] - rows[1]) * ty : cr(rows[0], rows[1], rows[2], rows[3], ty);
            }
            float u = x / (float)S, v = y / (float)SH, hh = 0.5f, k = 1.0f, tr = 1, tg = 1, tb = 1;
            using namespace pt::bk;
            switch (mat) {
            case 1: {   // grass: blades
                // short blades scattered in every direction (seen from above): 40 x 40 cells a tile, three blades each,
                //  each dark at its root, lighter to its tip; the nearest blade over a pixel is the one seen
                const int GC = 40; float gxp = u * GC, gyp = v * GC; int cx0 = (int)floorf(gxp), cy0 = (int)floorf(gyp);
                float blades = 0, best = 1e9f;
                for (int oy = -1; oy <= 1; oy++) for (int ox = -1; ox <= 1; ox++) {
                    int cxx = cx0 + ox, cyy = cy0 + oy, wx2 = ((cxx % GC) + GC) % GC, wy2 = ((cyy % GC) + GC) % GC;
                    for (int bI = 0; bI < 3; bI++) {
                        float px0 = cxx + GHash(wx2, wy2, 60 + bI), py0 = cyy + GHash(wx2, wy2, 70 + bI);
                        float an = GHash(wx2, wy2, 80 + bI) * 6.2831853f, len = 0.9f + 0.9f * GHash(wx2, wy2, 90 + bI);
                        float dxs = cosf(an), dys = sinf(an), qx = gxp - px0, qy = gyp - py0;
                        float t2 = std::max(0.0f, std::min(len, qx * dxs + qy * dys));
                        float ex2 = qx - dxs * t2, ey2 = qy - dys * t2, dd = sqrtf(ex2 * ex2 + ey2 * ey2);
                        float wdt = 0.11f * (1 - 0.7f * t2 / len);                           // (tapering)
                        if (dd < wdt && GHash(wx2, wy2, 100 + bI) * 0.5f + t2 / len < best) { best = GHash(wx2, wy2, 100 + bI) * 0.5f + t2 / len; blades = 0.35f + 0.65f * (t2 / len) * (1 - dd / wdt * 0.5f); }
                    }
                }
                float fine = VNoise(u, v, 192, 192, 6);
                float patch = Fbm(u, v, 4, 4, 7, 3);
                hh = 0.45f + 0.2f * blades + 0.15f * fine;
                k = 0.95f + 0.1f * blades + 0.05f * (fine - 0.5f);   // (7.34: softer; 7.37: calmer still - the grass layer the real blades grow from)
                float dry = Smooth(0.58f, 0.8f, patch) * blades * 0.25f;          // (lighter, yellower tips here and there)
                tr = (1 + 0.30f * dry) * 0.78f; tg = (1 + 0.10f * dry) * 0.92f; tb = (1 - 0.15f * dry) * 0.72f;   // (7.37: a richer, deeper green - the blades blend into it)
                break; }
            case 2: {   // sand: grain, ripples, specks
                float grain = GHash(x, y, 11) - 0.5f, g2 = VNoise(u, v, 256, 256, 12) - 0.5f;
                float soft = Fbm(u, v, 16, 16, 13, 3) - 0.5f;
                hh = 0.5f + 0.15f * g2 + 0.2f * soft;
                k = 1 + 0.09f * grain + 0.07f * g2 + 0.05f * soft;
                float sp = GHash(x / 2, y / 2, 14); if (sp > 0.9975f) { k *= 0.8f; hh += 0.15f; } else if (sp < 0.003f) { k *= 1.15f; hh += 0.1f; }
                break; }
            case 3: {   // dirt: clods, stones, cracks
                float clod = Fbm(u, v, 24, 24, 21, 4);
                float st = VNoise(u, v, 40, 40, 22); float stone = Smooth(0.78f, 0.84f, st);
                float cn = Fbm(u, v, 6, 6, 23, 3); float crack = 1 - Smooth(0.0f, 0.025f, fabsf(cn - 0.5f));
                float grit = GHash(x, y, 24) - 0.5f;
                hh = 0.35f + 0.4f * clod + 0.3f * stone - 0.3f * crack;
                k = 0.85f + 0.3f * clod + 0.08f * grit - 0.25f * crack;
                tr = 1 - 0.1f * stone; tg = 1 - 0.05f * stone; tb = 1 + 0.08f * stone;     // (the stones greyer)
                break; }
            case 4: {   // rock: grit, cracks
                float n1 = Fbm(u, v, 8, 8, 31, 5), cn = Fbm(u, v, 10, 10, 32, 3);
                float crack = 1 - Smooth(0.0f, 0.02f, fabsf(cn - 0.5f));
                float grit = GHash(x, y, 33) - 0.5f;
                hh = 0.3f + 0.6f * n1 - 0.35f * crack; k = 0.82f + 0.35f * n1 + 0.1f * grit - 0.3f * crack;
                break; }
            case 5: {   // snow: soft crust, sparkle
                float n1 = Fbm(u, v, 6, 6, 41, 4); float sp = GHash(x, y, 42);
                hh = 0.4f + 0.4f * n1; k = 0.93f + 0.1f * n1 + (sp > 0.996f ? 0.25f : 0.0f);
                break; }
            default: {
                float n1 = Fbm(u, v, 16, 16, 51, 4), grit = GHash(x, y, 52) - 0.5f;
                hh = 0.3f + 0.5f * n1; k = 0.88f + 0.22f * n1 + 0.06f * grit;
                break; }
            }
            size_t i = (size_t)y * S + x;
            hgt[i] = hh;
            col[i * 4 + 0] = ch[0] * k * tr; col[i * 4 + 1] = ch[1] * k * tg; col[i * 4 + 2] = ch[2] * k * tb; col[i * 4 + 3] = cut ? ch[3] : 255.0f;
        }
    });
    // relief: lit from above (gently - the world's own light does the rest)
    const float rel = mat == 2 ? 2.5f : mat == 1 ? 3.0f : 4.0f;
    wpool::Rows(SH, [&](int y) {
        for (int x = 0; x < S; x++) {
            auto H = [&](int xx, int yy) { xx = (xx + S) % S; yy = (yy + SH) % SH; return hgt[(size_t)yy * S + xx]; };
            float gx = (H(x + 1, y) - H(x - 1, y)) * rel, gy = (H(x, y - 1) - H(x, y + 1)) * rel;
            float nl = 1.0f / sqrtf(gx * gx + gy * gy + 1);
            float dif = (-gx * -0.4f + -gy * 0.5f + 1.0f * 0.77f) * nl;       // (light from above, a little to one side)
            float sh2 = 0.80f + 0.26f * dif;
            size_t i = (size_t)y * S + x;
            auto c8 = [](float f) { return (uint32_t)std::max(0.0f, std::min(255.0f, f + 0.5f)); };
            out.px[i] = c8(col[i * 4 + 3]) << 24 | c8(col[i * 4] * sh2) << 16 | c8(col[i * 4 + 1] * sh2) << 8 | c8(col[i * 4 + 2] * sh2);
        }
    });
    {   // keep the tile's own brightness (the detail only adds texture, never darkens or lightens the ground overall)
        double so = 0, ss = 0;
        for (size_t i = 0; i < out.px.size(); i += 5) { uint32_t c = out.px[i]; so += ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255); }
        for (size_t i = 0; i < src.px.size(); i++) { uint32_t c = src.px[i]; ss += ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255); }
        so /= std::max<size_t>(1, (out.px.size() + 4) / 5); ss /= std::max<size_t>(1, src.px.size());
        float f = so > 1 && mat != 1 ? (float)(ss / so) : 1.0f;              // (7.37: not grass - its deeper green stays)
        if (f > 0.7f && f < 1.5f && fabsf(f - 1) > 0.01f)
            for (uint32_t& c : out.px) { auto m = [&](int sft) { return (uint32_t)std::min(255.0f, ((c >> sft) & 255) * f + 0.5f); }; c = (c & 0xFF000000u) | m(16) << 16 | m(8) << 8 | m(0); }
    }
    static int nG = 0; if (++nG <= 40) Diag("GPU world: real ground - a %s tile %dx%d -> %dx%d", mat == 1 ? "grass" : mat == 2 ? "sand" : mat == 3 ? "dirt" : mat == 4 ? "rock" : mat == 5 ? "snow" : "ground", sw, sh, S, SH);
}
static Tex* Upload(const std::string& key, const wl::Image& srcIn) {
    perf::texCount++; perf::texBytes += (double)srcIn.w * srcIn.h * 4;
    Tex& t = texCache[key];
    if (srcIn.w <= 0 || srcIn.h <= 0) return &t;
    wl::Image keyed; const wl::Image* psrc = &srcIn; bool cut = false;
    if (key.compare(0, 2, "b:") == 0) {
        { double r = 0, g = 0, b = 0, n = 0; for (size_t i = 0; i < srcIn.px.size(); i += 7) { uint32_t c = srcIn.px[i]; r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; n++; }   // (6.76: every picture's average colour)
          if (n > 0) t.avgCol = (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n); }
        size_t n = 0; for (uint32_t c : srcIn.px) if (IsKeyCyan(c)) n++;
        if (n * 50 >= srcIn.px.size() && n * 10 < srcIn.px.size() * 9) {     // 2% .. 90% cyan: a shore tile
            // (4.44: see-through texels blue like the water under them, not black - filtering at the shore's edge blended
            //  the black in: a dark outline along every shore)
            if (g_cfg.realWater) { wl::Image fo = FoamImage(srcIn); Tex* ft = Upload("fo:" + key, fo); t.foam = ft && ft->ok ? ft : nullptr; }
            keyed = srcIn; for (auto& c : keyed.px) if (IsKeyCyan(c)) c = 0x00305C8C;
            SmoothCut(keyed);                                                 // (5.14: a smooth shore line, not steps)
            { double r = 0, g = 0, b = 0, n = 0; for (uint32_t c : srcIn.px) if (!IsKeyCyan(c)) { r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; n++; }   // (5.42)
              if (n > 0) t.avgCol = (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n); }
            t.cutMask.assign(32 * 32, 0);                                     // (5.18: where the land is - the bed meets it)
            for (int my = 0; my < 32; my++) for (int mx = 0; mx < 32; mx++) {
                int px = std::min(keyed.w - 1, (int)((mx + 0.5f) / 32 * keyed.w)), py = std::min(keyed.h - 1, (int)((my + 0.5f) / 32 * keyed.h));
                t.cutMask[my * 32 + mx] = (uint8_t)(keyed.px[(size_t)py * keyed.w + px] >> 24);   // (5.28: its alpha - the edge found between texels)
            }
            psrc = &keyed; cut = true;
        }
    }
    wl::Image ground; int uwOv = 0, uhOv = 0;
    if (g_groundUp && RealGroundOn() && C == &ctxMain && key.compare(0, 2, "b:") == 0 && psrc->w >= 16 && psrc->h >= 16 && psrc->w <= 1024) { uwOv = psrc->w; uhOv = psrc->h; GroundEnhance(*psrc, ground, cut); psrc = &ground; }
    const wl::Image& src = *psrc;
    t.cut = cut;
    wl::Image cap; const wl::Image* pim = &src;
    bool priv = C == &ctxHD;
    // 6.93: with a graphics card of 4 GB or more (as Direct3D 9 reports it), world textures up to 2048 (the enhancer's
    //  HD textures at full size) instead of 1024. [Display] TextureMaxSize = 1024 / 2048
    static int bigLim = 0;
    if (!bigLim) {
        UINT avail = texDev ? texDev->GetAvailableTextureMem() : 0;
        int def = avail >= 3500u * 1024 * 1024 ? 2048 : 1024;
        bigLim = GetPrivateProfileIntA("Display", "TextureMaxSize", def, (ExeDirPath() + "MM6_DX9.ini").c_str()) >= 2048 ? 2048 : 1024;
        Diag("GPU world: world textures up to %d (the graphics card reports %u MB for textures)", bigLim, avail >> 20);
    }
    int lim = priv ? 512 : key.compare(0, 2, "s:") == 0 ? 512 : bigLim;    // (the private device: menus / clicks, 512 is plenty)
    if (key.compare(0, 4, "sky:") == 0) lim = 2048;                      // (6.00: the painted sky full size everywhere - RTX's sky comes from the private device)
    if (src.w > lim || src.h > lim) { cap = src; Shrink(cap, lim); pim = &cap; }
    const wl::Image& im = *pim;
    if (key.compare(0, 2, "s:") == 0) {
        // 4.88: where the sprite is solid, in cells of about 1 / 28 of its larger side (for its 3D shape, Sprite3D)
        int cs = std::max(1, (std::max(im.w, im.h) + 27) / 28);
        int mw = (im.w + cs - 1) / cs, mh = (im.h + cs - 1) / cs;
        t.mask.assign((size_t)mw * mh, 0); t.mw = mw; t.mh = mh; t.mcu = cs / (float)im.w; t.mcv = cs / (float)im.h;
        for (int cy = 0; cy < mh; cy++) for (int cx = 0; cx < mw; cx++) {
            int n = 0, tot = 0;
            for (int y = cy * cs; y < std::min(im.h, cy * cs + cs); y++) for (int x = cx * cs; x < std::min(im.w, cx * cs + cs); x++) { tot++; if ((im.px[(size_t)y * im.w + x] >> 24) >= 0x80) n++; }
            t.mask[(size_t)cy * mw + cx] = tot && n * 8 >= tot;
        }
        {   // 8.63: the foot (the Enhancer's 47_SpriteFeet): the middle of the lowest visible pixels - the bottom 4 % of the
            //  picture above its lowest solid row
            int yb = -1; for (int y = im.h - 1; y >= 0 && yb < 0; y--) for (int x = 0; x < im.w; x++) if ((im.px[(size_t)y * im.w + x] >> 24) >= 0x80) { yb = y; break; }
            if (yb >= 0) { int band = std::max(2, im.h / 25); double sx = 0; int n = 0;
                for (int y = yb; y > yb - band && y >= 0; y--) for (int x = 0; x < im.w; x++) if ((im.px[(size_t)y * im.w + x] >> 24) >= 0x80) { sx += x; n++; }
                if (n) t.footFx = (float)((sx / n + 0.5) / im.w - 0.5); }
        }
        t.name = key.substr(2); t.shape = pt::Measure(im); t.shapeOk = true;
        { pt::Kind tk = pt::KindOf(t.name); if (tk == pt::BROADLEAF || tk == pt::CHERRY) { if (!pt::CrownLeafTex(im, t.shape.crownBot, t.crown)) t.crown = wl::Image(); } }   // (6.69)
    }
    wl::Image smooth;
    if (!priv && !g_ownUpscaled && key.compare(0, 2, "s:") == 0 && SmoothSpritesOn() && SmoothSprite(im, smooth)) {
        pim = &smooth;
        static int nSm = 0; if (++nSm == 1 || nSm % 500 == 0) Diag("GPU world: sprites smoothed - %d (e.g. %s %dx%d -> %dx%d)", nSm, key.c_str() + 2, im.w, im.h, smooth.w, smooth.h);
    }
    const wl::Image& imU = *pim;
    if (priv) {
        // the private device: on the card only (default pool, through a system-memory copy that is let go): no second
        // copy of every texture in the 32-bit game's memory
        IDirect3DTexture9* stg = nullptr;
        if (FAILED(texDev->CreateTexture(imU.w, imU.h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &stg, NULL))) return &t;
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(stg->LockRect(0, &lr, NULL, 0))) {
            for (int y = 0; y < imU.h; y++) memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, &imU.px[(size_t)y * imU.w], (size_t)imU.w * 4);
            stg->UnlockRect(0);
        }
        if (FAILED(texDev->CreateTexture(imU.w, imU.h, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t.t, NULL))
            && FAILED(texDev->CreateTexture(imU.w, imU.h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t.t, NULL))) { t.t = nullptr; stg->Release(); return &t; }
        if (FAILED(texDev->UpdateTexture(stg, t.t))) { t.t->Release(); t.t = nullptr; stg->Release(); return &t; }
        stg->Release();
        t.w = imU.w; t.h = imU.h; t.uw = uwOv ? uwOv : im.w; t.uh = uhOv ? uhOv : im.h; t.ok = true; texRefs++;
        return &t;
    }
    if (g_cfg.texCompress && (key.compare(0, 2, "b:") == 0 || key.compare(0, 2, "s:") == 0 || false) && imU.w >= 32 && imU.h >= 32 && UploadDXT(t, imU)) {
        t.w = imU.w; t.h = imU.h; t.uw = uwOv ? uwOv : im.w; t.uh = uhOv ? uhOv : im.h; t.ok = true; texRefs++;
        return &t;
    }
    if (C == &ctxMain) texBytesMain += (size_t)imU.w * imU.h * 16 / 3;    // (5.09: the managed copy and its levels, roughly)
    if (FAILED(texDev->CreateTexture(imU.w, imU.h, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t.t, NULL))
        && FAILED(texDev->CreateTexture(imU.w, imU.h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t.t, NULL))) { t.t = nullptr; return &t; }
    D3DLOCKED_RECT lr;
    if (SUCCEEDED(t.t->LockRect(0, &lr, NULL, 0))) {
        for (int y = 0; y < imU.h; y++) memcpy((uint8_t*)lr.pBits + (size_t)y * lr.Pitch, &imU.px[(size_t)y * imU.w], (size_t)imU.w * 4);
        t.t->UnlockRect(0);
    }
    t.w = imU.w; t.h = imU.h; t.uw = uwOv ? uwOv : im.w; t.uh = uhOv ? uhOv : im.h; t.ok = true; texRefs++;
    return &t;
}
// a bitmap of the game (BitmapsLod.Bitmaps[id]) as a texture; nullptr if it can't be had
// 7.56 (standing alone, stage 1): MM6 DX9's own HD pictures (upscale.h) - for every texture and sprite the Graphics
//  Enhancer has no HD version of, and for all of them with [Display] OwnHD = 1 (the Enhancer's HD art not used at all:
//  the game no longer needs it). Each made once and kept on disk (MM6DX9Cache, by the hash of the original picture).
static int OwnHDMode() { static int v = -1; if (v < 0) v = std::max(0, std::min(1, (int)GetPrivateProfileIntA("Display", "OwnHD", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()))); return v; }
static bool OwnUpscaleOn() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "OwnUpscale", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0; return v == 1; }
static std::string DxcDir();
static bool OwnUpscale(const wl::Image& src, wl::Image& out, int f, bool sprite) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } };
    const uint32_t ver = 756; mix(&ver, 4); mix(&f, 4); uint8_t sp = sprite; mix(&sp, 1); mix(&src.w, 4); mix(&src.h, 4); mix(src.px.data(), src.px.size() * 4);
    char fn[64]; snprintf(fn, sizeof fn, "%016llx.ups", (unsigned long long)h);
    std::string path = DxcDir() + fn;
    if (g_cfg.texDiskCache) {
        HANDLE fh = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (fh != INVALID_HANDLE_VALUE) {
            int32_t wh[2] = {}; DWORD rd = 0; bool ok = false;
            if (ReadFile(fh, wh, 8, &rd, NULL) && rd == 8 && wh[0] == src.w * f && wh[1] == src.h * f) {
                out.w = wh[0]; out.h = wh[1]; out.px.resize((size_t)wh[0] * wh[1]);
                ok = ReadFile(fh, out.px.data(), (DWORD)(out.px.size() * 4), &rd, NULL) && rd == out.px.size() * 4;
            }
            CloseHandle(fh);
            if (ok) return true;
        }
    }
    if (!up::Upscale(src, out, f, sprite)) return false;
    if (g_cfg.texDiskCache) {
        HANDLE fh = CreateFileA((path + ".tmp").c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (fh != INVALID_HANDLE_VALUE) {
            int32_t wh[2] = {out.w, out.h}; DWORD wr = 0;
            bool ok = WriteFile(fh, wh, 8, &wr, NULL) && WriteFile(fh, out.px.data(), (DWORD)(out.px.size() * 4), &wr, NULL) && wr == out.px.size() * 4;
            CloseHandle(fh);
            if (ok) MoveFileExA((path + ".tmp").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFileA((path + ".tmp").c_str());
        }
    }
    static int nUp = 0; if (++nUp == 1 || nUp % 200 == 0) Diag("GPU world: own HD pictures made - %d (e.g. %dx%d -> %dx%d)", nUp, src.w, src.h, out.w, out.h);
    return true;
}
// 7.63: pictures MM6 has not loaded into its bitmap list (without the Graphics Enhancer MM6 loads only the road tiles
//  there - the grass, dirt, sand and water tiles are drawn by its own terrain code): taken from BITMAPS.LOD by name,
//  under numbers of our own from 0x8000 on
static std::vector<std::string> g_synthBmp; static const int SYNTH0 = 0x8000;
static Tex* BitmapTex(int id) {
    const bool synth = id >= SYNTH0 && id < SYNTH0 + (int)g_synthBmp.size();
    if (id < 0 || (id >= 4096 && !synth)) return nullptr;
    if ((int)bmpById.size() <= id) { bmpById.resize(id + 1, nullptr); bmpName.resize(id + 1); }
    char name[17] = {}; uint32_t e = 0;
    if (synth) strncpy(name, g_synthBmp[id - SYNTH0].c_str(), 16);
    else {
        int n = Rd<int32_t>(mm::BITMAPS_LOD + 0x8EDC);
        if (id >= n) return nullptr;
        e = mm::BITMAPS_LOD + 0x23C + id * 0x48;
        if (!Readable((void*)(uintptr_t)e, 16)) return nullptr;
        memcpy(name, (void*)(uintptr_t)e, 16);
    }
    // 4.43: MM6 loads the bitmaps of each map anew - the same id is another texture on the next map (house walls on
    // the hills after travelling): the id's texture is kept only while the game still has the same name there
    if (bmpById[id] && bmpName[id] == name) return bmpById[id]->ok ? bmpById[id] : nullptr;
    bmpById[id] = nullptr;
    std::string key = std::string("b:") + wl::Lower(name);
    auto it = texCache.find(key);
    Tex* t;
    if (it != texCache.end()) t = &it->second;
    else {
        wl::Image im; const uint8_t* r; uint32_t sz;
        const uint8_t* hr; uint32_t hs; wl::Image hi;
        bool orig = name[0] && FindBitmap(name, r, sz);
        if (name[0] && OwnHDMode() == 0 && FindBitmapHD(name, hr, hs) && wl::DecodeBitmap(hr, hs, hi)) {
            // HD: the picture from the enhancer's archive, the repeats by MM6's own size of it
            int ow = orig ? Get<uint16_t>(r + 24) : e ? Rd<int16_t>(e + 0x18) : 0, oh = orig ? Get<uint16_t>(r + 26) : e ? Rd<int16_t>(e + 0x1A) : 0;
            t = Upload(key, hi);
            if (t->ok && ow > 0 && oh > 0 && ow <= 4096 && oh <= 4096) { t->uw = ow; t->uh = oh; }
        } else if (orig && wl::DecodeBitmap(r, sz, im)) {
            // 7.56: no HD version (or OwnHD = 1) - our own: 4x (2x from 256), not for the ground tiles (made real
            //  ground on their own) nor the shore tiles (their cyan marks where the water is - kept exact)
            int big = std::max(im.w, im.h), f = big <= 128 ? 4 : big <= 256 ? 2 : 1;
            bool shore = false; for (uint32_t c : im.px) if (IsKeyCyan(c)) { shore = true; break; }
            wl::Image upI;
            if (f > 1 && OwnUpscaleOn() && !g_groundUp && !shore && OwnUpscale(im, upI, f, false)) {
                t = Upload(key, upI);
                if (t->ok) { t->uw = im.w; t->uh = im.h; }
            } else t = Upload(key, im);
        }
        else if (e) {
            // not in MM6's files (a new texture): the game's own copy in memory (8-bit image, 16-bit 565 palette)
            int w = Rd<int16_t>(e + 0x18), h = Rd<int16_t>(e + 0x1A);
            uint32_t img = Rd<uint32_t>(e + 0x30), pal = Rd<uint32_t>(e + 0x40);
            if (w > 0 && h > 0 && w <= 4096 && h <= 4096 && Readable((void*)(uintptr_t)img, (size_t)w * h) && Readable((void*)(uintptr_t)pal, 512)) {
                im.w = w; im.h = h; im.px.resize((size_t)w * h);
                const uint8_t* s = (const uint8_t*)(uintptr_t)img; const uint16_t* p = (const uint16_t*)(uintptr_t)pal;
                for (size_t i = 0; i < im.px.size(); i++) { uint16_t c = p[s[i]]; im.px[i] = 0xFF000000u | ((c >> 11) * 255 / 31) << 16 | (((c >> 5) & 63) * 255 / 63) << 8 | (c & 31) * 255 / 31; }
            }
            t = Upload(key, im);
        }
        else t = Upload(key, im);                                     // (7.63: an empty picture - not ok)
    }
    // 4.41: texture repeats. The enhancer's own 3D objects (crates, barrels, wells, ships ...) get coordinates made for
    // the size in their data files (MM6GE_36_*3DData.lua: GEBrlSide = {256, 128}) - their only pictures are the HD ones
    // (GEBrlSide 1024 x 512), which is also what the game has in memory: 4.40 used that and stretched them 4x.
    // Order: the enhancer's data size, MM6's own file, then the game's memory.
    if (t && t->ok) {
        auto gs = geTexSize.find(wl::Lower(name));
        if (gs != geTexSize.end()) { t->uw = gs->second.first; t->uh = gs->second.second; }
        else if (const uint8_t* rr = nullptr; e && [&]{ uint32_t zz; return !FindBitmap(name, rr, zz); }()) {
            int mw = Rd<int16_t>(e + 0x18), mh = Rd<int16_t>(e + 0x1A);
            if (mw >= 4 && mh >= 4 && mw <= 4096 && mh <= 4096) { t->uw = mw; t->uh = mh; }
        }
    }
    bmpById[id] = t; bmpName[id] = name;
    return t->ok ? t : nullptr;
}
// a sprite of the game (SpritesLod.SpritesSW[index]) as a texture
// pal: the palette of the SFT frame (4.47) - MM6 colours a sprite with its frame's palette, not the one in the
// sprite's file: monster kinds share pictures in different colours, and the enhancer's HD monster sprites carry a
// palette number of their own (decoded with it, the bats came out speckled white and purple)
// 7.51: the monsters' pictures cleaned of their speckle - MM6's monster sprites are dithered (single pixels of
//  unrelated colour scattered over the body, to fake shades with a 256-colour palette), and the enhancer's HD copies
//  kept that noise, blown up: a bat's wings were a snow of blue, red and yellow dots. A median (each pixel the middle
//  value of its 5 x 5 neighbourhood, colour by colour, the see-through edge left as it is) takes the dots out and
//  keeps the edges and the shapes. Made once, when the picture is first loaded (on all the processor's cores).
static bool g_monsterSprite = false;
static void DespeckleSprite(wl::Image& im) {
    // 7.54: 7.51 smoothed every monster's picture - the clean HD ones (peasants, townsfolk) lost their faces and detail
    //  and looked blurred. Now (1) only a picture that really is speckled is touched: one where many pixels stand far
    //  apart from all their neighbours (dithering) - a clean picture is left exactly as it is; and (2) even then only
    //  those odd pixels are replaced (by the middle colour round them); every other pixel, edges and eyes, stays.
    const int W = im.w, H = im.h; if (W < 8 || H < 8) return;
    const std::vector<uint32_t> src = im.px;
    auto lum = [](uint32_t c) { return (int)(((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255)) / 10; };
    auto odd = [&](int x, int y, int thr) {                              // far from all of its 8 neighbours?
        uint32_t c = src[(size_t)y * W + x]; if ((c >> 24) < 0x80) return false;
        int l = lum(c), n = 0, closeN = 0;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { if (!dx && !dy) continue; int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            uint32_t q = src[(size_t)yy * W + xx]; if ((q >> 24) < 0x80) continue; n++;
            int dr = abs((int)((c >> 16) & 255) - (int)((q >> 16) & 255)), dg = abs((int)((c >> 8) & 255) - (int)((q >> 8) & 255)), db = abs((int)(c & 255) - (int)(q & 255));
            if (dr + dg + db < thr && abs(l - lum(q)) < thr / 2) closeN++; }
        return n >= 5 && closeN <= 1;
    };
    // (1) how speckled is it?
    size_t solid = 0, odds = 0;
    for (int y = 1; y < H - 1; y += 2) for (int x = 1; x < W - 1; x += 2) { if ((src[(size_t)y * W + x] >> 24) < 0x80) continue; solid++; if (odd(x, y, 90)) odds++; }
    if (solid < 50 || odds * 100 < solid * 6) return;                   // (under 6% odd pixels: a clean picture)
    // (2) only the odd pixels replaced, by the median of their 3 x 3 (5 x 5 for the large pictures)
    const int R = std::max(W, H) >= 160 ? 2 : 1;
    auto row = [&](int y) {
        uint8_t ch[3][25];
        for (int x = 0; x < W; x++) {
            if (!odd(x, y, 90)) continue;
            uint32_t c = src[(size_t)y * W + x]; int n = 0;
            for (int dy = -R; dy <= R; dy++) { int yy = y + dy; if (yy < 0 || yy >= H) continue;
                for (int dx = -R; dx <= R; dx++) { int xx = x + dx; if (xx < 0 || xx >= W) continue;
                    uint32_t q = src[(size_t)yy * W + xx]; if ((q >> 24) < 0x80) continue;
                    ch[0][n] = (uint8_t)(q >> 16); ch[1][n] = (uint8_t)(q >> 8); ch[2][n] = (uint8_t)q; n++; } }
            if (n < 3) continue;
            uint32_t o = c & 0xFF000000u;
            for (int k = 0; k < 3; k++) { std::nth_element(ch[k], ch[k] + n / 2, ch[k] + n); o |= (uint32_t)ch[k][n / 2] << (16 - 8 * k); }
            im.px[(size_t)y * W + x] = o;
        }
    };
    wpool::Rows(H, row);
}
static Tex* SpriteTex(int index, int pal = 0) {
    int n = Rd<int32_t>(mm::SPRITES_LOD + 0xEC9C);
    if (index < 0 || index >= n) return nullptr;
    char name[13] = {}; uint32_t e = mm::SPRITES_LOD + 0x23C + index * 0x28;
    if (!Readable((void*)(uintptr_t)e, 12)) return nullptr;
    memcpy(name, (void*)(uintptr_t)e, 12);
    if (!name[0]) return nullptr;
    std::string key = std::string("s:") + wl::Lower(name);
    if (pal > 0 && pal < 1000) key += "#" + std::to_string(pal); else pal = 0;
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; const uint8_t* r; uint32_t sz;
    bool orig = FindSprite(name, r, sz);
    Tex* t = nullptr;
    auto hk = hdSprites.find(wl::Lower(name));
    const uint8_t* hr; uint32_t hs; wl::Image hi;
    if (OwnHDMode() == 0 && hk != hdSprites.end() && lodSprHD.p && LFind(lodSprHD, name, hr, hs) && wl::DecodeSprite(hr, hs, palLod, hi, pal)) {
        if (g_monsterSprite) DespeckleSprite(hi);
        t = Upload(key, hi);                                          // HD sprite, MM6's size in the world
        if (t->ok) {
            if (orig && sz >= 32 && Get<int16_t>(r + 16) > 0) { t->uw = Get<int16_t>(r + 16); t->uh = Get<int16_t>(r + 18); }
            else { t->uw = std::max(1, (int)(hi.w * hk->second + 0.5f)); t->uh = std::max(1, (int)(hi.h * hk->second + 0.5f)); }
        }
    } else if (orig && wl::DecodeSprite(r, sz, palLod, im, pal)) {
        if (g_monsterSprite) DespeckleSprite(im);
        // 7.56: no HD version (or OwnHD = 1) - our own, as large as the sprite pictures go (512)
        int big = std::max(im.w, im.h), f = big * 4 <= 512 ? 4 : big * 2 <= 512 ? 2 : 1;
        wl::Image upI;
        if (f > 1 && OwnUpscaleOn() && OwnUpscale(im, upI, f, true)) {
            g_ownUpscaled = true; t = Upload(key, upI); g_ownUpscaled = false;
            if (t->ok) { t->uw = im.w; t->uh = im.h; }
        } else t = Upload(key, im);
    } else t = &texCache[key];
    return t->ok ? t : nullptr;
}

static bool IndoorCamOn() {             // 6.81: [Display] IndoorCamera = 0 - the old (outdoor) camera values indoors
    static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "IndoorCamera", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    return v == 1;
}
static void SetMat(IDirect3DDevice9* d, D3DTRANSFORMSTATETYPE t, const wl::Mat& m);
static void DrawTris(IDirect3DDevice9* d, const std::vector<wl::Vtx>& v);
// a bitmap by its name (the sky): HD when there is one
static Tex* NamedTex(const char* name) {
    std::string key = std::string("b:") + wl::Lower(name);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const uint8_t* r; uint32_t sz; wl::Image im;
    Tex* t;
    if (FindBitmapHD(name, r, sz) && wl::DecodeBitmap(r, sz, im)) t = Upload(key, im);
    else if (FindBitmap(name, r, sz) && wl::DecodeBitmap(r, sz, im)) t = Upload(key, im);
    else t = &texCache[key];
    return t->ok ? t : nullptr;
}
// 4.24: the sky (it was left black - MM6 / the enhancer draw it in their own picture, which the GPU world replaces).
// A dome around the eye with the map's sky picture (its name is in the outdoor map's header, offset 96), slowly
// drifting like MM6's. Drawn first, with the eye at the dome's centre (no position in its view): RTX Remix takes
// the sky by its depth range (viewport depth 1, rtx.skyMinZThreshold) and shows it as it is.
// ---------------------------------------------------------------- 4.91: a painted sky (Skyrim-like)
// A deep blue overhead fading to a pale haze at the horizon, big soft layered clouds (bright tops, grey-blue
// undersides) seen in perspective, colours by the time of day (dawn and dusk warm, night dark with stars). Made once
// per time of day into a 1024x512 picture laid over the sky dome (azimuth across, height up).
namespace sky {
static inline float H2(int x, int y, int s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0f; }
static inline float VNoise(float x, float y, int s) {
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = H2(xi, yi, s), b = H2(xi + 1, yi, s), c = H2(xi, yi + 1, s), d = H2(xi + 1, yi + 1, s);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
// 6.63: cellular (Worley) noise - 1 at a cell's point, falling off round it: round puffs (cumulus heads)
static inline float Puffs(float x, float y, int s) {
    // (soft round blobs round random points, added up - overlapping heaps without creases between them)
    int xi = (int)floorf(x), yi = (int)floorf(y); float v = 0;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        float px = xi + i + H2(xi + i, yi + j, s), py = yi + j + H2(xi + i, yi + j, s + 31);
        float r = 0.55f + 0.35f * H2(xi + i, yi + j, s + 57);
        float dx = px - x, dy = py - y, d = (dx * dx + dy * dy) / (r * r);
        if (d < 4) v += expf(-d * 2.2f);
    }
    return 1.0f - expf(-v * 1.4f);                                         // (a soft top, no crease where heaps meet)
}
static inline float Fbm(float x, float y, int oct, int s) { float v = 0, a = 0.5f, n = 0; for (int i = 0; i < oct; i++) { v += VNoise(x, y, s + i) * a; n += a; x = x * 2.03f + 17.1f; y = y * 2.01f - 9.3f; a *= 0.5f; } return v / n; }
struct Pal { float zen[3], hor[3], top[3], bot[3], cover, stars; };
static const Pal pals[4] = {
    {{6, 9, 24}, {20, 28, 50}, {44, 50, 70}, {14, 16, 26}, 0.47f, 1.0f},          // night (6.04: darker - the clouds lit the world up at night)
    {{58, 88, 150}, {246, 172, 118}, {255, 206, 160}, {118, 96, 120}, 0.42f, 0.0f}, // dawn
    {{38, 92, 178}, {178, 204, 228}, {252, 252, 255}, {146, 158, 182}, 0.40f, 0.0f},// day
    {{52, 58, 118}, {252, 138, 76}, {255, 170, 116}, {92, 70, 104}, 0.42f, 0.0f}};  // dusk
// 6.07: rows of a picture made on all the processor's cores (Windows threads; one after another elsewhere)
#ifdef _WIN32
template <class F> struct RowJob { F* fn; volatile LONG* next; int H; };
template <class F> static DWORD WINAPI RowWork(LPVOID p) { RowJob<F>* j = (RowJob<F>*)p; for (;;) { LONG y = InterlockedIncrement(j->next) - 1; if (y >= j->H) break; (*j->fn)((int)y); } return 0; }
#endif
template <class F> static void ParallelRows(int H, F& fn) {
#ifdef _WIN32
    if (true) { wpool::Rows(H, [&](int y) { fn(y); }); return; }      // (6.93: the kept worker threads)
    SYSTEM_INFO si; GetSystemInfo(&si);
    int n = std::max(1, std::min(16, (int)si.dwNumberOfProcessors - 1));
    volatile LONG next = 0; RowJob<F> job{&fn, &next, H};
    std::vector<HANDLE> th;
    for (int i = 1; i < n; i++) { HANDLE h = CreateThread(NULL, 0, RowWork<F>, &job, 0, NULL); if (h) th.push_back(h); }
    RowWork<F>(&job);
    if (!th.empty()) WaitForMultipleObjects((DWORD)th.size(), th.data(), TRUE, INFINITE);
    for (HANDLE h : th) CloseHandle(h);
#else
    for (int y = 0; y < H; y++) fn(y);
#endif
}
static void Make(int p, wl::Image& im, float over = 0, bool clouds = true) {
    // 4.93: the weather - overcast (more and greyer clouds, a grey sky) by over 0 .. 1
    Pal P = pals[p];
    if (over > 0) {
        auto grey = [&](float* c, float k, float dim) { float l = (c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f) * dim; for (int i = 0; i < 3; i++) c[i] = c[i] + (l - c[i]) * k; };
        grey(P.zen, 0.85f * over, 1.0f - 0.25f * over); grey(P.hor, 0.8f * over, 1.0f - 0.2f * over);
        grey(P.top, 0.7f * over, 1.0f - 0.35f * over); grey(P.bot, 0.6f * over, 1.0f - 0.45f * over);
        P.cover -= 0.16f * over; P.stars *= 1.0f - over;
    }
    const int W = 2048, Hh = 1024; im.w = W; im.h = Hh; im.px.resize((size_t)W * Hh);   // (6.00: twice as sharp)
    auto row = [&](int y) {
        float el = 1.5707963f - (1.5707963f + 0.15f) * (y + 0.5f) / Hh, sel = sinf(el), cel = cosf(el);
        float t = std::max(0.0f, sel); float g = powf(1 - t, 3.0f);              // 0 overhead .. 1 at the horizon
        for (int x = 0; x < W; x++) {
            float az = 6.2831853f * (x + 0.5f) / W, dx = cel * cosf(az), dy = cel * sinf(az);
            float c[3]; for (int k = 0; k < 3; k++) c[k] = P.zen[k] + (P.hor[k] - P.zen[k]) * g;
            if (sel < 0) {                                                       // (6.14: below the horizon - the far ocean, darker downwards)
                // (6.17: the sea's own blue at the brightness of the hour - not the sky's hue, pink at dusk)
                const float br = p == 2 ? 1.0f : p == 0 ? 0.16f : 0.62f;
                const float oc[3] = {24 * br + P.hor[0] * 0.05f, 118 * br + P.hor[1] * 0.05f, 150 * br + P.hor[2] * 0.06f};   // (6.18: the far sea teal-blue, as the near one)
                float t2 = std::min(1.0f, -el / 0.03f), t3 = std::min(1.0f, -el / 0.15f);
                for (int k = 0; k < 3; k++) { float o = oc[k] * (1.0f - 0.25f * t3); c[k] = P.hor[k] + (o - P.hor[k]) * (0.2f + 0.8f * t2 * t2 * (3 - 2 * t2)); }   // (6.18: a soft haze where sea meets sky)
            }
            float cloudA = 0;
            if (clouds && sel > 0.005f) {
                // 6.00: a dramatic, Skyrim-like sky - big billowing heaps of cloud over most of it, bright silver-white
                // where the light comes through thin edges and tops, heavy blue-grey bellies, deep blue gaps between.
                // The cloud layer is a plane overhead seen in perspective; each point's light is worked out by how
                // much cloud lies between it and the light (a few steps towards it).
                float k = 1.0f / (sel + 0.06f), px = dx * k * 2.2f, py = dy * k * 2.2f;
                float wx = (Fbm(px * 0.35f, py * 0.35f, 3, 11) - 0.5f) * 1.4f, wy = (Fbm(px * 0.35f + 5.2f, py * 0.35f + 1.3f, 3, 23) - 0.5f) * 1.4f;
                float cover = P.cover + 0.08f;
                // 6.63: fluffy - cumulus heads as heaps of round puffs (cellular noise, three sizes) on the big
                //  masses, soft edges that thin out (no hard rim), and their light from how much cloud lies towards
                //  the sun (a short march): bright rounded tops, soft grey hollows between the puffs
                auto field = [&](float qx, float qy) {
                    float big = Fbm(qx * 0.42f, qy * 0.42f, 4, 51);                   // the masses
                    float p1 = Puffs(qx * 1.3f, qy * 1.3f, 37), p2 = Puffs(qx * 3.1f + 3.7f, qy * 3.1f - 1.9f, 43), p3 = Puffs(qx * 7.0f, qy * 7.0f, 47);
                    float wisp = Fbm(qx * 9.0f, qy * 9.0f, 2, 53);
                    return big * 0.42f + p1 * 0.26f + p2 * 0.19f + p3 * 0.11f + wisp * 0.02f;   // (6.70: more, rounder puffs, small ones round the edges)
                };
                float qx = px + wx, qy = py + wy;
                float n0 = field(qx, qy);
                float d0 = std::max(0.0f, std::min(1.0f, (n0 - cover) / 0.13f));   // (6.70: a soft but defined edge - each puff's outline round)
                d0 = d0 * d0 * (3 - 2 * d0);                                           // (soft, rounded edges)
                if (d0 > 0) {
                    const float Lx = 0.62f, Ly = 0.36f;
                    float tau = 0;                                                     // cloud towards the light
                    for (int k2 = 1; k2 <= 4; k2++) { float sx = qx + Lx * 0.07f * k2, sy = qy + Ly * 0.07f * k2; tau += std::max(0.0f, field(sx, sy) - cover); }
                    float trans = expf(-tau * 3.2f);                                   // light that gets through
                    float powder = 1.0f - expf(-std::max(0.0f, n0 - cover) * 14.0f);    // (thin edges not black)
                    // each puff a little dome: its side towards the sun bright, the far side and the gaps between soft grey
                    const float e = 0.025f;
                    float gx = (field(qx + e, qy) - n0) / e, gy = (field(qx, qy + e) - n0) / e;
                    float nxv = -gx * 0.85f, nyv = -gy * 0.85f, nl = sqrtf(nxv * nxv + nyv * nyv + 1.0f);   // (6.70: rounder domes)
                    float ndl = std::max(0.0f, (nxv * 0.62f + nyv * 0.36f + 0.70f) / nl);
                    float lit = 0.22f + 0.48f * ndl + 0.42f * trans * (0.6f + 0.4f * powder);
                    float edge = std::max(0.0f, 1.0f - d0 * 1.4f) * 0.45f * trans;     // (the silver lining round the puffs)
                    lit = std::max(0.0f, std::min(1.0f, lit + edge));
                    float fade = std::min(1.0f, sel * 9.0f + 0.15f);                    // (into the haze at the horizon)
                    cloudA = std::min(1.0f, d0 * 1.25f) * fade;
                    for (int q = 0; q < 3; q++) {
                        float shadow = P.bot[q] * 0.9f + P.zen[q] * 0.1f, light = P.top[q];   // (shadows with a touch of the sky's blue)
                        float cc = shadow + (light - shadow) * lit;
                        cc = cc + (P.hor[q] - cc) * g * 0.45f;                             // (far clouds hazier)
                        c[q] = c[q] + (cc - c[q]) * cloudA;
                    }
                }
            }
            if (P.stars > 0 && sel > 0.05f && cloudA < 0.5f) { float s = H2(x, y, 99); if (s > 0.9965f) { float b = (s - 0.9965f) / 0.0035f * 220 * P.stars * std::min(1.0f, sel * 4); for (int q = 0; q < 3; q++) c[q] = std::min(255.0f, c[q] + b); } }
            im.px[(size_t)y * W + x] = 0xFF000000u | (uint32_t)std::min(255.0f, c[0]) << 16 | (uint32_t)std::min(255.0f, c[1]) << 8 | (uint32_t)std::min(255.0f, c[2]);
        }
    };
    ParallelRows(Hh, row);      // (6.07: on every processor core - 18 s on one, the sky was missing all that time)
}
}  // namespace sky

// ---------------------------------------------------------------- 4.91: realistic water
// A deep blue-green with two scales of ripples (tileable), small bright crests; drifting as before (RTX Remix keeps the
// texture's movement - mark it "Animated Water" once in ALT+X: the picture is always the same, so RTX Remix remembers
// it). Without RTX the painted sky is mirrored in it (a cube map of the sky, by the reflection of the view).
static float WNoise(float x, float y, int per, int s) {                 // value noise repeating every per cells
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    auto h = [&](int a, int b) { a = ((a % per) + per) % per; b = ((b % per) + per) % per; return sky::H2(a, b, s); };
    float a = h(xi, yi), b = h(xi + 1, yi), c = h(xi, yi + 1), d = h(xi + 1, yi + 1);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
// 6.16: real water in RTX Remix - like shader-pack water: RTX Remix's own translucent material (refraction, its
// reflections by the angle - the sky and the shore mirrored at a glancing look, clear looking down - and the colour
// deepening with the depth of water the light goes through). RTX Remix gives a texture another material through a
// mod: rtx-remix\mods\MM6DX9Water\mod.usda, keyed by the texture's hash (XXH3 of its picture - the water's picture
// is always the same, so its hash is too). Written when it changes; RTX Remix reads mods when it starts: the first
// time, the game has to be started once more. [Display] RtxRealWater=0: not written (the mod removed).
// 6.33: an uncompressed 32-bit DDS with its mip levels (RTX Remix's mods take DDS textures)
static bool WriteDDS(const std::string& file, const std::vector<uint32_t>& px0, int N) {
    std::vector<std::vector<uint32_t>> lv; lv.push_back(px0);
    for (int n = N; n > 1; n /= 2) {
        const auto& a = lv.back(); int h = n / 2; std::vector<uint32_t> b((size_t)h * h);
        for (int y = 0; y < h; y++) for (int x = 0; x < h; x++) {
            uint32_t q[4] = {a[(size_t)(2 * y) * n + 2 * x], a[(size_t)(2 * y) * n + 2 * x + 1], a[(size_t)(2 * y + 1) * n + 2 * x], a[(size_t)(2 * y + 1) * n + 2 * x + 1]}, o = 0;
            for (int c = 0; c < 32; c += 8) { uint32_t sm = 0; for (uint32_t v : q) sm += (v >> c) & 255; o |= ((sm + 2) / 4) << c; }
            b[(size_t)y * h + x] = o;
        }
        lv.push_back(b);
    }
    uint32_t hd[32] = {};
    hd[0] = 0x20534444; hd[1] = 124; hd[2] = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000; hd[3] = N; hd[4] = N; hd[5] = N * 4; hd[7] = (uint32_t)lv.size();
    hd[19] = 32; hd[20] = 0x41; hd[22] = 32; hd[23] = 0x00FF0000; hd[24] = 0x0000FF00; hd[25] = 0x000000FF; hd[26] = 0xFF000000;
    hd[27] = 0x1000 | 0x400000 | 0x8;
    FILE* f = fopen(file.c_str(), "wb"); if (!f) return false;
    fwrite(hd, 4, 32, f); for (const auto& l : lv) fwrite(l.data(), 4, l.size(), f); fclose(f); return true;
}
// 6.33: the sea's surface for RTX Remix's translucent water: a normal map of many crossing wind ripples and swells
// (the light bends and glints off them as off a real sea) and a turquoise tint varying a little across it
static void OceanMaps(std::vector<uint32_t>& nrm, std::vector<uint32_t>& tint, int N) {
    std::vector<float> h((size_t)N * N, 0.0f);
    struct W { int kx, ky; float a, ph; }; std::vector<W> ws;
    for (int i = 0; i < 40; i++) {
        float ang = 0.5f + (sky::H2(i, 7, 9) - 0.5f) * 2.2f, f = 1.0f + i * 0.55f + sky::H2(i, 8, 9) * 2.0f;
        int kx = (int)lroundf(cosf(ang) * f), ky = (int)lroundf(sinf(ang) * f); if (!kx && !ky) kx = 1;
        ws.push_back({kx, ky, 1.0f / powf(1.0f + i * 0.3f, 1.3f), sky::H2(i, 9, 9) * 6.2831853f});
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N * 6.2831853f, v = y / (float)N * 6.2831853f, s = 0;
        for (const W& w : ws) { float p = sinf(w.kx * u + w.ky * v + w.ph) * 0.5f + 0.5f; s += (powf(p, 1.6f) - 0.4f) * w.a; }   // (sharper crests, wider troughs)
        s += (WNoise(x / (float)N * 16, y / (float)N * 16, 16, 301) - 0.5f) * 0.25f + (WNoise(x / (float)N * 48, y / (float)N * 48, 48, 302) - 0.5f) * 0.1f;
        h[(size_t)y * N + x] = s;
    }
    nrm.resize((size_t)N * N); tint.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        auto H = [&](int X, int Y) { return h[(size_t)((Y + N) % N) * N + (X + N) % N]; };
        float gx = (H(x + 1, y) - H(x - 1, y)) * 6.0f, gy = (H(x, y + 1) - H(x, y - 1)) * 6.0f, l = sqrtf(gx * gx + gy * gy + 1);
        float nx = -gx / l, ny = gy / l, nz = 1 / l;
        nrm[(size_t)y * N + x] = 0xFF000000u | (uint32_t)(nx * 127.5f + 127.5f) << 16 | (uint32_t)(ny * 127.5f + 127.5f) << 8 | (uint32_t)(nz * 127.5f + 127.5f);
        float c = WNoise(x / (float)N * 4, y / (float)N * 4, 4, 303), hh = H(x, y);
        float r = 0.26f + 0.06f * c + 0.03f * hh, g = 0.80f + 0.06f * c, b = 0.80f + 0.05f * c;
        auto B8 = [](float f) { return (uint32_t)std::max(0.0f, std::min(255.0f, f * 255.0f)); };
        tint[(size_t)y * N + x] = 0xFF000000u | B8(r) << 16 | B8(g) << 8 | B8(b);
    }
}
static void RemixWaterMod(uint64_t hash) {
    static bool done = false; if (done) return; done = true;
    const std::string dir = ExeDirPath() + "rtx-remix\\mods\\MM6DX9Water", file = dir + "\\mod.usda";
    if (GetPrivateProfileIntA("Display", "RtxRealWater", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) == 0) { DeleteFileA(file.c_str()); RemoveDirectoryA(dir.c_str()); return; }
    char h[24]; snprintf(h, sizeof h, "%016llX", (unsigned long long)hash);
    std::string usd =
        "#usda 1.0\n(\n    doc = \"MM6 DX9: the water as RTX Remix's translucent material\"\n    upAxis = \"Z\"\n)\n\n"
        "def Xform \"RootNode\"\n{\n    def Scope \"Looks\"\n    {\n"
        "        def Material \"mat_" + std::string(h) + "\"\n        {\n"
        "            def Shader \"Shader\"\n            {\n"
        "                uniform token info:implementationSource = \"sourceAsset\"\n"
        "                uniform asset info:mdl:sourceAsset = @AperturePBR_Translucent.mdl@\n"
        "                uniform token info:mdl:sourceAsset:subIdentifier = \"AperturePBR_Translucent\"\n"
        "                float inputs:ior_constant = 1.33\n"
        "                color3f inputs:transmittance_color = (0.30, 0.70, 0.78)\n"
        "                float inputs:transmittance_measurement_distance = 130\n"
        "                bool inputs:thin_walled = 0\n"
        "            }\n        }\n    }\n}\n";
    std::string old;
    if (FILE* f = fopen(file.c_str(), "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) old.append(b, n); fclose(f); }
    // (6.33: the sea's normal map and tint, next to it)
    bool texOk = true;
    if (old == usd && texOk) { Diag("RTX water: RTX Remix's translucent water material in place (mod MM6DX9Water, texture %s)", h); return; }
    CreateDirectoryA((ExeDirPath() + "rtx-remix").c_str(), NULL); CreateDirectoryA((ExeDirPath() + "rtx-remix\\mods").c_str(), NULL); CreateDirectoryA(dir.c_str(), NULL);
    (void)OceanMaps; (void)WriteDDS;   // (6.34: the textures not used - RTX Remix did not take them: the water lost its tint)
    if (FILE* f = fopen(file.c_str(), "wb")) { fwrite(usd.data(), 1, usd.size(), f); fclose(f);
        Diag("RTX water: RTX Remix's translucent water material written (rtx-remix\\mods\\MM6DX9Water\\mod.usda, texture %s) - start the game once more to see it", h); }
    else Diag("RTX water: could not write rtx-remix\\mods\\MM6DX9Water\\mod.usda (the game folder not writable?)");
}
// 6.13: the water as clear as in the Black Flag remake: nearly clear in the shallows (the bed in full colour under a
// light aqua tint and the ripples' light), bluer and less see-through with depth, deep blue out at sea. k: 0 shallow,
// 1 middling, 2 deep (by the water's depth over the bed)
static Tex* WaterTexK(int k) {
    char key[16]; snprintf(key, sizeof key, "w:clr7%d", k);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    std::vector<float> hgt((size_t)N * N);
    struct Wv { int kx, ky; float a, ph; };
    std::vector<Wv> wv;
    for (int i = 0; i < 28; i++) {
        float ang = 0.6f + (sky::H2(i, 1, 5) - 0.5f) * 1.8f, f = 1.5f + i * 0.45f + sky::H2(i, 2, 5) * 1.5f;
        wv.push_back({(int)lroundf(cosf(ang) * f), (int)lroundf(sinf(ang) * f), 1.0f / (1.0f + i * 0.35f), sky::H2(i, 3, 5) * 6.2831853f});
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N * 6.2831853f, v = y / (float)N * 6.2831853f, h = 0, n = 0;
        for (const Wv& w : wv) { float p = sinf(w.kx * u + w.ky * v + w.ph) * 0.5f + 0.5f; h += powf(p, 2.2f) * w.a; n += w.a; }
        hgt[(size_t)y * N + x] = h / n;
    }
    // (6.15: a clear tropical aqua - green-blue, not violet over the pink sand; the open sea a deep blue)
    const float base[7][4] = {{80, 215, 205, 40}, {52, 205, 200, 62}, {46, 192, 196, 230}, {46, 192, 196, 130}, {46, 192, 196, 172}, {46, 192, 196, 212}, {40, 196, 200, 58}};   // (6.31: 6 - the water's look over the translucent water, light)   // (6.29: 3 - 5 the sea near the eye, translucent, less so further out)   // r g b, see-through-ness (6.18: Caribbean turquoise)
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        auto H = [&](int X, int Y) { return hgt[(size_t)((Y + N) % N) * N + (X + N) % N]; };
        float h = H(x, y), gx = H(x + 1, y) - H(x - 1, y), gy = H(x, y + 1) - H(x, y - 1);
        float shade = std::max(0.0f, std::min(1.0f, 0.5f + (gx * 0.7f - gy * 0.7f) * 38.0f));
        float crest = std::max(0.0f, h - 0.6f) * 3.0f; crest *= crest; if (k >= 2) crest *= 0.3f;   // (6.28: fewer bright crests - they glinted)
        const float* B = base[std::max(0, std::min(6, k))];
        float r = B[0] * (0.85f + 0.3f * shade) + 160 * crest, g = B[1] * (0.85f + 0.3f * shade) + 110 * crest, b = B[2] * (0.88f + 0.24f * shade) + 70 * crest;
        float al = std::min(255.0f, B[3] + 26 * (1 - shade) + 110 * crest);
        im.px[(size_t)y * N + x] = (uint32_t)al << 24 | (uint32_t)std::min(255.0f, r) << 16 | (uint32_t)std::min(255.0f, g) << 8 | (uint32_t)std::min(255.0f, b);
    }
    // (7.17: RTX Remix's water material is now keyed to the one water surface's picture - WaterGradTexT)
    return Upload(key, im);
}
// 6.13: light playing on the sea bed - a soft web of bright lines (the waves focusing the sun), drifting
static Tex* CausticTex() {
    auto it = texCache.find("w:caus2"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 256; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N, v = y / (float)N;
        float wx = WNoise(u * 4, v * 4, 4, 81) * 0.35f, wy = WNoise(u * 4 + 3, v * 4 + 1, 4, 82) * 0.35f;
        // distance to the nearest of a jittered grid of points: the web between them (cells' edges)
        float px = (u + wx * 1.6f) * 6, py = (v + wy * 1.6f) * 6; int cx = (int)floorf(px), cy = (int)floorf(py);
        float d1 = 9, d2 = 9;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
            int gx = cx + i, gy = cy + j; int mx = ((gx % 6) + 6) % 6, my = ((gy % 6) + 6) % 6;
            float fx = gx + sky::H2(mx, my, 83), fy = gy + sky::H2(mx, my, 84), dd = sqrtf((px - fx) * (px - fx) + (py - fy) * (py - fy));
            if (dd < d1) { d2 = d1; d1 = dd; } else if (dd < d2) d2 = dd;
        }
        float e = d2 - d1, l = powf(std::max(0.0f, 1.0f - e * 7.0f), 4.0f);
        l *= 0.55f + 0.45f * WNoise(u * 8, v * 8, 8, 85);                 // (6.15: thinner, broken - no tiled web)
        float a = std::min(1.0f, l * 0.7f);
        im.px[(size_t)y * N + x] = (uint32_t)(a * 255) << 24 | 0x00E8FFF8u;
    }
    return Upload("w:caus2", im);
}
// 6.18: the distant islands' ground - green bush and grass with grey rock showing, sand at the water
static Tex* IslandTex() {
    auto it = texCache.find("w:isl2"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 256; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N, v = y / (float)N;
        float g = WNoise(u * 8, v * 8, 8, 131) * 0.6f + WNoise(u * 32, v * 32, 32, 132) * 0.4f, rk = WNoise(u * 5, v * 5, 5, 133);
        float r = 34 + 40 * g, gg = 92 + 58 * g, b = 30 + 20 * g;           // (6.19: lush tropical scrub and palms)
        if (rk > 0.70f) { float k = std::min(1.0f, (rk - 0.70f) * 5); r += (150 - r) * k * 0.7f; gg += (140 - gg) * k * 0.7f; b += (104 - b) * k * 0.7f; }
        im.px[(size_t)y * N + x] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)gg << 8 | (uint32_t)b;
    }
    return Upload("w:isl2", im);
}
// 6.19: the cays' white-gold sand
static Tex* BeachTex() {
    auto it = texCache.find("w:bch"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 128; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float g = WNoise(x / 16.0f, y / 16.0f, 8, 141) * 0.6f + WNoise(x / 4.0f, y / 4.0f, 32, 142) * 0.4f;
        float r = 222 + 26 * g, gg = 206 + 24 * g, b = 168 + 22 * g;
        im.px[(size_t)y * N + x] = 0xFF000000u | (uint32_t)std::min(255.0f, r) << 16 | (uint32_t)std::min(255.0f, gg) << 8 | (uint32_t)std::min(255.0f, b);
    }
    return Upload("w:bch", im);
}
// 6.19: the reef's shallow water: bright clear turquoise next to the sand, fading into the sea (along u)
static Tex* ReefTex() {
    auto it = texCache.find("w:reef"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = 256; im.h = 4; im.px.resize((size_t)im.w * im.h);
    for (int x = 0; x < im.w; x++) {
        float t = (x + 0.5f) / im.w, a = 1.0f - t; a = a * a * (3 - 2 * a) * 0.92f;
        float r = 120 - 60 * t, g = 236 - 40 * t, b = 220 - 20 * t;
        for (int y = 0; y < im.h; y++) im.px[(size_t)y * im.w + x] = (uint32_t)(a * 255) << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    return Upload("w:reef", im);
}
// 6.35: the sea's surface in RTX - one translucent water whose colour and clearness go by the depth under it and
// the distance from the eye (v): clear aqua over the sandy shallows, turquoise, then deep ocean blue and no longer
// see-through over deep water and far off - as a real tropical sea looks
static Tex* SeaSurfTex() {
    auto it = texCache.find("w:surf4"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = 4; im.h = 256; im.px.resize((size_t)im.w * im.h);
    const float key[5][5] = {{0.00f, 125, 228, 212}, {0.10f, 70, 210, 206}, {0.30f, 34, 170, 198}, {0.60f, 16, 108, 170}, {1.00f, 8, 52, 118}};   // (6.38: over 0 - 900 deep)
    for (int y = 0; y < im.h; y++) {
        float t = (y + 0.5f) / im.h; int k = 0; while (k < 3 && t > key[k + 1][0]) k++;
        float f = (t - key[k][0]) / (key[k + 1][0] - key[k][0]); f = std::max(0.0f, std::min(1.0f, f));
        float r = key[k][1] + (key[k + 1][1] - key[k][1]) * f, g = key[k][2] + (key[k + 1][2] - key[k][2]) * f, b = key[k][3] + (key[k + 1][3] - key[k][3]) * f;
        float a = 0.50f + 0.38f * std::min(1.0f, t / 0.4f);   // (6.41: at least half covered - over the shallows seen from afar the bed showed through as bare ground)                     // (clear in the shallows, still a little see-through when deep - 6.37)
        for (int x = 0; x < im.w; x++) im.px[(size_t)y * im.w + x] = (uint32_t)(a * 255) << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    return Upload("w:surf4", im);
}
// 6.17: the depth's colour - a sheet just under the water's surface, see-through over the shallows and a deep blue
// where the water is deep; its texture is picked by the depth at each corner (v), so it blends smoothly across the
// bay (RTX Remix leaves out the corners' own colours, which did that before)
static Tex* DepthTintTex() {
    auto it = texCache.find("w:dtint4"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = 4; im.h = 256; im.px.resize((size_t)im.w * im.h);
    for (int y = 0; y < im.h; y++) {
        float t = (y + 0.5f) / im.h, a = t < 0.06f ? 0 : std::min(1.0f, (t - 0.06f) / 0.6f); a = a * a * (3 - 2 * a) * 0.84f;   // (6.21: mostly solid)
        float r = 48 - 26 * t, g = 196 - 56 * t, b = 192 - 14 * t;          // (6.21: bright Bahamas turquoise, then teal-blue)
        for (int x = 0; x < im.w; x++) im.px[(size_t)y * im.w + x] = (uint32_t)(a * 255) << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    return Upload("w:dtint4", im);
}
// 7.00: Direct3D 9 (not RTX): the water as RTX mode shows it - a bright, milky Caribbean turquoise, clear enough for
//  the sandy bed to show through, light ripples and soft white crests - instead of 6.12's deep blue under a strong
//  sky mirror. [Display] Dx9WaterLook = 0: the old blue water.
// 7.01: the water without reflections or glints of any kind, and without the "water life" extras (fish schools, sea
//  grass and shells cards, their faint shapes on the surface, the bright web of light on the bed). [Display]
//  WaterReflections = 1 / WaterLife = 1 bring them back.
static bool WaterReflOn() { return false; }                  // (7.04: no reflections, ever)
static bool WaterLifeOn() { return false; }                  // (7.04: the water-life extras are gone)
// 7.02: all water alike - the clear teal of the rivers in the sea too (the sea went dark navy with depth: a dark band
//  out from the shore). [Display] WaterDepthTint = 1: darker with depth as before.
static bool WaterDepthTintOn() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "WaterDepthTint", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0; return v == 1; }
// 7.03: all water one thing - the whole sea, every bay, lake and river one flat surface in one piece, with one
//  texture laid over all of it (a slightly darker, greener teal, see-through, one picture spread over 8 x 8 tiles so it
//  does not show as tiles), no waves, no rising and falling at the shore, no foam strip; before, the water was drawn in
//  pieces (near rings, far blocks, depth bands) that showed as patches. [Display] WaterOnePiece = 0: the old water.
static bool OneWaterOn() { return true; }                     // (7.04: always - the older water is gone)
static Tex* OneWaterTex() {
    auto it = texCache.find("w:one1"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N, v = y / (float)N;
        // (very soft, large cloudy shading only - no ripples, nothing that reads as waves)
        float n = 0.55f * sinf(6.2831853f * (u + 0.3f * sinf(6.2831853f * v))) + 0.45f * sinf(6.2831853f * (2 * v + 0.25f * sinf(6.2831853f * 2 * u)));
        n = n * 0.5f + 0.5f;
        float r = 46 + 10 * n, g = 150 + 14 * n, b = 132 + 12 * n, a = 168 + 10 * n;
        im.px[(size_t)y * N + x] = (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    return Upload("w:one1", im);
}
static int Dx9WaterLook() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "Dx9WaterLook", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0; return v; }
static Tex* WaterTexTurq() {
    auto it = texCache.find(WaterReflOn() ? "w:turq2" : "w:turq2m");
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    std::vector<float> hgt((size_t)N * N);
    struct Wv { int kx, ky; float a, ph; };
    std::vector<Wv> wv;
    for (int i = 0; i < 28; i++) {
        float ang = 0.6f + (sky::H2(i, 1, 5) - 0.5f) * 1.8f, f = 1.5f + i * 0.45f + sky::H2(i, 2, 5) * 1.5f;
        wv.push_back({(int)lroundf(cosf(ang) * f), (int)lroundf(sinf(ang) * f), 1.0f / (1.0f + i * 0.35f), sky::H2(i, 3, 5) * 6.2831853f});
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N * 6.2831853f, v = y / (float)N * 6.2831853f, h = 0, n = 0;
        for (const Wv& w : wv) { float p = sinf(w.kx * u + w.ky * v + w.ph) * 0.5f + 0.5f; h += powf(p, 2.2f) * w.a; n += w.a; }
        hgt[(size_t)y * N + x] = h / n;
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        auto H = [&](int X, int Y) { return hgt[(size_t)((Y + N) % N) * N + (X + N) % N]; };
        float h = H(x, y), gx = H(x + 1, y) - H(x - 1, y), gy = H(x, y + 1) - H(x, y - 1);
        float shade = std::max(0.0f, std::min(1.0f, 0.5f + (gx * 0.7f - gy * 0.7f) * 38.0f));
        float crest = std::max(0.0f, h - 0.62f) * 3.0f; crest *= crest; if (!WaterReflOn()) crest *= 0.35f;   // (7.01: no bright glinting crests)
        float r = 58 + 34 * shade + 120 * crest, g = 184 + 30 * shade + 40 * crest, b = 168 + 24 * shade + 40 * crest;   // (7.02: the rivers' teal)
        float al = std::min(235.0f, 132 + 40 * (1 - shade) + 90 * crest);   // (milky, the bed showing through)
        im.px[(size_t)y * N + x] = (uint32_t)al << 24 | (uint32_t)std::min(255.0f, r) << 16 | (uint32_t)std::min(255.0f, g) << 8 | (uint32_t)std::min(255.0f, b);
    }
    return Upload(WaterReflOn() ? "w:turq2" : "w:turq2m", im);
}
static Tex* WaterTex() {
    if (!drawLit && Dx9WaterLook()) { Tex* t = WaterTexTurq(); if (t) return t; }
    auto it = texCache.find("w:real8");
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    std::vector<float> hgt((size_t)N * N);
    // waves: a sum of sine waves with whole-number wave vectors (so the picture repeats seamlessly), sharpened crests
    struct Wv { int kx, ky; float a, ph; };
    std::vector<Wv> wv;
    for (int i = 0; i < 28; i++) {
        float ang = 0.6f + (sky::H2(i, 1, 5) - 0.5f) * 1.8f, f = 1.5f + i * 0.45f + sky::H2(i, 2, 5) * 1.5f;   // mostly one way: wind
        wv.push_back({(int)lroundf(cosf(ang) * f), (int)lroundf(sinf(ang) * f), 1.0f / (1.0f + i * 0.35f), sky::H2(i, 3, 5) * 6.2831853f});
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N * 6.2831853f, v = y / (float)N * 6.2831853f, h = 0, n = 0;
        for (const Wv& w : wv) { float p = sinf(w.kx * u + w.ky * v + w.ph) * 0.5f + 0.5f; h += powf(p, 2.2f) * w.a; n += w.a; }
        hgt[(size_t)y * N + x] = h / n;
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        auto H = [&](int X, int Y) { return hgt[(size_t)((Y + N) % N) * N + (X + N) % N]; };
        float h = H(x, y), gx = H(x + 1, y) - H(x - 1, y), gy = H(x, y + 1) - H(x, y - 1);
        float shade = 0.5f + (gx * 0.7f - gy * 0.7f) * 38.0f;                         // lit from one side: ripples
        shade = std::max(0.0f, std::min(1.0f, shade));
        float crest = std::max(0.0f, h - 0.58f) * 3.0f; crest *= crest;
        // (4.93: clear - a light teal, partly see-through: the bed shows through it, the crests and the slopes facing away
        //  more solid)
        // (5.38: Black Flag's Caribbean water - bright turquoise, very clear (the sand shows), sparkling crests)
        // (6.12: bluer - Black Flag's open-water blue, still clear enough to see the bed in the shallows)
        float r = 6 + 30 * shade + 150 * crest, g = 92 + 52 * shade + 120 * crest, b = 156 + 64 * shade + 90 * crest;
        float al = std::min(255.0f, 98 + 52 * (1 - shade) + 140 * crest);
        im.px[(size_t)y * N + x] = (uint32_t)al << 24 | (uint32_t)std::min(255.0f, r) << 16 | (uint32_t)std::min(255.0f, g) << 8 | (uint32_t)std::min(255.0f, b);
    }
    return Upload("w:real8", im);
}
// 5.06: the water's surface pattern - light ripples (near white, a touch of cyan), coloured by the depth per vertex
static Tex* RippleTex() {
    auto it = texCache.find("w:rip");
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 256; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    std::vector<float> hgt2((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N * 6.2831853f, v = y / (float)N * 6.2831853f, h = 0, n = 0;
        for (int i = 0; i < 18; i++) {
            float ang = 0.5f + (sky::H2(i, 1, 9) - 0.5f) * 2.6f, f = 2.0f + i * 0.7f;
            int kx = (int)lroundf(cosf(ang) * f), ky = (int)lroundf(sinf(ang) * f); float a = 1.0f / (1.0f + i * 0.3f);
            float p = sinf(kx * u + ky * v + sky::H2(i, 3, 9) * 6.28f) * 0.5f + 0.5f; h += powf(p, 2.0f) * a; n += a;
        }
        hgt2[(size_t)y * N + x] = h / n;
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        auto H = [&](int X, int Y) { return hgt2[(size_t)((Y + N) % N) * N + (X + N) % N]; };
        float gx = H(x + 1, y) - H(x - 1, y), gy = H(x, y + 1) - H(x, y - 1), h = H(x, y);
        float sh = std::max(0.0f, std::min(1.0f, 0.55f + (gx - gy) * 12.0f));
        float crest = std::max(0.0f, h - 0.6f) * 2.5f;
        float k = 0.80f + 0.18f * sh + 0.25f * crest * crest;
        im.px[(size_t)y * N + x] = 0xFF000000u | (uint32_t)std::min(255.0f, 235 * k) << 16 | (uint32_t)std::min(255.0f, 248 * k) << 8 | (uint32_t)std::min(255.0f, 252 * k);
    }
    return Upload("w:rip", im);
}
// the bed under clear water: sand with pebbles, a green tint, soft light ripples (caustics) over it
static Tex* SeabedTex() {
    // 5.41: a sea floor - fine, speckled sand in wind-blown ripples, lighter and darker drifts of it, dark patches of sea
    // grass and algae, scattered shell grit and pebbles, and only a faint, soft play of light (5.38's caustic web looked
    // like tiles / cracked mud). 512 texels over 600 units, repeating seamlessly.
    // (5.42: half the way towards the map's own shore ground colour - the bed looks like the game's ground going under)
    char key[24]; snprintf(key, sizeof key, "w:bed5:%06x", (unsigned)bedTint);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    float tr = 216, tg = 202, tb = 166;
    if (bedTint) { float r0 = (bedTint >> 16) & 255, g0 = (bedTint >> 8) & 255, b0 = bedTint & 255, l0 = std::max(1.0f, (r0 + g0 + b0) / 3), k0 = 195.0f / l0;   // (its hue, at the sand's brightness)
        tr = tr * 0.45f + std::min(255.0f, r0 * k0) * 0.55f; tg = tg * 0.45f + std::min(255.0f, g0 * k0) * 0.55f; tb = tb * 0.45f + std::min(255.0f, b0 * k0) * 0.55f; }
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N, v = y / (float)N;
        float low = WNoise(u * 3, v * 3, 3, 31) * 0.6f + WNoise(u * 6, v * 6, 6, 32) * 0.4f;                 // (drifts, patches)
        float mid = WNoise(u * 24, v * 24, 24, 33) * 0.6f + WNoise(u * 48, v * 48, 48, 34) * 0.4f;
        float grain = WNoise(u * 256, v * 256, 256, 35);                                                         // (speckle)
        float warp = WNoise(u * 3, v * 3, 3, 36) * 2.2f + WNoise(u * 9, v * 9, 9, 42) * 0.7f;
        float rip = sinf((u * 14 + v * 5 + warp) * 6.2831853f); rip = rip * 0.5f + 0.5f; rip *= 0.4f + 0.6f * WNoise(u * 6, v * 6, 6, 43);   // (ripples, broken up)
        float grass = std::max(0.0f, std::min(1.0f, (WNoise(u * 4, v * 4, 4, 37) * 0.55f + WNoise(u * 16, v * 16, 16, 38) * 0.28f + WNoise(u * 64, v * 64, 64, 45) * 0.17f - 0.64f) * 6.0f));
        grass *= 0.65f + 0.35f * WNoise(u * 180, v * 60, 180, 46);                     // (blades)
        float grit = WNoise(u * 128, v * 128, 128, 39) * 0.7f + WNoise(u * 256, v * 256, 256, 44) * 0.3f; grit = grit > 0.78f ? std::min(1.0f, (grit - 0.78f) * 7.0f) : 0;   // (shell grit, pebbles)
        float light = (sinf((u * 4 + WNoise(u * 4, v * 4, 4, 40) * 0.6f) * 6.2831853f) * sinf((v * 4 + WNoise(u * 4, v * 4, 4, 41) * 0.6f) * 6.2831853f)) * 0.5f + 0.5f;
        float k = 0.82f + 0.12f * (low - 0.5f) * 2 + 0.07f * mid + 0.06f * grain + 0.05f * rip + 0.04f * light;
        float r = tr * k, g = tg * k, b = tb * k;
        r += (68 - r) * grass * 0.75f; g += (92 - g) * grass * 0.75f; b += (60 - b) * grass * 0.75f;            // (sea grass)
        float gk = grit * (mid > 0.5f ? 1.0f : -0.6f); r += 40 * gk; g += 36 * gk; b += 30 * gk;                  // (light shell bits, dark pebbles)
        im.px[(size_t)y * N + x] = 0xFF000000u | (uint32_t)std::max(0.0f, std::min(255.0f, r)) << 16 | (uint32_t)std::max(0.0f, std::min(255.0f, g)) << 8 | (uint32_t)std::max(0.0f, std::min(255.0f, b));
    }
    return Upload(key, im);
}
static void SkyColorAt(float el, float out[3]);
static Tex* SkyFixedTex(int which); static Tex* SkyCloudTinted(int which, int r, int g, int b);
static IDirect3DCubeTexture9* cubes[2] = {}; static IDirect3DDevice9* cubeDev[2] = {}; static int cubePal[2] = {-1, -1};
static wl::Image cubeSrc; static int cubeSrcPal = -1;
static wl::Image skyLast; static int skyLastId = -1;                    // 4.93: the last painted sky made (for the mirror)
static IDirect3DCubeTexture9* SkyCube(IDirect3DDevice9* d, int pal) {
    int slot = d == cubeDev[0] ? 0 : d == cubeDev[1] ? 1 : !cubeDev[0] ? 0 : !cubeDev[1] ? 1 : 0;
    if (cubes[slot] && cubeDev[slot] == d && cubePal[slot] == pal) return cubes[slot];
    if (cubes[slot]) { cubes[slot]->Release(); cubes[slot] = nullptr; }
    // (5.09: the sky's colours by height, as the painted dome has them - no big picture kept for it)
    if (cubeSrcPal != pal) {
        cubeSrc.w = 4; cubeSrc.h = 64; cubeSrc.px.assign(4 * 64, 0);
        for (int y = 0; y < 64; y++) { float el = 1.5707963f - (1.5707963f + 0.15f) * (y + 0.5f) / 64; float c3[3]; SkyColorAt(std::max(0.0f, el), c3);
            for (int x = 0; x < 4; x++) cubeSrc.px[(size_t)y * 4 + x] = 0xFF000000u | (uint32_t)std::min(255.0f, c3[0]) << 16 | (uint32_t)std::min(255.0f, c3[1]) << 8 | (uint32_t)std::min(255.0f, c3[2]); }
        cubeSrcPal = pal;
    }
    wl::Image& im = cubeSrc;
    IDirect3DCubeTexture9*& skyCube = cubes[slot];
    const int N = 128;
    if (FAILED(d->CreateCubeTexture(N, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &skyCube, NULL))) { skyCube = nullptr; cubeDev[slot] = nullptr; return nullptr; }
    for (int f = 0; f < 6; f++) {
        D3DLOCKED_RECT lr; if (FAILED(skyCube->LockRect((D3DCUBEMAP_FACES)f, 0, &lr, NULL, 0))) continue;
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            float s = 2 * (x + 0.5f) / N - 1, t = 2 * (y + 0.5f) / N - 1, dx, dy, dz;
            switch (f) { case 0: dx = 1; dy = -t; dz = -s; break; case 1: dx = -1; dy = -t; dz = s; break; case 2: dx = s; dy = 1; dz = t; break;
                         case 3: dx = s; dy = -1; dz = -t; break; case 4: dx = s; dy = -t; dz = 1; break; default: dx = -s; dy = -t; dz = -1; }
            // cube space (y up) -> the world (z up): world x = dx, world y = dz, world z = dy
            float wx = dx, wy = dz, wz = dy, l = sqrtf(wx * wx + wy * wy + wz * wz); wx /= l; wy /= l; wz /= l;
            float el = asinf(std::max(-1.0f, std::min(1.0f, wz))), az = atan2f(wy, wx); if (az < 0) az += 6.2831853f;
            int u = std::min(im.w - 1, (int)(az / 6.2831853f * im.w)), v = (int)((1.5707963f - std::max(el, -0.15f)) / (1.5707963f + 0.15f) * im.h);
            v = std::max(0, std::min(im.h - 1, v));
            ((uint32_t*)((uint8_t*)lr.pBits + (size_t)y * lr.Pitch))[x] = im.px[(size_t)v * im.w + u];
        }
        skyCube->UnlockRect((D3DCUBEMAP_FACES)f, 0);
    }
    cubeDev[slot] = d; cubePal[slot] = pal;
    return skyCube;
}
static void SkyCubeRelease() { for (int i = 0; i < 2; i++) if (cubeDev[i] == texDev) { if (cubes[i]) GWREL(cubes[i]); cubes[i] = nullptr; cubeDev[i] = nullptr; cubePal[i] = -1; } }
static void SkyCubeReleaseFor(IDirect3DDevice9* d) { for (int i = 0; i < 2; i++) if (d && cubeDev[i] == d) { if (cubes[i]) GWREL(cubes[i]); cubes[i] = nullptr; cubeDev[i] = nullptr; cubePal[i] = -1; } }
static int SkyPal() { int64_t gt = Rd<int64_t>(0x908D08); int hr = (int)((gt / 256 / 60) % 24); return hr < 5 || hr >= 21 ? 0 : hr < 8 ? 1 : hr < 18 ? 2 : 3; }
// 4.93: the painted skies are made on a worker thread (a sky by time of day x weather: clear, cloudy, overcast) -
// the last one made is shown meanwhile; the last picture is kept for the water's mirror (SkyCube)
static CRITICAL_SECTION skyCs; static bool skyCsInit = false;
static volatile LONG skyBusy = 0; static int skyDoneId = -1; static wl::Image skyDone;
static DWORD WINAPI SkyWorker(LPVOID p) {
    int id = (int)(intptr_t)p; wl::Image im; DWORD t0 = GetTickCount();
    sky::Make(id % 4, im, ((id % 100) / 4) * 0.5f, id < 100);   // (5.08: 100+: the sky alone, the clouds drawn moving over it)
    EnterCriticalSection(&skyCs); skyDone.px.swap(im.px); skyDone.w = im.w; skyDone.h = im.h; skyDoneId = id; LeaveCriticalSection(&skyCs);
    Diag("GPU world: painted sky %d (weather %d) made in %lu ms", id % 4, id / 4, (unsigned long)(GetTickCount() - t0));
    InterlockedExchange(&skyBusy, 0);
    return 0;
}
static Tex* SkyTex(int id) {
    if (!skyCsInit) { InitializeCriticalSection(&skyCs); skyCsInit = true; }
    char key[16]; snprintf(key, sizeof key, "sky:%d", id);
    auto it = texCache.find(key);
    if (it != texCache.end() && it->second.ok) return &it->second;
    bool have = false; wl::Image im;
    EnterCriticalSection(&skyCs);
    if (skyDoneId == id) { im.px.swap(skyDone.px); im.w = skyDone.w; im.h = skyDone.h; skyDoneId = -1; have = true; }
    LeaveCriticalSection(&skyCs);
    if (have) { Tex* t = Upload(key, im); skyLast = im; skyLastId = id; return t && t->ok ? t : nullptr; }
    if (InterlockedCompareExchange(&skyBusy, 1, 0) == 0) {
        HANDLE h = CreateThread(NULL, 0, SkyWorker, (LPVOID)(intptr_t)id, 0, NULL);
        if (h) CloseHandle(h); else InterlockedExchange(&skyBusy, 0);
    }
    return nullptr;
}
// ---------------------------------------------------------------- 4.93: the weather
// The enhancer's weather decides when it rains, storms or snows (and plays the rain and thunder); everything seen of
// it is drawn here, in the 3D world (RTX Remix sees it): an overcast sky, a dimmer sun, fog, rain streaks falling and
// slanting in the wind, snow, sand storms, lightning lighting the whole world. The enhancer's own picture of it is
// left out of the frame (Keyed32).
namespace wx {
struct St { float cloud = 0, rain = 0, storm = 0; int mode = 0; bool roof = false, flash = false; } cur;
static float flashK = 0;
static void Update() {
    float c = 0, r = 0, s = 0; int m = 0; bool roof = false, fl = false;
    if (!(g_cfg.realWeather && Gfx_Weather(c, r, s, m, roof, fl))) { c = r = s = 0; m = 0; roof = false; fl = false; }
    static LARGE_INTEGER qf, ql; LARGE_INTEGER qn; QueryPerformanceCounter(&qn); if (!qf.QuadPart) QueryPerformanceFrequency(&qf);
    float dt = ql.QuadPart ? (float)((double)(qn.QuadPart - ql.QuadPart) / qf.QuadPart) : 1.0f; ql = qn;
    if (dt > 1) dt = 1;
    float k = 1.0f - expf(-dt / 2.5f);                                // (changes ease in over a few seconds)
    cur.cloud += (c - cur.cloud) * k; cur.rain += (r - cur.rain) * k; cur.storm += (s - cur.storm) * k;
    cur.mode = m; cur.roof = roof;
    flashK = fl ? 1.0f : flashK * expf(-dt / 0.12f);
}
static bool Snow() { return cur.mode == 5 || cur.mode == 6; }
static bool Sand() { return cur.mode == 7; }
}  // namespace wx
static int SkyWeatherId(int pal) { float c = wx::cur.cloud; int q = c < 0.3f ? 0 : c < 0.7f ? 1 : 2; return pal + 4 * q; }
// ---------------------------------------------------------------- 5.08: the sky's moving layers
// Over the sky dome: a sun (a bright disc in a soft glow, by the game's clock), the moon at night (a pale disc with its
// darker seas), and a layer of clouds drifting with the wind - scattered fair-weather clouds when it is clear, more and
// greyer when cloudy, a low dark ceiling in rain and storm, all moving across the sky. Drawn in the sky's own pass (RTX
// Remix: part of its sky).
static Tex* CloudTex(int p, int q) {
    char key[24]; snprintf(key, sizeof key, "cl:%d:%d", p, q);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const sky::Pal& P = sky::pals[p];
    const float covers[4] = {0.56f, 0.44f, 0.30f, 0.22f};                   // clear, cloudy, overcast, storm
    float cover = covers[std::max(0, std::min(3, q))];
    float dim = q >= 3 ? 0.45f : q == 2 ? 0.65f : q == 1 ? 0.85f : 1.0f, grey = q >= 2 ? 0.75f : q == 1 ? 0.35f : 0.0f;
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    auto fbm = [&](float x, float y, int s) { float v = 0, a = 0.5f, n = 0; int per = 8; for (int o = 0; o < 6; o++) { v += WNoise(x * per / 8.0f, y * per / 8.0f, per, s + o) * a; n += a; a *= 0.5f; per *= 2; } return v / n; };
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N * 8, v = y / (float)N * 8;
        float n = fbm(u, v, 41 + q), n2 = fbm(u + 0.15f, v + 0.1f, 41 + q);
        float dns = std::max(0.0f, std::min(1.0f, (n - cover) / 0.18f));
        float lit = std::max(0.0f, std::min(1.0f, 0.62f + (n2 - n) * 4.0f - std::max(0.0f, n - cover - 0.15f) * 1.5f));
        float c[3];
        for (int k = 0; k < 3; k++) {
            float top = P.top[k], bot = P.bot[k], l = (top * 0.3f + bot * 0.7f);
            top += (l - top) * grey; bot += (l * 0.8f - bot) * grey;
            c[k] = (bot + (top - bot) * lit) * dim;
        }
        uint32_t a = (uint32_t)(dns * (q >= 2 ? 250 : 235));
        im.px[(size_t)y * N + x] = a << 24 | (uint32_t)std::min(255.0f, c[0]) << 16 | (uint32_t)std::min(255.0f, c[1]) << 8 | (uint32_t)std::min(255.0f, c[2]);
    }
    return Upload(key, im);
}
static Tex* SunTex(bool moon) {
    const char* key = moon ? "sky:moon" : "sky:sun";
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 128; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float dx = (x + 0.5f - N / 2) / (N / 2), dy = (y + 0.5f - N / 2) / (N / 2), r = sqrtf(dx * dx + dy * dy);
        uint32_t c;
        if (!moon) {                                                         // the disc (a quarter across) in its glow
            float disc = r < 0.22f ? 1.0f : r < 0.26f ? (0.26f - r) / 0.04f : 0, glow = powf(std::max(0.0f, 1 - r), 3.0f) * 0.55f;
            float a = std::min(1.0f, disc + glow);
            c = (uint32_t)(a * 255) << 24 | 0xFFF4D8;
        } else {                                                             // a pale disc with darker seas, a faint halo
            float disc = r < 0.42f ? 1.0f : r < 0.46f ? (0.46f - r) / 0.04f : 0, halo = powf(std::max(0.0f, 1 - r), 4.0f) * 0.25f;
            float sea = sky::VNoise(dx * 4 + 7, dy * 4 + 3, 5) * 0.6f + sky::VNoise(dx * 9, dy * 9, 6) * 0.4f;
            float k = disc > 0 ? 0.78f + 0.22f * (sea > 0.55f ? 0.55f : 1.0f) : 0.8f;
            float a = std::min(1.0f, disc + halo);
            c = (uint32_t)(a * 255) << 24 | (uint32_t)(232 * k) << 16 | (uint32_t)(236 * k) << 8 | (uint32_t)(246 * k);
        }
        im.px[(size_t)y * N + x] = c;
    }
    return Upload(key, im);
}
// 6.08: the sun and the moon for the dome in the world: added on (RTX Remix: light of their own), so their colour is
// premultiplied by their see-through-ness - round, no square of their surroundings round them
static Tex* SunTexAdd(bool moon) {
    const char* key = moon ? "skya:moon" : "skya:sun";
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    Tex* src = SunTex(moon); (void)src;
    const int N = 128; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float dx = (x + 0.5f - N / 2) / (N / 2), dy = (y + 0.5f - N / 2) / (N / 2), r = sqrtf(dx * dx + dy * dy);
        float a, cr, cg, cb;
        if (!moon) { float disc = r < 0.22f ? 1.0f : r < 0.26f ? (0.26f - r) / 0.04f : 0, glow = powf(std::max(0.0f, 1 - r), 3.0f) * 0.45f; a = std::min(1.0f, disc + glow); cr = 255; cg = 244; cb = 216; }
        else { float disc = r < 0.42f ? 1.0f : r < 0.46f ? (0.46f - r) / 0.04f : 0, halo = powf(std::max(0.0f, 1 - r), 4.0f) * 0.18f;
               float sea = sky::VNoise(dx * 4 + 7, dy * 4 + 3, 5) * 0.6f + sky::VNoise(dx * 9, dy * 9, 6) * 0.4f;
               float k = disc > 0 ? 0.78f + 0.22f * (sea > 0.55f ? 0.55f : 1.0f) : 0.8f; a = std::min(1.0f, disc + halo); cr = 232 * k; cg = 236 * k; cb = 246 * k; }
        if (r >= 0.98f) a = 0;                                               // (nothing at all at the square's edge)
        im.px[(size_t)y * N + x] = 0xFF000000u | (uint32_t)(cr * a) << 16 | (uint32_t)(cg * a) << 8 | (uint32_t)(cb * a);
    }
    return Upload(key, im);
}
// 5.13: the sky is always the frame's first SKY_DRAWS draw calls (rtx.skyDrawcallIdThreshold, besides the depth range
// rtx.skyMinZThreshold): what is not shown (stars by day, the moon below the horizon...) is drawn as a see-through patch
static const int SKY_DRAWS = 5; static int skyDrawN = 0;
static Tex* SkyNoneTex() {
    auto it = texCache.find("skyf:none"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = im.h = 4; im.px.assign(16, 0x00000000u); return Upload("skyf:none", im);
}
static void SkyPad(IDirect3DDevice9* d) {                                  // (identity matrices or the sky's: a patch straight down)
    Tex* t = SkyNoneTex(); if (!t) return;
    struct PV { float x, y, z; D3DCOLOR c; float u, v; };
    PV q[3] = {{-10, -10, -50000, 0, 0, 0}, {10, -10, -50000, 0, 1, 0}, {0, 10, -50000, 0, 0, 1}};
    DWORD ab; d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1); d->SetTexture(0, t->t);
    while (skyDrawN < SKY_DRAWS) { PerfUP(d, D3DPT_TRIANGLELIST, 1, q, sizeof(PV)); skyDrawN++; }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab);
}
static bool skyPaintedNow = false;                                   // 5.47: the painted sky (with its clouds) is on the dome
static void DrawSkyLayers(IDirect3DDevice9* d) {
    int64_t gt = Rd<int64_t>(0x908D08);
    float hour = (float)((gt / 256) % (24 * 60)) / 60.0f;
    int p = hour < 5 || hour >= 21 ? 0 : hour < 8 ? 1 : hour < 18 ? 2 : 3;
    float c = wx::cur.cloud, st = wx::cur.storm;
    int q = c < 0.3f ? 0 : c < 0.7f ? 1 : st > 0.5f ? 3 : 2;
    const float R = 55000.0f;
    struct CV { float x, y, z; D3DCOLOR c; float u, v; };
    DWORD ab, sb, db; d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    // the sun / the moon: a billboard far out in their direction (the sun's path as the lighting's)
    auto body = [&](bool moon, float sx, float sy, float sz, float size, float fade) {
        Tex* t = SunTex(moon); if (!t || fade <= 0.01f) return;
        float l = sqrtf(sx * sx + sy * sy + sz * sz); sx /= l; sy /= l; sz /= l;
        float ux = -sy, uy = sx, uz = 0, ul = sqrtf(ux * ux + uy * uy) + 1e-4f; ux /= ul; uy /= ul;   // across
        float vx = uy * sz - uz * sy, vy = uz * sx - ux * sz, vz = ux * sy - uy * sx;                  // up
        float cx = sx * R, cy = sy * R, cz = sz * R, h = size * R;
        D3DCOLOR col = D3DCOLOR_ARGB((int)(255 * fade), 255, 255, 255);
        CV q4[4] = {{cx - ux * h + vx * h, cy - uy * h + vy * h, cz - uz * h + vz * h, col, 0, 0}, {cx + ux * h + vx * h, cy + uy * h + vy * h, cz + uz * h + vz * h, col, 1, 0},
                    {cx - ux * h - vx * h, cy - uy * h - vy * h, cz - uz * h - vz * h, col, 0, 1}, {cx + ux * h - vx * h, cy + uy * h - vy * h, cz + uz * h - vz * h, col, 1, 1}};
        d->SetTexture(0, t->t);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, moon ? D3DBLEND_INVSRCALPHA : D3DBLEND_ONE);
        PerfUP(d, D3DPT_TRIANGLESTRIP, 2, q4, sizeof(CV)); skyDrawN++;
    };
    float a = (hour - 6.0f) / 12.0f * 3.14159265f;
    float sx = cosf(a), sy = -0.35f * sinf(a), sz = sinf(a);
    float vis = std::max(0.0f, 1.0f - 1.2f * c);
    if (sz > -0.05f) body(false, sx, sy, sz, 0.09f, vis * std::min(1.0f, (sz + 0.05f) * 8));
    float mz = -sz;                                                    // the moon across the sky from the sun
    if (mz > -0.05f) body(true, -sx, -sy, mz, 0.045f, vis * std::min(1.0f, (mz + 0.05f) * 8));
    // the clouds: a dome of the cloud texture laid flat overhead (seen in perspective), drifting with the wind, fading
    // into the haze at the horizon
    // the stars at night (fading at dawn and dusk and behind clouds)
    {
        float night = hour < 4.5f || hour > 21.5f ? 1.0f : hour < 6 ? (6 - hour) / 1.5f : hour > 20 ? (hour - 20) / 1.5f : 0.0f;
        night *= std::max(0.0f, 1.0f - 1.3f * c);
        Tex* stt = night > 0.02f ? SkyFixedTex(1) : nullptr;
        if (stt) {
            static std::vector<CV> sd; sd.clear();
            const int RN = 8, SG = 32; D3DCOLOR col = D3DCOLOR_ARGB((int)(255 * night), 255, 255, 255);
            auto Ps = [&](int ring, int seg) { float el = 0.05f + (1.5707963f - 0.05f) * ring / RN, az = 6.2831853f * seg / SG; float cc = cosf(el); return CV{cc * cosf(az) * R, cc * sinf(az) * R, sinf(el) * R, col, (float)seg / SG * 2, (float)ring / RN}; };
            for (int r = 0; r < RN; r++) for (int sg = 0; sg < SG; sg++) { CV a0 = Ps(r, sg), a1 = Ps(r, sg + 1), b0 = Ps(r + 1, sg), b1 = Ps(r + 1, sg + 1); sd.push_back(a0); sd.push_back(b0); sd.push_back(a1); if (r + 1 < RN) { sd.push_back(a1); sd.push_back(b0); sd.push_back(b1); } }
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            d->SetTexture(0, stt->t); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
            PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(sd.size() / 3), sd.data(), sizeof(CV)); skyDrawN++;
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        }
    }
    Tex* ct = skyPaintedNow ? nullptr : SkyFixedTex(q >= 2 ? 3 : 2);   // (5.47: the painted sky has its own clouds)
    // (their colour by the time of day and the weather: the vertices)
    const sky::Pal& PP = sky::pals[p];
    float dimC = q >= 3 ? 0.42f : q == 2 ? 0.62f : q == 1 ? 0.85f : 1.0f;
    int cr = (int)std::min(255.0f, PP.top[0] * dimC), cg = (int)std::min(255.0f, PP.top[1] * dimC), cb = (int)std::min(255.0f, PP.top[2] * dimC);
    if (q >= 2) { int l = (cr * 3 + cg * 6 + cb) / 10; cr = (cr + 2 * l) / 3; cg = (cg + 2 * l) / 3; cb = (cb + 2 * l) / 3; }
    // 5.12: the tint baked into the texture (RTX Remix leaves vertex colours out: the clouds came out plain white) -
    // a tinted copy per tint, the tint in steps of 16
    if (ct) { Tex* tt = SkyCloudTinted(q >= 2 ? 3 : 2, cr, cg, cb); if (tt) ct = tt; cr = cg = cb = 255; }
    if (ct) {
        float tsec = (float)((double)(GetTickCount() % 7200000) / 1000.0);
        float wind = 0.0025f + 0.006f * st;
        float du = fmodf(tsec * wind, 64.0f), dv = fmodf(tsec * wind * 0.35f, 64.0f);
        static std::vector<CV> cd; cd.clear();
        const int RINGS = 10, SEG = 32;
        auto Pt = [&](int ring, int seg) {
            float el = 0.02f + (1.5707963f - 0.02f) * ring / RINGS, az = 6.2831853f * seg / SEG;
            float cc = cosf(el), dx = cc * cosf(az), dy = cc * sinf(az), dz = sinf(el);
            float k = 0.55f / (dz + 0.12f);
            int al = (int)(255 * std::min(1.0f, (el - 0.02f) * 6.0f));
            return CV{dx * R, dy * R, dz * R, D3DCOLOR_ARGB(al, cr, cg, cb), dx * k * 0.6f + du, dy * k * 0.6f + dv};
        };
        for (int r = 0; r < RINGS; r++) for (int sg = 0; sg < SEG; sg++) {
            CV a0 = Pt(r, sg), a1 = Pt(r, sg + 1), b0 = Pt(r + 1, sg), b1 = Pt(r + 1, sg + 1);
            cd.push_back(a0); cd.push_back(b0); cd.push_back(a1); cd.push_back(a1); cd.push_back(b0); cd.push_back(b1);
        }
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
        d->SetTexture(0, ct->t);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(cd.size() / 3), cd.data(), sizeof(CV)); skyDrawN++;
    }
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_SRCBLEND, sb); d->SetRenderState(D3DRS_DESTBLEND, db);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
}
// 5.09: the painted sky with a FIXED set of small textures - its colours (time of day, weather) carried by the dome's
// vertices. The textures never change: RTX Remix needs its sky textures tagged once (ALT+X > Game Setup > Sky
// Textures: the sky's base, the stars, the sun, the moon and the two cloud layers) and keeps that. (5.08 made a 1024 x 512
// picture per time of day and weather - a new texture to tag each time, and memory the 32-bit game ran out of.)
static void SkyColorAt(float el, float out[3]) {
    int64_t gt = Rd<int64_t>(0x908D08); float hr = (float)((gt / 256) % (24 * 60)) / 60.0f;
    int p = hr < 5 || hr >= 21 ? 0 : hr < 8 ? 1 : hr < 18 ? 2 : 3;
    sky::Pal P = sky::pals[p];
    float over = std::min(1.0f, wx::cur.cloud * 1.1f);
    auto grey = [&](float* c, float k, float dim) { float l = (c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f) * dim; for (int i = 0; i < 3; i++) c[i] = c[i] + (l - c[i]) * k; };
    if (over > 0) { grey(P.zen, 0.85f * over, 1.0f - 0.3f * over - 0.2f * wx::cur.storm); grey(P.hor, 0.8f * over, 1.0f - 0.2f * over - 0.2f * wx::cur.storm); }
    float t = std::max(0.0f, sinf(el)), g = powf(1 - t, 3.0f);
    for (int i = 0; i < 3; i++) out[i] = P.zen[i] + (P.hor[i] - P.zen[i]) * g;
}
static wl::Image cloudPlain[2];
static Tex* SkyFixedTex(int which) {                                      // 0 base, 1 stars, 2 fair clouds, 3 overcast clouds
    static const char* keys[4] = {"skyf:base", "skyf:stars", "skyf:fair", "skyf:over"};
    auto it = texCache.find(keys[which]);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im;
    if (which == 0) { im.w = im.h = 16; im.px.assign(256, 0xFFFFFFFFu); }
    else if (which == 1) {
        im.w = 512; im.h = 256; im.px.assign((size_t)512 * 256, 0x00FFFFFFu);
        for (int y = 0; y < 256; y++) for (int x = 0; x < 512; x++) { float s2 = sky::H2(x, y, 99); if (s2 > 0.996f) { float b = (s2 - 0.996f) / 0.004f; im.px[(size_t)y * 512 + x] = (uint32_t)(255 * b) << 24 | 0xFFFFFF; } }
    } else {
        float cover = which == 2 ? 0.52f : 0.26f;
        const int N = 256; im.w = im.h = N; im.px.resize((size_t)N * N);
        auto fbm = [&](float x, float y, int s2) { float v = 0, a = 0.5f, n = 0; int per = 4; for (int o = 0; o < 6; o++) { v += WNoise(x * per / 4.0f, y * per / 4.0f, per, s2 + o) * a; n += a; a *= 0.5f; per *= 2; } return v / n; };
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            float u = x / (float)N * 4, v = y / (float)N * 4;
            float n = fbm(u, v, 41 + which), n2 = fbm(u + 0.12f, v + 0.08f, 41 + which);
            float dns = std::max(0.0f, std::min(1.0f, (n - cover) / 0.18f));
            float lit = std::max(0.0f, std::min(1.0f, 0.62f + (n2 - n) * 4.0f - std::max(0.0f, n - cover - 0.15f) * 1.5f));
            float c = 150 + 105 * lit;
            im.px[(size_t)y * N + x] = (uint32_t)(dns * 245) << 24 | (uint32_t)c << 16 | (uint32_t)c << 8 | (uint32_t)std::min(255.0f, c + 6);
        }
    }
    if (which >= 2) cloudPlain[which - 2] = im;                        // (5.12: for the tinted copies)
    return Upload(keys[which], im);
}
// 5.12: the sky's colours from the horizon down below (v 0) up to the zenith (v 1), as a small texture: one for each
// time of day (4) x cloud cover (9 steps) x storm (5 steps) seen - RTX Remix ignores vertex colours (the dome was plain
// white). RTX Remix knows the sky by its depth range (rtx.skyMinZThreshold), not by these textures: nothing to tag.
static Tex* SkyGradTex() {
    int64_t gt = Rd<int64_t>(0x908D08); float hr = (float)((gt / 256) % (24 * 60)) / 60.0f;
    int p = hr < 5 || hr >= 21 ? 0 : hr < 8 ? 1 : hr < 18 ? 2 : 3;
    int kc = (int)(std::min(1.0f, std::max(0.0f, wx::cur.cloud)) * 8 + 0.5f), ks = (int)(std::min(1.0f, std::max(0.0f, wx::cur.storm)) * 4 + 0.5f);
    char key[32]; snprintf(key, sizeof key, "skyg:%d:%d:%d", p, kc, ks);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    float sc = wx::cur.cloud, ss = wx::cur.storm; wx::cur.cloud = kc / 8.0f; wx::cur.storm = ks / 4.0f;   // (the step's own colours)
    wl::Image im; im.w = 4; im.h = 128; im.px.resize((size_t)im.w * im.h);
    for (int y = 0; y < im.h; y++) {
        float v = (y + 0.5f) / im.h;
        float el = -1.2f + (1.5707963f + 1.2f) * v, c3[3]; SkyColorAt(std::max(0.0f, el), c3);
        uint32_t c = 0xFF000000u | (uint32_t)std::min(255.0f, c3[0]) << 16 | (uint32_t)std::min(255.0f, c3[1]) << 8 | (uint32_t)std::min(255.0f, c3[2]);
        for (int x = 0; x < im.w; x++) im.px[(size_t)y * im.w + x] = c;
    }
    wx::cur.cloud = sc; wx::cur.storm = ss;
    return Upload(key, im);
}
// the cloud layers with their tint baked in (kept: the plain cloud pictures, made once)
static Tex* SkyCloudTinted(int which, int r, int g, int b) {
    r = std::min(255, (r + 8) / 16 * 16); g = std::min(255, (g + 8) / 16 * 16); b = std::min(255, (b + 8) / 16 * 16);
    char key[40]; snprintf(key, sizeof key, "skyc:%d:%d:%d:%d", which, r, g, b);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image& pl = cloudPlain[which - 2];
    if (pl.px.empty()) return nullptr;
    wl::Image im = pl;
    for (auto& px : im.px) {
        uint32_t a = px >> 24, pr = (px >> 16) & 255, pg = (px >> 8) & 255, pb = px & 255;
        px = a << 24 | (pr * r / 255) << 16 | (pg * g / 255) << 8 | (pb * b / 255);
    }
    return Upload(key, im);
}
static bool RtxWorldSkyOn(); static Tex* SkyGradDim(); static bool Clouds3DOn();
static void DrawPaintedSky(IDirect3DDevice9* d, const wl::Mat& V) {
    skyDrawN = 0;
    struct CV { float x, y, z; D3DCOLOR c; float u, v; };
    const int RINGS = 18, SEG = 32; const float R = 60000.0f;
    static std::vector<CV> dome; dome.clear();
    D3DCOLOR ringCol[RINGS + 1];                                           // (5.10: the colour depends on the height alone)
    for (int r = 0; r <= RINGS; r++) { float el = -1.2f + (1.5707963f + 1.2f) * r / RINGS, col[3]; SkyColorAt(std::max(0.0f, el), col);
        ringCol[r] = D3DCOLOR_XRGB((int)std::min(255.0f, col[0]), (int)std::min(255.0f, col[1]), (int)std::min(255.0f, col[2])); }
    // 5.47: the painted sky (1024 x 512, made on a worker thread by the time of day and the weather - its colours, the
    // glow at the horizon, its clouds, the stars) laid on the dome; it drifts slowly round (the clouds moving). Until
    // it is made, the plain colours (5.12). RTX Remix takes the dome as its sky (5.13: depth range and draw order).
    Tex* paintedT = g_cfg.realSky && !RtxWorldSkyOn() ? SkyTex(SkyWeatherId(SkyPal()) + (Clouds3DOn() ? 100 : 0)) : nullptr;   // (5.98: RTX - the clouds are 3D)   // (5.94: RTX - the real sky is in the world)
    const bool painted = paintedT != nullptr; skyPaintedNow = painted;
    auto P = [&](int ring, int seg) {
        const float e0 = -1.2f;
        float el = e0 + (1.5707963f - e0) * ring / RINGS, az = 6.2831853f * seg / SEG;
        float c = cosf(el), dx = c * cosf(az), dy = c * sinf(az), dz = sinf(el);
        float pv = std::max(0.002f, std::min(0.998f, (1.5707963f - el) / (1.5707963f + 0.15f)));      // (the painted sky: zenith 0 .. just under the horizon 1)
        (void)ringCol; return CV{dx * R, dy * R, dz * R, 0xFFFFFFFFu, (float)seg / SEG, painted ? pv : (float)ring / RINGS};
    };
    for (int r = 0; r < RINGS; r++) for (int sg = 0; sg < SEG; sg++) {
        CV a0 = P(r, sg), a1 = P(r, sg + 1), b0 = P(r + 1, sg), b1 = P(r + 1, sg + 1);
        dome.push_back(a0); dome.push_back(b0); dome.push_back(a1); if (r + 1 < RINGS) { dome.push_back(a1); dome.push_back(b0); dome.push_back(b1); }   // (6.51: no zero-size ones at the top)
    }
    wl::Mat V0 = V; V0.m[3][0] = V0.m[3][1] = V0.m[3][2] = 0;
    SetMat(d, D3DTS_VIEW, V0);
    D3DVIEWPORT9 vpOld; d->GetViewport(&vpOld);
    D3DVIEWPORT9 vpSky = vpOld; vpSky.MinZ = 1.0f; vpSky.MaxZ = 1.0f; d->SetViewport(&vpSky);
    DWORD z, zw, lit, fogWas; d->GetRenderState(D3DRS_ZENABLE, &z); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_LIGHTING, &lit); d->GetRenderState(D3DRS_FOGENABLE, &fogWas);
    d->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    Tex* base = painted ? paintedT : SkyGradTex();                           // (5.12: the colours in the texture itself; 5.47: painted)
    if (RtxWorldSkyOn()) { Tex* dim = SkyGradDim(); if (dim) base = dim; }   // (5.94: RTX Remix's own sky dim behind it)
    if (!base) base = SkyFixedTex(0);
    if (painted) {
        float tsec = (float)((double)(GetTickCount() % 7200000) / 1000.0);
        D3DMATRIX m = {}; m._11 = m._22 = m._33 = m._44 = 1; m._31 = fmodf(tsec * (0.0028f + 0.006f * wx::cur.storm), 1.0f);
        d->SetTransform(D3DTS_TEXTURE0, &m); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    }
    if (base) {
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        d->SetTexture(0, base->t);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(dome.size() / 3), dome.data(), sizeof(CV)); skyDrawN++;
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    }
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    if (!RtxWorldSkyOn()) DrawSkyLayers(d);                             // (5.94: RTX - sun, moon, stars, clouds are in the world sky)
    SkyPad(d);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);   // (6.07: repeat again for the world)
    d->SetRenderState(D3DRS_ZENABLE, z); d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_LIGHTING, lit); d->SetRenderState(D3DRS_FOGENABLE, fogWas);
    d->SetViewport(&vpOld);
    SetMat(d, D3DTS_VIEW, V);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
}
// 5.94: RTX Remix - the sky as part of the world. Every way of handing RTX Remix a sky of its own (draw order, depth
// range, sky camera, 5.12 - 5.50) gave a flat colour at best. Now the sky is also drawn as real geometry round the eye,
// in the world's own camera: a dome 40 000 units out with the painted sky (its colours by the time of day and weather,
// its clouds, the stars at night), the sun and the moon on it in their places by the hour - all added on (additive
// blending: RTX Remix shows it as light of its own, unlit, and it does not block the sun or cast shadows), behind
// everything nearer. RTX Remix's own sky behind it is kept dark (a dim copy of the colours, for its sky light).
// MM6_DX9.ini [Display] RtxWorldSky=0 turns it off.
static Tex* SkyGradDim() {
    Tex* g = SkyGradTex(); if (!g) return nullptr;
    int64_t gt = Rd<int64_t>(0x908D08); float hr = (float)((gt / 256) % (24 * 60)) / 60.0f;
    int p = hr < 5 || hr >= 21 ? 0 : hr < 8 ? 1 : hr < 18 ? 2 : 3;
    int kc = (int)(std::min(1.0f, std::max(0.0f, wx::cur.cloud)) * 8 + 0.5f), ks = (int)(std::min(1.0f, std::max(0.0f, wx::cur.storm)) * 4 + 0.5f);
    char key[32]; snprintf(key, sizeof key, "skygd:%d:%d:%d", p, kc, ks);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    float sc = wx::cur.cloud, ss = wx::cur.storm; wx::cur.cloud = kc / 8.0f; wx::cur.storm = ks / 4.0f;
    wl::Image im; im.w = 4; im.h = 128; im.px.resize((size_t)im.w * im.h);
    for (int y = 0; y < im.h; y++) {
        float v = (y + 0.5f) / im.h, el = -1.2f + (1.5707963f + 1.2f) * v, c3[3]; SkyColorAt(std::max(0.0f, el), c3);
        uint32_t c = 0xFF000000u | (uint32_t)(std::min(255.0f, c3[0]) * 0.35f) << 16 | (uint32_t)(std::min(255.0f, c3[1]) * 0.35f) << 8 | (uint32_t)(std::min(255.0f, c3[2]) * 0.35f);
        for (int x = 0; x < im.w; x++) im.px[(size_t)y * im.w + x] = c;
    }
    wx::cur.cloud = sc; wx::cur.storm = ss;
    return Upload(key, im);
}
static bool RtxWorldSkyOn() { static int on = -1; if (on < 0) on = GetPrivateProfileIntA("Display", "RtxWorldSky", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return drawLit && on; }
// 6.06: the dome's picture - the painted sky darkened (RTX Remix shows additive surfaces as light of their own, and
// at full strength the sky came out white), kept while the next one is made (the hour or the weather changing left
// no sky at all for a moment). [Display] RtxSkyBrightness (percent, 22 by default).
static Tex* SkyDomeTex(int id) {
    static int pct = -1; if (pct < 0) pct = std::max(1, std::min(200, (int)GetPrivateProfileIntA("Display", "RtxSkyBrightness", 60, (ExeDirPath() + "MM6_DX9.ini").c_str())));
    char key[24]; snprintf(key, sizeof key, "skyd:%d:%d", id, pct);
    static Tex* last = nullptr; static IDirect3DDevice9* lastDev = nullptr; static unsigned lastGen = 0;
    if (lastDev != texDev || lastGen != g_texGen) { last = nullptr; lastDev = texDev; lastGen = g_texGen; }
    auto it = texCache.find(key);
    if (it != texCache.end() && it->second.ok) { last = &it->second; return last; }
    SkyTex(id);                                                           // (makes it, or asks the worker for it)
    if (skyLastId == id && !skyLast.px.empty()) {
        // (6.08: brighter at night and at dawn / dusk - their colours are dark already; the day's at the set strength)
        int pal = id % 100 % 4; float k = pct / 100.0f * (pal == 0 ? 2.6f : pal == 2 ? 1.0f : 1.6f);
        wl::Image im = skyLast;
        for (auto& c : im.px) {
            int r = (int)(((c >> 16) & 255) * k), g = (int)(((c >> 8) & 255) * k), b = (int)((c & 255) * k);
            c = 0xFF000000u | (uint32_t)std::min(255, r) << 16 | (uint32_t)std::min(255, g) << 8 | (uint32_t)std::min(255, b);
        }
        Tex* t = Upload(key, im);
        if (t && t->ok) { last = t; return t; }
    }
    static DWORD lastD = 0; if (!last && GetTickCount() - lastD > 5000) { lastD = GetTickCount(); Diag("RTX sky dome: its picture is not ready yet (painted sky %d being made)", id); }
    return last;
}
static void DrawSkyWorld(IDirect3DDevice9* d, float ex, float ey, float ez) {
    struct CV { float x, y, z; D3DCOLOR c; float u, v; };
    const int RINGS = 20, SEG = 48; const float R = 85000.0f;   // (6.05: past the whole map - never in front of land)
    Tex* paintedT = SkyDomeTex(SkyWeatherId(SkyPal()));   // (6.09: the painted clouds as well, with the 3D ones in front)
    Tex* base = paintedT;                                                 // (6.06: no plain stand-in - it came out white)
    D3DMATRIX W = {}; W._11 = W._22 = W._33 = W._44 = 1; W._41 = ex; W._42 = ey; W._43 = ez;
    d->SetTransform(D3DTS_WORLD, &W);
    DWORD z, zw, lit, fogWas, ab, sb, db, cull;
    d->GetRenderState(D3DRS_ZENABLE, &z); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_LIGHTING, &lit); d->GetRenderState(D3DRS_FOGENABLE, &fogWas);
    d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_CULLMODE, &cull);
    d->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    if (base) {
        static std::vector<CV> dome; dome.clear();
        const bool painted = paintedT != nullptr;
        // (6.10: moving all the time, visibly - about once round in 6 minutes, faster in storms; a smooth clock, no jumps)
        static LARGE_INTEGER sf, s0; LARGE_INTEGER sn; if (!sf.QuadPart) { QueryPerformanceFrequency(&sf); QueryPerformanceCounter(&s0); }
        QueryPerformanceCounter(&sn); static double ph = 0, lastS = 0; double nowS = (double)(sn.QuadPart - s0.QuadPart) / sf.QuadPart;
        ph = fmod(ph + (nowS - lastS) * (0.0016 + 0.004 * wx::cur.storm), 1.0); lastS = nowS;   // (6.11: calmer - once round in ~10 min)
        float drift = painted ? (float)ph : 0;
        auto P = [&](int ring, int seg) {
            // (6.14: on below the horizon as the far ocean. 6.42: no - from the horizon up only: where the dome went on
            //  behind the sea, RTX Remix left the see-through water out (a line across the view at the dome's lower
            //  edge, the water showing only nearer than it); the sea round the map goes out to the horizon itself)
            const float e0 = -0.004f;
            float el = e0 + (1.5707963f - e0) * ring / RINGS, az = 6.2831853f * seg / SEG;
            float c = cosf(el);
            float pv = std::max(0.002f, std::min(0.998f, (1.5707963f - el) / (1.5707963f + 0.15f)));
            float gv = (el + 1.2f) / (1.5707963f + 1.2f);
            return CV{c * cosf(az) * R, c * sinf(az) * R, sinf(el) * R, 0xFFFFFFFFu, (float)seg / SEG + drift, painted ? pv : gv};
        };
        for (int r = 0; r < RINGS; r++) for (int sg = 0; sg < SEG; sg++) {
            CV a0 = P(r, sg), a1 = P(r, sg + 1), b0 = P(r + 1, sg), b1 = P(r + 1, sg + 1);
            dome.push_back(a0); dome.push_back(b0); dome.push_back(a1); if (r + 1 < RINGS) { dome.push_back(a1); dome.push_back(b0); dome.push_back(b1); }   // (6.51: no zero-size ones at the top)
        }
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        // 6.11: a new painted sky (the hour, the weather) fades in over the last one in 6 s instead of a sudden change
        // (added on by a strength: SRCALPHA / ONE, the strength in the texture factor's alpha)
        static Tex* shown = nullptr; static Tex* fading = nullptr; static DWORD fadeAt = 0; static IDirect3DDevice9* fadeDev = nullptr; static unsigned fadeGen = 0;
        if (fadeDev != d || fadeGen != g_texGen) { shown = fading = nullptr; fadeDev = d; fadeGen = g_texGen; }
        if (base != shown) { fading = shown; shown = base; fadeAt = GetTickCount(); }
        float f = std::min(1.0f, (GetTickCount() - fadeAt) / 6000.0f);
        if (f >= 1.0f) fading = nullptr;
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
        auto layer = [&](Tex* t, float k) {
            if (!t || !t->t || k <= 0.004f) return;
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB((int)(k * 255.0f + 0.5f), 255, 255, 255));
            d->SetTexture(0, t->t);
            PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(dome.size() / 3), dome.data(), sizeof(CV));
        };
        if (fading) layer(fading, 1.0f - f);
        layer(shown, fading ? f : 1.0f);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    }
    // the sun and the moon by the hour (the same path as the lighting's), a little inside the dome
    int64_t gt = Rd<int64_t>(0x908D08);
    float hour = (float)((gt / 256) % (24 * 60)) / 60.0f, cl = wx::cur.cloud;
    float a = (hour - 6.0f) / 12.0f * 3.14159265f, sx = cosf(a), sy = -0.35f * sinf(a), sz = sinf(a);
    auto body = [&](bool moon, float bx, float by, float bz, float size) {
        Tex* t = SunTexAdd(moon); if (!t) return;   // (6.08: premultiplied - round, no white square)
        float l = sqrtf(bx * bx + by * by + bz * bz); bx /= l; by /= l; bz /= l;
        float ux = -by, uy = bx, ul = sqrtf(ux * ux + uy * uy) + 1e-4f; ux /= ul; uy /= ul;
        float vx = -bz * ux * 0 + (uy * bz), vy = -(ux * bz), vz = ux * by - uy * bx;
        float rr = R * 0.97f, cx = bx * rr, cy = by * rr, cz = bz * rr, h = size * rr;
        CV q4[4] = {{cx - ux * h + vx * h, cy - uy * h + vy * h, cz + vz * h, 0xFFFFFFFFu, 0, 0}, {cx + ux * h + vx * h, cy + uy * h + vy * h, cz + vz * h, 0xFFFFFFFFu, 1, 0},
                    {cx - ux * h - vx * h, cy - uy * h - vy * h, cz - vz * h, 0xFFFFFFFFu, 0, 1}, {cx + ux * h - vx * h, cy + uy * h - vy * h, cz - vz * h, 0xFFFFFFFFu, 1, 1}};
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        d->SetTexture(0, t->t);
        PerfUP(d, D3DPT_TRIANGLESTRIP, 2, q4, sizeof(CV));
    };
    if (cl < 0.85f) {
        if (sz > -0.03f) body(false, sx, sy, sz, 0.07f);
        if (-sz > -0.03f) body(true, -sx, -sy, -sz, 0.04f);
    }
    // the stars (the painted sky has them at night; without it the star layer)
    bool night = hour < 5.0f || hour > 20.5f;
    if (!paintedT && night && cl < 0.6f) {
        Tex* stt = SkyFixedTex(1);
        if (stt) {
            static std::vector<CV> sd; sd.clear();
            const int RN = 8, SG = 32;
            auto Ps = [&](int ring, int seg) { float el = 0.05f + (1.5707963f - 0.05f) * ring / RN, az = 6.2831853f * seg / SG; float cc = cosf(el); return CV{cc * cosf(az) * R * 0.98f, cc * sinf(az) * R * 0.98f, sinf(el) * R * 0.98f, 0xFFFFFFFFu, (float)seg / SG * 2, (float)ring / RN}; };
            for (int r = 0; r < RN; r++) for (int sg = 0; sg < SG; sg++) { CV a0 = Ps(r, sg), a1 = Ps(r, sg + 1), b0 = Ps(r + 1, sg), b1 = Ps(r + 1, sg + 1); sd.push_back(a0); sd.push_back(b0); sd.push_back(a1); if (r + 1 < RN) { sd.push_back(a1); sd.push_back(b0); sd.push_back(b1); } }
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            d->SetTexture(0, stt->t);
            PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(sd.size() / 3), sd.data(), sizeof(CV));
        }
    }
    d->SetRenderState(D3DRS_ZENABLE, z); d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_LIGHTING, lit); d->SetRenderState(D3DRS_FOGENABLE, fogWas);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_SRCBLEND, sb); d->SetRenderState(D3DRS_DESTBLEND, db); d->SetRenderState(D3DRS_CULLMODE, cull);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    D3DMATRIX I4 = {}; I4._11 = I4._22 = I4._33 = I4._44 = 1; d->SetTransform(D3DTS_WORLD, &I4);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
}
static void DrawSky(IDirect3DDevice9* d, const wl::Mat& V) {
    char name[33] = {};
    uint32_t a = mm::OUTDOOR + 96;
    if (Readable((void*)(uintptr_t)a, 32)) memcpy(name, (void*)(uintptr_t)a, 32);
    name[32] = 0;
    bool okName = name[0] != 0;
    for (int i = 0; name[i]; i++) if ((unsigned char)name[i] < 32 || (unsigned char)name[i] > 126) okName = false;
    Tex* t = nullptr; bool painted = false;
    if (g_cfg.realSky) { DrawPaintedSky(d, V); return; }              // (5.09)
    if (!t) t = okName ? NamedTex(name) : nullptr;
    if (!t) t = NamedTex("plansky1");
    static std::string lastSky;
    std::string now = std::string(okName ? name : "?") + (t ? "" : " - no picture");
    if (now != lastSky) { lastSky = now; Diag("GPU world: sky dome with %s (RTX Remix shows it as sky by its depth range, rtx.skyMinZThreshold; or mark its texture Sky in ALT+X)", now.c_str()); }
    if (!t) return;
    static std::vector<wl::Vtx> dome;
    static float lastShift = -1; static bool lastPainted = false;
    float shift = (float)((GetTickCount() / 50) % 100000) / 100000.0f * 8.0f;        // drift
    if (painted) shift = (float)((GetTickCount() / 1000) % 3600) / 3600.0f;          // (the painted sky: one slow turn an hour)
    if (dome.empty() || shift != lastShift || painted != lastPainted) {
        lastShift = shift; lastPainted = painted; dome.clear();
        const int RINGS = 18, SEG = 32; const float R = 60000.0f;
        auto P = [&](int ring, int seg) {
            const float e0 = -1.2f;                                                // (4.94: well below the horizon - no gap under the world's edge)
            float el = e0 + (1.5707963f - e0) * ring / RINGS;
            float az = 6.2831853f * seg / SEG;
            float c = cosf(el), dx = c * cosf(az), dy = c * sinf(az), dz = sinf(el);
            float k = 0.35f / (std::max(dz, -0.05f) + 0.3f);                       // a plane overhead, seen in perspective
            wl::Vtx v(dx * R, dy * R, dz * R, dx * k + shift, dy * k + shift * 0.5f);
            if (painted) { v.u = (float)seg / SEG + shift; v.v = std::min(0.999f, std::max(0.001f, 1.0f - (el + 0.15f) / (1.5707963f + 0.15f))); }
            v.nx = -dx; v.ny = -dy; v.nz = -dz;
            return v;
        };
        for (int r = 0; r < RINGS; r++)
            for (int sg = 0; sg < SEG; sg++) {
                wl::Vtx a0 = P(r, sg), a1 = P(r, sg + 1), b0 = P(r + 1, sg), b1 = P(r + 1, sg + 1);
                dome.push_back(a0); dome.push_back(b0); dome.push_back(a1);
                dome.push_back(a1); dome.push_back(b0); dome.push_back(b1);
            }
    }
    wl::Mat V0 = V; V0.m[3][0] = V0.m[3][1] = V0.m[3][2] = 0;        // the eye at the centre
    SetMat(d, D3DTS_VIEW, V0);
    // 4.30: at the far end of the depth range (viewport min / max depth 1): RTX Remix takes such a draw as sky
    // (rtx.skyMinZThreshold); 4.24's sky-by-camera-position took the HUD for sky as well
    D3DVIEWPORT9 vpOld; d->GetViewport(&vpOld);
    D3DVIEWPORT9 vpSky = vpOld; vpSky.MinZ = 1.0f; vpSky.MaxZ = 1.0f; d->SetViewport(&vpSky);
    DWORD z, zw, lit;
    d->GetRenderState(D3DRS_ZENABLE, &z); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_LIGHTING, &lit);
    d->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    DWORD fogWas = 0; d->GetRenderState(D3DRS_FOGENABLE, &fogWas); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetTexture(0, t->t);
    DrawTris(d, dome);
    if (painted) DrawSkyLayers(d);
    d->SetRenderState(D3DRS_ZENABLE, z); d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_LIGHTING, lit);
    d->SetRenderState(D3DRS_FOGENABLE, fogWas);
    d->SetViewport(&vpOld);
    SetMat(d, D3DTS_VIEW, V);
}

// ---------------------------------------------------------------- geometry from memory
static wl::TexSize sizeOfId = [](int id, int& w, int& h) { Tex* t = BitmapTex(id); if (!t) return false; w = t->uw; h = t->uh; return true; };

static int waterTexId = -1;                                          // the map's water texture (moving water)
static std::vector<uint8_t> fillerSea;
struct ReedC { float x, y, z, s, rot, ph; }; static std::vector<ReedC> reeds;   // 6.55: the reeds on the banks                                // 6.20: the flat dirt filler at a sea map's edges, made sea
struct ShoreQ { int bmp; wl::Vtx q[4]; float phase; };
static std::vector<wl::Vtx> waterTris, seaTris, bedTris, islandTris, beachTris, reefTris; static float seaLevel = 0, waterLevel = 0;
static std::vector<float> waterDepth;                                  // 5.06: per water vertex, how deep the water is there
static float waterLap = 0;
static std::vector<uint8_t> waveCalm;                                // 5.01: per map corner, 0 at the shore (no waves) .. 255 (full waves)
struct BedV { float x, y, z, nx, ny, nz; D3DCOLOR c; float u, v; };                  // 4.97: the bed, with depth shading
static std::vector<wl::Vtx> foamVerts; static std::vector<BedV> skinVerts;   // 5.30: the shore's foam band; 5.35: the water's skin over the wet edge
static std::vector<BedV> bedVerts; static uint32_t bedGen = 0;   // (5.21: bedGen - a new bed, for its vertex buffer)   // 4.94: the water drawn on its own, the sea past the edge
// 5.37: the shore's foam and the water's skin over the wet edge kept on the card too (drawn from the game's memory
// every frame they were millions of vertices on maps with long shores - the game crawled, "loading" for ever)
struct KeptVB { IDirect3DVertexBuffer9* vb = nullptr; IDirect3DDevice9* dev = nullptr; uint32_t gen = 0; UINT n = 0; };
static KeptVB foamVB, skinVB, lifeVB, waterVB, tintVB, rtxSeaVB, rtxCapsVB, rtxUnderVB, islandVB, beachVB, reefVB; static float lastEx = 0, lastEy = 0;
static std::vector<wl::Vtx> lifeVerts, life3dVerts; static KeptVB life3dVB;
struct LifeItem { float x, y, z, a, b; int seed; uint8_t kind, upright; }; static std::vector<LifeItem> lifeItems;   // 5.48
struct FishSchool { float x, y, z, r, sp, ph; int n; int kind = -1; }; static std::vector<FishSchool> fishSchools;   // 5.40: life on the bed, fish
static void KeptRelease(KeptVB& k) { if (k.vb && (k.dev == texDev || !texDev)) GWREL(k.vb); if (k.dev == texDev || !texDev) { k.vb = nullptr; k.dev = nullptr; } }
template <class V> static bool KeptReady(KeptVB& k, IDirect3DDevice9* d, const std::vector<V>& src, DWORD fvf) {
    if (src.empty() || C != &ctxMain) return false;
    if (k.vb && k.dev == d && k.gen == bedGen) return true;
    KeptRelease(k);
    if (FAILED(d->CreateVertexBuffer((UINT)(src.size() * sizeof(V)), D3DUSAGE_WRITEONLY, fvf, D3DPOOL_MANAGED, &k.vb, NULL))) { k.vb = nullptr; return false; }
    void* pp = nullptr;
    if (FAILED(k.vb->Lock(0, 0, &pp, 0))) { k.vb->Release(); k.vb = nullptr; return false; }
    memcpy(pp, src.data(), src.size() * sizeof(V)); k.vb->Unlock(); k.dev = d; k.gen = bedGen; k.n = (UINT)src.size();
    return true;
}
static void KeptDraw(IDirect3DDevice9* d, KeptVB& k, UINT stride) {
    d->SetStreamSource(0, k.vb, 0, stride);
    for (UINT i = 0; i < k.n; i += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, i, std::min<UINT>(20000, (k.n - i) / 3));
    d->SetStreamSource(0, NULL, 0, 0);
}
static std::vector<ShoreQ> shoreQ;                                     // 4.92: the shore tiles' water, for the surf
// 5.14: the ground tessellated - each of MM6's triangles split n x n along a smooth surface (Catmull-Rom through MM6's
// own corner heights: the corners stay where they are, the land rounds between them, at most 24 units off the flat
// triangles the party walks on) with smooth lighting (normals of the smooth surface). Where the ground meets something
// else (the water's bed, a skirt) its edge stays straight - no cracks.
static std::vector<uint8_t> nearWater, bedFine;                                // 5.15: corners near the water (kept flat)
static void Tessellate(wl::Geo& g, const uint8_t* hgt, int n) {
    auto HH = [&](int x, int y) { x = std::max(0, std::min(127, x)); y = std::max(0, std::min(127, y)); return hgt[y * 128 + x] * 32.0f; };
    auto onGrid = [&](const wl::Vtx& p, int& ix, int& iy) { float gx = p.x / 512.0f + 64, gy = 64 - p.y / 512.0f; ix = (int)lroundf(gx); iy = (int)lroundf(gy);
        return fabsf(gx - ix) < 0.001f && fabsf(gy - iy) < 0.001f && ix >= 0 && iy >= 0 && ix <= 127 && iy <= 127 && fabsf(p.z - HH(ix, iy)) < 0.5f; };
    // which cells are whole ground (both triangles)
    std::vector<uint8_t> cnt(127 * 127, 0);
    for (auto& kv : g.tris) { const auto& v = kv.second;
        for (size_t i = 0; i + 2 < v.size(); i += 3) { int ix[3], iy[3]; bool ok = true; for (int k = 0; k < 3; k++) ok = ok && onGrid(v[i + k], ix[k], iy[k]); if (!ok) continue;
            int cx = std::min({ix[0], ix[1], ix[2]}), cy = std::min({iy[0], iy[1], iy[2]}); if (cx < 127 && cy < 127 && cnt[cy * 127 + cx] < 2) cnt[cy * 127 + cx]++; } }
    auto ground = [&](int cx, int cy) { return cx < 0 || cy < 0 || cx > 126 || cy > 126 || cnt[cy * 127 + cx] == 2; };
    auto cr = [](float p0, float p1, float p2, float p3, float t) { return p1 + 0.5f * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0))); };
    auto smoothZ = [&](float gx, float gy) {
        int x = (int)floorf(gx), y = (int)floorf(gy); float tx = gx - x, ty = gy - y, r[4];
        for (int j = 0; j < 4; j++) r[j] = cr(HH(x - 1, y - 1 + j), HH(x, y - 1 + j), HH(x + 1, y - 1 + j), HH(x + 2, y - 1 + j), tx);
        return cr(r[0], r[1], r[2], r[3], ty);
    };
    // may this point (grid units) follow the smooth surface? only where all the cells touching it are ground
    auto free = [&](float gx, float gy) {
        int x = (int)floorf(gx + 1e-4f), y = (int)floorf(gy + 1e-4f); float fx = gx - x, fy = gy - y;
        bool ex = fx < 1e-3f || fx > 1 - 1e-3f, ey = fy < 1e-3f || fy > 1 - 1e-3f;
        if (ex && ey) return false;                                        // MM6's own corner: stays
        // (5.15: never by the water - rounded down, the beach sank under the water's level and the water stood over it)
        if (nearWater.size() == 128 * 128) for (int j = -1; j <= 2; j++) for (int i = -1; i <= 2; i++) { int X = std::max(0, std::min(127, x + i)), Y = std::max(0, std::min(127, y + j)); if (nearWater[Y * 128 + X]) return false; }
        if (ex) { int xx = (int)lroundf(gx); return ground(xx - 1, y) && ground(xx, y); }
        if (ey) { int yy = (int)lroundf(gy); return ground(x, yy - 1) && ground(x, yy); }
        return ground(x, y);
    };
    size_t before = 0, after = 0;
    for (auto& kv : g.tris) {
        std::vector<wl::Vtx>& v = kv.second; std::vector<wl::Vtx> o; o.reserve(v.size() * 2); bool any = false;
        for (size_t i = 0; i + 2 < v.size(); i += 3) {
            int ix[3], iy[3]; bool ok = true; for (int k = 0; k < 3; k++) ok = ok && onGrid(v[i + k], ix[k], iy[k]);
            if (!ok) { o.push_back(v[i]); o.push_back(v[i + 1]); o.push_back(v[i + 2]); continue; }
            any = true; before++;
            const wl::Vtx &A = v[i], &B = v[i + 1], &Cc = v[i + 2];
            auto P = [&](int a, int b) {                                   // a / n towards B, b / n towards C
                float u = a / (float)n, w = b / (float)n, t = 1 - u - w;
                wl::Vtx q(A.x * t + B.x * u + Cc.x * w, A.y * t + B.y * u + Cc.y * w, A.z * t + B.z * u + Cc.z * w, A.u * t + B.u * u + Cc.u * w, A.v * t + B.v * u + Cc.v * w);
                float gx = q.x / 512.0f + 64, gy = 64 - q.y / 512.0f;
                if (free(gx, gy)) q.z += std::max(-24.0f, std::min(24.0f, smoothZ(gx, gy) - q.z));
                // the smooth surface's normal (world: x east, y north = -grid y)
                float e = 0.05f, dzx = (smoothZ(gx + e, gy) - smoothZ(gx - e, gy)) / (2 * e * 512), dzy = -(smoothZ(gx, gy + e) - smoothZ(gx, gy - e)) / (2 * e * 512);
                float l = sqrtf(dzx * dzx + dzy * dzy + 1); q.nx = -dzx / l; q.ny = -dzy / l; q.nz = 1 / l;
                return q;
            };
            // n x n small triangles (keeping A, B, C's winding)
            for (int b = 0; b < n; b++) for (int a = 0; a + b < n; a++) {
                o.push_back(P(a, b)); o.push_back(P(a + 1, b)); o.push_back(P(a, b + 1)); after++;
                if (a + b + 1 < n) { o.push_back(P(a + 1, b)); o.push_back(P(a + 1, b + 1)); o.push_back(P(a, b + 1)); after++; }
            }
        }
        if (any) v.swap(o);
    }
    Diag("GPU world: ground tessellated %dx%d - %u triangles -> %u (smooth surface through MM6's heights)", n, n, (unsigned)before, (unsigned)after);
}
// 7.62: a ground tile's picture. The tile table's bitmap number (+18) is MM6's loaded-bitmap number, filled in when
//  the pictures of the map are loaded - without the Graphics Enhancer the numbers held other pictures than the tiles'
//  own names (the ground came out as the water, the roofs plain). The tile's own name (+0) decides: its number is
//  used when the loaded bitmap there has that name, else the loaded bitmap of that name is looked up.
static int tileFixed = 0, tileChecked = 0; static std::string tileFixEx;
static int TileBmp(const uint8_t* t) {
    int b = Get<int16_t>(t + 18);
    char tn[17] = {}; memcpy(tn, t, 16);
    if (!tn[0]) return b;
    int n = Rd<int32_t>(mm::BITMAPS_LOD + 0x8EDC); if (n <= 0 || n > 4096) return b;
    auto nameAt = [&](int id, char* out) { uint32_t e = mm::BITMAPS_LOD + 0x23C + id * 0x48; if (!Readable((void*)(uintptr_t)e, 16)) return false; memcpy(out, (void*)(uintptr_t)e, 16); out[16] = 0; return true; };
    char nm[17];
    tileChecked++;
    if (b >= 0 && b < n && nameAt(b, nm) && _stricmp(nm, tn) == 0) return b;
    static std::map<std::string, int> found; static int foundN = -1;
    if (foundN != n) { found.clear(); foundN = n; }
    std::string key = wl::Lower(tn);
    auto it = found.find(key);
    int id = -1;
    if (it != found.end()) id = it->second;
    else { for (int i = 0; i < n; i++) if (nameAt(i, nm) && _stricmp(nm, tn) == 0) { id = i; break; } found[key] = id; }
    if (id < 0) {                                                    // 7.63: not loaded by MM6 at all - from the file
        const uint8_t* fr; uint32_t fs;
        if (FindBitmap(tn, fr, fs)) {
            int k = -1; for (size_t i = 0; i < g_synthBmp.size(); i++) if (_stricmp(g_synthBmp[i].c_str(), tn) == 0) { k = (int)i; break; }
            if (k < 0 && g_synthBmp.size() < 4000) { g_synthBmp.push_back(tn); k = (int)g_synthBmp.size() - 1; }
            if (k >= 0) id = SYNTH0 + k;
        }
        found[key] = id;
    }
    if (id >= 0 && id != b) {
        if (++tileFixed <= 6) { char ex[96]; char was[17] = "-"; if (b >= 0 && b < n) nameAt(b, was); snprintf(ex, sizeof ex, "%s%s (number %d held %s -> %d)", tileFixEx.empty() ? "" : ", ", tn, b, was, id); tileFixEx += ex; }
        return id;
    }
    return b;
}
// 7.65: what the map's geometry is made from, as one number - without the Graphics Enhancer MM6 fills the buildings in
//  (their facets) and loads the ground and building pictures a while after the map itself: the world was built once
//  before that and never again - no buildings, the ground's pictures guessed. The models' facet lists and the number
//  of pictures MM6 has loaded now count too; a change has to hold for 0.4 s (MM6 loads in bursts) before a rebuild.
static uint32_t MapReadySig() {
    uint32_t s = Rd<uint32_t>(mm::OUTDOOR + 216) ^ (Rd<uint32_t>(mm::OUTDOOR + 176) << 20) ^ Rd<uint32_t>(mm::OUTDOOR + 180) ^ (uint32_t)Rd<int32_t>(mm::TILEBIN);
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t models = Rd<uint32_t>(mm::OUTDOOR + 216);
    uint32_t h = 2166136261u;
    if (nm > 0 && nm <= 1000 && Readable((void*)(uintptr_t)models, (size_t)nm * 0xBC))
        for (int k = 0; k < nm; k++) { const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC; h = (h ^ Get<uint32_t>(b + 0x54) ^ (Get<uint32_t>(b + 0x4C) << 8)) * 16777619u; }
    h = (h ^ (uint32_t)Rd<int32_t>(mm::BITMAPS_LOD + 0x8EDC)) * 16777619u;
    uint32_t now = s ^ h;
    static uint32_t settled = 0, pending = 0; static DWORD pendAt = 0;
    if (now == settled) { pending = now; return settled; }
    if (now != pending) { pending = now; pendAt = GetTickCount(); if (!settled) settled = now; return settled; }
    if (GetTickCount() - pendAt >= 400) settled = now;
    return settled;
}

// ---- 8.52: the shore's sound (sound.cpp) - where the sea and the streams are, from MM6's own tile map: the sea is water
//  joined to the map's edge, 600 tiles or more; a stream is other water at most 3 tiles across one way. Worked out once
//  per map; asked every tick: the nearest of each to the party (distance, and the way to it).
static std::vector<uint8_t> shoreKind;                                 // per tile (y * 128 + x): 0 land, 1 sea, 2 stream, 3 other water
static const uint8_t* ShoreKinds() {
    if (Rd<int32_t>(mm::INDOOR_OR_OUTDOOR) != 2) return nullptr;
    uint32_t tm = Rd<uint32_t>(mm::OUTDOOR + 184); int nTiles = Rd<int32_t>(mm::TILEBIN); uint32_t tiles = Rd<uint32_t>(mm::TILEBIN + 4);
    if (!Readable((void*)(uintptr_t)tm, 16384) || nTiles <= 0 || !Readable((void*)(uintptr_t)tiles, (size_t)nTiles * 0x1A)) return nullptr;
    static uint32_t sig = 0; std::vector<uint8_t>& kind = shoreKind;
    uint32_t h = 2166136261u; { const uint8_t* t = (const uint8_t*)(uintptr_t)tm; for (int i = 0; i < 16384; i += 7) { h ^= t[i]; h *= 16777619u; } h ^= tm ^ (uint32_t)nTiles; }
    if (h != sig || kind.size() != 16384) {
        sig = h; kind.assign(16384, 0);
        int16_t offs[4]; for (int i = 0; i < 4; i++) offs[i] = Rd<int16_t>(mm::OUTDOOR + 162 + 4 * i);
        const uint8_t* tl = (const uint8_t*)(uintptr_t)tm; std::vector<uint8_t> w(16384, 0);
        for (int i = 0; i < 16384; i++) { int idx = wl::TileIndex(tl[i], offs); if (idx >= 0 && idx < nTiles && (Get<uint16_t>((const uint8_t*)(uintptr_t)tiles + idx * 0x1A + 24) & 0x02)) w[i] = 1; }
        std::vector<int> comp(16384, -1); std::vector<int> q;
        for (int s0 = 0; s0 < 16384; s0++) {
            if (!w[s0] || comp[s0] >= 0) continue;
            q.clear(); q.push_back(s0); comp[s0] = s0; bool edge = false;
            for (size_t k = 0; k < q.size(); k++) { int c = q[k], x = c & 127, y = c >> 7; if (x == 0 || y == 0 || x == 127 || y == 127) edge = true;
                const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (auto& d : nb) { int nx = x + d[0], ny = y + d[1]; if (nx < 0 || ny < 0 || nx > 127 || ny > 127) continue; int n = ny * 128 + nx; if (w[n] && comp[n] < 0) { comp[n] = s0; q.push_back(n); } } }
            bool sea = edge && q.size() >= 600;
            for (int c : q) {
                if (sea) { kind[c] = 1; continue; }
                int x = c & 127, y = c >> 7, rx = 1, ry = 1;
                for (int k = x + 1; k < 128 && w[y * 128 + k]; k++) rx++; for (int k = x - 1; k >= 0 && w[y * 128 + k]; k--) rx++;
                for (int k = y + 1; k < 128 && w[k * 128 + x]; k++) ry++; for (int k = y - 1; k >= 0 && w[k * 128 + x]; k--) ry++;
                kind[c] = std::min(rx, ry) <= 3 ? 2 : 3;
            }
        }
        int ns = 0, nr = 0; for (uint8_t k : kind) { ns += k == 1; nr += k == 2; }
        Diag("Shore sound: this map has %d sea tiles and %d stream tiles", ns, nr);
    }
    return kind.data();
}
bool Gfx_Shore(float& seaD, float& seaX, float& seaY, float& rivD, float& rivX, float& rivY) {
    seaD = rivD = 1e9f;
    const uint8_t* kp = ShoreKinds(); if (!kp) return false;
    const std::vector<uint8_t>& kind = shoreKind;
    float px = (float)Rd<int32_t>(mm::PARTY_X), py = (float)Rd<int32_t>(mm::PARTY_X + 4);
    int cx = (int)floorf(px / 512) + 64, cy = 64 - (int)ceilf(py / 512);
    for (int y = std::max(0, cy - 10); y <= std::min(127, cy + 10); y++)
        for (int x = std::max(0, cx - 10); x <= std::min(127, cx + 10); x++) {
            uint8_t k = kind[y * 128 + x]; if (k != 1 && k != 2) continue;
            float x0 = (float)(x - 64) * 512, x1 = x0 + 512, y1 = (float)(64 - y) * 512, y0 = y1 - 512;
            float qx = std::max(x0, std::min(x1, px)), qy = std::max(y0, std::min(y1, py)), d = sqrtf((qx - px) * (qx - px) + (qy - py) * (qy - py));
            float dx = (x0 + x1) / 2 - px, dy = (y0 + y1) / 2 - py, l = sqrtf(dx * dx + dy * dy); if (l > 1) { dx /= l; dy /= l; } else { dx = 0; dy = 0; }
            if (k == 1 && d < seaD) { seaD = d; seaX = dx; seaY = dy; }
            if (k == 2 && d < rivD) { rivD = d; rivX = dx; rivY = dy; }
        }
    return true;
}
namespace o3 { extern std::set<uint64_t> hiddenFacets; void PlanMapModels(uint32_t models, int nm); }
static std::set<int> terrainTex;                                         // (8.58: the ground's pictures - what the sun shadows fall on)
static std::map<std::string, obj3d::Group> g_o3geo;                     // (8.58: the 3D objects' shapes, for their shadows too)
static void BuildOutdoor(wl::Geo& g) {
    terrainTex.clear();
    g.Clear(); shoreQ.clear(); nearWater.clear();
    uint32_t hm = Rd<uint32_t>(mm::OUTDOOR + 180), tm = Rd<uint32_t>(mm::OUTDOOR + 184);
    int16_t offs[4]; for (int i = 0; i < 4; i++) offs[i] = Rd<int16_t>(mm::OUTDOOR + 162 + 4 * i);
    int nTiles = Rd<int32_t>(mm::TILEBIN); uint32_t tiles = Rd<uint32_t>(mm::TILEBIN + 4);
    if (Readable((void*)(uintptr_t)hm, 16384) && Readable((void*)(uintptr_t)tm, 16384) && nTiles > 0 && Readable((void*)(uintptr_t)tiles, (size_t)nTiles * 0x1A))
        wl::AddTerrain(g, (const uint8_t*)(uintptr_t)hm, (const uint8_t*)(uintptr_t)tm, [&](int raw) {
            int idx = wl::TileIndex(raw, offs);
            if (idx < 0 || idx >= nTiles) return -1;
            const uint8_t* t = (const uint8_t*)(uintptr_t)tiles + idx * 0x1A;
            if (Get<uint16_t>(t + 24) & 0x40) return -1;                // NoDraw
            int b = TileBmp(t);
            g_groundUp = !(Get<uint16_t>(t + 24) & 0x02);                // (7.11: a ground tile - made real when loaded; not the water)
            Tex* bt = BitmapTex(b); g_groundUp = false; if (bt) terrainTex.insert(b);
            return bt ? b : -1;
        });
    if (tileFixed) Diag("GPU world: %d of %d ground tiles had another picture's number - taken by their own names: %s", tileFixed, tileChecked, tileFixEx.c_str());
    tileFixed = tileChecked = 0; tileFixEx.clear();
    {   // 7.62: which pictures the ground uses (render log, once per map) - name, number, picture size, water tile
        static uint32_t saidFor = 0; uint32_t sg = Rd<uint32_t>(mm::OUTDOOR + 180) ^ (uint32_t)nTiles;
        if (C == &ctxMain && sg != saidFor && !g.tris.empty()) {
            saidFor = sg; std::string l; int k = 0;
            for (auto& kv : g.tris) {
                if (kv.first < 0 || kv.first >= (1 << 20) || kv.second.empty()) continue;
                Tex* tx = BitmapTex(kv.first); char e[96];
                snprintf(e, sizeof e, "%s%s #%d %dx%d %u tris", k ? ", " : "", kv.first < (int)bmpName.size() ? bmpName[kv.first].c_str() : "?", kv.first, tx ? tx->w : 0, tx ? tx->h : 0, (unsigned)(kv.second.size() / 3));
                l += e; if (++k >= 14) break;
            }
            Diag("GPU world: ground pictures - %s", l.c_str());
        }
    }
    // the water under the shore tiles (their cyan is see-through): the map's water tile (tile flag 2), a little lower
    if (Readable((void*)(uintptr_t)hm, 16384) && Readable((void*)(uintptr_t)tm, 16384) && nTiles > 0 && Readable((void*)(uintptr_t)tiles, (size_t)nTiles * 0x1A)) {
        int water = -1;
        for (int i = 0; i < nTiles && water < 0; i++) {
            const uint8_t* t = (const uint8_t*)(uintptr_t)tiles + i * 0x1A;
            int bmp = TileBmp(t);
            if ((Get<uint16_t>(t + 24) & 0x02) && !(Get<uint16_t>(t + 24) & 0x40) && bmp >= 0 && BitmapTex(bmp)) {
                Tex* wt = BitmapTex(bmp); if (wt && !wt->cut) water = bmp;
            }
        }
        if (water >= 0) {
            // 4.44: the map's own water tiles lowered by the same 6 units as the water under the shores - at different
            // heights the step between them let the sky show through: white lines across the water
            auto wt = g.tris.find(water);
            if (wt != g.tris.end()) for (auto& v : wt->second) v.z -= 6;
            waterTexId = water;
            const uint8_t* hgt = (const uint8_t*)(uintptr_t)hm; const uint8_t* tl = (const uint8_t*)(uintptr_t)tm;
            auto H = [&](int x, int y) { return (float)hgt[y * 128 + x] * 32 - 6; };
            for (int y = 0; y < 127; y++)
                for (int x = 0; x < 127; x++) {
                    int idx = wl::TileIndex(tl[y * 128 + x], offs);
                    if (idx < 0 || idx >= nTiles) continue;
                    int b = TileBmp((const uint8_t*)(uintptr_t)tiles + idx * 0x1A);
                    Tex* tt = b >= 0 ? BitmapTex(b) : nullptr;
                    if (!tt || !tt->cut) continue;
                    float x0 = (float)(x - 64) * 512, x1 = x0 + 512, y0 = (float)(64 - y) * 512, y1 = y0 - 512;
                    wl::Vtx q[4] = {wl::Vtx(x0, y0, H(x, y), 0, 0), wl::Vtx(x1, y0, H(x + 1, y), 1, 0), wl::Vtx(x1, y1, H(x + 1, y + 1), 1, 1), wl::Vtx(x0, y1, H(x, y + 1), 0, 1)};
                    g.Poly(water, q, 4, nullptr, true);
                    ShoreQ sq; sq.bmp = b; for (int k = 0; k < 4; k++) { sq.q[k] = q[k]; sq.q[k].z += 1.5f; sq.q[k].nx = 0; sq.q[k].ny = 0; sq.q[k].nz = 1; }
                    sq.phase = (float)((x * 7 + y * 13) % 3);                         // (three waves along a shore, a little apart)
                    shoreQ.push_back(sq);
                }
        }
    }
    // 4.94: the world goes on past the map's edge - the ground slopes on outward and down under the sea, and the sea
    // reaches to the horizon (the bottom of the world showed there: the sky's clear colour under the edge)
    waterTris.clear(); seaTris.clear(); bedTris.clear(); islandTris.clear(); beachTris.clear(); reefTris.clear(); reeds.clear(); bedVerts.clear(); foamVerts.clear(); skinVerts.clear(); lifeVerts.clear(); life3dVerts.clear(); lifeItems.clear(); fishSchools.clear();
    if (Readable((void*)(uintptr_t)hm, 16384) && Readable((void*)(uintptr_t)tm, 16384) && nTiles > 0 && Readable((void*)(uintptr_t)tiles, (size_t)nTiles * 0x1A)) {
        const uint8_t* hgt = (const uint8_t*)(uintptr_t)hm; const uint8_t* tl = (const uint8_t*)(uintptr_t)tm;
        float seaZ = 1e9f;
        if (waterTexId >= 0) { auto wt = g.tris.find(waterTexId); if (wt != g.tris.end()) for (auto& v : wt->second) seaZ = std::min(seaZ, v.z); }
        if (seaZ > 1e8f) { seaZ = 1e9f; for (int i = 0; i < 128; i++) { seaZ = std::min({seaZ, hgt[i] * 32.0f, hgt[127 * 128 + i] * 32.0f, hgt[i * 128] * 32.0f, hgt[i * 128 + 127] * 32.0f}); } seaZ -= 60; }
        seaLevel = seaZ;
        auto cellTex = [&](int x, int y) { int idx = wl::TileIndex(tl[y * 128 + x], offs); if (idx < 0 || idx >= nTiles) return -1; int b = TileBmp((const uint8_t*)(uintptr_t)tiles + idx * 0x1A); return BitmapTex(b) ? b : -1; };
        // 6.20: MM6's sea maps are bordered by flat bare dirt (the map's filler, low ground out to its edge): it showed
        // as a wide brown band between the water and the sea beyond. On a map whose water reaches its edge, the flat
        // dirt within 20 tiles of the edge and joined to it is made water (as a water tile at its own height: its
        // ground taken away, a sea bed under it); slopes stay as banks, so the land runs down into it
        fillerSea.assign(127 * 127, 0);
        {
            auto nameIs = [&](int x, int y, const char* n) { int idx = wl::TileIndex(tl[y * 128 + x], offs); if (idx < 0 || idx >= nTiles) return false; return _strnicmp((const char*)(uintptr_t)tiles + idx * 0x1A, n, 16) == 0; };
            bool seaMap = false;
            for (int i = 0; i < 127 && !seaMap; i++) seaMap = cellTex(0, i) == waterTexId || cellTex(126, i) == waterTexId || cellTex(i, 0) == waterTexId || cellTex(i, 126) == waterTexId;
            if (seaMap && waterTexId >= 0 && g_cfg.realWater) {
                auto filler = [&](int x, int y) {
                    // 7.43: only dirt at the sea's own level (flat, no higher than the water) within 20 tiles of the edge - a
                    //  desert's low dirt (outc2) a little above the water was made into pools of water where ground is
                    if (std::min({x, y, 126 - x, 126 - y}) >= 20 || !nameIs(x, y, "dirttyl")) return false;
                    int a0 = hgt[y * 128 + x], a1 = hgt[y * 128 + x + 1], a2 = hgt[(y + 1) * 128 + x], a3 = hgt[(y + 1) * 128 + x + 1];
                    return std::max({a0, a1, a2, a3}) - std::min({a0, a1, a2, a3}) <= 1 && std::max({a0, a1, a2, a3}) * 32.0f <= seaZ + 8.0f;
                };
                std::vector<int> st;
                // (7.43: started only from edge dirt with the map's own water beside it - within 2 tiles)
                auto nearWater = [&](int x, int y) { for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) { int xx = x + i, yy = y + j; if (xx >= 0 && yy >= 0 && xx <= 126 && yy <= 126 && cellTex(xx, yy) == waterTexId) return true; } return false; };
                for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) if ((x == 0 || y == 0 || x == 126 || y == 126) && filler(x, y) && nearWater(x, y)) { fillerSea[y * 127 + x] = 1; st.push_back(y * 127 + x); }
                int n = (int)st.size();
                while (!st.empty()) {
                    int c = st.back(); st.pop_back(); int x = c % 127, y = c / 127;
                    const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                    for (int k = 0; k < 4; k++) { int nx = x + dx[k], ny = y + dy[k]; if (nx < 0 || ny < 0 || nx > 126 || ny > 126) continue; int q = ny * 127 + nx; if (fillerSea[q] || !filler(nx, ny)) continue; fillerSea[q] = 1; st.push_back(q); n++; }
                }
                Diag("GPU world: %d tiles of bare dirt at the map's edge made sea", n);
            }
        }
        const float OUTD = 4000.0f, low = seaZ - 160.0f;
        // the four edges: x = 0 / 127 (west / east), y = 0 / 127 (north / south)
        for (int side = 0; side < 4; side++)
            for (int i = 0; i < 127; i++) {
                int ax, ay, bx, by, cx, cy; float ox, oy;
                if (side == 0) { ax = 0; ay = i; bx = 0; by = i + 1; cx = 0; cy = i; ox = -1; oy = 0; }
                else if (side == 1) { ax = 127; ay = i; bx = 127; by = i + 1; cx = 126; cy = i; ox = 1; oy = 0; }
                else if (side == 2) { ax = i; ay = 0; bx = i + 1; by = 0; cx = i; cy = 0; ox = 0; oy = 1; }
                else { ax = i; ay = 127; bx = i + 1; by = 127; cx = i; cy = 126; ox = 0; oy = -1; }
                int tex = cellTex(cx, cy);
                if (tex < 0 || tex == waterTexId || fillerSea[cy * 127 + cx]) continue;   // (water at the edge: the sea goes on)
                float x0 = (float)(ax - 64) * 512, y0 = (float)(64 - ay) * 512, x1 = (float)(bx - 64) * 512, y1 = (float)(64 - by) * 512;
                float z0 = hgt[ay * 128 + ax] * 32.0f, z1 = hgt[by * 128 + bx] * 32.0f;
                wl::Vtx q[4] = {wl::Vtx(x0, y0, z0, 0, 0), wl::Vtx(x1, y1, z1, 1, 0), wl::Vtx(x1 + ox * OUTD, y1 + oy * OUTD, std::min(z1, low), 1, 8), wl::Vtx(x0 + ox * OUTD, y0 + oy * OUTD, std::min(z0, low), 0, 8)};
                g.Poly(tex, q, 4, nullptr, true);
            }
        // the sea all round, out to the far horizon (four big pieces around the map's square)
        const float E0 = -32768, E1 = 32256, F = 75000;    // (6.14: up to just inside the sky dome - the dome's painted far ocean goes on from there to the horizon)
        auto seaQuad = [&](float xa, float ya, float xb, float yb) {
            wl::Vtx q[4] = {wl::Vtx(xa, ya, seaZ, xa / 512, ya / 512), wl::Vtx(xb, ya, seaZ, xb / 512, ya / 512), wl::Vtx(xb, yb, seaZ, xb / 512, yb / 512), wl::Vtx(xa, yb, seaZ, xa / 512, yb / 512)};
            for (auto& v : q) { v.nx = 0; v.ny = 0; v.nz = 1; }
            seaTris.push_back(q[0]); seaTris.push_back(q[1]); seaTris.push_back(q[2]); seaTris.push_back(q[0]); seaTris.push_back(q[2]); seaTris.push_back(q[3]);
        };
        // 6.17: out to a circle round the map (not a square - its corners showed at the horizon as a bent edge)
        (void)seaQuad;
        {
            const int NS = 96; const float RO = 84000.0f, cxm = (E0 + E1) * 0.5f, cym = (-32256.0f + 32768.0f) * 0.5f;
            auto inner = [&](float a, float& x, float& y) {             // where a ray from the map's middle leaves its square
                float dx = cosf(a), dy = sinf(a), tx = dx > 0 ? (E1 - cxm) / dx : dx < 0 ? (E0 - cxm) / dx : 1e9f, ty = dy > 0 ? (32768.0f - cym) / dy : dy < 0 ? (-32256.0f - cym) / dy : 1e9f;
                float t = std::min(tx, ty); x = cxm + dx * t; y = cym + dy * t;
            };
            for (int i = 0; i < NS; i++) {
                float a0 = 6.2831853f * i / NS, a1 = 6.2831853f * (i + 1) / NS, ix0, iy0, ix1, iy1;
                inner(a0, ix0, iy0); inner(a1, ix1, iy1);
                float ox0 = cxm + cosf(a0) * RO, oy0 = cym + sinf(a0) * RO, ox1 = cxm + cosf(a1) * RO, oy1 = cym + sinf(a1) * RO;
                wl::Vtx q[4] = {wl::Vtx(ix0, iy0, seaZ, ix0 / 512, iy0 / 512), wl::Vtx(ox0, oy0, seaZ, ox0 / 512, oy0 / 512), wl::Vtx(ox1, oy1, seaZ, ox1 / 512, oy1 / 512), wl::Vtx(ix1, iy1, seaZ, ix1 / 512, iy1 / 512)};
                for (auto& v : q) { v.nx = 0; v.ny = 0; v.nz = 1; }
                seaTris.push_back(q[0]); seaTris.push_back(q[1]); seaTris.push_back(q[2]); seaTris.push_back(q[0]); seaTris.push_back(q[2]); seaTris.push_back(q[3]);
            }
        }
        // 6.18 / 6.19: distant islands on the sea round the map, like the Bahamas: low, wide cays - a white sand beach
        // all round, green scrub and palms over a gentle rise, a few taller hills - each set in a ring of bright
        // shallow turquoise water (the reef) fading into the deeper sea. Real 3D ground, lit by RTX Remix.
        {
            uint32_t ms = (uint32_t)Rd<uint32_t>(mm::OUTDOOR + 216) * 2654435761u ^ 0x15A7Du;
            auto hr = [&](uint32_t k) { uint32_t x = ms + k * 0x9E3779B9u; x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return (x & 0xFFFF) / 65535.0f; };
            const float cxm = (E0 + E1) * 0.5f, cym = 256.0f;
            int nI = 10 + (int)(hr(1) * 6);
            for (int k = 0; k < nI; k++) {
                float a = 6.2831853f * (k + 0.15f + 0.7f * hr(10 + k)) / nI, dist = 50000.0f + 22000.0f * hr(30 + k);
                bool tall = hr(90 + k) < 0.3f;
                float sx = 3500.0f + 8000.0f * hr(50 + k), sy = sx * (0.35f + 0.5f * hr(55 + k)), rot = 6.2831853f * hr(60 + k);   // (long and narrow, as cays are)
                float ix = cxm + cosf(a) * dist, iy = cym + sinf(a) * dist, top = tall ? 900.0f + 1500.0f * hr(70 + k) : 220.0f + 420.0f * hr(70 + k);
                if (dist + std::max(sx, sy) * 1.5f > 82000.0f) dist = 82000.0f - std::max(sx, sy) * 1.5f, ix = cxm + cosf(a) * dist, iy = cym + sinf(a) * dist;
                const int RS = 10, SG = 48;
                auto edgeOf = [&](float ang) { return 0.78f + 0.44f * sky::Fbm(cosf(ang) * 2.5f + k * 7.1f, sinf(ang) * 2.5f + k * 3.3f, 4, 90 + k); };
                auto Hf = [&](float rr, float ang) {                       // rr 1 = the island's waterline
                    float t = rr / edgeOf(ang); if (t >= 1.0f) return -40.0f - 200.0f * (t - 1.0f);
                    if (t > 0.86f) return 30.0f * (1.0f - t) / 0.14f;          // (the beach: nearly flat, just above the water)
                    float u = (0.86f - t) / 0.86f; u = u * u * (3 - 2 * u);
                    return 30.0f + u * top * (0.75f + 0.5f * sky::Fbm(cosf(ang) * 4 + rr * 3, sinf(ang) * 4 + k, 4, 120 + k));
                };
                auto P = [&](float rr, float ang, float& x, float& y) { float lx = cosf(ang) * rr * sx, ly = sinf(ang) * rr * sy; x = ix + lx * cosf(rot) - ly * sinf(rot); y = iy + lx * sinf(rot) + ly * cosf(rot); };
                auto V = [&](int r, int sg) {
                    float rr = 1.15f * r / RS, ang = 6.2831853f * sg / SG, x, y; P(rr, ang, x, y);
                    return wl::Vtx(x, y, seaZ + Hf(rr, ang), x / 1600.0f, y / 1600.0f);
                };
                for (int r = 0; r < RS; r++) for (int sg = 0; sg < SG; sg++) {
                    wl::Vtx q[4] = {V(r, sg), V(r + 1, sg), V(r + 1, sg + 1), V(r, sg + 1)};
                    float ux = q[1].x - q[0].x, uy = q[1].y - q[0].y, uz = q[1].z - q[0].z, vx = q[3].x - q[0].x, vy = q[3].y - q[0].y, vz = q[3].z - q[0].z;
                    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, nl = sqrtf(nx * nx + ny * ny + nz * nz) + 1e-6f;
                    if (nz < 0) { nx = -nx; ny = -ny; nz = -nz; }
                    for (auto& v : q) { v.nx = nx / nl; v.ny = ny / nl; v.nz = nz / nl; }
                    float zm = (q[0].z + q[1].z + q[2].z + q[3].z) * 0.25f - seaZ;
                    auto& dst = zm < 70.0f ? beachTris : islandTris;           // (low ground sand, the rest green)
                    dst.push_back(q[0]); dst.push_back(q[1]); dst.push_back(q[2]);
                    if (r > 0) { dst.push_back(q[0]); dst.push_back(q[2]); dst.push_back(q[3]); }   // (6.51: none of zero size at the island's middle - RTX Remix's smooth normals crashed on them)
                }
                // the reef: a ring of shallow water round it, bright turquoise at the beach fading out (u: 0 inner, 1 outer)
                for (int sg = 0; sg < SG; sg++) {
                    float a0 = 6.2831853f * sg / SG, a1 = 6.2831853f * (sg + 1) / SG, x0, y0, x1, y1, x2, y2, x3, y3;
                    P(edgeOf(a0) * 0.97f, a0, x0, y0); P(edgeOf(a1) * 0.97f, a1, x1, y1); P(edgeOf(a1) * 1.9f, a1, x2, y2); P(edgeOf(a0) * 1.9f, a0, x3, y3);
                    wl::Vtx q[4] = {wl::Vtx(x0, y0, seaZ + 4, 0.02f, 0.5f), wl::Vtx(x1, y1, seaZ + 4, 0.02f, 0.5f), wl::Vtx(x2, y2, seaZ + 4, 0.98f, 0.5f), wl::Vtx(x3, y3, seaZ + 4, 0.98f, 0.5f)};
                    reefTris.push_back(q[0]); reefTris.push_back(q[1]); reefTris.push_back(q[2]); reefTris.push_back(q[0]); reefTris.push_back(q[2]); reefTris.push_back(q[3]);
                }
            }
        }
        // the map's own water: drawn on its own (with waves near the eye), over a bed below it
        // 4.97: one flat water level for the whole map (4.92 - 4.96 laid the water under the shore tiles along the
        // land's slope: sheets of water on the beaches, the land floating over gaps), and under it a bed that runs on
        // from the land - down from the shore into the deep (the land touches the water; no sky below anywhere)
        if (g_cfg.realWater && waterTexId >= 0) {
            auto wt = g.tris.find(waterTexId);
            if (wt != g.tris.end()) g.tris.erase(wt);
            // the water level: the water tiles' usual height
            std::vector<int> hs;
            std::vector<uint8_t> wet(127 * 127, 0);                          // 1 water tile, 2 shore tile
            std::set<int> wetBmps, waterBmps;
            std::vector<BedV> slopeBed; std::vector<int> slopeCell;                                      // (5.14: water pictures on sloping ground -> the bed)
            for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) {
                int idx = wl::TileIndex(tl[y * 128 + x], offs); if (idx < 0 || idx >= nTiles) continue;
                const uint8_t* t = (const uint8_t*)(uintptr_t)tiles + idx * 0x1A;
                int b = TileBmp(t); Tex* tt = b >= 0 ? BitmapTex(b) : nullptr;
                // (5.04: 5.03 took flags 0x100 / 0x200 for water too - they are not: hills became water. Water is flag 2,
                //  or a picture named as water ("wtr...") that is not cut out - nearly all water, not marked so)
                // (5.05: and not by picture names either - hills still came out as water; only MM6's own water mark)
                // (5.05: and flat - a water tile's four corners at one height; a sloping tile is never water, whatever it
                //  is marked: the water lay over the hillsides)
                int h0 = hgt[y * 128 + x], h1 = hgt[y * 128 + x + 1], h2 = hgt[(y + 1) * 128 + x], h3 = hgt[(y + 1) * 128 + x + 1];
                bool flat = std::max({h0, h1, h2, h3}) - std::min({h0, h1, h2, h3}) <= 3;
                if (b == waterTexId || ((Get<uint16_t>(t + 24) & 0x02) && !(tt && tt->cut))) waterBmps.insert(b);
                if (!fillerSea.empty() && fillerSea[y * 127 + x]) { wet[y * 127 + x] = 1; continue; }   // (6.20; not counted in the usual level)
                if (flat && (b == waterTexId || ((Get<uint16_t>(t + 24) & 0x02) && !(tt && tt->cut)))) { wet[y * 127 + x] = 1; hs.push_back(hgt[y * 128 + x]); wetBmps.insert(b); }
                else if (tt && tt->cut) wet[y * 127 + x] = 2;
            }
            // (4.98: every water tile's picture goes - the map's water uses more than one, and the others stayed in the
            //  terrain at nearly the same height as the new water: the two flickered in turns, the old water "coming back")
            // (5.14: not the whole picture - its sloping cells are ground under the bed's texture, not holes: the
            //  water's pictures on a slope were taken away with the rest and left dark gaps between the beach and the bed)
            for (int b : waterBmps) {
                auto it = g.tris.find(b); if (it == g.tris.end()) continue;
                const std::vector<wl::Vtx>& v = it->second;
                for (size_t i = 0; i + 2 < v.size(); i += 3) {
                    float sxv = 0, syv = 0; for (int k = 0; k < 3; k++) { sxv += v[i + k].x / 512.0f + 64; syv += 64 - v[i + k].y / 512.0f; }
                    int cxi = (int)floorf(sxv / 3), cyi = (int)floorf(syv / 3);
                    if (cxi >= 0 && cyi >= 0 && cxi < 127 && cyi < 127 && wet[cyi * 127 + cxi] != 0) continue;   // (water / bed drawn there)
                    for (int k = 0; k < 3; k++) { const wl::Vtx& p = v[i + k]; slopeBed.push_back({p.x, p.y, p.z, p.nx, p.ny, p.nz, 0xFFFFFFFFu, p.x / 600.0f, p.y / 600.0f}); }
                    slopeCell.push_back(cyi * 127 + cxi);
                }
                g.tris.erase(it);
            }
            // (5.03: and any ground triangle of a water cell, whatever its picture - one lay 6 units over the new water,
            //  "a texture sitting on top of the water")
            for (auto& kv : g.tris) {
                std::vector<wl::Vtx>& v = kv.second; std::vector<wl::Vtx> keep; keep.reserve(v.size()); bool any = false;
                for (size_t i = 0; i + 2 < v.size(); i += 3) {
                    bool terr = true; float sxv = 0, syv = 0;
                    for (int k = 0; k < 3; k++) {
                        const wl::Vtx& p = v[i + k]; float gx = p.x / 512.0f + 64, gy = 64 - p.y / 512.0f;
                        int ix = (int)lroundf(gx), iy = (int)lroundf(gy);
                        if (fabsf(gx - ix) > 0.001f || fabsf(gy - iy) > 0.001f || ix < 0 || iy < 0 || ix > 127 || iy > 127 || fabsf(p.z - hgt[iy * 128 + ix] * 32.0f) > 0.5f) { terr = false; break; }
                        sxv += gx; syv += gy;
                    }
                    int cxi = (int)floorf(sxv / 3), cyi = (int)floorf(syv / 3);
                    if (terr && cxi >= 0 && cyi >= 0 && cxi < 127 && cyi < 127 && wet[cyi * 127 + cxi] == 1) { any = true; continue; }
                    keep.push_back(v[i]); keep.push_back(v[i + 1]); keep.push_back(v[i + 2]);
                }
                if (any) v.swap(keep);
            }
            float wz = seaLevel;
            if (!hs.empty()) { std::nth_element(hs.begin(), hs.begin() + hs.size() / 2, hs.end()); wz = hs[hs.size() / 2] * 32.0f - 6; }   // (5.27: 6 under the ground - 1.5 let the water over low ground)
            seaLevel = wz;
            for (auto& v : seaTris) v.z = wz;
            // 5.01: the water level per corner, from the map's own water tiles (a river runs downhill: 4.97 - 5.00's one
            // level for the whole map flooded the banks above it and left water under the ground below it). Each corner
            // of a water tile has its tile's height; the corners around (up to three tiles out) take the nearest one's.
            const float NONE = -1e9f;
            std::vector<float> lev(128 * 128, NONE); std::vector<int> ld(128 * 128, 1 << 20), q;
            for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) if (wet[y * 127 + x] == 1) {
                const int cx[4] = {x, x + 1, x + 1, x}, cy[4] = {y, y, y + 1, y + 1};
                for (int k = 0; k < 4; k++) { int c = cy[k] * 128 + cx[k]; float h = hgt[c] * 32.0f - 6; if (ld[c] != 0) { ld[c] = 0; lev[c] = h; q.push_back(c); } else lev[c] = std::min(lev[c], h); }
            }
            for (size_t i = 0; i < q.size(); i++) {
                int c = q[i], x = c % 128, y = c / 128; if (ld[c] >= 3) continue;
                const int dx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, dy[8] = {0, 0, 1, -1, 1, -1, 1, -1};
                for (int k = 0; k < 8; k++) { int nx = x + dx[k], ny = y + dy[k]; if (nx < 0 || ny < 0 || nx > 127 || ny > 127) continue; int n = ny * 128 + nx; if (ld[n] > ld[c] + 1) { ld[n] = ld[c] + 1; lev[n] = lev[c]; q.push_back(n); } }
            }
            // where the water stands: water tiles; shore tiles and cells next to the water whose ground dips under the
            // level at one of their corners (the ground above the level hides the water there - it stays in its banks)
            for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) {
                uint8_t& w = wet[y * 127 + x]; if (w == 1) continue;
                const int cx[4] = {x, x + 1, x + 1, x}, cy[4] = {y, y, y + 1, y + 1};
                bool has = true, under = false;
                for (int k = 0; k < 4; k++) { int c = cy[k] * 128 + cx[k]; if (lev[c] == NONE) has = false; else if (hgt[c] * 32.0f < lev[c] - 2) under = true; }
                // (5.15: a shore tile far from the water tiles: the bed under it, no water - 5.14 gave it water at the
                //  map's usual level, which stood over the beach there)
                if (!has || !under) { if (w == 2 && has) {} else if (w == 2) { w = 4; continue; } else { w = 0; continue; } }
                if (w != 2) w = 3;
            }
            // 6.55: reeds on the banks, as the Graphics Enhancer has them (its 50_Reeds, its own pictures): land of grass,
            // dirt, swamp or jungle next to the map's own water (not the dirt made sea); stands of one to six clumps here
            // and there, now and then a field, by a noise pattern - rich stretches and bare ones, fewer at the sea
            reeds.clear();
            {
                auto H = [](uint32_t a) { a ^= a >> 16; a *= 0x7feb352d; a ^= a >> 15; a *= 0x846ca68b; a ^= a >> 16; return (a & 0xFFFFFF) / 16777215.0f; };
                auto nm = [&](int x, int y, std::string& n) {
                    int idx = wl::TileIndex(tl[y * 128 + x], offs); if (idx < 0 || idx >= nTiles) return false;
                    char b[17] = {}; memcpy(b, (const char*)(uintptr_t)tiles + idx * 0x1A, 16); n = wl::Lower(b); return true;
                };
                auto land = [&](const std::string& n) { for (const char* p2 : {"gras", "grdr", "dirt", "swm", "trop"}) if (n.compare(0, strlen(p2), p2) == 0) return true; return false; };
                auto realWet = [&](int x, int y) { if (x < 0 || y < 0 || x > 126 || y > 126) return 0; int w2 = wet[y * 127 + x]; if (!w2 || w2 == 4) return 0; if (!fillerSea.empty() && fillerSea[y * 127 + x]) return 0; return w2; };
                auto gz = [&](float gx, float gy) {
                    int x = std::max(0, std::min(126, (int)floorf(gx))), y = std::max(0, std::min(126, (int)floorf(gy))); float fx = gx - x, fy = gy - y;
                    return ((hgt[y * 128 + x] * (1 - fx) + hgt[y * 128 + x + 1] * fx) * (1 - fy) + (hgt[(y + 1) * 128 + x] * (1 - fx) + hgt[(y + 1) * 128 + x + 1] * fx) * fy) * 32.0f;
                };
                auto noise = [&](float x, float y) {                       // value noise, 6 tiles a cell
                    float gx = x / 6.0f, gy = y / 6.0f; int x0 = (int)floorf(gx), y0 = (int)floorf(gy); float fx = gx - x0, fy = gy - y0;
                    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
                    auto v = [&](int a, int b) { return H((uint32_t)(a * 73856093) ^ (uint32_t)(b * 19349663) ^ 0x5EEDu); };
                    return (v(x0, y0) * (1 - fx) + v(x0 + 1, y0) * fx) * (1 - fy) + (v(x0, y0 + 1) * (1 - fx) + v(x0 + 1, y0 + 1) * fx) * fy;
                };
                for (int y = 1; y < 126; y++) for (int x = 1; x < 126; x++) {
                    if (wet[y * 127 + x] == 1 || wet[y * 127 + x] == 3) continue;
                    std::string n; if (!nm(x, y, n) || !land(n)) continue;
                    int a0 = hgt[y * 128 + x], a1 = hgt[y * 128 + x + 1], a2 = hgt[(y + 1) * 128 + x], a3 = hgt[(y + 1) * 128 + x + 1];
                    if (std::max({a0, a1, a2, a3}) - std::min({a0, a1, a2, a3}) > 4) continue;   // (not on steep banks)
                    float wx = 0, wy = 0; int nw = 0, sea = 0;                 // the way to the water
                    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int w2 = realWet(x + dx, y + dy); if (w2) { wx += dx; wy += dy; nw++; if (std::min({x + dx, y + dy, 126 - x - dx, 126 - y - dy}) < 24) sea++; } }
                    if (!nw) continue;
                    float nz = noise((float)x, (float)y), dens = nz * nz * (sea * 2 > nw ? 0.5f : 1.0f);
                    uint32_t cs = (uint32_t)(y * 127 + x) * 2654435761u;
                    bool field = nz > 0.82f;
                    if (!field && H(cs) > dens * 0.9f) continue;
                    int clumps = field ? 5 + (int)(H(cs + 1) * 6) : 1 + (int)(H(cs + 2) * 6);
                    float wl2 = sqrtf(wx * wx + wy * wy) + 1e-3f; wx /= wl2; wy /= wl2;
                    float cx = x + 0.5f + wx * 0.32f, cy = y + 0.5f + wy * 0.32f;   // (the cell's side towards the water)
                    for (int k = 0; k < clumps; k++) {
                        float ox = (H(cs + 10 + k) - 0.5f) * (field ? 0.9f : 0.45f), oy = (H(cs + 30 + k) - 0.5f) * (field ? 0.9f : 0.45f);
                        float gx = cx + ox, gy = cy + oy;
                        ReedC r2; r2.x = (gx - 64) * 512.0f; r2.y = (64 - gy) * 512.0f; r2.z = gz(gx, gy) - 4.0f;
                        r2.s = 0.55f + 0.5f * H(cs + 50 + k); r2.rot = H(cs + 70 + k) * 3.14159f; r2.ph = H(cs + 90 + k) * 6.2831853f;
                        reeds.push_back(r2);
                    }
                }
                Diag("GPU world: %u reed clumps on the banks", (unsigned)reeds.size());
            }
            // the waves calm towards the land: distance (in corners) from ground above the water
            std::vector<int> dist(128 * 128, 1 << 20); q.clear();
            // (5.02: a water tile's own corners are water, not ground - MM6 keeps the water tiles' ground 6 above the
            //  water drawn: 5.01 took them for banks, raised the bed to the ground there and laid it over the water)
            std::vector<uint8_t> isWater(128 * 128, 0);
            for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) if (wet[y * 127 + x] == 1) { isWater[y * 128 + x] = isWater[y * 128 + x + 1] = isWater[(y + 1) * 128 + x] = isWater[(y + 1) * 128 + x + 1] = 1; }
            for (int c = 0; c < 128 * 128; c++) if (!isWater[c] && (lev[c] == NONE || hgt[c] * 32.0f >= lev[c] + 2)) { dist[c] = 0; q.push_back(c); }
            for (size_t i = 0; i < q.size(); i++) {
                int c = q[i], x = c % 128, y = c / 128;
                const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; k++) { int nx = x + dx[k], ny = y + dy[k]; if (nx < 0 || ny < 0 || nx > 127 || ny > 127) continue; int n = ny * 128 + nx; if (dist[n] > dist[c] + 1) { dist[n] = dist[c] + 1; q.push_back(n); } }
            }
            nearWater.assign(128 * 128, 0); for (int c = 0; c < 128 * 128; c++) nearWater[c] = lev[c] != NONE;
            waveCalm.assign(128 * 128, 0);
            for (int c = 0; c < 128 * 128; c++) waveCalm[c] = (uint8_t)(dist[c] <= 1 ? 0 : dist[c] == 2 ? 110 : 255);   // (5.26: still one corner out from the land - the waves came up through the beach)   // 0 at the shore .. 255 two corners out
            auto L = [&](int x, int y) { float l = lev[y * 128 + x]; return l == NONE ? wz : l; };
            // (6.20: the sea round the map starts at the height of the water at the map's edge - the dirt made sea
            //  stands higher than the map's usual water - and goes down to it far out, too gently to see)
            for (auto& v : seaTris) {
                float gx = v.x / 512.0f + 64, gy = 64 - v.y / 512.0f;
                bool onEdge = (fabsf(gx) < 0.01f || fabsf(gx - 127) < 0.01f || fabsf(gy) < 0.01f || fabsf(gy - 127) < 0.01f) && gx > -0.01f && gx < 127.01f && gy > -0.01f && gy < 127.01f;
                if (!onEdge) continue;
                gx = std::max(0.0f, std::min(127.0f, gx)); gy = std::max(0.0f, std::min(127.0f, gy));
                int x0 = std::min(126, (int)floorf(gx)), y0 = std::min(126, (int)floorf(gy)); float fx = gx - x0, fy = gy - y0;
                float l = (L(x0, y0) * (1 - fx) + L(x0 + 1, y0) * fx) * (1 - fy) + (L(x0, y0 + 1) * (1 - fx) + L(x0 + 1, y0 + 1) * fx) * fy;
                v.z = std::max(wz, l);
            }
            // the bed: the ground's own height where it is above the water; below, gently deeper away from land
            std::vector<uint8_t> fillerCorner(128 * 128, 0);
            if (fillerSea.size() == 127 * 127) for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) if (fillerSea[y * 127 + x]) fillerCorner[y * 128 + x] = fillerCorner[y * 128 + x + 1] = fillerCorner[(y + 1) * 128 + x] = fillerCorner[(y + 1) * 128 + x + 1] = 1;
            auto bedZ = [&](int x, int y) { float h = hgt[y * 128 + x] * 32.0f; int d = dist[y * 128 + x]; if (d == 0) return h - 4.0f;
                // (5.16: a shelf - the bed curves up to meet the shore: a few units under the water by the land, deeper
                //  step by step out to 180. 5.03 - 5.15 put it 120 - 200 down at every water corner: a sudden drop at the
                //  shore, the water there dark, as if in the beach's shadow)
                // (5.17: as deep as before out in the water (160 - 200), only the first corners off the shore rising to it)
                float f = d == 1 ? 30.0f : d == 2 ? 120.0f : d == 3 ? 160.0f : 200.0f;
                if (g_cfg.dx9Output == 2 && d > 4) f = std::min(900.0f, 200.0f + 70.0f * (d - 4));
                // 7.33: the bed lower - it sat high under the clear water (a raised sand floor near the shore): deeper
                //  everywhere off the shore ([Display] SeaBedDepth, percent, 160)
                { static float bk = -1; if (bk < 0) bk = std::max(50, std::min(400, (int)GetPrivateProfileIntA("Display", "SeaBedDepth", 160, (ExeDirPath() + "MM6_DX9.ini").c_str()))) / 100.0f; f = std::min(1200.0f, f * bk); }   // (6.38: RTX - deeper and deeper away from land)
                if (fillerCorner[y * 128 + x] && g_cfg.dx9Output != 2) f = std::min(f, 60.0f);   // (6.22: the dirt made sea a shallow bank; 6.40: in RTX as deep as the rest, so it reads as sea)
                // (6.25: RTX - never more than 90 under the water: RTX Remix's translucent water takes up the light on its
                //  way down through deep water and back, and deep water came out dark, the bed showing dimly through)
                return std::min(h - 2.0f, L(x, y) - f); };
            bedVerts.clear(); waterTris.clear(); shoreQ.clear(); waterDepth.clear(); foamVerts.clear(); skinVerts.clear(); lifeVerts.clear(); life3dVerts.clear(); lifeItems.clear(); fishSchools.clear();
            // 5.18: the bed meets the land exactly at the shore line - wherever the shore tiles' picture is solid (and
            // on all ground) a lattice of 8 points a tile is "land"; the bed rises to just under the ground at the
            // land's edge and slopes down away from it (0.4 a unit) until it reaches its usual depth. Tiles where that
            // matters are drawn 8 x 8 finer; the rest as before. (A gap between the beach's edge and the bed below
            // it showed as a dark band - the beach's shadow on the bed.)
            const int S = 8, NL = 127 * S + 1;                                 // (5.23: 8 a tile again - 5.21 / 5.22's 16 made a bed of
            //  millions of vertices on big waters: the game stalled on loading; the edge is still found exactly)
            std::vector<uint8_t> solid((size_t)NL * NL, 0);
            std::vector<float> bz(128 * 128); for (int yy = 0; yy < 128; yy++) for (int xx = 0; xx < 128; xx++) bz[yy * 128 + xx] = bedZ(xx, yy);
            for (int cy0 = 0; cy0 < 127; cy0++) for (int cx0 = 0; cx0 < 127; cx0++) {
                int w = wet[cy0 * 127 + cx0];
                if (w == 1 || w == 3) continue;
                Tex* tt = nullptr;
                if (w == 2 || w == 4) { int idx = wl::TileIndex(tl[cy0 * 128 + cx0], offs); if (idx >= 0 && idx < nTiles) { int b = TileBmp((const uint8_t*)(uintptr_t)tiles + idx * 0x1A); tt = b >= 0 ? BitmapTex(b) : nullptr; } }
                for (int j = 0; j <= S; j++) for (int i = 0; i <= S; i++) {
                    bool sol = true;
                    if (w == 2 || w == 4) { sol = false; if (tt && tt->cutMask.size() == 32 * 32) { int mx = std::min(31, i * 32 / S), my = std::min(31, j * 32 / S); sol = tt->cutMask[my * 32 + mx] >= 128; } }
                    if (sol) solid[(size_t)(cy0 * S + j) * NL + cx0 * S + i] = 1;
                }
            }
            std::vector<int> dd((size_t)NL * NL);
            for (size_t i = 0; i < dd.size(); i++) dd[i] = solid[i] ? 0 : 1 << 20;
            auto DD = [&](int i, int j) { return (i < 0 || j < 0 || i >= NL || j >= NL) ? (1 << 20) : dd[(size_t)j * NL + i]; };
            for (int j = 0; j < NL; j++) for (int i = 0; i < NL; i++) { int& v = dd[(size_t)j * NL + i]; if (!v) continue; v = std::min({v, DD(i - 1, j) + 3, DD(i, j - 1) + 3, DD(i - 1, j - 1) + 4, DD(i + 1, j - 1) + 4}); }
            for (int j = NL - 1; j >= 0; j--) for (int i = NL - 1; i >= 0; i--) { int& v = dd[(size_t)j * NL + i]; if (!v) continue; v = std::min({v, DD(i + 1, j) + 3, DD(i, j + 1) + 3, DD(i + 1, j + 1) + 4, DD(i - 1, j + 1) + 4}); }
            // 5.21: MM6's shore tiles as they are (5.20's sloping land looked wrong); only the bed rises, to the very
            // edge of the beach picture: the distance from each lattice point to the nearest solid texel of the shore
            // pictures (32 a tile) or plain ground, measured exactly near the shore; the bed is 1 unit under the
            // ground at the edge and goes down 0.5 a unit from 4 units out
            auto cellOf = [&](int cx0, int cy0, Tex*& tt) -> int {           // 0 water, 1 ground, 2 shore picture
                tt = nullptr; if (cx0 < 0 || cy0 < 0 || cx0 > 126 || cy0 > 126) return 0;
                int w = wet[cy0 * 127 + cx0]; if (w == 1 || w == 3) return 0; if (w == 0) return 1;
                int idx = wl::TileIndex(tl[cy0 * 128 + cx0], offs); if (idx < 0 || idx >= nTiles) return 0;
                int b = TileBmp((const uint8_t*)(uintptr_t)tiles + idx * 0x1A); tt = b >= 0 ? BitmapTex(b) : nullptr;
                return tt && tt->cutMask.size() == 32 * 32 ? 2 : 0;
            };
            // (5.22: kinds and pictures looked up once; only the mask texels within 64 units searched - 5.21 searched
            //  whole neighbouring tiles for every point near the shore: minutes of loading, the game seemed frozen)
            std::vector<uint8_t> ck(127 * 127); std::vector<Tex*> ct(127 * 127, nullptr);
            for (int cy0 = 0; cy0 < 127; cy0++) for (int cx0 = 0; cx0 < 127; cx0++) { Tex* tt; ck[cy0 * 127 + cx0] = (uint8_t)cellOf(cx0, cy0, tt); ct[cy0 * 127 + cx0] = tt; }
            { double r = 0, g = 0, b = 0, n = 0; for (int c = 0; c < 127 * 127; c++) if (ck[c] == 2 && ct[c] && ct[c]->avgCol) { uint32_t a = ct[c]->avgCol; r += (a >> 16) & 255; g += (a >> 8) & 255; b += a & 255; n++; }
              bedTint = n > 0 ? ((uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n)) : 0; }
            auto maskSolid = [&](int gmx, int gmy) {                          // a texel of the whole map's mask (32 a tile)
                if (gmx < 0 || gmy < 0 || gmx >= 127 * 32 || gmy >= 127 * 32) return false;
                int c = (gmy >> 5) * 127 + (gmx >> 5); int k = ck[c];
                return k == 1 || (k == 2 && ct[c]->cutMask[(gmy & 31) * 32 + (gmx & 31)] >= 128);
            };
            auto exactDist = [&](int I, int J) {                              // in world units, up to 64
                float px = I * 32.0f / S, py = J * 32.0f / S, best = 64.0f;  // (in mask texels, 16 units each)
                int x0 = (int)floorf(px) - 4, y0 = (int)floorf(py) - 4;
                for (int my = y0; my <= y0 + 8; my++) for (int mx = x0; mx <= x0 + 8; mx++) {
                    if (!maskSolid(mx, my)) continue;
                    float dx = (mx + 0.5f - px) * 16.0f, dy = (my + 0.5f - py) * 16.0f;
                    best = std::min(best, std::max(0.0f, sqrtf(dx * dx + dy * dy) - 8.0f));
                }
                return best;
            };
            std::vector<float> exd((size_t)NL * NL, -1.0f);
            auto distAt = [&](int I, int J) {
                int c = dd[(size_t)J * NL + I]; if (c == 0) return 0.0f;
                float step = 512.0f / S; if (c / 3.0f * step > 64.0f) return c / 3.0f * step;
                float& e = exd[(size_t)J * NL + I]; if (e < 0) e = exactDist(I, J); return e;
            };
            auto latZ = [&](int i, int j, float& lin) {                       // the bed at a lattice point
                int cx0 = std::min(126, i / S), cy0 = std::min(126, j / S); float fx = (i - cx0 * S) / (float)S, fy = (j - cy0 * S) / (float)S;
                auto bil = [&](float a, float b, float c, float d2) { return (a * (1 - fx) + b * fx) * (1 - fy) + (d2 * (1 - fx) + c * fx) * fy; };
                lin = bil(bz[cy0 * 128 + cx0], bz[cy0 * 128 + cx0 + 1], bz[(cy0 + 1) * 128 + cx0 + 1], bz[(cy0 + 1) * 128 + cx0]);
                float gz = bil(hgt[cy0 * 128 + cx0] * 32.0f, hgt[cy0 * 128 + cx0 + 1] * 32.0f, hgt[(cy0 + 1) * 128 + cx0 + 1] * 32.0f, hgt[(cy0 + 1) * 128 + cx0] * 32.0f);
                float z = std::max(lin, gz - 1.0f - 0.9f * std::max(0.0f, distAt(i, j) - 4.0f));   // (7.33: drops away from the shore faster, 0.9 a unit - was 0.5)
                // (5.24: never above the water where there is water - the bed stood out of it, the water ran under the
                //  beach's edge. The water is 2 under the ground now (was 6): the bed meets the edge 4 under it)
                int w = wet[cy0 * 127 + cx0];
                if (w == 1 || w == 2 || w == 3) { float lw = bil(L(cx0, cy0), L(cx0 + 1, cy0), L(cx0 + 1, cy0 + 1), L(cx0, cy0 + 1)); z = std::min(z, lw - 2.0f); }
                return z;
            };
            bedFine.assign(127 * 127, 0);
            for (int cy0 = 0; cy0 < 127; cy0++) for (int cx0 = 0; cx0 < 127; cx0++) {
                if (!wet[cy0 * 127 + cx0]) continue;
                bool f = false;
                for (int j = 0; j <= S && !f; j++) for (int i = 0; i <= S && !f; i++) { float lin; float z = latZ(cx0 * S + i, cy0 * S + j, lin); if (z > lin + 0.5f) f = true; }
                bedFine[cy0 * 127 + cx0] = f;
            }
            auto FineBedCell = [&](int cx0, int cy0) {
                BedV p[S + 1][S + 1];
                for (int j = 0; j <= S; j++) for (int i = 0; i <= S; i++) {
                    int I = cx0 * S + i, J = cy0 * S + j; float lin;
                    float z = latZ(I, J, lin), lx, rx, uy, dy;
                    lx = latZ(std::max(0, I - 1), J, lin); rx = latZ(std::min(NL - 1, I + 1), J, lin); uy = latZ(I, std::max(0, J - 1), lin); dy = latZ(I, std::min(NL - 1, J + 1), lin);
                    float step = 512.0f / S, gx = (rx - lx) / (2 * step), gy = -(dy - uy) / (2 * step), nl = sqrtf(gx * gx + gy * gy + 1);
                    float wx2 = (cx0 - 64) * 512.0f + i * step, wy2 = (64 - cy0) * 512.0f - j * step;
                    float ll = L(std::min(127, (int)lroundf(I / (float)S)), std::min(127, (int)lroundf(J / (float)S)));
                    float depth = std::max(0.0f, ll - z), k2 = std::max(0.7f, 1.0f - depth / 900.0f);
                    p[j][i] = {wx2, wy2, z, -gx / nl, -gy / nl, 1 / nl, D3DCOLOR_XRGB((int)(255 * k2), (int)(255 * std::min(1.0f, k2 * 1.04f)), (int)(255 * std::min(1.0f, k2 * 1.08f))), wx2 / 600.0f, wy2 / 600.0f};
                }
                for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) {
                    bedVerts.push_back(p[j][i]); bedVerts.push_back(p[j][i + 1]); bedVerts.push_back(p[j + 1][i + 1]);
                    bedVerts.push_back(p[j][i]); bedVerts.push_back(p[j + 1][i + 1]); bedVerts.push_back(p[j + 1][i]);
                }
            };
            for (int y = 0; y < 127; y++) for (int x = 0; x < 127; x++) {
                int w = wet[y * 127 + x]; if (!w) continue;
                float x0 = (float)(x - 64) * 512, x1 = x0 + 512, y0 = (float)(64 - y) * 512, y1 = y0 - 512;
                if (w != 4) {
                // (6.34: the texture's place by the world, not 0 - 1 a tile: scaled, it broke at every tile's edge - seams)
                wl::Vtx wq[4] = {wl::Vtx(x0, y0, L(x, y), (float)x, (float)y), wl::Vtx(x1, y0, L(x + 1, y), (float)x + 1, (float)y), wl::Vtx(x1, y1, L(x + 1, y + 1), (float)x + 1, (float)y + 1), wl::Vtx(x0, y1, L(x, y + 1), (float)x, (float)y + 1)};
                for (auto& v : wq) { v.nx = 0; v.ny = 0; v.nz = 1; }
                waterTris.push_back(wq[0]); waterTris.push_back(wq[1]); waterTris.push_back(wq[2]); waterTris.push_back(wq[0]); waterTris.push_back(wq[2]); waterTris.push_back(wq[3]);
                {
                    const int ex2[4] = {x, x + 1, x + 1, x}, ey2[4] = {y, y, y + 1, y + 1}; float dd[4];
                    for (int k = 0; k < 4; k++) { dd[k] = std::max(0.0f, L(ex2[k], ey2[k]) - std::min(hgt[ey2[k] * 128 + ex2[k]] * 32.0f, bedZ(ex2[k], ey2[k]))); }
                    waterDepth.push_back(dd[0]); waterDepth.push_back(dd[1]); waterDepth.push_back(dd[2]); waterDepth.push_back(dd[0]); waterDepth.push_back(dd[2]); waterDepth.push_back(dd[3]);
                }
                if (w == 2) {
                    int b = TileBmp((const uint8_t*)(uintptr_t)tiles + wl::TileIndex(tl[y * 128 + x], offs) * 0x1A);
                    ShoreQ sq; sq.bmp = b; for (int k = 0; k < 4; k++) { sq.q[k] = wq[k]; sq.q[k].z += 0.8f; sq.q[k].u -= (float)x; sq.q[k].v -= (float)y; }   // (the shore picture: 0 - 1 a tile) sq.phase = (float)((x * 7 + y * 13) % 3); shoreQ.push_back(sq);
                }
                }
                if (!bedFine.empty() && bedFine[y * 127 + x]) { FineBedCell(x, y); continue; }
                const int cx[4] = {x, x + 1, x + 1, x}, cy[4] = {y, y, y + 1, y + 1};
                BedV bv[4];
                for (int k = 0; k < 4; k++) {
                    int X = cx[k], Y = cy[k];
                    float z = bedZ(X, Y);
                    float gx = (bedZ(std::min(127, X + 1), Y) - bedZ(std::max(0, X - 1), Y)) / 1024.0f, gy = -(bedZ(X, std::min(127, Y + 1)) - bedZ(X, std::max(0, Y - 1))) / 1024.0f;
                    float nl = sqrtf(gx * gx + gy * gy + 1);
                    float depth = std::max(0.0f, L(X, Y) - z), k2 = std::max(0.7f, 1.0f - depth / 900.0f);   // (5.07: light - seen through the water)
                    float wx2 = (float)(X - 64) * 512, wy2 = (float)(64 - Y) * 512;
                    bv[k] = {wx2, wy2, z, -gx / nl, -gy / nl, 1 / nl, D3DCOLOR_XRGB((int)(255 * k2), (int)(255 * std::min(1.0f, k2 * 1.04f)), (int)(255 * std::min(1.0f, k2 * 1.08f))), wx2 / 600.0f, wy2 / 600.0f};
                }
                bedVerts.push_back(bv[0]); bedVerts.push_back(bv[1]); bedVerts.push_back(bv[2]); bedVerts.push_back(bv[0]); bedVerts.push_back(bv[2]); bedVerts.push_back(bv[3]);
            }
            // 5.28: the beach's edge goes down into the water as one smooth ribbon of the beach itself: the edge of
            // every shore picture traced between its texels (where its alpha crosses half, so it follows the smoothed
            // edge, not the texel steps), the pieces joined into one line with one direction at every joint; from 16
            // units inside the edge (just over the beach, hiding its cut edge) it curves down to 1 under the water 8
            // units outside. The beach's own picture, no alpha cut-out on it: the same ground going down - not
            // 5.27's separate pieces standing off the edge.
            {
                auto maskA = [&](int gmx, int gmy) -> float {
                    if (gmx < 0 || gmy < 0 || gmx >= 127 * 32 || gmy >= 127 * 32) return 0.0f;
                    int c = (gmy >> 5) * 127 + (gmx >> 5); int k = ck[c];
                    return k == 1 ? 255.0f : k == 2 ? (float)ct[c]->cutMask[(gmy & 31) * 32 + (gmx & 31)] : 0.0f;
                };
                auto gzAt = [&](float gx, float gy) {
                    int x = std::max(0, std::min(126, (int)floorf(gx))), y = std::max(0, std::min(126, (int)floorf(gy))); float fx = gx - x, fy = gy - y;
                    return ((hgt[y * 128 + x] * (1 - fx) + hgt[y * 128 + x + 1] * fx) * (1 - fy) + (hgt[(y + 1) * 128 + x] * (1 - fx) + hgt[(y + 1) * 128 + x + 1] * fx) * fy) * 32.0f;
                };
                auto bedAt = [&](float gx, float gy) {                         // the bed's height (grid units), from its lattice
                    float li = std::max(0.0f, std::min((float)(NL - 1), gx * S)), lj = std::max(0.0f, std::min((float)(NL - 1), gy * S));
                    int i0 = std::min(NL - 2, (int)floorf(li)), j0 = std::min(NL - 2, (int)floorf(lj)); float fx = li - i0, fy = lj - j0, lin;
                    float a = latZ(i0, j0, lin), b = latZ(i0 + 1, j0, lin), c = latZ(i0 + 1, j0 + 1, lin), d3 = latZ(i0, j0 + 1, lin);
                    return (a * (1 - fx) + b * fx) * (1 - fy) + (d3 * (1 - fx) + c * fx) * fy;
                };
                struct Seg { float ax, ay, bx, by; int cx, cy, bmp; float nx, ny; };
                std::vector<Seg> segs; std::map<int64_t, std::pair<float, float>> nrm;
                auto keyOf = [](float x, float y) { return ((int64_t)lroundf(x * 256.0f) << 32) ^ (int64_t)(uint32_t)lroundf(y * 256.0f); };
                for (int cy0 = 0; cy0 < 127; cy0++) for (int cx0 = 0; cx0 < 127; cx0++) {
                    if (ck[cy0 * 127 + cx0] != 2) continue;
                    int idx = wl::TileIndex(tl[cy0 * 128 + cx0], offs); if (idx < 0 || idx >= nTiles) continue;
                    int bmp = TileBmp((const uint8_t*)(uintptr_t)tiles + idx * 0x1A); if (bmp < 0) continue;
                    // (5.51: single texels again - 5.50's 2 x 2 squares made the edge angular; the pieces are joined into lines,
                    //  smoothed and thinned out below instead, which keeps the count as low as 5.50's)
                    for (int my = cy0 * 32; my < cy0 * 32 + 32; my++) for (int mx = cx0 * 32; mx < cx0 * 32 + 32; mx++) {
                        float va = maskA(mx, my), vb = maskA(mx + 1, my), vc = maskA(mx + 1, my + 1), vd = maskA(mx, my + 1);
                        int cs = (va >= 128 ? 1 : 0) | (vb >= 128 ? 2 : 0) | (vc >= 128 ? 4 : 0) | (vd >= 128 ? 8 : 0); if (cs == 0 || cs == 15) continue;
                        float x0 = mx + 0.5f, y0 = my + 0.5f;
                        auto cross = [](float p, float q) { float d = q - p; return fabsf(d) < 1e-3f ? 0.5f : std::max(0.0f, std::min(1.0f, (128.0f - p) / d)); };
                        float T[2] = {x0 + cross(va, vb), y0}, R[2] = {x0 + 1, y0 + cross(vb, vc)}, B[2] = {x0 + cross(vd, vc), y0 + 1}, Lf[2] = {x0, y0 + cross(va, vd)};
                        auto sg = [&](const float* p1, const float* p2) {
                            float nx = -(p2[1] - p1[1]), ny = p2[0] - p1[0], nl = sqrtf(nx * nx + ny * ny); if (nl < 1e-4f) return;
                            nx /= nl; ny /= nl;
                            float mxm = (p1[0] + p2[0]) * 0.5f, mym = (p1[1] + p2[1]) * 0.5f;
                            if (maskA((int)floorf(mxm + nx * 0.7f), (int)floorf(mym + ny * 0.7f)) >= 128) { nx = -nx; ny = -ny; }
                            segs.push_back(Seg{p1[0], p1[1], p2[0], p2[1], cx0, cy0, bmp, nx, ny});
                        };
                        switch (cs) {
                            case 1: case 14: sg(Lf, T); break;   case 2: case 13: sg(T, R); break;
                            case 4: case 11: sg(R, B); break;    case 8: case 7: sg(B, Lf); break;
                            case 3: case 12: sg(Lf, R); break;   case 6: case 9: sg(T, B); break;
                            case 5: sg(Lf, T); sg(R, B); break;  case 10: sg(T, R); sg(B, Lf); break;
                        }
                    }
                }

                // 5.51: the traced pieces joined into lines (shared ends), smoothed twice ([1 2 1] along the line - the round
                // edge of 5.28 - 5.49, without its texel wobble) and thinned to a point every 2.5 texels (40 units): as few
                // pieces as 5.50's coarse squares, but following the curve. One direction (towards the water) per line, by
                // the vote of its pieces; at every kept point the normal of the smoothed line there.
                size_t rawCount = segs.size();
                {
                    std::vector<Seg> raw; raw.swap(segs);
                    std::unordered_map<int64_t, std::vector<int>> at; at.reserve(raw.size() * 2 + 16);
                    for (int i = 0; i < (int)raw.size(); i++) { at[keyOf(raw[i].ax, raw[i].ay)].push_back(i); at[keyOf(raw[i].bx, raw[i].by)].push_back(i); }
                    std::vector<char> used(raw.size(), 0);
                    std::deque<std::pair<float, float>> dq; std::deque<int> ds;
                    std::vector<float> PX, PY, QX, QY; std::vector<int> SI;
                    const float STEP = 2.5f;
                    for (int s0 = 0; s0 < (int)raw.size(); s0++) {
                        if (used[s0]) continue;
                        used[s0] = 1; dq.clear(); ds.clear();
                        dq.push_back({raw[s0].ax, raw[s0].ay}); dq.push_back({raw[s0].bx, raw[s0].by}); ds.push_back(s0);
                        for (int dirn = 0; dirn < 2; dirn++) for (;;) {
                            std::pair<float, float> e = dirn == 0 ? dq.back() : dq.front();
                            int64_t ke = keyOf(e.first, e.second);
                            auto it = at.find(ke); int nxt = -1;
                            if (it != at.end()) for (int j : it->second) if (!used[j]) { nxt = j; break; }
                            if (nxt < 0) break;
                            used[nxt] = 1; const Seg& g = raw[nxt];
                            std::pair<float, float> o = keyOf(g.ax, g.ay) == ke ? std::make_pair(g.bx, g.by) : std::make_pair(g.ax, g.ay);
                            if (dirn == 0) { dq.push_back(o); ds.push_back(nxt); } else { dq.push_front(o); ds.push_front(nxt); }
                        }
                        int n = (int)dq.size();
                        bool closed = n > 3 && keyOf(dq.front().first, dq.front().second) == keyOf(dq.back().first, dq.back().second);
                        if (closed) n--;                               // (the last point is the first again)
                        PX.resize(n); PY.resize(n); QX.resize(n); QY.resize(n); SI.assign(ds.begin(), ds.end());
                        for (int i = 0; i < n; i++) { PX[i] = dq[i].first; PY[i] = dq[i].second; }
                        // which side is the water: the pieces' own normals against the line's left side
                        float vote = 0;
                        for (int i = 0; i < (int)SI.size(); i++) {
                            int a = i % n, b = (i + 1) % n; if (!closed && i + 1 >= n) break;
                            float tx = PX[b] - PX[a], ty = PY[b] - PY[a];
                            vote += -ty * raw[SI[i]].nx + tx * raw[SI[i]].ny;
                        }
                        float side = vote >= 0 ? 1.0f : -1.0f;
                        for (int pass = 0; pass < 2 && n >= 3; pass++) {
                            for (int i = 0; i < n; i++) {
                                if (!closed && (i == 0 || i == n - 1)) { QX[i] = PX[i]; QY[i] = PY[i]; continue; }
                                int a = (i + n - 1) % n, b = (i + 1) % n;
                                QX[i] = (PX[a] + 2 * PX[i] + PX[b]) * 0.25f; QY[i] = (PY[a] + 2 * PY[i] + PY[b]) * 0.25f;
                            }
                            PX.swap(QX); PY.swap(QY);
                        }
                        auto nrmAt = [&](int i, float& nx, float& ny) {
                            int a = closed ? (i + n - 1) % n : std::max(0, i - 1), b = closed ? (i + 1) % n : std::min(n - 1, i + 1);
                            float tx = PX[b] - PX[a], ty = PY[b] - PY[a], tl = sqrtf(tx * tx + ty * ty);
                            if (tl < 1e-5f) { nx = raw[SI[std::min(i, (int)SI.size() - 1)]].nx; ny = raw[SI[std::min(i, (int)SI.size() - 1)]].ny; return; }
                            nx = -ty / tl * side; ny = tx / tl * side;
                        };
                        // the kept points (closed: around and back to the first)
                        std::vector<int> keep; keep.push_back(0);
                        float acc = 0; int last = closed ? n : n - 1;
                        for (int i = 1; i <= last; i++) {
                            int c = i % n, p0 = (i - 1) % n;
                            acc += sqrtf((PX[c] - PX[p0]) * (PX[c] - PX[p0]) + (PY[c] - PY[p0]) * (PY[c] - PY[p0]));
                            if (acc >= STEP || i == last) { keep.push_back(c); acc = 0; }
                        }
                        if (closed && keep.size() > 2 && keep[keep.size() - 2] != 0) {
                            // (a last stretch shorter than half a step: its point dropped, the line closes on the first)
                            int k2 = keep[keep.size() - 2];
                            float dx = PX[0] - PX[k2], dy = PY[0] - PY[k2];
                            if (keep.size() > 3 && sqrtf(dx * dx + dy * dy) < STEP * 0.5f) keep.erase(keep.end() - 2);
                        }
                        for (size_t k = 0; k < keep.size(); k++) {
                            float nx, ny; nrmAt(keep[k], nx, ny);
                            auto& nn = nrm[keyOf(PX[keep[k]], PY[keep[k]])]; nn.first += nx; nn.second += ny;
                        }
                        for (size_t k = 0; k + 1 < keep.size(); k++) {
                            int a = keep[k], b = keep[k + 1]; if (a == b) continue;
                            float mxm = (PX[a] + PX[b]) * 0.5f / 32.0f, mym = (PY[a] + PY[b]) * 0.5f / 32.0f;
                            int scx = std::max(0, std::min(126, (int)floorf(mxm))), scy = std::max(0, std::min(126, (int)floorf(mym)));
                            segs.push_back(Seg{PX[a], PY[a], PX[b], PY[b], scx, scy, raw[SI[std::min(a, (int)SI.size() - 1)]].bmp, 0, 0});
                        }
                    }
                }
                for (const Seg& sgm : segs) {
                    const float ends[2][2] = {{sgm.ax, sgm.ay}, {sgm.bx, sgm.by}};
                    // (5.29: four rows - 32 units inside just under the beach (no seam line, no step), at the edge 1.5 down,
                    //  8 out 5 down, 20 out 12 down: a smooth curve well into the water)
                    // (5.30: level with the beach - the very same height - from 32 units inside to 10 outside its traced edge
                    //  (wherever its drawn edge falls in that, it lies on this: no step, no gap, no shadow), then down: 6 at
                    //  20 out (the water), 14 at 34 out)
                    // (5.31: and on down into the bed - 3 under it 50 units out: the bend and the bed touch, no gap under the
                    //  bend's foot to cast a shadow)
                    // (5.32: in the bed's own texture (world-wide, one for all shores - 5.28 - 5.31 used each tile's beach
                    //  picture: stretched, bluish, stepped where tiles met), just under the beach where it is hidden (32 units
                    //  in: 0.3 under - no seam line), 1 under at 6 units out, under the water 13 out, into the bed further)
                    const float off[5] = {-2.0f, 0.4f, 0.8f, 2.1f, 3.1f};
                    BedV row[5][2]; wl::Vtx foamRow[3][2], skinRow[4][2]; bool foamOk = false;
                    auto q0u = [](float px, float py) { return (px + py) / 9.0f; };   // (along the shore, roughly)
                    for (int e = 0; e < 2; e++) {
                        auto& n = nrm[keyOf(ends[e][0], ends[e][1])]; float nl = sqrtf(n.first * n.first + n.second * n.second); float nx = nl > 1e-4f ? n.first / nl : 0, ny = nl > 1e-4f ? n.second / nl : 0;
                        float g0 = gzAt(ends[e][0] / 32.0f, ends[e][1] / 32.0f);
                        for (int k = 0; k < 5; k++) {
                            float px = ends[e][0] + nx * off[k], py = ends[e][1] + ny * off[k], gx = px / 32.0f, gy = py / 32.0f;
                            float z = k == 0 ? gzAt(gx, gy) - 0.3f : k == 1 ? g0 - 1.0f : k == 2 ? g0 - 7.0f : 0;   // (5.34: as 5.32 - 5.33 dropped it at once: the gap and its shadow came back)
                            if (k >= 3) { float bd = bedAt(gx, gy); z = k == 3 ? std::min(g0 - 14.0f, bd - 1.0f) : std::min(g0 - 16.0f, bd - 3.0f); }
                            float sl = k == 0 ? 0.0f : 0.4f;
                            float wxp = (gx - 64) * 512.0f, wyp = (64 - gy) * 512.0f;
                            row[k][e] = {wxp, wyp, z, nx * sl, -ny * sl, sqrtf(1 - sl * sl), 0xFFFFFFFFu, wxp / 600.0f, wyp / 600.0f};
                        }
                        // 5.30: the shore's foam - a band on the water along the edge, from where the beach goes under
                        int wc = wet[std::min(126, sgm.cy) * 127 + std::min(126, sgm.cx)];
                        if (wc == 1 || wc == 2 || wc == 3) {
                            // (5.34: three rows - the foam lies ON the bed where the bed is still above the water (the light strip
                            //  between beach and water is covered with foam), on the water further out)
                            const float fo3[3] = {-0.4f, 0.8f, 3.0f}, fv[3] = {0.0f, 0.3f, 1.0f};
                            // the bed's height along the bend (as its rows above), to lay the water and the foam over it
                            auto ribZ = [&](float o, float gx, float gy) {
                                const float ro[3] = {-2.0f, 0.4f, 0.8f}; float rz0 = gzAt(gx, gy) - 0.3f, rz1 = g0 - 1.0f, rz2 = g0 - 7.0f;
                                if (o <= ro[0]) return rz0; if (o <= ro[1]) return rz0 + (rz1 - rz0) * (o - ro[0]) / (ro[1] - ro[0]);
                                if (o <= ro[2]) return rz1 + (rz2 - rz1) * (o - ro[1]) / (ro[2] - ro[1]); return -1e9f;
                            };
                            auto lwAt = [&](float gx, float gy) {
                                int lx = std::max(0, std::min(126, (int)floorf(gx))), ly = std::max(0, std::min(126, (int)floorf(gy))); float fx = gx - lx, fy = gy - ly;
                                return (L(lx, ly) * (1 - fx) + L(lx + 1, ly) * fx) * (1 - fy) + (L(lx, ly + 1) * (1 - fx) + L(lx + 1, ly + 1) * fx) * fy;
                            };
                            // 5.35: a skin of water over the bed where the bed is still above the water (the thin light line between
                            // the water and the beach): from under the beach's edge out to where the bed goes under
                            const float so[4] = {-1.0f, 0.2f, 0.6f, 1.2f};   // (5.36: wider - from 16 units under the beach to 19 out)
                            for (int k = 0; k < 4; k++) {
                                float px = ends[e][0] + nx * so[k], py = ends[e][1] + ny * so[k], gx = px / 32.0f, gy = py / 32.0f;
                                float z = std::max(lwAt(gx, gy) + 0.2f, ribZ(so[k], gx, gy) + 0.5f);
                                wl::Vtx q((gx - 64) * 512.0f, (64 - gy) * 512.0f, z, (gx - 64) * 1.0f, (64 - gy) * 1.0f); q.nx = 0; q.ny = 0; q.nz = 1; skinRow[k][e] = q;
                            }
                            for (int k = 0; k < 3; k++) {
                                float px = ends[e][0] + nx * fo3[k], py = ends[e][1] + ny * fo3[k], gx = px / 32.0f, gy = py / 32.0f;
                                float z = std::max(lwAt(gx, gy) + 0.6f, ribZ(fo3[k], gx, gy) + 0.6f);
                                wl::Vtx q((gx - 64) * 512.0f, (64 - gy) * 512.0f, z, (q0u(px, py)), fv[k]);
                                q.nx = 0; q.ny = 0; q.nz = 1; foamRow[k][e] = q;
                            }
                            foamOk = true;
                        }
                    }
                    if (false && foamOk) for (int k = 0; k < 3; k++) { auto SV = [&](const wl::Vtx& v) { skinVerts.push_back({v.x, v.y, v.z, 0, 0, 1, 0xFFE1EBFFu, v.u, v.v}); }; SV(skinRow[k][0]); SV(skinRow[k][1]); SV(skinRow[k + 1][1]); SV(skinRow[k][0]); SV(skinRow[k + 1][1]); SV(skinRow[k + 1][0]); }
                    if (foamOk) for (int k = 0; k < 2; k++) { foamVerts.push_back(foamRow[k][0]); foamVerts.push_back(foamRow[k][1]); foamVerts.push_back(foamRow[k + 1][1]); foamVerts.push_back(foamRow[k][0]); foamVerts.push_back(foamRow[k + 1][1]); foamVerts.push_back(foamRow[k + 1][0]); }
                    for (int k = 0; k < 4; k++) { bedVerts.push_back(row[k][0]); bedVerts.push_back(row[k][1]); bedVerts.push_back(row[k + 1][1]); bedVerts.push_back(row[k][0]); bedVerts.push_back(row[k + 1][1]); bedVerts.push_back(row[k + 1][0]); }
                }
                Diag("GPU world: shore edges - %u pieces taking the beaches down into the water (traced %u)", (unsigned)segs.size(), (unsigned)rawCount);
                // 5.40: life on the bed - starfish, shells, sea urchins, sand dollars, corals, stones lying on it and
                // seaweed standing up from it, scattered by each tile's own dice (the same every time); and schools of
                // little fish over the deeper parts
                {
                    auto H = [](int a, int b, int c) { uint32_t h = (uint32_t)a * 73856093u ^ (uint32_t)b * 19349663u ^ (uint32_t)c * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (h & 0xFFFFFF) / 16777216.0f; };
                    auto cellUV = [](int idx, float& u0, float& v0) { u0 = (idx % 4) * 0.25f; v0 = (idx / 4) * 0.25f; };
                    size_t nflat = 0, nweed = 0, nreef = 0, npatch = 0;
                    // 5.48: the 3D life recorded (where, what, how big) - its shapes are made only near the eye (5.46 made them
                    // all at once, ran into its triangle limit after the first reefs at the top of the map: most reefs and
                    // seaweed never showed)
                    auto Lying3D = [&](float wx, float wy, float bz, float sz, int seed, int kind) { lifeItems.push_back({wx, wy, bz, sz, 0, seed, (uint8_t)kind, 0}); };
                    auto Upright3D = [&](float wx, float wy, float bz, float ht, float wd, int seed, int kind) { lifeItems.push_back({wx, wy, bz, ht, wd, seed, (uint8_t)kind, 1}); };
                    for (int cy0 = 0; cy0 < 127; cy0++) for (int cx0 = 0; cx0 < 127; cx0++) {
                        int w = wet[cy0 * 127 + cx0]; if (w != 1 && w != 3) continue;
                        int cnt = H(cx0, cy0, 1) < 0.08f ? 1 : 0;                       // (5.45: few things alone - most life is in the reefs and meadows)
                        for (int k = 0; k < cnt; k++) {
                            float gx = cx0 + 0.08f + 0.84f * H(cx0, cy0, 10 + k), gy = cy0 + 0.08f + 0.84f * H(cx0, cy0, 20 + k);
                            float bz = bedAt(gx, gy), lw = (L(cx0, cy0) + L(cx0 + 1, cy0) + L(cx0, cy0 + 1) + L(cx0 + 1, cy0 + 1)) * 0.25f;
                            if (lw - bz < 25.0f) continue;                                   // (under the water only)
                            float wx2 = (gx - 64) * 512.0f, wy2 = (64 - gy) * 512.0f, rot = H(cx0, cy0, 30 + k) * 6.2831853f;
                            float pick = H(cx0, cy0, 40 + k);
                            // atlas: 0 starfish, 1 scallop shell, 2 sea urchin, 3 sand dollar, 4 coral, 5 stone, 6 seaweed, 7 fish
                            int kind = pick < 0.2f ? 0 : pick < 0.38f ? 1 : pick < 0.5f ? 2 : pick < 0.6f ? 3 : pick < 0.72f ? 4 : pick < 0.82f ? 5 : 6;
                            float u0, v0; cellUV(kind, u0, v0);
                            if (kind != 6) {
                                float sz = (kind == 4 ? 55.0f : kind == 5 ? 40.0f : 22.0f) * (0.7f + 0.6f * H(cx0, cy0, 50 + k));
                                if (kind == 4 || kind == 5) Lying3D(wx2, wy2, bz, sz, (int)(rot * 991.0f), kind); else {   // (5.46: corals and stones in 3D)
                                float c = cosf(rot) * sz * 0.5f, sn = sinf(rot) * sz * 0.5f;
                                float px[4] = {-c + sn, c + sn, c - sn, -c - sn}, py[4] = {-sn - c, sn - c, sn + c, -sn + c};
                                float uu[4] = {u0, u0 + 0.25f, u0 + 0.25f, u0}, vv[4] = {v0, v0, v0 + 0.25f, v0 + 0.25f};
                                wl::Vtx q[4];
                                for (int t = 0; t < 4; t++) { q[t] = wl::Vtx(wx2 + px[t], wy2 + py[t], bz + 0.8f, uu[t], vv[t]); q[t].nx = 0; q[t].ny = 0; q[t].nz = 1; }
                                lifeVerts.push_back(q[0]); lifeVerts.push_back(q[1]); lifeVerts.push_back(q[2]); lifeVerts.push_back(q[0]); lifeVerts.push_back(q[2]); lifeVerts.push_back(q[3]);
                                }
                                nflat++;
                            } else {
                                // seaweed: a few crossed upright quads, up to just under the water
                                float ht = std::min(lw - bz - 8.0f, 45.0f + 70.0f * H(cx0, cy0, 60 + k)), wd = 26.0f;
                                Upright3D(wx2, wy2, bz, ht, wd, (int)(rot * 997.0f), 6);
                                nweed++;
                            }
                        }
                        // 5.43: a seaweed meadow now and then - a large patch of tall seaweed (and fish in it)
                        if (H(cx0, cy0, 150) < 0.012f) {
                            float pgx = cx0 + 0.5f, pgy = cy0 + 0.5f; int m = 14 + (int)(H(cx0, cy0, 151) * 20);
                            for (int k = 0; k < m; k++) {
                                float gx = pgx + (H(cx0, cy0, 1000 + k) - 0.5f) * 0.8f, gy = pgy + (H(cx0, cy0, 1100 + k) - 0.5f) * 0.8f;   // (5.45: close together)
                                if (gx < 0.5f || gy < 0.5f || gx > 126.5f || gy > 126.5f) continue;
                                int ix = (int)gx, iy = (int)gy; int ww = wet[std::min(126, iy) * 127 + std::min(126, ix)]; if (ww != 1 && ww != 3) continue;
                                float bz = bedAt(gx, gy), lw = (L(ix, iy) + L(ix + 1, iy) + L(ix, iy + 1) + L(ix + 1, iy + 1)) * 0.25f;
                                if (lw - bz < 30.0f) continue;
                                float wx2 = (gx - 64) * 512.0f, wy2 = (64 - gy) * 512.0f, rot = H(cx0, cy0, 1200 + k) * 6.2831853f, u0, v0; cellUV(6, u0, v0);
                                float ht = std::min(lw - bz - 6.0f, 60.0f + 110.0f * H(cx0, cy0, 1300 + k)), wd = 30.0f + 16.0f * H(cx0, cy0, 1400 + k);
                                Upright3D(wx2, wy2, bz, ht, wd, (int)(rot * 997.0f), 6);
                                nweed++;
                            }
                            float bz = bedAt(pgx, pgy), lw = (L(cx0, cy0) + L(cx0 + 1, cy0 + 1)) * 0.5f;
                            if (lw - bz > 50.0f) fishSchools.push_back({(pgx - 64) * 512.0f, (64 - pgy) * 512.0f, bz + (lw - bz) * 0.6f, 90.0f + 100.0f * H(cx0, cy0, 152), 0.3f * (H(cx0, cy0, 153) < 0.5f ? -1.0f : 1.0f), H(cx0, cy0, 154) * 6.2831853f, 5 + (int)(H(cx0, cy0, 155) * 8)});
                            npatch++;
                        }
                        // a reef now and then: a cluster of corals (lying and standing), stones and seaweed
                        if (H(cx0, cy0, 70) < 0.008f) {                                   // (5.50: ~1 water tile in 125 - 5.48 made a thousand reefs on a map)                                    // (5.43: more reefs, larger)
                            float rgx = cx0 + 0.5f, rgy = cy0 + 0.5f;
                            int m = 22 + (int)(H(cx0, cy0, 71) * 20);
                            for (int k = 0; k < m; k++) {
                                float gx = rgx + (H(cx0, cy0, 200 + k) - 0.5f) * 0.75f, gy = rgy + (H(cx0, cy0, 300 + k) - 0.5f) * 0.75f;   // (5.45: close together)
                                if (gx < 0.5f || gy < 0.5f || gx > 126.5f || gy > 126.5f) continue;
                                { int ww = wet[std::min(126, (int)gy) * 127 + std::min(126, (int)gx)]; if (ww != 1 && ww != 3) continue; }
                                float bz = bedAt(gx, gy), lw = (L(cx0, cy0) + L(cx0 + 1, cy0) + L(cx0, cy0 + 1) + L(cx0 + 1, cy0 + 1)) * 0.25f;
                                if (lw - bz < 30.0f) continue;
                                float wx2 = (gx - 64) * 512.0f, wy2 = (64 - gy) * 512.0f, rot = H(cx0, cy0, 400 + k) * 6.2831853f, pk = H(cx0, cy0, 500 + k);
                                int kind = pk < 0.4f ? 4 : pk < 0.52f ? 5 : pk < 0.6f ? 2 : pk < 0.66f ? 0 : pk < 0.72f ? 1 : 6;   // (coral, stone, urchin, starfish, shell, seaweed)
                                float u0, v0; cellUV(kind, u0, v0);
                                bool upright = kind == 6 || (kind == 4 && pk < 0.2f);
                                if (!upright) {
                                    float sz = (kind == 4 ? 110.0f : kind == 5 ? 70.0f : 30.0f) * (0.6f + 0.9f * H(cx0, cy0, 600 + k));
                                if (kind == 4 || kind == 5) Lying3D(wx2, wy2, bz, sz, (int)(rot * 991.0f), kind); else {   // (5.46: corals and stones in 3D)
                                    float c = cosf(rot) * sz * 0.5f, sn = sinf(rot) * sz * 0.5f;
                                    float px[4] = {-c + sn, c + sn, c - sn, -c - sn}, py[4] = {-sn - c, sn - c, sn + c, -sn + c};
                                    float uu[4] = {u0, u0 + 0.25f, u0 + 0.25f, u0}, vv[4] = {v0, v0, v0 + 0.25f, v0 + 0.25f};
                                    wl::Vtx q[4]; for (int t = 0; t < 4; t++) { q[t] = wl::Vtx(wx2 + px[t], wy2 + py[t], bz + 0.8f + k * 0.05f, uu[t], vv[t]); q[t].nx = 0; q[t].ny = 0; q[t].nz = 1; }
                                    lifeVerts.push_back(q[0]); lifeVerts.push_back(q[1]); lifeVerts.push_back(q[2]); lifeVerts.push_back(q[0]); lifeVerts.push_back(q[2]); lifeVerts.push_back(q[3]);
                                    }
                                nflat++;
                                } else {
                                    float ht = std::min(lw - bz - 8.0f, (kind == 4 ? 60.0f : 70.0f) + 90.0f * H(cx0, cy0, 700 + k)), wd = kind == 4 ? 80.0f : 34.0f;
                                    Upright3D(wx2, wy2, bz, ht, wd, (int)(rot * 997.0f), kind);
                                    nweed++;
                                }
                            }
                            // (5.45: seaweed growing all round the reef)
                            for (int k = 0; k < 14; k++) {
                                float a0 = k / 14.0f * 6.2831853f + H(cx0, cy0, 1500 + k) * 0.4f, rr = 0.42f + 0.15f * H(cx0, cy0, 1600 + k);
                                float gx = rgx + cosf(a0) * rr, gy = rgy + sinf(a0) * rr;
                                if (gx < 0.5f || gy < 0.5f || gx > 126.5f || gy > 126.5f) continue;
                                int ww = wet[std::min(126, (int)gy) * 127 + std::min(126, (int)gx)]; if (ww != 1 && ww != 3) continue;
                                float bz = bedAt(gx, gy), lw = (L(cx0, cy0) + L(cx0 + 1, cy0) + L(cx0, cy0 + 1) + L(cx0 + 1, cy0 + 1)) * 0.25f;
                                if (lw - bz < 30.0f) continue;
                                float wx2 = (gx - 64) * 512.0f, wy2 = (64 - gy) * 512.0f, rot = H(cx0, cy0, 1700 + k) * 6.2831853f, u0, v0; cellUV(6, u0, v0);
                                float ht = std::min(lw - bz - 6.0f, 60.0f + 90.0f * H(cx0, cy0, 1800 + k)), wd = 32.0f;
                                Upright3D(wx2, wy2, bz, ht, wd, (int)(rot * 997.0f), 6);
                                nweed++;
                            }
                            nreef++;
                            // fish around a reef, always
                            float bz = bedAt(rgx, rgy), lw = (L(cx0, cy0) + L(cx0 + 1, cy0 + 1)) * 0.5f;
                            if (lw - bz > 40.0f) for (int fsn = 0; fsn < 2 + (int)(H(cx0, cy0, 76) * 2); fsn++)
                                fishSchools.push_back({(rgx - 64) * 512.0f + (H(cx0, cy0, 77 + fsn) - 0.5f) * 120.0f, (64 - rgy) * 512.0f + (H(cx0, cy0, 80 + fsn) - 0.5f) * 120.0f, bz + (lw - bz) * (0.35f + 0.3f * H(cx0, cy0, 83 + fsn)),
                                                       60.0f + 110.0f * H(cx0, cy0, 72 + fsn), (0.25f + 0.25f * H(cx0, cy0, 86 + fsn)) * (H(cx0, cy0, 73 + fsn) < 0.5f ? -1.0f : 1.0f), H(cx0, cy0, 74 + fsn) * 6.2831853f, 6 + (int)(H(cx0, cy0, 89 + fsn) * 9)});
                        }
                        // a school of fish now and then, where it is deep enough
                        if (H(cx0, cy0, 90) < 0.003f) {
                            float gx = cx0 + 0.5f, gy = cy0 + 0.5f, bz = bedAt(gx, gy), lw = (L(cx0, cy0) + L(cx0 + 1, cy0 + 1)) * 0.5f;
                            if (lw - bz > 70.0f) fishSchools.push_back({(gx - 64) * 512.0f, (64 - gy) * 512.0f, bz + (lw - bz) * 0.45f, 70.0f + 80.0f * H(cx0, cy0, 91), (0.25f + 0.3f * H(cx0, cy0, 92)) * (H(cx0, cy0, 93) < 0.5f ? -1.0f : 1.0f), H(cx0, cy0, 94) * 6.2831853f, 4 + (int)(H(cx0, cy0, 95) * 6)});
                        }
                    }
                    // (5.44: each school its own kind - big fish in small groups, small fish in big ones)
                    for (size_t fi = 0; fi < fishSchools.size(); fi++) {
                        FishSchool& f = fishSchools[fi]; int kd = 1 + (int)(H((int)f.x, (int)f.y, 7) * 8.0f); if (kd > 8) kd = 8; f.kind = kd;
                        if (kd == 6 || kd == 7) f.n = std::max(1, f.n / 4); else if (kd == 5) f.n = std::max(2, f.n / 2); else if (kd == 8) f.n = f.n * 2 + 6;
                        if (kd >= 5) f.r *= 1.6f;
                    }
                    Diag("GPU world: sea life - %u things on the bed, %u standing (seaweed, coral), %u reefs, %u seaweed meadows, %u schools of fish; %u 3D pieces", (unsigned)nflat, (unsigned)nweed, (unsigned)nreef, (unsigned)npatch, (unsigned)fishSchools.size(), (unsigned)lifeItems.size());
                }
            }
            bedGen++;
            { size_t nf = 0; for (uint8_t f : bedFine) nf += f; Diag("GPU world: water bed - %u triangles, %u tiles of it finer at the shores", (unsigned)(bedVerts.size() / 3), (unsigned)nf); }
            for (size_t i = 0; i < slopeCell.size(); i++) { int c = slopeCell[i]; if (c >= 0 && c < 127 * 127 && wet[c] != 0) continue; bedVerts.insert(bedVerts.end(), slopeBed.begin() + i * 3, slopeBed.begin() + i * 3 + 3); }
        }
    }
    if (g_cfg.tessellate > 0 && Readable((void*)(uintptr_t)hm, 16384)) Tessellate(g, (const uint8_t*)(uintptr_t)hm, 1 << g_cfg.tessellate);
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t models = Rd<uint32_t>(mm::OUTDOOR + 216);
    // 7.64: the buildings, step by step in the render log (once per map): how many models and facets, and why facets
    //  were left out (no picture number, a number past MM6's list, no picture for it)
    static uint32_t mSaid = 0; const bool mLog = C == &ctxMain && (models ^ (uint32_t)nm) != mSaid;
    if (mLog) mSaid = models ^ (uint32_t)nm;
    if (nm <= 0 || nm > 1000 || !Readable((void*)(uintptr_t)models, (size_t)nm * 0xBC)) {
        if (mLog) Diag("GPU world: buildings - none read (models %d at %08X%s)", nm, models, nm > 0 && nm <= 1000 ? ", not readable" : "");
        return;
    }
    int mFac = 0, mNoId = 0, mPast = 0, mNoTex = 0, mOk = 0, mBadModel = 0; std::string mEx;
    {
        int nList = Rd<int32_t>(mm::BITMAPS_LOD + 0x8EDC);
        for (int k = 0; k < nm; k++) {
            const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
            int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C); uint32_t fp = Get<uint32_t>(b + 0x54);
            if (nv <= 0 || nf <= 0 || nv > 10000 || nf > 10000 || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x134)) { mBadModel++; continue; }
            for (int i = 0; i < nf; i++) {
                const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)i * 0x134; mFac++;
                int id = Get<int16_t>(f + 0x110);
                if (id < 0) { mNoId++; continue; }
                if (id >= nList) { mPast++; if (mEx.size() < 120) { char e[32]; snprintf(e, sizeof e, " #%d", id); mEx += e; } continue; }
                if (!BitmapTex(id)) { mNoTex++; if (mEx.size() < 120) { char e[48]; snprintf(e, sizeof e, " %s(#%d)", id < (int)bmpName.size() ? bmpName[id].c_str() : "?", id); mEx += e; } continue; }
                mOk++;
            }
        }
        if (mLog) Diag("GPU world: buildings - %d models (%d unreadable), %d facets: %d with a picture, %d without a picture number, %d numbered past MM6's %d pictures, %d whose picture could not be made%s%s",
                       nm, mBadModel, mFac, mOk, mNoId, mPast, nList, mNoTex, mEx.empty() ? "" : " - e.g.", mEx.c_str());
    }
    std::map<int, size_t> preModel; for (auto& kv : g.tris) preModel[kv.first] = kv.second.size();   // (7.45, below)
    o3::PlanMapModels(models, nm);                                      // (8.49: the Enhancer's rebuilt buildings)
    for (int k = 0; k < nm; k++) {
        const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
        int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C);
        uint32_t vp = Get<uint32_t>(b + 0x48), fp = Get<uint32_t>(b + 0x54);
        if (nv <= 0 || nf <= 0 || nv > 10000 || nf > 10000) continue;
        if (!Readable((void*)(uintptr_t)vp, (size_t)nv * 12) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x134)) continue;
        wl::AddModel(g, (const uint8_t*)(uintptr_t)fp, nf, (const uint8_t*)(uintptr_t)vp, nv, sizeOfId,
                     [k](int fi, const uint8_t* f) { return o3::hiddenFacets.count((uint64_t)k << 16 | (uint32_t)fi) ? -1 : (int)Get<int16_t>(f + 0x110); });
    }
    // 9.02: the roofs made real (remodel.h) - overhang, thickness, timber underside and fascia, ridge caps
    if (DxIni("RemodelRoofs", 1)) {
        auto texByName = [](const char* tn) {
            int n = Rd<int32_t>(mm::BITMAPS_LOD + 0x8EDC);
            for (int i = 0; i < n && i < 4096; i++) { uint32_t e = mm::BITMAPS_LOD + 0x23C + i * 0x48; if (!Readable((void*)(uintptr_t)e, 16)) break; char nm[17] = {}; memcpy(nm, (void*)(uintptr_t)e, 16); if (_stricmp(nm, tn) == 0) return i; }
            const uint8_t* fr; uint32_t fs; if (!FindBitmap(tn, fr, fs)) return -1;
            for (size_t i = 0; i < g_synthBmp.size(); i++) if (_stricmp(g_synthBmp[i].c_str(), tn) == 0) return SYNTH0 + (int)i;
            if (g_synthBmp.size() >= 4000) return -1;
            g_synthBmp.push_back(tn); return SYNTH0 + (int)g_synthBmp.size() - 1;
        };
        wl::RemodelOpts ro; ro.overhang = (float)DxIni("RoofOverhang", 40); ro.thick = (float)DxIni("RoofThickness", 10);
        for (const char* w : {"Cedsqrdk", "Bemdk1", "Beamplnh", "WOOD011"}) { int t = texByName(w); if (t >= 0 && BitmapTex(t)) { ro.woodTex = t; break; } }
        int nRoofs = 0;
        for (int k = 0; k < nm; k++) {
            const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
            int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C); uint32_t vp = Get<uint32_t>(b + 0x48), fp = Get<uint32_t>(b + 0x54);
            if (nv <= 0 || nf <= 0 || nv > 10000 || nf > 10000 || !Readable((void*)(uintptr_t)vp, (size_t)nv * 12) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x134)) continue;
            wl::RemodelRoofs(g, (const uint8_t*)(uintptr_t)fp, nf, (const uint8_t*)(uintptr_t)vp, nv, sizeOfId,
                             [k](int fi, const uint8_t* f) { return o3::hiddenFacets.count((uint64_t)k << 16 | (uint32_t)fi) ? -1 : (int)Get<int16_t>(f + 0x110); }, ro, &nRoofs);
        }
        static int saidR = -1; if (nRoofs != saidR) { saidR = nRoofs; Diag("Buildings: %d roof faces made real (overhang %.0f, thickness %.0f, timber %s)", nRoofs, ro.overhang, ro.thick, ro.woodTex >= 0 ? "yes" : "none found"); }
    }
    // 7.45: the water in the map's 3D objects (wells, fountains, ponds, pools) - its faces carry the map's water picture,
    //  and since 7.03 that picture's triangles were left to the one water surface, which is the ground's water only:
    //  the wells and fountains were empty. Their faces are now kept apart (key 2 << 20 | picture) and drawn as the
    //  same real water as the sea (RTX Remix: its translucent water material)
    {
        std::vector<std::pair<int, std::vector<wl::Vtx>>> moved;
        for (auto& kv : g.tris) {
            int id = kv.first; if (id < 0 || id >= (1 << 20) || kv.second.empty()) continue;
            bool water = id == waterTexId;
            if (!water && id < (int)bmpName.size()) { std::string n = wl::Lower(bmpName[id]); water = (n.compare(0, 3, "wtr") == 0 || n.compare(0, 5, "water") == 0) && !geFlow.count(n); }
            if (!water) continue;
            size_t from = 0; auto pi = preModel.find(id); if (pi != preModel.end()) from = pi->second;
            if (kv.second.size() <= from) continue;
            moved.push_back({(2 << 20) | id, std::vector<wl::Vtx>(kv.second.begin() + from, kv.second.end())});
            kv.second.resize(from);
        }
        size_t n = 0;
        for (auto& m : moved) { n += m.second.size() / 3; auto& dst = g.tris[m.first]; dst.insert(dst.end(), m.second.begin(), m.second.end()); }
        for (auto it = g.tris.begin(); it != g.tris.end();) { if (it->second.empty()) it = g.tris.erase(it); else ++it; }
        static size_t lastN = (size_t)-1; if (n != lastN) { lastN = n; Diag("GPU world: %u triangles of water in wells, fountains and pools - drawn as real water", (unsigned)n); }
    }
    static int lastStreak = -1;
    if (wl::g_streakFixed != lastStreak) { lastStreak = wl::g_streakFixed; Diag("GPU world: %d building faces with streaked texture positions made again from their corners", wl::g_streakFixed); }
}
// MM6's texture axes of an indoor face (by its kind at +0x4C and its normal): walls along the wall and down, floors and
// ceilings along x and -y; false for a kind it is not known for
static bool FaceAxes(const uint8_t* f, float a[3], float b[3]) {
    float nx = Get<int32_t>(f) / 65536.0f, ny = Get<int32_t>(f + 4) / 65536.0f, nz = Get<int32_t>(f + 8) / 65536.0f;
    int kind = f[0x4C];
    bool wall = kind == 1 || ((kind == 4 || kind == 6) && fabsf(nz) < 46441 / 65536.0f);
    bool flat = kind == 3 || kind == 5 || kind == 4 || kind == 6;
    if (wall) {
        float l = sqrtf(nx * nx + ny * ny); if (l < 1e-3f) return false;
        a[0] = -ny / l; a[1] = nx / l; a[2] = 0; b[0] = 0; b[1] = 0; b[2] = -1; return true;
    }
    if (flat) { a[0] = 1; a[1] = 0; a[2] = 0; b[0] = 0; b[1] = -1; b[2] = 0; return true; }
    return false;
}
// the signs MM6 uses for those axes, learnt from faces whose stored positions fit (votes: [wall/flat][u/v][+/-])
static int uvVotes[2][2][2];
static bool DoorUV(const uint8_t* f, const int16_t* V, const uint16_t* ids, const int16_t* us, const int16_t* vs, int n, float* tu, float* tv) {
    float a[3], b[3];
    if (!FaceAxes(f, a, b)) return false;
    int cls = (a[2] == 0 && b[2] == -1) ? 0 : 1;
    float du[64], dv[64];
    for (int k = 0; k < n; k++) {
        const int16_t* p = V + ids[k] * 3;
        du[k] = p[0] * a[0] + p[1] * a[1] + p[2] * a[2]; dv[k] = p[0] * b[0] + p[1] * b[1] + p[2] * b[2];
    }
    // which sign fits the stored positions (a constant offset over all corners)
    auto fits = [&](const float* d, const int16_t* st, float sg) {
        float o = st[0] - sg * d[0];
        for (int k = 1; k < n; k++) if (fabsf(st[k] - sg * d[k] - o) > 3) return false;
        return true;
    };
    bool up = fits(du, us, 1), um = fits(du, us, -1), vp = fits(dv, vs, 1), vm = fits(dv, vs, -1);
    if ((up || um) && (vp || vm)) {                                  // the stored positions are right
        if (up != um) uvVotes[cls][0][um]++;
        if (vp != vm) uvVotes[cls][1][vm]++;
        return false;
    }
    float su = (up || um) ? (up ? 1.0f : -1.0f) : (uvVotes[cls][0][1] > uvVotes[cls][0][0] ? -1.0f : 1.0f);
    float sv = (vp || vm) ? (vp ? 1.0f : -1.0f) : (uvVotes[cls][1][1] > uvVotes[cls][1][0] ? -1.0f : 1.0f);
    // the offset: the one most corners agree on (the corners that did not move with the door)
    auto offset = [&](const float* d, const int16_t* st, float sg) {
        int best = 0, bestN = -1;
        for (int i = 0; i < n; i++) {
            int c = 0; float o = st[i] - sg * d[i];
            for (int k = 0; k < n; k++) if (fabsf(st[k] - sg * d[k] - o) <= 3) c++;
            if (c > bestN) { bestN = c; best = i; }
        }
        return st[best] - sg * d[best];
    };
    float ou = offset(du, us, su), ov = offset(dv, vs, sv);
    for (int k = 0; k < n; k++) { tu[k] = su * du[k] + ou; tv[k] = sv * dv[k] + ov; }
    static int logged = 0;
    if (logged < 8) { logged++; Log("GPU world: face %d texture refitted to its corners (moved by a door)", (int)(((uintptr_t)f - Rd<uint32_t>(mm::INDOOR + 636)) / 0x50)); }
    return true;
}
static uint32_t inGeoGen = 1;
// 6.76: buttons in dungeons - small square faces that do something when clicked (an event on them) are built as real
// 3D buttons standing out of their wall; the ones pressed / lit (a puzzle's lit squares: the brighter picture among
// alike buttons on the same face) sit pressed in and glow. [Display] Buttons3D = 0: flat as before.
struct BtnFace { int tex; wl::Vtx p[4]; float nrm[3]; float plane; };
static std::vector<wl::Vtx> buttonGlow;                                  // the glow over lit buttons (added on)
static bool Buttons3DOn() { static int on = -1; if (on < 0) on = GetPrivateProfileIntA("Display", "Buttons3D", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return on; }
static void EmitButtons(wl::Geo& g, std::vector<BtnFace>& bf);
static void BuildIndoor(wl::Geo& g) {
    int nv = Rd<int32_t>(mm::INDOOR + 624), nf = Rd<int32_t>(mm::INDOOR + 632), nd = Rd<int32_t>(mm::INDOOR + 640);
    uint32_t vp = Rd<uint32_t>(mm::INDOOR + 628), fp = Rd<uint32_t>(mm::INDOOR + 636), dp = Rd<uint32_t>(mm::INDOOR + 644);
    if (nv <= 0 || nf <= 0 || nv > 100000 || nf > 100000) { if (g.count) inGeoGen++; g.Clear(); return; }
    if (!Readable((void*)(uintptr_t)vp, (size_t)nv * 6) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x50)) { if (g.count) inGeoGen++; g.Clear(); return; }
    // 4.82: the dungeon was built again every frame (twice in RTX mode: RTX Remix's picture and the Full HD pass) - now
    // only when something in it changed: a door moved (its corners), a face's picture (animated textures), its flags or
    // texture offsets. A quick fingerprint of exactly those decides.
    {
        uint64_t h = 1469598103934665603ULL;
        auto mix = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } };
        mix(&vp, 4); mix(&fp, 4); mix(&nv, 4); mix(&nf, 4);
        mix((const void*)(uintptr_t)vp, (size_t)nv * 6);
        for (int i = 0; i < nf; i++) { const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)i * 0x50; mix(f + 0x1C, 4); mix(f + 0x38, 4); }
        if (nd > 0 && nd < 100000 && Readable((void*)(uintptr_t)dp, (size_t)nd * 0x24)) for (int i = 0; i < nd; i++) mix((const uint8_t*)(uintptr_t)dp + (size_t)i * 0x24 + 0x14, 4);
        static uint64_t lastSig = 0; static const wl::Geo* lastGeo = nullptr;
        if (h == lastSig && lastGeo == &g && g.count) return;   // unchanged: the built one is kept
        lastSig = h; lastGeo = &g;
    }
    inGeoGen++;                                                        // (6.66: its vertex buffer made again)
    g.Clear();
    std::vector<BtnFace> btns;
    bool haveData = nd > 0 && Readable((void*)(uintptr_t)dp, (size_t)nd * 0x24);
    const int16_t* V = (const int16_t*)(uintptr_t)vp;
    for (int i = 0; i < nf; i++) {
        const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)i * 0x50;
        uint32_t bits = Get<uint32_t>(f + 0x1C);
        int n = f[0x4D];
        if ((bits & (wl::FB_INVISIBLE | wl::FB_PORTAL)) || n < 3 || n > 64) continue;
        int tex = Get<int16_t>(f + 0x3A);
        Tex* t = BitmapTex(tex);
        if (!t) continue;
        const uint16_t* ids = (const uint16_t*)(uintptr_t)Get<uint32_t>(f + 0x20);
        const int16_t* us = (const int16_t*)(uintptr_t)Get<uint32_t>(f + 0x30);
        const int16_t* vs = (const int16_t*)(uintptr_t)Get<uint32_t>(f + 0x34);
        if (!Readable(ids, n * 2) || !Readable(us, n * 2) || !Readable(vs, n * 2)) continue;
        int bu = 0, bv = 0, di = Get<uint16_t>(f + 0x38);
        if ((bits & 0x80000000u) && haveData && di < nd) { const uint8_t* d = (const uint8_t*)(uintptr_t)dp + di * 0x24; bu = Get<int16_t>(d + 0x14); bv = Get<int16_t>(d + 0x16); }
        wl::Vtx p[64]; bool ok = true;
        for (int k = 0; k < n; k++) if (ids[k] >= nv) { ok = false; break; }
        if (!ok) continue;
        // 4.62: a face moved by a door (Castle Goblinwatch's sliding ceilings and floors) keeps the texture positions of
        // where its corners were - stretched streaks across the room. Where they no longer fit the corners, they are
        // worked out again from the corners (MM6's texture axes for the face's kind, 1 texel per unit).
        float tu[64], tv[64];
        bool fixUV = DoorUV(f, V, ids, us, vs, n, tu, tv);
        for (int k = 0; k < n; k++) {
            int vi = ids[k];
            float u = ((fixUV ? tu[k] : (float)us[k]) + bu) / t->uw, v = ((fixUV ? tv[k] : (float)vs[k]) + bv) / t->uh;
            if (bits & wl::FB_FLIPU) u = -u;
            if (bits & wl::FB_FLIPV) v = -v;
            p[k] = wl::Vtx((float)V[vi * 3], (float)V[vi * 3 + 1], (float)V[vi * 3 + 2], u, v);
        }
        // 6.75: a door moving as a whole (all its corners shifted alike since it was last at rest) keeps the texture it
        //  had at rest, stuck to it - the picture on a sliding door moves with the door. MM6's own texture positions
        //  and offsets for it change while it moves, and taken as they were the picture rolled over the door.
        if (n <= 16) {
            struct FC { uint32_t fp = 0; int n = 0; int16_t pos[16 * 3]; float u[16], v[16]; };
            static std::vector<FC> fcache; static uint32_t fcFp = 0;
            uint32_t fpp = (uint32_t)(uintptr_t)fp;
            if (fcFp != fpp || (int)fcache.size() != nf) { fcache.assign(nf, FC()); fcFp = fpp; }
            FC& c = fcache[i];
            bool same = c.n == n && c.fp == fpp, rigid = same, still = same;
            int dx0 = 0, dy0 = 0, dz0 = 0;
            for (int k = 0; k < n && same; k++) {
                const int16_t* q = V + ids[k] * 3;
                int dx = q[0] - c.pos[k * 3], dy = q[1] - c.pos[k * 3 + 1], dz = q[2] - c.pos[k * 3 + 2];
                if (k == 0) { dx0 = dx; dy0 = dy; dz0 = dz; }
                if (dx || dy || dz) still = false;
                if (abs(dx - dx0) > 1 || abs(dy - dy0) > 1 || abs(dz - dz0) > 1) rigid = false;
            }
            if (same && rigid && !still) { for (int k = 0; k < n; k++) { p[k].u = c.u[k]; p[k].v = c.v[k]; } }
            else {
                c.fp = fpp; c.n = n;
                for (int k = 0; k < n; k++) { const int16_t* q = V + ids[k] * 3; c.pos[k * 3] = q[0]; c.pos[k * 3 + 1] = q[1]; c.pos[k * 3 + 2] = q[2]; c.u[k] = p[k].u; c.v[k] = p[k].v; }
            }
        }
        float nrm[3] = {Get<int32_t>(f) / 65536.0f, Get<int32_t>(f + 4) / 65536.0f, Get<int32_t>(f + 8) / 65536.0f};
        // (6.76: a button - a small square clickable face: built in 3D after all faces are known)
        if (ok && n == 4 && Buttons3DOn() && haveData && di < nd && (nrm[0] || nrm[1] || nrm[2]) && Get<int16_t>((const uint8_t*)(uintptr_t)dp + di * 0x24 + 0x1A) != 0) {
            float e[4];
            for (int k = 0; k < 4; k++) { float dx = p[(k + 1) % 4].x - p[k].x, dy = p[(k + 1) % 4].y - p[k].y, dz = p[(k + 1) % 4].z - p[k].z; e[k] = sqrtf(dx * dx + dy * dy + dz * dz); }
            float mn = std::min({e[0], e[1], e[2], e[3]}), mx = std::max({e[0], e[1], e[2], e[3]});
            if (mn >= 24 && mx <= 300 && mx <= mn * 2.2f) {
                BtnFace b; b.tex = tex; for (int k = 0; k < 4; k++) b.p[k] = p[k];
                b.nrm[0] = nrm[0]; b.nrm[1] = nrm[1]; b.nrm[2] = nrm[2]; b.plane = p[0].x * nrm[0] + p[0].y * nrm[1] + p[0].z * nrm[2];
                btns.push_back(b);
                continue;
            }
        }
        if (ok) g.Poly(tex, p, n, (nrm[0] || nrm[1] || nrm[2]) ? nrm : nullptr);
    }
    EmitButtons(g, btns);
}
static void EmitButtons(wl::Geo& g, std::vector<BtnFace>& bf) {
    buttonGlow.clear();
    if (bf.empty()) return;
    // groups of alike buttons: the same face (normal and plane); the picture most of them show is "off"
    std::vector<int> grp(bf.size(), -1); int ng = 0;
    for (size_t i = 0; i < bf.size(); i++) {
        if (grp[i] >= 0) continue; grp[i] = ng;
        for (size_t j = i + 1; j < bf.size(); j++)
            if (grp[j] < 0 && fabsf(bf[i].nrm[0] - bf[j].nrm[0]) + fabsf(bf[i].nrm[1] - bf[j].nrm[1]) + fabsf(bf[i].nrm[2] - bf[j].nrm[2]) < 0.05f && fabsf(bf[i].plane - bf[j].plane) < 8) grp[j] = ng;
        ng++;
    }
    auto lum = [&](int tex) { Tex* t = BitmapTex(tex); if (!t || !t->avgCol) return -1.0f; uint32_t c = t->avgCol; return ((c >> 16) & 255) * 0.3f + ((c >> 8) & 255) * 0.59f + (c & 255) * 0.11f; };
    for (int gi = 0; gi < ng; gi++) {
        std::map<int, int> cnt; int members = 0;
        for (size_t i = 0; i < bf.size(); i++) if (grp[i] == gi) { cnt[bf[i].tex]++; members++; }
        int major = -1, best = -1; for (auto& kv : cnt) if (kv.second > best) { best = kv.second; major = kv.first; }
        float lmaj = lum(major);
        for (size_t i = 0; i < bf.size(); i++) {
            if (grp[i] != gi) continue;
            BtnFace& b = bf[i];
            bool lit = members >= 2 && b.tex != major && lum(b.tex) > lmaj + 6;
            float N[3] = {b.nrm[0], b.nrm[1], b.nrm[2]};
            float cx = 0, cy = 0, cz = 0, cu = 0, cv = 0;
            for (int k = 0; k < 4; k++) { cx += b.p[k].x / 4; cy += b.p[k].y / 4; cz += b.p[k].z / 4; cu += b.p[k].u / 4; cv += b.p[k].v / 4; }
            float e0 = sqrtf(powf(b.p[1].x - b.p[0].x, 2) + powf(b.p[1].y - b.p[0].y, 2) + powf(b.p[1].z - b.p[0].z, 2));
            float e1 = sqrtf(powf(b.p[2].x - b.p[1].x, 2) + powf(b.p[2].y - b.p[1].y, 2) + powf(b.p[2].z - b.p[1].z, 2));
            // 6.79: the picture stays exactly where MM6 has the face - MM6 finds what the mouse is on from its own faces,
            //  and 6.76's raised, inset top was seen off to one side of them from any angle but straight on (on a panel
            //  of buttons the clicks hit the next one). The relief is a bevelled rim round the button's own edge now,
            //  standing out a little (less when it is pressed): the picture's middle, where it is clicked, is untouched.
            float H = std::min(e0, e1) * (lit ? 0.015f : 0.05f);
            g.Poly(b.tex, b.p, 4, N);
            auto At = [&](int k, float in, float up) {
                const wl::Vtx& q = b.p[k];
                wl::Vtx o(q.x + (cx - q.x) * in + N[0] * up, q.y + (cy - q.y) * in + N[1] * up, q.z + (cz - q.z) * in + N[2] * up,
                          q.u + (cu - q.u) * in, q.v + (cv - q.v) * in);
                return o;
            };
            for (int k = 0; k < 4; k++) {
                int k1 = (k + 1) % 4;
                float mx = (b.p[k].x + b.p[k1].x) * 0.5f - cx, my = (b.p[k].y + b.p[k1].y) * 0.5f - cy, mz = (b.p[k].z + b.p[k1].z) * 0.5f - cz;
                float ml = sqrtf(mx * mx + my * my + mz * mz) + 1e-4f, ox = mx / ml, oy = my / ml, oz = mz / ml;
                float sOut[3] = {ox * 0.85f + N[0] * 0.35f, oy * 0.85f + N[1] * 0.35f, oz * 0.85f + N[2] * 0.35f};
                float sIn[3] = {-ox * 0.6f + N[0] * 0.8f, -oy * 0.6f + N[1] * 0.8f, -oz * 0.6f + N[2] * 0.8f};
                wl::Vtx q0[4] = {At(k, 0.0f, 0.3f), At(k1, 0.0f, 0.3f), At(k1, 0.02f, H), At(k, 0.02f, H)};      // outer side
                wl::Vtx q1[4] = {At(k, 0.02f, H), At(k1, 0.02f, H), At(k1, 0.07f, H), At(k, 0.07f, H)};         // the rim's top
                wl::Vtx q2[4] = {At(k, 0.07f, H), At(k1, 0.07f, H), At(k1, 0.11f, 0.3f), At(k, 0.11f, 0.3f)};   // down to the picture
                g.Poly(b.tex, q0, 4, sOut); g.Poly(b.tex, q1, 4, N); g.Poly(b.tex, q2, 4, sIn);
            }
            if (lit) {                                                        // its glow: a soft light over it
                wl::Vtx gq[4];
                for (int k = 0; k < 4; k++) {
                    const wl::Vtx& q = b.p[k];
                    gq[k] = wl::Vtx(cx + (q.x - cx) * 1.25f + N[0] * (H + 1.5f), cy + (q.y - cy) * 1.25f + N[1] * (H + 1.5f), cz + (q.z - cz) * 1.25f + N[2] * (H + 1.5f), (k == 1 || k == 2) ? 1.0f : 0.0f, (k >= 2) ? 1.0f : 0.0f);
                    gq[k].nx = N[0]; gq[k].ny = N[1]; gq[k].nz = N[2];
                }
                buttonGlow.push_back(gq[0]); buttonGlow.push_back(gq[1]); buttonGlow.push_back(gq[2]);
                buttonGlow.push_back(gq[0]); buttonGlow.push_back(gq[2]); buttonGlow.push_back(gq[3]);
            }
        }
    }
    static size_t lastN = (size_t)-1; if (bf.size() != lastN) { lastN = bf.size(); Diag("GPU world: %u buttons in this dungeon built in 3D (%u lit)", (unsigned)bf.size(), (unsigned)(buttonGlow.size() / 6)); }
}
static Tex* GlowTex() {
    auto it = texCache.find("btn:glow"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = im.h = 64; im.px.resize(64 * 64);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        float dx = (x + 0.5f) / 32 - 1, dy = (y + 0.5f) / 32 - 1, r = std::max(fabsf(dx), fabsf(dy)) * 0.6f + sqrtf(dx * dx + dy * dy) * 0.4f;
        float k = std::max(0.0f, 1.0f - r); k = k * k * 0.85f;
        im.px[(size_t)y * 64 + x] = 0xFF000000u | (uint32_t)(255 * k) << 16 | (uint32_t)(210 * k) << 8 | (uint32_t)(90 * k);
    }
    return Upload("btn:glow", im);
}

// ---------------------------------------------------------------- sprites
struct Bill { Tex* t; float x, y, z, w, h; bool mirror; int pid = 0; int si = -1; bool lying = false; float ang = 0; bool o3d = false; bool moved = false; float sx = 0, sy = 0; };   // (8.63: moved - stood on its foot; sx, sy its own spot)   // (8.48: o3d - drawn as one of the Enhancer's 3D objects, its picture not drawn)   // 5.84: lying - an item at rest on the ground, laid flat at angle ang   // pid: MM6 object reference (index << 3 | kind)
static std::vector<Bill> bills;
// 8.70: things kept still (the player: no bending, no reshaping with distance or the looking angle).
//  [Display] SolidDecorations = 1: bushes, rocks and statues as the thick cut-out shapes made from their pictures
//  again (they changed shape walking round them and popped from flat to solid as they were made); default 0: flat.
//  SolidMonsters = 1: monsters as cut-out bodies again (they bent seen from aside); default 0: flat pictures.
static bool SolidDecor() { return DxIni("DecorShapes", 1) != 0; }   // (8.73: on again by default - 8.70 made the town wall, fences and signs flat pictures turning with you: broken pieces)
static bool SolidMonsters() { return DxIni("MonsterBodies", 1) != 0; }
// plants: standing still as three crossed pictures (a star seen from above) fixed in the world - from every side the
//  same plant, nothing turning to face you, nothing bending
static bool IsPlantName(const std::string& n0) {
    std::string n = n0; size_t h = n.find('#'); if (h != std::string::npos) n = n.substr(0, h);
    for (char& c : n) c = (char)tolower((unsigned char)c);
    static const char* pre[] = {"bush", "flower", "cac", "mushrm", "3herb", "herb", "fern", "plant", "shrub", "weed", "grass", "trotree", "palm", "lily", "reed", "vine", "ivy"};
    for (const char* p : pre) if (n.compare(0, strlen(p), p) == 0) return true;
    return false;
}
static inline float SolidTurn(float x, float y) { uint32_t h = (uint32_t)(int)x * 73856093u ^ (uint32_t)(int)y * 19349663u; h ^= h >> 16; h *= 0x7feb352d; h ^= h >> 15; h *= 0x846ca68b; h ^= h >> 16; return (h & 1023) / 1024.0f * 1.0471976f; }   // (the solid decorations' fixed turn)
// ---- 8.48: the Graphics Enhancer's 3D objects, drawn here without it (obj3d.h)
namespace o3 {
struct Kind { const char* dec; const char* file; bool onWater, turn; obj3d::Val data; int state = 0; bool keep = false, torch = false; };   // state: 0 not read, 1 ready, -1 none
// (8.51) keep: the picture stays, as its flame alone (the data's flameFrames) - the cook fire's tripod and kettle and the
//  wall torches' handle and bracket are 3D; torch: indoors only, turned to the wall behind it
static Kind kinds[] = {{"shp", "Ship3DData", true, true, {}}, {"barrel", "Barrel3DData", false, false, {}}, {"keg", "Keg3DData", false, false, {}},
                       {"statue", "Fountain3DData", false, false, {}}, {"cookfire", "CookFire3DData", false, true, {}, 0, true, false},
                       {"torch01", "Torch3DData", false, false, {}, 0, true, true}, {"torch", "Torch3DData", false, false, {}, 0, true, true},
                       // 9.28: MM6 DX9's own small props (assetgen/objects.py) in place of MM6's flat pictures of them
                       {"bucket", "Bucket3DData", false, true, {}}, {"floursack", "FlourSack3DData", false, true, {}}, {"bag01", "Bag013DData", false, true, {}},
                       {"bag02", "Bag023DData", false, true, {}}, {"cauldron", "Cauldron3DData", false, true, {}}, {"urn", "Urn3DData", false, false, {}},
                       {"urn2", "Urn23DData", false, false, {}}, {"tcurn", "TcUrn3DData", false, false, {}}, {"potery1", "Pottery13DData", false, true, {}},
                       {"potery2", "Pottery23DData", false, true, {}}, {"basket1", "Basket3DData", false, true, {}}, {"haybale2", "HayBales3DData", false, true, {}},
                       {"cstump3a", "Stump33DData", false, true, {}}, {"stump5a", "Stump53DData", false, true, {}}, {"foodbowl", "FoodBowl3DData", false, false, {}},
                       {"goblet", "Goblet3DData", false, false, {}}, {"coilofrope", "RopeCoil3DData", false, true, {}},
                       // 9.29: boulders, sea rocks and more props
                       {"rock01", "Rock013DData", false, true, {}}, {"rock02", "Rock023DData", false, true, {}}, {"rock03", "Rock033DData", false, true, {}}, {"rock04", "Rock043DData", false, true, {}}, {"rock05", "Rock053DData", false, true, {}}, {"rock06", "Rock063DData", false, true, {}}, {"rock07", "Rock073DData", false, true, {}}, {"rock08", "Rock083DData", false, true, {}}, {"rock09", "Rock093DData", false, true, {}}, {"rock10", "Rock103DData", false, true, {}}, {"rock11", "Rock113DData", false, true, {}}, {"rock12", "Rock123DData", false, true, {}}, {"rock13", "Rock133DData", false, true, {}}, {"rock14", "Rock143DData", false, true, {}},
                       {"searka01", "SeaRockA3DData", false, true, {}}, {"searkb01", "SeaRockB3DData", false, true, {}}, {"collumn01", "Column3DData", false, false, {}},
                       {"brazieroff", "Brazier3DData", false, false, {}}, {"bonecage", "Cage3DData", false, true, {}}, {"swrdstn", "SwordStone3DData", false, true, {}},
                       {"swrdstx", "SwordStoneX3DData", false, true, {}}};      // (9.30: not the buoy - the round bell buoy of 7.36 is it)
struct Place { int si; float x, y, z; int q; Kind* k; float nx = 1, ny = 0; int arm = 0; };
static std::vector<Place> places;
static bool On() {
    static int on = -1;
    if (on < 0) {
        bool ge = GetFileAttributesA((ExeDirPath() + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) != INVALID_FILE_ATTRIBUTES;   // (it places its own)
        on = !ge ? 1 : 0;
    }
    return on == 1 && DxIni("Objects3D", 1) != 0;          // (8.53: switched in Settings at once)
}
static Kind* KindOf(const char* decName) {
    char n[33] = {}; for (int i = 0; i < 32 && decName[i]; i++) n[i] = (char)tolower((unsigned char)decName[i]);
    for (auto& k : kinds) if (!strcmp(n, k.dec)) return &k;
    return nullptr;
}
static bool Ready(Kind& k) {
    if (k.state == 0) {
        k.state = -1;
        std::string own = OwnData("Objects", std::string("MM6DX9_") + k.file + ".lua");     // (9.02: MM6 DX9's own models first)
        for (std::string p : {own, ExeDirPath() + "MM6_DX9_Assets\\Objects\\MM6GE_36_" + k.file + ".lua", ExeDirPath() + "Scripts\\Modules\\MM6GE_36_" + k.file + ".lua"}) if (!p.empty())
            if (obj3d::ParseFile(p, k.data) && (k.data.get("models") || k.data.get("lengths") || k.data.get("heights") || k.data.get("layouts") || k.data.get("lods"))) { k.state = 1; Diag("3D objects: %s from %s", k.dec, p.c_str()); break; }
        if (k.state < 0) Diag("3D objects: no data for \"%s\" (MM6GE_36_%s.lua) - its picture stays", k.dec, k.file);
    }
    return k.state == 1;
}

// ---- 8.51: the wall torches - the nearest wall each one hangs in front of, measured at its holder (36 above the foot), as
//  the Enhancer's torchWalls: arm = the wall distance rounded up to an even 10..40 (0: touching, or no wall within 41),
//  (nx, ny) = the wall's normal, flat (the model's +x). Worked out once per torch and map.
static bool InsideFacet(const uint8_t* f, const int16_t* V, int nv, double x, double y, double z, double nx, double ny, double nz) {
    double ax = fabs(nx), ay = fabs(ny), az = fabs(nz); int u = 0, v = 1;
    if (ax >= ay && ax >= az) { u = 1; v = 2; } else if (ay >= az) { u = 0; v = 2; }
    double p[3] = {x, y, z}; double pu = p[u], pv = p[v];
    int n = f[0x4D]; const uint16_t* ids = (const uint16_t*)(uintptr_t)Get<uint32_t>(f + 0x20);
    if (n < 3 || !Readable(ids, n * 2)) return false;
    bool in = false; int lv = ids[n - 1]; if (lv >= nv) return false;
    double qu = V[lv * 3 + u], qv = V[lv * 3 + v];
    for (int k = 0; k < n; k++) { int w = ids[k]; if (w >= nv) return false; double wu = V[w * 3 + u], wv = V[w * 3 + v];
        if ((wv > pv) != (qv > pv) && pu < (qu - wu) * (pv - wv) / (qv - wv) + wu) in = !in; qu = wu; qv = wv; }
    return in;
}
static void TorchWall(Place& d) {
    static uint32_t mapSig = 0; static std::map<int, std::tuple<float, float, int>> memo;
    int nv = Rd<int32_t>(mm::INDOOR + 624), nf = Rd<int32_t>(mm::INDOOR + 632);
    uint32_t vp = Rd<uint32_t>(mm::INDOOR + 628), fp = Rd<uint32_t>(mm::INDOOR + 636);
    uint32_t sig = fp ^ (uint32_t)nf * 2654435761u ^ vp;
    if (sig != mapSig) { mapSig = sig; memo.clear(); }
    auto it = memo.find(d.si); if (it != memo.end()) { d.nx = std::get<0>(it->second); d.ny = std::get<1>(it->second); d.arm = std::get<2>(it->second); return; }
    d.arm = 0; d.nx = 1; d.ny = 0;
    if (nv > 0 && nf > 0 && nv <= 100000 && nf <= 100000 && Readable((void*)(uintptr_t)vp, (size_t)nv * 6) && Readable((void*)(uintptr_t)fp, (size_t)nf * 0x50)) {
        const int16_t* V = (const int16_t*)(uintptr_t)vp; double px = d.x, py = d.y, pz = d.z + 36, best = 1e30, bnx = 0, bny = 0; bool got = false;
        for (int i = 0; i < nf; i++) {
            const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)i * 0x50; uint32_t bits = Get<uint32_t>(f + 0x1C);
            if (abs(Get<int32_t>(f + 8)) >= 20000 || (bits & 1) || (bits & 0x2000)) continue;
            if (px < Get<int16_t>(f + 0x40) - 48 || px > Get<int16_t>(f + 0x42) + 48 || py < Get<int16_t>(f + 0x44) - 48 || py > Get<int16_t>(f + 0x46) + 48) continue;
            if (pz < Get<int16_t>(f + 0x48) - 4 || pz > Get<int16_t>(f + 0x4A) + 4) continue;
            double nx = Get<int32_t>(f) / 65536.0, ny = Get<int32_t>(f + 4) / 65536.0, nz = Get<int32_t>(f + 8) / 65536.0;
            double dist = nx * px + ny * py + nz * pz + Get<int32_t>(f + 12) / 65536.0;
            if (dist > -2 && dist < 44 && dist < best && InsideFacet(f, V, nv, px - nx * dist, py - ny * dist, pz - nz * dist, nx, ny, nz)) { best = dist; bnx = nx; bny = ny; got = true; }
        }
        if (got) { double h = sqrt(bnx * bnx + bny * bny); if (h > 1e-6) { d.nx = (float)(bnx / h); d.ny = (float)(bny / h); double dist = best / h;
            if (dist >= 9.5 && dist <= 41) d.arm = std::min(40, 2 * (int)ceil(dist / 2)); } }
    }
    memo[d.si] = std::make_tuple(d.nx, d.ny, d.arm);
}

// ---- 8.49: the Enhancer's rebuilt buildings (36_Ships3D MODEL_KINDS), drawn here without it: each is recognised among
//  the map's own models (name, facet count, size, the textures of a few known facets - as the Enhancer checks them), part
//  of the old model is left out of the 3D world (roofs, posts, pens; MM6 keeps it - doors, signs and their clicks stay)
//  and the new parts are drawn in the old model's place. New Sorpigal's temple, gate, tavern, stable, wall end, general
//  store, bank, smithy, town hall, castle, training hall, tower, armour shop, mercenary guild, the harbour-road planters,
//  the fountain basins and the peasant / plaster houses.
struct MapPlace { Kind* k; float x, y, z; int q; obj3d::Opts opt; };
static std::vector<MapPlace> mapPlaces;                    // (rebuilt with the map's geometry)
std::set<uint64_t> hiddenFacets;                            // model << 16 | facet
static Kind mkinds[] = {
    {"basin", "Basin3DData", false, false, {}}, {"cottage", "Cottage3DData", false, false, {}}, {"houseP2a", "HouseP2a3DData", false, false, {}},
    {"temple", "Temple3DData", false, false, {}}, {"gate", "Gate3DData", false, false, {}}, {"tavern", "Tavern3DData", false, false, {}},
    {"stable", "Stable3DData", false, false, {}}, {"wallend", "WallEnd3DData", false, false, {}}, {"genstore", "GenStore3DData", false, false, {}},
    {"bank", "Bank3DData", false, false, {}}, {"smithy", "Smithy3DData", false, false, {}}, {"townhall", "TownHall3DData", false, false, {}},
    {"castle", "Castle3DData", false, false, {}}, {"training", "Training3DData", false, false, {}}, {"tower", "Tower3DData", false, false, {}},
    {"armory", "Armory3DData", false, false, {}}, {"merc", "Merc3DData", false, false, {}}, {"planter", "Planter3DData", false, false, {}},
    {"pier", "Pier3DData", false, false, {}}, {"bigdock", "BigDock3DData", false, false, {}}, {"stonebridge", "StoneBridge3DData", false, false, {}},
    {"archbridge", "ArchBridge3DData", false, false, {}}, {"well", "Well3DData", false, false, {}}, {"waypost", "WayPost3DData", false, false, {}},
    {"signpost", "SignPost3DData", false, false, {}}};
static Kind* MK(const char* key) { for (auto& k : mkinds) if (!strcmp(k.dec, key)) return &k; return nullptr; }
struct MModel { int idx; std::string name; int nf, nv; const uint8_t* f; const int32_t* v; int minX, minY, minZ, maxX, maxY, maxZ; };
static std::string MmBmpName(int id) {
    int n = Rd<int32_t>(mm::BITMAPS_LOD + 0x8EDC); if (id < 0 || id >= n) return "";
    uint32_t e = mm::BITMAPS_LOD + 0x23C + id * 0x48; if (!Readable((void*)(uintptr_t)e, 16)) return "";
    char nm[17] = {}; memcpy(nm, (void*)(uintptr_t)e, 16); return wl::Lower(nm);
}
static inline const uint8_t* Fc(const MModel& m, int i) { return m.f + (size_t)i * 0x134; }
static inline std::string FTex(const MModel& m, int i) { return i >= 0 && i < m.nf ? MmBmpName(Get<int16_t>(Fc(m, i) + 0x110)) : ""; }
static inline int FEv(const MModel& m, int i) { return Get<int16_t>(Fc(m, i) + 0x124); }
static inline bool Is(const MModel& m, int i, const char* tex) { return FTex(m, i) == wl::Lower(tex); }
static std::set<uint64_t> pendingHide;                      // (9.02: left out only when something is put in their place)
static void Commit() { hiddenFacets.insert(pendingHide.begin(), pendingHide.end()); pendingHide.clear(); }
static void HideList(int model, std::initializer_list<int> l) { for (int i : l) pendingHide.insert((uint64_t)model << 16 | (uint32_t)i); }
static void HideRange(int model, int a, int b) { for (int i = a; i <= b; i++) pendingHide.insert((uint64_t)model << 16 | (uint32_t)i); }
static void HideAll(const MModel& m, int except = -1) { for (int i = 0; i < m.nf; i++) if (i != except) pendingHide.insert((uint64_t)m.idx << 16 | (uint32_t)i); }
static int ZBottom(const MModel& m) { int zb = INT32_MAX; for (int i = 0; i < m.nf; i++) { const uint8_t* f = Fc(m, i); int n = f[0x12E]; for (int k = 0; k < n && k < 20; k++) { int vi = Get<int16_t>(f + 0x20 + 2 * k); if (vi >= 0 && vi < m.nv) zb = std::min(zb, (int)m.v[vi * 3 + 2]); } } return zb == INT32_MAX ? m.minZ : zb; }
static void Place(const char* key, float x, float y, float z, int q, const obj3d::Opts* o = nullptr) { Kind* k = MK(key); if (k && Ready(*k)) { mapPlaces.push_back({k, x, y, z, q, o ? *o : obj3d::Opts()}); Commit(); } else pendingHide.clear(); }
static float Rnd(double v) { return (float)floor(v + 0.5); }
// (8.50) a facet's box, and the outdoor ground's height (MM6's height map, between its corners) - Map.GetGroundLevel's stand-in
struct FBox { int lo[3], hi[3]; };
static FBox Box(const MModel& m, int i) { FBox b{{INT32_MAX, INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN, INT32_MIN}}; const uint8_t* f = Fc(m, i); int n = f[0x12E];
    for (int k = 0; k < n && k < 20; k++) { int vi = Get<int16_t>(f + 0x20 + 2 * k); if (vi < 0 || vi >= m.nv) continue; for (int a = 0; a < 3; a++) { b.lo[a] = std::min(b.lo[a], (int)m.v[vi * 3 + a]); b.hi[a] = std::max(b.hi[a], (int)m.v[vi * 3 + a]); } } return b; }
static bool GroundAt(double x, double y, double& z) {
    uint32_t hm = Rd<uint32_t>(mm::OUTDOOR + 180); if (!Readable((void*)(uintptr_t)hm, 16384)) return false;
    const uint8_t* h = (const uint8_t*)(uintptr_t)hm; double gx = x / 512 + 64, gy = 64 - y / 512;
    int ix = (int)floor(gx), iy = (int)floor(gy); if (ix < 0 || iy < 0 || ix >= 127 || iy >= 127) return false;
    double fx = gx - ix, fy = gy - iy; auto H = [&](int a, int b) { return h[b * 128 + a] * 32.0; };
    z = (H(ix, iy) * (1 - fx) + H(ix + 1, iy) * fx) * (1 - fy) + (H(ix, iy + 1) * (1 - fx) + H(ix + 1, iy + 1) * fx) * fy; return true;
}
static double NZ(const MModel& m, int i) { return Get<int32_t>(Fc(m, i) + 8) / 65536.0; }
// piers, docks and the long bridges: the data's variant for the length; piles standing on land are left out
static void PlaceLen(const char* key, const MModel& a, float x, float y, float z, int q, int len) {
    Kind* k = MK(key); if (!k || !Ready(*k)) return;
    const obj3d::Val* ls = k->data.get("lengths"); const obj3d::Val* v = ls ? ls->get(std::to_string(len).c_str()) : nullptr;
    if (!v || !v->get("models")) return;
    obj3d::Opts o; o.models = v->get("models");
    static const int C[4] = {1, 0, -1, 0}, S[4] = {0, 1, 0, -1};
    if (const obj3d::Val* gs = v->get("groups")) for (auto& kv : gs->map) if (kv.second.arr.size() >= 2) {
        double ax = kv.second.arr[0].n, ay = kv.second.arr[1].n, gz;
        if (GroundAt(Rnd(x + C[q] * ax - S[q] * ay), Rnd(y + S[q] * ax + C[q] * ay), gz) && gz > z + 12) o.skip.insert(atoi(kv.first.c_str()));
    }
    HideAll(a); mapPlaces.push_back({k, x, y, z, q, o}); Commit();
}
static bool RampOf(const MModel& a, int& nx, int& ny, int* fi = nullptr) {
    bool got = false; for (int i = 0; i < a.nf; i++) { double nz = NZ(a, i); if (nz > 0.8 && nz < 0.95) { nx = Get<int32_t>(Fc(a, i)); ny = Get<int32_t>(Fc(a, i) + 4); if (fi) *fi = i; got = true; } } return got;
}
static void Pier(const MModel& a) {
    int nx, ny; if (!RampOf(a, nx, ny)) return;
    float cx = Rnd((a.minX + a.maxX) / 2.0), cy = Rnd((a.minY + a.maxY) / 2.0);
    if (abs(nx) > abs(ny)) { if (a.maxY - a.minY != 256) return; PlaceLen("pier", a, nx < 0 ? a.minX : a.maxX, cy, a.minZ, nx < 0 ? 0 : 2, a.maxX - a.minX); }
    else { if (a.maxX - a.minX != 256) return; PlaceLen("pier", a, cx, ny < 0 ? a.minY : a.maxY, a.minZ, ny < 0 ? 1 : 3, a.maxY - a.minY); }
}
static void BigDock(const MModel& a) {
    int nx, ny, fi; if (!RampOf(a, nx, ny, &fi)) return;
    const uint8_t* f = Fc(a, fi); int n = f[0x12E]; double fx = 0, fy = 0; int fn = 0;
    for (int k = 0; k < n && k < 20; k++) { int vi = Get<int16_t>(f + 0x20 + 2 * k); if (vi >= 0 && vi < a.nv && a.v[vi * 3 + 2] == a.minZ) { fx += a.v[vi * 3]; fy += a.v[vi * 3 + 1]; fn++; } }
    if (!fn) return;
    if (abs(nx) > abs(ny)) PlaceLen("bigdock", a, Rnd(fx / fn), Rnd(fy / fn), a.minZ, nx > 0 ? 2 : 0, a.maxX - a.minX);
    else PlaceLen("bigdock", a, Rnd(fx / fn), Rnd(fy / fn), a.minZ, ny > 0 ? 3 : 1, a.maxY - a.minY);
}
static void Well(const MModel& a) {
    Kind* k = MK("well"); if (!k || !Ready(*k) || a.maxX - a.minX != 176 || a.maxY - a.minY != 176) return;
    double cx = (a.minX + a.maxX) / 2.0, cy = (a.minY + a.maxY) / 2.0, sx = 0, sy = 0; int rim = -1; std::string post, roof; std::vector<int> top(a.nf);
    for (int i = 0; i < a.nf; i++) {
        FBox b = Box(a, i); top[i] = b.hi[2]; int nz = Get<int32_t>(Fc(a, i) + 8);
        if (nz == 0 && b.hi[0] - b.lo[0] <= 16 && b.hi[1] - b.lo[1] <= 16 && b.hi[2] - b.lo[2] >= 80) {
            rim = b.lo[2] - a.minZ; post = FTex(a, i); sx = std::max(sx, fabs((b.lo[0] + b.hi[0]) / 2.0 - cx)); sy = std::max(sy, fabs((b.lo[1] + b.hi[1]) / 2.0 - cy));
        } else if (nz > 0x8000 && b.hi[2] == a.maxZ) roof = FTex(a, i);
    }
    const obj3d::Val* hs = k->data.get("heights"); const obj3d::Val* v = hs && rim >= 0 ? hs->get(std::to_string(rim).c_str()) : nullptr;
    if (!v || !v->get("models") || roof.empty()) return;
    auto nameOf = [&](const std::string& t, const char* list) { if (const obj3d::Val* l = k->data.get(list)) for (auto& e : l->arr) if (wl::Lower(e.s) == t) return e.s; return std::string(); };
    std::string R = nameOf(roof, "roofs"), P = nameOf(post, "posts"); if (R.empty() || P.empty()) return;
    obj3d::Opts o; o.models = v->get("models"); o.subst["@roof"] = R; o.subst["@post"] = P;
    for (int i = 0; i < a.nf; i++) if (top[i] > a.minZ + rim) hiddenFacets.insert((uint64_t)a.idx << 16 | (uint32_t)i);
    mapPlaces.push_back({k, Rnd(cx), Rnd(cy), (float)a.minZ, sy > sx ? 1 : 0, o});
}
static void WayPost(const MModel& a) {
    Kind* k = MK("waypost"); if (!k || !Ready(*k)) return;
    int zb = ZBottom(a); double px = 0, py = 0; int pn = 0;
    for (int i = 0; i < a.nf; i++) { const uint8_t* f = Fc(a, i); int n = f[0x12E]; for (int j = 0; j < n && j < 20; j++) { int vi = Get<int16_t>(f + 0x20 + 2 * j); if (vi >= 0 && vi < a.nv && a.v[vi * 3 + 2] == zb) { px += a.v[vi * 3]; py += a.v[vi * 3 + 1]; pn++; } } }
    if (!pn) return; px /= pn; py /= pn;
    int faces[4] = {}; int ndirs = 0; int bmpOf = INT32_MIN; std::map<int, int> perBmp;
    for (int i = 0; i < a.nf; i++) {
        int id = Get<int16_t>(Fc(a, i) + 0x110); perBmp[id]++;
        FBox b = Box(a, i); int ex = b.hi[0] - b.lo[0], ey = b.hi[1] - b.lo[1], ez = b.hi[2] - b.lo[2];
        if (ez == 32 && ((ex == 64 && ey == 0) || (ex == 0 && ey == 64)) && b.lo[2] - zb == 224) {
            int dir = -1;
            if (ex == 64) { double off = (b.lo[0] + b.hi[0]) / 2.0 - px, side = b.lo[1] - py; if (fabs(side) <= 8 && fabs(off) >= 40 && fabs(off) <= 56) dir = off > 0 ? 0 : 2; }
            else { double off = (b.lo[1] + b.hi[1]) / 2.0 - py, side = b.lo[0] - px; if (fabs(side) <= 8 && fabs(off) >= 40 && fabs(off) <= 56) dir = off > 0 ? 1 : 3; }
            if (dir >= 0) { if (!faces[dir]) ndirs++; faces[dir]++; if (bmpOf != INT32_MIN && bmpOf != id) return; bmpOf = id; }
        }
    }
    if (ndirs < 2 || ndirs > 3 || bmpOf == INT32_MIN) return;
    for (int d = 0; d < 4; d++) if (faces[d] && faces[d] != 2) return;
    const obj3d::Val* lays = k->data.get("layouts"); if (!lays) return;
    const obj3d::Val* lay = nullptr; int quarter = 0;
    for (auto& kv : lays->map) { const obj3d::Val* ds = kv.second.get("dirs"); if (!ds || (int)ds->arr.size() != ndirs) continue;
        for (int q = 0; q < 4 && !lay; q++) { bool ok = true; for (auto& c : ds->arr) if (!faces[((int)c.n + q) % 4]) { ok = false; break; } if (ok) { lay = &kv.second; quarter = q; } }
        if (lay) break; }
    if (!lay || !lay->get("models")) return;
    std::string board, post; int postCnt = 0, bl = MmBmpName(bmpOf).size() ? 0 : -1; (void)bl;
    std::string bName = MmBmpName(bmpOf);
    if (const obj3d::Val* l = k->data.get("boards")) for (auto& e : l->arr) if (wl::Lower(e.s) == bName) board = e.s;
    if (const obj3d::Val* l = k->data.get("posts")) for (auto& e : l->arr) {
        int cnt = 0; for (auto& kv : perBmp) if (MmBmpName(kv.first) == wl::Lower(e.s)) cnt += kv.second;
        if (cnt > postCnt) { post = e.s; postCnt = cnt; } }
    if (board.empty() || post.empty()) return;
    obj3d::Opts o; o.models = lay->get("models"); o.subst["@board"] = board; o.subst["@post"] = post;
    HideAll(a); mapPlaces.push_back({k, Rnd(px), Rnd(py), (float)zb, quarter, o}); Commit();
}
// a sign gallows (stand-alone or part of a tavern): the board stays, post, arm and hangers are rebuilt
static void SignPost(const MModel& a) {
    Kind* k = MK("signpost"); if (!k || !Ready(*k)) return;
    std::map<int, std::vector<int>> byBmp; for (int i = 0; i < a.nf; i++) byBmp[Get<int16_t>(Fc(a, i) + 0x110)].push_back(i);
    std::vector<FBox> bx(a.nf); for (int i = 0; i < a.nf; i++) bx[i] = Box(a, i);
    auto inBox = [&](int i, const double lo[3], const double hi[3]) { const uint8_t* f = Fc(a, i); int n = f[0x12E];
        for (int j = 0; j < n && j < 20; j++) { int vi = Get<int16_t>(f + 0x20 + 2 * j); if (vi < 0 || vi >= a.nv) continue; for (int c = 0; c < 3; c++) { double w = a.v[vi * 3 + c]; if (w < lo[c] || w > hi[c]) return false; } } return true; };
    for (auto& kv : byBmp) {
        if (kv.second.size() != 2) continue;
        int b0[3], b1[3]; for (int c = 0; c < 3; c++) { b0[c] = std::min(bx[kv.second[0]].lo[c], bx[kv.second[1]].lo[c]); b1[c] = std::max(bx[kv.second[0]].hi[c], bx[kv.second[1]].hi[c]); }
        int ex = b1[0] - b0[0], ey = b1[1] - b0[1];
        if (b1[2] - b0[2] != 64 || !((ex == 8 && ey == 64) || (ex == 64 && ey == 8))) continue;
        int p = ex == 8 ? 0 : 1, q = 1 - p; double c = (b0[p] + b1[p]) / 2.0, lo[3], hi[3];
        lo[p] = c - 17; hi[p] = c + 17; lo[q] = b0[q] - 60; hi[q] = b1[q] + 60; lo[2] = -1e30; hi[2] = b1[2] + 45;
        std::vector<int> gal; for (int i = 0; i < a.nf; i++) if (i != kv.second[0] && i != kv.second[1] && inBox(i, lo, hi)) gal.push_back(i);
        if (gal.size() != 25) continue;
        int zb = INT32_MAX; for (int i : gal) zb = std::min(zb, bx[i].lo[2]);
        double px = 0, py = 0; int pn = 0;
        for (int i : gal) { const uint8_t* f = Fc(a, i); int n = f[0x12E]; for (int j = 0; j < n && j < 20; j++) { int vi = Get<int16_t>(f + 0x20 + 2 * j); if (vi >= 0 && vi < a.nv && a.v[vi * 3 + 2] == zb) { px += a.v[vi * 3]; py += a.v[vi * 3 + 1]; pn++; } } }
        if (!pn) continue; px /= pn; py /= pn;
        double dx = (b0[0] + b1[0]) / 2.0 - px, dy = (b0[1] + b1[1]) / 2.0 - py;
        int quarter = fabs(dx) >= fabs(dy) ? (dx > 0 ? 0 : 2) : (dy > 0 ? 1 : 3); double dist = std::max(fabs(dx), fabs(dy));
        if (dist < 60 || dist > 85) continue;
        const obj3d::Val* hs = k->data.get("heights"); const obj3d::Val* v = hs ? hs->get(std::to_string(b1[2] - zb).c_str()) : nullptr;
        if (!v || !v->get("models")) continue;
        double blo[3] = {b0[0] - 1.0, b0[1] - 1.0, b0[2] - 1.0}, bhi[3] = {b1[0] + 1.0, b1[1] + 1.0, b1[2] + 1.0};
        for (int i : gal) if (!inBox(i, blo, bhi)) hiddenFacets.insert((uint64_t)a.idx << 16 | (uint32_t)i);
        obj3d::Opts o; o.models = v->get("models"); mapPlaces.push_back({k, Rnd(px), Rnd(py), (float)zb, quarter, o});
        return;
    }
}
static float CX(const MModel& m) { return floorf((m.minX + m.maxX) / 2.0f + 0.5f); }
static float CY(const MModel& m) { return floorf((m.minY + m.maxY) / 2.0f + 0.5f); }
static void Cottage(const MModel& m, const char* key, const char* doorTex, int out) {
    int door = -1; int zb = ZBottom(m);
    for (int i = 0; i < m.nf; i++) if (Is(m, i, doorTex) && FEv(m, i) > 0) door = i;
    if (door < 0) return;
    const uint8_t* f = Fc(m, door); int n = f[0x12E]; int lo[3] = {INT32_MAX, INT32_MAX, INT32_MAX}, hi[3] = {INT32_MIN, INT32_MIN, INT32_MIN};
    for (int k = 0; k < n && k < 20; k++) { int vi = Get<int16_t>(f + 0x20 + 2 * k); if (vi < 0 || vi >= m.nv) return; for (int a = 0; a < 3; a++) { lo[a] = std::min(lo[a], (int)m.v[vi * 3 + a]); hi[a] = std::max(hi[a], (int)m.v[vi * 3 + a]); } }
    int nx = Get<int32_t>(f), ny = Get<int32_t>(f + 4), q = abs(nx) > abs(ny) ? (nx > 0 ? 0 : 2) : (ny > 0 ? 1 : 3);
    float cx = (m.minX + m.maxX) / 2.0f, cy = (m.minY + m.maxY) / 2.0f, dx = (lo[0] + hi[0]) / 2.0f - cx, dy = (lo[1] + hi[1]) / 2.0f - cy;
    static const int EX[4] = {1, 0, -1, 0}, EY[4] = {0, 1, 0, -1}, SX[4] = {0, 64, 0, -64}, SY[4] = {-64, 0, 64, 0};
    if (hi[2] - lo[2] != 256 || fabsf(dx - EX[q] * out - SX[q]) > 2 || fabsf(dy - EY[q] * out - SY[q]) > 2) return;
    HideAll(m); Place(key, floorf(cx + 0.5f), floorf(cy + 0.5f), (float)zb, q);
}
void PlanMapModels(uint32_t models, int nm) {
    mapPlaces.clear(); hiddenFacets.clear(); pendingHide.clear();
    if (!On()) return;
    std::vector<MModel> ms;
    for (int k = 0; k < nm; k++) {
        const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
        MModel m; m.idx = k; char nm2[33] = {}; memcpy(nm2, b, 32); m.name = wl::Lower(nm2);
        m.nv = Get<int32_t>(b + 0x44); m.nf = Get<int32_t>(b + 0x4C);
        uint32_t vp = Get<uint32_t>(b + 0x48), fp = Get<uint32_t>(b + 0x54);
        if (m.nv <= 0 || m.nf <= 0 || m.nv > 10000 || m.nf > 10000 || !Readable((void*)(uintptr_t)vp, (size_t)m.nv * 12) || !Readable((void*)(uintptr_t)fp, (size_t)m.nf * 0x134)) { m.nf = 0; }
        m.f = (const uint8_t*)(uintptr_t)fp; m.v = (const int32_t*)(uintptr_t)vp;
        m.minX = Get<int32_t>(b + 0x7C); m.minY = Get<int32_t>(b + 0x80); m.minZ = Get<int32_t>(b + 0x84);
        m.maxX = Get<int32_t>(b + 0x88); m.maxY = Get<int32_t>(b + 0x8C); m.maxZ = Get<int32_t>(b + 0x90);
        ms.push_back(m);
    }
    auto W = [](const MModel& m) { return m.maxX - m.minX; }; auto H = [](const MModel& m) { return m.maxY - m.minY; };
    for (const MModel& a : ms) {
        pendingHide.clear();
        if (a.nf <= 0) continue;
        const std::string& n = a.name;
        SignPost(a);                                                     // (8.50: any model - also the tavern's own sign)
        auto pre = [&](const char* p) { return n.compare(0, strlen(p), p) == 0; };
        if (a.nf == 30 && (pre("pier") || pre("docks1"))) Pier(a);
        else if ((a.nf == 61 && pre("docks3")) || (a.nf == 53 && n == "docks")) BigDock(a);
        else if (a.nf == 50 && (pre("bridgee") || pre("bridgen"))) {
            int dx = W(a), dy = H(a);
            if (dx == 2048 && dy == 384) { HideAll(a); Place("stonebridge", (float)a.minX, Rnd((a.minY + a.maxY) / 2.0), (float)a.minZ, 0); }
            else if (dy == 2048 && dx == 384) { HideAll(a); Place("stonebridge", Rnd((a.minX + a.maxX) / 2.0), (float)a.minY, (float)a.minZ, 1); }
        } else if ((a.nf == 56 || a.nf == 62 || a.nf == 64) && n.find("bridge") != std::string::npos) {
            int dx = W(a), dy = H(a);
            if (dy == 336 && dx > dy) PlaceLen("archbridge", a, (float)a.minX, Rnd((a.minY + a.maxY) / 2.0), (float)a.minZ, 0, dx);
            else if (dx == 336 && dy > dx) PlaceLen("archbridge", a, Rnd((a.minX + a.maxX) / 2.0), (float)a.minY, (float)a.minZ, 1, dy);
        } else if (a.nf == 54 && n.find("well") != std::string::npos) Well(a);
        else if ((a.nf == 24 || a.nf == 25 || a.nf == 32) && (pre("signpost") || pre("roadsign"))) WayPost(a);
        if ((n == "fountain" || n == "fountainw") && a.nf == 25) { HideAll(a); Place("basin", CX(a), CY(a), (float)a.minZ, 0); }
        else if (n.compare(0, 8, "hsep128f") == 0 && a.nf == 17) Cottage(a, "cottage", "STRDR", 128);
        else if (n.compare(0, 6, "hsep2a") == 0 && a.nf == 19) Cottage(a, "houseP2a", "PXSTRDR", 256);
        else if (n == "temples" && a.nf == 56 && W(a) == 1280 && H(a) == 1792) {
            bool door = false; for (int i = 0; i < a.nf; i++) if (Is(a, i, "t1d1") && FEv(a, i) > 0) door = true;
            if (door) { HideAll(a); Place("temple", CX(a), CY(a), (float)ZBottom(a), 0); }
        } else if (n == "entrancen" && a.nf == 64 && W(a) == 704 && H(a) == 96) {
            bool f0 = false, f1 = false; for (int i = 0; i < a.nf; i++) if (Is(a, i, "Sign128") && FEv(a, i) > 0) { if (Get<int32_t>(Fc(a, i) + 4) < 0) f0 = true; else f1 = true; }
            if (f0 && f1) { HideAll(a); Place("gate", CX(a), CY(a), (float)ZBottom(a), 0); }
        } else if (n == "tavbckw" && a.nf == 63 && W(a) == 1600 && H(a) == 1088) {
            const MModel* fr = nullptr;
            for (const MModel& m : ms) if (m.name == "tavfrntw" && m.nf == 61 && m.minZ == a.minZ && m.minX >= a.minX - 400 && m.maxX <= a.maxX && m.minY >= a.minY && m.maxY <= a.maxY) { fr = &m; break; }
            if (fr && Is(a, 3, "BemOB2b") && Is(a, 6, "TAVRF") && Is(a, 60, "TAVRF") && Is(*fr, 0, "CedVWal1") && Is(*fr, 57, "BemOB2b")) {
                HideList(a.idx, {3, 4, 5, 6, 7, 8, 60});
                HideList(fr->idx, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 21, 22, 23, 24, 25, 36, 57, 37, 38, 39, 40, 41, 42, 44, 45, 46});
                Place("tavern", CX(a), CY(a), (float)a.minZ, 0);
            }
        } else if (n == "stablese" && a.nf == 54 && W(a) == 896 && H(a) == 896) {
            if (Is(a, 48, "RHDR2") && FEv(a, 48) > 0 && Is(a, 3, "Pxshings") && Is(a, 46, "Pxshings")) {
                HideList(a.idx, {3, 4}); HideRange(a.idx, 6, 22); HideRange(a.idx, 29, 47); Place("stable", CX(a), CY(a), (float)a.minZ, 0);
            }
        } else if (n == "wer" && a.nf == 17 && W(a) == 512 && H(a) == 64) {
            if (Is(a, 5, "Tewd") && Is(a, 7, "Tewd") && Is(a, 15, "Tewd")) { HideList(a.idx, {5, 7, 15}); Place("wallend", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "genstore" && a.nf == 58 && W(a) == 863 && H(a) == 512) {
            if (Is(a, 34, "THLgDr") && FEv(a, 34) > 0 && Is(a, 5, "Pxshings") && Is(a, 11, "cbMxbrck")) { HideRange(a.idx, 5, 26); HideList(a.idx, {57}); Place("genstore", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "banke" && a.nf == 60 && W(a) == 896 && H(a) == 512) {
            if (Is(a, 26, "TAVLGDR") && FEv(a, 26) > 0 && Is(a, 54, "TAVRF") && Is(a, 57, "TAVRF")) { HideRange(a.idx, 4, 11); HideRange(a.idx, 49, 57); Place("bank", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "blacksmw" && a.nf == 47 && W(a) == 1184 && H(a) == 640) {
            if (Is(a, 4, "THSmDr") && FEv(a, 4) > 0 && Is(a, 16, "Pxshings") && Is(a, 20, "Pxshings") && Is(a, 21, "CedHWal1")) { HideRange(a.idx, 16, 21); Place("smithy", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "towne" && a.nf == 61 && W(a) == 768 && H(a) == 896) {
            if (Is(a, 4, "Plstrdr") && FEv(a, 4) > 0 && Is(a, 3, "T1wl4W") && Is(a, 24, "Pxshings")) { HideAll(a, 4); Place("townhall", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "evilkc" && a.nf == 63 && W(a) == 1024 && H(a) == 704) {
            bool ok = Is(a, 29, "D2LgDor") && Is(a, 17, "TDOORB"); for (int i = 49; i <= 60 && ok; i++) ok = Is(a, i, "mystryA");
            const MModel *kl = nullptr, *kr = nullptr;
            for (const MModel& m : ms) if (m.nf == 63 && m.minZ == a.minZ && fabsf((m.minY + m.maxY) / 2.0f - (a.minY + a.maxY) / 2.0f) < 400) { if (m.name == "evilkl" && !kl) kl = &m; if (m.name == "evilkr" && !kr) kr = &m; }
            if (ok && kl && kr) { for (int i = 26; i <= 33; i++) ok = ok && Is(*kl, i, "mystryA"); for (int i = 21; i <= 28; i++) ok = ok && Is(*kr, i, "mystryA"); }
            if (ok && kl && kr) { HideRange(a.idx, 49, 60); HideRange(kl->idx, 26, 33); HideRange(kr->idx, 21, 28); Place("castle", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "traininge" && a.nf == 63 && W(a) == 896 && H(a) == 1152) {
            if (Is(a, 36, "THLgDr") && FEv(a, 36) > 0 && Is(a, 54, "TRAINING")) { HideRange(a.idx, 38, 45); HideList(a.idx, {53}); Place("training", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "antiflye3w" && a.nf == 59 && W(a) == 704 && H(a) == 704) {
            if (Is(a, 30, "TAVRF") && Is(a, 15, "TAVWCTR") && Is(a, 53, "solid10") && FEv(a, 53) > 0) { HideRange(a.idx, 23, 37); HideList(a.idx, {43, 44}); Place("tower", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "armoryw" && a.nf == 49 && W(a) == 752 && H(a) == 672) {
            if (Is(a, 12, "Pxstrdr") && FEv(a, 12) > 0 && Is(a, 45, "armorpor") && Is(a, 25, "Pxshings")) { HideRange(a.idx, 13, 26); Place("armory", CX(a), CY(a), (float)a.minZ, 0); }
        } else if (n == "mercn" && a.nf == 46 && W(a) == 768 && H(a) == 640) {
            if (Is(a, 0, "RHDR2") && FEv(a, 0) > 0 && Is(a, 18, "Pxshings")) { HideRange(a.idx, 18, 28); HideRange(a.idx, 42, 45); Place("merc", CX(a), CY(a), (float)a.minZ, 0); }
        } else if ((n == "wopl" || n == "wopr") && a.nf == 45 && W(a) == 1152 && H(a) == 160) {
            if (Is(a, 9, "CrDFlr4")) { bool east = n == "wopl"; HideList(a.idx, {0, 39, 42}); HideRange(a.idx, 5, 17); HideRange(a.idx, 21, 27);
                Place("planter", (float)(east ? a.minX + 1072 : a.minX + 80), (float)(a.minY + 80), (float)a.minZ, east ? 0 : 2); }
        }
    }
    if (!mapPlaces.empty() || !hiddenFacets.empty()) Diag("3D objects: %u of the map's buildings rebuilt (%u of their old faces left out)", (unsigned)mapPlaces.size(), (unsigned)hiddenFacets.size());
}
}
// the SFT frame of a group at a time (1/32 s), and its picture for a view direction (octant 0 = facing the eye)
static Tex* SpriteTexNamed(const std::string& nameIn, int pal);
static bool SftPick(int group, int t32, int octant, Bill& b) {
    int nFrames = Rd<int32_t>(mm::SFT); uint32_t frames = Rd<uint32_t>(mm::SFT + 0xC);
    if (group <= 0 || group >= nFrames || !Readable((void*)(uintptr_t)frames, (size_t)nFrames * 56)) return false;
    auto item = [&](int i) { return (const uint8_t*)(uintptr_t)frames + (size_t)i * 56; };
    int i = group, total = Get<int16_t>(item(group) + 54);
    if (total > 0) {
        int t = ((t32 % total) + total) % total;
        for (int guard = 0; guard < 64 && i < nFrames; guard++) {
            const uint8_t* it = item(i);
            int ft = Get<int16_t>(it + 52);
            if (t < ft || !(Get<uint16_t>(it + 44) & 1)) break;       // NotGroupEnd
            t -= ft; i++;
        }
        if (i >= nFrames) i = group;
    }
    const uint8_t* it = item(i);
    uint16_t bits = Get<uint16_t>(it + 44);
    if (bits & 0x10) octant = 0;                                      // one picture for every direction
    int si = Get<int16_t>(it + 24 + 2 * (octant & 7));
    // the frame as it is in MM6's own frame table (same picture name): its palette and scale from there
    bool fileFrame = false;
    if (i >= 0 && i < (int)dsftScale.size()) { char sn[13] = {}; memcpy(sn, it + 12, 12); fileFrame = wl::Lower(sn) == dsftSprite[i]; }
    int pal = fileFrame && dsftPal[i] > 0 ? dsftPal[i] : Get<int16_t>(it + 48);      // (the frame's palette, PaletteId @48)
    b.t = SpriteTex(si, pal); b.si = si;
    // 8.68: right after a map loads MM6 has not yet put each frame's picture in place - its number still points at
    //  another picture (the peasants were drawn as a sword for the first second). The picture's name must begin with
    //  the frame's picture name; when it does not, the picture is taken by that name
    if (b.t) { char fn[13] = {}; memcpy(fn, it + 12, 12); std::string fnm = wl::Lower(fn);
        std::string tn = wl::Lower(b.t->name); size_t hp = tn.find('#'); if (hp != std::string::npos) tn = tn.substr(0, hp);
        if (fnm.size() >= 3 && !tn.empty() && tn.compare(0, fnm.size(), fnm) != 0) {
            int o = octant & 7, dg = o <= 4 ? o : 8 - o;
            Tex* nt = (bits & 0x10) ? SpriteTexNamed(fnm, pal) : SpriteTexNamed(fnm + (char)('0' + dg), pal);
            if (!nt && !(bits & 0x10)) nt = SpriteTexNamed(fnm, pal);
            static int said = 0; if (said < 3) { said++; Diag("GPU world: frame %s pointed at picture %s (not loaded yet by MM6) - %s", fnm.c_str(), tn.c_str(), nt ? "taken by its name" : "left out until MM6 has it"); }
            if (!nt) return false;
            b.t = nt;
        }
    }
    if (!b.t) return false;
    float sc = Get<int32_t>(it + 40) / 65536.0f;
    if (sc <= 0.01f || sc > 20) sc = 1;
    // 4.47: size in the world as in MM6 - its picture's size (SPRITES.LOD; uw / uh) times the frame's scale in MM6's
    // own frame table
    if (fileFrame && dsftScale[i] > 0.01f && dsftScale[i] <= 20 && b.t->uw > 0 && b.t->uh > 0) {
        { b.w = b.t->uw * dsftScale[i]; b.h = b.t->uh * dsftScale[i]; b.mirror = (bits & (0x100 << (octant & 7))) != 0; return true; }
    }
    // otherwise: the picture the game itself has loaded for this sprite (its SpritesLod entry: w @16, h @18) times the
    // SFT scale - the enhancer loads its HD sprites into the game and lowers their SFT scale to match (4.24 used MM6's
    // original size with that lowered scale: HD trees came out a quarter of their size)
    int gw = 0, gh = 0;
    { uint32_t e = mm::SPRITES_LOD + 0x23C + si * 0x28; if (Readable((void*)(uintptr_t)(e + 16), 4)) { gw = Rd<int16_t>(e + 16); gh = Rd<int16_t>(e + 18); } }
    if (gw > 0 && gh > 0 && gw <= 4096 && gh <= 4096) { b.w = gw * sc; b.h = gh * sc; }
    else { b.w = b.t->uw * sc; b.h = b.t->uh * sc; }
    b.mirror = (bits & (0x100 << (octant & 7))) != 0;
    return true;
}
// 7.89: MM6's own (software) drawing of sprites - trees, plants, people, monsters - with larger pictures than MM6's own
//  loaded into the game (the HD sprite archive in Data is taken up by the game too): MM6 draws a sprite at its
//  picture's size times its frame's scale, so a picture 2 or 4 times MM6's size came out 2 or 4 times too big. The
//  enhancer lowered those scales; without it nothing did. Each frame's scale (in the game's frame table) is set to
//  MM6's own scale times MM6's picture size / the loaded picture's size, so every sprite is MM6's size again; the
//  game's look of it stays the sharper picture. Run on the game's thread (MM6's world drawing / showing the frame).
void GpuWorld_FixSpriteScales() {
    static DWORD at = 0; DWORD now = GetTickCount();
    if (now - at < 500) return;
    at = now;
    static int geInst = -1;
    if (geInst < 0) geInst = GetFileAttributesA((ExeDirPath() + "Scripts\\General\\MM6GraphicsEnhancer.lua").c_str()) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
    if (geInst) return;                                                   // (the enhancer sets them itself)
    OpenFiles();
    if (!lodSpr.p) return;
    int nFrames = Rd<int32_t>(mm::SFT); uint32_t frames = Rd<uint32_t>(mm::SFT + 0xC);
    int nSpr = Rd<int32_t>(mm::SPRITES_LOD + 0xEC9C);
    if (nFrames <= 0 || nFrames > 20000 || !frames || !Readable((void*)(uintptr_t)frames, (size_t)nFrames * 56) || nSpr <= 0 || nSpr > 8000) return;
    static std::vector<int32_t> base; static std::vector<int16_t> doneW; static std::map<std::string, int> origW;
    if ((int)base.size() != nFrames) { base.assign(nFrames, 0); doneW.assign(nFrames, -1); }
    int fixed = 0; static int total = 0; std::string example;
    for (int i = 0; i < nFrames; i++) {
        uint8_t* it = (uint8_t*)(uintptr_t)(frames + (size_t)i * 56);
        int si = Get<int16_t>(it + 24);
        if (si < 0 || si >= nSpr) continue;
        uint32_t e = mm::SPRITES_LOD + 0x23C + (uint32_t)si * 0x28;
        int w = Rd<int16_t>(e + 16);
        if (w <= 0 || w > 4096 || doneW[i] == w) continue;
        char nm[13] = {}; memcpy(nm, (void*)(uintptr_t)e, 12);
        char fn[13] = {}; memcpy(fn, it, 12);
        doneW[i] = (int16_t)w;
        if (!nm[0] || !_strnicmp(fn, "aframe", 6)) continue;           // (the selection ring: sized by itself, CpRing)
        std::string key = wl::Lower(nm);
        auto o = origW.find(key);
        if (o == origW.end()) {
            const uint8_t* r; uint32_t sz; int ow = 0;
            if (FindSprite(key, r, sz) && sz >= 32) ow = Get<int16_t>(r + 16);
            // (MM6's own archive holding the larger picture itself: the HD list's factor gives MM6's size)
            auto hk = hdSprites.find(key);
            if (hk != hdSprites.end() && hk->second > 0.05f && hk->second < 0.95f && (ow <= 0 || ow == w)) ow = std::max(1, (int)lroundf(w * hk->second));
            o = origW.emplace(key, ow).first;
        }
        int ow = o->second;
        if (base[i] == 0) {                                               // MM6's own scale for this frame
            int32_t cur = Get<int32_t>(it + 40);
            bool fileFrame = i < (int)dsftScale.size() && wl::Lower(std::string(it + 12, it + 12 + strnlen((const char*)it + 12, 12))) == dsftSprite[i];
            base[i] = fileFrame && dsftScale[i] > 0.01f ? (int32_t)lroundf(dsftScale[i] * 65536.0f) : cur;
        }
        if (ow <= 0 || base[i] <= 0) continue;
        int32_t want = w * 10 > ow * 12 ? (int32_t)((int64_t)base[i] * ow / w) : base[i];
        if (Get<int32_t>(it + 40) != want) {
            DWORD op; if (VirtualProtect(it + 40, 4, PAGE_READWRITE, &op)) { *(volatile int32_t*)(it + 40) = want; VirtualProtect(it + 40, 4, op, &op); }
            if (want != base[i]) { fixed++; if (example.empty()) example = key + " " + std::to_string(w) + " px (MM6 " + std::to_string(ow) + ")"; }
        }
    }
    if (fixed) { total += fixed; Diag("Sprites in MM6's own drawing: %d frames drawn at MM6's size again (larger pictures loaded, e.g. %s) - %d so far", fixed, example.c_str(), total); }
}
// 5.83: as MM6 itself (its sprite view: the object's facing minus the angle to the eye) - the other way round (4.x) gave
// the mirrored side view: walkers seen from the side moved backwards, a moonwalk
static int Octant(float ex, float ey, float ox, float oy, int dir) {
    int a = (int)lroundf(atan2f(ey - oy, ex - ox) * 1024.0f / 3.14159265f);
    return (((dir - a + 128) % 2048 + 2048) % 2048) >> 8;
}
// (8.51) a sprite picture by its name - the Enhancer's flame-only frames (HD sprite archive), else MM6's own archive
std::string Hud_MapName();
static Tex* SpriteTexNamed(const std::string& nameIn, int pal) {
    std::string name = wl::Lower(nameIn), key = "s:" + name;
    if (pal > 0 && pal < 1000) key += "#" + std::to_string(pal); else pal = 0;
    auto it = texCache.find(key); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const uint8_t* r; uint32_t sz; bool orig = FindSprite(name, r, sz);
    const uint8_t* hr; uint32_t hs; wl::Image im; Tex* t = nullptr;
    if (OwnHDMode() == 0 && lodSprHD.p && LFind(lodSprHD, name, hr, hs) && wl::DecodeSprite(hr, hs, palLod, im, pal)) {
        t = Upload(key, im);
        if (t->ok) { if (orig && sz >= 32 && Get<int16_t>(r + 16) > 0) { t->uw = Get<int16_t>(r + 16); t->uh = Get<int16_t>(r + 18); }
                     else { auto hk = hdSprites.find(name); float f = hk != hdSprites.end() ? hk->second : 1.0f; t->uw = std::max(1, (int)(im.w * f + 0.5f)); t->uh = std::max(1, (int)(im.h * f + 0.5f)); } }
    } else if (orig && wl::DecodeSprite(r, sz, palLod, im, pal)) { t = Upload(key, im); if (t->ok) { t->uw = im.w; t->uh = im.h; } }
    else if (FindBitmapHD(name, hr, hs) && wl::DecodeBitmap(hr, hs, im, true)) {        // (9.04: MM6 DX9's own pictures - colour 0 see-through,
        t = Upload(key, im); if (t->ok) { t->uw = std::max(1, im.w / 2); t->uh = std::max(1, im.h / 2); } }   //  drawn at half their pixels: HD)
    else t = &texCache[key];
    return t->ok ? t : nullptr;
}
// the kind's flame-only frame for the picture b shows (torchNN -> trflmNN, ckfyrNN -> cmpfyrNN): the same foot, the size of
// that picture times the frame's scale (and the data's), the flame lifted to where it burns on the full picture
static bool FlameFrame(o3::Kind& k, Bill& b, int sft) {
    const obj3d::Val* ff = k.data.get("flameFrames"); if (!ff) return false;
    std::string from = wl::Lower(ff->str("from")), to = ff->str("to"); int count = (int)ff->num("count", 0); double scale = ff->num("scale", 1);
    char nm[13] = {}; uint32_t e = mm::SPRITES_LOD + 0x23C + b.si * 0x28; if (b.si < 0 || !Readable((void*)(uintptr_t)e, 12)) return false;
    memcpy(nm, (void*)(uintptr_t)e, 12); std::string n = wl::Lower(nm);
    if (n.compare(0, from.size(), from) != 0) return false;
    int num = atoi(n.c_str() + from.size()); if (num < 0 || num >= count || n.size() <= from.size()) return false;
    char nn[24]; snprintf(nn, sizeof nn, "%s%02d", to.c_str(), num);
    int pal = 0; { int nF = Rd<int32_t>(mm::SFT); uint32_t fr = Rd<uint32_t>(mm::SFT + 0xC); if (sft > 0 && sft < nF && Readable((void*)(uintptr_t)(fr + sft * 56), 56)) pal = Get<int16_t>((const uint8_t*)(uintptr_t)fr + sft * 56 + 48); }
    Tex* t = SpriteTexNamed(nn, pal); if (!t || t->uw <= 0 || b.t->uw <= 0) return false;
    float sc = b.w / b.t->uw;                                          // (the frame's scale in the world)
    float fullH = b.h;
    b.t = t; b.w = t->uw * sc * (float)scale; b.h = t->uh * sc * (float)scale;
    if (k.torch) b.z += std::max(0.0f, fullH - t->uh * sc);           // (the flame: the top of the torch picture - 74 above its foot)
    return true;
}
// ---- 8.56: the Enhancer's tree proportions (15_TreeProportions): its HD trees at their real size - each kind up to its
//  own maximum (1.6 - 4 times MM6's size), every tree 80 - 100 % of that by its place (the same tree always the same
//  size); next to houses and other structures MM6's size (a big tree would grow into them), beside a cobblestone road
//  only as big as keeps its roots off the road. Only the picture: where you walk does not change. [Display] LargeTrees.
namespace trees {
struct Prof { const char* n; float maxF, foot; };
static const Prof profs[] = {{"tree01", 4.0f, 44}, {"tree02", 2.4f, 44}, {"tree03", 1.6f, 18}, {"tree04", 1.6f, 42}, {"tree05", 2.7f, 32}, {"tree19", 4.0f, 12},
    {"tree27", 4.0f, 18}, {"tree28", 4.0f, 22}, {"tree17", 4.0f, 26}, {"swptree4", 2.5f, 122}, {"tree07", 2.5f, 32}, {"tree14", 2.5f, 30}, {"tree10", 3.0f, 33},
    {"tree13", 2.5f, 39}, {"tree15", 2.5f, 23}, {"tree21", 3.5f, 31}, {"tree25", 4.0f, 9}, {"tree18", 4.0f, 9}, {"swptree1", 3.5f, 30}, {"swptree2", 2.5f, 68},
    {"swptree3", 3.0f, 108}, {"snotre01", 4.0f, 10}, {"snotre03", 4.0f, 10}, {"snotre05", 4.0f, 9}, {"stump5a", 2.0f, 43}};
static const Prof* Find(const char* pic) { char n[13] = {}; for (int i = 0; i < 12 && pic[i]; i++) n[i] = (char)tolower((unsigned char)pic[i]); for (const Prof& p : profs) if (!strcmp(n, p.n)) return &p; return nullptr; }
// road segments per tile (relative to the tile's middle), from the tiles' names (drsr / grsr / grrd / drrd + NS, EW, N_E ...)
static std::vector<std::vector<std::array<float, 4>>> roads; static uint32_t roadSig = 0;
static void Roads() {
    uint32_t tm = Rd<uint32_t>(mm::OUTDOOR + 184); int nTiles = Rd<int32_t>(mm::TILEBIN); uint32_t tiles = Rd<uint32_t>(mm::TILEBIN + 4);
    uint32_t sig = tm ^ (uint32_t)nTiles * 31 ^ tiles; if (sig == roadSig && roads.size() == 16384) return; roadSig = sig; roads.assign(16384, {});
    if (!Readable((void*)(uintptr_t)tm, 16384) || nTiles <= 0 || !Readable((void*)(uintptr_t)tiles, (size_t)nTiles * 0x1A)) return;
    int16_t offs[4]; for (int i = 0; i < 4; i++) offs[i] = Rd<int16_t>(mm::OUTDOOR + 162 + 4 * i);
    const uint8_t* tl = (const uint8_t*)(uintptr_t)tm;
    for (int i = 0; i < 16384; i++) {
        int idx = wl::TileIndex(tl[i], offs); if (idx < 0 || idx >= nTiles) continue;
        char nm[17] = {}; memcpy(nm, (const uint8_t*)(uintptr_t)tiles + idx * 0x1A, 16); std::string n = wl::Lower(nm);
        if (n.size() < 6) continue; std::string pre = n.substr(0, 4), rest = n.substr(4);
        if (pre != "drsr" && pre != "grsr" && pre != "grrd" && pre != "drrd") continue;
        static const std::map<std::string, std::string> con = {{"cros", "NESW"}, {"ns", "NS"}, {"ew", "EW"}, {"n_e", "NE"}, {"n_w", "NW"}, {"s_e", "SE"}, {"s_w", "SW"},
            {"ns_e", "NSE"}, {"ns_w", "NSW"}, {"ew_n", "EWN"}, {"ew_s", "EWS"}, {"ncap", "S"}, {"ecap", "W"}, {"scap", "N"}, {"wcap", "E"}};
        auto it = con.find(rest); if (it == con.end()) continue;
        const std::string& c = it->second; auto& sg = roads[i];
        auto mid = [](char e, float& x, float& y) { x = e == 'E' ? 256.f : e == 'W' ? -256.f : 0.f; y = e == 'N' ? 256.f : e == 'S' ? -256.f : 0.f; };
        if (c.size() == 2 && (c[0] == 'N' || c[0] == 'S') && (c[1] == 'E' || c[1] == 'W')) {
            float sx = c[1] == 'E' ? 1.f : -1.f, sy = c[0] == 'N' ? 1.f : -1.f, lx = 0, ly = 0;
            for (int k = 0; k <= 6; k++) { float t = k * 3.14159265f / 12, x = sx * 256 - 256 * sx * cosf(t), y = sy * 256 - 256 * sy * sinf(t); if (k) sg.push_back({lx, ly, x, y}); lx = x; ly = y; }
        } else for (char e : c) { float x, y; mid(e, x, y); sg.push_back({0, 0, x, y}); }
    }
}
static float RoadEdge(float x, float y) {                                  // distance to the nearest road's edge, or 1e9
    Roads(); int gx = 64 + (int)floorf(x / 512), gy = 63 - (int)floorf(y / 512); float best = 1e9f;
    for (int ty = gy - 1; ty <= gy + 1; ty++) for (int tx = gx - 1; tx <= gx + 1; tx++) {
        if (tx < 0 || ty < 0 || tx > 127 || ty > 127) continue;
        float cx = (tx - 64) * 512.f + 256, cy = (63 - ty) * 512.f + 256;
        for (auto& s : roads[ty * 128 + tx]) { float ax = s[0], ay = s[1], dx = s[2] - ax, dy = s[3] - ay, l = dx * dx + dy * dy, t = 0, px = x - cx, py = y - cy;
            if (l > 0) { t = ((px - ax) * dx + (py - ay) * dy) / l; t = t < 0 ? 0 : t > 1 ? 1 : t; }
            float ex = px - ax - t * dx, ey = py - ay - t * dy; best = std::min(best, sqrtf(ex * ex + ey * ey)); }
    }
    return best >= 1e9f ? 1e9f : best - 135;
}
static bool NearStructure(float x, float y) {
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t mp = Rd<uint32_t>(mm::OUTDOOR + 216);
    if (nm <= 0 || nm > 2000 || !Readable((void*)(uintptr_t)mp, (size_t)nm * 0xBC)) return false;
    for (int i = 0; i < nm; i++) { const uint8_t* b = (const uint8_t*)(uintptr_t)mp + (size_t)i * 0xBC;
        if (x > Get<int32_t>(b + 0x7C) - 269 && x < Get<int32_t>(b + 0x88) + 269 && y > Get<int32_t>(b + 0x80) - 269 && y < Get<int32_t>(b + 0x8C) + 269) return true; }
    return false;
}
static std::map<int, float> memo; static uint32_t memoSig = 0;
static float Scale(int si, const char* pic, float x, float y) {
    if (!DxIni("LargeTrees", 1) || Rd<int32_t>(mm::INDOOR_OR_OUTDOOR) != 2) return 1;
    const Prof* p = Find(pic); if (!p) return 1;
    uint32_t sig = Rd<uint32_t>(mm::OUTDOOR + 216) ^ Rd<uint32_t>(mm::OUTDOOR + 184); if (sig != memoSig) { memoSig = sig; memo.clear(); }
    auto it = memo.find(si); if (it != memo.end()) return it->second;
    uint32_t h = (uint32_t)(int)x * 73856093u ^ (uint32_t)(int)y * 19349663u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    float f = p->maxF * (0.8f + 0.2f * ((h % 11) / 10.0f));
    if (NearStructure(x, y)) f = 1;
    else { float e = RoadEdge(x, y); if (e < 1e8f) f = std::min(f, std::max(1.0f, e / p->foot)); }
    memo[si] = f; return f;
}
}  // namespace trees
static void CollectSprites(float ex, float ey) {
    bills.clear(); o3::places.clear();
    int t32 = (int)(GetTickCount() * 32ull / 1000);
    // monsters and NPCs
    int nm = Rd<int32_t>(mm::MONSTERS_N);
    // 4.45/4.46: what became of the map's monsters (render log every 10 s): drawn / removed / invisible / no picture,
    // and the ones nearest the party with what is drawn for them (4.45 counted "hostile" by the Hostile bit - MM6 sets
    // it only for monsters turned against the party, ordinary enemies are hostile by their kind: it always said 0)
    int mDrawn = 0, mRemoved = 0, mInvis = 0, mNoPic = 0, mNear = 0, firstBadGroup = -1;
    struct NearM { float d; int i, ai, si, gs; float w, h, z; bool drawn; };
    std::vector<NearM> nearM;
    if (nm > 0 && nm <= 1000 && Readable((void*)(uintptr_t)mm::MONSTERS, (size_t)nm * 0x224))
        for (int i = 0; i < nm; i++) {
            const uint8_t* m = (const uint8_t*)(uintptr_t)mm::MONSTERS + (size_t)i * 0x224;
            int ai = Get<int16_t>(m + 0xA0);
            uint32_t mb = Get<uint32_t>(m + 0x24);
            if (ai == 11 || ai == 19) { mRemoved++; continue; }                                 // removed / disabled
            if (mb & 0x10000) { mInvis++; continue; }                                            // invisible
            int gs = Get<int16_t>(m + 0xA2);
            if (gs < 0 || gs > 7) gs = 0;
            int group = Get<int16_t>(m + 0xAC + 2 * gs);
            if (group <= 0) group = Get<int16_t>(m + 0xAC);
            float x = Get<int16_t>(m + 0x7E), y = Get<int16_t>(m + 0x80), z = Get<int16_t>(m + 0x82);
            float dist = sqrtf((x - ex) * (x - ex) + (y - ey) * (y - ey));
            if (dist < 5000) mNear++;
            Bill b; bool ok = false;
            struct MG { MG() { g_monsterSprite = true; } ~MG() { g_monsterSprite = false; } } mg;   // (7.51: its pictures despeckled)
            if (SftPick(group, Get<int32_t>(m + 0xA8) / 4, Octant(ex, ey, x, y, Get<int16_t>(m + 0x8A)), b)) ok = true;
            else {
                // (no picture for the current animation: the standing one, as MM6 falls back to)
                int stand = Get<int16_t>(m + 0xAC);
                if (stand > 0 && stand != group && SftPick(stand, Get<int32_t>(m + 0xA8) / 4, Octant(ex, ey, x, y, Get<int16_t>(m + 0x8A)), b)) ok = true;
            }
            if (ok) { b.x = x; b.y = y; b.z = z; b.pid = i << 3 | 3; bills.push_back(b); mDrawn++; }
            else { mNoPic++; if (firstBadGroup < 0) firstBadGroup = group; }
            if (dist < 5000) nearM.push_back({dist, i, ai, ok ? b.si : -1, gs, ok ? b.w : 0, ok ? b.h : 0, z, ok});
        }
    { static DWORD lastM = 0; DWORD now = GetTickCount();
      if (now - lastM > 10000) {
          lastM = now;
          Diag("GPU world: monsters %d - drawn %d (within 5000 of the party %d), removed %d, invisible %d, no picture %d%s", nm, mDrawn, mNear, mRemoved, mInvis, mNoPic,
               firstBadGroup >= 0 ? (" (first: animation " + std::to_string(firstBadGroup) + ")").c_str() : "");
          std::sort(nearM.begin(), nearM.end(), [](const NearM& a, const NearM& b) { return a.d < b.d; });
          std::string line;
          for (size_t k = 0; k < nearM.size() && k < 6; k++) {
              const NearM& n = nearM[k];
              const uint8_t* m = (const uint8_t*)(uintptr_t)mm::MONSTERS + (size_t)n.i * 0x224;
              char nmn[33] = {}; memcpy(nmn, m, 32);
              char pic[13] = {};
              if (n.si >= 0) { uint32_t e = mm::SPRITES_LOD + 0x23C + n.si * 0x28; if (Readable((void*)(uintptr_t)e, 12)) memcpy(pic, (void*)(uintptr_t)e, 12); }
              char b[200]; snprintf(b, sizeof b, "%s%s at %.0f (z %.0f, state %d) %s %s %.0fx%.0f", k ? "; " : "", nmn[0] ? nmn : "?", n.d, n.z, n.ai,
                                    n.drawn ? "drawn as" : "NOT drawn", n.drawn ? pic : "", n.w, n.h);
              line += b;
          }
          if (!line.empty()) Diag("GPU world: nearest monsters - %s", line.c_str());
      } }
    // decorations (trees, torches, fountains ...)
    int ns = Rd<int32_t>(mm::SPRITES_N), nd = Rd<int32_t>(mm::DECLIST); uint32_t dl = Rd<uint32_t>(mm::DECLIST + 4);
    if (ns > 0 && ns <= 3000 && nd > 0 && Readable((void*)(uintptr_t)mm::SPRITES, (size_t)ns * 0x1C) && Readable((void*)(uintptr_t)dl, (size_t)nd * 80))
        for (int i = 0; i < ns; i++) {
            const uint8_t* s = (const uint8_t*)(uintptr_t)mm::SPRITES + (size_t)i * 0x1C;
            int id = Get<int16_t>(s);
            if (id <= 0 || id >= nd || (Get<uint16_t>(s + 2) & 0x20)) continue;               // none / invisible
            const uint8_t* d = (const uint8_t*)(uintptr_t)dl + (size_t)id * 80;
            if (Get<uint16_t>(d + 74) & 0x02) continue;                                       // NoDraw (markers)
            float x = Get<int32_t>(s + 4), y = Get<int32_t>(s + 8), z = Get<int32_t>(s + 12);
            Bill b;
            if (SftPick(Get<int16_t>(d + 72), t32 + i * 7, g_cfg.sprites3D ? 0 : Octant(ex, ey, x, y, Get<int32_t>(s + 0x10)), b)) { b.x = x; b.y = y; b.z = z; b.pid = i << 3 | 5;
                { char pn[13] = {}; uint32_t pe = mm::SPRITES_LOD + 0x23C + b.si * 0x28; if (b.si >= 0 && Readable((void*)(uintptr_t)pe, 12)) { memcpy(pn, (void*)(uintptr_t)pe, 12);
                    float k = trees::Scale(i, pn, x, y); if (k != 1) { b.w *= k; b.h *= k; } } }   // (8.56: the Enhancer's tree sizes)
                // 8.60: the Enhancer's fireplace fire (66_FireplaceFire): in the dungeons whose camp fires stand in a fireplace,
                //  logs burning on an ash bed instead of the camp fire's ring of stones (same canvas, same size); the fires
                //  of d02 and t7 set a little below their hearth stand on it
                { static std::string fpMap; static bool fp = false; std::string mn = Hud_MapName();
                  if (mn != fpMap) { fpMap = mn; fp = mn == "d02.blv" || mn == "d03.blv" || mn == "d07.blv" || mn == "d10.blv" || mn == "d17.blv" || mn == "t7.blv"; }
                  if (fp && DxIni("FireplaceFire", 1)) { char pn2[13] = {}; uint32_t pe2 = mm::SPRITES_LOD + 0x23C + b.si * 0x28;
                    if (b.si >= 0 && Readable((void*)(uintptr_t)pe2, 12)) { memcpy(pn2, (void*)(uintptr_t)pe2, 12); std::string n2 = wl::Lower(pn2);
                      if (n2.size() == 8 && n2.compare(0, 6, "cmpfyr") == 0) { char kn[16]; snprintf(kn, sizeof kn, "kamin%s", n2.c_str() + 6); if (Tex* kt = SpriteTexNamed(kn, 0)) b.t = kt;
                        if (mn == "d02.blv" && (int)x == 15991 && (int)y == -18592) b.z = 760;
                        if (mn == "t7.blv" && (((int)x == -1536 && (int)y == 2272) || ((int)x == -1024 && (int)y == -4064))) b.z = 8; } } } }
                if (o3::On()) if (o3::Kind* k = o3::KindOf((const char*)d)) if ((!k->torch || Rd<int32_t>(mm::INDOOR_OR_OUTDOOR) == 1) && o3::Ready(*k)) {     // (8.48: the Enhancer's 3D object instead of the picture)
                    int dir = Get<int32_t>(s + 0x10) & 2047;
                    struct o3::Place pl{i, x, y, k->onWater ? 0.0f : z, k->turn ? ((int)floorf(dir / 512.0f + 0.5f)) & 3 : 0, k};
                    if (k->torch) o3::TorchWall(pl);
                    if (!k->keep) { o3::places.push_back(pl); b.o3d = true; }
                    else if (FlameFrame(*k, b, Get<int16_t>(d + 72))) o3::places.push_back(pl);   // (8.51: only with its flame-only picture)
                }
                // 8.63: the Enhancer's sprite feet (47_SpriteFeet): a decoration stands on its foot, not on its picture's middle -
                //  moved across the view so the middle of its lowest pixels is on its spot (it no longer circles the spot as
                //  you walk round it). Not the trees made 3D (their trunk is built on the spot) nor the Enhancer's 3D objects.
                if (b.t && !b.o3d && fabsf(b.t->footFx) > 0.015f && DxIni("SpriteFeet", 1) && !(g_cfg.sprites3D && g_cfg.realTrees && pt::KindOf(b.t->name) != pt::NONE) && !(IsPlantName(b.t->name) && DxIni("StillPlants", 1))) {
                    b.sx = b.x; b.sy = b.y; b.moved = true;
                    float rx, ry, sh = -b.t->footFx * (b.mirror ? -b.w : b.w);
                    if (g_cfg.sprites3D && SolidDecor()) { float a = SolidTurn(b.x, b.y); rx = cosf(a); ry = sinf(a); }   // (a solid shape: along its own fixed width)
                    else { float fx = b.x - ex, fy = b.y - ey, l = std::max(1.0f, sqrtf(fx * fx + fy * fy)); rx = fy / l; ry = -fx / l; }   // (a picture: across the view)
                    b.x += rx * sh; b.y += ry * sh;
                }
                bills.push_back(b); }
        }
    // objects (items on the ground, spells in flight)
    int no = Rd<int32_t>(mm::OBJECTS_N), nl = Rd<int32_t>(mm::OBJLIST); uint32_t ol = Rd<uint32_t>(mm::OBJLIST + 4);
    if (no > 0 && no <= 1000 && nl > 0 && Readable((void*)(uintptr_t)mm::OBJECTS, (size_t)no * 0x64) && Readable((void*)(uintptr_t)ol, (size_t)nl * 52))
        for (int i = 0; i < no; i++) {
            const uint8_t* o = (const uint8_t*)(uintptr_t)mm::OBJECTS + (size_t)i * 0x64;
            int ti = Get<int16_t>(o + 2);
            if (Get<int16_t>(o) == 0 || ti < 0 || ti >= nl || (Get<uint16_t>(o + 0x1A) & 0x200)) continue;   // empty / removed
            const uint8_t* l = (const uint8_t*)(uintptr_t)ol + (size_t)ti * 52;
            if (Get<uint16_t>(l + 38) & 1) continue;                                           // no sprite
            float x = Get<int32_t>(o + 4), y = Get<int32_t>(o + 8), z = Get<int32_t>(o + 12);
            Bill b;
            if (SftPick(Get<int16_t>(l + 40), t32, Octant(ex, ey, x, y, Get<int16_t>(o + 0x16)), b)) {
                b.x = x; b.y = y; b.z = z; b.pid = i << 3 | 2;
                // 5.84: an item at rest (armour, boots, horseshoes, gold ...): lies on the ground, its own way round
                if (Get<int32_t>(o + 0x24) > 0 && !(Get<uint16_t>(o + 0x1A) & 0x100) && !Get<int16_t>(o + 0x10) && !Get<int16_t>(o + 0x12) && !Get<int16_t>(o + 0x14)) {
                    uint32_t h = (uint32_t)(int)x * 73856093u ^ (uint32_t)(int)y * 19349663u ^ (uint32_t)i * 83492791u;
                    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
                    b.lying = true; b.ang = (h & 4095) / 4096.0f * 6.2831853f;
                }
                bills.push_back(b);
            }
        }
}

// ---------------------------------------------------------------- the frame key (bridge script -> here)
static volatile bool keyedFrame = false;
static volatile int keyW = 0, keyH = 0;
static const uint16_t KEY = 0xF81F;
static std::vector<uint16_t> keyBak; static uint16_t* keyBakBuf = nullptr; static int keyBakW = 0, keyBakH = 0, keyBakPitch = 0;                                   // magenta, RGB565
// 5.73: as the game started - "3D world on graphics card" and the mode are used from the next start; switched in the
// menu, the running game took them at once: the world went to the key colour with nothing drawn under it (magenta)
// 5.74: switched live with the controller's Select (GpuWorld_Toggle) - only when the game started with it on (what it
// needs is set up at the start); off shows the enhancer's own picture of the world
static int gwStartDx9 = -1, gwStartGw = -1; static volatile int gwLive = 1;
static volatile DWORD rvAt = 0;           // 8.62: when the regular picture was last made (RTX mode, Select / Back)
static volatile int regView = 0;          // 8.56: RTX mode - Select / Back shows the world drawn the regular way on the graphics card
bool GpuWorld_RegularView() { return regView != 0 && g_cfg.dx9Output == 2; }
bool GpuWorld_Enabled() {
    if (gwStartDx9 < 0) { gwStartDx9 = g_cfg.dx9Output; gwStartGw = g_cfg.gpuWorld ? 1 : 0; }
    return g_companion && gwStartDx9 != 0 && gwStartGw != 0 && gwLive != 0;
}
// returns the new state: 1 on, 0 off, -1 cannot (the game started without it)
int GpuWorld_Toggle() {
    GpuWorld_Enabled();
    if (!g_companion || gwStartDx9 == 0 || gwStartGw == 0) return -1;
    // (8.71: the regular Direct3D 9 mode switches again - the graphics card's world <-> MM6's own picture; 8.55 had
    //  taken that away, "regular mode" then turned out to mean RTX mode's Select / Back, done in 8.56)
    if (gwStartDx9 == 2) {                    // (8.56: RTX <-> the regular picture, both drawn by the graphics card - MM6 no longer draws it by hand)
        regView = regView ? 0 : 1;
        Diag("GPU world: Select / Back - %s", regView ? "the regular picture (the 3D world drawn without ray tracing on the graphics card)" : "RTX Remix's picture");
        return 1;
    }
    // (7.79 had kept it on without the Graphics Enhancer - 7.86: back as it was, Select / Back switches between the RTX
    //  world and MM6's own (regular) picture again: off, MM6 draws its world itself and its picking is its own)
    gwLive = gwLive ? 0 : 1;
    Log("GPU world: switched %s with the controller", gwLive ? "on" : "off");
    Diag("GPU world: switched %s with the controller's Select / Back", gwLive ? "on" : "off");
    return gwLive;
}
// 5.95: RTX Remix mode - the sky. RTX Remix never drew our sky dome (a flat blue in its place, whatever was tried). Now
// the painted sky (clouds, sun, moon, stars, by the hour and the weather) is taken from the Full HD pass on our own
// device, where it is drawn, and left in the frame wherever that pass found nothing in front of it (no ground, building,
// tree or creature): laid over RTX Remix's picture like the interface is, so the sky is exactly the one seen without
// RTX. [Display] RtxSkyOverlay=0 turns it off.
static bool RtxSkyOverlayOn() { static int on = -1; if (on < 0) on = GetPrivateProfileIntA("Display", "RtxSkyOverlay", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return on && g_cfg.dx9Output == 2 && g_cfg.realSky; }
// the enhancer's HD world buffer (565, pitch in pixels) before it shows the frame: the world becomes the key colour,
// the interface the enhancer lays over it stays
// 7.58: without the Graphics Enhancer - MM6's own 640x480 frame, its 3D view already made the key colour by
//  gepresent.cpp (the interface round it kept): the world is drawn under it as for the enhancer's frames
// 7.75: the game view over the whole window (gepresent.cpp, without the enhancer)
static volatile bool g_fullView = false; static float g_fullXFix = 1.0f;
static wl::Mat g_fullV, g_fullP; static DWORD g_fullAt = 0; static float g_fullEye[4] = {0, 0, 0, 0};
static volatile int g_pickUsedFull = -1; static float g_pickEye[4] = {0, 0, 0, 0}; static DWORD g_pickAt = 0;
static RECT g_fullGf = {0, 0, 0, 0}; static int g_fullCW = 0, g_fullCH = 0;
// 7.83: for the render log on a click - which camera the picking buffer was last made with
void GpuWorld_PickNote(char* out, size_t n) {
    snprintf(out, n, "picking made %lu ms ago with the %s camera at %.0f,%.0f,%.0f facing %.0f deg (the screen's camera at %.0f,%.0f,%.0f facing %.0f deg, %lu ms ago; the 4:3 box %ld,%ld-%ld,%ld of %dx%d)",
             g_pickAt ? (unsigned long)(GetTickCount() - g_pickAt) : 0ul, g_pickUsedFull == 1 ? "whole-screen" : g_pickUsedFull == 0 ? "MM6-view" : "(none yet)",
             g_pickEye[0], g_pickEye[1], g_pickEye[2], g_pickEye[3] * 57.2958f, g_fullEye[0], g_fullEye[1], g_fullEye[2], g_fullEye[3] * 57.2958f,
             g_fullAt ? (unsigned long)(GetTickCount() - g_fullAt) : 0ul, g_fullGf.left, g_fullGf.top, g_fullGf.right, g_fullGf.bottom, g_fullCW, g_fullCH);
}
void GpuWorld_SetFullView(bool on, float xFix, const RECT& gf, int cw, int ch) {
    g_fullView = on; g_fullXFix = (xFix > 0.2f && xFix < 5.0f) ? xFix : 1.0f;
    g_fullGf = gf; g_fullCW = cw; g_fullCH = ch;
}
void GpuWorld_KeyNoGE(int w, int h) { keyW = w; keyH = h; keyedFrame = true; g_diag.keyCalls++; }
void GpuWorld_KeyFrame(uint16_t* buf, int w, int h, int pitch) {
    g_diag.keyCalls++;
    if (!GpuWorld_Enabled()) { g_diag.keyRefused++; Diag_Fail(DR_KEY, "GPU world is off in this game (Options, or not Direct3D 9 / RTX output)"); return; }
    if (w <= 0 || h <= 0 || w > 4096 || h > 2048 || pitch < w) { g_diag.keyRefused++; Diag_Fail(DR_KEY, "the HD world buffer size is not sane"); return; }
    if (!Readable(buf, (size_t)pitch * 2 * h)) { g_diag.keyRefused++; Diag_Fail(DR_KEY, "the HD world buffer cannot be read"); return; }
    int where = Rd<int32_t>(mm::INDOOR_OR_OUTDOOR);
    if (where != 1 && where != 2) { g_diag.keyRefused++; Diag_Fail(DR_KEY, "not in a map (indoor/outdoor flag not set)"); return; }
    OpenFiles();
    if (!lodBmp.p || !lodSpr.p) { g_diag.keyRefused++; Diag_Fail(DR_KEY, "Data\\BITMAPS.LOD or Data\\SPRITES.LOD could not be opened"); return; }
    // 4.36: the HD world as it was is kept and put back right after the enhancer showed the frame (GpuWorld_Unkey). Left
    // in the key colour, the enhancer's menus and character pages - which show the last HD world, darkened, beside
    // their 4:3 panels - had purple sides (the key colour, darkened).
    // (4.81: RTX with the world behind the menus - nothing is put back, so no copy either: 4 MB less a frame)
    const bool keep = !MenuWorldRtx();
    if (keep) keyBak.resize((size_t)w * h);
    for (int y = 0; y < h; y++) {
        uint16_t* r = buf + (size_t)y * pitch;
        if (keep) memcpy(&keyBak[(size_t)y * w], r, (size_t)w * 2);
        for (int x = 0; x < w; x++) r[x] = KEY;
    }
    keyBakBuf = buf; keyBakW = w; keyBakH = h; keyBakPitch = pitch;
    keyW = w; keyH = h; keyedFrame = true;
}
// 4.61: RTX Remix output with "world behind menus" on: the key colour is left in the HD world. The enhancer's menus and
// paused screens show that world darkened beside / under their panels - darkened key colour, which BlitShared makes
// see-through (GpuWorld_MenuKeyRow) with RTX Remix's path-traced world drawn under it.
static bool MenuWorldRtx() { return g_cfg.dx9Output == 2 && g_cfg.rtxMenuWorld != 0 && GpuWorld_Enabled(); }
void GpuWorld_Unkey() {
    if (MenuWorldRtx()) { keyBakBuf = nullptr; return; }
    if (!keyBakBuf || keyBak.size() < (size_t)keyBakW * keyBakH) return;
    if (Readable(keyBakBuf, (size_t)keyBakPitch * 2 * keyBakH))
        for (int y = 0; y < keyBakH; y++) memcpy(keyBakBuf + (size_t)y * keyBakPitch, &keyBak[(size_t)y * keyBakW], (size_t)keyBakW * 2);
    keyBakBuf = nullptr;
}
// the frame's pixels for the texture: 565 -> 32-bit, the key colour see-through; true when this frame was keyed
// (4.11: any size - the enhancer shows the frame at its own output size, not always the HD world's; requiring the
//  world's size left the key colour on screen: a magenta world)
void GpuWorld_KeyLevelNextFrame();
bool GpuWorld_TakeKeyed(int w, int h) {
    if (!keyedFrame) return false;
    keyedFrame = false;
    GpuWorld_KeyLevelNextFrame();                     // (4.82: the key's level from the last frame's pixels)
    g_diag.keyedFrames++;
    static int lw = -1, lh = -1;
    if (w != lw || h != lh) { lw = w; lh = h; Log("GPU world: keyed frame %dx%d (HD world %dx%d)", w, h, (int)keyW, (int)keyH); }
    return true;
}
// the enhancer shows the frame as a 32-bit picture (its 565 buffers converted): the key colour comes out as about
// FF00FF; a little tolerance also clears the edge pixels its interface scaling blends with the key
// 4.82: the enhancer's weather (rain, its storm darkening, mist) is drawn over the world - over the key colour. Rain
// drops came out as purple streaks and the darkened key as a solid purple screen. Each pixel is now taken apart: how
// much key colour is in it (at the key's level this frame - the darkening lowers it) and what lies over it. The key's
// share becomes see-through, the rest keeps its own colour: rain over RTX Remix's world.
static int keyLevel = 255, keyCandMax = 0, keyCandN = 0;
static inline uint32_t Keyed32(uint32_t c) {
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    if (r >= 0xF0 && g <= 0x10 && b >= 0xF0) return 0;                        // the key itself
    int rb = r - b; if (rb < 0) rb = -rb;
    if (rb > 48) return c | 0xFF000000u;
    int K = keyLevel, m = (r + b) >> 1, dd = m - g;
    if (g <= 10 && rb <= 12 && r >= 48) { if (m > keyCandMax) keyCandMax = m; keyCandN++; }
    if (dd * 5 < K || m * 5 < K * 3) return c | 0xFF000000u;                   // not (much) key colour in it
    if (g_cfg.realWeather) return 0;                                            // 4.93: the weather is drawn in the 3D world instead
    float a = 1.0f - (float)dd / (float)K;
    if (a <= 0.03f) return 0;
    if (a > 1) a = 1;
    float inv = 1.0f / a, kk = K * (1 - a);
    int nr = (int)((r - kk) * inv), ng = (int)(g * inv), nb = (int)((b - kk) * inv);
    nr = nr < 0 ? 0 : nr > 255 ? 255 : nr; ng = ng > 255 ? 255 : ng; nb = nb < 0 ? 0 : nb > 255 ? 255 : nb;
    return (uint32_t)(a * 255.0f + 0.5f) << 24 | (uint32_t)nr << 16 | (uint32_t)ng << 8 | (uint32_t)nb;
}
void GpuWorld_KeyLevelNextFrame() {
    if (keyCandN > 400) keyLevel = keyCandMax < 60 ? 60 : keyCandMax;
    else if (keyCandN == 0) keyLevel = 255;
    keyCandMax = 0; keyCandN = 0;
}
// 4.61: a menu / paused-screen frame: the key colour and the key colour as the enhancer darkens it for its menu backdrops
// (about 5C0070 .. 8000A0, also blended a little with dark wood at the edges) become see-through; returns how many.
// Pure purples of MM6's own art are rarely this green-free and this dark-to-mid at once.
static inline bool MenuKey(uint32_t r, uint32_t g, uint32_t b) {
    if (r >= 0xC8 && g <= 0x30 && b >= 0xC8) return true;                       // the key itself
    // (6.49: and the key the enhancer's scaling blurred into a frame's edge - the game menu's "Saved game" picture had a
    //  bright magenta line along its bottom, about BD17A9)
    if (r >= 0x90 && b >= 0x90 && g <= 0x34 && (r > b ? r - b : b - r) <= 0x30) return true;
    if (g > 16 || r < 40 || b < 40) return false;
    uint32_t hi = r > b ? r : b, lo = r > b ? b : r;
    return b + 6 >= r && (hi - lo) * 3 <= hi && g * 3 <= lo;   // (4.62: the enhancer's glass, about 380E38)
}
// 4.67: MM6 DX9's style - the panels over the glass are half see-through black (MM6GE_64 fill alpha 128): the glass
// colour at about half its brightness, about 1C071C
static inline bool MenuPanel(uint32_t r, uint32_t g, uint32_t b) {
    if (r < 14 || b < 14 || r >= 40 || b >= 40 || g > 12) return false;
    uint32_t hi = r > b ? r : b, lo = r > b ? b : r;
    return hi - lo <= 6 && g * 3 <= lo + 6;
}
int GpuWorld_MenuKeyRow(const void* src, int bpp, uint32_t* d, int n) {
    int k = 0;
    // 4.65: MM6 DX9's style - the world behind the menus seen through dark glass (half see-through), not bare;
    // 4.67: the panels on it as well (a little darker)
    const bool style = g_cfg.hudStyle != 0;
    const uint32_t clear = style ? 0x78000000u : 0, panel = 0x80000000u;
    auto one = [&](uint32_t r, uint32_t g, uint32_t b) -> uint32_t {
        if (MenuKey(r, g, b)) { k++; return clear; }
        if (style && MenuPanel(r, g, b)) { k++; return panel; }
        return 0xFF000000u | r << 16 | g << 8 | b;
    };
    if (bpp == 4) {
        const uint32_t* s = (const uint32_t*)src;
        for (int x = 0; x < n; x++) { uint32_t c = s[x]; d[x] = one((c >> 16) & 255, (c >> 8) & 255, c & 255); }
        return k;
    }
    const uint16_t* s = (const uint16_t*)src;
    for (int x = 0; x < n; x++) {
        uint16_t c = s[x];
        d[x] = one((c >> 11) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31);
    }
    return k;
}
// 6.52: a frame that is neither a game view nor a menu over the world (a map being left or loaded, a fade, a dialog
// MM6 shows for a moment): the enhancer's key colour in it, bright or darkened, goes black instead of showing purple
void GpuWorld_KeyToBlackRow(const void* src, int bpp, uint32_t* d, int n) {
    auto one = [&](uint32_t r, uint32_t g, uint32_t b) -> uint32_t { return MenuKey(r, g, b) ? 0xFF000000u : (0xFF000000u | r << 16 | g << 8 | b); };
    if (bpp == 4) { const uint32_t* s = (const uint32_t*)src; for (int x = 0; x < n; x++) { uint32_t c = s[x]; d[x] = one((c >> 16) & 255, (c >> 8) & 255, c & 255); } return; }
    const uint16_t* s = (const uint16_t*)src;
    for (int x = 0; x < n; x++) { uint16_t c = s[x]; d[x] = one((c >> 11) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31); }
}
void GpuWorld_ConvertRow(const void* src, int bpp, uint32_t* d, int n) {
    if (bpp == 4) { const uint32_t* s = (const uint32_t*)src; for (int x = 0; x < n; x++) d[x] = Keyed32(s[x]); return; }
    const uint16_t* s = (const uint16_t*)src;
    for (int x = 0; x < n; x++) {
        uint16_t c = s[x];
        d[x] = c == KEY ? 0 : Keyed32(0xFF000000u | ((c >> 11) * 255 / 31) << 16 | (((c >> 5) & 63) * 255 / 63) << 8 | (c & 31) * 255 / 31);
    }
}

// ---------------------------------------------------------------- drawing
static void SetMat(IDirect3DDevice9* d, D3DTRANSFORMSTATETYPE t, const wl::Mat& m) { d->SetTransform(t, (const D3DMATRIX*)&m); }
// 9.37: geometry drawn from memory the same frame after frame is kept on the card by itself. The performance log of
//  v9.36: 45 MB of vertices sent from memory every frame (buildings, 3D objects, billboards, ...) - with RTX Remix each
//  of those draws is copied across to Remix's renderer and looked at as new geometry every frame. Now every list of
//  3000+ vertices is fingerprinted (XXH3 of all of it - a few ms for all of them) and, while it stays the same, drawn
//  from a vertex buffer on the card; only lists that change from frame to frame are still sent from memory.
//  [Display] AutoKeep = 0: as before.
struct AutoVB { IDirect3DVertexBuffer9* vb = nullptr; IDirect3DDevice9* dev = nullptr; size_t n = 0; uint64_t fp = 0; uint32_t used = 0, same = 0; };
static std::unordered_map<uint64_t, AutoVB> g_autoVB; static uint32_t g_autoFrame = 0;
static bool AutoKeepOn() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "AutoKeep", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return v != 0; }
int AutoVBRefs(IDirect3DDevice9* d) { int n = 0; for (auto& kv : g_autoVB) if (kv.second.vb && kv.second.dev == d) n++; return n; }
void AutoVBReleaseFor(IDirect3DDevice9* d) {
    for (auto it = g_autoVB.begin(); it != g_autoVB.end();) {
        if (it->second.dev == d) { if (it->second.vb && !g_gwForget) it->second.vb->Release(); it = g_autoVB.erase(it); } else ++it;
    }
}
static void AutoKeepFrame() {                     // (once a frame, main picture: old entries let go)
    g_autoFrame++;
    if (g_autoFrame % 300) return;
    for (auto it = g_autoVB.begin(); it != g_autoVB.end();) {
        if (g_autoFrame - it->second.used > 600) { if (it->second.vb) GWREL(it->second.vb); it = g_autoVB.erase(it); } else ++it;
    }
}
static bool AutoKeepDraw(IDirect3DDevice9* d, const std::vector<wl::Vtx>& v) {
    if (v.size() < 3000 || !AutoKeepOn()) return false;
    uint64_t key = (uint64_t)(uintptr_t)v.data() * 0x9E3779B97F4A7C15ull ^ (uint64_t)(uintptr_t)d;
    AutoVB& e = g_autoVB[key];
    uint64_t fp = XXH3_64bits(v.data(), v.size() * sizeof(wl::Vtx));
    e.used = g_autoFrame;
    if (e.dev != d) { e.vb = nullptr; e.dev = d; e.fp = 0; e.same = 0; }   // (a key is per device; the old device's are let go by AutoVBReleaseFor)
    if (e.vb && e.n == v.size() && e.fp == fp) {
        g_autoHits++;
        d->SetStreamSource(0, e.vb, 0, sizeof(wl::Vtx));
        UINT tris = (UINT)(v.size() / 3);
        for (UINT k = 0; k < tris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, tris - k));
        d->SetStreamSource(0, NULL, 0, 0);
        return true;
    }
    // changed (or new): kept only once it has stayed the same for a second frame - what changes every frame goes on
    //  from memory as before (a buffer refilled every frame would only cost more)
    bool wasSame = e.fp == fp && e.n == v.size();
    e.fp = fp; e.n = v.size(); g_autoMiss++;
    if (!wasSame) { e.same = 0; return false; }
    if (++e.same < 1) return false;
    UINT bytes = (UINT)(v.size() * sizeof(wl::Vtx));
    if (e.vb) { GWREL(e.vb); e.vb = nullptr; }
    if (FAILED(d->CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &e.vb, NULL))) { e.vb = nullptr; return false; }
    void* p = nullptr;
    if (FAILED(e.vb->Lock(0, 0, &p, 0))) { e.vb->Release(); e.vb = nullptr; return false; }
    memcpy(p, v.data(), bytes); e.vb->Unlock();
    return false;                                  // (this frame from memory; from the next from the card)
}
static void DrawTris(IDirect3DDevice9* d, const std::vector<wl::Vtx>& v) {
    if (AutoKeepDraw(d, v)) return;
    for (size_t i = 0; i + 2 < v.size(); i += 3 * 20000) {
        UINT n = (UINT)std::min<size_t>(20000, (v.size() - i) / 3);
        PerfUP(d, D3DPT_TRIANGLELIST, n, &v[i], sizeof(wl::Vtx));
    }
}
// 7.42 (the performance log: 9 MB of vertices sent from memory every frame): what is made again only now and then (the
//  swaying grass, reeds, waves, fish - at most 30 times a second) is put into a buffer on the card when it is made, and
//  drawn from there every frame - not sent from memory every frame
struct DynVB { IDirect3DVertexBuffer9* vb = nullptr; IDirect3DDevice9* dev = nullptr; UINT cap = 0, n = 0; uint32_t ver = 0xFFFFFFFFu; };
template <class V> static void DrawKept(IDirect3DDevice9* d, DynVB& k, const std::vector<V>& v, uint32_t ver, DWORD fvf) {
    if (v.size() < 3) return;
    UINT bytes = (UINT)(v.size() * sizeof(V));
    if (k.dev != d) { k.vb = nullptr; k.dev = d; k.cap = 0; k.ver = 0xFFFFFFFFu; }     // (the old device's buffer went with it)
    if (k.ver != ver || !k.vb) {
        if (!k.vb || k.cap < bytes) {
            if (k.vb) { k.vb->Release(); k.vb = nullptr; }
            UINT cap = bytes + bytes / 2 + 4096;
            if (FAILED(d->CreateVertexBuffer(cap, D3DUSAGE_WRITEONLY, fvf, D3DPOOL_MANAGED, &k.vb, NULL))) { k.vb = nullptr; k.cap = 0; }
            else k.cap = cap;
        }
        void* p = nullptr;
        if (k.vb && SUCCEEDED(k.vb->Lock(0, bytes, &p, 0))) { memcpy(p, v.data(), bytes); k.vb->Unlock(); k.n = (UINT)(v.size() / 3); k.ver = ver; perf::texBytes += 0; }
        else { if (k.vb) { k.vb->Release(); k.vb = nullptr; } }
    }
    if (!k.vb) { for (size_t i = 0; i + 2 < v.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (v.size() - i) / 3), &v[i], sizeof(V)); return; }
    d->SetStreamSource(0, k.vb, 0, sizeof(V));
    for (UINT i = 0; i < k.n; i += 20000) PerfDP(d, D3DPT_TRIANGLELIST, i * 3, std::min<UINT>(20000, k.n - i));
    d->SetStreamSource(0, NULL, 0, 0);
}

// ---------------------------------------------------------------- 4.88: decorations as solid shapes
// MM6's trees, bushes, rocks and statues are single pictures. Drawn as flat cards turning with the camera they swayed
// while looking around (in RTX Remix their shadows and lighting with them), and had no sides. Each picture now gets a
// solid shape of its own, made from the picture itself: its outline puffed up front and back by how far each point is
// from the edge (a crown becomes round, a trunk a narrow log), in three such slices 60 degrees apart, so it has a body
// from every side. The shapes stand still in the world, at a fixed angle per decoration. Every decoration of a kind is
// the same shape drawn with its own world transform - RTX Remix sees one mesh per kind, so a real 3D model can be put
// in its place in the RTX Remix toolkit and every tree of that kind gets it.
// 5.82: every other sprite too - monsters, people, items, spells: each picture (every animation frame and view
// direction) gets a body of its own the same way, one slice, turned to face the eye like the picture was. Made a few per
// frame (the first frames of a new picture are flat), kept with the picture.
static int meshBudget = 0;
static bool Sprite3DMesh(IDirect3DDevice9* d, Tex* t, int slices = 3) {
    if (t->mesh) return true;
    if (t->meshTried || t->mask.empty() || t->mw < 2 || t->mh < 2) return false;
    if (slices == 1) { if (meshBudget <= 0) return false; meshBudget--; }
    t->meshTried = true;
    std::vector<wl::Vtx> v;
    // 5.93: thin, airy pictures (reeds, grasses, ferns, flowers, weeds - less than a third of their box solid) are no
    // solid lump: the picture itself on four upright cards crossing in the middle, 45 degrees apart, both sides - a
    // real 3D plant from every side (cut out by the picture, as the flat sprite was). Decorations only.
    int solidN = 0; for (uint8_t m : t->mask) solidN += m ? 1 : 0;
    if (slices == 3 && solidN * 3 < (int)t->mask.size()) {
        for (int k = 0; k < 4; k++) {
            float a = k * 0.7853982f, ca = cosf(a), sa = sinf(a);
            for (int side = 0; side < 2; side++) {
                float nx = -sa * (side ? -1.0f : 1.0f), ny = ca * (side ? -1.0f : 1.0f);
                auto P = [&](float u, float z, float vv) { wl::Vtx o((u - 0.5f) * ca, (u - 0.5f) * sa, z, u, vv); o.nx = nx; o.ny = ny; o.nz = 0; return o; };
                wl::Vtx p0 = P(0, 1, 0), p1 = P(1, 1, 0), p2 = P(1, 0, 1), p3 = P(0, 0, 1);
                if (!side) { v.push_back(p0); v.push_back(p1); v.push_back(p2); v.push_back(p0); v.push_back(p2); v.push_back(p3); }
                else { v.push_back(p0); v.push_back(p2); v.push_back(p1); v.push_back(p0); v.push_back(p3); v.push_back(p2); }
            }
        }
    } else
    wl::SolidSprite(t->mask, t->mw, t->mh, t->mcu, t->mcv, v, slices);
    if (v.empty()) return false;
    IDirect3DVertexBuffer9* vb = nullptr;
    if (FAILED(d->CreateVertexBuffer((UINT)(v.size() * sizeof(wl::Vtx)), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, D3DPOOL_MANAGED, &vb, NULL))) return false;
    void* p = nullptr;
    if (FAILED(vb->Lock(0, 0, &p, 0))) { vb->Release(); return false; }
    memcpy(p, v.data(), v.size() * sizeof(wl::Vtx)); vb->Unlock();
    t->mesh = vb; t->meshTris = (UINT)(v.size() / 3); t->meshCpu = v;
    return true;
}
static inline uint32_t Hash3D(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }
static void DrawSprite3D(IDirect3DDevice9* d, const Bill& b) {
    float a = b.moved ? SolidTurn(b.sx, b.sy) : SolidTurn(b.x, b.y), ca = cosf(a), sa = sinf(a);   // (a 60-degree turn repeats the shape; 8.63: from its own spot)
    float sxw = b.mirror ? -b.w : b.w;
    D3DMATRIX W = {};
    W._11 = sxw * ca; W._12 = sxw * sa;
    W._21 = -b.w * sa; W._22 = b.w * ca;
    W._33 = b.h; W._41 = b.x; W._42 = b.y; W._43 = b.z; W._44 = 1;
    d->SetTransform(D3DTS_WORLD, &W);
    d->SetStreamSource(0, b.t->mesh, 0, sizeof(wl::Vtx));
    for (UINT k = 0; k < b.t->meshTris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, b.t->meshTris - k));
}
// 4.92: real trees in place of MM6's tree pictures (proctree.h): a conifer, a broadleaf tree or a bare one by the
// picture's name, its size, crown and colours from the picture. One mesh per kind (RTX Remix: one replaceable mesh),
// each tree turned its own way.
static IDirect3DVertexBuffer9* MakeVB(IDirect3DDevice9* d, const std::vector<wl::Vtx>& v) {
    if (v.empty()) return nullptr;
    IDirect3DVertexBuffer9* vb = nullptr;
    if (FAILED(d->CreateVertexBuffer((UINT)(v.size() * sizeof(wl::Vtx)), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, D3DPOOL_MANAGED, &vb, NULL))) return nullptr;
    void* p = nullptr;
    if (FAILED(vb->Lock(0, 0, &p, 0))) { vb->Release(); return nullptr; }
    memcpy(p, v.data(), v.size() * sizeof(wl::Vtx)); vb->Unlock();
    return vb;
}
// 7.36: the bell buoy (MM6's "bouy" pictures) as one smooth, round 3D body - a lathe turned from its picture's outline
//  (each row of the picture its own ring), wrapped in the picture - bobbing on the swell and rocking gently. Before it
//  was built like other decorations from crossed slices of the picture: it looked like three objects stuck together.
static bool IsBuoy(const Bill& b) { return b.t && (b.pid & 7) == 5 && b.t->name.size() >= 4 && _strnicmp(b.t->name.c_str(), "bouy", 4) == 0 && b.t->mw > 0 && !b.t->mask.empty(); }
template <int SLOT> static void DrawBuoysT(IDirect3DDevice9* d, const std::vector<Bill>& bl);
static void DrawBuoys(IDirect3DDevice9* d, const std::vector<Bill>& bl) { if (C == &ctxMain) DrawBuoysT<0>(d, bl); else DrawBuoysT<1>(d, bl); }
template <int SLOT> static void DrawBuoysT(IDirect3DDevice9* d, const std::vector<Bill>& bl) {
    static IDirect3DVertexBuffer9* vb = nullptr; static IDirect3DDevice9* vbDev = nullptr; static UINT tris = 0;
    const Bill* first = nullptr; for (const Bill& b : bl) if (IsBuoy(b)) { first = &b; break; }
    if (!first) return;
    if (vbDev != d) { vb = nullptr; vbDev = d; tris = 0; }
    if (!vb) {
        // the outline from the first picture's solid cells, row by row (smoothed), as rings
        const Tex* t = first->t; int mw = t->mw, mh = t->mh;
        std::vector<float> cxs, rs, zs;
        for (int cy = 0; cy < mh; cy++) {
            int x0 = -1, x1 = -1; for (int cx = 0; cx < mw; cx++) if (t->mask[(size_t)cy * mw + cx]) { if (x0 < 0) x0 = cx; x1 = cx; }
            if (x0 < 0) continue;
            cxs.push_back((x0 + x1 + 1) * 0.5f * t->mcu); rs.push_back((x1 - x0 + 1) * 0.5f * t->mcu); zs.push_back(1.0f - (cy + 0.5f) * t->mcv);
        }
        size_t n = rs.size(); if (n < 3) return;
        std::vector<float> sr(n); for (size_t i = 0; i < n; i++) { float a = 0, w = 0; for (int k = -1; k <= 1; k++) { size_t j = std::min(n - 1, (size_t)std::max(0, (int)i + k)); a += rs[j]; w++; } sr[i] = a / w; }
        float cxm = 0; for (float c : cxs) cxm += c; cxm /= n;
        const int SIDES = 24; std::vector<wl::Vtx> v;
        auto P = [&](size_t i, int j) {
            float az = 6.2831853f * j / SIDES, ca = cosf(az), sa = sinf(az), rr = sr[i];
            float dr = (i + 1 < n ? sr[i + 1] : sr[i]) - (i > 0 ? sr[i - 1] : sr[i]), dz = (i + 1 < n ? zs[i + 1] : zs[i]) - (i > 0 ? zs[i - 1] : zs[i]);
            wl::Vtx q(ca * rr, sa * rr, zs[i], cxm + rr * sa, 1.0f - zs[i]);     // (the picture wrapped round: seen from the front as itself)
            float nx = -dz, nz = dr, l = sqrtf(nx * nx + nz * nz) + 1e-6f; nx /= l; nz /= l;
            q.nx = ca * fabsf(nx); q.ny = sa * fabsf(nx); q.nz = -nz; return q;
        };
        for (size_t i = 0; i + 1 < n; i++) for (int j = 0; j < SIDES; j++) {
            wl::Vtx a = P(i, j), b2 = P(i, j + 1), c = P(i + 1, j + 1), e = P(i + 1, j);
            v.push_back(a); v.push_back(b2); v.push_back(c); v.push_back(a); v.push_back(c); v.push_back(e);
        }
        { wl::Vtx top(0, 0, zs[0] + 0.01f, cxm, 1.0f - zs[0]); top.nz = 1;     // (closed on top)
          for (int j = 0; j < SIDES; j++) { v.push_back(P(0, j)); v.push_back(P(0, j + 1)); v.push_back(top); } }
        vb = MakeVB(d, v); tris = (UINT)(v.size() / 3);
        if (SLOT == 0) Diag("GPU world: bell buoy as one smooth round body - %u rings, %u triangles", (unsigned)n, tris);
        if (!vb) return;
    }
    float ts = (float)((double)(GetTickCount() % 3600000u) / 1000.0);
    DWORD at, ar, cm; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHAREF, &ar); d->GetRenderState(D3DRS_CULLMODE, &cm);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    d->SetStreamSource(0, vb, 0, sizeof(wl::Vtx));
    for (const Bill& b : bl) if (IsBuoy(b)) {
        float ph = (float)(((int)b.x * 7 + (int)b.y * 13) % 628) / 100.0f;
        float rx = 0.06f * sinf(ts * 1.05f + ph), ry = 0.05f * sinf(ts * 0.83f + ph * 1.7f), bob = 6.0f * sinf(ts * 1.3f + ph);
        float cx = cosf(rx), sx = sinf(rx), cy = cosf(ry), sy = sinf(ry), w = b.w, h = b.h;
        // R = Rx * Ry (rows), then scaled: x, y by the width, z by the height
        float R[3][3] = {{cy, 0, -sy}, {sx * sy, cx, sx * cy}, {cx * sy, -sx, cx * cy}};
        D3DMATRIX W = {};
        W._11 = R[0][0] * w; W._12 = R[0][1] * w; W._13 = R[0][2] * w;
        W._21 = R[1][0] * w; W._22 = R[1][1] * w; W._23 = R[1][2] * w;
        W._31 = R[2][0] * h; W._32 = R[2][1] * h; W._33 = R[2][2] * h;
        W._41 = b.x; W._42 = b.y; W._43 = b.z + bob - h * 0.06f; W._44 = 1;   // (sitting a little in the water)
        d->SetTransform(D3DTS_WORLD, &W);
        d->SetTexture(0, b.t->t);
        PerfDP(d, D3DPT_TRIANGLELIST, 0, tris);
    }
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_ALPHAREF, ar); d->SetRenderState(D3DRS_CULLMODE, cm);
    d->SetStreamSource(0, NULL, 0, 0);
}
static bool TreeMesh(IDirect3DDevice9* d, Tex* t) {
    if (t->treeBark || t->treeLeaf) return true;
    if (t->treeTried || !t->shapeOk) return false;
    t->treeTried = true;
    pt::Kind k = pt::KindOf(t->name);
    if (k == pt::NONE) return false;
    uint32_t seed = (uint32_t)std::hash<std::string>()(t->name);
    pt::Shape sh = pt::NiceShape(k, seed);                                   // (4.93: MM6's picture gives the height only)
    // 6.69: the colours of the original tree (its picture): its leaves' colour (red, orange, green...) and its bark,
    //  the bark kept to a wood brown (the picture's foot can hold ground and shadow)
    {
        const pt::Shape& ms = t->shape;
        sh.leaf = ms.leaf; sh.leaf2 = ms.leaf2;
        float br = (ms.bark >> 16) & 255, bg = (ms.bark >> 8) & 255, bb = ms.bark & 255, nr = (sh.bark >> 16) & 255, ng = (sh.bark >> 8) & 255, nb = sh.bark & 255;
        float lum = (br + bg + bb) / 3;
        float k2 = lum > 12 ? 1.0f : 0.0f;                               // (6.70: the original tree's own trunk colour, as it is)
        sh.bark = (uint32_t)(nr + (br - nr) * k2) << 16 | (uint32_t)(ng + (bg - ng) * k2) << 8 | (uint32_t)(nb + (bb - nb) * k2);
    }
    wl::Image crownLeaves = t->crown; t->crown = wl::Image();
    t->shape = sh;
    pt::Mesh m; pt::Build(k, sh, seed, m);
    char key[40];
    snprintf(key, sizeof key, "tb4:%d:%06x", (int)k, t->shape.bark); std::string kb = key;   // (7.05: the bark of its kind)
    snprintf(key, sizeof key, "%s:%06x%06x", k == pt::CONIFER ? "tn" : k == pt::CHERRY ? "tc" : "tl", t->shape.leaf, t->shape.leaf2); std::string kl = key;
    if (!crownLeaves.px.empty() && k != pt::CONIFER) kl = "tcr:" + t->name;      // (6.69: the tree's own leaves)
    Tex* bt = nullptr; { auto it = texCache.find(kb); bt = it != texCache.end() ? &it->second : Upload(kb, pt::BarkFor(k, t->shape.bark)); }
    Tex* lt = nullptr;
    if (!m.foliage.empty()) { auto it = texCache.find(kl); lt = it != texCache.end() ? &it->second : Upload(kl, kl.compare(0, 4, "tcr:") == 0 ? crownLeaves : k == pt::CONIFER ? pt::NeedleTex(t->shape.leaf, t->shape.leaf2) : k == pt::CHERRY ? pt::BlossomTex(t->shape.leaf, t->shape.leaf2) : pt::LeafTex(t->shape.leaf, t->shape.leaf2)); }
    t->barkTex = bt && bt->ok ? bt : nullptr; t->leafTex = lt && lt->ok ? lt : nullptr;
    if (t->barkTex) { t->treeBark = MakeVB(d, m.bark); t->barkTris = (UINT)(m.bark.size() / 3); }
    if (t->leafTex) { t->treeLeaf = MakeVB(d, m.foliage); t->leafTris = (UINT)(m.foliage.size() / 3); }
    if (!m.hang.empty()) {
        snprintf(key, sizeof key, "th:%06x%06x", t->shape.leaf, t->shape.leaf2);
        auto it = texCache.find(key); Tex* ht = it != texCache.end() ? &it->second : Upload(key, pt::HangTex(t->shape.leaf, t->shape.leaf2));
        if (ht && ht->ok) { t->hangTex = ht; t->treeHang = MakeVB(d, m.hang); t->hangTris = (UINT)(m.hang.size() / 3); }
    }
    Diag("GPU world: real tree for %s (%s, %u + %u triangles)", t->name.c_str(), k == pt::CONIFER ? "pine" : k == pt::CHERRY ? "cherry blossom" : k == pt::BARE ? "bare" : "broadleaf", t->barkTris, t->leafTris);
    return t->treeBark || t->treeLeaf;
}
static bool IsTree(const Bill& b) { return b.t && (b.t->treeBark || b.t->treeLeaf); }
static void TreeWorld(IDirect3DDevice9* d, const Bill& b) {
    uint32_t h = Hash3D((uint32_t)(int)b.x * 73856093u ^ (uint32_t)(int)b.y * 19349663u);
    float a = (h & 1023) / 1024.0f * 6.2831853f, ca = cosf(a), sa = sinf(a), s = b.h * (0.92f + ((h >> 10) & 15) / 100.0f);
    D3DMATRIX W = {};
    // 8.72: the tree stands in the ground, as the Enhancer's trees (15_TreeProportions: their roots sunk 2 - 5 % of their
    //  height): on the lowest ground under its trunk, a little into it - on a slope or a bank the big trees stood on
    //  their spot's height with their root bulb hanging in the air beside it (trunks that seemed to hang from the leaves)
    float bz = b.z;
    if (Rd<int32_t>(mm::INDOOR_OR_OUTDOOR) == 2) {
        float r = s * 0.06f; double g;
        const float ox[5] = {0, 1, -1, 0, 0}, oy[5] = {0, 0, 0, 1, -1};
        for (int k = 0; k < 5; k++) if (o3::GroundAt(b.x + ox[k] * r, b.y + oy[k] * r, g) && g < bz) bz = (float)g;
        bz -= s * 0.04f;
        static DWORD said = 0; static float most = 0; most = std::max(most, b.z - bz);
        if (GetTickCount() - said > 30000) { said = GetTickCount(); Diag("GPU world: trees set into the ground under their trunk (up to %.0f below their spot)", most); most = 0; }
    }
    W._11 = s * ca; W._12 = s * sa; W._21 = -s * sa; W._22 = s * ca; W._33 = s; W._41 = b.x; W._42 = b.y; W._43 = bz; W._44 = 1;
    // 6.85: trees sway in the wind - the whole tree bends a little from its foot with the wind (a slow lean in the gusts,
    //  a quicker small rock of its own), the gusts running over the land. [Display] TreeSway = 0 ... 200 (percent, 100)
    int swayPct = std::max(0, std::min(200, DxIni("TreeSway", 100)));
    if (swayPct > 0) {
        float t = (float)((double)(GetTickCount() % 3600000) / 1000.0), ph = ((h >> 14) & 1023) / 1023.0f * 6.2831853f;
        const float wxd = 0.92f, wyd = 0.38f;
        float gust = 0.5f + 0.5f * sinf(t * 0.35f + (b.x * wxd + b.y * wyd) * 0.0006f);
        float lean = (0.010f + 0.020f * gust) + 0.008f * sinf(t * 1.7f + ph);
        float side = 0.004f * sinf(t * 1.3f + ph * 1.7f);
        float k = s * swayPct / 100.0f;
        W._31 = (wxd * lean - wyd * side) * k; W._32 = (wyd * lean + wxd * side) * k;
    }
    d->SetTransform(D3DTS_WORLD, &W);
}
static void DrawTrees(IDirect3DDevice9* d, const std::vector<Bill>& bl) {
    // bark (repeating), then leaves (cut out)
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    for (const Bill& b : bl) if (IsTree(b) && b.t->treeBark) {
        TreeWorld(d, b); d->SetTexture(0, b.t->barkTex->t); d->SetStreamSource(0, b.t->treeBark, 0, sizeof(wl::Vtx));
        for (UINT k = 0; k < b.t->barkTris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, b.t->barkTris - k));
    }
    d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    for (const Bill& b : bl) if (IsTree(b) && b.t->treeLeaf) {
        TreeWorld(d, b); d->SetTexture(0, b.t->leafTex->t); d->SetStreamSource(0, b.t->treeLeaf, 0, sizeof(wl::Vtx));
        for (UINT k = 0; k < b.t->leafTris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, b.t->leafTris - k));
    }
    for (const Bill& b : bl) if (IsTree(b) && b.t->treeHang) {
        TreeWorld(d, b); d->SetTexture(0, b.t->hangTex->t); d->SetStreamSource(0, b.t->treeHang, 0, sizeof(wl::Vtx));
        for (UINT k = 0; k < b.t->hangTris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, b.t->hangTris - k));
    }
}
// 8.48: the Enhancer's 3D objects at their decorations (o3::places, gathered with the sprites): built once per set of
//  places (the map's), one draw per texture; a texture that cannot be found leaves that kind's pictures to MM6's sprites
// (8.49: a texture's size in MM6 units for one the data does not list - MM6's own textures the new parts use)
static bool TexSizeOf(const std::string& n, double& w, double& h) { Tex* t = NamedTex(n.c_str()); if (!t || t->uw <= 0 || t->uh <= 0) return false; w = t->uw; h = t->uh; return true; }
static void DrawObjects3D(IDirect3DDevice9* d) {
    if (o3::places.empty() && o3::mapPlaces.empty()) return;
    std::map<std::string, obj3d::Group>& geo = g_o3geo; static std::map<std::string, std::vector<wl::Vtx>> vtx; static uint64_t sig = 0;
    uint64_t h = 1469598103934665603ull;
    for (auto& p : o3::places) { float k[7] = {p.x, p.y, p.z, (float)p.q, p.nx, p.ny, (float)p.arm}; const uint8_t* b = (const uint8_t*)k; for (int j = 0; j < 28; j++) { h ^= b[j]; h *= 1099511628211ull; } h ^= (uintptr_t)p.k; }
    for (auto& p : o3::mapPlaces) { float k[4] = {p.x, p.y, p.z, (float)p.q}; const uint8_t* b = (const uint8_t*)k; for (int j = 0; j < 16; j++) { h ^= b[j]; h *= 1099511628211ull; } h ^= (uintptr_t)p.k * 3; h ^= (uintptr_t)p.opt.models * 7 + p.opt.skip.size() * 131 + p.opt.subst.size() * 17; h *= 1099511628211ull; for (auto& kv : p.opt.subst) for (char ch : kv.second) { h ^= (uint8_t)ch; h *= 1099511628211ull; } }
    if (h != sig) {
        sig = h; geo.clear(); vtx.clear();
        for (auto& p : o3::places) {
            if (p.k->torch) {                                                 // (8.51: the richest level, the arm for its wall)
                const obj3d::Val* lods = p.k->data.get("lods"); const obj3d::Val* lod = lods ? lods->get("full") : nullptr;
                const obj3d::Val* arms = lod ? lod->get("arms") : nullptr; const obj3d::Val* ms = arms ? arms->get(std::to_string(p.arm).c_str()) : nullptr;
                if (!ms && arms) ms = arms->get("0");
                if (!ms) continue;
                obj3d::Opts o; o.models = ms; o.xf = true; o.c = p.nx; o.s = p.ny;
                obj3d::Build(p.k->data, p.x, p.y, p.z, 0, geo, TexSizeOf, &o);
            } else obj3d::Build(p.k->data, p.x, p.y, p.z, p.q, geo, TexSizeOf);
        }
        for (auto& p : o3::mapPlaces) obj3d::Build(p.k->data, p.x, p.y, p.z, p.q, geo, TexSizeOf, &p.opt);
        for (auto& g : geo) { auto& o = vtx[g.first]; o.reserve(g.second.v.size()); for (auto& t : g.second.v) { wl::Vtx w(t.x, t.y, t.z, t.u, t.v); w.nx = t.nx; w.ny = t.ny; w.nz = t.nz; o.push_back(w); } }
        size_t tris = 0; for (auto& g : geo) tris += g.second.v.size() / 3;
        static DWORD said = 0; if (GetTickCount() - said > 10000) { said = GetTickCount(); Diag("3D objects: %u placed (%u buildings), %u textures, %u triangles", (unsigned)(o3::places.size() + o3::mapPlaces.size()), (unsigned)o3::mapPlaces.size(), (unsigned)geo.size(), (unsigned)tris); }
    }
    DWORD cull, at, ab; d->GetRenderState(D3DRS_CULLMODE, &cull); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    { wl::Mat I = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}; SetMat(d, D3DTS_WORLD, I); }
    static std::map<std::string, int> missing;
    for (auto& g : geo) {
        Tex* t = NamedTex(g.first.c_str());
        if (!t) { if (!missing[g.first]++) Diag("3D objects: texture %s not found (the Enhancer's texture archive in MM6_DX9_Assets\\Textures or Data)", g.first.c_str()); continue; }
        d->SetRenderState(D3DRS_ALPHATESTENABLE, t->cut ? TRUE : FALSE);
        if (t->cut) { d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL); }
        bool flow = g.second.flow && g.second.flowSp > 0;
        if (flow) {   // (the fountain's streams run down: BitmapV scrolled, units per second)
            float sc = fmodf((GetTickCount() % 600000) / 1000.0f * g.second.flowSp / std::max(1.0f, g.second.th), 1.0f);
            D3DMATRIX m = {}; m._11 = m._22 = m._33 = m._44 = 1; m._32 = -sc;
            d->SetTransform(D3DTS_TEXTURE0, &m); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        }
        d->SetTexture(0, t->t);
        DrawTris(d, vtx[g.first]);
        if (flow) d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
    d->SetRenderState(D3DRS_CULLMODE, cull); d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab);
}
static bool Is3D(const Bill& b) { return !b.o3d && g_cfg.sprites3D && (b.pid & 7) == 5 && b.t && (b.t->treeBark || b.t->treeLeaf || (b.t->mesh && SolidDecor())); }
// 7.50: monsters (kind 3) are no longer made into a solid slab from their picture's outline: a bat's thin wings became
//  a lumpy block lit cell by cell (one wing bright, the other dark, patches between) and, front and back almost
//  touching, RTX Remix's light caught on the inside - speckled, broken-looking. They are flat again, facing you and
//  lit evenly (as MM6 drew them); items on the ground and spells keep their 3D body.
static bool Is3DFacing(const Bill& b) { return g_cfg.sprites3D && g_cfg.sprites3DAll && (b.pid & 7) != 5 && b.t && b.t->mesh && (b.lying || SolidMonsters()); }   // (8.70: items lying on the ground keep their body; the rest flat unless SolidMonsters)   // (7.51: monsters 3D again)
// the eye-facing body: its front (the picture) towards the eye's place, as wide and tall as the picture
// 5.84: an item at rest: its body laid flat on the ground - the picture's top pointing along ang, its thickness upwards
static void DrawSpriteLying(IDirect3DDevice9* d, const Bill& b) {
    float ca = cosf(b.ang), sa = sinf(b.ang), sxw = b.mirror ? -b.w : b.w, th = b.w * 0.55f;
    D3DMATRIX W = {};
    W._11 = sxw * ca; W._12 = sxw * sa;             // the picture's width
    W._23 = th;                                    // its thickness: up
    W._31 = -b.h * sa; W._32 = b.h * ca;           // its height: along the ground
    W._41 = b.x + 0.5f * b.h * sa; W._42 = b.y - 0.5f * b.h * ca; W._43 = b.z + 0.3f * th + 1.0f; W._44 = 1;
    d->SetTransform(D3DTS_WORLD, &W);
    d->SetStreamSource(0, b.t->mesh, 0, sizeof(wl::Vtx));
    for (UINT k = 0; k < b.t->meshTris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, b.t->meshTris - k));
}
static void DrawSpriteFacing(IDirect3DDevice9* d, const Bill& b, float ex, float ey) {
    if (b.lying) { DrawSpriteLying(d, b); return; }
    float fx = b.x - ex, fy = b.y - ey, l = sqrtf(fx * fx + fy * fy);
    if (l < 1) { fx = 1; fy = 0; } else { fx /= l; fy /= l; }
    float sxw = b.mirror ? -b.w : b.w;
    D3DMATRIX W = {};
    W._11 = sxw * fy; W._12 = -sxw * fx;            // the picture's width across the line of sight
    W._21 = b.w * fx; W._22 = b.w * fy;             // its depth along it (the front, local -y, towards the eye)
    W._33 = b.h; W._41 = b.x; W._42 = b.y; W._43 = b.z; W._44 = 1;
    d->SetTransform(D3DTS_WORLD, &W);
    d->SetStreamSource(0, b.t->mesh, 0, sizeof(wl::Vtx));
    for (UINT k = 0; k < b.t->meshTris; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, b.t->meshTris - k));
}
// Draws the world into the current render target, in the rectangle (vx, vy, vw, vh) where the frame (fw x fh pixels)
// is shown. Leaves its render states behind (the caller keeps a state block).
// ---------------------------------------------------------------- 4.38: grass on the graphics card
// The enhancer's grass (63_Grass) is drawn by its GrassNative.dll into the CPU picture the GPU world replaces - so it was
// gone in Direct3D 9 / RTX. Here the same tufts are real geometry: its own pictures (Data\MM6GraphicsEnhancer-Grass.bin:
// "GRS1", count, scale; then per picture w, h, anchor x, y, levels, and each level w, h and premultiplied BGRA - 12 tufts
// x 17 wind poses), on the same tiles (grass full, jungle nearly, grass / dirt and jungle edges half), not under houses,
// bridges or decorations, the same every frame (a hash of the tile), swaying with the wind. Range by the enhancer's
// own Grass setting (kept in MM6_DX9.ini [GraphicsEnhancerSaved] while the GPU world is on).
namespace grass {
struct Pic { int w = 0, h = 0, lw = 0, lh = 0; float ax = 0, ay = 0; uint64_t off = 0; };
static std::vector<Pic> pics; static float scale = 256; static bool tried = false; static HANDLE file = INVALID_HANDLE_VALUE;
static int range = 0;                                             // world units, 0 = off
static uint32_t mapSig = 0; static std::vector<float> boxes;      // model boxes (x0 y0 x1 y1), padded
static void Load() {
    if (tried) return;
    tried = true;
    int g = GetPrivateProfileIntA("GraphicsEnhancerSaved", "Grass", -1, (ExeDirPath() + "MM6_DX9.ini").c_str());
    if (g < 0) {
        FILE* f = fopen((ExeDirPath() + "Data\\MM6GraphicsEnhancer.ini").c_str(), "r");
        if (f) { char l[256]; while (fgets(l, sizeof l, f)) { int x; if (sscanf(l, " Grass = %d", &x) == 1) g = x; } fclose(f); }
    }
    if (g < 0) g = 2;
    static const int R[5] = {0, 1500, 2500, 4000, 5000};
    range = R[std::max(0, std::min(4, g))];
    // 7.37: the real grass covers the grass areas round you further - [Display] GrassRange (8000 by default; 0 = the
    //  enhancer's Grass setting as before)
    // 7.39: performance - the real grass only near you: [Display] GrassRange = 2200 (units; the ground's own green
    //  grass texture beyond). A larger number reaches further (heavier).
    { int gr = DxIni("GrassRange", 2200); if (gr > 0 && range > 0) range = std::min(20000, gr); }
    if (!range) { Diag("GPU world: grass off (the enhancer's Grass setting)"); return; }
    file = CreateFileA(AssetPath("World", "Grass.bin", "MM6GraphicsEnhancer-Grass.bin").c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, NULL);
    if (file == INVALID_HANDLE_VALUE) { if (!g_cfg.realGrass) range = 0; else Diag("GPU world: real grass, range %d", range); return; }
    uint8_t hd[12];
    if (!ReadAt(file, 0, hd, 12) || memcmp(hd, "GRS1", 4)) { if (!g_cfg.realGrass) range = 0; return; }
    uint32_t n = wl::Get<uint32_t>(hd + 4); scale = wl::Get<float>(hd + 8);
    if (n == 0 || n > 4096 || !(scale > 1 && scale < 10000)) { if (!g_cfg.realGrass) range = 0; return; }
    uint64_t off = 12;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t r[20]; if (!ReadAt(file, off, r, 20)) break;
        Pic p; p.w = wl::Get<uint32_t>(r); p.h = wl::Get<uint32_t>(r + 4); p.ax = wl::Get<float>(r + 8); p.ay = wl::Get<float>(r + 12);
        uint32_t lv = wl::Get<uint32_t>(r + 16); off += 20;
        if (p.w == 0 || p.h == 0 || p.w > 4096 || p.h > 4096 || lv == 0 || lv > 16) break;
        for (uint32_t k = 0; k < lv; k++) {
            uint8_t l[8]; if (!ReadAt(file, off, l, 8)) { lv = 0; break; }
            uint32_t w = wl::Get<uint32_t>(l), h = wl::Get<uint32_t>(l + 4);
            if (k == std::min<uint32_t>(1, lv - 1)) { p.lw = w; p.lh = h; p.off = off + 8; }   // the half-size level (memory)
            off += 8 + (uint64_t)w * h * 4;
        }
        pics.push_back(p);
    }
    if (pics.size() < 17) { pics.clear(); range = 0; return; }
    Diag("GPU world: grass from the enhancer's %u pictures, range %d", (unsigned)pics.size(), range);
}
// 4.89 / 4.90: real grass - blades of their own (five greens, one of them dry), and a meadow's flowers and seed heads
// 7.47: the grass gives back less light - real grass reflects little (most is taken in): its colours a quarter darker,
//  so in sunlight (RTX Remix) it no longer shines pale; the tips' lighter green and dry blades as before, only deeper
static const float kGrassAlbedo = 0.74f;
static Tex* BladeTex(int i) {
    char key[16]; snprintf(key, sizeof key, "gb4:%d", i);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    static const float base[5][3] = {{20, 56, 22}, {26, 66, 24}, {30, 72, 26}, {18, 52, 26}, {44, 70, 30}};   // (7.35: a rich, lush green - as real grass in sun)
    static const float tip[5][3] = {{96, 168, 60}, {116, 184, 66}, {130, 190, 78}, {84, 160, 70}, {150, 176, 92}};
    wl::Image im; im.w = 16; im.h = 64; im.px.resize(16 * 64);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 16; x++) {
        float t = 1.0f - y / 63.0f, e = fabsf(x - 7.5f) / 7.5f, vein = e < 0.2f ? 1.12f : 1.0f - 0.18f * e;
        uint32_t c = 0xFF000000u;
        for (int k = 0; k < 3; k++) { float v = (base[i][k] + (tip[i][k] - base[i][k]) * powf(t, 0.8f)) * vein * kGrassAlbedo; c |= (uint32_t)std::max(0, std::min(255, (int)v)) << (16 - 8 * k); }
        im.px[(size_t)y * 16 + x] = c;
    }
    return Upload(key, im);
}
static Tex* TuftTex(int i) {
    char key[16]; snprintf(key, sizeof key, "gt3:%d", i);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im = pt::TuftTex(i);
    for (uint32_t& c : im.px) {
        uint32_t r = (uint32_t)(((c >> 16) & 255) * kGrassAlbedo), g = (uint32_t)(((c >> 8) & 255) * kGrassAlbedo), b = (uint32_t)((c & 255) * kGrassAlbedo);
        c = (c & 0xFF000000u) | r << 16 | g << 8 | b;
    }
    return Upload(key, im);
}
// 0 lupine spike (purple), 1 pink campion, 2 dandelion, 3 daisy, 4 grass seed plume
static Tex* FlowerTex(int i) {
    char key[16]; snprintf(key, sizeof key, "gf:%d", i);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = 64; im.h = i == 0 || i == 4 ? 128 : 64; im.px.assign((size_t)im.w * im.h, 0);
    if (i == 5) {                                        // 4.91: a broad leaf (tip at the top), a lighter midrib
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
            float t = y / 63.0f, half = 30 * sinf(3.14159f * powf(1 - t, 0.8f)) * (0.35f + 0.65f * t), e = fabsf(x - 31.5f);
            if (e > half) continue;
            float k = 0.8f + 0.35f * (1 - t) - 0.15f * (e / (half + 1)), rib = e < 1.5f ? 1.25f : ((int)(y + e * 0.8f) % 9 == 0 ? 1.08f : 1.0f);
            im.px[(size_t)y * 64 + x] = 0xFF000000u | (uint32_t)std::min(255, (int)(46 * k * rib)) << 16 | (uint32_t)std::min(255, (int)(110 * k * rib)) << 8 | (uint32_t)std::min(255, (int)(32 * k * rib));
        }
        return Upload(key, im);
    }
    auto put = [&](int x, int y, int r, int g, int b) { if (x >= 0 && y >= 0 && x < im.w && y < im.h) im.px[(size_t)y * im.w + x] = 0xFF000000u | (uint32_t)std::max(0, std::min(255, r)) << 16 | (uint32_t)std::max(0, std::min(255, g)) << 8 | (uint32_t)std::max(0, std::min(255, b)); };
    auto blob = [&](float cx, float cy, float rx, float ry, int r, int g, int b) {
        for (int y = (int)(cy - ry) - 1; y <= (int)(cy + ry) + 1; y++) for (int x = (int)(cx - rx) - 1; x <= (int)(cx + rx) + 1; x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry, d = dx * dx + dy * dy;
            if (d <= 1) { float sh = 1.15f - 0.35f * d - 0.15f * dy; put(x, y, (int)(r * sh), (int)(g * sh), (int)(b * sh)); }
        } };
    uint32_t rs = 1234567u + i * 977u;
    auto rnd = [&]() { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0f; };
    if (i == 0) {                                        // lupine: a tapering spike of small pea flowers on a stem
        for (int y = 40; y < 128; y++) for (int x = 31; x <= 32; x++) put(x, y, 50, 80, 30);
        for (int k = 0; k < 70; k++) {
            float t = k / 70.0f, cy = 112 - t * 104, w = 14 * (1 - t * 0.75f);
            float cx = 32 + (rnd() * 2 - 1) * w;
            bool bud = t > 0.75f;
            blob(cx, cy, 4.5f - 2.5f * t, 3.2f - 1.4f * t, bud ? 120 : 90 + (int)(rnd() * 40), bud ? 70 : 60, bud ? 150 : 170 + (int)(rnd() * 50));
            if (!bud && rnd() < 0.5f) blob(cx, cy - 1.5f, 2, 1.2f, 235, 225, 245);          // the white "keel"
        }
    } else if (i == 4) {                                 // seed plume: a loose, nodding head of pale grains
        for (int y = 30; y < 128; y++) put(32 + (int)((y - 30) * 0.05f), y, 150, 150, 90);
        for (int k = 0; k < 90; k++) {
            float t = rnd(), cy = 8 + t * 70, w = 10 * sinf(t * 3.14159f) + 2;
            blob(32 + (rnd() * 2 - 1) * w, cy, 1.6f, 3.2f, 205 + (int)(rnd() * 30), 190 + (int)(rnd() * 25), 130);
        }
    } else {
        int np = i == 1 ? 5 : i == 2 ? 26 : 18;
        float pr = i == 1 ? 13 : i == 2 ? 22 : 24, pw = i == 1 ? 9 : i == 2 ? 3.2f : 4.2f;
        int r = i == 1 ? 225 : i == 2 ? 255 : 250, g = i == 1 ? 70 : i == 2 ? 205 : 250, b = i == 1 ? 165 : i == 2 ? 30 : 245;
        for (int k = 0; k < np; k++) {
            float a = k * 6.2831853f / np + (i == 2 ? rnd() * 0.2f : 0);
            for (float t = 0; t < 1; t += 0.04f) {
                float cx = 32 + cosf(a) * pr * t, cy = 32 + sinf(a) * pr * t, ww = pw * sinf(3.14159f * (0.15f + 0.85f * t));
                blob(cx, cy, std::max(0.8f, ww * 0.6f), std::max(0.8f, ww * 0.6f), r, g, b);
            }
        }
        if (i == 1) blob(32, 32, 4, 4, 250, 200, 220);
        if (i == 3) blob(32, 32, 7, 7, 245, 190, 30);
        if (i == 2) blob(32, 32, 9, 9, 250, 180, 20);
    }
    Tex* t = Upload(key, im);
    return t;
}
static Tex* PicTex(int i) {
    char key[16]; snprintf(key, sizeof key, "g:%d", i);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const Pic& p = pics[i];
    wl::Image im; im.w = p.lw; im.h = p.lh; im.px.resize((size_t)p.lw * p.lh);
    if (!ReadAt(file, p.off, im.px.data(), (uint32_t)(im.px.size() * 4))) { texCache[key]; return nullptr; }
    for (auto& c : im.px) {                                        // premultiplied -> straight
        uint32_t a = c >> 24; if (!a) { c = 0; continue; }
        // (4.39: the file holds R, G, B, A in that byte order - read as BGRA the grass came out blue)
        uint32_t b = std::min<uint32_t>(255, ((c >> 16) & 255) * 255 / a), g = std::min<uint32_t>(255, ((c >> 8) & 255) * 255 / a), r = std::min<uint32_t>(255, (c & 255) * 255 / a);
        c = a << 24 | r << 16 | g << 8 | b;
    }
    Tex* t = Upload(key, im);
    return t->ok ? t : nullptr;
}
static inline uint32_t Hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }
static int Density(const char* name) {
    std::string n = wl::Lower(std::string(name, strnlen(name, 16)));
    if (!n.compare(0, 7, "grastyl")) return 255;
    if (!n.compare(0, 7, "troptyl")) return 230;
    if (!n.compare(0, 5, "grdrt")) return 110;
    if (!n.compare(0, 4, "trop")) return 110;
    return 0;
}
}  // namespace grass
static std::vector<wl::Vtx> gBlades[5], gFlowers[6], gTufts[4];
static IDirect3DVertexBuffer9* gVB[15] = {}; static UINT gVBn[15] = {}; static IDirect3DDevice9* gVBDev = nullptr;
static void GrassReleaseVB() { for (auto& v : gVB) if (v) { GWREL(v); v = nullptr; } for (auto& n : gVBn) n = 0; gVBDev = nullptr; }
static bool GrassVBReady(IDirect3DDevice9* d) { return gVBDev == d; }
static void GrassUpload(IDirect3DDevice9* d) {
    GrassReleaseVB();
    gVBDev = d;
    for (int i = 0; i < 15; i++) {
        const std::vector<wl::Vtx>& v = i < 5 ? gBlades[i] : i < 11 ? gFlowers[i - 5] : gTufts[i - 11];
        if (v.empty()) continue;
        if (FAILED(d->CreateVertexBuffer((UINT)(v.size() * sizeof(wl::Vtx)), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, D3DPOOL_MANAGED, &gVB[i], NULL))) { gVB[i] = nullptr; continue; }
        void* p = nullptr;
        if (FAILED(gVB[i]->Lock(0, 0, &p, 0))) { gVB[i]->Release(); gVB[i] = nullptr; continue; }
        memcpy(p, v.data(), v.size() * sizeof(wl::Vtx)); gVB[i]->Unlock();
        gVBn[i] = (UINT)(v.size() / 3);
    }
}
static DynVB gNearVB[2][15]; static uint32_t gNearVer = 0; static bool gUseNear = false;
static void GrassDraw(IDirect3DDevice9* d, bool cached, size_t clumps) {
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    size_t tris = 0;
    for (int i = 0; i < 15; i++) {
        Tex* t = i < 5 ? grass::BladeTex(i) : i < 11 ? grass::FlowerTex(i - 5) : grass::TuftTex(i - 11);
        if (!t) continue;
        d->SetTexture(0, t->t);
        d->SetRenderState(D3DRS_ALPHATESTENABLE, i < 5 ? FALSE : TRUE);
        if (i >= 5) { d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL); }
        if (cached) {
            if (!gVB[i] || !gVBn[i]) continue;
            d->SetStreamSource(0, gVB[i], 0, sizeof(wl::Vtx));
            for (UINT k = 0; k < gVBn[i]; k += 20000) PerfDP(d, D3DPT_TRIANGLELIST, k * 3, std::min<UINT>(20000, gVBn[i] - k));
            tris += gVBn[i];
        } else {
            const std::vector<wl::Vtx>& v = i < 5 ? gBlades[i] : i < 11 ? gFlowers[i - 5] : gTufts[i - 11];
            if (v.empty()) continue;
            if (gUseNear) DrawKept(d, gNearVB[C == &ctxMain ? 0 : 1][i], v, gNearVer, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); else DrawTris(d, v);   // (7.42)
            tris += v.size() / 3;
        }
    }
    if (cached) d->SetStreamSource(0, NULL, 0, 0);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    static DWORD lastR = 0; DWORD nowR = GetTickCount();
    if (nowR - lastR > 10000) { lastR = nowR; Diag("GPU world: real grass (meadow) - %u clumps, %u triangles%s", (unsigned)clumps, (unsigned)tris, cached ? ", kept on the card" : ""); }
}
// 6.55: the Graphics Enhancer's reed clumps (Data\MM6GraphicsEnhancer-Reeds.bin: "RED1", poses, a reference height, then
// each pose w, h, anchor x, y, its levels w, h, RGBA) - the eight poses of a clump bending in the wind, as textures
static Tex* ReedTex(int pose, float& aw, float& ah, float& ax, float& ay) {
    static std::vector<std::array<float, 4>> dims; static bool tried = false; static float refH = 250;
    char key[16]; snprintf(key, sizeof key, "reed:%d", pose);
    if (!tried) {
        tried = true;
        std::vector<char> f; if (FILE* fp = fopen(AssetPath("World", "Reeds.bin", "MM6GraphicsEnhancer-Reeds.bin").c_str(), "rb")) { fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET); if (n > 0 && n < (64 << 20)) { f.resize(n); if (fread(f.data(), 1, n, fp) != (size_t)n) f.clear(); } fclose(fp); }
        if (f.size() > 32 && !memcmp(f.data(), "RED1", 4)) {
            int np = *(const int32_t*)(f.data() + 4); refH = *(const float*)(f.data() + 8); size_t o = 12;
            for (int p = 0; p < np && p < 16 && o + 20 <= f.size(); p++) {
                int w = *(const int32_t*)(f.data() + o), h = *(const int32_t*)(f.data() + o + 4); float axx = *(const float*)(f.data() + o + 8), ayy = *(const float*)(f.data() + o + 12); int nl = *(const int32_t*)(f.data() + o + 16); o += 20;
                for (int l = 0; l < nl && o + 8 <= f.size(); l++) {
                    int lw = *(const int32_t*)(f.data() + o), lh = *(const int32_t*)(f.data() + o + 4); o += 8;
                    if (lw <= 0 || lh <= 0 || o + (size_t)lw * lh * 4 > f.size()) { o = f.size(); break; }
                    if (l == 0) {
                        wl::Image im; im.w = lw; im.h = lh; im.px.resize((size_t)lw * lh);
                        const uint8_t* src = (const uint8_t*)f.data() + o;
                        for (size_t i = 0; i < im.px.size(); i++) { uint8_t r = src[i * 4], g = src[i * 4 + 1], b = src[i * 4 + 2], a = src[i * 4 + 3]; im.px[i] = (uint32_t)(a >= 128 ? 255 : 0) << 24 | r << 16 | g << 8 | b; }
                        char k2[16]; snprintf(k2, sizeof k2, "reed:%d", p); Upload(k2, im);
                    }
                    o += (size_t)lw * lh * 4;
                }
                dims.push_back({(float)w, (float)h, axx, ayy});
            }
            Diag("GPU world: the enhancer's reeds - %d poses", (int)dims.size());
        } else Diag("GPU world: Data\\MM6GraphicsEnhancer-Reeds.bin not there - no reeds");
    }
    if (pose < 0 || pose >= (int)dims.size()) return nullptr;
    auto it = texCache.find(key); if (it == texCache.end() || !it->second.ok) return nullptr;
    float k = 1.0f / std::max(1.0f, refH);
    aw = dims[pose][0] * k; ah = dims[pose][1] * k; ax = dims[pose][2] * k; ay = dims[pose][3] * k;
    return &it->second;
}
// 6.65: real 3D reeds instead of the enhancer's flat pictures - every clump a tuft of stems built as geometry: each
// stem a long tapering blade with a folded (V-shaped) cross-section, curving out and over under its own weight, some
// of them carrying a cattail head (a brown, eight-sided spike on a thin tip), a few broad leaves arching out low; the
// whole clump sways with gusts running over the bank. Seen from any side, lit and shadowed as real geometry in RTX.
// [Display] Reeds3D = 0: the enhancer's pictures as in 6.55.
static Tex* Reed3DTex(int which) {                                       // 0 blade, 1 cattail head
    const char* key = which ? "rd3:head2" : "rd3:blade2";
    auto it = texCache.find(key); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = 64; im.h = 256; im.px.resize((size_t)im.w * im.h);
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        float u = (x + 0.5f) / im.w, v = (y + 0.5f) / im.h;                 // v: 0 tip .. 1 foot
        float r, g, b;
        if (!which) {
            // green, yellower and lighter towards the tip, darker and bluer at the foot; a pale midrib, fine veins
            float t = v;
            r = 88 - 36 * t; g = 124 - 30 * t; b = 62 - 8 * t;                 // (7.34: a cooler, blue-green reed leaf)
            float tipDry = std::max(0.0f, 0.18f - v) / 0.18f; r += 70 * tipDry; g += 40 * tipDry; b += 12 * tipDry;
            float mid = expf(-powf((u - 0.5f) * 14.0f, 2)); r += 22 * mid; g += 26 * mid; b += 10 * mid;
            float vein = 0.5f + 0.5f * sinf(u * 70.0f); r *= 0.92f + 0.08f * vein; g *= 0.92f + 0.08f * vein;
            float n = sky::Fbm(u * 6, v * 40, 3, 71); r *= 0.85f + 0.3f * n; g *= 0.88f + 0.24f * n; b *= 0.9f + 0.2f * n;
        } else {
            float n = sky::Fbm(u * 10, v * 30, 4, 73), f2 = sky::Fbm(u * 60, v * 120, 2, 74);   // (7.34: dense velvet - fine fluff, darker chocolate brown)
            r = 78 + 34 * n + 26 * (f2 - 0.5f); g = 50 + 20 * n + 16 * (f2 - 0.5f); b = 30 + 10 * n + 8 * (f2 - 0.5f);
            float sh = 0.82f + 0.18f * sinf(u * 6.2831853f); r *= sh; g *= sh; b *= sh;
        }
        im.px[(size_t)y * im.w + x] = 0xFF000000u | (uint32_t)std::min(255.0f, std::max(0.0f, r)) << 16 | (uint32_t)std::min(255.0f, std::max(0.0f, g)) << 8 | (uint32_t)std::min(255.0f, std::max(0.0f, b));
    }
    return Upload(key, im);
}
static void DrawReeds3D(IDirect3DDevice9* d, float ex, float ey) {
    Tex* tb = Reed3DTex(0); Tex* th = Reed3DTex(1); if (!tb || !th) return;
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    static std::vector<wl::Vtx> vb, vh; static AnimClock reedClk; static size_t reedN = (size_t)-1;
    bool reedDue = AnimDue(reedClk) || reedN != reeds.size(); reedN = reeds.size();
    if (reedDue) { vb.clear(); vh.clear(); }
    const float RANGE = 9000.0f, NEAR_ = 2600.0f, SIZE = 300.0f;
    auto H1 = [](uint32_t h) { h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16; return (h & 0xFFFFFF) / 16777216.0f; };
    if (reedDue) for (const ReedC& r : reeds) {
        float dx = r.x - ex, dy = r.y - ey, dd = dx * dx + dy * dy; if (dd > RANGE * RANGE) continue;
        if (!InView(r.x, r.y, r.z + SIZE * r.s * 0.5f, SIZE * r.s)) continue;   // (7.38: only the reeds in view are built and swayed)
        bool nearC = dd < NEAR_ * NEAR_;
        // the gust over this clump: a slow wave across the map along the wind, and a quicker flutter
        float gust = sinf(tsec * 1.1f - (r.x * 30 + r.y * 12) * 0.00009f + r.ph * 0.3f) * 0.5f + 0.5f;
        gust = gust * 0.75f + 0.25f * (sinf(tsec * 2.7f + r.ph) * 0.5f + 0.5f);
        const float windX = 0.92f, windY = 0.38f;
        uint32_t seed = (uint32_t)(r.x * 13 + r.y * 7) ^ 0xA5EEDu;
        int stems = nearC ? 13 : 5, segs = nearC ? 4 : 2;
        float S = SIZE * r.s;
        for (int k = 0; k < stems; k++) {
            float a = r.rot + 6.2831853f * H1(seed + k * 11), rad = S * 0.10f * sqrtf(H1(seed + k * 11 + 1));
            float bx = r.x + cosf(a) * rad, by = r.y + sinf(a) * rad;
            bool leaf = k % 5 == 4;                                          // (broad, low, arching leaves)
            float len = S * (leaf ? 0.55f + 0.25f * H1(seed + k * 11 + 2) : 0.75f + 0.45f * H1(seed + k * 11 + 2));
            float lean = (leaf ? 0.55f : 0.12f + 0.20f * H1(seed + k * 11 + 3));   // how far it leans out from the clump
            float wid = S * (leaf ? 0.050f : 0.024f + 0.010f * H1(seed + k * 11 + 4));
            float sway = (0.10f + 0.22f * gust) * (0.7f + 0.6f * H1(seed + k * 11 + 5));
            float ox = cosf(a), oy = sinf(a);                                 // outwards
            // the stem's line: up, bending out and with the wind, more towards the tip
            auto at = [&](float t, float& px, float& py, float& pz) {
                float bend = t * t;
                px = bx + (ox * lean + windX * sway) * len * bend; py = by + (oy * lean + windY * sway) * len * bend;
                pz = r.z + len * (t - 0.5f * (lean + sway) * bend * 0.8f);
            };
            // the blade: a folded ribbon (two strips meeting at the midrib), tapering to a point
            float sideX = -oy, sideY = ox;                                    // across the blade
            for (int sg = 0; sg < segs; sg++) {
                float t0 = (float)sg / segs, t1 = (float)(sg + 1) / segs;
                float x0, y0, z0, x1, y1, z1; at(t0, x0, y0, z0); at(t1, x1, y1, z1);
                float w0 = wid * (1.0f - t0 * 0.92f), w1 = wid * (1.0f - t1 * 0.92f);
                if (sg == segs - 1) w1 = 0;
                const float fold = 0.35f;                                     // (the V: the edges set back from the midrib)
                for (int side = -1; side <= 1; side += 2) {
                    wl::Vtx m0(x0, y0, z0, 0.5f, 1 - t0), m1(x1, y1, z1, 0.5f, 1 - t1);
                    wl::Vtx e0(x0 + sideX * w0 * side - ox * w0 * fold, y0 + sideY * w0 * side - oy * w0 * fold, z0, side < 0 ? 0.0f : 1.0f, 1 - t0);
                    wl::Vtx e1(x1 + sideX * w1 * side - ox * w1 * fold, y1 + sideY * w1 * side - oy * w1 * fold, z1, side < 0 ? 0.0f : 1.0f, 1 - t1);
                    float nx = ox + sideX * side * 0.35f, ny = oy + sideY * side * 0.35f, nz = 0.45f, nl = sqrtf(nx * nx + ny * ny + nz * nz);
                    for (wl::Vtx* v : {&m0, &m1, &e0, &e1}) { v->nx = nx / nl; v->ny = ny / nl; v->nz = nz / nl; }
                    vb.push_back(m0); vb.push_back(e0); vb.push_back(m1);
                    if (w1 > 0) { vb.push_back(e0); vb.push_back(e1); vb.push_back(m1); }
                }
            }
            // a cattail head on some of the upright stems: an eight-sided brown spike below the tip
            if (!leaf && nearC && H1(seed + k * 11 + 6) < 0.35f) {
                // 7.34: a real cattail - a slim, round, velvety spike (12 sides, rounded at both ends), the bare stalk tip
                //  going on above it as a thin spike
                float hx0, hy0, hz0, hx1, hy1, hz1; at(0.66f, hx0, hy0, hz0); at(0.86f, hx1, hy1, hz1);
                float hr = S * 0.020f;
                {   float tx, ty, tz; at(1.0f, tx, ty, tz);                   // (the spike above the head)
                    float sw2 = S * 0.004f; wl::Vtx a1(hx1 - sw2, hy1, hz1, 0.5f, 0.02f), a2(hx1 + sw2, hy1, hz1, 0.5f, 0.02f), a3(tx, ty, tz, 0.5f, 0.0f);
                    wl::Vtx b1(hx1, hy1 - sw2, hz1, 0.5f, 0.02f), b2(hx1, hy1 + sw2, hz1, 0.5f, 0.02f);
                    for (wl::Vtx* v : {&a1, &a2, &a3, &b1, &b2}) { v->nx = 0.7f; v->ny = 0.0f; v->nz = 0.7f; }
                    vh.push_back(a1); vh.push_back(a2); vh.push_back(a3); vh.push_back(b1); vh.push_back(b2); vh.push_back(a3); }
                for (int cap = 0; cap < 2; cap++) {                           // (rounded ends)
                    float cx = cap ? hx1 : hx0, cy = cap ? hy1 : hy0, cz = cap ? hz1 : hz0, sx2, sy2, sz2;
                    if (cap) at(0.90f, sx2, sy2, sz2); else at(0.62f, sx2, sy2, sz2);
                    for (int q = 0; q < 12; q++) {
                        float a0 = q * 0.5235988f, a1 = (q + 1) * 0.5235988f;
                        wl::Vtx c0(cx + cosf(a0) * hr, cy + sinf(a0) * hr, cz, q / 12.0f, cap ? 0.0f : 1.0f), c1(cx + cosf(a1) * hr, cy + sinf(a1) * hr, cz, (q + 1) / 12.0f, cap ? 0.0f : 1.0f), ct(sx2, sy2, sz2, 0.5f, cap ? 0.0f : 1.0f);
                        c0.nx = cosf(a0); c0.ny = sinf(a0); c0.nz = cap ? 0.6f : -0.6f; c1.nx = cosf(a1); c1.ny = sinf(a1); c1.nz = c0.nz; ct.nx = 0; ct.ny = 0; ct.nz = cap ? 1.0f : -1.0f;
                        vh.push_back(c0); vh.push_back(c1); vh.push_back(ct);
                    }
                }
                for (int q = 0; q < 12; q++) {
                    float a0 = q * 0.5235988f, a1 = (q + 1) * 0.5235988f;
                    float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
                    wl::Vtx p00(hx0 + c0 * hr, hy0 + s0 * hr, hz0, q / 12.0f, 1), p01(hx0 + c1 * hr, hy0 + s1 * hr, hz0, (q + 1) / 12.0f, 1);
                    wl::Vtx p10(hx1 + c0 * hr, hy1 + s0 * hr, hz1, q / 12.0f, 0), p11(hx1 + c1 * hr, hy1 + s1 * hr, hz1, (q + 1) / 12.0f, 0);
                    p00.nx = p10.nx = c0; p00.ny = p10.ny = s0; p01.nx = p11.nx = c1; p01.ny = p11.ny = s1;
                    p00.nz = p01.nz = p10.nz = p11.nz = 0;
                    vh.push_back(p00); vh.push_back(p01); vh.push_back(p11); vh.push_back(p00); vh.push_back(p11); vh.push_back(p10);
                }
            }
        }
    }
    if (vb.empty()) return;
    DWORD at, ab, cm, lt; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_CULLMODE, &cm); d->GetRenderState(D3DRS_LIGHTING, &lt);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I);
    static DynVB kb2[2], kh2[2]; static uint32_t rver = 0; if (reedDue) rver++; DynVB& kb = kb2[C == &ctxMain ? 0 : 1]; DynVB& kh = kh2[C == &ctxMain ? 0 : 1];
    d->SetTexture(0, tb->t); DrawKept(d, kb, vb, rver, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    if (!vh.empty()) { d->SetTexture(0, th->t); DrawKept(d, kh, vh, rver, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); }
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_CULLMODE, cm); d->SetRenderState(D3DRS_LIGHTING, lt);
    static DWORD lastD = 0; if (GetTickCount() - lastD > 15000) { lastD = GetTickCount(); Diag("GPU world: 3D reeds - %u blade and %u head triangles", (unsigned)(vb.size() / 3), (unsigned)(vh.size() / 3)); }
}
static void DrawReeds(IDirect3DDevice9* d, float ex, float ey) {
    if (reeds.empty()) return;
    { bool r3 = DxIni("Reeds3D", 1) != 0;
      if (r3) { DrawReeds3D(d, ex, ey); return; } }
    float aw, ah, ax, ay; if (!ReedTex(0, aw, ah, ax, ay)) return;
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    static std::vector<wl::Vtx> pv[8];
    for (auto& v : pv) v.clear();
    const float RANGE = 9000.0f, SIZE = 260.0f;                         // (a full clump about the party's height and a half)
    for (const ReedC& r : reeds) {
        float dx = r.x - ex, dy = r.y - ey; if (dx * dx + dy * dy > RANGE * RANGE) continue;
        // gusts sweeping over them along the wind: the pose by a slow wave across the map
        float g = sinf(tsec * 1.1f - (r.x * 30 + r.y * 12) * 0.00009f + r.ph * 0.3f) * 0.5f + 0.5f;
        g = g * 0.8f + 0.2f * (sinf(tsec * 2.7f + r.ph) * 0.5f + 0.5f);
        int pose = std::max(0, std::min(7, (int)(g * 7.99f)));
        float w2, h2, ax2, ay2; if (!ReedTex(pose, w2, h2, ax2, ay2)) continue;
        float S = SIZE * r.s, L = ax2 * S, R = (w2 - ax2) * S, T = ay2 * S, B = (h2 - ay2) * S;   // (the anchor at the clump's foot)
        for (int pl = 0; pl < 2; pl++) {                                // two crossed pictures
            float a = r.rot + pl * 1.5707963f, cx = cosf(a), sy = sinf(a);
            wl::Vtx q[4] = {wl::Vtx(r.x - cx * L, r.y - sy * L, r.z + T, 0, 0), wl::Vtx(r.x + cx * R, r.y + sy * R, r.z + T, 1, 0),
                            wl::Vtx(r.x + cx * R, r.y + sy * R, r.z - B, 1, 1), wl::Vtx(r.x - cx * L, r.y - sy * L, r.z - B, 0, 1)};
            for (auto& v : q) { v.nx = -sy; v.ny = cx; v.nz = 0.3f; }
            auto& o = pv[pose]; o.push_back(q[0]); o.push_back(q[1]); o.push_back(q[2]); o.push_back(q[0]); o.push_back(q[2]); o.push_back(q[3]);
        }
    }
    DWORD at, ab, cm; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_CULLMODE, &cm);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DWORD lt; d->GetRenderState(D3DRS_LIGHTING, &lt); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I);
    for (int p = 0; p < 8; p++) if (!pv[p].empty()) { float a1, a2, a3, a4; Tex* t = ReedTex(p, a1, a2, a3, a4); if (t) { d->SetTexture(0, t->t); DrawTris(d, pv[p]); } }
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_CULLMODE, cm); d->SetRenderState(D3DRS_LIGHTING, lt);
}

// ================================================================ 8.54: wildlife (the Enhancer's 48_Birds / 50_Reeds, rebuilt)
// The Enhancer's own pictures (MM6_DX9_Assets\World\*.bin, else Data\MM6GraphicsEnhancer-*.bin): a sheet of frames each
// with its anchor (feet / waterline) and its mip levels, RGBA. Here they are real billboards in the 3D world (RTX Remix
// lights them): water lilies on ponds, ducks on fresh water near the bank, dragonflies at the reeds by day, sparrows
// pecking on the ground that fly off when the party comes near, small flocks crossing the sky, and now and then a whale
// breaching in the open sea. By day only (lilies always), none in rain. [Display] Wildlife = 0 turns the animals off.
namespace wild {
struct Frame { Tex* t = nullptr; float w = 0, h = 0, ax = 0, ay = 0; };      // in units of the sheet's reference size
struct Sheet { std::vector<Frame> f; bool tried = false; };
static Sheet sheets[2][5];                                                   // (per device: RTX Remix's and our own - the regular picture)
static void Forget(bool mainCtx) { for (Sheet& sh : sheets[mainCtx ? 0 : 1]) { sh.f.clear(); sh.tried = false; } }   // (8.72: their textures are gone)
#define birdsS (sheets[C == &ctxMain ? 0 : 1][0])
#define ducksS (sheets[C == &ctxMain ? 0 : 1][1])
#define dflyS (sheets[C == &ctxMain ? 0 : 1][2])
#define whaleS (sheets[C == &ctxMain ? 0 : 1][3])
#define lilyS (sheets[C == &ctxMain ? 0 : 1][4])
static bool LoadSheet(Sheet& s, const char* name, const char* magic) {
    if (s.tried) return !s.f.empty(); s.tried = true;
    std::string ge = std::string("MM6GraphicsEnhancer-") + name + ".bin", own = std::string(name) + ".bin";
    std::vector<uint8_t> f; if (FILE* fp = fopen(AssetPath("World", own.c_str(), ge.c_str()).c_str(), "rb")) { fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET); if (n > 0 && n < (96 << 20)) { f.resize(n); if (fread(f.data(), 1, n, fp) != (size_t)n) f.clear(); } fclose(fp); }
    if (f.size() < 40 || memcmp(f.data(), magic, 4)) { Diag("Wildlife: %s not there - none of them", own.c_str()); return false; }
    int n = Get<int32_t>(f.data() + 4); float ref = std::max(1.0f, Get<float>(f.data() + 8)); size_t o = 12;
    for (int i = 0; i < n && i < 256 && o + 28 <= f.size(); i++) {
        float ax = Get<float>(f.data() + o + 8), ay = Get<float>(f.data() + o + 12); o += 16;
        int m = Get<int32_t>(f.data() + o), w = Get<int32_t>(f.data() + o + 4), h = Get<int32_t>(f.data() + o + 8); o += 12;
        if (w <= 0 || h <= 0 || o + (size_t)w * h * 4 > f.size()) break;
        wl::Image im; im.w = w; im.h = h; im.px.resize((size_t)w * h); const uint8_t* src = f.data() + o;
        for (size_t k = 0; k < im.px.size(); k++) { uint8_t a = src[k * 4 + 3]; im.px[k] = (uint32_t)(a >= 72 ? 255 : 0) << 24 | src[k * 4] << 16 | src[k * 4 + 1] << 8 | src[k * 4 + 2]; }
        char key[32]; snprintf(key, sizeof key, "wild:%s:%d", name, i);   // (each device its own copy)
        Frame fr; fr.t = Upload(key, im); fr.w = w / ref; fr.h = h / ref; fr.ax = ax / ref; fr.ay = ay / ref;
        if (!fr.t || !fr.t->ok) fr.t = nullptr;
        s.f.push_back(fr);
        o += (size_t)w * h * 4;
        for (int l = 1; l < m && o + 8 <= f.size(); l++) { int lw = Get<int32_t>(f.data() + o), lh = Get<int32_t>(f.data() + o + 4); o += 8 + (size_t)std::max(0, lw) * std::max(0, lh) * 4; }
    }
    Diag("Wildlife: %s - %d pictures", own.c_str(), (int)s.f.size());
    return !s.f.empty();
}
static uint32_t Hs(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
static uint32_t rng = 12345; static float Rf() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0f; }
static int KindAt(const uint8_t* k, float x, float y) { int tx = (int)floorf(x / 512) + 64, ty = 63 - (int)floorf(y / 512); if (tx < 0 || ty < 0 || tx > 127 || ty > 127) return -1; return k[ty * 128 + tx]; }
static float WaterZ(float x, float y) {                                   // (the water tile's surface, as the 3D world lays it)
    uint32_t hm = Rd<uint32_t>(mm::OUTDOOR + 180); if (!Readable((void*)(uintptr_t)hm, 16384)) return 0;
    const uint8_t* h = (const uint8_t*)(uintptr_t)hm; int tx = (int)floorf(x / 512) + 64, ty = 63 - (int)floorf(y / 512);
    tx = std::max(0, std::min(126, tx)); ty = std::max(0, std::min(126, ty));
    return std::min(std::min(h[ty * 128 + tx], h[ty * 128 + tx + 1]), std::min(h[(ty + 1) * 128 + tx], h[(ty + 1) * 128 + tx + 1])) * 32.0f - 4;
}
static bool NearLand(const uint8_t* k, int tx, int ty) { for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int x = tx + dx, y = ty + dy; if (x >= 0 && y >= 0 && x < 128 && y < 128 && k[y * 128 + x] == 0) return true; } return false; }
static bool NearWater(const uint8_t* k, float x, float y, float r) { for (float dy = -r; dy <= r; dy += 256) for (float dx = -r; dx <= r; dx += 256) { int q = KindAt(k, x + dx, y + dy); if (q != 0) return true; } return false; }

struct Lily { float x, y, z, rot, size; };
struct Duck { int kind; float a, r, ph; };                                 // kind 0 drake 1 female 2 duckling; angle on the group's round
struct DuckGroup { float cx, cy, z, r, speed, dir; std::vector<Duck> d; };
struct Dfly { float hx, hy, hz, x, y, z, tx, ty, tz, t, vx, vy; int col; bool dart; };
struct Bird { float x, y, z, vx, vy, vz, ph, peckAt; bool fly; };
struct BirdGroup { float x, y, z; std::vector<Bird> b; bool flying = false; float flyT = 0; bool chirps; };
struct Whale { bool on = false; float x, y, z, t = 0, dirX = 1; DWORD next = 0; };
static std::vector<Lily> lilies; static std::vector<DuckGroup> ducks; static std::vector<Dfly> dflies; static std::vector<BirdGroup> groups;
static std::vector<std::pair<float, float>> emptyUntil;                     // (an area left empty a while after its birds flew off)
static std::vector<DWORD> emptyAt; static Whale whale; static uint32_t mapSig = 0; static DWORD lastMs = 0, nextFlock = 0, nextGroupTry = 0;
static volatile LONG takeoffs = 0;
static float nearDuck = 1e9f, nearDuckX = 0, nearDuckY = 0, nearBird = 1e9f, nearBirdX = 0, nearBirdY = 0;
static bool On() { return DxIni("Wildlife", 1) != 0; }

static void PlanMap(const uint8_t* k) {
    lilies.clear(); ducks.clear(); dflies.clear(); groups.clear(); emptyUntil.clear(); emptyAt.clear(); whale = Whale();
    // water lilies: ponds and lakes (not streams, not the sea), near the bank
    for (int ty = 0; ty < 128; ty++) for (int tx = 0; tx < 128; tx++) {
        if (k[ty * 128 + tx] != 3 || !NearLand(k, tx, ty)) continue;
        uint32_t h = Hs(tx * 131 + ty * 977 + 5); if ((h & 255) > 70) continue;
        int n = 1 + (h >> 8) % 3;
        for (int i = 0; i < n && lilies.size() < 160; i++) {
            uint32_t q = Hs(h + i * 7919);
            float x = (tx - 64 + ((q & 1023) / 1024.0f)) * 512, y = (63 - ty + (((q >> 10) & 1023) / 1024.0f)) * 512;
            if (KindAt(k, x, y) != 3) continue;
            lilies.push_back({x, y, WaterZ(x, y) + 2, ((q >> 20) & 1023) / 1024.0f * 6.2831853f, 0.7f + ((q >> 4) & 63) / 63.0f * 0.6f});
        }
    }
    // ducks: groups on fresh water near the bank
    std::vector<int> bank; for (int i = 0; i < 16384; i++) if ((k[i] == 2 || k[i] == 3) && NearLand(k, i & 127, i >> 7)) bank.push_back(i);
    int ng = std::min(10, (int)bank.size() / 25 + (bank.empty() ? 0 : 1));
    for (int g = 0; g < ng; g++) {
        int c = bank[Hs(g * 4099 + 17) % bank.size()]; float cx = ((c & 127) - 64 + 0.5f) * 512, cy = (63 - (c >> 7) + 0.5f) * 512;
        DuckGroup dg; dg.cx = cx; dg.cy = cy; dg.z = WaterZ(cx, cy); dg.r = 120 + Rf() * 260; dg.speed = 18 + Rf() * 14; dg.dir = Rf() < 0.5f ? -1.0f : 1.0f;
        float roll = Rf(); float base = Rf() * 6.28f;
        if (roll < 0.15f) { int n = 8 + (int)(Rf() * 8); for (int i = 0; i < n; i++) dg.d.push_back({Rf() < 0.5f ? 0 : 1, base - i * 0.22f * dg.dir, (Rf() - 0.5f) * 60, Rf() * 8}); }
        else if (roll < 0.40f) { dg.d.push_back({1, base, 0, 0}); int n = 3 + (int)(Rf() * 5); for (int i = 0; i < n; i++) dg.d.push_back({2, base - (i + 1) * 0.16f * dg.dir, 0, Rf() * 8}); }
        else { int n = 1 + (int)(Rf() * 3); for (int i = 0; i < n; i++) dg.d.push_back({i == 1 ? 1 : (Rf() < 0.5f ? 0 : 1), base - i * 0.3f * dg.dir, (Rf() - 0.5f) * 40, Rf() * 8}); }
        ducks.push_back(dg);
    }
    // dragonflies: at a third of the reed clumps, 1-2 each
    for (size_t i = 0; i < reeds.size() && dflies.size() < 60; i++) {
        if (Hs((uint32_t)i * 31 + 7) % 3) continue;
        int n = 1 + (Hs((uint32_t)i) & 1);
        for (int j = 0; j < n; j++) { const ReedC& r = reeds[i]; Dfly f; f.hx = r.x; f.hy = r.y; f.hz = r.z + 90; f.x = f.tx = r.x; f.y = f.ty = r.y; f.z = f.tz = f.hz; f.t = Rf() * 3; f.vx = 1; f.vy = 0; f.col = (int)(Rf() * 4) & 3; f.dart = false; dflies.push_back(f); }
    }
    Diag("Wildlife: %d water lilies, %d duck groups, %d dragonflies on this map", (int)lilies.size(), (int)ducks.size(), (int)dflies.size());
}
// a resting sparrow group: on open level ground, away from water, houses and trees, out of the party's way
static bool GroundSpot(const uint8_t* k, float x, float y, float& z) {
    if (KindAt(k, x, y) != 0 || NearWater(k, x, y, 400)) return false;
    double g, g2, g3; if (!o3::GroundAt(x, y, g) || !o3::GroundAt(x + 60, y, g2) || !o3::GroundAt(x, y + 60, g3) || fabs(g2 - g) > 12 || fabs(g3 - g) > 12) return false;
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t mp = Rd<uint32_t>(mm::OUTDOOR + 216);
    if (nm > 0 && nm < 2000 && Readable((void*)(uintptr_t)mp, (size_t)nm * 0xBC))
        for (int i = 0; i < nm; i++) { const uint8_t* b = (const uint8_t*)(uintptr_t)mp + (size_t)i * 0xBC;
            if (x > Get<int32_t>(b + 0x7C) - 250 && x < Get<int32_t>(b + 0x88) + 250 && y > Get<int32_t>(b + 0x80) - 250 && y < Get<int32_t>(b + 0x8C) + 250) return false; }
    for (const Bill& b : bills) if ((b.pid & 7) == 5 && fabsf(b.x - x) < 220 && fabsf(b.y - y) < 220) return false;
    for (size_t i = 0; i < emptyUntil.size(); i++) if (GetTickCount() < emptyAt[i] && fabsf(emptyUntil[i].first - x) < 1200 && fabsf(emptyUntil[i].second - y) < 1200) return false;
    z = (float)g; return true;
}
static void Tick(const uint8_t* k, float ex, float ey, float ez, float yaw) {
    DWORD now = GetTickCount(); float dt = lastMs ? std::min(0.1f, (now - lastMs) / 1000.0f) : 0; lastMs = now;
    if (dt <= 0) return;
    int hour = Rd<int32_t>(0x908D20); bool day = hour >= 6 && hour < 20;
    float c0, rain = 0, st; int md; bool rf, fl; if (!Gfx_Weather(c0, rain, st, md, rf, fl)) rain = 0;
    bool active = On() && day && rain < 0.15f;
    // ducks paddle round
    nearDuck = 1e9f;
    for (auto& g : ducks) {
        float step = g.speed * dt / std::max(60.0f, g.r) * g.dir;
        bool ok = true;
        for (auto& d : g.d) { float na = d.a + step, rr = g.r + d.r; if (KindAt(k, g.cx + cosf(na) * rr, g.cy + sinf(na) * rr) == 0) ok = false; }
        if (!ok) g.dir = -g.dir; else for (auto& d : g.d) d.a += step;
        for (auto& d : g.d) d.ph += dt * 6;
        if (active) { float dx = g.cx - ex, dy = g.cy - ey, dd = sqrtf(dx * dx + dy * dy); if (dd < nearDuck) { nearDuck = dd; nearDuckX = dd > 1 ? dx / dd : 0; nearDuckY = dd > 1 ? dy / dd : 0; } }
    }
    // dragonflies: hover, then dart to another spot near their reeds
    for (auto& f : dflies) {
        if (fabsf(f.hx - ex) > 4000 || fabsf(f.hy - ey) > 4000) continue;
        f.t -= dt;
        if (f.t <= 0) { float a = Rf() * 6.28f, r = 40 + Rf() * 220; f.tx = f.hx + cosf(a) * r; f.ty = f.hy + sinf(a) * r; f.tz = f.hz - 40 + Rf() * 110; f.t = 1.2f + Rf() * 2.8f; f.dart = true; }
        float dx = f.tx - f.x, dy = f.ty - f.y, dz = f.tz - f.z, l = sqrtf(dx * dx + dy * dy + dz * dz);
        if (l > 4) { float sp = std::min(l, 380.0f * dt); f.x += dx / l * sp; f.y += dy / l * sp; f.z += dz / l * sp; if (fabsf(dx) + fabsf(dy) > 1) { f.vx = dx; f.vy = dy; } }
        else f.dart = false;
    }
    // sparrows on the ground; they fly off when the party comes near
    nearBird = 1e9f;
    if (active && now >= nextGroupTry && groups.size() < 5) {
        nextGroupTry = now + 1500;
        float a = yaw + 3.14159f + (Rf() - 0.5f) * 3.6f, r = 1800 + Rf() * 2200, x = ex + cosf(a) * r, y = ey + sinf(a) * r, z;   // (out of view: behind or to the side)
        if (GroundSpot(k, x, y, z)) {
            BirdGroup g; g.x = x; g.y = y; g.z = z; g.chirps = Rf() < 0.2f + 0.8f * (groups.empty() ? 1.0f : 0.0f) * 0.25f;
            int n = 3 + (int)(Rf() * 5);
            for (int i = 0; i < n; i++) { Bird b; float ba = Rf() * 6.28f, br = Rf() * 70; b.x = x + cosf(ba) * br; b.y = y + sinf(ba) * br; double gz; b.z = o3::GroundAt(b.x, b.y, gz) ? (float)gz : z; b.vx = b.vy = b.vz = 0; b.ph = Rf() * 10; b.peckAt = Rf() * 3; b.fly = false; g.b.push_back(b); }
            groups.push_back(g);
        }
    }
    // a flock crossing the sky now and then
    if (!nextFlock) nextFlock = now + 20000 + (DWORD)(Rf() * 30000);
    if (active && now >= nextFlock) {
        nextFlock = now + 40000 + (DWORD)(Rf() * 50000);
        if (nextFlock && lastMs) {
            BirdGroup g; g.flying = true; g.flyT = 0; g.chirps = false; float a = Rf() * 6.28f, h = 500 + Rf() * 700, sx = ex - cosf(a) * 3500, sy = ey - sinf(a) * 3500;
            int n = 3 + (int)(Rf() * 6);
            for (int i = 0; i < n; i++) { Bird b; b.x = sx + (Rf() - 0.5f) * 300; b.y = sy + (Rf() - 0.5f) * 300; b.z = ez + h + (Rf() - 0.5f) * 120; b.vx = cosf(a) * 520; b.vy = sinf(a) * 520; b.vz = (Rf() - 0.5f) * 30; b.ph = Rf() * 10; b.peckAt = 0; b.fly = true; g.b.push_back(b); }
            g.x = sx; g.y = sy; g.z = ez + h; groups.push_back(g);
        }
    }
    for (auto it = groups.begin(); it != groups.end();) {
        BirdGroup& g = *it; float dx = g.x - ex, dy = g.y - ey, dd = sqrtf(dx * dx + dy * dy);
        if (!g.flying && (dd < 650 || !active)) {                         // off they go - steeply, away from the party
            g.flying = true; g.flyT = 0; if (active) InterlockedIncrement(&takeoffs);
            for (auto& b : g.b) { float ax = b.x - ex, ay = b.y - ey, l = std::max(1.0f, sqrtf(ax * ax + ay * ay)), side = (Rf() - 0.5f) * 1.2f;
                b.vx = (ax / l - ay / l * side) * (380 + Rf() * 160); b.vy = (ay / l + ax / l * side) * (380 + Rf() * 160); b.vz = 240 + Rf() * 160; b.fly = true; b.ph = Rf() * 10; }
            emptyUntil.push_back({g.x, g.y}); emptyAt.push_back(now + 180000 + (DWORD)(Rf() * 120000));
        }
        if (g.flying) {
            g.flyT += dt;
            for (auto& b : g.b) { b.x += b.vx * dt; b.y += b.vy * dt; b.z += b.vz * dt; b.vz *= (1 - 0.5f * dt); b.ph += dt * 14; }
            float cx = 0, cy = 0; for (auto& b : g.b) { cx += b.x; cy += b.y; } if (!g.b.empty()) { g.x = cx / g.b.size(); g.y = cy / g.b.size(); }
        } else {
            for (auto& b : g.b) { b.peckAt -= dt; if (b.peckAt <= 0) b.peckAt = 0.4f + Rf() * 2.5f; b.ph += dt; }
            if (g.chirps && dd < nearBird) { nearBird = dd; nearBirdX = dd > 1 ? dx / dd : 0; nearBirdY = dd > 1 ? dy / dd : 0; }
        }
        if (dd > 7000 || (g.flying && g.flyT > 14)) it = groups.erase(it); else ++it;
    }
    for (size_t i = 0; i < emptyAt.size();) { if (now > emptyAt[i]) { emptyAt.erase(emptyAt.begin() + i); emptyUntil.erase(emptyUntil.begin() + i); } else i++; }
    // the whale: in the open sea, now and then, where the party looks
    if (whale.on) { whale.t += dt; if (whale.t > 4.2f) { whale.on = false; whale.next = now + 180000 + (DWORD)(Rf() * 120000); } }
    else if (active && now >= whale.next) {
        whale.next = now + 30000;
        if (Rf() < 0.5f) for (int tries = 0; tries < 12 && !whale.on; tries++) {
            float a = yaw + (Rf() - 0.5f) * 0.9f, r = 5500 + Rf() * 7000, x = ex + cosf(a) * r, y = ey + sinf(a) * r;
            bool open = true; for (int dy2 = -2; dy2 <= 2 && open; dy2++) for (int dx2 = -2; dx2 <= 2 && open; dx2++) if (KindAt(k, x + dx2 * 512, y + dy2 * 512) != 1) open = false;
            if (open) { whale.on = true; whale.t = 0; whale.x = x; whale.y = y; whale.z = seaLevel; whale.dirX = Rf() < 0.5f ? -1.0f : 1.0f; }
        }
    }
}
// an upright picture facing the eye, its anchor at (x, y, z); size: world units per reference unit
static void Quad(std::vector<wl::Vtx>& o, const Frame& f, float x, float y, float z, float size, bool mirror, float rx, float ry, float nx, float ny) {
    float L = f.ax * size, R = (f.w - f.ax) * size, T = f.ay * size, B = (f.h - f.ay) * size, u0 = 0, u1 = 1;
    if (mirror) { std::swap(L, R); u0 = 1; u1 = 0; }
    wl::Vtx a(x - rx * L, y - ry * L, z + T, u0, 0), c(x + rx * R, y + ry * R, z + T, u1, 0), e(x + rx * R, y + ry * R, z - B, u1, 1), g(x - rx * L, y - ry * L, z - B, u0, 1);
    for (wl::Vtx* t : {&a, &c, &e, &g}) { t->nx = nx; t->ny = ny; t->nz = 0.2f; }
    o.push_back(a); o.push_back(c); o.push_back(e); o.push_back(a); o.push_back(e); o.push_back(g);
}
// 8.99: MM6 DX9's own wildlife, real 3D models made here (no pictures from the Enhancer): ducks (drake, female,
//  duckling), sparrows (wings beating in flight, pecking on the ground), dragonflies (four wings a blur of beats), the
//  whale breaching and the water lilies (pads, some flowering). Coloured from one small palette texture: each colour a
//  column, its light by the face's slope (a soft top light) baked into the row - so they read as round in the regular
//  picture too; RTX Remix lights them itself. [Display] Wildlife3D = 0: the Enhancer's pictures if they are there.
namespace m3 {
enum { WHITE, GREEN_HEAD, GREY_BODY, BROWN_CHEST, ORANGE, BROWN_F, BROWN_DARK, YELLOW_DUCKLING, BLACK,
       SPARROW, SPARROW_LIGHT, BLUE_D, GREEN_D, RED_D, WING, WHALE_TOP, WHALE_BELLY, PAD, PAD_DARK, PINK, YELLOW, NCOL };
static const uint8_t pal[NCOL][3] = {{236, 234, 226}, {22, 92, 48}, {150, 148, 140}, {118, 72, 46}, {226, 140, 36}, {136, 104, 70},
    {84, 62, 44}, {200, 172, 80}, {24, 22, 22}, {120, 86, 58}, {196, 176, 146}, {44, 96, 200}, {48, 150, 70}, {186, 52, 40},
    {196, 210, 218}, {58, 66, 78}, {200, 204, 206}, {52, 118, 48}, {36, 86, 34}, {236, 170, 196}, {240, 210, 70}};
static const int SH = 8;                              // light rows
static Tex* Pal() {
    auto it = texCache.find("m3:pal"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = NCOL * 4; im.h = SH * 4; im.px.resize((size_t)im.w * im.h);
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        int c = x / 4, r = y / 4; float l = 0.62f + 0.38f * r / (SH - 1);
        im.px[(size_t)y * im.w + x] = 0xFF000000u | (uint32_t)(pal[c][0] * l) << 16 | (uint32_t)(pal[c][1] * l) << 8 | (uint32_t)(pal[c][2] * l);
    }
    return Upload("m3:pal", im);
}
struct V3 { float x, y, z; };
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V3 Nrm(V3 a) { float l = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); return l > 1e-6f ? a * (1 / l) : V3{0, 0, 1}; }
// a model's place: its origin, heading (x forward), pitch (nose up) and size
struct Pose { V3 o; float yaw = 0, pitch = 0, roll = 0, s = 1; };
static V3 Apply(const Pose& P, V3 v) {
    v = v * P.s;
    float cr = cosf(P.roll), sr = sinf(P.roll); v = {v.x, v.y * cr - v.z * sr, v.y * sr + v.z * cr};
    float cp = cosf(P.pitch), sp = sinf(P.pitch); v = {v.x * cp - v.z * sp, v.y, v.x * sp + v.z * cp};
    float cy = cosf(P.yaw), sy = sinf(P.yaw); return {P.o.x + v.x * cy - v.y * sy, P.o.y + v.x * sy + v.y * cy, P.o.z + v.z};
}
static std::vector<wl::Vtx>* g_out = nullptr;
static void Tri(int col, V3 a, V3 b, V3 c) {           // (world space)
    V3 n = Nrm(Cross(b - a, c - a));
    float lit = 0.5f + 0.5f * std::max(fabsf(n.z) * 0.7f + 0.3f * (n.z > 0 ? 1.0f : -0.4f), -0.2f);
    int row = std::max(0, std::min(SH - 1, (int)(lit * SH)));
    float u = (col * 4 + 2) / (float)(NCOL * 4), v = (row * 4 + 2) / (float)(SH * 4);
    for (V3 p : {a, b, c}) { wl::Vtx t(p.x, p.y, p.z, u, v); t.nx = n.x; t.ny = n.y; t.nz = n.z; g_out->push_back(t); }
}
static void TriL(const Pose& P, int col, V3 a, V3 b, V3 c) { Tri(col, Apply(P, a), Apply(P, b), Apply(P, c)); }
// an ellipsoid (centre c, radii r), coloured by a function of the point's own direction (for bellies, masks)
template <class F> static void BlobF(const Pose& P, V3 c, V3 r, int seg, int rings, F colAt) {
    auto at = [&](int i, int j) { float th = 3.14159265f * j / rings, ph = 6.2831853f * i / seg; V3 d = {cosf(th), sinf(th) * cosf(ph), sinf(th) * sinf(ph)}; return std::make_pair(c + V3{d.x * r.x, d.y * r.y, d.z * r.z}, d); };
    for (int j = 0; j < rings; j++) for (int i = 0; i < seg; i++) {
        auto a = at(i, j), b = at(i + 1, j), e = at(i + 1, j + 1), g = at(i, j + 1);
        V3 m = Nrm(a.second + e.second); int col = colAt(m);
        if (j > 0) TriL(P, col, a.first, e.first, b.first);
        if (j < rings - 1) TriL(P, col, a.first, g.first, e.first);
    }
}
static void Blob(const Pose& P, V3 c, V3 r, int seg, int rings, int col) { BlobF(P, c, r, seg, rings, [col](V3) { return col; }); }
// a tube along a spine (each point a ring of its own radius) - bodies of whales and dragonflies
static void Loft(const Pose& P, const std::vector<V3>& sp, const std::vector<float>& rad, int seg, int colTop, int colBelly, float squash = 1) {
    int n = (int)sp.size();
    std::vector<std::vector<V3>> ring(n);
    for (int k = 0; k < n; k++) {
        V3 t = Nrm(sp[std::min(n - 1, k + 1)] - sp[std::max(0, k - 1)]), up = {0, 0, 1};
        V3 side = Nrm(Cross(up, t)), u2 = Cross(t, side);
        for (int i = 0; i < seg; i++) { float a = 6.2831853f * i / seg; ring[k].push_back(sp[k] + side * (cosf(a) * rad[k]) + u2 * (sinf(a) * rad[k] * squash)); }
    }
    for (int k = 0; k + 1 < n; k++) for (int i = 0; i < seg; i++) {
        int j = (i + 1) % seg; float a = 6.2831853f * (i + 0.5f) / seg; int col = sinf(a) < -0.15f ? colBelly : colTop;
        TriL(P, col, ring[k][i], ring[k + 1][j], ring[k][j]); TriL(P, col, ring[k][i], ring[k + 1][i], ring[k + 1][j]);
    }
    for (int i = 0; i < seg; i++) { int j = (i + 1) % seg; TriL(P, colTop, sp[0], ring[0][i], ring[0][j]); TriL(P, colBelly, sp[n - 1], ring[n - 1][j], ring[n - 1][i]); }
}
static void Quad(const Pose& P, int col, V3 a, V3 b, V3 c, V3 d) { TriL(P, col, a, b, c); TriL(P, col, a, c, d); }

// ---- the models (units: MM6's world units; x forward, y left, z up; origin where it touches the water / ground)
static void Duck(const Pose& P, int kind, float bob) {
    float k = kind == 2 ? 0.55f : 1.0f; Pose Q = P; Q.s *= k; Q.o.z += bob;
    int body = kind == 0 ? GREY_BODY : kind == 1 ? BROWN_F : YELLOW_DUCKLING, head = kind == 0 ? GREEN_HEAD : kind == 1 ? BROWN_F : YELLOW_DUCKLING;
    BlobF(Q, {0, 0, 7}, {30, 15, 11}, 12, 7, [&](V3 d) { return kind == 0 ? (d.x > 0.55f ? BROWN_CHEST : d.x < -0.7f ? BLACK : body) : (kind == 1 && d.z > 0.4f ? BROWN_DARK : body); });
    Blob(Q, {-26, 0, 12}, {9, 6, 4}, 8, 4, kind == 0 ? BLACK : kind == 1 ? BROWN_DARK : body);            // tail up
    Blob(Q, {17, 0, 17}, {6, 6, 9}, 8, 5, kind == 0 ? WHITE : body);                                      // neck (the drake's ring)
    Blob(Q, {21, 0, 27}, {9, 7.5f, 8}, 10, 6, head);
    Blob(Q, {31, 0, 24.5f}, {7, 3.5f, 1.8f}, 8, 4, kind == 0 ? YELLOW : ORANGE);                          // bill
    for (float s = -1; s <= 1; s += 2) Blob(Q, {25, 4.2f * s, 29}, {1.4f, 1.0f, 1.4f}, 6, 3, BLACK);        // eyes
    for (float s = -1; s <= 1; s += 2) Blob(Q, {-4, 11.5f * s, 11}, {18, 3, 6}, 8, 4, kind == 1 ? BROWN_DARK : kind == 0 ? GREY_BODY : body);   // folded wings
}
static void Sparrow(const Pose& P, bool fly, float flap, bool peck) {
    Pose Q = P; if (peck) Q.pitch -= 0.6f;
    BlobF(Q, {0, 0, 6}, {7, 3.8f, 4}, 8, 5, [](V3 d) { return d.z < -0.2f ? SPARROW_LIGHT : SPARROW; });
    BlobF(Q, {6.5f, 0, 9}, {3.6f, 3.2f, 3.3f}, 8, 5, [](V3 d) { return d.z > 0.3f ? BROWN_DARK : d.y * d.y > 0.5f ? SPARROW_LIGHT : SPARROW; });
    TriL(Q, BROWN_DARK, {9.5f, 0.8f, 9}, {12.5f, 0, 8.6f}, {9.5f, -0.8f, 9}); TriL(Q, BROWN_DARK, {9.5f, 0, 8.2f}, {12.5f, 0, 8.6f}, {9.5f, 0.8f, 9}); TriL(Q, BROWN_DARK, {9.5f, -0.8f, 9}, {12.5f, 0, 8.6f}, {9.5f, 0, 8.2f});
    Quad(Q, BROWN_DARK, {-5, -1.6f, 7}, {-5, 1.6f, 7}, {-12, 2.4f, 8.5f}, {-12, -2.4f, 8.5f});        // tail
    if (!fly) { for (float s = -1; s <= 1; s += 2) Blob(Q, {-1, 3.4f * s, 7}, {6, 1.2f, 2.6f}, 6, 3, BROWN_DARK); return; }
    float a = sinf(flap) * 1.0f;                                                                        // wings: up and down
    for (float s = -1; s <= 1; s += 2) {
        float c = cosf(a), z = sinf(a);
        V3 r0 = {3, 3 * s, 8}, r1 = {-3, 3 * s, 8}, t0 = {1, (3 + 13 * c) * s, 8 + 13 * z}, t1 = {-5, (3 + 10 * c) * s, 8 + 10 * z};
        Quad(Q, SPARROW, r0, t0, t1, r1);
    }
}
static void Dragonfly(const Pose& P, int col, float flap) {
    int c = col == 0 ? BLUE_D : col == 1 ? GREEN_D : col == 2 ? RED_D : BLUE_D;
    std::vector<V3> sp; std::vector<float> rr;
    for (int k = 0; k <= 6; k++) { float t = k / 6.0f; sp.push_back({-2 - 22 * t, 0, -1.5f * t * t}); rr.push_back(1.1f - 0.5f * t); }
    Loft(P, sp, rr, 6, c, c);
    Blob(P, {1, 0, 0}, {3.5f, 2.2f, 2.2f}, 8, 4, c);
    for (float s = -1; s <= 1; s += 2) Blob(P, {4.5f, 1.4f * s, 0.6f}, {1.6f, 1.5f, 1.5f}, 6, 3, c == RED_D ? RED_D : GREEN_D);
    for (int w = 0; w < 2; w++) for (float s = -1; s <= 1; s += 2) {
        float a = sinf(flap + w * 1.7f) * 0.7f, ca = cosf(a), sa = sinf(a), x0 = w ? -1.5f : 2.0f, len = w ? 15.0f : 16.0f;
        Quad(P, WING, {x0 + 1.4f, 1 * s, 1.2f}, {x0 + 1.4f, (1 + len * ca) * s, 1.2f + len * sa}, {x0 - 1.8f, (1 + len * ca) * s, 1.2f + len * sa}, {x0 - 1.8f, 1 * s, 1.2f});
    }
}
static void WhaleM(const Pose& P) {
    std::vector<V3> sp; std::vector<float> rr;
    for (int k = 0; k <= 14; k++) { float t = k / 14.0f; sp.push_back({300 - 640 * t, 0, 0}); float r = t < 0.15f ? 40 + 600 * t : 130 * (1 - powf(std::max(0.0f, (t - 0.15f) / 0.85f), 1.6f)) + 14; rr.push_back(r); }
    Loft(P, sp, rr, 14, WHALE_TOP, WHALE_BELLY, 0.85f);
    for (float s = -1; s <= 1; s += 2) {                                                                  // flippers and flukes
        Quad(P, WHALE_TOP, {170, 90 * s, -40}, {190, 120 * s, -50}, {80, 330 * s, -120}, {40, 300 * s, -110});
        Quad(P, WHALE_TOP, {-320, 10 * s, 0}, {-320, 40 * s, 0}, {-460, 230 * s, 30}, {-400, 200 * s, 10});
        TriL(P, WHALE_TOP, {-330, 0, 0}, {-330, 30 * s, 0}, {-420, 170 * s, 22});
    }
    for (float s = -1; s <= 1; s += 2) Blob(P, {255, 70 * s, 20}, {8, 4, 8}, 6, 3, BLACK);
}
static void LilyPad(const Pose& P, bool flower) {
    const int n = 20; V3 c = {0, 0, 0.6f};
    for (int i = 0; i < n; i++) {
        if (i == 0) continue;                                                                           // the notch
        float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
        V3 p0 = {cosf(a0) * 60, sinf(a0) * 60, 0.6f}, p1 = {cosf(a1) * 60, sinf(a1) * 60, 0.6f};
        TriL(P, (i & 3) == 0 ? PAD_DARK : PAD, c, p0, p1);
    }
    if (!flower) return;
    for (int i = 0; i < 8; i++) {
        float a = 6.2831853f * i / 8 + 0.2f, ca = cosf(a), sa = sinf(a);
        V3 b = {10 + ca * 3, 6 + sa * 3, 2}, t = {10 + ca * 18, 6 + sa * 18, 12}, l = {10 + cosf(a + 0.35f) * 10, 6 + sinf(a + 0.35f) * 10, 6}, r = {10 + cosf(a - 0.35f) * 10, 6 + sinf(a - 0.35f) * 10, 6};
        TriL(P, PINK, b, l, t); TriL(P, PINK, b, t, r);
    }
    Blob(P, {10, 6, 5}, {4, 4, 3}, 6, 3, YELLOW);
}
}  // namespace m3
static void Draw(IDirect3DDevice9* d, float ex, float ey, float ez, float yaw) {
    const uint8_t* k = ShoreKinds(); if (!k) return;
    uint32_t sig = Rd<uint32_t>(mm::OUTDOOR + 184) ^ (uint32_t)reeds.size() * 2654435761u ^ (k[100] << 3) ^ (k[8000] << 7);
    if (sig != mapSig) { mapSig = sig; PlanMap(k); }
    Tick(k, ex, ey, ez, yaw);
    bool on = On(), m3d = DxIni("Wildlife3D", 1) != 0;
    std::map<Tex*, std::vector<wl::Vtx>> out;
    if (m3d) {                                                                 // (8.99: MM6 DX9's own 3D animals)
        Tex* pt = m3::Pal(); if (!pt) return; auto& o3 = out[pt]; m3::g_out = &o3;
        float ts = (float)((double)(GetTickCount() % 3600000) / 1000.0);
        for (const Lily& l : lilies) {
            if (fabsf(l.x - ex) > 9000 || fabsf(l.y - ey) > 9000) continue;
            m3::Pose P; P.o = {l.x, l.y, l.z}; P.yaw = l.rot; P.s = l.size * 1.1f;
            m3::LilyPad(P, (((int)(l.x * 0.37f + l.y * 0.11f)) & 7) == 0);
        }
        if (on) {
            for (const auto& g : ducks) {
                if (fabsf(g.cx - ex) > 8000 || fabsf(g.cy - ey) > 8000) continue;
                for (const auto& dk : g.d) {
                    float rr = g.r + dk.r, x = g.cx + cosf(dk.a) * rr, y = g.cy + sinf(dk.a) * rr;
                    m3::Pose P; P.o = {x, y, g.z - 2}; P.yaw = dk.a + 1.5707963f * (g.dir < 0 ? -1.0f : 1.0f);
                    m3::Duck(P, dk.kind, sinf(ts * 1.7f + dk.a * 3) * 1.2f);
                }
            }
            for (const auto& f2 : dflies) {
                if (fabsf(f2.x - ex) > 3500 || fabsf(f2.y - ey) > 3500) continue;
                m3::Pose P; P.o = {f2.x, f2.y, f2.z}; P.yaw = atan2f(f2.vy, f2.vx); P.s = 0.8f;
                m3::Dragonfly(P, f2.col, ts * 90 + f2.hx);
            }
            for (const auto& g : groups) for (const auto& b : g.b) {
                m3::Pose P; P.o = {b.x, b.y, b.z}; P.s = 1.3f;
                P.yaw = b.fly ? atan2f(b.vy, b.vx) : (float)(((int)(b.x * 7 + b.y)) % 628) / 100.0f;
                if (b.fly) P.pitch = atan2f(b.vz, sqrtf(b.vx * b.vx + b.vy * b.vy) + 1e-3f) * 0.6f;
                m3::Sparrow(P, b.fly, b.ph * 0.785f * 1.0f + ts * 3, !b.fly && b.peckAt < 0.35f);
            }
            if (whale.on) {
                float t = whale.t / 4.2f;                                       // up out of the sea, over and down again
                m3::Pose P; P.o = {whale.x + whale.dirX * (t - 0.5f) * 900, whale.y, whale.z - 260 + sinf(t * 3.14159265f) * 520};
                P.yaw = whale.dirX < 0 ? 3.14159265f : 0; P.pitch = (0.5f - t) * 1.9f; P.roll = sinf(t * 3.14159265f) * 0.5f;
                m3::WhaleM(P);
            }
        }
        m3::g_out = nullptr;
    } else {
    LoadSheet(lilyS, "Lily", "LIL1");
    if (on) { LoadSheet(ducksS, "Ducks", "DCK1"); LoadSheet(dflyS, "Dragonfly", "DFL1"); LoadSheet(birdsS, "Birds", "BRD1"); LoadSheet(whaleS, "Whale", "WHL1"); }
    float rx = sinf(yaw), ry = -cosf(yaw), nx = -cosf(yaw), ny = -sinf(yaw);
    auto mirrorFor = [&](float vx, float vy) { return vx * rx + vy * ry < 0; };   // (the pictures look right: moving left on the screen, mirrored)
    // lilies: flat on the water
    if (!lilyS.f.empty() && lilyS.f[0].t) {
        const Frame& f = lilyS.f[0]; auto& o = out[f.t];
        for (const Lily& l : lilies) {
            if (fabsf(l.x - ex) > 9000 || fabsf(l.y - ey) > 9000) continue;
            float S = 170 * l.size, c = cosf(l.rot), s = sinf(l.rot);
            float px[4] = {-f.ax, f.w - f.ax, f.w - f.ax, -f.ax}, py[4] = {-f.ay, -f.ay, f.h - f.ay, f.h - f.ay}, uu[4] = {0, 1, 1, 0}, vv[4] = {0, 0, 1, 1};
            wl::Vtx q[4]; for (int i = 0; i < 4; i++) { float X = px[i] * S, Y = py[i] * S; q[i] = wl::Vtx(l.x + X * c - Y * s, l.y + X * s + Y * c, l.z, uu[i], vv[i]); q[i].nx = 0; q[i].ny = 0; q[i].nz = 1; }
            o.push_back(q[0]); o.push_back(q[1]); o.push_back(q[2]); o.push_back(q[0]); o.push_back(q[2]); o.push_back(q[3]);
        }
    }
    if (on) {
        if (ducksS.f.size() >= 24) for (const auto& g : ducks) {
            if (fabsf(g.cx - ex) > 8000 || fabsf(g.cy - ey) > 8000) continue;
            for (const auto& dk : g.d) {
                float rr = g.r + dk.r, x = g.cx + cosf(dk.a) * rr, y = g.cy + sinf(dk.a) * rr;
                float vx = -sinf(dk.a) * g.dir, vy = cosf(dk.a) * g.dir;
                const Frame& f = ducksS.f[dk.kind * 8 + ((int)dk.ph & 7)]; if (!f.t) continue;
                Quad(out[f.t], f, x, y, g.z + 1, 100, mirrorFor(vx, vy), rx, ry, nx, ny);
            }
        }
        if (dflyS.f.size() >= 32) { int fr = (int)(GetTickCount() / 28) & 7;
            for (const auto& f2 : dflies) {
                if (fabsf(f2.x - ex) > 3500 || fabsf(f2.y - ey) > 3500) continue;
                const Frame& f = dflyS.f[f2.col * 8 + ((fr + (int)(f2.hx)) & 7)]; if (!f.t) continue;
                Quad(out[f.t], f, f2.x, f2.y, f2.z, 15, mirrorFor(f2.vx, f2.vy), rx, ry, nx, ny);
            } }
        if (birdsS.f.size() >= 11) for (const auto& g : groups)
            for (const auto& b : g.b) {
                int fi; if (b.fly) fi = 3 + ((int)b.ph % 8); else fi = b.peckAt < 0.35f ? 1 : 0;
                const Frame& f = birdsS.f[fi]; if (!f.t) continue;
                bool m = b.fly ? mirrorFor(b.vx, b.vy) : (((int)(b.x * 7 + b.y)) & 1);
                Quad(out[f.t], f, b.x, b.y, b.z, 26, m, rx, ry, nx, ny);
            }
        if (whale.on && !whaleS.f.empty()) {
            int fi = std::min((int)whaleS.f.size() - 1, (int)(whale.t / 4.2f * whaleS.f.size()));
            const Frame& f = whaleS.f[fi]; if (f.t) Quad(out[f.t], f, whale.x, whale.y, whale.z, 1300, whale.dirX < 0, rx, ry, nx, ny);
        }
    }
    }
    if (out.empty()) return;
    DWORD at, ab, cm, lt, ar; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_CULLMODE, &cm); d->GetRenderState(D3DRS_LIGHTING, &lt); d->GetRenderState(D3DRS_ALPHAREF, &ar);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I);
    for (auto& kv : out) if (!kv.second.empty()) { d->SetTexture(0, kv.first->t); DrawTris(d, kv.second); }
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_CULLMODE, cm); d->SetRenderState(D3DRS_LIGHTING, lt); d->SetRenderState(D3DRS_ALPHAREF, ar);
    static DWORD said = 0; if (GetTickCount() - said > 20000) { said = GetTickCount(); Diag("Wildlife: %s - %d sparrow groups, whale %s", on ? "on" : "off ([Display] Wildlife=0)", (int)groups.size(), whale.on ? "breaching" : "away"); }
}
#undef birdsS
#undef ducksS
#undef dflyS
#undef whaleS
#undef lilyS
}  // namespace wild

// ================================================================ 8.56: the regular picture's effects (the Enhancer's
//  45_AmbientParticles and 44_LensFlare, rebuilt for the graphics card): dust and pollen drifting in the air by day,
//  brighter towards the sun; fireflies in small groups over the land at night, glowing up and fading in their own
//  rhythm; the sun's lens flare when it is in view and not hidden (an occlusion query). Drawn in the regular mode and
//  in RTX mode's regular picture (Select / Back) - RTX Remix makes its own light. [Display] AmbientParticles,
//  LensFlare = 0 turn them off.
namespace fx {
static Tex* RaysTex();
static Tex* Dot() {                                                       // a soft round glow, premultiplied
    auto it = texCache.find("fx:dot"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = im.h = 32; im.px.resize(32 * 32);
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float dx = (x + 0.5f - 16) / 16, dy = (y + 0.5f - 16) / 16, r = sqrtf(dx * dx + dy * dy);
        float v = r >= 1 ? 0 : powf(1 - r, 2.2f); int c = (int)(v * 255); im.px[y * 32 + x] = (uint32_t)c << 24 | c << 16 | c << 8 | c; }
    Tex* t = Upload("fx:dot", im); return t && t->ok ? t : nullptr;
}
static void SunDir(float& sx, float& sy, float& sz) {                    // (as the painted sky's sun)
    int64_t gt = Rd<int64_t>(0x908D08); float hour = (float)((gt / 256) % (24 * 60)) / 60.0f;
    float a = (hour - 6.0f) / 12.0f * 3.14159265f; sx = cosf(a); sy = -0.35f * sinf(a); sz = sinf(a);
    float l = sqrtf(sx * sx + sy * sy + sz * sz); sx /= l; sy /= l; sz /= l;
}
static uint32_t H(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
static float Hf(uint32_t x) { return (H(x) & 0xFFFFFF) / 16777216.0f; }
static void States(IDirect3DDevice9* d, DWORD* save) {
    d->GetRenderState(D3DRS_ALPHABLENDENABLE, &save[0]); d->GetRenderState(D3DRS_SRCBLEND, &save[1]); d->GetRenderState(D3DRS_DESTBLEND, &save[2]); d->GetRenderState(D3DRS_ZWRITEENABLE, &save[3]);
    d->GetRenderState(D3DRS_LIGHTING, &save[4]); d->GetRenderState(D3DRS_ALPHATESTENABLE, &save[5]); d->GetRenderState(D3DRS_CULLMODE, &save[6]); d->GetRenderState(D3DRS_FOGENABLE, &save[7]);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
}
static void Restore(IDirect3DDevice9* d, const DWORD* save) {
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, save[0]); d->SetRenderState(D3DRS_SRCBLEND, save[1]); d->SetRenderState(D3DRS_DESTBLEND, save[2]); d->SetRenderState(D3DRS_ZWRITEENABLE, save[3]);
    d->SetRenderState(D3DRS_LIGHTING, save[4]); d->SetRenderState(D3DRS_ALPHATESTENABLE, save[5]); d->SetRenderState(D3DRS_CULLMODE, save[6]); d->SetRenderState(D3DRS_FOGENABLE, save[7]);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
}
static void Ambient(IDirect3DDevice9* d, float ex, float ey, float ez, float yaw) {
    if (!DxIni("AmbientParticles", 1)) return;
    Tex* dot = Dot(); if (!dot) return;
    float sx, sy, sz; SunDir(sx, sy, sz);
    float rain = wx::cur.rain, cloud = wx::cur.cloud; if (rain > 0.1f) return;
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    float day = std::max(0.0f, std::min(1.0f, (sz - 0.02f) / 0.15f)) * (1 - 0.7f * cloud), night = std::max(0.0f, std::min(1.0f, (-sz - 0.03f) / 0.12f));
    float rx = sinf(yaw), ry = -cosf(yaw), fx = cosf(yaw), fy = sinf(yaw);
    std::vector<wl::Vtx> lv[8];
    auto quad = [&](int b, float x, float y, float z, float s) {
        wl::Vtx a(x - rx * s, y - ry * s, z + s, 0, 0), c(x + rx * s, y + ry * s, z + s, 1, 0), e(x + rx * s, y + ry * s, z - s, 1, 1), g(x - rx * s, y - ry * s, z - s, 0, 1);
        for (wl::Vtx* t : {&a, &c, &e, &g}) { t->nx = -fx; t->ny = -fy; t->nz = 0; }
        auto& o = lv[b]; o.push_back(a); o.push_back(c); o.push_back(e); o.push_back(a); o.push_back(e); o.push_back(g);
    };
    // dust and pollen: a box around the eye that wraps (they stay put in the world), drifting with the wind
    if (day > 0.02f) {
        const float B = 2600; float toSun = std::max(0.0f, fx * sx + fy * sy);
        for (int i = 0; i < 420; i++) {
            float px = Hf(i * 3 + 1) * B + tsec * (9 + 6 * Hf(i * 7)), py = Hf(i * 3 + 2) * B + tsec * (4 + 4 * Hf(i * 11));
            px = ex + fmodf(fmodf(px - ex, B) + B, B) - B / 2; py = ey + fmodf(fmodf(py - ey, B) + B, B) - B / 2;
            double g; if (!o3::GroundAt(px, py, g)) continue;
            float z = (float)g + 25 + Hf(i * 3 + 3) * 320 + sinf(tsec * 0.7f + i) * 12;
            float dx = px - ex, dy = py - ey, dist = sqrtf(dx * dx + dy * dy); if (dist < 60) continue;
            float k = day * (0.25f + 0.75f * toSun) * std::min(1.0f, (B / 2 - dist) / 400.0f); if (k <= 0.02f) continue;
            quad(std::min(7, (int)(k * 8)), px, py, z, 1.6f + Hf(i * 5) * 1.6f);
        }
    }
    // fireflies: small groups at fixed spots over the land, near the ground, each glowing up in its own rhythm
    const uint8_t* kd = ShoreKinds();
    if (night > 0.02f && kd) {
        int cx = (int)floorf(ex / 512) + 64, cy = 63 - (int)floorf(ey / 512);
        for (int ty = std::max(0, cy - 10); ty <= std::min(127, cy + 10); ty++) for (int tx = std::max(0, cx - 10); tx <= std::min(127, cx + 10); tx++) {
            uint32_t h = H(tx * 7919 + ty * 104729 + 3); if ((h & 255) > 16 || kd[ty * 128 + tx] != 0) continue;
            float gx = (tx - 64 + 0.5f) * 512, gy = (63 - ty + 0.5f) * 512; int n = 4 + (int)(h >> 8) % 6;
            for (int j = 0; j < n; j++) {
                uint32_t q = H(h + j * 31);
                float ph = Hf(q) * 6.28f, sp = 0.15f + Hf(q + 1) * 0.25f;
                float x = gx + (Hf(q + 2) - 0.5f) * 420 + sinf(tsec * sp + ph) * 60, y = gy + (Hf(q + 3) - 0.5f) * 420 + cosf(tsec * sp * 1.3f + ph) * 60;
                double g; if (!o3::GroundAt(x, y, g)) continue;
                float z = (float)g + 30 + Hf(q + 4) * 110 + sinf(tsec * 0.9f + ph) * 15;
                float pulse = sinf(tsec * (0.6f + Hf(q + 5) * 0.5f) + ph); pulse = pulse > 0.3f ? powf((pulse - 0.3f) / 0.7f, 1.5f) : 0;
                float k = night * pulse; if (k < 0.05f) continue;
                quad(std::min(7, (int)(k * 8)) | 0, x, y, z, 4.5f);
            }
        }
    }
    bool any = false; for (auto& v : lv) if (!v.empty()) any = true;
    if (!any) return;
    DWORD sv[8]; States(d, sv); d->SetTexture(0, dot->t);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I);
    // (the colour by the time: warm motes by day, yellow-green glow by night)
    for (int b = 0; b < 8; b++) if (!lv[b].empty()) {
        float k = (b + 0.5f) / 8;
        int r = night > day ? (int)(150 * k) : (int)(120 * k), g = night > day ? (int)(255 * k) : (int)(110 * k), bl = night > day ? (int)(60 * k) : (int)(90 * k);
        d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, r, g, bl)); DrawTris(d, lv[b]);
    }
    Restore(d, sv);
}
// the sun's lens flare - ghosts along the line from the sun through the middle of the picture
static void Flare(IDirect3DDevice9* d, const wl::Mat& V, const wl::Mat& P, float ex, float ey, float ez) {
    if (!DxIni("LensFlare", 1)) return;
    float sx, sy, sz; SunDir(sx, sy, sz); if (sz < 0.04f) return;
    float cloud = wx::cur.cloud; if (cloud > 0.75f || wx::cur.rain > 0.1f) return;
    D3DVIEWPORT9 vp; if (FAILED(d->GetViewport(&vp)) || vp.Width < 64) return;
    float px, py, dep; const float R = 30000;
    if (!wl::Project(V, P, (float)vp.Width, (float)vp.Height, ex + sx * R, ey + sy * R, ez + sz * R, px, py, dep)) return;
    if (px < -vp.Width * 0.2f || px > vp.Width * 1.2f || py < -vp.Height * 0.2f || py > vp.Height * 1.2f) return;
    Tex* dot = Dot(); if (!dot) return;
    // is the sun hidden? an occlusion query on a little patch of the sky where it is (the last finished one counts)
    static IDirect3DQuery9* q[2] = {}; static IDirect3DDevice9* qd[2] = {}; static float vis[2] = {1, 1}; static bool busy[2] = {};
    int ci = C == &ctxMain ? 0 : 1;
    if (qd[ci] != d) { if (q[ci] && qd[ci]) q[ci]->Release(); q[ci] = nullptr; qd[ci] = d; busy[ci] = false; d->CreateQuery(D3DQUERYTYPE_OCCLUSION, &q[ci]); }
    const float ps = std::max(3.0f, vp.Height / 220.0f);                   // (the patch: about 7 pixels across)
    struct SV { float x, y, z, rhw, u, v; };
    auto patch = [&](SV* o) { float X = vp.X + px, Y = vp.Y + py; o[0] = {X - ps, Y - ps, 0.9999f, 1, 0, 0}; o[1] = {X + ps, Y - ps, 0.9999f, 1, 1, 0}; o[2] = {X - ps, Y + ps, 0.9999f, 1, 0, 1}; o[3] = {X + ps, Y + ps, 0.9999f, 1, 1, 1}; };
    if (q[ci]) {
        DWORD n = 0;
        if (busy[ci] && q[ci]->GetData(&n, sizeof n, 0) == S_OK) { busy[ci] = false; float want = 4 * ps * ps; float v = std::min(1.0f, n / std::max(1.0f, want)); vis[ci] += (v - vis[ci]) * 0.5f; }
        if (!busy[ci]) {
            DWORD cw, zw, ze; d->GetRenderState(D3DRS_COLORWRITEENABLE, &cw); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ZENABLE, &ze);
            d->SetRenderState(D3DRS_COLORWRITEENABLE, 0); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
            SV o[4]; patch(o); d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1); d->SetTexture(0, NULL);
            q[ci]->Issue(D3DISSUE_BEGIN); d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, o, sizeof(SV)); q[ci]->Issue(D3DISSUE_END); busy[ci] = true;
            d->SetRenderState(D3DRS_COLORWRITEENABLE, cw); d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_ZENABLE, ze);
        }
    }
    float k = vis[ci] * (1 - cloud) * std::min(1.0f, (sz - 0.04f) / 0.1f);
    float cxs = vp.Width * 0.5f, cys = vp.Height * 0.5f, dx = cxs - px, dy = cys - py;
    float edge = 1 - std::min(1.0f, sqrtf(dx * dx + dy * dy) / (vp.Height * 0.9f)); k *= 0.4f + 0.6f * edge;
    if (k < 0.02f) return;
    DWORD sv[8]; States(d, sv);
    DWORD ze; d->GetRenderState(D3DRS_ZENABLE, &ze); d->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1); d->SetTexture(0, dot->t);
    struct G { float t, size; int r, g, b; };
    static const G gh[] = {{0.0f, 0.22f, 255, 240, 200}, {0.0f, 0.07f, 255, 255, 255}, {0.35f, 0.05f, 120, 160, 255}, {0.6f, 0.09f, 90, 255, 140}, {0.85f, 0.03f, 255, 200, 120},
                           {1.15f, 0.06f, 255, 120, 90}, {1.4f, 0.12f, 120, 120, 255}, {1.7f, 0.04f, 200, 255, 200}};
    for (const G& g : gh) {
        float X = vp.X + px + dx * g.t, Y = vp.Y + py + dy * g.t, s = g.size * vp.Height * (g.t == 0 ? 1.0f : 0.7f);
        float a = k * (g.t == 0 ? 0.55f : 0.22f);
        d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, (int)(g.r * a), (int)(g.g * a), (int)(g.b * a)));
        SV o[4] = {{X - s, Y - s, 0.0f, 1, 0, 0}, {X + s, Y - s, 0.0f, 1, 1, 0}, {X - s, Y + s, 0.0f, 1, 0, 1}, {X + s, Y + s, 0.0f, 1, 1, 1}};
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, o, sizeof(SV));
    }
    // (8.57) light shafts (43_GodRays): streaks from the sun, strongest while it is partly hidden - through trees, past a roof's edge
    if (DxIni("GodRays", 1)) if (Tex* rays = RaysTex()) {
        float part = vis[ci] < 0.97f && vis[ci] > 0.03f ? 1.0f : 0.45f;
        float a = (1 - cloud) * std::min(1.0f, (sz - 0.04f) / 0.1f) * part * (0.35f + 0.65f * edge) * 0.5f * std::max(0.25f, vis[ci] + 0.3f);
        if (a > 0.02f) {
            float rot = (float)((double)(GetTickCount() % 600000) / 1000.0) * 0.02f, s = vp.Height * 0.75f, c = cosf(rot) * s, sn = sinf(rot) * s, X = vp.X + px, Y = vp.Y + py;
            d->SetTexture(0, rays->t); d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, (int)(255 * a), (int)(236 * a), (int)(190 * a)));
            SV o[4] = {{X - c + sn, Y - sn - c, 0, 1, 0, 0}, {X + c + sn, Y + sn - c, 0, 1, 1, 0}, {X - c - sn, Y - sn + c, 0, 1, 0, 1}, {X + c - sn, Y + sn + c, 0, 1, 1, 1}};
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, o, sizeof(SV));
        }
    }
    d->SetRenderState(D3DRS_ZENABLE, ze); d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    Restore(d, sv);
}
// ---- 8.57: the rest of the Enhancer's regular-mode effects - cloud shadows (42), light shafts (43), ambient occlusion
//  (53), morning mist (67) and the light around fires (15c) - for the regular picture
static float Fbm2(float x, float y, int seed) {                           // tileable value noise, period 1
    auto h = [&](int ix, int iy, int o) { ix &= o - 1; iy &= o - 1; return Hf((uint32_t)(ix * 92821 + iy * 68917 + seed * 1013 + o * 7)); };
    float t = 0, a = 0.5f, n = 0;
    for (int o = 4; o <= 64; o *= 2) { float fx = x * o, fy = y * o; int ix = (int)floorf(fx), iy = (int)floorf(fy); float tx = fx - ix, ty = fy - iy; tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
        float v = (h(ix, iy, o) * (1 - tx) + h(ix + 1, iy, o) * tx) * (1 - ty) + (h(ix, iy + 1, o) * (1 - tx) + h(ix + 1, iy + 1, o) * tx) * ty; t += v * a; n += a; a *= 0.5f; }
    return t / n;
}
static Tex* GenTex(const char* key, int w, int h, const std::function<uint32_t(int, int)>& f) {
    auto it = texCache.find(key); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = w; im.h = h; im.px.resize((size_t)w * h); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) im.px[(size_t)y * w + x] = f(x, y);
    Tex* t = Upload(key, im); return t && t->ok ? t : nullptr;
}
static Tex* CloudShadowTex() {    // white where the sun shines, grey under a cloud (soft edges), tiling
    return GenTex("fx:cloudsh", 256, 256, [](int x, int y) { float v = Fbm2(x / 256.0f, y / 256.0f, 5); float s = std::max(0.0f, std::min(1.0f, (v - 0.47f) / 0.12f));
        int c = (int)(255 * (1 - 0.42f * s)); return 0xFF000000u | c << 16 | c << 8 | c; });
}
static Tex* MistTex() {           // loose soft wisps: white, the alpha is the mist
    return GenTex("fx:mist", 128, 128, [](int x, int y) { float dx = (x + 0.5f) / 64 - 1, dy = (y + 0.5f) / 64 - 1, r = sqrtf(dx * dx + dy * dy);
        float v = Fbm2(x / 128.0f, y / 128.0f, 9) * 1.6f - 0.35f; float a = std::max(0.0f, std::min(1.0f, v)) * std::max(0.0f, 1 - r * r);
        return (uint32_t)(a * 255) << 24 | 0xF2F4F8u; });
}
static Tex* AoTex() {             // dark at the bottom (v = 1), white at the top
    return GenTex("fx:ao", 8, 64, [](int, int y) { float v = (y + 0.5f) / 64; float d = powf(v, 2.2f); int c = (int)(255 * (1 - 0.55f * d)); return 0xFF000000u | c << 16 | c << 8 | c; });
}
static Tex* RaysTex() {           // light shafts from the middle: streaks fading outwards, premultiplied
    return GenTex("fx:rays", 128, 128, [](int x, int y) { float dx = (x + 0.5f) / 64 - 1, dy = (y + 0.5f) / 64 - 1, r = sqrtf(dx * dx + dy * dy), a = atan2f(dy, dx);
        float s = 0.5f + 0.5f * sinf(a * 7 + 1.3f) * sinf(a * 11 + 0.4f) + 0.25f * sinf(a * 23); s = std::max(0.0f, s);
        float v = std::max(0.0f, 1 - r) ; v = v * v * s * 0.9f + std::max(0.0f, 1 - r * 2.5f) * 0.3f; int c = (int)(std::min(1.0f, v) * 255); return (uint32_t)c << 24 | c << 16 | c << 8 | c; });
}
static bool RegularStates(IDirect3DDevice9* d, DWORD* sv) { States(d, sv); d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I); return true; }

// cloud shadows: the outdoor map's ground and buildings drawn again, multiplied by a drifting cloud picture laid
//  over the world from above (its coordinates made from each point's place: camera space back to the world)
static void CloudShadows(IDirect3DDevice9* d, const wl::Mat& V, float ex, float ey, float ez, const std::function<void(bool (*)(int))>& drawRanges) {
    if (!DxIni("CloudShadows", 1)) return;
    float sx, sy, sz; SunDir(sx, sy, sz); if (sz < 0.05f) return;
    float c = wx::cur.cloud; float k = std::min(1.0f, c * 2.5f) * (1 - std::max(0.0f, (c - 0.75f) * 4)) * (1 - std::min(1.0f, wx::cur.rain * 4)) * std::min(1.0f, (sz - 0.05f) / 0.15f);
    if (k < 0.03f) return;
    Tex* t = CloudShadowTex(); if (!t) return;
    // camera -> world: the view's rotation turned back, the eye added
    D3DMATRIX inv = {}; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) (&inv._11)[i * 4 + j] = V.m[j][i];
    inv._41 = ex; inv._42 = ey; inv._43 = ez; inv._44 = 1;
    const float S = 9000;                                                    // (one cloud picture: 9000 units across)
    float tsec = (float)((double)(GetTickCount() % 7200000) / 1000.0);
    // (the shadow lies a little off where the sun stands: shifted by the sun's slant, clouds ~2500 up)
    float shx = -sx / std::max(0.2f, sz) * 2500, shy = -sy / std::max(0.2f, sz) * 2500;
    D3DMATRIX sc = {}; sc._11 = 1 / S; sc._22 = 1 / S; sc._41 = (tsec * 70 + shx) / S; sc._42 = (tsec * 35 + shy) / S; sc._44 = 1;
    D3DMATRIX m = {}; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int q = 0; q < 4; q++) s2 += (&inv._11)[i * 4 + q] * (&sc._11)[q * 4 + j]; (&m._11)[i * 4 + j] = s2; }
    DWORD ab, sb, db, zw, fog, at, lt; d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw);
    d->GetRenderState(D3DRS_FOGENABLE, &fog); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_LIGHTING, &lt);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_FOGENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetTexture(0, t->t); d->SetTransform(D3DTS_TEXTURE0, &m);
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEPOSITION); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB((int)(k * 255), 255, 255, 255));
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_BLENDFACTORALPHA); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    drawRanges(nullptr);
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_SRCBLEND, sb); d->SetRenderState(D3DRS_DESTBLEND, db); d->SetRenderState(D3DRS_ZWRITEENABLE, zw);
    d->SetRenderState(D3DRS_FOGENABLE, fog); d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_LIGHTING, lt);
}

// ambient occlusion: darker wall feet (a soft dark band up each wall from the ground), the ground darker along the
//  walls and under the trees - multiplied in. The bands are made once per map from the buildings' walls.
static std::vector<wl::Vtx> aoWall, aoGround; static uint32_t aoSig = 0;
static void BuildAo() {
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t mp = Rd<uint32_t>(mm::OUTDOOR + 216);
    uint32_t sig = mp ^ (uint32_t)nm * 2654435761u ^ (uint32_t)o3::hiddenFacets.size(); if (sig == aoSig) return; aoSig = sig; aoWall.clear(); aoGround.clear();
    if (nm <= 0 || nm > 2000 || !Readable((void*)(uintptr_t)mp, (size_t)nm * 0xBC)) return;
    for (int mi = 0; mi < nm; mi++) {
        const uint8_t* b = (const uint8_t*)(uintptr_t)mp + (size_t)mi * 0xBC;
        int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C); uint32_t vp = Get<uint32_t>(b + 0x48), fp = Get<uint32_t>(b + 0x54);
        if (nv <= 0 || nf <= 0 || nv > 10000 || nf > 10000 || !Readable((void*)(uintptr_t)vp, (size_t)nv * 12) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x134)) continue;
        const int32_t* Vv = (const int32_t*)(uintptr_t)vp;
        for (int fi = 0; fi < nf; fi++) {
            const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)fi * 0x134;
            if (o3::hiddenFacets.count((uint64_t)mi << 16 | (uint32_t)fi) || (Get<uint32_t>(f + 0x1C) & 0x2001)) continue;   // (left out; invisible / portal)
            float nx = Get<int32_t>(f) / 65536.0f, ny = Get<int32_t>(f + 4) / 65536.0f, nz = Get<int32_t>(f + 8) / 65536.0f;
            if (fabsf(nz) > 0.25f) continue;
            int n = f[0x12E]; if (n < 3 || n > 20) continue;
            int zmin = INT32_MAX; for (int k = 0; k < n; k++) { int vi = Get<int16_t>(f + 0x20 + 2 * k); if (vi >= 0 && vi < nv) zmin = std::min(zmin, (int)Vv[vi * 3 + 2]); }
            for (int k = 0; k < n; k++) {
                int a = Get<int16_t>(f + 0x20 + 2 * k), c = Get<int16_t>(f + 0x20 + 2 * ((k + 1) % n)); if (a < 0 || c < 0 || a >= nv || c >= nv) continue;
                if (Vv[a * 3 + 2] > zmin + 2 || Vv[c * 3 + 2] > zmin + 2) continue;   // (the wall's bottom edge)
                float ax = (float)Vv[a * 3], ay = (float)Vv[a * 3 + 1], cx = (float)Vv[c * 3], cy = (float)Vv[c * 3 + 1], z = (float)zmin;
                double g; if (!o3::GroundAt((ax + cx) / 2, (ay + cy) / 2, g) || z - g > 40 || g - z > 120) continue;   // (only walls standing on the ground)
                float ox = nx * 1.5f, oy = ny * 1.5f, H = 110, G = 90;
                wl::Vtx w0(ax + ox, ay + oy, z + H, 0, 0), w1(cx + ox, cy + oy, z + H, 1, 0), w2(cx + ox, cy + oy, z - 30, 1, 1), w3(ax + ox, ay + oy, z - 30, 0, 1);
                for (wl::Vtx* t : {&w0, &w1, &w2, &w3}) { t->nx = nx; t->ny = ny; t->nz = 0; }
                aoWall.push_back(w0); aoWall.push_back(w1); aoWall.push_back(w2); aoWall.push_back(w0); aoWall.push_back(w2); aoWall.push_back(w3);
                double ga, gc, ga2, gc2; o3::GroundAt(ax, ay, ga); o3::GroundAt(cx, cy, gc); o3::GroundAt(ax + nx * G, ay + ny * G, ga2); o3::GroundAt(cx + nx * G, cy + ny * G, gc2);
                wl::Vtx g0(ax + ox, ay + oy, (float)ga + 2, 0, 1), g1(cx + ox, cy + oy, (float)gc + 2, 1, 1), g2(cx + nx * G, cy + ny * G, (float)gc2 + 2, 1, 0), g3(ax + nx * G, ay + ny * G, (float)ga2 + 2, 0, 0);
                for (wl::Vtx* t : {&g0, &g1, &g2, &g3}) { t->nx = 0; t->ny = 0; t->nz = 1; }
                aoGround.push_back(g0); aoGround.push_back(g1); aoGround.push_back(g2); aoGround.push_back(g0); aoGround.push_back(g2); aoGround.push_back(g3);
            }
        }
    }
    Diag("Regular picture: ambient occlusion - %u wall feet", (unsigned)(aoWall.size() / 6));
}
static void Occlusion(IDirect3DDevice9* d, float ex, float ey) {
    if (!DxIni("AmbientOcclusion", 1)) return;
    BuildAo(); Tex* t = AoTex(); Tex* dot = Dot(); if (!t) return;
    DWORD sv[8]; RegularStates(d, sv);
    d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    d->SetRenderState(D3DRS_DEPTHBIAS, 0); d->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    d->SetTexture(0, t->t);
    if (!aoWall.empty()) DrawTris(d, aoWall);
    if (!aoGround.empty()) DrawTris(d, aoGround);
    // under the trees: a soft dark round patch (the dot picture, inverted by the blend: dark where it is bright)
    if (dot) {
        std::vector<wl::Vtx> v;
        for (const Bill& b : bills) {
            if ((b.pid & 7) != 5 || !IsTree(b) || fabsf(b.x - ex) > 7000 || fabsf(b.y - ey) > 7000) continue;
            float r = std::max(60.0f, b.w * 0.35f), z = b.z + 3;
            wl::Vtx q[4] = {wl::Vtx(b.x - r, b.y - r, z, 0, 0), wl::Vtx(b.x + r, b.y - r, z, 1, 0), wl::Vtx(b.x + r, b.y + r, z, 1, 1), wl::Vtx(b.x - r, b.y + r, z, 0, 1)};
            for (auto& p : q) { p.nx = 0; p.ny = 0; p.nz = 1; }
            v.push_back(q[0]); v.push_back(q[1]); v.push_back(q[2]); v.push_back(q[0]); v.push_back(q[2]); v.push_back(q[3]);
        }
        if (!v.empty()) {
            d->SetTexture(0, dot->t);
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 95, 95, 95));    // (the patch up to 37 % darker)
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
            // result = dest * (1 - src): bright middle -> darker
            d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCCOLOR);
            DrawTris(d, v);
        }
    }
    Restore(d, sv);
}

// morning mist: loose banks of mist lying over lakes, ponds, bays and along the beaches at dawn (05:00 - 09:00),
//  thickest about 06:30; not in rain or a storm
struct MistBank { float x, y, z, size, rot; };
static std::vector<MistBank> banks; static uint32_t mistSig = 0;
static void Mist(IDirect3DDevice9* d, float ex, float ey, float ez) {
    if (!DxIni("MorningMist", 1)) return;
    int64_t gt = Rd<int64_t>(0x908D08); float hour = (float)((gt / 256) % (24 * 60)) / 60.0f;
    float k = hour < 5 || hour > 9 ? 0 : hour < 6.5f ? (hour - 5) / 1.5f : 1 - (hour - 6.5f) / 2.5f;
    k *= 1 - std::min(1.0f, wx::cur.rain * 3 + wx::cur.storm * 3); if (k < 0.02f) return;
    const uint8_t* kd = ShoreKinds(); if (!kd) return;
    uint32_t sig = Rd<uint32_t>(mm::OUTDOOR + 184) ^ (kd[333] << 4);
    if (sig != mistSig) {
        mistSig = sig; banks.clear();
        for (int ty = 0; ty < 128; ty++) for (int tx = 0; tx < 128; tx++) {
            int kk = kd[ty * 128 + tx]; if (kk == 0) continue;
            bool bank = false; for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int x = tx + dx, y = ty + dy; if (x >= 0 && y >= 0 && x < 128 && y < 128 && kd[y * 128 + x] == 0) bank = true; }
            uint32_t h = H(tx * 4421 + ty * 977 + 17); if (!bank || (h & 255) > (kk == 1 ? 50u : 110u)) continue;
            float x = (tx - 64 + 0.5f) * 512, y = (63 - ty + 0.5f) * 512;
            uint32_t hm = Rd<uint32_t>(mm::OUTDOOR + 180); float z = 0; if (Readable((void*)(uintptr_t)hm, 16384)) z = ((const uint8_t*)(uintptr_t)hm)[ty * 128 + tx] * 32.0f;
            banks.push_back({x, y, z, 900 + Hf(h) * 900, Hf(h + 1) * 6.28f});
        }
    }
    Tex* t = MistTex(); if (!t || banks.empty()) return;
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    std::vector<wl::Vtx> v[4];
    for (const MistBank& b : banks) {
        float dx = b.x - ex, dy = b.y - ey, dist = sqrtf(dx * dx + dy * dy); if (dist > 14000) continue;
        for (int L = 0; L < 3; L++) {
            float s = b.size * (1 - L * 0.15f), a = b.rot + L * 1.1f + tsec * 0.006f * (L + 1), c = cosf(a), sn = sinf(a), z = b.z + 18 + L * 32;
            float ox = sinf(tsec * 0.03f + L + b.rot) * 120, oy = cosf(tsec * 0.025f + L * 2 + b.rot) * 120;
            wl::Vtx q[4]; float px[4] = {-1, 1, 1, -1}, py[4] = {-1, -1, 1, 1};
            for (int i = 0; i < 4; i++) { q[i] = wl::Vtx(b.x + ox + (px[i] * c - py[i] * sn) * s, b.y + oy + (px[i] * sn + py[i] * c) * s, z, (px[i] + 1) / 2, (py[i] + 1) / 2); q[i].nx = 0; q[i].ny = 0; q[i].nz = 1; }
            int bucket = std::min(3, (int)((1 - std::min(1.0f, dist / 14000)) * 4));
            auto& o = v[bucket]; o.push_back(q[0]); o.push_back(q[1]); o.push_back(q[2]); o.push_back(q[0]); o.push_back(q[2]); o.push_back(q[3]);
        }
    }
    DWORD sv[8]; RegularStates(d, sv);
    d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetTexture(0, t->t);
    for (int bkt = 0; bkt < 4; bkt++) if (!v[bkt].empty()) { float a = k * 0.55f * (0.55f + 0.15f * bkt); d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB((int)(a * 255), 255, 255, 255)); DrawTris(d, v[bkt]); }
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    Restore(d, sv);
}

// the light around fires: campfires, cook fires, braziers, torches - a warm glow on the ground around them and a halo,
//  stronger the darker it is, and now and then a few sparks rising (the decorations' names, as 15c reads them)
static void FireLights(IDirect3DDevice9* d, float ex, float ey, float yaw) {
    if (!DxIni("FireLight", 1)) return;
    Tex* dot = Dot(); if (!dot) return;
    float sx, sy, sz; SunDir(sx, sy, sz);
    float dark = std::max(0.0f, std::min(1.0f, (0.25f - sz) / 0.35f)); dark = std::max(dark, std::min(1.0f, wx::cur.storm * 0.6f + wx::cur.rain * 0.3f) * 0.5f);
    if (dark < 0.03f) return;
    int ns = Rd<int32_t>(mm::SPRITES_N), nd = Rd<int32_t>(mm::DECLIST); uint32_t dl = Rd<uint32_t>(mm::DECLIST + 4);
    if (ns <= 0 || ns > 3000 || nd <= 0 || !Readable((void*)(uintptr_t)mm::SPRITES, (size_t)ns * 0x1C) || !Readable((void*)(uintptr_t)dl, (size_t)nd * 80)) return;
    static std::vector<float> rad; static std::vector<float> lift; static uint32_t decSig = 0;
    if (decSig != dl ^ (uint32_t)nd) {
        decSig = dl ^ (uint32_t)nd; rad.assign(nd, 0); lift.assign(nd, 0);
        static const char* yes[] = {"campfire", "bonfire", "firepit", "cookfire", "fire", "flame", "torch", "brazier", "hearth", "cauldron", "forge", "oven"};
        for (int i = 0; i < nd; i++) {
            char n[33] = {}; memcpy(n, (const uint8_t*)(uintptr_t)dl + (size_t)i * 80, 32); std::string s = wl::Lower(n);
            if (s.find("brazieroff") != std::string::npos || s.find("brzier00") != std::string::npos || s.find("torchnf") != std::string::npos) continue;
            for (const char* y : yes) if (s.find(y) != std::string::npos) {
                float r = 390, l = 30;
                if (s.find("campfire") != std::string::npos || s.find("cookfire") != std::string::npos) { r = 440; l = 28; }
                else if (s.find("brazier") != std::string::npos) { r = 360; l = 34; } else if (s.find("torch") != std::string::npos) { r = 285; l = 46; }
                rad[i] = r; lift[i] = l; break;
            }
        }
    }
    float rx = sinf(yaw), ry = -cosf(yaw), fxv = cosf(yaw), fyv = sinf(yaw), tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    std::vector<wl::Vtx> ground, halo, sparks;
    for (int i = 0; i < ns; i++) {
        const uint8_t* s = (const uint8_t*)(uintptr_t)mm::SPRITES + (size_t)i * 0x1C;
        int id = Get<int16_t>(s); if (id <= 0 || id >= nd || rad[id] <= 0 || (Get<uint16_t>(s + 2) & 0x20)) continue;
        float x = (float)Get<int32_t>(s + 4), y = (float)Get<int32_t>(s + 8), z = (float)Get<int32_t>(s + 12);
        if (fabsf(x - ex) > 9000 || fabsf(y - ey) > 9000) continue;
        float flick = 0.88f + 0.12f * sinf(tsec * 9.3f + i * 1.7f) * sinf(tsec * 5.1f + i);
        float R = rad[id] * 2 * flick; double g; float gz = o3::GroundAt(x, y, g) ? (float)g : z;
        wl::Vtx q[4] = {wl::Vtx(x - R, y - R, gz + 3, 0, 0), wl::Vtx(x + R, y - R, gz + 3, 1, 0), wl::Vtx(x + R, y + R, gz + 3, 1, 1), wl::Vtx(x - R, y + R, gz + 3, 0, 1)};
        for (auto& p : q) { p.nx = 0; p.ny = 0; p.nz = 1; }
        ground.push_back(q[0]); ground.push_back(q[1]); ground.push_back(q[2]); ground.push_back(q[0]); ground.push_back(q[2]); ground.push_back(q[3]);
        float hz = z + lift[id] + 30, hs = rad[id] * 0.35f * flick;
        wl::Vtx h[4] = {wl::Vtx(x - rx * hs, y - ry * hs, hz + hs, 0, 0), wl::Vtx(x + rx * hs, y + ry * hs, hz + hs, 1, 0), wl::Vtx(x + rx * hs, y + ry * hs, hz - hs, 1, 1), wl::Vtx(x - rx * hs, y - ry * hs, hz - hs, 0, 1)};
        for (auto& p : h) { p.nx = -fxv; p.ny = -fyv; p.nz = 0; }
        halo.push_back(h[0]); halo.push_back(h[1]); halo.push_back(h[2]); halo.push_back(h[0]); halo.push_back(h[2]); halo.push_back(h[3]);
        // sparks: a few rising now and then, drifting a little to the side, fading out
        if (fabsf(x - ex) < 3000 && fabsf(y - ey) < 3000) for (int k = 0; k < 3; k++) {
            float per = 2.2f + Hf(i * 7 + k) * 2.5f, t = fmodf(tsec + Hf(i * 13 + k) * per, per) / 1.4f; if (t > 1) continue;
            float px = x + sinf(t * 3 + k + i) * 18 + (Hf(i + k * 3) - 0.5f) * 30, py = y + cosf(t * 2.5f + k) * 18, pz = z + lift[id] + 20 + t * 160, ps = 2.2f * (1 - t);
            wl::Vtx sp[4] = {wl::Vtx(px - rx * ps, py - ry * ps, pz + ps, 0, 0), wl::Vtx(px + rx * ps, py + ry * ps, pz + ps, 1, 0), wl::Vtx(px + rx * ps, py + ry * ps, pz - ps, 1, 1), wl::Vtx(px - rx * ps, py - ry * ps, pz - ps, 0, 1)};
            for (auto& p : sp) { p.nx = -fxv; p.ny = -fyv; p.nz = 0; }
            sparks.push_back(sp[0]); sparks.push_back(sp[1]); sparks.push_back(sp[2]); sparks.push_back(sp[0]); sparks.push_back(sp[2]); sparks.push_back(sp[3]);
        }
    }
    if (ground.empty()) return;
    DWORD sv[8]; RegularStates(d, sv); d->SetTexture(0, dot->t);
    d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, (int)(120 * dark), (int)(66 * dark), (int)(26 * dark))); DrawTris(d, ground);
    d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, (int)(150 * dark), (int)(90 * dark), (int)(40 * dark))); DrawTris(d, halo);
    if (!sparks.empty()) { d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(255, 255, (int)(170 * std::max(0.4f, dark)), 70)); DrawTris(d, sparks); }
    Restore(d, sv);
}
// ---- 8.58: sun shadows (the Enhancer's experimental 46_ModelShadows): a shadow picture made from the sun each frame -
//  the buildings, the 3D objects, trees and other decorations by their real outline, monsters and people - looking
//  straight down the sunlight over 9000 units around you, then laid on the ground (only the ground: a house does not
//  darken its own sunny side). None at night; faint under clouds, in fog or rain. [Display] SunShadows.
static IDirect3DTexture9* shTex[2] = {}; static IDirect3DDevice9* shDev[2] = {}; static D3DMATRIX shM[2]; static float shK[2] = {}; static bool shOk[2] = {};
// 8.77: depth shadows - the shadow picture holds how far from the sun the nearest thing is (R32F, drawn with a depth
//  buffer), and the ground is darkened only where something lies between it and the sun, softened over 3 x 3 texels.
//  8.58 - 8.76 kept only an outline: a building's shadow went on through hills and out the other side (hard dark
//  shapes on hillsides), and the pictures' blocky outline lay over everything. Falls back to that outline if the card
//  cannot (no R32F render target or no pixel shaders); [Display] DepthShadows=0 turns it off.
static IDirect3DSurface9* shDS[2] = {}; static IDirect3DTexture9* shWhite[2] = {}; static IDirect3DPixelShader9 *shPsW[2] = {}, *shPsR[2] = {};
static bool shDepth[2] = {}; static float shTexel = 1.0f / 2048;
static int ShadowRefs(IDirect3DDevice9* d) { int n = 0; for (int i = 0; i < 2; i++) if (d && shDev[i] == d) n += (shTex[i] ? 1 : 0) + (shDS[i] ? 1 : 0) + (shWhite[i] ? 1 : 0) + (shPsW[i] ? 1 : 0) + (shPsR[i] ? 1 : 0); return n; }
static void ShadowRelease(IDirect3DDevice9* d) { for (int i = 0; i < 2; i++) if (shDev[i] == d) {
    if (!g_gwForget) { if (shTex[i]) shTex[i]->Release(); if (shDS[i]) shDS[i]->Release(); if (shWhite[i]) shWhite[i]->Release(); if (shPsW[i]) shPsW[i]->Release(); if (shPsR[i]) shPsR[i]->Release(); }
    shTex[i] = nullptr; shDS[i] = nullptr; shWhite[i] = nullptr; shPsW[i] = shPsR[i] = nullptr; shDev[i] = nullptr; shOk[i] = false; shDepth[i] = false; } }
static const char* SH_PS_WRITE =
    "sampler s0 : register(s0);\n"
    "float4 main(float2 uv : TEXCOORD0, float2 dz : TEXCOORD1) : COLOR {\n"
    "  clip(tex2D(s0, uv).a - 0.5);\n"
    "  return float4(dz.x, dz.x, dz.x, 1); }\n";
static const char* SH_PS_READ =
    "sampler s0 : register(s0);\n"
    "float4 k : register(c0);\n"                       // x strength, y texel, z bias
    "float4 main(float3 t : TEXCOORD0) : COLOR {\n"
    "  float sh = 0;\n"
    "  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {\n"
    "    float d = tex2D(s0, t.xy + float2(x, y) * k.y).r;\n"
    "    sh += (t.z - k.z > d) ? 1.0 : 0.0; }\n"
    "  float e = saturate(min(min(t.x, 1 - t.x), min(t.y, 1 - t.y)) * 12);\n"   // (fades out at the picture's edge)
    "  float v = 1 - k.x * (sh / 9) * e;\n"
    "  return float4(v, v, v, 1); }\n";
static bool ShadowDepthSetup(IDirect3DDevice9* d, int ci, int RS) {
    if (!DxIni("DepthShadows", 1)) return false;
    static int failed = 0; if (failed > 2) return false;
    auto fail = [&](const char* why) { failed++; Diag("Sun shadows: depth shadows not possible here (%s) - the outline shadows", why); return false; };
    std::vector<char> wb, rb;
    if (!shPsW[ci] && (!OwCompile(SH_PS_WRITE, "ps_2_0", wb) || FAILED(d->CreatePixelShader((const DWORD*)wb.data(), &shPsW[ci])))) { shPsW[ci] = nullptr; return fail("pixel shader"); }
    if (!shPsR[ci] && (!OwCompile(SH_PS_READ, "ps_2_0", rb) || FAILED(d->CreatePixelShader((const DWORD*)rb.data(), &shPsR[ci])))) { shPsR[ci] = nullptr; return fail("pixel shader"); }
    if (!shDS[ci] && FAILED(d->CreateDepthStencilSurface(RS, RS, D3DFMT_D24X8, D3DMULTISAMPLE_NONE, 0, TRUE, &shDS[ci], NULL))
                  && FAILED(d->CreateDepthStencilSurface(RS, RS, D3DFMT_D16, D3DMULTISAMPLE_NONE, 0, TRUE, &shDS[ci], NULL))) { shDS[ci] = nullptr; return fail("depth buffer"); }
    if (!shWhite[ci]) {
        if (FAILED(d->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &shWhite[ci], NULL))) { shWhite[ci] = nullptr; return fail("texture"); }
        D3DLOCKED_RECT lr; if (SUCCEEDED(shWhite[ci]->LockRect(0, &lr, NULL, 0))) { *(uint32_t*)lr.pBits = 0xFFFFFFFF; shWhite[ci]->UnlockRect(0); }
    }
    return true;
}
static std::vector<wl::Vtx> modelTris; static uint32_t modelSig = 0; static size_t o3Count = 0;
static void BuildModelTris() {
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t mp = Rd<uint32_t>(mm::OUTDOOR + 216);
    uint32_t sig = mp ^ (uint32_t)nm * 2654435761u ^ (uint32_t)o3::hiddenFacets.size() * 31;
    size_t o3n = 0; for (auto& g : g_o3geo) o3n += g.second.v.size();
    if (sig == modelSig && o3n == o3Count) return; modelSig = sig; o3Count = o3n; modelTris.clear();
    if (nm > 0 && nm < 2000 && Readable((void*)(uintptr_t)mp, (size_t)nm * 0xBC))
        for (int mi = 0; mi < nm; mi++) {
            const uint8_t* b = (const uint8_t*)(uintptr_t)mp + (size_t)mi * 0xBC;
            int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C); uint32_t vp = Get<uint32_t>(b + 0x48), fp = Get<uint32_t>(b + 0x54);
            if (nv <= 0 || nf <= 0 || nv > 10000 || nf > 10000 || !Readable((void*)(uintptr_t)vp, (size_t)nv * 12) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x134)) continue;
            const int32_t* Vv = (const int32_t*)(uintptr_t)vp;
            for (int fi = 0; fi < nf; fi++) {
                const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)fi * 0x134;
                if (o3::hiddenFacets.count((uint64_t)mi << 16 | (uint32_t)fi) || (Get<uint32_t>(f + 0x1C) & 0x2001)) continue;
                int n = f[0x12E]; if (n < 3 || n > 20) continue;
                int v0 = Get<int16_t>(f + 0x20); if (v0 < 0 || v0 >= nv) continue;
                for (int k = 1; k + 1 < n; k++) { int a = Get<int16_t>(f + 0x20 + 2 * k), c = Get<int16_t>(f + 0x20 + 2 * (k + 1)); if (a < 0 || c < 0 || a >= nv || c >= nv) continue;
                    for (int vi : {v0, a, c}) modelTris.push_back(wl::Vtx((float)Vv[vi * 3], (float)Vv[vi * 3 + 1], (float)Vv[vi * 3 + 2], 0, 0)); }
            }
        }
    for (auto& g : g_o3geo) for (auto& t : g.second.v) modelTris.push_back(wl::Vtx(t.x, t.y, t.z, 0, 0));
}
static void ShadowMask(IDirect3DDevice9* d, float ex, float ey, float ez) {
    int ci = C == &ctxMain ? 0 : 1; shOk[ci] = false;
    if (!DxIni("SunShadows", 1)) return;
    float sx, sy, sz; SunDir(sx, sy, sz); if (sz < 0.06f) return;
    float k = std::min(1.0f, (sz - 0.06f) / 0.15f) * (1 - 0.8f * std::min(1.0f, wx::cur.cloud * 1.1f)) * (1 - std::min(0.8f, wx::cur.rain * 2));
    if (k < 0.04f) return;
    const int RS = 2048; const float L = 9000;
    if (shDev[ci] != d || !shTex[ci]) { ShadowRelease(shDev[ci]); shDev[ci] = d;
        shDepth[ci] = ShadowDepthSetup(d, ci, RS) && SUCCEEDED(d->CreateTexture(RS, RS, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &shTex[ci], NULL));
        if (shDepth[ci]) { static int said = 0; if (!said++) Diag("Sun shadows: depth shadows (%dx%d, soft edges) - only where something stands between the ground and the sun", RS, RS); }
        if (!shDepth[ci] && FAILED(d->CreateTexture(RS, RS, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &shTex[ci], NULL))) { shTex[ci] = nullptr; static int said = 0; if (!said++) Diag("Sun shadows: no picture for them on this device"); return; } }
    BuildModelTris();
    // the sun's camera: straight down the sunlight onto a square around the eye
    double gz; float cz = o3::GroundAt(ex, ey, gz) ? (float)gz : ez;
    float yawS = atan2f(-sy, -sx), pitchS = asinf(std::max(-1.0f, std::min(1.0f, -sz)));
    wl::Mat Vs = wl::ViewMatrix(ex + sx * 30000, ey + sy * 30000, cz + sz * 30000, yawS, pitchS);
    wl::Mat Ps = {}; float zn = 1000, zf = 70000; Ps.m[0][0] = 2 / L; Ps.m[1][1] = 2 / L; Ps.m[2][2] = 1 / (zf - zn); Ps.m[3][2] = -zn / (zf - zn); Ps.m[3][3] = 1;
    IDirect3DSurface9 *rt0 = nullptr, *ds0 = nullptr, *sf = nullptr; D3DVIEWPORT9 vp0; d->GetViewport(&vp0);
    if (FAILED(shTex[ci]->GetSurfaceLevel(0, &sf))) return;
    d->GetRenderTarget(0, &rt0); d->GetDepthStencilSurface(&ds0);
    D3DMATRIX w0, v0, p0; d->GetTransform(D3DTS_WORLD, &w0); d->GetTransform(D3DTS_VIEW, &v0); d->GetTransform(D3DTS_PROJECTION, &p0);
    DWORD rs[8]; d->GetRenderState(D3DRS_ZENABLE, &rs[0]); d->GetRenderState(D3DRS_LIGHTING, &rs[1]); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &rs[2]); d->GetRenderState(D3DRS_FOGENABLE, &rs[3]);
    d->GetRenderState(D3DRS_CULLMODE, &rs[4]); d->GetRenderState(D3DRS_ALPHATESTENABLE, &rs[5]); d->GetRenderState(D3DRS_ZWRITEENABLE, &rs[6]); d->GetRenderState(D3DRS_TEXTUREFACTOR, &rs[7]);
    const bool dep = shDepth[ci];
    d->SetRenderTarget(0, sf); d->SetDepthStencilSurface(dep ? shDS[ci] : NULL);
    D3DVIEWPORT9 vp = {0, 0, (DWORD)RS, (DWORD)RS, 0, 1}; d->SetViewport(&vp);
    d->Clear(0, NULL, D3DCLEAR_TARGET | (dep ? D3DCLEAR_ZBUFFER : 0), 0xFFFFFFFF, 1, 0);
    DWORD zf0 = D3DCMP_LESSEQUAL; d->GetRenderState(D3DRS_ZFUNC, &zf0);
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I); SetMat(d, D3DTS_VIEW, Vs); SetMat(d, D3DTS_PROJECTION, Ps);
    d->SetRenderState(D3DRS_ZENABLE, dep ? D3DZB_TRUE : D3DZB_FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, dep ? TRUE : FALSE); d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    d->SetRenderState(D3DRS_FOGENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    if (dep) {   // (the sun-space depth 0 .. 1 as texture coordinate 1, written by the pixel shader)
        D3DMATRIX tz = {}; tz._31 = 1 / (zf - zn); tz._41 = -zn / (zf - zn); tz._44 = 1;
        d->SetTransform(D3DTS_TEXTURE1, &tz);
        d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEPOSITION | 1); d->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        d->SetPixelShader(shPsW[ci]);
    }
    d->SetRenderState(D3DRS_TEXTUREFACTOR, 0xFF000000);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); d->SetTexture(0, NULL); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    // (the buildings near enough: the square plus the longest shadow)
    static std::vector<wl::Vtx> nearT; nearT.clear(); const float R = L * 0.75f + 2500;
    for (size_t i = 0; i + 2 < modelTris.size(); i += 3) { const wl::Vtx& a = modelTris[i]; if (fabsf(a.x - ex) < R && fabsf(a.y - ey) < R) { nearT.push_back(a); nearT.push_back(modelTris[i + 1]); nearT.push_back(modelTris[i + 2]); } }
    if (dep) d->SetTexture(0, shWhite[ci]);
    if (!nearT.empty()) DrawTris(d, nearT);
    // trees, decorations, monsters and people: their pictures upright, turned to face the sun - their real outline
    float hx = -sy, hy = sx, hl = sqrtf(hx * hx + hy * hy); if (hl > 1e-4f) { hx /= hl; hy /= hl; } else { hx = 1; hy = 0; }
    d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    std::map<IDirect3DTexture9*, std::vector<wl::Vtx>> bq;
    for (const Bill& b : bills) {
        int kind = b.pid & 7; if (!b.t || !b.t->t || b.o3d || (kind != 5 && kind != 3) || b.lying) continue;
        if (fabsf(b.x - ex) > R || fabsf(b.y - ey) > R) continue;
        float w = b.w * 0.5f, u0 = b.mirror ? 1.0f : 0.0f, u1 = 1 - u0;
        auto& o = bq[b.t->t];
        wl::Vtx a(b.x - hx * w, b.y - hy * w, b.z + b.h, u0, 0), c(b.x + hx * w, b.y + hy * w, b.z + b.h, u1, 0), e(b.x + hx * w, b.y + hy * w, b.z, u1, 1), g(b.x - hx * w, b.y - hy * w, b.z, u0, 1);
        o.push_back(a); o.push_back(c); o.push_back(e); o.push_back(a); o.push_back(e); o.push_back(g);
    }
    for (auto& kv : bq) { d->SetTexture(0, kv.first); DrawTris(d, kv.second); }
    d->SetTexture(0, NULL);
    if (dep) { d->SetPixelShader(NULL); d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1); d->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE); d->SetRenderState(D3DRS_ZFUNC, zf0); }
    // restore
    d->SetRenderTarget(0, rt0); d->SetDepthStencilSurface(ds0); d->SetViewport(&vp0);
    if (rt0) rt0->Release(); if (ds0) ds0->Release(); sf->Release();
    d->SetTransform(D3DTS_WORLD, &w0); d->SetTransform(D3DTS_VIEW, &v0); d->SetTransform(D3DTS_PROJECTION, &p0);
    d->SetRenderState(D3DRS_ZENABLE, rs[0]); d->SetRenderState(D3DRS_LIGHTING, rs[1]); d->SetRenderState(D3DRS_ALPHABLENDENABLE, rs[2]); d->SetRenderState(D3DRS_FOGENABLE, rs[3]);
    d->SetRenderState(D3DRS_CULLMODE, rs[4]); d->SetRenderState(D3DRS_ALPHATESTENABLE, rs[5]); d->SetRenderState(D3DRS_ZWRITEENABLE, rs[6]); d->SetRenderState(D3DRS_TEXTUREFACTOR, rs[7]);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    // the world -> the shadow picture's coordinates (orthographic: no divide)
    D3DMATRIX T = {}; T._11 = 0.5f; T._22 = -0.5f; T._41 = 0.5f + 0.5f / RS; T._42 = 0.5f + 0.5f / RS; T._33 = 1; T._44 = 1;
    wl::Mat VP = {}; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int q = 0; q < 4; q++) s2 += Vs.m[i][q] * Ps.m[q][j]; VP.m[i][j] = s2; }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int q = 0; q < 4; q++) s2 += VP.m[i][q] * (&T._11)[q * 4 + j]; (&shM[ci]._11)[i * 4 + j] = s2; }
    shK[ci] = k * 0.62f; shOk[ci] = true;
}
// the shadows laid on the ground: the ground drawn again, multiplied by the shadow picture (camera space -> the world -> it)
static void ShadowGround(IDirect3DDevice9* d, const wl::Mat& V, float ex, float ey, float ez, const std::function<void()>& drawGround) {
    int ci = C == &ctxMain ? 0 : 1; if (!shOk[ci] || !shTex[ci]) return;
    D3DMATRIX inv = {}; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) (&inv._11)[i * 4 + j] = V.m[j][i];
    inv._41 = ex; inv._42 = ey; inv._43 = ez; inv._44 = 1;
    D3DMATRIX m = {}; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int q = 0; q < 4; q++) s2 += (&inv._11)[i * 4 + q] * (&shM[ci]._11)[q * 4 + j]; (&m._11)[i * 4 + j] = s2; }
    DWORD ab, sb, db, zw, fog, at, lt; d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw);
    d->GetRenderState(D3DRS_FOGENABLE, &fog); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_LIGHTING, &lt);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_FOGENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetTexture(0, shTex[ci]); d->SetTransform(D3DTS_TEXTURE0, &m);
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEPOSITION); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, shDepth[ci] ? D3DTTFF_COUNT3 : D3DTTFF_COUNT2);
    if (shDepth[ci]) {   // (8.77: compared with the depth picture, 3 x 3 texels)
        float kc[4] = {shK[ci], shTexel, 0.0004f, 0}; d->SetPixelShaderConstantF(0, kc, 1); d->SetPixelShader(shPsR[ci]);
    }
    d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB((int)(shK[ci] * 255), 255, 255, 255));
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_BLENDFACTORALPHA); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    { D3DTEXTUREFILTERTYPE ft = shDepth[ci] ? D3DTEXF_POINT : D3DTEXF_LINEAR; d->SetSamplerState(0, D3DSAMP_MINFILTER, ft); d->SetSamplerState(0, D3DSAMP_MAGFILTER, ft); d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE); }
    drawGround();
    if (shDepth[ci]) { d->SetPixelShader(NULL); d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR); }
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_SRCBLEND, sb); d->SetRenderState(D3DRS_DESTBLEND, db); d->SetRenderState(D3DRS_ZWRITEENABLE, zw);
    d->SetRenderState(D3DRS_FOGENABLE, fog); d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_LIGHTING, lt);
    static DWORD said = 0; if (GetTickCount() - said > 20000) { said = GetTickCount(); Diag("Sun shadows: %u building / object triangles and the decorations near you cast them (strength %.2f)", (unsigned)modelTris.size(), shK[ci]); }
}

// ---- 8.58: splashes on the water (the Enhancer's 13_WaterSplashes): rings where raindrops hit the water around you,
//  and a splash - a ring and a spray of drops - where something falls into it (an arrow, a spell, a dropped item)
struct Ring { float x, y, z, t, life, size; };
struct Drop { float x, y, z, vx, vy, vz, t; };
static std::vector<Ring> rings; static std::vector<Drop> drops; static std::map<int, float> objZ; static DWORD splLast = 0;
static Tex* RingTex() {
    return GenTex("fx:ring", 64, 64, [](int x, int y) { float dx = (x + 0.5f) / 32 - 1, dy = (y + 0.5f) / 32 - 1, r = sqrtf(dx * dx + dy * dy);
        float a = std::max(0.0f, 1 - fabsf(r - 0.82f) / 0.14f); a *= a; return (uint32_t)(a * 255) << 24 | 0xFFFFFFu; });
}
static void Splashes(IDirect3DDevice9* d, float ex, float ey, float yaw) {
    if (!DxIni("WaterSplashes", 1)) return;
    const uint8_t* kd = ShoreKinds(); if (!kd) return;
    DWORD now = GetTickCount(); float dt = splLast ? std::min(0.1f, (now - splLast) / 1000.0f) : 0; splLast = now;
    {                                                                     // (moved on by the time passed - twice in a frame is no faster)
        float rain = (wx::Snow() || wx::Sand()) ? 0.0f : wx::cur.rain;   // (8.84: no rain rings in snow or sand)
        if (rain > 0.05f && dt > 0) {
            float want = rain * 260 * dt * 10;
            for (int i = 0; i < (int)want + ((Hf(now) < want - (int)want) ? 1 : 0) && rings.size() < 400; i++) {
                float a = Hf(now * 7 + i) * 6.28f, r = sqrtf(Hf(now * 13 + i * 3)) * 2200, x = ex + cosf(a) * r, y = ey + sinf(a) * r;
                if (wild::KindAt(kd, x, y) <= 0) continue;
                rings.push_back({x, y, wild::WaterZ(x, y) + 2, 0, 0.6f + Hf(i + now) * 0.4f, 10 + Hf(i * 5 + now) * 14});
            }
        }
        // something falling into the water: an object's height crossing the water from above
        int no = Rd<int32_t>(mm::OBJECTS_N);
        if (no > 0 && no <= 1000 && Readable((void*)(uintptr_t)mm::OBJECTS, (size_t)no * 0x64)) {
            std::map<int, float> nz;
            for (int i = 0; i < no; i++) {
                const uint8_t* o = (const uint8_t*)(uintptr_t)mm::OBJECTS + (size_t)i * 0x64;
                if (Get<int16_t>(o) == 0 || (Get<uint16_t>(o + 0x1A) & 0x200)) continue;
                float x = (float)Get<int32_t>(o + 4), y = (float)Get<int32_t>(o + 8), z = (float)Get<int32_t>(o + 12);
                if (fabsf(x - ex) > 6000 || fabsf(y - ey) > 6000 || wild::KindAt(kd, x, y) <= 0) continue;
                float wz = wild::WaterZ(x, y); nz[i] = z;
                auto it = objZ.find(i);
                if (it != objZ.end() && it->second > wz + 15 && z <= wz + 15) {
                    rings.push_back({x, y, wz + 2, 0, 1.1f, 55}); rings.push_back({x, y, wz + 2, -0.15f, 1.3f, 85});
                    for (int k = 0; k < 14; k++) { float a = Hf(i * 31 + k + now) * 6.28f, sp = 60 + Hf(k * 7 + now) * 120; drops.push_back({x, y, wz + 4, cosf(a) * sp, sinf(a) * sp, 220 + Hf(k + i + now) * 220, 0}); }
                }
            }
            objZ.swap(nz);
        }
        for (auto& r : rings) r.t += dt;
        rings.erase(std::remove_if(rings.begin(), rings.end(), [](const Ring& r) { return r.t > r.life; }), rings.end());
        for (auto& p : drops) { p.t += dt; p.x += p.vx * dt; p.y += p.vy * dt; p.z += p.vz * dt; p.vz -= 900 * dt; }
        drops.erase(std::remove_if(drops.begin(), drops.end(), [](const Drop& p) { return p.t > 0.9f; }), drops.end());
    }
    if (rings.empty() && drops.empty()) return;
    Tex* rt = RingTex(); Tex* dot = Dot(); if (!rt || !dot) return;
    std::vector<wl::Vtx> rv[4], dv;
    for (const Ring& r : rings) {
        if (r.t < 0) continue;
        float f = r.t / r.life, s = r.size * (0.25f + 0.75f * f); int b = std::min(3, (int)((1 - f) * 4));
        wl::Vtx q[4] = {wl::Vtx(r.x - s, r.y - s, r.z, 0, 0), wl::Vtx(r.x + s, r.y - s, r.z, 1, 0), wl::Vtx(r.x + s, r.y + s, r.z, 1, 1), wl::Vtx(r.x - s, r.y + s, r.z, 0, 1)};
        for (auto& p : q) { p.nx = 0; p.ny = 0; p.nz = 1; }
        auto& o = rv[b]; o.push_back(q[0]); o.push_back(q[1]); o.push_back(q[2]); o.push_back(q[0]); o.push_back(q[2]); o.push_back(q[3]);
    }
    float rx = sinf(yaw), ry = -cosf(yaw);
    for (const Drop& p : drops) { float s = 3.2f; wl::Vtx q[4] = {wl::Vtx(p.x - rx * s, p.y - ry * s, p.z + s, 0, 0), wl::Vtx(p.x + rx * s, p.y + ry * s, p.z + s, 1, 0), wl::Vtx(p.x + rx * s, p.y + ry * s, p.z - s, 1, 1), wl::Vtx(p.x - rx * s, p.y - ry * s, p.z - s, 0, 1)};
        for (auto& v : q) { v.nx = -cosf(yaw); v.ny = -sinf(yaw); v.nz = 0; } dv.push_back(q[0]); dv.push_back(q[1]); dv.push_back(q[2]); dv.push_back(q[0]); dv.push_back(q[2]); dv.push_back(q[3]); }
    DWORD sv[8]; RegularStates(d, sv);
    d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
    d->SetTexture(0, rt->t);
    for (int b = 0; b < 4; b++) if (!rv[b].empty()) { d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB((int)(255 * (0.18f + 0.2f * b)), 255, 255, 255)); DrawTris(d, rv[b]); }
    if (!dv.empty()) { d->SetTexture(0, dot->t); d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(200, 255, 255, 255)); DrawTris(d, dv); }
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    Restore(d, sv);
}
}  // namespace fx

// (8.54, sound.cpp) the nearest duck group and resting sparrows (distance, the way to them), and take-offs since last asked
bool Gfx_Wildlife(float& duckD, float& duckX, float& duckY, float& birdD, float& birdX, float& birdY, int& takeoffs) {
    duckD = wild::nearDuck; duckX = wild::nearDuckX; duckY = wild::nearDuckY; birdD = wild::nearBird; birdX = wild::nearBirdX; birdY = wild::nearBirdY;
    takeoffs = (int)InterlockedExchange(&wild::takeoffs, 0);
    return GetTickCount() - wild::lastMs < 600 && Rd<int32_t>(mm::INDOOR_OR_OUTDOOR) == 2;
}
static void DrawGrass(IDirect3DDevice9* d, float ex, float ey, float yaw) {
    using namespace grass;
    if (g_cfg.dx9Output == 2 && C != &ctxMain && skyPassMode != 1) return;   // (4.90: RTX - the private picture is never seen; 6.03: but the sky check needs it)
    Load();
    // (6.03: the sky check - only the grass near enough to stand against the sky, without its cache)
    struct RangeGuard { int& r; int was; ~RangeGuard() { r = was; } } rg{range, range};
    if (skyPassMode == 1) range = std::min(range, 2200);
    const bool real = g_cfg.realGrass != 0;
    if (!range || (pics.empty() && !real)) return;
    uint32_t hm = Rd<uint32_t>(mm::OUTDOOR + 180), tm = Rd<uint32_t>(mm::OUTDOOR + 184);
    int16_t offs[4]; for (int i = 0; i < 4; i++) offs[i] = Rd<int16_t>(mm::OUTDOOR + 162 + 4 * i);
    int nTiles = Rd<int32_t>(mm::TILEBIN); uint32_t tiles = Rd<uint32_t>(mm::TILEBIN + 4);
    if (!Readable((void*)(uintptr_t)hm, 16384) || !Readable((void*)(uintptr_t)tm, 16384) || nTiles <= 0 || !Readable((void*)(uintptr_t)tiles, (size_t)nTiles * 0x1A)) return;
    const uint8_t* hgt = (const uint8_t*)(uintptr_t)hm; const uint8_t* tl = (const uint8_t*)(uintptr_t)tm;
    // model boxes (houses, bridges): no grass under them
    uint32_t sig = MapReadySig();
    if (sig != mapSig) {
        mapSig = sig; boxes.clear();
        int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t models = Rd<uint32_t>(mm::OUTDOOR + 216);
        if (nm > 0 && nm <= 1000 && Readable((void*)(uintptr_t)models, (size_t)nm * 0xBC))
            for (int k = 0; k < nm; k++) {
                const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
                int nv = Get<int32_t>(b + 0x44); uint32_t vp = Get<uint32_t>(b + 0x48);
                if (nv <= 0 || nv > 10000 || !Readable((void*)(uintptr_t)vp, (size_t)nv * 12)) continue;
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                for (int i = 0; i < nv; i++) { const uint8_t* v = (const uint8_t*)(uintptr_t)vp + i * 12; float x = (float)Get<int32_t>(v), y = (float)Get<int32_t>(v + 4); x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
                boxes.push_back(x0 - 48); boxes.push_back(y0 - 48); boxes.push_back(x1 + 48); boxes.push_back(y1 + 48);
            }
    }
    // decorations (trees, rocks, statues): a circle around each
    std::vector<float> decs;
    for (const Bill& b : bills) if ((b.pid & 7) == 5 && fabsf(b.x - ex) < range + 2200 && fabsf(b.y - ey) < range + 2200) { decs.push_back(b.x); decs.push_back(b.y); decs.push_back(std::max(60.0f, b.w * 0.35f)); }
    float k = 96.0f / scale;                                      // world units per pixel of the full-size picture (4.42: between 4.38's hip-high and 4.39's ankle-high)
    float rx = sinf(yaw), ry = -cosf(yaw);
    float tsec = GetTickCount() / 1000.0f;
    int tufts = std::max(1, (int)pics.size() / 17);
    // 4.90: RTX Remix (still grass): the meadow is made once and kept on the card while the eye stays within the
    // same 128 units - not rebuilt and sent anew every frame (half a million vertices); RTX Remix keeps its geometry
    // 6.99: Direct3D 9 output too (any one picture context - the one that made the cache keeps it): the meadow kept on
    //  the graphics card, the grass near the eye made anew each frame and swaying (2000 units there, wider than RTX
    //  mode's), the rest still - before, the whole meadow (half a million corners) was made anew every frame.
    static void* cacheCtx = nullptr;
    const bool dx9Cache = real && !drawLit && skyPassMode != 1 && (cacheCtx == nullptr || cacheCtx == (void*)C);
    const bool useCache = (real && drawLit && g_cfg.rtxStillGrass && C == &ctxMain) || dx9Cache;
    if (useCache) cacheCtx = (void*)C;
    static int ckX = INT_MIN, ckY = 0; static uint32_t ckSig = 0; static size_t ckDecs = 0, ckCount = 0; static int ckRange = 0;
    // 9.35: the kept meadow (up to a million triangles on "Very far") was made again whenever the EYE crossed a 128-unit
    //  line - and the eye sits a little behind the party, so only turning on the spot moved it over those lines: the
    //  whole meadow rebuilt and sent to the card again several times a second while looking around (the choppy turning).
    //  Now by where the party stands, every 512 units walked.
    float pxg = (float)Rd<int32_t>(mm::PARTY_X), pyg = (float)Rd<int32_t>(mm::PARTY_X + 4);
    if (fabsf(pxg - ex) > 800 || fabsf(pyg - ey) > 800) { pxg = ex; pyg = ey; }
    // 9.44: every 1536 units, not 512 (a run of a second or two): each rebuild of the kept meadow (up to a million
    //  triangles) was a hitch, and walking hit one every ~0.7 s. The meadow is made out to the range plus the step, so
    //  it still reaches the full range ahead until the next one.
    int ix = (int)floorf(pxg / 1536.0f), iy = (int)floorf(pyg / 1536.0f);
    // 6.85: RTX - the grass near the eye (within 1400) sways in the wind again: made anew each frame (a small part of the
    //  meadow), the rest stays still and kept on the card as before. [Display] RtxGrassSway = 0: all still.
    static int swayCfg = -1; if (swayCfg < 0) swayCfg = GetPrivateProfileIntA("Display", "RtxGrassSway", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    const bool swayNear = useCache && swayCfg == 1;
    const float swayR = drawLit ? 1000.0f : 2000.0f, swayR2 = swayR * swayR;   // (6.98: 1400 -> 1000: less grass made anew every frame; 6.99: 2000 in Direct3D 9)
    int swayMode = 0;                                             // 1: the still, kept part (beyond swayR), 2: the swaying part
    static float swayAX = 0, swayAY = 0;
    bool rtxStill = (drawLit || skyPassMode == 1) && g_cfg.rtxStillGrass;   // RTX Remix's picture (drawLit): still, crossed tufts (6.02: the sky check too - the same grass)
    std::vector<std::vector<wl::Vtx>> byPic(pics.size());
    int cx = (int)floorf(ex / 512.0f) + 64, cy = 64 - (int)ceilf(ey / 512.0f);
    float r2 = (float)range * range;
    // 7.11: the grass reaches far - past its range (the enhancer's Grass setting, up to 5000) a sparse ring of tufts
    //  out to [Display] GrassFarRange (16000 by default; 0 = none): the meadows no longer end in bare ground a little
    //  way off. Out there only every eighth clump, as tufts (no blades, flowers or leafy plants)
    static int farCfg = -1; if (farCfg < 0) farCfg = std::max(0, (int)GetPrivateProfileIntA("Display", "GrassFarRange", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()));
    float farR = (real && skyPassMode != 1 && swayMode != 2) ? std::max((float)range, (float)farCfg) : (float)range;
    if (useCache && real && skyPassMode != 1) farR += 1536.0f;   // (9.44: the kept meadow reaches a step further - it is made again only every 1536 units)
    float farR2 = farR * farR;
    size_t count = 0;
    // 7.47: the grass made on all the processor's cores - each tile of the ground on its own (its own lists, joined in
    //  order afterwards: the same grass as before, made several times faster). It was the drawing thread's largest cost
    //  (5 - 15 ms a frame while walking through meadows)
    auto genCell = [&](int x, int y, std::vector<wl::Vtx>* oB, std::vector<wl::Vtx>* oF, std::vector<wl::Vtx>* oT, size_t& cnt) {
        do {
            int idx = wl::TileIndex(tl[y * 128 + x], offs);
            if (idx < 0 || idx >= nTiles) continue;
            const uint8_t* t = (const uint8_t*)(uintptr_t)tiles + idx * 0x1A;
            if (Get<uint16_t>(t + 24) & (0x02 | 0x40 | 0x100 | 0x200)) continue;   // water, nothing drawn, water edges
            int dens = Density((const char*)t);
            if (!dens) continue;
            uint32_t hcell = Hash((uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663) ^ 0x9e3779b9u);
            int n = (dens * (real ? 300 : 44) + 127) / 255;                         // (7.35: a lawn - dense, short grass covering the ground)                         // (7.12: real grass - twice the clumps, each smaller: it covers the ground)                          // (4.42: denser - a meadow, not single tufts)
            float wx0 = (float)(x - 64) * 512, wy0 = (float)(64 - y) * 512;
            float a = hgt[y * 128 + x] * 32.0f, bq = hgt[y * 128 + x + 1] * 32.0f, c = hgt[(y + 1) * 128 + x + 1] * 32.0f, dq = hgt[(y + 1) * 128 + x] * 32.0f;
            float tcx = wx0 + 256 - ex, tcy = wy0 - 256 - ey; bool farTile = tcx * tcx + tcy * tcy > ((float)range + 400) * ((float)range + 400);
            if (farTile && tcx * tcx + tcy * tcy > (farR + 400) * (farR + 400)) continue;
            for (int i = 0; i < n; i += farTile ? 16 : 1) {
                uint32_t h = Hash(hcell + (uint32_t)i * 2654435761u);
                float fx = (h & 1023) / 1024.0f, fy = ((h >> 10) & 1023) / 1024.0f;
                float wx = wx0 + fx * 512, wy = wy0 - fy * 512;
                float dx = wx - ex, dy = wy - ey;
                if (dx * dx + dy * dy > (real ? farR2 : r2)) continue;
                if (swayMode) { float ax2 = wx - swayAX, ay2 = wy - swayAY, a2 = ax2 * ax2 + ay2 * ay2;   // (around where the kept part was made: no gap, no overlap)
                    if (swayMode == 1 ? a2 < swayR2 : a2 >= swayR2) continue; }
                bool blocked = false;
                for (size_t m = 0; m + 3 < boxes.size() && !blocked; m += 4) blocked = wx > boxes[m] && wx < boxes[m + 2] && wy > boxes[m + 1] && wy < boxes[m + 3];
                for (size_t m = 0; m + 2 < decs.size() && !blocked; m += 3) { float ddx = wx - decs[m], ddy = wy - decs[m + 1]; blocked = ddx * ddx + ddy * ddy < decs[m + 2] * decs[m + 2]; }
                if (blocked) continue;
                if (swayMode == 2 && !InView(wx, wy, a + 30, 90)) continue;          // (7.38: the swaying grass only where you look)
                float z = fx >= fy ? a + (bq - a) * fx + (c - bq) * fy : a + (c - dq) * fx + (dq - a) * fy;
                if (real) {
                    // 4.89 / 4.90: real grass - a knee-high meadow: clumps of thin, tapering, bending blades (geometry,
                    // not pictures), now and then a seed plume, lupine spikes, campions, dandelions and daisies
                    float d2 = dx * dx + dy * dy;
                    int nb = d2 < 700.0f * 700.0f ? 24 : d2 < r2 * 0.25f ? 15 : d2 < r2 * 0.6f ? 8 : d2 <= r2 ? 4 : 0;   // (7.37: bushier - many blades a clump, out to the whole grass range)   // (7.12: fewer blades a clump)     // (4.92: most of the grass is in the tufts below; 6.85: a fuller clump close by)
                    float sway = rtxStill ? 0.0f : sinf(tsec * 1.3f + wx * 0.004f + wy * 0.003f) * 0.6f + sinf(tsec * 2.9f + wx * 0.011f) * 0.25f;
                    float clumpH = 26.0f + ((h >> 26) & 15) * 1.2f;           // (7.35: ankle to shin high, as a real lawn / meadow turf)      // knee high (MM6's eye is about 160 above the ground)
                    int shade = (int)((h >> 6) % 5u); if (shade == 4 && ((h >> 3) & 3)) shade = (int)((h >> 9) & 3);   // (dry blades: fewer)
                    auto blade = [&](std::vector<wl::Vtx>& out, float bx, float by, float hgt, float hw, float face, float lean, float bend) {
                        float fx = cosf(face), fy = sinf(face);
                        float lx = cosf(lean) * bend + rx * sway * hgt * 0.25f, ly = sinf(lean) * bend + ry * sway * hgt * 0.25f;
                        static const float ts[4] = {0.0f, 0.4f, 0.75f, 1.0f}, ws[4] = {1.0f, 0.8f, 0.5f, 0.0f};
                        wl::Vtx L[4], R[4];
                        for (int q2 = 0; q2 < 4; q2++) {
                            float t = ts[q2], bx2 = bx + lx * t * t, by2 = by + ly * t * t, zz = z + hgt * t * (1.0f - 0.3f * t * t * (bend / hgt));
                            float w2 = hw * ws[q2];
                            L[q2] = wl::Vtx(bx2 - fx * w2, by2 - fy * w2, zz, 0, 1 - t); R[q2] = wl::Vtx(bx2 + fx * w2, by2 + fy * w2, zz, 1, 1 - t);
                            for (wl::Vtx* q3 : {&L[q2], &R[q2]}) { q3->nx = 0; q3->ny = 0; q3->nz = 1; }   // lit like the ground
                        }
                        for (int q2 = 0; q2 < 3; q2++) {
                            out.push_back(L[q2]); out.push_back(R[q2]); out.push_back(R[q2 + 1]);
                            if (q2 < 2) { out.push_back(L[q2]); out.push_back(R[q2 + 1]); out.push_back(L[q2 + 1]); }
                        }
                    };
                    for (int bl = 0; bl < nb; bl++) {
                        uint32_t g = Hash(h + 0x9e3779b9u * (uint32_t)(bl + 1));
                        float ra = (g & 255) / 256.0f * 6.2831853f, rr = sqrtf(((g >> 8) & 255) / 256.0f) * 42.0f;
                        float hgt = clumpH * (0.45f + ((g >> 16) & 63) / 100.0f);
                        float bend = hgt * (0.22f + ((g >> 28) & 15) / 32.0f);         // (7.37: bending out more - a bushy, soft clump, not straight spikes)
                        int sh = bl % 4 == 3 ? (int)((g >> 24) % 5u) : shade;
                        // (6.85: each blade swaying a little on its own as well, finer)
                        float own = (sway != 0.0f) ? sinf(tsec * (2.2f + ((g >> 4) & 7) * 0.25f) + (g & 63) * 0.1f) * 0.12f : 0.0f;
                        blade(oB[sh], wx + cosf(ra) * rr, wy + sinf(ra) * rr, hgt, std::max(0.9f, hgt * 0.028f), ((g >> 22) & 255) / 256.0f * 3.14159265f, ra + own, bend * (1.0f + own));
                    }
                    // 4.92: Skyrim-like tufts - each clump three crossed cards of a painted tuft (70 thin blades fanning out
                    // from the root, dark below, light and partly dry at the tips): thick, soft, swaying grass
                    if (d2 > r2) {                                                   // (7.37: painted tufts only past the grass range, the far ring)
                        int nt = 2;                                                       // (7.12: two crossed cards a clump)
                        float th = clumpH * 1.05f * (0.8f + ((h >> 3) & 7) / 17.0f), tw = th * 0.55f, a0 = ((h >> 11) & 255) / 256.0f * 3.14159265f;
                        auto& out = oT[(h >> 17) & 3];
                        float sx2 = rx * sway * th * 0.18f, sy2 = ry * sway * th * 0.18f;
                        for (int q = 0; q < nt; q++) {
                            float a = a0 + q * 3.14159265f / nt, ux = cosf(a), uy = sinf(a);
                            wl::Vtx A(wx - ux * tw + sx2, wy - uy * tw + sy2, z + th, 0, 0), B(wx + ux * tw + sx2, wy + uy * tw + sy2, z + th, 1, 0);
                            wl::Vtx Cc(wx + ux * tw, wy + uy * tw, z - 3, 1, 1), Dd(wx - ux * tw, wy - uy * tw, z - 3, 0, 1);
                            for (wl::Vtx* q3 : {&A, &B, &Cc, &Dd}) { q3->nx = 0; q3->ny = 0; q3->nz = 1; }
                            out.push_back(A); out.push_back(B); out.push_back(Cc); out.push_back(A); out.push_back(Cc); out.push_back(Dd);
                        }
                    }
                    // flowers and seed heads (near and middle distance)
                    uint32_t f = Hash(h ^ 0x51ed270bu);
                    int kind = -1; float fr = (f & 1023) / 1024.0f;
                    if (fr < 0.10f) kind = 4; else if (fr < 0.15f) kind = 0; else if (fr < 0.22f) kind = 1; else if (fr < 0.28f) kind = 2; else if (fr < 0.36f) kind = 3;
                    if (false && kind >= 0) {                                    // (7.36: no flowers - a lawn)                     // (7.12: half as often a clump - as many as before)
                        int nf = kind == 0 ? 1 + (int)((f >> 10) & 1) : kind == 4 ? 2 + (int)((f >> 10) & 1) : 2 + (int)((f >> 10) & 3);
                        for (int k2 = 0; k2 < nf; k2++) {
                            uint32_t g = Hash(f + 0x7f4a7c15u * (uint32_t)(k2 + 1));
                            float ra = (g & 255) / 256.0f * 6.2831853f, rr = 4 + ((g >> 8) & 255) / 256.0f * 16.0f;
                            float fx0 = wx + cosf(ra) * rr, fy0 = wy + sinf(ra) * rr;
                            float stemH = kind == 0 ? clumpH * 1.05f : kind == 4 ? clumpH * 1.25f : kind == 1 ? clumpH * 0.95f : clumpH * (0.35f + ((g >> 16) & 15) / 60.0f);
                            float lean = ra, tilt = stemH * 0.06f;
                            float tx = fx0 + cosf(lean) * tilt, ty = fy0 + sinf(lean) * tilt, tz = z + stemH;
                            if (kind != 0 && kind != 4) blade(oB[1], fx0, fy0, stemH, 0.8f, ((g >> 20) & 255) / 256.0f * 3.14159265f, lean, tilt);   // the stem
                            float hs = kind == 0 ? clumpH * 0.65f : kind == 4 ? clumpH * 0.55f : kind == 1 ? 7.0f : kind == 2 ? 6.0f : 6.5f;   // head size
                            auto& out = oF[kind];
                            float base = kind == 0 || kind == 4 ? z + stemH - hs * 1.6f : tz - hs * 0.5f;
                            float top = kind == 0 || kind == 4 ? z + stemH + hs * 0.4f : tz + hs * 0.5f;
                            float hw = kind == 0 || kind == 4 ? hs * 0.25f : hs * 0.5f;
                            for (int q = 0; q < 2; q++) {                                      // two crossed cards
                                float a = ((g >> 12) & 255) / 256.0f * 3.14159265f + q * 1.5707963f, ux = cosf(a), uy = sinf(a);
                                wl::Vtx A(tx - ux * hw, ty - uy * hw, top, 0, 0), B(tx + ux * hw, ty + uy * hw, top, 1, 0);
                                wl::Vtx Cc(tx + ux * hw, ty + uy * hw, base, 1, 1), Dd(tx - ux * hw, ty - uy * hw, base, 0, 1);
                                for (wl::Vtx* q3 : {&A, &B, &Cc, &Dd}) { q3->nx = 0; q3->ny = 0; q3->nz = 1; }
                                out.push_back(A); out.push_back(B); out.push_back(Cc); out.push_back(A); out.push_back(Cc); out.push_back(Dd);
                            }
                            if (kind >= 1 && kind <= 3) {                                    // a face looking up too
                                float zz = tz;
                                wl::Vtx A(tx - hw, ty - hw, zz, 0, 0), B(tx + hw, ty - hw, zz, 1, 0), Cc(tx + hw, ty + hw, zz, 1, 1), Dd(tx - hw, ty + hw, zz, 0, 1);
                                for (wl::Vtx* q3 : {&A, &B, &Cc, &Dd}) { q3->nx = 0; q3->ny = 0; q3->nz = 1; }
                                out.push_back(A); out.push_back(B); out.push_back(Cc); out.push_back(A); out.push_back(Cc); out.push_back(Dd);
                            }
                        }
                    }
                    // 4.91: leafy plants among the grass (broad leaves fanning out from the root): a lusher, bushier floor
                    uint32_t lf = Hash(h ^ 0x2545f491u);
                    if (false) {                                                 // (7.36: no leafy plants)
                        int nl = 5 + (int)((lf >> 10) % 4u);
                        float lx0 = wx + (((lf >> 14) & 63) - 32) * 0.4f, ly0 = wy + (((lf >> 20) & 63) - 32) * 0.4f;
                        float ls = 12.0f + ((lf >> 26) & 15) * 1.2f;                    // leaf length
                        for (int k2 = 0; k2 < nl; k2++) {
                            float a = k2 * 6.2831853f / nl + ((lf >> 4) & 15) * 0.1f, up = 0.35f + 0.5f * ((Hash(lf + k2) & 255) / 256.0f);
                            float ux = cosf(a), uy = sinf(a), px = -uy, py = ux, len = ls * (0.75f + 0.5f * ((Hash(lf * 3 + k2) & 255) / 256.0f)), wd = len * 0.32f;
                            float tx = lx0 + ux * len * cosf(up), ty = ly0 + uy * len * cosf(up), tz = z + len * sinf(up);
                            float mx = lx0 + ux * len * 0.5f * cosf(up * 1.3f), my = ly0 + uy * len * 0.5f * cosf(up * 1.3f), mz = z + 1 + len * 0.5f * sinf(up * 1.3f);
                            wl::Vtx A(lx0, ly0, z + 1, 0.5f, 1), B(mx + px * wd, my + py * wd, mz, 1, 0.5f), Cc(tx, ty, tz, 0.5f, 0), Dd(mx - px * wd, my - py * wd, mz, 0, 0.5f);
                            for (wl::Vtx* q3 : {&A, &B, &Cc, &Dd}) { q3->nx = 0; q3->ny = 0; q3->nz = 1; }
                            auto& out = oF[5];
                            out.push_back(A); out.push_back(B); out.push_back(Cc); out.push_back(A); out.push_back(Cc); out.push_back(Dd);
                        }
                    }
                    cnt++;
                    continue;
                }
                int tuft = (int)((h >> 20) % (uint32_t)tufts);
                float sway = sinf(tsec * 1.3f + wx * 0.004f + wy * 0.003f) * 0.6f + sinf(tsec * 2.9f + wx * 0.011f) * 0.25f;
                int pose = std::max(0, std::min(16, 8 + (int)lroundf(sway * 8)));
                if (rtxStill) pose = 8;                   // (4.83: RTX - one picture: a new picture each frame was a new material)
                int pi = tuft * 17 + pose;
                if (pi >= (int)pics.size()) continue;
                const Pic& p = pics[pi];
                float sc = k * (0.8f + ((h >> 28) & 7) / 14.0f);
                float wl = p.ax * sc, wr = (p.w - p.ax) * sc, ht = p.ay * sc, below = (p.h - p.ay) * sc;
                auto& v = byPic[pi];
                // 4.83: RTX Remix - the tufts turned with the camera, and so did their shadows on each other and on the
                // ground: light flickering over every bush while looking around. There they stand still now, as two
                // crossed pictures each at its own fixed angle (like real plants), the same from every side.
                int quads = rtxStill ? 2 : 1;
                for (int qd = 0; qd < quads; qd++) {
                    float ux = rx, uy = ry;
                    if (rtxStill) { float ang = ((h >> 8) & 255) / 256.0f * 3.14159265f + qd * 1.5707963f; ux = cosf(ang); uy = sinf(ang); }
                    wl::Vtx A(wx - ux * wl, wy - uy * wl, z + ht, 0, 0), B(wx + ux * wr, wy + uy * wr, z + ht, 1, 0);
                    wl::Vtx C(wx + ux * wr, wy + uy * wr, z - below, 1, 1), D(wx - ux * wl, wy - uy * wl, z - below, 0, 1);
                    for (wl::Vtx* q : {&A, &B, &C, &D}) { q->nx = 0; q->ny = 0; q->nz = 1; }   // lit like the ground
                    v.push_back(A); v.push_back(B); v.push_back(C); v.push_back(A); v.push_back(C); v.push_back(D);
                }
                cnt++;
            }
        } while (0);
    };
    struct CellOut { std::vector<wl::Vtx> b[5], f[6], t[4]; size_t n = 0; };
    static std::vector<CellOut> cellOut;
    auto gen = [&]() {
        for (auto& v : gBlades) v.clear();
        for (auto& v : gFlowers) v.clear();
        for (auto& v : gTufts) v.clear();
        int rc = (swayMode == 2 ? (int)swayR + 256 : (int)farR) / 512 + 1;
        int x0 = std::max(0, cx - rc), x1 = std::min(126, cx + rc), y0 = std::max(0, cy - rc), y1 = std::min(126, cy + rc);
        if (x1 < x0 || y1 < y0) return;
        int W = x1 - x0 + 1, H = y1 - y0 + 1, N = W * H;
        if (!real) { for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) genCell(x, y, gBlades, gFlowers, gTufts, count); return; }
        if ((int)cellOut.size() < N) cellOut.resize(N);
        auto task = [&](int i) {
            CellOut& o = cellOut[i]; o.n = 0;
            for (auto& v : o.b) v.clear(); for (auto& v : o.f) v.clear(); for (auto& v : o.t) v.clear();
            genCell(x0 + i % W, y0 + i / W, o.b, o.f, o.t, o.n);
        };
        sky::ParallelRows(N, task);
        size_t tb[5] = {}, tf[6] = {}, tt[4] = {};
        for (int i = 0; i < N; i++) { for (int k = 0; k < 5; k++) tb[k] += cellOut[i].b[k].size(); for (int k = 0; k < 6; k++) tf[k] += cellOut[i].f[k].size(); for (int k = 0; k < 4; k++) tt[k] += cellOut[i].t[k].size(); }
        for (int k = 0; k < 5; k++) gBlades[k].reserve(tb[k]); for (int k = 0; k < 6; k++) gFlowers[k].reserve(tf[k]); for (int k = 0; k < 4; k++) gTufts[k].reserve(tt[k]);
        for (int i = 0; i < N; i++) {
            CellOut& o = cellOut[i]; count += o.n;
            for (int k = 0; k < 5; k++) gBlades[k].insert(gBlades[k].end(), o.b[k].begin(), o.b[k].end());
            for (int k = 0; k < 6; k++) gFlowers[k].insert(gFlowers[k].end(), o.f[k].begin(), o.f[k].end());
            for (int k = 0; k < 4; k++) gTufts[k].insert(gTufts[k].end(), o.t[k].begin(), o.t[k].end());
        }
    };
    // 7.40: the swaying ring kept between its updates (made again at most 30 times a second, or when you turn / move)
    static std::vector<wl::Vtx> nBlades[5], nFlowers[6], nTufts[4]; static size_t nCount = 0; static AnimClock nearClk;
    auto drawNear = [&]() {
        if (!swayNear) return;
        if (AnimDue(nearClk) || nCount == 0) {
            swayMode = 2; rtxStill = false; count = 0;
            gen();
            for (int i = 0; i < 5; i++) nBlades[i].swap(gBlades[i]); for (int i = 0; i < 6; i++) nFlowers[i].swap(gFlowers[i]); for (int i = 0; i < 4; i++) nTufts[i].swap(gTufts[i]);
            nCount = count; gNearVer++;
        }
        for (int i = 0; i < 5; i++) gBlades[i].swap(nBlades[i]); for (int i = 0; i < 6; i++) gFlowers[i].swap(nFlowers[i]); for (int i = 0; i < 4; i++) gTufts[i].swap(nTufts[i]);
        if (nCount) { gUseNear = true; GrassDraw(d, false, nCount); gUseNear = false; }
        for (int i = 0; i < 5; i++) gBlades[i].swap(nBlades[i]); for (int i = 0; i < 6; i++) gFlowers[i].swap(nFlowers[i]); for (int i = 0; i < 4; i++) gTufts[i].swap(nTufts[i]);
        for (auto& v : gBlades) v.clear(); for (auto& v : gFlowers) v.clear(); for (auto& v : gTufts) v.clear();
    };
    if (useCache && ix == ckX && iy == ckY && ckSig == mapSig && ckRange == range && GrassVBReady(d))   /* (9.44: not by how many decorations are near the eye - that changed with nearly every step, and each change rebuilt the whole meadow: the main stutter of walking) */ { GrassDraw(d, true, ckCount); drawNear(); return; }
    if (swayNear) { swayMode = 1; swayAX = ex; swayAY = ey; }
    gen();
    if (!count && !swayNear) return;
    if (real) {
        if (useCache) {
            GrassUpload(d); ckX = ix; ckY = iy; ckSig = mapSig; ckDecs = decs.size(); ckRange = range; ckCount = count;
            for (auto& v : gBlades) std::vector<wl::Vtx>().swap(v); for (auto& v : gFlowers) std::vector<wl::Vtx>().swap(v); for (auto& v : gTufts) std::vector<wl::Vtx>().swap(v);   // (5.09: on the card now - not twice in memory)
            GrassDraw(d, true, count); drawNear(); return;
        }
        GrassDraw(d, useCache, count);
        return;
    }
    d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x60); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    for (size_t i = 0; i < byPic.size(); i++) {
        if (byPic[i].empty()) continue;
        Tex* t = PicTex((int)i); if (!t) continue;
        d->SetTexture(0, t->t);
        DrawTris(d, byPic[i]);
    }
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    static DWORD lastD = 0; DWORD now = GetTickCount();
    if (now - lastD > 10000) { lastD = now; Diag("GPU world: %u grass tufts drawn", (unsigned)count); }
}
// 4.93: rain, snow and sand falling around the eye - thin streaks / flakes / grains as alpha-blended cards in the
// world, each drop anchored to the world (walking through the rain, not with it), slanting with the wind
static Tex* PrecipTex(int kind) {
    char key[16]; snprintf(key, sizeof key, "wx:%d", kind);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im;
    if (kind == 0) {                                        // a rain streak: bright core, soft sides, fading at both ends
        im.w = 8; im.h = 64; im.px.resize(8 * 64);
        for (int y = 0; y < 64; y++) for (int x = 0; x < 8; x++) {
            float t = y / 63.0f, e = fabsf(x - 3.5f) / 3.5f, a = (1 - e * e) * sinf(3.14159f * t) * 0.85f;
            im.px[(size_t)y * 8 + x] = (uint32_t)(a * 255) << 24 | 0xD8E2EC;
        }
    } else {                                                // a snowflake / a sand grain: a soft round dot
        im.w = im.h = 32; im.px.resize(32 * 32);
        uint32_t col = kind == 1 ? 0xF4F8FF : 0xC8A472;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
            float dx = (x - 15.5f) / 15.5f, dy = (y - 15.5f) / 15.5f, e = dx * dx + dy * dy, a = e < 1 ? powf(1 - e, 1.5f) : 0;
            im.px[(size_t)y * 32 + x] = (uint32_t)(a * (kind == 1 ? 255 : 150)) << 24 | col;
        }
    }
    return Upload(key, im);
}
static void DrawPrecip(IDirect3DDevice9* d, float ex, float ey, float ez) {
    const bool snow = wx::Snow(), sand = wx::Sand();
    float amt = sand ? std::max(wx::cur.rain, wx::cur.cloud) : wx::cur.rain;
    if (amt < 0.03f || (wx::cur.roof && !sand)) return;
    int kind = sand ? 2 : snow ? 1 : 0;
    Tex* t = PrecipTex(kind); if (!t) return;
    int n = (int)((snow ? 3200 : sand ? 2600 : 2600) * amt * (1.0f + 0.8f * wx::cur.storm));
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    const float BOX = snow ? 2200.0f : 1800.0f, HT = 1500.0f;
    float speed = snow ? 110.0f + 160.0f * wx::cur.storm : sand ? 60.0f : 1300.0f + 500.0f * wx::cur.storm;
    float windX = (sand ? 900.0f : snow ? 120.0f : 140.0f) * (0.4f + wx::cur.storm), windY = windX * 0.35f;
    float gust = 0.75f + 0.25f * sinf(tsec * 0.7f) * sinf(tsec * 0.23f + 1.0f);
    windX *= gust; windY *= gust;
    std::vector<wl::Vtx> v; v.reserve((size_t)n * 6);
    for (int i = 0; i < n; i++) {
        uint32_t h = Hash3D((uint32_t)i * 2654435761u + 0x1234567u);
        float hx = (h & 2047) / 2048.0f * BOX, hy = ((h >> 11) & 2047) / 2048.0f * BOX, hz = ((h >> 22) & 1023) / 1024.0f;
        float sp = speed * (0.85f + ((h >> 3) & 15) / 50.0f);
        float fall = fmodf(tsec * sp / HT + hz, 1.0f);                       // 0 at the top .. 1 at the ground
        float age = fall * HT / sp;                                          // how long it has fallen
        float wob = snow ? sinf(tsec * 1.3f + i) * 30.0f : sand ? sinf(tsec * 2.1f + i) * 60.0f : 0;
        float wx2 = hx + windX * age + wob, wy2 = hy + windY * age;
        float px = ex - BOX / 2 + fmodf(fmodf(wx2 - ex, BOX) + BOX, BOX), py = ey - BOX / 2 + fmodf(fmodf(wy2 - ey, BOX) + BOX, BOX);
        float pz = ez + HT * 0.55f - fall * HT;
        float dx = px - ex, dy = py - ey, dz = pz - ez, dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist < 40) continue;
        if (kind == 0) {
            // a streak along its fall (slanted by the wind), turned to face the eye
            float vx = windX, vy = windY, vz = -sp, vl = sqrtf(vx * vx + vy * vy + vz * vz); vx /= vl; vy /= vl; vz /= vl;
            float len = 38.0f + 30.0f * wx::cur.storm, w = 0.9f + dist * 0.0006f;
            float sx = vy * dz - vz * dy, sy = vz * dx - vx * dz, sz = vx * dy - vy * dx, sl = sqrtf(sx * sx + sy * sy + sz * sz) + 1e-4f;
            sx = sx / sl * w; sy = sy / sl * w; sz = sz / sl * w;
            wl::Vtx A(px - sx, py - sy, pz - sz, 0, 0), B(px + sx, py + sy, pz + sz, 1, 0), C2(px + sx + vx * len, py + sy + vy * len, pz + sz + vz * len, 1, 1), D(px - sx + vx * len, py - sy + vy * len, pz - sz + vz * len, 0, 1);
            for (wl::Vtx* q : {&A, &B, &C2, &D}) { q->nx = 0; q->ny = 0; q->nz = 1; }
            v.push_back(A); v.push_back(B); v.push_back(C2); v.push_back(A); v.push_back(C2); v.push_back(D);
        } else {
            float s = snow ? 3.5f + ((h >> 7) & 7) * 0.5f : 5.0f + ((h >> 7) & 7);
            float rx = -dy / (sqrtf(dx * dx + dy * dy) + 1e-3f), ry = dx / (sqrtf(dx * dx + dy * dy) + 1e-3f);
            wl::Vtx A(px - rx * s, py - ry * s, pz + s, 0, 0), B(px + rx * s, py + ry * s, pz + s, 1, 0), C2(px + rx * s, py + ry * s, pz - s, 1, 1), D(px - rx * s, py - ry * s, pz - s, 0, 1);
            for (wl::Vtx* q : {&A, &B, &C2, &D}) { q->nx = 0; q->ny = 0; q->nz = 1; }
            v.push_back(A); v.push_back(B); v.push_back(C2); v.push_back(A); v.push_back(C2); v.push_back(D);
        }
    }
    if (v.empty()) return;
    DWORD zw, ab, at, lt; d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_LIGHTING, &lt);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetTexture(0, t->t);
    DrawTris(d, v);
    d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_LIGHTING, lt);
}
// 5.98: RTX mode - the clouds as real 3D shapes in the sky. The painted sky behind (its colours by the hour, the glow at
// dawn and dusk, the stars, the sun and the moon) is far off and laid behind everything; the clouds are now solid
// bodies 7 000 - 10 000 units up, puffs heaped together, flat underneath, drifting with the wind - RTX Remix path-traces
// them like the rest of the world: lit by its sun from the side it stands, darker underneath, and their shadows
// moving over the land. More of them and greyer as the weather turns; a low dark ceiling of them in storms.
// [Display] RtxClouds3D=0: the painted clouds instead.
static bool Clouds3DOn() {
    static int on = -1; if (on < 0) on = GetPrivateProfileIntA("Display", "RtxClouds3D", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0;
    return on && g_cfg.realSky && g_cfg.dx9Output == 2;
}
static Tex* Cloud3DTex(int q) {
    char key[24]; snprintf(key, sizeof key, "cl3d:%d", q);
    auto it = texCache.find(key); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = im.h = 256; im.px.resize((size_t)im.w * im.h);
    float base = q >= 3 ? 0.50f : q == 2 ? 0.74f : q == 1 ? 0.90f : 0.97f;   // (6.08: whiter)
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        float u = x / 256.0f, v = y / 256.0f;
        float n = WNoise(u * 4, v * 4, 4, 61) * 0.55f + WNoise(u * 8, v * 8, 8, 62) * 0.3f + WNoise(u * 16, v * 16, 16, 63) * 0.15f;
        float l = base * (0.90f + 0.16f * n);
        int r = (int)std::min(255.0f, l * 252), g = (int)std::min(255.0f, l * 254), b = (int)std::min(255.0f, l * 258);
        im.px[(size_t)y * im.w + x] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    return Upload(key, im);
}
// a few cloud shapes (local units: about 1 across, up to 0.35 high, base at 0)
static std::vector<wl::Vtx> cloudShape[6];
// (5.99: rounder - more, smaller puffs heaped on bigger ones, smooth spheres with a lumpy surface, like cumulus)
static void BuildCloudShapes() {
    if (!cloudShape[0].empty()) return;
    const int ST = 7, SL = 12;
    for (int sh = 0; sh < 6; sh++) {
        std::vector<wl::Vtx>& v = cloudShape[sh];
        uint32_t h = Hash3D(0xC10D0000u + sh * 7919u);
        auto rnd = [&]() { h = Hash3D(h + 0x9E3779B9u); return (h & 0xFFFF) / 65535.0f; };
        struct Puff { float x, y, z, r; };
        std::vector<Puff> pf;
        int big = 4 + (int)(rnd() * 3);
        for (int p = 0; p < big; p++) {                          // the body: big puffs along the cloud
            float cx = (p + 0.5f) / big - 0.5f + (rnd() - 0.5f) * 0.12f, cy = (rnd() - 0.5f) * 0.25f;
            float r = (0.17f + 0.10f * rnd()) * (1.0f - fabsf(cx) * 0.9f);
            pf.push_back({cx * 0.85f, cy, r * 0.55f, r});
        }
        int small = 8 + (int)(rnd() * 6);
        for (int p = 0; p < small; p++) {                        // smaller puffs heaped on top and round the sides
            const Puff& o = pf[(int)(rnd() * big) % big];
            float th = rnd() * 6.2831853f, up = 0.25f + 0.6f * rnd();
            float r = o.r * (0.45f + 0.3f * rnd());
            pf.push_back({o.x + cosf(th) * o.r * 0.7f, o.y + sinf(th) * o.r * 0.5f, o.z + o.r * up, r});
        }
        uint32_t seed = h;
        for (const Puff& q : pf) {
            float ry = q.r * 0.85f;
            auto P = [&](int st, int sl) {
                float th = 3.14159265f * st / ST, ph = 6.2831853f * (sl % SL) / SL;
                float nx = sinf(th) * cosf(ph), ny = sinf(th) * sinf(ph), nz = cosf(th);
                uint32_t hh = Hash3D(seed ^ (uint32_t)(st * 131 + (sl % SL) * 7) ^ (uint32_t)(q.x * 9973));
                float lump = 1.0f + ((hh & 255) / 255.0f - 0.5f) * 0.12f * (st > 0 && st < ST ? 1 : 0);
                float x = q.x + q.r * nx * lump, y = q.y + ry * ny * lump, z = q.z + q.r * nz * lump;
                float nnx = nx, nny = ny, nnz = nz;
                if (z < 0) { z = 0; nnx *= 0.25f; nny *= 0.25f; nnz = -1; }   // (flat underneath)
                float l = sqrtf(nnx * nnx + nny * nny + nnz * nnz);
                wl::Vtx o(x, y, z, x * 2.0f, y * 2.0f + z);
                o.nx = nnx / l; o.ny = nny / l; o.nz = nnz / l;
                return o;
            };
            for (int st = 0; st < ST; st++) for (int sl = 0; sl < SL; sl++) {
                wl::Vtx a = P(st, sl), b2 = P(st, sl + 1), c = P(st + 1, sl), dd = P(st + 1, sl + 1);
                if (st > 0) { v.push_back(a); v.push_back(c); v.push_back(b2); }
                if (st < ST - 1) { v.push_back(b2); v.push_back(c); v.push_back(dd); }
            }
        }
    }
}
// 6.10: a 3D cloud as layered sheets, like the painted sky's clouds: each sheet a soft billowing patch (see-through at
// its ragged edges), lit as a heaped surface (bright where it faces the light, grey in its hollows), the lower sheets
// greyer (the cloud's belly), the upper ones white; RTX Remix lights them with its sun and sees through their edges.
static Tex* CloudSheetTex(int q, int var, int layer) {
    const int pal = SkyPal();                                              // (6.11: lit by the hour - glowing, not lit by RTX Remix)
    char key[40]; snprintf(key, sizeof key, "cls2:%d:%d:%d:%d", q, var, layer, pal);
    auto it = texCache.find(key); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    // 7.44: a new sheet (the hour or the weather changed: 12 of them at once) froze the game for a moment - now at most
    //  one is made a frame, its rows over the worker threads; until it is there the same sheet of another hour is used
    static DWORD madeAt = 0; DWORD nowT = GetTickCount();
    if (madeAt && nowT - madeAt < 40) {
        for (int op = 0; op < 4; op++) { if (op == pal) continue; char k2[40]; snprintf(k2, sizeof k2, "cls2:%d:%d:%d:%d", q, var, layer, op); auto i2 = texCache.find(k2); if (i2 != texCache.end() && i2->second.ok) return &i2->second; }
        return nullptr;
    }
    const int N = 256; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    float base = (q >= 3 ? 0.55f : q == 2 ? 0.74f : q == 1 ? 0.88f : 0.97f) * (0.80f + 0.10f * layer);
    int sd = 300 + var * 17 + layer * 5;
    auto field = [&](float u, float v) {                                    // (6.63: round puffs - fluffy)
        float big = sky::Fbm(u * 2.2f, v * 2.2f, 4, sd);
        float p1 = sky::Puffs(u * 5.0f, v * 5.0f, sd + 7), p2 = sky::Puffs(u * 11.0f + 2.3f, v * 11.0f, sd + 9), p3 = sky::Puffs(u * 23.0f, v * 23.0f, sd + 11);
        return big * 0.42f + p1 * 0.26f + p2 * 0.19f + p3 * 0.11f;   // (6.70: puffier - rounder, more small puffs round the edges)
    };
    auto row = [&](int y) { for (int x = 0; x < N; x++) {
        float u = (x + 0.5f) / N, v = (y + 0.5f) / N, dx = u - 0.5f, dy = v - 0.5f;
        float r = sqrtf(dx * dx * 1.0f + dy * dy * 1.8f) * 2.0f;                       // (a longish patch)
        float n0 = field(u, v), shape = n0 - r * (0.55f + 0.1f * layer) + 0.18f;
        float a = std::max(0.0f, std::min(1.0f, (shape - 0.28f) / 0.14f)); a = a * a * (3 - 2 * a);   // (6.63: soft edges; 6.70: each puff's outline round)
        float tau = 0;                                                          // (6.63: cloud towards the light: lit tops, soft grey hollows)
        for (int k = 1; k <= 3; k++) { float su = u + 0.012f * k, sv = v + 0.007f * k, dx2 = su - 0.5f, dy2 = sv - 0.5f;
            tau += std::max(0.0f, field(su, sv) - sqrtf(dx2 * dx2 + dy2 * dy2 * 1.8f) * 2.0f * (0.55f + 0.1f * layer) + 0.18f - 0.30f); }
        float lit = std::max(0.0f, std::min(1.0f, 0.38f + 0.70f * expf(-tau * 5.0f) + 0.15f * (1.0f - a)));
        // (6.11: their light of their own, like the dome's: by day white, warm at dawn and dusk, faint at night)
        const float day = pal == 2 ? 0.62f : pal == 0 ? 0.10f : 0.42f;
        const float tr = pal == 1 || pal == 3 ? 1.0f : 0.97f, tg = pal == 1 || pal == 3 ? 0.80f : 0.98f, tb = pal == 1 || pal == 3 ? 0.66f : 1.0f;
        float l = base * (0.62f + 0.38f * lit) * day;
        int cr = (int)std::min(255.0f, l * 255 * tr), cg = (int)std::min(255.0f, l * 255 * tg), cb = (int)std::min(255.0f, l * 255 * tb);
        im.px[(size_t)y * N + x] = (uint32_t)(a * 255) << 24 | (uint32_t)cr << 16 | (uint32_t)cg << 8 | (uint32_t)cb;
    } };
    sky::ParallelRows(N, row);
    Tex* made = Upload(key, im); madeAt = GetTickCount(); return made;
}
static void DrawClouds3D(IDirect3DDevice9* d, float ex, float ey, float ez) {
    if (!Clouds3DOn()) return;
    BuildCloudShapes();
    float c = wx::cur.cloud, st = wx::cur.storm;
    int q = st > 0.5f ? 3 : c > 0.7f ? 2 : c > 0.35f ? 1 : 0;
    Tex* t = CloudSheetTex(q, 0, 0); if (!t) return;
    static LARGE_INTEGER qf, q0; LARGE_INTEGER qn; if (!qf.QuadPart) { QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&q0); }
    QueryPerformanceCounter(&qn); double tsec = (double)(qn.QuadPart - q0.QuadPart) / qf.QuadPart;
    const float CELL = 8000.0f, RANGE = 40000.0f;
    double wsp = 110.0 + 260.0 * st;   // (6.10: drifting visibly)
    static double drift = 0, lastT = 0; drift += (tsec - lastT) * wsp; lastT = tsec;
    float dX = (float)fmod(drift * 0.92, CELL * 64.0), dY = (float)fmod(drift * 0.38, CELL * 64.0);
    float cover = 0.18f + 0.62f * c + 0.2f * st;
    float zLow = st > 0.3f ? 5200.0f : 7200.0f;
    DWORD zen, zw, ab, at, cull, fog, cop, ca1;
    d->GetRenderState(D3DRS_ZENABLE, &zen); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at);
    d->GetRenderState(D3DRS_CULLMODE, &cull); d->GetRenderState(D3DRS_FOGENABLE, &fog);
    d->GetTextureStageState(0, D3DTSS_COLOROP, &cop); d->GetTextureStageState(0, D3DTSS_COLORARG1, &ca1);
    d->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    // (6.11: added on by their see-through-ness - RTX Remix takes this blending as light of their own: white clouds.
    //  Plain see-through blending made them a lit glass-like sheet: black from below, the sea's teal in them)
    DWORD sbW, dbW; d->GetRenderState(D3DRS_SRCBLEND, &sbW); d->GetRenderState(D3DRS_DESTBLEND, &dbW);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    d->SetTexture(0, t->t);
    int n = 0;
    int i0 = (int)floorf((ex - dX - RANGE) / CELL), i1 = (int)floorf((ex - dX + RANGE) / CELL);
    int j0 = (int)floorf((ey - dY - RANGE) / CELL), j1 = (int)floorf((ey - dY + RANGE) / CELL);
    for (int i = i0; i <= i1; i++) for (int j = j0; j <= j1; j++) {
        uint32_t h = Hash3D((uint32_t)i * 73856093u ^ (uint32_t)j * 19349663u ^ 0xC10Du);
        if ((h & 0xFFFF) / 65535.0f > cover) continue;
        float jx = ((h >> 16) & 255) / 255.0f, jy = ((h >> 24) & 255) / 255.0f;
        uint32_t h2 = Hash3D(h);
        float cx = (i + 0.15f + 0.7f * jx) * CELL + dX, cy = (j + 0.15f + 0.7f * jy) * CELL + dY;
        float dx = cx - ex, dy = cy - ey, dist = sqrtf(dx * dx + dy * dy);
        if (dist > RANGE) continue;
        float size = (6000.0f + 7000.0f * ((h2 & 255) / 255.0f)) * (0.85f + 0.4f * c);   // (6.10: sheets - wider)
        float grow = std::min(1.0f, (RANGE - dist) / 6000.0f); size *= grow;        // (grow in at the far edge, no popping)
        if (size < 50) continue;
        float cz = zLow + 2600.0f * (((h2 >> 8) & 255) / 255.0f);
        float a = (((h2 >> 16) & 1023) / 1023.0f) * 6.2831853f, ca = cosf(a) * size, sa = sinf(a) * size;
        int var = (int)((h2 >> 26) % 4);
        for (int L = 0; L < 3; L++) {                                          // (bottom: the grey belly .. top: white)
            Tex* st = CloudSheetTex(q, var, L); if (!st) continue;
            float sz = size * (1.0f - 0.16f * L), z = cz + size * 0.05f * L;
            D3DMATRIX W = {};
            W._11 = cosf(a) * sz; W._12 = sinf(a) * sz; W._21 = -sinf(a) * sz; W._22 = cosf(a) * sz; W._33 = 1; W._44 = 1; W._41 = cx; W._42 = cy; W._43 = z;
            d->SetTransform(D3DTS_WORLD, &W);
            wl::Vtx qd[6];
            const float P[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}}, T[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            const int ix[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; k++) { qd[k] = wl::Vtx(P[ix[k]][0], P[ix[k]][1], 0, T[ix[k]][0], T[ix[k]][1]); qd[k].nx = 0; qd[k].ny = 0; qd[k].nz = 1; }
            d->SetTexture(0, st->t);
            PerfUP(d, D3DPT_TRIANGLELIST, 2, qd, sizeof(wl::Vtx));
        }
        (void)ca; (void)sa;
        n++;
    }
    D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I);
    d->SetRenderState(D3DRS_ZENABLE, zen); d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_ALPHATESTENABLE, at);
    d->SetRenderState(D3DRS_CULLMODE, cull); d->SetRenderState(D3DRS_FOGENABLE, fog);
    d->SetTextureStageState(0, D3DTSS_COLOROP, cop); d->SetTextureStageState(0, D3DTSS_COLORARG1, ca1);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_SRCBLEND, sbW); d->SetRenderState(D3DRS_DESTBLEND, dbW);
    static DWORD lastD = 0; if (drawLit && GetTickCount() - lastD > 15000) { lastD = GetTickCount(); Diag("RTX sky: %d 3D clouds in the sky (cover %.2f, %s)", n, cover, q >= 3 ? "storm" : q == 2 ? "overcast" : q == 1 ? "cloudy" : "fair"); }
}
// 4.94: the water - waves near the eye (real geometry: rising and falling, their slopes catching the light and the
// sky's mirror), the bed seen through it, the sea out to the horizon past the map's edge
// 5.31: the white lines on the waves - thin, wavy, broken streaks (repeating), drawn over the moving water
static Tex* WaveCapsTex() {
    // 6.33: real sea foam - scattered whitecaps (patches where waves break) of lacy, bubbly foam with holes in it,
    // trailing off downwind in thin broken streaks; most of the water clear of it
    auto it = texCache.find("w:caps4"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 512; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N, v = y / (float)N;
        float wu = u + (WNoise(u * 3, v * 3, 3, 21) - 0.5f) * 0.12f, wv2 = v + (WNoise(u * 3 + 7, v * 3, 3, 22) - 0.5f) * 0.12f;
        float patch = WNoise(wu * 5, wv2 * 3, 5, 23) * 0.65f + WNoise(wu * 10, wv2 * 6, 10, 24) * 0.35f;     // (where the caps are)
        float cap = std::max(0.0f, std::min(1.0f, (patch - 0.68f) * 5.0f));   // (6.34: fewer)
        float lace = WNoise(u * 40, v * 40, 40, 25) * 0.55f + WNoise(u * 96, v * 96, 96, 26) * 0.45f;       // (bubbles and holes)
        float lc = std::max(0.0f, std::min(1.0f, (lace - 0.38f) * 3.2f));
        float streakPh = (v * 22.0f + WNoise(u * 6, v * 2, 6, 27) * 2.5f) * 6.2831853f;                   // (streaks downwind)
        float streak = powf(std::max(0.0f, sinf(streakPh)), 30.0f) * std::max(0.0f, std::min(1.0f, (WNoise(u * 8, v * 3, 8, 28) - 0.5f) * 3.0f)) * lc;
        float a = std::min(1.0f, cap * (0.35f + 0.65f * lc) + streak * 0.45f);
        int sh = (int)(232 + 23 * lc);
        im.px[(size_t)y * N + x] = (uint32_t)(a * 235) << 24 | (uint32_t)(sh - 6) << 16 | (uint32_t)sh << 8 | (uint32_t)std::min(255, sh + 4);
    }
    return Upload("w:caps4", im);
}
// 5.30: the shore's foam: lacy white, strongest at the waterline (v 0), fading out over the band (v 1)
static Tex* ShoreFoamTex() {
    // 5.38: the surf - dense lacy foam over the wet edge, then two or three thin lines of foam (the waves before they
    // break), all of it broken up by noise; repeating along the shore (u), across it 0 (the beach) .. 1 (out)
    auto it = texCache.find("w:sfoam3"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = 256; im.h = 128; im.px.resize((size_t)im.w * im.h);
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        float u = x / (float)im.w, v = (y + 0.5f) / im.h;
        float n = WNoise(u * 16, v * 8, 16, 7) * 0.5f + WNoise(u * 48, v * 24, 48, 8) * 0.3f + WNoise(u * 128, v * 64, 128, 9) * 0.2f;
        float wob = (WNoise(u * 6, 0.5f, 6, 15) - 0.5f) * 0.08f;                         // (the lines wander a little)
        float edge = v < 0.28f ? 1.0f : expf(-powf((v - 0.28f) / 0.05f, 2.0f));        // (the wet edge, covered)
        float l1 = expf(-powf((v - 0.42f - wob) / 0.022f, 2.0f)), l2 = expf(-powf((v - 0.6f + wob) / 0.018f, 2.0f)) * 0.75f, l3 = expf(-powf((v - 0.78f - wob * 0.5f) / 0.015f, 2.0f)) * 0.5f;
        float lace = std::max(0.0f, std::min(1.0f, (n - 0.32f) * 2.6f));
        float a = edge * (0.55f + 0.45f * lace) + (l1 + l2 + l3) * lace;
        a *= std::min(1.0f, (1.0f - v) * 4.0f);
        im.px[(size_t)y * im.w + x] = (uint32_t)(std::min(1.0f, a) * 240) << 24 | 0x00F6FAFBu;
    }
    return Upload("w:sfoam3", im);
}
static void DrawShoreFoam(IDirect3DDevice9* d) {
    if (foamVerts.empty()) return;
    Tex* t = ShoreFoamTex(); if (!t) return;
    DWORD zw, ab, at, lt; d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_LIGHTING, &lt);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetTexture(0, t->t);
    // the foam washes up and back (the band slides a little towards the beach and out) and drifts along the shore
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    D3DMATRIX m = {}; m._11 = m._22 = m._33 = m._44 = 1; m._31 = fmodf(tsec * 0.015f, 1.0f); m._32 = 0.09f * sinf(tsec * 0.7f);   // (5.38: the surf washes in and out)
    d->SetTransform(D3DTS_TEXTURE0, &m); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    D3DMATRIX W = {}; W._11 = W._22 = W._33 = W._44 = 1; W._43 = waterLap; d->SetTransform(D3DTS_WORLD, &W);   // (riding on the water)
    if (KeptReady(foamVB, d, foamVerts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1)) KeptDraw(d, foamVB, sizeof(wl::Vtx));
    else for (size_t i = 0; i < foamVerts.size(); i += 3 * 20000)
        PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (foamVerts.size() - i) / 3), &foamVerts[i], sizeof(wl::Vtx));
    W._43 = 0; d->SetTransform(D3DTS_WORLD, &W);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_LIGHTING, lt);
}
// 5.40: the sea life atlas (4 x 4 cells of 128): 0 starfish, 1 scallop shell, 2 sea urchin, 3 sand dollar, 4 coral, 5 stone,
// 6 seaweed (upright), 7 fish (seen from above, head to the right) - painted, see-through around them
// 6.27: a faint ghost of a sea life picture - its shapes in the water's turquoise, barely there - for the hint of
// the sea life seen through the (solid, in RTX) sea
static void MakeGhost(const char* key, const wl::Image& im) {
    wl::Image g = im;
    for (auto& p : g.px) {
        uint32_t a = p >> 24; if (a < 128) { p = 0; continue; }
        float r = (p >> 16) & 255, gg = (p >> 8) & 255, b = p & 255;
        r = r * 0.5f + 30 * 0.5f; gg = gg * 0.5f + 150 * 0.5f; b = b * 0.5f + 165 * 0.5f;
        p = 64u << 24 | (uint32_t)r << 16 | (uint32_t)gg << 8 | (uint32_t)b;
    }
    Upload(key, g);
}
static Tex* GhostTex(const char* key) { auto it = texCache.find(key); return it != texCache.end() && it->second.ok ? &it->second : nullptr; }
static Tex* SeaLifeTex() {
    auto it = texCache.find("w:life2"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int C2 = 128, N = C2 * 4; wl::Image im; im.w = im.h = N; im.px.assign((size_t)N * N, 0x00808080u);
    auto put = [&](int cell, int x, int y, float r, float g, float b, float a) {
        int X = (cell % 4) * C2 + x, Y = (cell / 4) * C2 + y; if (x < 1 || y < 1 || x >= C2 - 1 || y >= C2 - 1 || a <= 0) return;
        uint32_t& p = im.px[(size_t)Y * N + X];
        p = (uint32_t)(std::min(1.0f, a) * 255) << 24 | (uint32_t)std::min(255.0f, std::max(0.0f, r)) << 16 | (uint32_t)std::min(255.0f, std::max(0.0f, g)) << 8 | (uint32_t)std::min(255.0f, std::max(0.0f, b));
    };
    for (int y = 0; y < C2; y++) for (int x = 0; x < C2; x++) {
        float u = (x + 0.5f) / C2 * 2 - 1, v = (y + 0.5f) / C2 * 2 - 1, r = sqrtf(u * u + v * v), a = atan2f(v, u), n = WNoise(u * 6 + 3, v * 6 + 3, 16, 17);
        // starfish: five arms
        { float arm = 0.22f + 0.62f * powf(fabsf(cosf(a * 2.5f)), 3.0f); if (r < arm) { float k = 0.8f + 0.3f * n - 0.4f * r; put(0, x, y, 230 * k, 110 * k, 60 * k, 1); } }
        // scallop: a fan with ribs
        { float fa = a + 1.5707963f; if (v < 0.55f && r < 0.8f && fabsf(fa) < 1.25f) { float rib = 0.75f + 0.25f * cosf(fa * 18); put(1, x, y, 238 * rib, 214 * rib, 190 * rib, 1); } else if (v >= 0.55f && v < 0.75f && fabsf(u) < 0.22f) put(1, x, y, 210, 185, 160, 1); }
        // sea urchin: a dark ball with spines
        { float sp = 0.42f + 0.32f * powf(fabsf(sinf(a * 14 + n * 3)), 8.0f); if (r < sp) { float k = r < 0.42f ? 0.55f + 0.2f * n : 0.35f; put(2, x, y, 60 * k + 20, 30 * k + 10, 80 * k + 20, 1); } }
        // sand dollar: a pale disc with a petal pattern
        { if (r < 0.7f) { float pet = (r > 0.15f && r < 0.45f && fabsf(sinf(a * 2.5f)) < 0.18f) ? 0.8f : 1.0f; put(3, x, y, 228 * pet, 220 * pet, 196 * pet, 1); } }
        // coral: a branching clump
        { float br = 0.3f + 0.55f * powf(fabsf(cosf(a * 3.5f + n * 2)), 2.0f) * (0.7f + 0.3f * n); if (r < br) { float k = 0.75f + 0.35f * n; put(4, x, y, 238 * k, 110 * k, 150 * k, 1); } }
        // stone: a rounded grey pebble
        { float rr = r * (1 + 0.2f * cosf(a * 3 + n)); if (rr < 0.75f) { float k = 0.6f + 0.4f * n - 0.25f * rr; put(5, x, y, 150 * k, 146 * k, 138 * k, 1); } }
        // seaweed: green blades, waving (upright: the top of the cell is the top of the plant)
        { for (int bl = 0; bl < 4; bl++) { float cx2 = -0.5f + bl * 0.33f + 0.25f * sinf((1 - v) * 3 + bl), w2 = 0.09f * (0.3f + 0.7f * (v + 1) * 0.5f); if (fabsf(u - cx2) < w2) { float k = 0.6f + 0.4f * n; put(6, x, y, 50 * k, 140 * k, 60 * k, 1); } } }
        // fish: from above, head to the right, a forked tail
        { float body = (u > -0.55f && u < 0.75f) ? 0.22f * sqrtf(std::max(0.0f, 1 - powf((u - 0.1f) / 0.65f, 2.0f))) : 0; bool tail = u <= -0.5f && u > -0.9f && fabsf(v) < (-0.5f - u) * 0.9f + 0.03f && fabsf(v) > (-0.5f - u) * 0.3f - 0.02f;
          if (fabsf(v) < body || tail) { float k = 0.8f + 0.2f * n; put(7, x, y, 70 * k + (v < 0 ? 40 : 0), 110 * k + 20, 150 * k + 30, 1); } }
    }
    // 5.44: more fish (cells 8 - 15, seen from above, head to the right): clownfish, blue tang, yellow tang, angelfish,
    // parrotfish, grouper, barracuda, sardine
    for (int sp = 0; sp < 8; sp++) {
        const float halfW[8] = {0.26f, 0.30f, 0.32f, 0.36f, 0.26f, 0.30f, 0.11f, 0.13f};
        for (int y = 0; y < C2; y++) for (int x = 0; x < C2; x++) {
            float u = (x + 0.5f) / C2 * 2 - 1, v = (y + 0.5f) / C2 * 2 - 1, n = WNoise(u * 8 + sp, v * 8, 16, 60 + sp);
            float w = halfW[sp], body = (u > -0.55f && u < 0.8f) ? w * sqrtf(std::max(0.0f, 1 - powf((u - 0.12f) / 0.68f, 2.0f))) : 0;
            bool tail = u <= -0.48f && u > -0.92f && fabsf(v) < (-0.48f - u) * (sp == 6 ? 0.5f : 1.0f) + 0.04f && fabsf(v) > (-0.48f - u) * 0.35f - 0.03f;
            float fe = 1 - powf((u - 0.05f) / 0.32f, 2.0f); bool fin = (sp == 3 || sp == 2) && fe > 0 && fabsf(v) < w * 1.7f * sqrtf(fe);   // (tall, rounded fins)
            if (!(fabsf(v) < body || tail || fin)) continue;
            float r, g, b;
            switch (sp) {
                case 0: { bool white = fabsf(u - 0.45f) < 0.07f || fabsf(u + 0.05f) < 0.08f || fabsf(u + 0.42f) < 0.05f; r = white ? 245 : 250; g = white ? 245 : 120; b = white ? 245 : 30; if (fabsf(u - 0.45f) < 0.1f && !white) { r = 30; g = 20; b = 20; } } break;   // clownfish
                case 1: r = tail ? 250 : 30; g = tail ? 210 : 80 + 40 * n; b = tail ? 40 : 220; if (!tail && v < -w * 0.4f && u < 0.4f) { r = 20; g = 20; b = 60; } break;        // blue tang
                case 2: r = 250; g = 215 + 30 * n; b = 30; break;                                                                                         // yellow tang
                case 3: { bool st = fmodf(fabsf(u * 5.0f), 1.0f) < 0.35f; r = st ? 30 : 240; g = st ? 30 : 220; b = st ? 40 : 120; } break;                     // angelfish
                case 4: r = 40 + 60 * n; g = 190 + 40 * n; b = 170; if (fabsf(v) < 0.05f) { r = 240; g = 120; b = 160; } break;                                 // parrotfish
                case 5: { float sp2 = WNoise(u * 14, v * 14, 14, 70); r = 120 - 50 * (sp2 > 0.6f); g = 95 - 40 * (sp2 > 0.6f); b = 70 - 30 * (sp2 > 0.6f); } break;    // grouper
                case 6: r = 190 + 40 * n; g = 200 + 40 * n; b = 210 + 40 * n; if (v < -0.03f) { r -= 70; g -= 60; b -= 40; } break;                            // barracuda
                default: r = 200 + 50 * n; g = 210 + 40 * n; b = 230; if (v < 0) { r -= 80; g -= 60; b -= 30; } break;                                       // sardine
            }
            if (u > 0.55f && u < 0.62f && fabsf(v) > w * 0.15f && fabsf(v) < w * 0.45f) { r = 20; g = 20; b = 20; }                                         // (eyes)
            put(8 + sp, x, y, r, g, b, 1);
        }
    }
    MakeGhost("w:life2g", im);
    return Upload("w:life2", im);
}
// 5.48: the 3D sea life's shapes, made from its recorded items near the eye (and again as the eye moves on)
static void LifeMeshes(float ex, float ey, float range) {
    life3dVerts.clear();
    auto H = [](int a, int b, int c) { uint32_t h = (uint32_t)a * 73856093u ^ (uint32_t)b * 19349663u ^ (uint32_t)c * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (h & 0xFFFFFF) / 16777216.0f; };
    // 5.46: the life in 3D (into life3dVerts, the swatch atlas: 0-3 coral pink / orange / purple / yellow, 4-5 stone
    // grey / brown, 6 seaweed green, 7 kelp olive); at most ~180000 triangles a map
    auto sw = [](int cell, float a, float b, float& u, float& v) { u = (cell % 4) * 0.25f + 0.02f + 0.21f * std::max(0.0f, std::min(1.0f, a)); v = (cell / 4) * 0.25f + 0.02f + 0.21f * std::max(0.0f, std::min(1.0f, b)); };
    auto tri3 = [&](const wl::Vtx& a, const wl::Vtx& b, const wl::Vtx& c) { life3dVerts.push_back(a); life3dVerts.push_back(b); life3dVerts.push_back(c); };
    auto V3 = [&](float x, float y, float z, float nx2, float ny2, float nz2, int cell, float a, float b) { wl::Vtx q(x, y, z, 0, 0); sw(cell, a, b, q.u, q.v); float l = sqrtf(nx2 * nx2 + ny2 * ny2 + nz2 * nz2) + 1e-6f; q.nx = nx2 / l; q.ny = ny2 / l; q.nz = nz2 / l; return q; };
    // a lumpy dome / ball (stones, brain corals)
    auto Blob = [&](float cx, float cy, float cz, float rx, float ry, float rz, float rot, int seed, int cell) {
        const int LA = 5, LO = 10; wl::Vtx g[LA + 1][LO + 1];
        for (int i = 0; i <= LA; i++) for (int j = 0; j <= LO; j++) {
            float el = -0.25f + (1.5707963f + 0.25f) * i / LA, az = 6.2831853f * j / LO + rot;
            float n = 1.0f + 0.18f * (H(seed, j % LO, i) - 0.5f) * (i < LA ? 1 : 0);
            float dx = cosf(el) * cosf(az), dy = cosf(el) * sinf(az), dz = sinf(el);
            g[i][j] = V3(cx + dx * rx * n, cy + dy * ry * n, cz + dz * rz * n, dx / rx, dy / ry, dz / rz, cell, j / (float)LO, i / (float)LA);
        }
        for (int i = 0; i < LA; i++) for (int j = 0; j < LO; j++) { tri3(g[i][j], g[i][j + 1], g[i + 1][j + 1]); tri3(g[i][j], g[i + 1][j + 1], g[i + 1][j]); }
    };
    // a tapered, bending tube (coral branches)
    auto Tube = [&](float x0, float y0, float z0, float dx, float dy, float dz, float len, float r0, float r1, float bend, int cell) {
        const int SEG = 3, SIDES = 5; float dl = sqrtf(dx * dx + dy * dy + dz * dz) + 1e-6f; dx /= dl; dy /= dl; dz /= dl;
        float ax = -dy, ay = dx, az2 = 0; float al = sqrtf(ax * ax + ay * ay); if (al < 1e-3f) { ax = 1; ay = 0; al = 1; } ax /= al; ay /= al;
        float bx = dy * az2 - dz * ay, by = dz * ax - dx * az2, bz2 = dx * ay - dy * ax;
        wl::Vtx g[SEG + 1][SIDES + 1];
        for (int i = 0; i <= SEG; i++) {
            float t = i / (float)SEG, r = r0 + (r1 - r0) * t, cx = x0 + dx * len * t + ax * bend * t * t, cy = y0 + dy * len * t + ay * bend * t * t, cz = z0 + dz * len * t;
            for (int j = 0; j <= SIDES; j++) { float a = 6.2831853f * j / SIDES, ca = cosf(a), sa = sinf(a);
                float nx2 = ax * ca + bx * sa, ny2 = ay * ca + by * sa, nz2 = az2 * ca + bz2 * sa;
                g[i][j] = V3(cx + nx2 * r, cy + ny2 * r, cz + nz2 * r, nx2, ny2, nz2, cell, j / (float)SIDES, t); }
        }
        for (int i = 0; i < SEG; i++) for (int j = 0; j < SIDES; j++) { tri3(g[i][j], g[i][j + 1], g[i + 1][j + 1]); tri3(g[i][j], g[i + 1][j + 1], g[i + 1][j]); }
        // a rounded tip
        float tx = x0 + dx * len + ax * bend, ty = y0 + dy * len + ay * bend, tz = z0 + dz * len;
        wl::Vtx tip = V3(tx + dx * r1, ty + dy * r1, tz + dz * r1, dx, dy, dz, cell, 0.5f, 1.0f);
        for (int j = 0; j < SIDES; j++) tri3(g[SEG][j], g[SEG][j + 1], tip);
    };
    // lying on the bed: a stone (lumpy, flattened) or a coral (a brain coral dome, or a low branching clump)
    auto Lying3D = [&](float wx, float wy, float bz, float sz, int seed, int kind) {
        
        float rot = H(seed, 1, 2) * 6.2831853f;
        if (kind == 5) { Blob(wx, wy, bz - 3, sz * 0.5f, sz * 0.4f, sz * 0.28f, rot, seed, H(seed, 3, 4) < 0.6f ? 4 : 5); return; }
        int cell = (int)(H(seed, 5, 6) * 4.0f) & 3;
        float pick = H(seed, 7, 8);
        // 7.34: a real reef's corals - table corals (a broad, thin, slightly cupped plate with a wavy rim on a short stalk,
        //  in tiers), brain corals (wide low domes), branching staghorn (branches forking twice)
        if (pick < 0.35f) {
            int tiers = 1 + (int)(H(seed, 21, 22) * 2.2f);
            Tube(wx, wy, bz - 2, 0, 0, 1, sz * 0.25f, sz * 0.09f, sz * 0.06f, 0, cell);
            for (int t = 0; t < tiers; t++) {
                float R = sz * (1.0f - 0.25f * t) * (0.8f + 0.4f * H(seed, t, 23)), zc = bz - 2 + sz * (0.22f + 0.12f * t);
                float ox = (H(seed, t, 24) - 0.5f) * sz * 0.4f * t, oy = (H(seed, t, 25) - 0.5f) * sz * 0.4f * t;
                const int RINGS = 4, SEC = 18; wl::Vtx g[RINGS + 1][SEC + 1];
                for (int i = 0; i <= RINGS; i++) for (int j = 0; j <= SEC; j++) {
                    float rr = R * i / RINGS, a = 6.2831853f * j / SEC + rot, wav = 1.0f + 0.12f * sinf(a * 5 + seed) * (i / (float)RINGS);
                    float z = zc + 0.10f * R * (i / (float)RINGS) * (i / (float)RINGS) + sz * 0.03f * sinf(a * 3 + t);
                    g[i][j] = V3(wx + ox + cosf(a) * rr * wav, wy + oy + sinf(a) * rr * wav, z, -cosf(a) * 0.15f * (i / (float)RINGS), -sinf(a) * 0.15f * (i / (float)RINGS), 1, cell, j / (float)SEC, i / (float)RINGS);
                }
                for (int i = 0; i < RINGS; i++) for (int j = 0; j < SEC; j++) { tri3(g[i][j], g[i][j + 1], g[i + 1][j + 1]); tri3(g[i][j], g[i + 1][j + 1], g[i + 1][j]); }
            }
            return;
        }
        if (pick < 0.62f) { Blob(wx, wy, bz - 2, sz * 0.55f, sz * 0.5f, sz * 0.32f, rot, seed, cell); return; }
        if (pick < 0.85f) {                                                  // (staghorn: a branch forking twice)
            int nb = 4 + (int)(H(seed, 9, 10) * 3);
            for (int b = 0; b < nb; b++) {
                float a = rot + b * 6.2831853f / nb + H(seed, b, 11) * 0.6f, tilt = 0.35f + 0.4f * H(seed, b, 12), L1 = sz * (0.35f + 0.2f * H(seed, b, 13));
                float dx = cosf(a) * tilt, dy = sinf(a) * tilt, dl = sqrtf(dx * dx + dy * dy + 1);
                Tube(wx, wy, bz - 2, dx, dy, 1.0f, L1, sz * 0.06f, sz * 0.045f, 0, cell);
                float ex2 = wx + dx / dl * L1, ey2 = wy + dy / dl * L1, ez2 = bz - 2 + L1 / dl;
                for (int c = 0; c < 2; c++) { float a2 = a + (c ? 0.6f : -0.6f), t2 = tilt * 0.8f;
                    Tube(ex2, ey2, ez2, cosf(a2) * t2, sinf(a2) * t2, 1.0f, L1 * 0.7f, sz * 0.045f, sz * 0.025f, sz * 0.04f, cell); }
            }
            return;
        }
        int nb = 5 + (int)(H(seed, 9, 10) * 4);
        for (int b = 0; b < nb; b++) { float a = rot + b * 6.2831853f / nb + H(seed, b, 11) * 0.5f, tilt = 0.4f + 0.5f * H(seed, b, 12);
            Tube(wx, wy, bz - 2, cosf(a) * tilt, sinf(a) * tilt, 1.0f, sz * (0.35f + 0.25f * H(seed, b, 13)), sz * 0.07f, sz * 0.035f, sz * 0.08f, cell); }
    };
    // standing up: seaweed (bending blades, 3 - 5) or a coral (a tall branching tree / fan)
    auto Upright3D = [&](float wx, float wy, float bz, float ht, float wd, int seed, int kind) {
        
        if (kind == 6) {
            int nb = 3 + (int)(H(seed, 1, 1) * 3), cell = H(seed, 2, 2) < 0.65f ? 6 : 7;
            for (int b = 0; b < nb; b++) {
                float a = H(seed, b, 3) * 6.2831853f, ox = cosf(a) * wd * 0.25f * H(seed, b, 4), oy = sinf(a) * wd * 0.25f * H(seed, b, 4);
                float bh = ht * (0.6f + 0.4f * H(seed, b, 5)), bw = 5.0f + 5.0f * H(seed, b, 6), fa = H(seed, b, 7) * 6.2831853f;
                float fx = cosf(fa), fy = sinf(fa), sx = -fy, sy = fx;              // (blade faces fx,fy; its width along sx,sy)
                const int SEG = 6; wl::Vtx g[SEG + 1][2];
                for (int i = 0; i <= SEG; i++) { float t = i / (float)SEG, sway = sinf(t * 3.0f + b) * 10.0f * t, w2 = bw * (1 - 0.7f * t);
                    float cx = wx + ox + fx * sway, cy = wy + oy + fy * sway, cz = bz - 2 + bh * t;
                    g[i][0] = V3(cx - sx * w2, cy - sy * w2, cz, fx, fy, 0.3f, cell, 0, t); g[i][1] = V3(cx + sx * w2, cy + sy * w2, cz, fx, fy, 0.3f, cell, 1, t); }
                for (int i = 0; i < SEG; i++) { tri3(g[i][0], g[i][1], g[i + 1][1]); tri3(g[i][0], g[i + 1][1], g[i + 1][0]); }
            }
        } else {
            int cell = (int)(H(seed, 5, 6) * 4.0f) & 3, nb = 4 + (int)(H(seed, 9, 10) * 4);
            Tube(wx, wy, bz - 2, 0, 0, 1, ht * 0.35f, wd * 0.08f, wd * 0.06f, 0, cell);   // (the trunk)
            for (int b = 0; b < nb; b++) { float a = b * 6.2831853f / nb + H(seed, b, 11), tilt = 0.5f + 0.5f * H(seed, b, 12);
                Tube(wx, wy, bz - 2 + ht * 0.3f, cosf(a) * tilt, sinf(a) * tilt, 1.0f, ht * (0.45f + 0.3f * H(seed, b, 13)), wd * 0.05f, wd * 0.03f, wd * 0.12f, cell); }
        }
    };

    for (const LifeItem& it : lifeItems) {
        if ((it.x - ex) * (it.x - ex) + (it.y - ey) * (it.y - ey) > range * range) continue;
        if (it.upright) Upright3D(it.x, it.y, it.z, it.a, it.b, it.seed, it.kind); else Lying3D(it.x, it.y, it.z, it.a, it.seed, it.kind);
        if (life3dVerts.size() > 900000) break;                                 // (a safety limit)
    }
}
// 5.46: the 3D sea life's colours (4 x 4 cells of 64): 0-3 coral pink / orange / purple / yellow, 4-5 stone grey / brown,
// 6 seaweed green, 7 kelp olive; 8-15 the fish's skins (u: tail 0 .. head 1, v: back 0 .. belly 1) - clown, blue tang,
// yellow tang, angel, parrot, grouper, barracuda, sardine
static Tex* SeaLife3DTex() {
    auto it = texCache.find("w:life3d2"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int C2 = 64, N = C2 * 4; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    const float base[8][3] = {{196, 178, 140}, {150, 120, 92}, {132, 112, 150}, {120, 160, 150}, {140, 136, 128}, {125, 100, 80}, {70, 120, 64}, {112, 108, 56}};   // (7.34: a real reef's colours - sandy beige, tan brown, dusty purple, sea green; stones; seaweed, kelp)
    for (int cell = 0; cell < 16; cell++) for (int y = 0; y < C2; y++) for (int x = 0; x < C2; x++) {
        float a = (x + 0.5f) / C2, b = (y + 0.5f) / C2, n = WNoise(a * 8 + cell, b * 8, 16, 80 + cell), r, g, bl;
        if (cell < 8) {
            float k = 0.75f + 0.35f * n;
            if (cell < 4) {                                                 // (7.34: coral - fine polyp pores and ridged grooves, as on a real reef)
                float pore = WNoise(a * 48 + cell * 7, b * 48, 48, 90 + cell); float groove = fabsf(sinf((a * 22 + WNoise(a * 4, b * 4, 4, 95) * 3.0f) * 3.14159f));
                k *= (0.78f + 0.3f * groove) * (pore > 0.68f ? 0.72f : 1.0f);
            }
            if (cell >= 6) k *= 0.8f + 0.3f * sinf(b * 30 + n * 4) * 0.5f + 0.15f;                                    // (seaweed veins)
            r = base[cell][0] * k; g = base[cell][1] * k; bl = base[cell][2] * k;
        } else {
            int sp = cell - 8; float belly = std::max(0.0f, std::min(1.0f, (b - 0.35f) * 2.5f));
            switch (sp) {
                case 0: { bool white = fabsf(a - 0.78f) < 0.05f || fabsf(a - 0.5f) < 0.06f || fabsf(a - 0.22f) < 0.04f; r = white ? 245 : 250; g = white ? 245 : 120; bl = white ? 245 : 30; } break;
                case 1: r = 30; g = 80 + 40 * n; bl = 220; if (a < 0.12f) { r = 250; g = 210; bl = 40; } break;
                case 2: r = 250; g = 215 + 30 * n; bl = 30; break;
                case 3: { bool st = fmodf(a * 5.0f, 1.0f) < 0.35f; r = st ? 30 : 240; g = st ? 30 : 220; bl = st ? 40 : 120; } break;
                case 4: r = 40 + 60 * n; g = 190 + 40 * n; bl = 170; break;
                case 5: { bool sp2 = WNoise(a * 14, b * 14, 14, 70) > 0.6f; r = sp2 ? 70 : 120; g = sp2 ? 55 : 95; bl = sp2 ? 40 : 70; } break;
                case 6: r = 190 + 40 * n; g = 200 + 40 * n; bl = 210 + 40 * n; break;
                default: r = 200 + 50 * n; g = 210 + 40 * n; bl = 230; break;
            }
            float dk = 1.0f - 0.35f * (1 - belly); r = r * dk + 60 * belly * 0.3f; g = g * dk + 60 * belly * 0.3f; bl = bl * dk + 60 * belly * 0.3f;   // (darker back, lighter belly)
            if (a > 0.86f && a < 0.9f && fabsf(b - 0.4f) < 0.06f) { r = 15; g = 15; bl = 15; }                                                         // (the eye)
        }
        im.px[(size_t)((cell / 4) * C2 + y) * N + (cell % 4) * C2 + x] = 0xFF000000u | (uint32_t)std::min(255.0f, std::max(0.0f, r)) << 16 | (uint32_t)std::min(255.0f, std::max(0.0f, g)) << 8 | (uint32_t)std::min(255.0f, std::max(0.0f, bl));
    }
    MakeGhost("w:life3dg", im);
    return Upload("w:life3d2", im);
}
static void DrawSeaLife(IDirect3DDevice9* d, bool ghost = false) {
    if (lifeVerts.empty() && fishSchools.empty() && lifeItems.empty()) return;
    Tex* t = SeaLifeTex(); if (!t) return;
    if (ghost) { SeaLife3DTex(); t = GhostTex("w:life2g"); if (!t) return; }
    DWORD at, ab, lt, cm; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_LIGHTING, &lt); d->GetRenderState(D3DRS_CULLMODE, &cm);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DWORD zwG = TRUE;
    if (ghost) {                                                       // (6.27: pressed flat onto the sea's surface, faint)
        d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        d->GetRenderState(D3DRS_ZWRITEENABLE, &zwG); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        D3DMATRIX W = {}; W._11 = W._22 = W._44 = 1; W._33 = 0; W._43 = seaLevel + waterLap + 6.5f; d->SetTransform(D3DTS_WORLD, &W);
    }
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetTexture(0, t->t); d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    if (!lifeVerts.empty()) {
        if (KeptReady(lifeVB, d, lifeVerts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1)) KeptDraw(d, lifeVB, sizeof(wl::Vtx));
        else for (size_t i = 0; i < lifeVerts.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (lifeVerts.size() - i) / 3), &lifeVerts[i], sizeof(wl::Vtx));
    }
    // 5.46: corals, stones and seaweed in 3D - no cut-out, their own colours
    Tex* t3 = SeaLife3DTex();
    if (t3) {
        d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetTexture(0, t3->t);
        if (ghost) { Tex* g3 = GhostTex("w:life3dg"); if (g3) d->SetTexture(0, g3->t); }
        // (5.48: the shapes within 6000 units of the eye, made again when it has moved 1500 units)
        static float lmx = 1e9f, lmy = 1e9f; static uint32_t lmGen = 0xFFFFFFFFu; static size_t lmItems = 0;
        if (C == &ctxMain && (lmGen != bedGen || lmItems != lifeItems.size() || (lastEx - lmx) * (lastEx - lmx) + (lastEy - lmy) * (lastEy - lmy) > 1500.0f * 1500.0f)) {
            LifeMeshes(lastEx, lastEy, 6000.0f); lmx = lastEx; lmy = lastEy; lmGen = bedGen; lmItems = lifeItems.size();
            KeptRelease(life3dVB);
        }
        if (!life3dVerts.empty()) {
            if (KeptReady(life3dVB, d, life3dVerts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1)) KeptDraw(d, life3dVB, sizeof(wl::Vtx));
            else for (size_t i = 0; i < life3dVerts.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (life3dVerts.size() - i) / 3), &life3dVerts[i], sizeof(wl::Vtx));
        }
    }
    { static DWORD lastL = 0; DWORD nw = GetTickCount(); if (nw - lastL > 10000) { lastL = nw; Diag("GPU world: sea life drawn - %u flat, %u 3D triangles (%s), %u schools", (unsigned)(lifeVerts.size() / 3), (unsigned)(life3dVerts.size() / 3), life3dVB.vb ? "on the card" : "from memory", (unsigned)fishSchools.size()); } }   // (3D: of the shapes near the eye)
    // the fish: each school swims round its spot, each fish a little apart, wiggling (near the eye only)
    if (!fishSchools.empty()) {
        float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
        static std::vector<wl::Vtx> fv; static AnimClock fishClk; static size_t fishN = (size_t)-1;
        bool fishDue = AnimDue(fishClk) || fishN != fishSchools.size(); fishN = fishSchools.size();
        if (fishDue) fv.clear();
        if (fishDue) for (const FishSchool& fs : fishSchools) {
            if ((fs.x - lastEx) * (fs.x - lastEx) + (fs.y - lastEy) * (fs.y - lastEy) > 6000.0f * 6000.0f) continue;
            if (!InView(fs.x, fs.y, fs.z, fs.r + 80)) continue;                  // (7.38: only the schools in view swim)
            for (int i = 0; i < fs.n; i++) {
                float ang = fs.ph + tsec * fs.sp + i * 0.32f, rr = fs.r * (0.8f + 0.2f * sinf(i * 1.7f + tsec * 0.6f));
                float fx = fs.x + cosf(ang) * rr, fy = fs.y + sinf(ang) * rr, fz = fs.z + 6.0f * sinf(i * 2.1f + tsec);
                float hd = ang + (fs.sp > 0 ? 1.5707963f : -1.5707963f) + 0.15f * sinf(tsec * 6 + i);   // (swimming along the circle)
                // (5.44: the school's kind and its size; 5.46: a 3D body - rings along its length, its width and height by kind,
                //  the tail swinging as it swims - and an upright tail fin)
                const float lenK[9] = {22, 16, 24, 26, 26, 38, 62, 72, 12};
                const float hgtK[9] = {0.22f, 0.24f, 0.34f, 0.36f, 0.5f, 0.26f, 0.28f, 0.11f, 0.15f}, widK[9] = {0.11f, 0.13f, 0.1f, 0.09f, 0.08f, 0.14f, 0.18f, 0.08f, 0.07f};
                int kd = fs.kind < 0 ? 0 : fs.kind; float L2 = lenK[kd] * (0.9f + 0.2f * (0.5f + 0.5f * sinf(i * 3.7f))), cx3 = cosf(hd), sy3 = sinf(hd);
                int cell = kd == 0 ? 15 : 7 + kd; float cu0 = (cell % 4) * 0.25f + 0.01f, cv0 = (cell / 4) * 0.25f + 0.01f;
                const int RINGS = 7, SIDES = 8; wl::Vtx g[RINGS + 1][SIDES + 1];
                float tw = tsec * 9.0f + i * 1.3f;
                for (int r2 = 0; r2 <= RINGS; r2++) {
                    float t = r2 / (float)RINGS;                                              // (0 tail .. 1 head)
                    float prof = powf(std::max(0.0f, sinf(3.14159265f * (0.08f + 0.92f * t))), 0.7f) * (t < 0.15f ? 0.35f + 4.3f * t : 1.0f);
                    float hh = L2 * hgtK[kd] * 0.5f * prof, ww = L2 * widK[kd] * 0.5f * prof;
                    float along = (t - 0.5f) * L2, side = sinf(tw - t * 3.0f) * L2 * 0.08f * (1 - t) * (1 - t);   // (the swing)
                    float px0 = fx + cx3 * along - sy3 * side, py0 = fy + sy3 * along + cx3 * side;
                    for (int j2 = 0; j2 <= SIDES; j2++) {
                        float a = 6.2831853f * j2 / SIDES, ca = cosf(a), sa = sinf(a);     // (a: 0 up)
                        float lx = sa * ww, lz = ca * hh;
                        wl::Vtx q(px0 - sy3 * lx, py0 + cx3 * lx, fz + lz, cu0 + 0.23f * t, cv0 + 0.23f * (0.5f - 0.5f * ca));
                        q.nx = -sy3 * sa; q.ny = cx3 * sa; q.nz = ca; g[r2][j2] = q;
                    }
                }
                for (int r2 = 0; r2 < RINGS; r2++) for (int j2 = 0; j2 < SIDES; j2++) {
                    fv.push_back(g[r2][j2]); fv.push_back(g[r2 + 1][j2]); fv.push_back(g[r2 + 1][j2 + 1]);
                    fv.push_back(g[r2][j2]); fv.push_back(g[r2 + 1][j2 + 1]); fv.push_back(g[r2][j2 + 1]);
                }
                {   // the tail fin: upright, a forked triangle pair at the tail ring
                    float side = sinf(tw) * L2 * 0.12f, bx0 = fx - cx3 * L2 * 0.5f - sy3 * side, by0 = fy - sy3 * L2 * 0.5f + cx3 * side;
                    float ex2 = bx0 - cx3 * L2 * 0.22f - sy3 * side * 0.6f, ey2 = by0 - sy3 * L2 * 0.22f + cx3 * side * 0.6f, fh = L2 * hgtK[kd] * 0.55f;
                    wl::Vtx a(bx0, by0, fz, cu0 + 0.01f, cv0 + 0.1f), b(ex2, ey2, fz + fh, cu0, cv0), c(ex2, ey2, fz - fh, cu0, cv0 + 0.2f), m2(ex2 + cx3 * L2 * 0.08f, ey2 + sy3 * L2 * 0.08f, fz, cu0 + 0.02f, cv0 + 0.1f);
                    for (wl::Vtx* q : {&a, &b, &c, &m2}) { q->nx = -sy3; q->ny = cx3; q->nz = 0; }
                    fv.push_back(a); fv.push_back(b); fv.push_back(m2); fv.push_back(a); fv.push_back(m2); fv.push_back(c);
                }
            }
        }
        { static DynVB kf2[2]; static uint32_t fver = 0; if (fishDue) fver++; DrawKept(d, kf2[C == &ctxMain ? 0 : 1], fv, fver, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); }   // (7.42)
    }
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, at); d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_LIGHTING, lt); d->SetRenderState(D3DRS_CULLMODE, cm);
    if (ghost) { D3DMATRIX I = {}; I._11 = I._22 = I._33 = I._44 = 1; d->SetTransform(D3DTS_WORLD, &I); d->SetRenderState(D3DRS_ZWRITEENABLE, zwG); }
}
static IDirect3DVertexBuffer9* bedVB = nullptr; static IDirect3DDevice9* bedVBDev = nullptr; static uint32_t bedVBGen = 0; static size_t bedVBN = 0;
static void BedReleaseVB() { if (bedVB && (bedVBDev == texDev || !texDev)) { GWREL(bedVB); } if (bedVBDev == texDev || !texDev) { bedVB = nullptr; bedVBDev = nullptr; } KeptRelease(foamVB); KeptRelease(skinVB); KeptRelease(lifeVB); KeptRelease(life3dVB); KeptRelease(waterVB); KeptRelease(tintVB); KeptRelease(rtxSeaVB); KeptRelease(rtxCapsVB); KeptRelease(rtxUnderVB); KeptRelease(islandVB); KeptRelease(beachVB); KeptRelease(reefVB); }
IDirect3DDevice9* BedVBDev() { return bedVB ? bedVBDev : nullptr; }
int BedVBRefs(IDirect3DDevice9* d) { return (bedVB && bedVBDev == d ? 1 : 0) + (foamVB.vb && foamVB.dev == d ? 1 : 0) + (skinVB.vb && skinVB.dev == d ? 1 : 0) + (lifeVB.vb && lifeVB.dev == d ? 1 : 0) + (life3dVB.vb && life3dVB.dev == d ? 1 : 0) + (waterVB.vb && waterVB.dev == d ? 1 : 0) + (tintVB.vb && tintVB.dev == d ? 1 : 0) + (rtxSeaVB.vb && rtxSeaVB.dev == d ? 1 : 0) + (rtxCapsVB.vb && rtxCapsVB.dev == d ? 1 : 0) + (rtxUnderVB.vb && rtxUnderVB.dev == d ? 1 : 0) + (islandVB.vb && islandVB.dev == d ? 1 : 0) + (beachVB.vb && beachVB.dev == d ? 1 : 0) + (reefVB.vb && reefVB.dev == d ? 1 : 0); }
#include <d3dcompiler.h>
static wl::Mat lastV, lastP;                                            // (the camera of the last world draw)
// ---------------------------------------------------------------- 7.04: the water, one surface with its own look
// The whole of a map's water - sea, bays, lakes, rivers - is one surface made once and kept on the graphics card, seen
// all at once (no near ring, far blocks or depth bands any more: 7.04 removed those older water drawings). Its colour
// goes with the depth under it and with the distance from the eye: a dark, see-through teal in the shallows, a darker
// ocean blue where it is deep or far off, more solid at a low angle (as real water), fading softly at the shore.
//  - Direct3D 9: a water shader (Shader Model 3) does it per pixel: depth and distance colour, the angle, a soft
//    shore, slowly moving shading and a faint play of light in the shallows - no reflections, no waves.
//  - RTX: RTX Remix lights the water itself (it takes no shaders): the same colours from one picture, by depth and
//    distance per corner (the distances brought up to date when you have moved 300 units).
static const float OW_SHAL[4] = {0.14f, 0.42f, 0.52f, 0.50f}, OW_DEEP[4] = {0.04f, 0.14f, 0.30f, 0.90f};   // (7.15: bluer, as shader-pack water)
static const float OW_SEEN_S[3] = {0.22f, 0.55f, 0.66f}, OW_SEEN_D[3] = {0.07f, 0.22f, 0.40f};   // (7.13: the water as it looks, solid)
// 7.17: RTX Remix's real water: the one surface see-through, as RTX Remix's own translucent water material (refraction,
//  the sky and shore reflected at a low angle, clear looking down, the colour deepening with the water's depth) - the
//  material given by a mod keyed to this picture (rtx-remix\mods\MM6DX9Water: written when the game starts, read by
//  RTX Remix when it starts - the first time, start the game once more). Colour by depth; never solid.
static Tex* WaterGradTexT() {
    auto it = texCache.find("w:gradT3"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = im.h = 64; im.px.resize(64 * 64);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        float t = (y + 0.5f) / 64, kk = std::min(1.0f, t * 1.1f);
        float c[4]; for (int i = 0; i < 4; i++) c[i] = OW_SHAL[i] + (OW_DEEP[i] - OW_SHAL[i]) * kk;
        c[3] = std::max(c[3], 0.88f);                                         // (7.26: a little less see-through)                                         // (7.18: coloured from the first step into it)
        im.px[(size_t)y * 64 + x] = (uint32_t)(c[3] * 255) << 24 | (uint32_t)(c[0] * 255) << 16 | (uint32_t)(c[1] * 255) << 8 | (uint32_t)(c[2] * 255);
    }
    RemixWaterMod(XXH3_64bits(im.px.data(), im.px.size() * 4));
    return Upload("w:gradT3", im);
}
static bool DeepOnly() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "RtxWaterFloorDeepOnly", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return v != 0; }   // (7.29: 7.28's "only under deep water" - off)
static bool RtxWaterSolid() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "RtxWaterSolid", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return v != 0; }
static float WaveRange() { static float v = -1; if (v < 0) v = (float)std::max(2000, std::min(30000, (int)GetPrivateProfileIntA("Display", "WaterWaveRange", 9000, (ExeDirPath() + "MM6_DX9.ini").c_str()))); return v; }
static Tex* WaterGradTex() {                                             // u: distance, v: depth - the RTX colours
    // 7.16: RTX Remix - the water solid everywhere, its colour by depth only (the shore's shallows a lighter, sandy
    //  turquoise, the deep blue). See-through, RTX Remix showed the near water as clear glass - only the sea bed was
    //  seen near you, the water itself only far off: the whole surface was not there. Solid, every part of it is.
    auto it = texCache.find("w:grad5"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    wl::Image im; im.w = im.h = 64; im.px.resize(64 * 64);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        float t = (y + 0.5f) / 64, kk = std::min(1.0f, t * 1.1f), sh = std::max(0.0f, 1.0f - t / 0.06f);
        float c[3]; for (int i = 0; i < 3; i++) c[i] = OW_SEEN_S[i] + (OW_SEEN_D[i] - OW_SEEN_S[i]) * kk;
        const float shore[3] = {0.40f, 0.68f, 0.70f}; for (int i = 0; i < 3; i++) c[i] += (shore[i] - c[i]) * sh * 0.7f;
        im.px[(size_t)y * 64 + x] = 0xFF000000u | (uint32_t)(c[0] * 255) << 16 | (uint32_t)(c[1] * 255) << 8 | (uint32_t)(c[2] * 255);
    }
    return Upload("w:grad5", im);
}
static const char* OW_VS =
    "row_major float4x4 WVP : register(c0); float4 eye : register(c4);\n"
    "struct I { float3 p : POSITION; float3 n : NORMAL; float4 c : COLOR0; float2 uv : TEXCOORD0; };\n"
    "struct O { float4 p : POSITION; float2 uv : TEXCOORD0; float4 w : TEXCOORD1; float3 vd : TEXCOORD2; float3 n : TEXCOORD3; };\n"
    "O main(I i) { O o; o.p = mul(float4(i.p, 1), WVP); o.uv = i.uv; float3 dv = i.p - eye.xyz;\n"
    "  o.w = float4(i.p.xy, i.c.r, length(dv)); o.vd = dv; o.n = i.n; return o; }\n";
static const char* OW_PS =
    "sampler s : register(s0); float4 tm : register(c1); float4 shal : register(c2); float4 deep : register(c3);\n"
    "float4 main(float2 uv : TEXCOORD0, float4 w : TEXCOORD1, float3 vd : TEXCOORD2, float3 nv : TEXCOORD3) : COLOR {\n"
    "  float t = saturate(w.z * 1.1); float df = saturate(w.w / 14000.0);\n"
    "  float3 v = normalize(vd);\n"
    "  float n1 = tex2D(s, uv * 6.0 + tm.x * float2(0.030, 0.018)).g; float n2 = tex2D(s, uv * 9.0 - tm.x * float2(0.021, 0.033)).g;\n"
    "  float nf = 1.0 - smoothstep(3000.0, 9000.0, w.w);\n"
    "  float3 N = normalize(nv + float3(n1 - 0.62, n2 - 0.62, 0.0) * 0.3 * nf);\n"
    "  float k = saturate(t * 1.1 + df * 0.15);\n"
    "  float3 col = lerp(shal.rgb, deep.rgb, k);\n"
    "  float sf = smoothstep(1700.0, 4200.0, w.w);\n"
    "  col = lerp(col, lerp(float3(0.22, 0.55, 0.66), float3(0.07, 0.22, 0.40), t), sf * 0.85);\n"
    "  float diff = 0.62 + 0.38 * saturate(dot(N, normalize(float3(0.35, 0.45, 0.82))));\n"
    "  col *= diff;\n"
    "  float fres = 0.03 + 0.97 * pow(1.0 - saturate(dot(-v, N)), 5.0);\n"
    "  float3 sky = lerp(float3(0.78, 0.86, 0.94), float3(0.45, 0.62, 0.84), saturate(N.z * 1.2 - 0.2));\n"
    "  col = lerp(col, sky, fres * 0.55);\n"
    "  float3 h = normalize(normalize(float3(0.35, 0.45, 0.82)) - v);\n"
    "  col += pow(saturate(dot(N, h)), 160.0) * 0.45;\n"
    "  float a = lerp(shal.a, deep.a, k); a = saturate(a + fres * 0.5);\n"
    "  a *= saturate(w.z * 14.0 + 0.30);\n"
    "  a = lerp(a, 1.0, sf);\n"
    "  return float4(col, a); }\n";
static bool OwCompile(const char* src, const char* prof, std::vector<char>& out) {
    static HMODULE dc = nullptr;
    if (!dc) dc = LoadLibraryA("d3dcompiler_47.dll");
    if (!dc) dc = LoadLibraryA("d3dcompiler_43.dll");
    typedef HRESULT(WINAPI * Comp_t)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
    Comp_t f = dc ? (Comp_t)GetProcAddress(dc, "D3DCompile") : nullptr;
    if (!f) return false;
    ID3DBlob *code = nullptr, *err = nullptr;
    HRESULT hr = f(src, strlen(src), "mm6dx9water", nullptr, nullptr, "main", prof, 0, 0, &code, &err);
    if (FAILED(hr) || !code) { Diag("Water shader %s did not compile: %s", prof, err ? (const char*)err->GetBufferPointer() : "?"); if (err) err->Release(); if (code) code->Release(); return false; }
    out.assign((const char*)code->GetBufferPointer(), (const char*)code->GetBufferPointer() + code->GetBufferSize());
    code->Release(); if (err) err->Release();
    return true;
}
// 7.14: the water moves. Over the one water surface (its depth colours as they are) two layers of soft, light
//  ripple lines - the play of light on moving water - drift across it in different directions and speeds, so the
//  whole surface, near and far, lakes, rivers and the sea, is alive. Moved by the texture's own transform each frame
//  (the triangles stay as they are: nothing rebuilt, RTX Remix keeps its geometry). No reflections, no particles.
//  [Display] WaterMotion = 0 for still water.
static bool WaterMotionOn() { static int v = -1; if (v < 0) v = GetPrivateProfileIntA("Display", "WaterMotion", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0; return v != 0; }
static Tex* WaterRippleTex() {
    auto it = texCache.find("w:rip1"); if (it != texCache.end()) return it->second.ok ? &it->second : nullptr;
    const int N = 256; wl::Image im; im.w = im.h = N; im.px.resize((size_t)N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float u = x / (float)N, v = y / (float)N;
        float wu = u + 0.12f * (pt::bk::Fbm(u, v, 3, 3, 201, 3) - 0.5f), wv = v + 0.12f * (pt::bk::Fbm(u, v, 3, 3, 202, 3) - 0.5f);
        wu -= floorf(wu); wv -= floorf(wv);
        float h = pt::bk::Fbm(wu, wv, 5, 5, 203, 3);
        float line = 1.0f - fabsf(h * 2 - 1); line = pt::bk::Smooth(0.80f, 0.97f, line);   // (thin bright lines, as light on ripples)
        float soft = pt::bk::Fbm(u, v, 4, 4, 204, 2);
        float a = line * (0.55f + 0.45f * soft);
        im.px[(size_t)y * N + x] = (uint32_t)(a * 90) << 24 | 0xC8F0EEu;
    }
    return Upload("w:rip1", im);
}
// 7.46: these keep vertex buffers made for one device; with the small copy of the world drawn on the private device
//  every 2 seconds they were all made again each time (the waves, the far water, the bell buoy) - now one set a device
template <int SLOT> static void DrawWaterMotionT(IDirect3DDevice9* d, const std::vector<BedV>& base);
static void DrawWaterMotion(IDirect3DDevice9* d, const std::vector<BedV>& base) { if (C == &ctxMain) DrawWaterMotionT<0>(d, base); else DrawWaterMotionT<1>(d, base); }
template <int SLOT> static void DrawWaterMotionT(IDirect3DDevice9* d, const std::vector<BedV>& base) {
    if (!WaterMotionOn() || base.empty()) return;
    Tex* rt = WaterRippleTex(); if (!rt || !rt->t) return;
    static std::vector<BedV> ov; static uint32_t ovGen = 0xFFFFFFFFu; static size_t ovN = 0; static KeptVB ovVB; static IDirect3DDevice9* ovDev = nullptr;
    if (ovGen != bedGen || ovN != base.size() || ovDev != d) {
        ovGen = bedGen; ovN = base.size(); ovDev = d; KeptRelease(ovVB); ov = base;
        for (BedV& q : ov) { q.z += 2.0f; q.u = q.x / 1400.0f; q.v = -q.y / 1400.0f; q.c = 0xFFFFFFFFu; q.nx = 0; q.ny = 0; q.nz = 1; }
        ovVB.gen = 0xFFFFFFFFu;
    }
    double ts = (double)(GetTickCount() % 3600000u) / 1000.0;
    DWORD ab, sb, db, zw2, ttf;
    d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw2);
    d->GetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, &ttf);
    d->SetVertexShader(NULL); d->SetPixelShader(NULL);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    d->SetTexture(0, rt->t);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    bool kept = KeptReady(ovVB, d, ov, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    for (int layer = 0; layer < 2; layer++) {
        // layer 0: large, drifting one way; layer 1: finer, turned, drifting another way and a little faster
        float sc = layer ? 1.6f : 1.0f, an = layer ? 0.9f : 0.0f, ca = cosf(an) * sc, sa = sinf(an) * sc;
        float du = (float)fmod(ts * (layer ? -0.021 : 0.016), 1.0), dv = (float)fmod(ts * (layer ? 0.017 : 0.011), 1.0);
        D3DMATRIX T = {}; T._11 = ca; T._12 = sa; T._21 = -sa; T._22 = ca; T._31 = du; T._32 = dv; T._33 = 1; T._44 = 1;
        d->SetTransform(D3DTS_TEXTURE0, &T);
        if (kept) KeptDraw(d, ovVB, sizeof(BedV));
        else for (size_t i = 0; i < ov.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (ov.size() - i) / 3), &ov[i], sizeof(BedV));
    }
    D3DMATRIX I2 = {}; I2._11 = I2._22 = I2._33 = I2._44 = 1; d->SetTransform(D3DTS_TEXTURE0, &I2);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, ttf);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_SRCBLEND, sb); d->SetRenderState(D3DRS_DESTBLEND, db); d->SetRenderState(D3DRS_ZWRITEENABLE, zw2);
}
// 7.15: real waves (as in shader-pack water): near the eye the water is a fine mesh moving with rolling waves - five
//  wind waves of different lengths and directions added together, each travelling at the speed a real wave of its
//  length does - so its surface rises and falls, and is lit by its slopes: the waves show by their light and shade
//  (and in RTX Remix by its own light, reflections of the sky and refraction off them). Calm at the shore (in the
//  shallowest water), fading to the flat surface 3400 - 4400 units off, so it meets the far water without a seam.
//  [Display] WaterWaves = 0 for flat water; WaterWaveHeight = 100 (percent).
static bool WaterWavesOn() { return DxIni("WaterWaves", 1) != 0; }
static float WaterWaveScale() { static float v = -1; if (v < 0) v = std::max(0, std::min(400, (int)GetPrivateProfileIntA("Display", "WaterWaveHeight", 100, (ExeDirPath() + "MM6_DX9.ini").c_str()))) / 100.0f; return v; }
static inline void SeaWave(float x, float y, float ts, float& h, float& gx, float& gy) {
    static const float A[5] = {4.5f, 3.0f, 1.8f, 0.0f, 0.0f}, L[5] = {1400, 980, 700, 340, 250},   // (7.21: long, low swells only - smooth, no shimmer)
                        D[5] = {0.35f, 1.10f, -0.45f, 2.20f, 0.85f}, P[5] = {0, 1.7f, 3.1f, 4.4f, 5.6f};
    h = 0; gx = 0; gy = 0;
    for (int i = 0; i < 5; i++) {
        if (A[i] == 0.0f) continue;
        float k = 6.2831853f / L[i], c = 26.0f * sqrtf(L[i] / 400.0f), dx = cosf(D[i]), dy = sinf(D[i]);
        float ph = k * (dx * x + dy * y) - k * c * ts + P[i];
        float sn = sinf(ph), cs = cosf(ph);
        float sh = (sn * 0.5f + 0.5f); sh = sh * sh * 2.0f - 0.75f;              // (sharper crests, wider troughs)
        h += A[i] * sh;
        float dsh = 2.0f * (sn * 0.5f + 0.5f) * cs;                       // d(sh)/d(ph)
        gx += A[i] * dsh * k * dx; gy += A[i] * dsh * k * dy;
    }
}
// the near water tris made fine and moving: out = triangles (BedV), colour / uv as the caller wants
static void BuildWaves(const std::vector<BedV>& src, float ex, float ey, float ez, bool rtx, std::vector<BedV>& out) {
    struct WT { double t0; WT() : t0(perf::on ? perf::Now() : 0) {} ~WT() { if (perf::on) perf::secMs[perf::S_WAVES] += perf::Now() - t0; } } wt;
    out.clear(); (void)WaveRange();                                     // (its setting read here, before the worker threads)
    // 7.55: RTX Remix - each source triangle in 5 x 5 small ones (was 8 x 8): the moving water is the largest geometry
    //  that changes every update, and RTX Remix builds its ray tracing data for all of it each time; 25 instead of 64
    //  triangles still put 7 points along the shortest swell (700 units) - the same smooth waves, 60% less to rebuild
    const int N = rtx ? 5 : 8; float ts = (float)((double)(GetTickCount() % 3600000u) / 1000.0), amp = WaterWaveScale();
    // 7.49: the waves made on all the processor's cores - the triangles in view listed first, then each one's 64 small
    //  triangles written straight into its own place in the list (the same waves, in the same order)
    static std::vector<uint32_t> vis; vis.clear();
    for (size_t i = 0; i + 2 < src.size(); i += 3) {
        const BedV &A = src[i], &B = src[i + 1], &C = src[i + 2];
        { float mx = (A.x + B.x + C.x) / 3, my = (A.y + B.y + C.y) / 3, mz = (A.z + B.z + C.z) / 3, rr2 = std::max(fabsf(A.x - mx), std::max(fabsf(B.x - mx), fabsf(C.x - mx))) + std::max(fabsf(A.y - my), std::max(fabsf(B.y - my), fabsf(C.y - my)));
          if (!InView(mx, my, mz, rr2 + 30)) continue; }                     // (7.38: only the waves in view are moved and made)
        vis.push_back((uint32_t)i);
    }
    const size_t PER = (size_t)N * N * 3;                               // (N x N small triangles a source triangle)
    out.resize(vis.size() * PER);
    const int JOBS = (int)std::min<size_t>(64, vis.size());
    auto job = [&](int jb) {
      std::vector<BedV> g((N + 1) * (N + 2) / 2);
      for (size_t vi = vis.size() * jb / JOBS; vi < vis.size() * (jb + 1) / JOBS; vi++) {
        size_t i = vis[vi]; BedV* o = &out[vi * PER];
        const BedV &A = src[i], &B = src[i + 1], &C = src[i + 2];
        float dA = ((A.c >> 16) & 255) * (900.0f / 255), dB = ((B.c >> 16) & 255) * (900.0f / 255), dC = ((C.c >> 16) & 255) * (900.0f / 255);
        int gi = 0;
        for (int a = 0; a <= N; a++) for (int b = 0; a + b <= N; b++) {
            float u = a / (float)N, v = b / (float)N, w0 = 1 - u - v;
            BedV q; q.x = A.x * w0 + B.x * u + C.x * v; q.y = A.y * w0 + B.y * u + C.y * v; q.z = A.z * w0 + B.z * u + C.z * v;
            float dep = dA * w0 + dB * u + dC * v;
            float rx = q.x - ex, ry = q.y - ey, rr = sqrtf(rx * rx + ry * ry);
            float fade = 1.0f - std::max(0.0f, std::min(1.0f, (rr - (WaveRange() - 2700.0f)) / 1000.0f)); fade = fade * fade * (3 - 2 * fade);
            float calm = std::max(0.0f, std::min(1.0f, dep / 70.0f));           // (calm in the shallows at the shore)
            float f = fade * calm * amp, h, gx, gy; SeaWave(q.x, q.y, ts, h, gx, gy);
            q.z += h * f; gx *= f; gy *= f;
            float nl = 1.0f / sqrtf(gx * gx + gy * gy + 1); q.nx = -gx * nl; q.ny = -gy * nl; q.nz = nl;
            if (rtx) {
                float d3 = sqrtf(rx * rx + ry * ry + (q.z - ez) * (q.z - ez));
                q.c = 0xFFFFFFFFu; q.u = std::max(0.008f, std::min(0.992f, d3 / 14000.0f)); q.v = std::max(0.008f, std::min(0.992f, dep / 900.0f));
            } else {
                int dc = std::max(0, std::min(255, (int)(dep / 900.0f * 255))); q.c = D3DCOLOR_ARGB(255, dc, 0, 0);
                q.u = A.u * w0 + B.u * u + C.u * v; q.v = A.v * w0 + B.v * u + C.v * v;
            }
            g[gi++] = q;
        }
        auto id = [&](int a, int b) { return a * (N + 1) - a * (a - 1) / 2 + b; };   // (row a has N + 1 - a points)
        for (int a = 0; a < N; a++) for (int b = 0; a + b < N; b++) {
            *o++ = g[id(a, b)]; *o++ = g[id(a + 1, b)]; *o++ = g[id(a, b + 1)];
            if (a + b + 1 < N) { *o++ = g[id(a + 1, b)]; *o++ = g[id(a + 1, b + 1)]; *o++ = g[id(a, b + 1)]; }
        }
      }
    };
    if (JOBS > 0) sky::ParallelRows(JOBS, job);
}
template <int SLOT> static void DrawOneWaterT(IDirect3DDevice9* d, float ex, float ey, float ez);
static void DrawOneWater(IDirect3DDevice9* d, float ex, float ey, float ez) { if (C == &ctxMain) DrawOneWaterT<0>(d, ex, ey, ez); else DrawOneWaterT<1>(d, ex, ey, ez); }
template <int SLOT> static void DrawOneWaterT(IDirect3DDevice9* d, float ex, float ey, float ez) {
    if (waterTris.empty()) return;
    const bool haveDep = waterDepth.size() == waterTris.size();
    static std::vector<BedV> base; static uint32_t baseGen = 0xFFFFFFFFu; static size_t baseN = 0; static KeptVB baseVB;
    if (baseGen != bedGen || baseN != waterTris.size()) {
        baseGen = bedGen; baseN = waterTris.size(); base.clear(); KeptRelease(baseVB);
        for (size_t i = 0; i + 2 < waterTris.size(); i += 3)
            for (int k = 0; k < 3; k++) {
                const wl::Vtx& q = waterTris[i + k];
                float dep = haveDep ? waterDepth[i + k] : 200.0f; int dc = std::max(0, std::min(255, (int)(dep / 900.0f * 255)));
                base.push_back(BedV{q.x, q.y, q.z, 0, 0, 1, D3DCOLOR_ARGB(255, dc, 0, 0), q.x / 4096.0f, -q.y / 4096.0f});
            }
        // 7.05: the open sea goes on past the map's edge, out to the horizon - wherever a side of the map is mostly
        //  sea, the water carries on beyond it (deep, at the sea's own level) 220000 units out from the middle, so the
        //  ocean is seen however far off it is (lakes and rivers inside the map are seen from anywhere already: the
        //  whole surface is drawn every frame, with no distance limit)
        {
            const float MX0 = -32768, MX1 = 32256, MY0 = -32256, MY1 = 32768, R = 220000, ST = 8192;
            int cnt[4] = {0, 0, 0, 0}; double lev[4] = {0, 0, 0, 0};          // left, right, bottom, top
            for (const wl::Vtx& q : waterTris) {
                if (q.x <= MX0 + 1) { cnt[0]++; lev[0] += q.z; }
                if (q.x >= MX1 - 1) { cnt[1]++; lev[1] += q.z; }
                if (q.y <= MY0 + 1) { cnt[2]++; lev[2] += q.z; }
                if (q.y >= MY1 - 1) { cnt[3]++; lev[3] += q.z; }
            }
            bool sea[4]; float sl[4]; int nSea = 0; double all = 0;
            for (int i = 0; i < 4; i++) { sea[i] = cnt[i] >= (int)(127 * 3 * 0.4f); sl[i] = cnt[i] ? (float)(lev[i] / cnt[i]) : 0; if (sea[i]) { nSea++; all += sl[i]; } }
            size_t before = base.size();
            auto rect = [&](float x0, float y0, float x1, float y1, float z) {
                for (float y = y0; y < y1; y += ST) for (float x = x0; x < x1; x += ST) {
                    float xa = x, xb = std::min(x1, x + ST), ya = y, yb = std::min(y1, y + ST);
                    BedV a{xa, ya, z, 0, 0, 1, D3DCOLOR_ARGB(255, 255, 0, 0), xa / 4096.0f, -ya / 4096.0f}, b{xb, ya, z, 0, 0, 1, D3DCOLOR_ARGB(255, 255, 0, 0), xb / 4096.0f, -ya / 4096.0f},
                         c{xb, yb, z, 0, 0, 1, D3DCOLOR_ARGB(255, 255, 0, 0), xb / 4096.0f, -yb / 4096.0f}, e{xa, yb, z, 0, 0, 1, D3DCOLOR_ARGB(255, 255, 0, 0), xa / 4096.0f, -yb / 4096.0f};
                    base.push_back(a); base.push_back(c); base.push_back(b); base.push_back(a); base.push_back(e); base.push_back(c);
                }
            };
            if (nSea) {
                float zc = (float)(all / nSea);
                if (sea[0]) rect(-R, MY0, MX0, MY1, sl[0]);
                if (sea[1]) rect(MX1, MY0, R, MY1, sl[1]);
                if (sea[2]) rect(MX0, -R, MX1, MY0, sl[2]);
                if (sea[3]) rect(MX0, MY1, MX1, R, sl[3]);
                if (sea[0] && sea[2]) rect(-R, -R, MX0, MY0, zc);
                if (sea[1] && sea[2]) rect(MX1, -R, R, MY0, zc);
                if (sea[0] && sea[3]) rect(-R, MY1, MX0, R, zc);
                if (sea[1] && sea[3]) rect(MX1, MY1, R, R, zc);
            }
            Diag("GPU world: the sea past the map's edge - %s%s%s%s%s (%u triangles)", nSea ? "" : "none (no side of the map is open sea)",
                 sea[0] ? "west " : "", sea[1] ? "east " : "", sea[2] ? "south " : "", sea[3] ? "north " : "", (unsigned)((base.size() - before) / 3));
        }
        Diag("GPU world: the water as one surface, %u triangles (%s)", (unsigned)(base.size() / 3), drawLit ? "RTX: by depth and distance" : "water shader");
    }
    Tex* nt = OneWaterTex();
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    DWORD zw; d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    // 7.05: always seen - no fog on the water (its own colour already deepens with distance), from above or below
    DWORD fogW, cullW; d->GetRenderState(D3DRS_FOGENABLE, &fogW); d->GetRenderState(D3DRS_CULLMODE, &cullW);
    d->SetRenderState(D3DRS_FOGENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    struct RestoreW { IDirect3DDevice9* d; DWORD f, c; ~RestoreW() { d->SetRenderState(D3DRS_FOGENABLE, f); d->SetRenderState(D3DRS_CULLMODE, c); } } restoreW{d, fogW, cullW};
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    D3DMATRIX W1 = {}; W1._11 = W1._22 = W1._33 = W1._44 = 1; d->SetTransform(D3DTS_WORLD, &W1);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    // Direct3D 9: the water shader
    static IDirect3DDevice9* shDev = nullptr; static IDirect3DVertexShader9* vs = nullptr; static IDirect3DPixelShader9* ps = nullptr; static bool shFail = false;
    if (!drawLit && shDev != d) {
        shDev = d; vs = nullptr; ps = nullptr; shFail = false;
        std::vector<char> vb, pb;
        if (!OwCompile(OW_VS, "vs_3_0", vb) || !OwCompile(OW_PS, "ps_3_0", pb) || FAILED(d->CreateVertexShader((const DWORD*)vb.data(), &vs)) || FAILED(d->CreatePixelShader((const DWORD*)pb.data(), &ps))) {
            shFail = true; vs = nullptr; ps = nullptr; Diag("Water shader: not available - the water drawn by depth and distance without it");
        } else Diag("Water shader: on (depth and distance colour, angle, soft shore, moving shading)");
    }
    if (!drawLit && !shFail && vs && ps && nt) {
        float M[16]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int k = 0; k < 4; k++) s2 += lastV.m[i][k] * lastP.m[k][j]; M[i * 4 + j] = s2; }
        float eye[4] = {ex, ey, ez, 1}, tm[4] = {(float)((GetTickCount() % 3600000) / 1000.0), 0, 0, 0};
        d->SetVertexShader(vs); d->SetPixelShader(ps);
        d->SetVertexShaderConstantF(0, M, 4); d->SetVertexShaderConstantF(4, eye, 1);
        d->SetPixelShaderConstantF(1, tm, 1); d->SetPixelShaderConstantF(2, OW_SHAL, 1); d->SetPixelShaderConstantF(3, OW_DEEP, 1);
        d->SetTexture(0, nt->t); d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
        if (!WaterWavesOn()) {
        if (KeptReady(baseVB, d, base, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) KeptDraw(d, baseVB, sizeof(BedV));
        else for (size_t i = 0; i < base.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (base.size() - i) / 3), &base[i], sizeof(BedV));
        } else {
            // (7.15: the far water as it is, the near water as moving waves)
            static std::vector<BedV> sNear, sFar, sWave; static float sEx = 1e9f, sEy = 1e9f; static uint32_t sGen = 0xFFFFFFFFu; static KeptVB sFarVB; static IDirect3DDevice9* sDev = nullptr;
            if (sGen != bedGen || sDev != d || fabsf(ex - sEx) + fabsf(ey - sEy) > 300) {
                sGen = bedGen; sDev = d; sEx = ex; sEy = ey; sNear.clear(); sFar.clear(); KeptRelease(sFarVB);
                for (size_t i = 0; i + 2 < base.size(); i += 3) {
                    bool nearT = false;
                    for (int k = 0; k < 3; k++) { const BedV& v = base[i + k]; if ((v.x - ex) * (v.x - ex) + (v.y - ey) * (v.y - ey) < (WaveRange() + 100) * (WaveRange() + 100)) nearT = true; }
                    std::vector<BedV>& dst = nearT ? sNear : sFar; dst.push_back(base[i]); dst.push_back(base[i + 1]); dst.push_back(base[i + 2]);
                }
                sFarVB.gen = 0xFFFFFFFFu;
            }
            if (!sFar.empty()) {
                if (KeptReady(sFarVB, d, sFar, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) KeptDraw(d, sFarVB, sizeof(BedV));
                else for (size_t i = 0; i < sFar.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (sFar.size() - i) / 3), &sFar[i], sizeof(BedV));
            }
            static uint32_t sWaveVer = 0;
            { static AnimClock wc; static size_t wn = (size_t)-1; if (AnimDue(wc) || wn != sNear.size()) { wn = sNear.size(); BuildWaves(sNear, ex, ey, ez, false, sWave); sWaveVer++; } }   // (7.40)
            { static DynVB kw2[2]; DrawKept(d, kw2[C == &ctxMain ? 0 : 1], sWave, sWaveVer, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1); }   // (7.42)
        }
        d->SetVertexShader(NULL); d->SetPixelShader(NULL);
        d->SetRenderState(D3DRS_ZWRITEENABLE, zw);
        DrawWaterMotion(d, base);                                       // (7.14)
        return;
    }
    // RTX (and Direct3D 9 without shaders): one picture of the colours, by depth (v) and distance (u) at each corner
    const bool solidW = RtxWaterSolid();
    // 7.20: under the see-through water, 45 units down, a floor in the deep water's colour (solid): RTX Remix showed the
    //  water as near-clear glass - the brown bed and ground under it were all that was seen out there, the colour only
    //  where you came close. Now wherever the water is deeper than 45 units, what is seen through it is the water's
    //  blue, at every distance; in the shallows at the shore the bed itself (above the floor) is still seen.
    //  [Display] RtxWaterFloor = 45 (units down; 0 = none)
    if (!solidW) {
        static int floorDown = -1; if (floorDown < 0) floorDown = std::max(0, std::min(1000, (int)GetPrivateProfileIntA("Display", "RtxWaterFloor", 0, (ExeDirPath() + "MM6_DX9.ini").c_str())));
        Tex* ft = nullptr;
        if (floorDown > 0) {
            auto it = texCache.find("w:floor5");
            if (it != texCache.end()) ft = it->second.ok ? &it->second : nullptr;
            else { wl::Image im; im.w = im.h = 8; static int fA = -1; if (fA < 0) fA = std::max(10, std::min(100, (int)GetPrivateProfileIntA("Display", "RtxWaterFloorAlpha", 75, (ExeDirPath() + "MM6_DX9.ini").c_str())));
                   im.px.assign(64, (uint32_t)(fA * 255 / 100) << 24 | 0x154D52u); ft = Upload("w:floor5", im); if (ft && !ft->ok) ft = nullptr; }   // (7.22: deep teal, as clear shader-pack water)
        }
        static std::vector<BedV> fl; static uint32_t flGen = 0xFFFFFFFFu; static size_t flN = 0; static KeptVB flVB; static IDirect3DDevice9* flDev = nullptr;
        if (ft && (flGen != bedGen || flN != base.size() || flDev != d)) {
            flGen = bedGen; flN = base.size(); flDev = d; KeptRelease(flVB); fl.clear();
            // 7.28: only under deep water - the shallows and the shores are clear to the bed (as clear shader-pack water:
            //  the bottom, its sand and weed seen through turquoise water, deep blue only where it is deep), and no blue
            //  edge shows along the shore where the ground slopes under the water
            for (size_t i = 0; i + 2 < base.size(); i += 3) {
                bool deep = true;
                for (int k = 0; k < 3; k++) if (DeepOnly() && ((base[i + k].c >> 16) & 255) * (900.0f / 255) < (float)floorDown + 40) deep = false;
                if (!deep) continue;
                for (int k = 0; k < 3; k++) { BedV q = base[i + k]; q.z -= (float)floorDown; q.c = 0xFFFFFFFFu; q.u = 0.5f; q.v = 0.5f; q.nx = 0; q.ny = 0; q.nz = 1; fl.push_back(q); }
            }
            flVB.gen = 0xFFFFFFFFu;
        }
        if (ft && !fl.empty()) {
            // 7.32: back at 45 down (where it sat low) - and see-through a little: blended at [Display] RtxWaterFloorAlpha
            //  (75 percent), so the bed under it shows faintly while it keeps the deep water's colour
            static int flA = -1; if (flA < 0) flA = std::max(10, std::min(100, (int)GetPrivateProfileIntA("Display", "RtxWaterFloorAlpha", 75, (ExeDirPath() + "MM6_DX9.ini").c_str())));
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, flA < 100 ? TRUE : FALSE);
            d->SetTexture(0, ft->t);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            if (KeptReady(flVB, d, fl, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) KeptDraw(d, flVB, sizeof(BedV));
            else for (size_t i = 0; i < fl.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (fl.size() - i) / 3), &fl[i], sizeof(BedV));
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        }
    }
    Tex* gt = solidW ? WaterGradTex() : WaterGradTexT(); if (!gt) { d->SetRenderState(D3DRS_ZWRITEENABLE, zw); return; }
    // 7.08: RTX Remix took the far water - however little see-through - as glass and showed the sea bed through it at
    //  a low angle (a band of brown sand out to the horizon; only the sea past the map's edge, with no bed under it,
    //  showed blue). The water is see-through near the eye only now; from 4500 units out it is drawn solid (no blending),
    //  so the whole ocean's surface shows all the way across. The colour picture turns solid before 4500, so there is no
    //  seam where the two meet.
    static std::vector<BedV> rv, rvFar, rvSrc, rvWave; static float rvEx = 1e9f, rvEy = 1e9f; static uint32_t rvGen = 0xFFFFFFFFu; static KeptVB rvVB, rvFarVB; static IDirect3DDevice9* rvDev = nullptr;
    if (rvGen != bedGen || rvDev != d || fabsf(ex - rvEx) + fabsf(ey - rvEy) > (WaterWavesOn() ? 1500 : 300)) {   // (7.19: the far water is made fine - made again every 1500 units)
        rvGen = bedGen; rvDev = d; rvEx = ex; rvEy = ey; rv.clear(); rvFar.clear(); rvSrc.clear(); KeptRelease(rvVB); KeptRelease(rvFarVB);
        const float NEAR2 = WaterWavesOn() ? (WaveRange() + 100) * (WaveRange() + 100) : 4500.0f * 4500.0f;   // (7.17: the waves out to WaterWaveRange)
        for (size_t i = 0; i + 2 < base.size(); i += 3) {
            BedV q[3] = {base[i], base[i + 1], base[i + 2]}; bool nearT = false;
            for (BedV& v : q) {
                float d2 = (v.x - ex) * (v.x - ex) + (v.y - ey) * (v.y - ey) + (v.z - ez) * (v.z - ez);
                if (d2 < NEAR2) nearT = true;
                float t = ((v.c >> 16) & 255) / 255.0f;
                v.u = std::max(0.008f, std::min(0.992f, sqrtf(d2) / 14000.0f)); v.v = std::max(0.008f, std::min(0.992f, t)); v.c = 0xFFFFFFFFu;
            }
            std::vector<BedV>& dst = nearT ? rv : rvFar; dst.push_back(q[0]); dst.push_back(q[1]); dst.push_back(q[2]);
            if (nearT) { rvSrc.push_back(base[i]); rvSrc.push_back(base[i + 1]); rvSrc.push_back(base[i + 2]); }   // (7.15: for the waves)
        }
        // 7.19: the far water was not shown in RTX Remix (the sea bed seen through it - brown - until you walked close and
        //  it became the moving waves): RTX Remix shows see-through water only in small triangles whose points do not all
        //  face straight up (6.23 / 6.39). The far water is now cut into small triangles too - ~128 units near, coarser
        //  with distance - each point tilted a little by the waves' slopes (standing still), so every part of the water
        //  is shown however far
        if (!rvFar.empty() && WaterWavesOn()) {
            std::vector<BedV> fine; fine.reserve(rvFar.size() * 16);
            for (size_t i = 0; i + 2 < rvFar.size(); i += 3) {
                const BedV &A = rvFar[i], &B = rvFar[i + 1], &C = rvFar[i + 2];
                float e1 = hypotf(B.x - A.x, B.y - A.y), e2 = hypotf(C.x - B.x, C.y - B.y), e3 = hypotf(A.x - C.x, A.y - C.y), mxE = std::max(e1, std::max(e2, e3));
                float mx = (A.x + B.x + C.x) / 3 - ex, my = (A.y + B.y + C.y) / 3 - ey, dist = sqrtf(mx * mx + my * my);
                float target = 128.0f * std::max(1.0f, (dist / 6000.0f) * (dist / 6000.0f));
                int n = std::max(1, std::min(24, (int)ceilf(mxE / target)));
                std::vector<BedV> g((n + 1) * (n + 2) / 2); int gi = 0;
                for (int a = 0; a <= n; a++) for (int b = 0; a + b <= n; b++) {
                    float u = a / (float)n, v = b / (float)n, w0 = 1 - u - v;
                    BedV q = A; q.x = A.x * w0 + B.x * u + C.x * v; q.y = A.y * w0 + B.y * u + C.y * v; q.z = A.z * w0 + B.z * u + C.z * v;
                    q.u = A.u * w0 + B.u * u + C.u * v; q.v = A.v * w0 + B.v * u + C.v * v;
                    float h, gx, gy; SeaWave(q.x, q.y, 0.0f, h, gx, gy); gx *= 0.35f; gy *= 0.35f;   // (7.21: barely tilted - smooth)
                    float nl = 1.0f / sqrtf(gx * gx + gy * gy + 1); q.nx = -gx * nl; q.ny = -gy * nl; q.nz = nl;
                    g[gi++] = q;
                }
                auto id = [&](int a, int b) { return a * (n + 1) - a * (a - 1) / 2 + b; };
                for (int a = 0; a < n; a++) for (int b = 0; a + b < n; b++) {
                    fine.push_back(g[id(a, b)]); fine.push_back(g[id(a + 1, b)]); fine.push_back(g[id(a, b + 1)]);
                    if (a + b + 1 < n) { fine.push_back(g[id(a + 1, b)]); fine.push_back(g[id(a + 1, b + 1)]); fine.push_back(g[id(a, b + 1)]); }
                }
            }
            static size_t lastFine = 0; if (fine.size() / 3 / 100000 != lastFine / 3 / 100000) Diag("RTX water: the far water in %u small triangles", (unsigned)(fine.size() / 3));
            lastFine = fine.size(); rvFar.swap(fine);
        }
        rvVB.gen = 0xFFFFFFFFu; rvFarVB.gen = 0xFFFFFFFFu;               // (made again for the new distances)
    }
    d->SetTexture(0, gt->t);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    if (!rvFar.empty()) {                                              // (7.08: the far water, solid)
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, solidW ? FALSE : TRUE);   // (7.17: see-through as RTX Remix's water, unless RtxWaterSolid)
        if (KeptReady(rvFarVB, d, rvFar, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) KeptDraw(d, rvFarVB, sizeof(BedV));
        else for (size_t i = 0; i < rvFar.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (rvFar.size() - i) / 3), &rvFar[i], sizeof(BedV));
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, solidW ? FALSE : TRUE);  // (7.16: RTX solid - [Display] RtxWaterSolid = 1; 7.17: by default see-through, RTX Remix's water)
    if (!rv.empty() && WaterWavesOn()) {                                // (7.15: the near water as moving waves)
        static uint32_t rvWaveVer = 0;
        { static AnimClock wc; static size_t wn = (size_t)-1; if (AnimDue(wc) || wn != rvSrc.size()) { wn = rvSrc.size(); BuildWaves(rvSrc, ex, ey, ez, true, rvWave); rvWaveVer++; } }   // (7.40)
        { static DynVB kw; DrawKept(d, kw, rvWave, rvWaveVer, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1); }   // (7.42)
    } else if (!rv.empty()) {
    if (KeptReady(rvVB, d, rv, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) KeptDraw(d, rvVB, sizeof(BedV));
    else for (size_t i = 0; i < rv.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (rv.size() - i) / 3), &rv[i], sizeof(BedV));
    }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetRenderState(D3DRS_ZWRITEENABLE, zw);
    DrawWaterMotion(d, base);                                           // (7.14)
}
static void DrawWater(IDirect3DDevice9* d, float ex, float ey, const wl::Mat& V) {
    if (waterTris.empty() && seaTris.empty()) return;
    // (5.01: RTX Remix - the map's own (HD) water picture on the surface, not the painted green one laid over it)
    Tex* w = WaterTex();                                              // (5.03: the clear teal water in every mode again, as in 4.94)
    if (!w) return;
    float tsec = (float)((double)(GetTickCount() % 3600000) / 1000.0);
    // the bed
    Tex* bed = SeabedTex();
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    if (bed && !bedVerts.empty()) {
        d->SetTexture(0, bed->t);
        d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        DWORD cv, dms, ams, lt0; d->GetRenderState(D3DRS_COLORVERTEX, &cv); d->GetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, &dms); d->GetRenderState(D3DRS_AMBIENTMATERIALSOURCE, &ams); d->GetRenderState(D3DRS_LIGHTING, &lt0);
        d->SetRenderState(D3DRS_COLORVERTEX, TRUE); d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1); d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_COLOR1);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        // (5.21: on the presenting device the bed is kept on the card - it is much finer at the shores now)
        if (C == &ctxMain && (!bedVB || bedVBDev != d || bedVBGen != bedGen)) {
            BedReleaseVB();
            if (SUCCEEDED(d->CreateVertexBuffer((UINT)(bedVerts.size() * sizeof(BedV)), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_MANAGED, &bedVB, NULL))) {
                void* pp = nullptr;
                if (SUCCEEDED(bedVB->Lock(0, 0, &pp, 0))) { memcpy(pp, bedVerts.data(), bedVerts.size() * sizeof(BedV)); bedVB->Unlock(); bedVBDev = d; bedVBGen = bedGen; bedVBN = bedVerts.size(); }
                else { bedVB->Release(); bedVB = nullptr; }
            } else bedVB = nullptr;
        }
        if (C == &ctxMain && bedVB && bedVBDev == d) {
            d->SetStreamSource(0, bedVB, 0, sizeof(BedV));
            for (size_t i = 0; i < bedVBN; i += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, (UINT)i, (UINT)std::min<size_t>(20000, (bedVBN - i) / 3));
            d->SetStreamSource(0, NULL, 0, 0);
        } else
        for (size_t i = 0; i < bedVerts.size(); i += 3 * 20000)
            PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (bedVerts.size() - i) / 3), &bedVerts[i], sizeof(BedV));
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        // 6.13: the light playing on the bed (RTX Remix: added on = light of its own; by day only, faint at dawn / dusk)
        Tex* cau = CausticTex(); int palC = SkyPal();
        if (cau && palC != 0 && C == &ctxMain && bedVB && bedVBDev == d && WaterLifeOn()) {
            float kc = palC == 2 ? 0.42f : 0.16f;   // (6.18: the bright play of light of clear tropical water)
            DWORD zwC; d->GetRenderState(D3DRS_ZWRITEENABLE, &zwC); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB((int)(kc * 255), 255, 255, 255));
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
            D3DMATRIX mc = {}; mc._11 = 0.8f; mc._22 = 0.8f; mc._33 = mc._44 = 1; mc._31 = fmodf(tsec * 0.018f, 1.0f); mc._32 = fmodf(tsec * 0.011f, 1.0f);
            d->SetTransform(D3DTS_TEXTURE0, &mc); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            D3DMATRIX Wc = {}; Wc._11 = Wc._22 = Wc._33 = Wc._44 = 1; Wc._43 = 0.6f; d->SetTransform(D3DTS_WORLD, &Wc);
            d->SetTexture(0, cau->t);
            d->SetStreamSource(0, bedVB, 0, sizeof(BedV));
            for (size_t i = 0; i < bedVBN; i += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, (UINT)i, (UINT)std::min<size_t>(20000, (bedVBN - i) / 3));
            d->SetStreamSource(0, NULL, 0, 0);
            Wc._43 = 0; d->SetTransform(D3DTS_WORLD, &Wc);
            d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, zwC);
        }
        d->SetRenderState(D3DRS_COLORVERTEX, cv); d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, dms); d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE, ams);
        d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        (void)lt0;
    }
    if (skyPassMode != 1 && WaterLifeOn()) DrawSeaLife(d);                               // (5.40; 7.01: off unless WaterLife = 1)
    // 6.17: the depth's colour, under the surface (RTX Remix)
    if (false && drawLit && waterDepth.size() == waterTris.size() && !waterTris.empty()) {
        // (6.19: made every frame - away from the eye the water's top turns solid turquoise whatever the depth, as a
        //  real sea does at a low angle, so the bed no longer shows as a band of brown sand out to the map's edge)
        static std::vector<BedV> tintWV; tintWV.clear(); tintWV.reserve(waterTris.size());
        for (size_t i = 0; i < waterTris.size(); i++) {
            const wl::Vtx& v = waterTris[i]; float dx = v.x - ex, dy = v.y - ey, dist = sqrtf(dx * dx + dy * dy);
            float farK = std::min(1.0f, std::max(0.0f, (dist - 2000.0f) / 5000.0f)); farK = farK * farK * (3 - 2 * farK) * 0.80f;
            // (6.21: turquoise and only a little see-through all over - not clear: on the dirt made sea, a few units
            //  deep, the brown bed showed through; it fades out only right at the shore's edge)
            float sh = std::min(1.0f, waterDepth[i] / 45.0f); sh = sh * sh * (3 - 2 * sh); farK = std::max(farK, 0.50f * sh);
            tintWV.push_back({v.x, v.y, v.z - 3.0f, 0, 0, 1, 0xFFFFFFFFu, 0.5f, std::max(0.002f, std::min(0.998f, std::max(waterDepth[i] / 420.0f, farK)))});
        }
        Tex* tt = DepthTintTex();
        if (tt) {
            DWORD zwT; d->GetRenderState(D3DRS_ZWRITEENABLE, &zwT); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            D3DMATRIX Wt = {}; Wt._11 = Wt._22 = Wt._33 = Wt._44 = 1; Wt._43 = waterLap; d->SetTransform(D3DTS_WORLD, &Wt);
            d->SetTexture(0, tt->t);
            for (size_t i = 0; i + 2 < tintWV.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (tintWV.size() - i) / 3), &tintWV[i], sizeof(BedV));
            Wt._43 = 0; d->SetTransform(D3DTS_WORLD, &Wt);
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, zwT);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        }
    }
    // 4.97: the water laps - its whole level rising and falling a few units, so its edge creeps up the beach and back
    float lap = 1.0f * sinf(tsec * 0.85f) + 0.4f * sinf(tsec * 2.1f + 1.3f);   // (5.27: a little - against the beach's edge)
    if (OneWaterOn()) lap = 0;                                           // (7.03: still at the shore)
    waterLap = lap;
    // the waves: four, mostly one way (the wind), long and short; they fade out towards the edge of the wavy ring and
    // at the map's edge (the flat water and the sea beyond meet them without a step)
    struct Wv { float kx, ky, a, om, ph; };
    static Wv wv[5]; static bool init = false;
    if (!init) {
        init = true;
        // (5.06: little waves, as in a calm tropical bay)
        const float lens[5] = {420, 300, 210, 150, 100}, amps[5] = {2.2f, 1.5f, 1.0f, 0.6f, 0.4f}, angs[5] = {0.5f, 0.9f, 0.2f, 1.4f, -0.3f};
        for (int i = 0; i < 5; i++) { float k = 6.2831853f / lens[i]; wv[i] = {cosf(angs[i]) * k, sinf(angs[i]) * k, amps[i], sqrtf(980.0f * k), i * 1.7f}; }
    }
    const float RW = 3200.0f;
    auto wave = [&](float x, float y, float& h, float& gx, float& gy) {
        h = gx = gy = 0;
        if (OneWaterOn()) return;                                        // (7.03: no waves)
        float dc = sqrtf((x - ex) * (x - ex) + (y - ey) * (y - ey));
        float f = std::max(0.0f, std::min(1.0f, (RW - dc) / (RW * 0.4f)));
        float de = std::min(std::min(x + 32768.0f, 32256.0f - x), std::min(y + 32256.0f, 32768.0f - y));
        f *= std::max(0.0f, std::min(1.0f, (de - 300.0f) / 700.0f));
        // (5.01: the waves stay in the water - calm at the shore, full a couple of tiles out)
        if (waveCalm.size() == 128 * 128) {
            float gx2 = x / 512.0f + 64, gy2 = 64 - y / 512.0f; int ix = (int)floorf(gx2), iy = (int)floorf(gy2);
            if (ix >= 0 && iy >= 0 && ix < 127 && iy < 127) {
                float fx = gx2 - ix, fy = gy2 - iy;
                float c = (waveCalm[iy * 128 + ix] * (1 - fx) + waveCalm[iy * 128 + ix + 1] * fx) * (1 - fy) + (waveCalm[(iy + 1) * 128 + ix] * (1 - fx) + waveCalm[(iy + 1) * 128 + ix + 1] * fx) * fy;
                f *= c / 255.0f;
            } else f = 0;
        }
        if (f <= 0) return;
        for (const Wv& q : wv) { float p = q.kx * x + q.ky * y - q.om * tsec + q.ph, s = sinf(p), c = cosf(p); h += q.a * s; gx += q.a * c * q.kx; gy += q.a * c * q.ky; }
        h *= f; gx *= f; gy *= f;
    };
    // 5.06: the water's colour by its depth (clear, sandy turquoise in the shallows, deep blue further out - as in a
    // tropical sea), carried by the vertices; without RTX also its see-through-ness (clear in the shallows)
    struct WV { float x, y, z, nx, ny, nz; D3DCOLOR c; float u, v; };
    const bool rtx = drawLit;
    // (5.07: as the clear image (4.94): the clear teal water texture, see-through, the bed showing - only a light
    //  touch of depth (a little deeper blue further out))
    auto colOf = [&](float dep) {
        float t = std::max(0.0f, std::min(1.0f, dep / (drawLit ? 900.0f : 300.0f)));   // (6.38: RTX - to 900 deep)
        int r = (int)(255 - 60 * t), g = (int)(255 - 40 * t), b = 255;
        if (!drawLit && Dx9WaterLook()) { if (!WaterDepthTintOn()) t = std::min(t, 0.13f); r = (int)(255 - 40 * t); g = (int)(255 - 12 * t); b = (int)(255 - 8 * t); }   // (7.00: turquoise to the depth, not blue; 7.02: the same everywhere)
        return D3DCOLOR_ARGB(255, r, g, b);
    };
    // 6.13: the water in three depths (shallow, middling, deep) - each with its own clearness and colour
    // (6.15: one water for all of the map's water - 6.13's three depths met in hard-edged triangles of different
    //  colour; RTX Remix leaves the vertices' colours out, so the depth can't be blended across them)
    auto bucketOf = [](float) { return 1; };
    static std::vector<WV> outs[3], farOut; for (auto& o : outs) o.clear(); farOut.clear();
    static int rtxFarTrans = -1;                                       // (6.25: [Display] RtxFarWaterSeeThrough, 1 by default again)
    if (rtxFarTrans < 0) rtxFarTrans = GetPrivateProfileIntA("Display", "RtxFarWaterSeeThrough", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0;
    std::vector<WV>* cur = &outs[0];
    auto push = [&](const wl::Vtx& v, float dep) { cur->push_back({v.x, v.y, v.z, v.nx, v.ny, v.nz, colOf(dep), v.u, v.v}); };
    const int N = 6;
    const bool haveDep = waterDepth.size() == waterTris.size();
    // 5.48: the water in blocks of 8 x 8 tiles - those away from the eye kept on the card (flat, the lapping by a
    // transform), only the blocks near the eye made every frame (with their waves); 5.47 and before made all of the
    // map's water every frame
    static std::vector<uint32_t> blkTris[256]; static std::vector<BedV> farWV; static std::pair<UINT, UINT> blkRange[256][3];
    static uint32_t blkGen = 0xFFFFFFFFu; static size_t blkN = 0;
    if (blkGen != bedGen || blkN != waterTris.size()) {
        blkGen = bedGen; blkN = waterTris.size(); farWV.clear();
        for (auto& b : blkTris) b.clear();
        for (size_t i = 0; i + 2 < waterTris.size(); i += 3) {
            float mx = (waterTris[i].x + waterTris[i + 1].x + waterTris[i + 2].x) / 3, my = (waterTris[i].y + waterTris[i + 1].y + waterTris[i + 2].y) / 3;
            int bx = std::max(0, std::min(15, (int)((mx / 512.0f + 64) / 8))), by = std::max(0, std::min(15, (int)((64 - my / 512.0f) / 8)));
            blkTris[by * 16 + bx].push_back((uint32_t)i);
        }
        for (int b = 0; b < 256; b++) for (int bk = 0; bk < 3; bk++) {
            blkRange[b][bk].first = (UINT)farWV.size();
            for (uint32_t i : blkTris[b]) {
                float dm = haveDep ? (waterDepth[i] + waterDepth[i + 1] + waterDepth[i + 2]) / 3 : 200;
                if (bucketOf(dm) != bk) continue;
                for (int k = 0; k < 3; k++) { const wl::Vtx& v = waterTris[i + k]; float dp = haveDep ? waterDepth[i + k] : 200; farWV.push_back({v.x, v.y, v.z, v.nx, v.ny, v.nz, colOf(dp), v.u, v.v}); }
            }
            blkRange[b][bk].second = (UINT)farWV.size() - blkRange[b][bk].first;
        }
        KeptRelease(waterVB);
    }
    bool nearB[256]; std::vector<uint32_t> nearIdx;
    for (int b = 0; b < 256; b++) {
        float x0 = ((b % 16) * 8 - 64) * 512.0f, x1 = x0 + 4096, y1 = (64 - (b / 16) * 8) * 512.0f, y0 = y1 - 4096;
        float dx = std::max({0.0f, x0 - ex, ex - x1}), dy = std::max({0.0f, y0 - ey, ey - y1});
        nearB[b] = dx * dx + dy * dy < (RW + 600) * (RW + 600) || C != &ctxMain || drawLit;   // (6.19: RTX - all of it drawn directly; the kept far blocks did not show, the bed did)
        if (nearB[b]) nearIdx.insert(nearIdx.end(), blkTris[b].begin(), blkTris[b].end());
    }
    auto drawFar = [&](float zOff, int onlyK) {
        if (C != &ctxMain || !KeptReady(waterVB, d, farWV, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) return;
        D3DMATRIX W = {}; W._11 = W._22 = W._33 = W._44 = 1; W._43 = zOff; d->SetTransform(D3DTS_WORLD, &W);
        d->SetStreamSource(0, waterVB.vb, 0, sizeof(BedV));
        for (int b = 0; b < 256; b++) if (!nearB[b]) for (int bk = 0; bk < 3; bk++) {
            if (onlyK >= 0 && bk != onlyK) continue;
            const auto& rg = blkRange[b][bk]; if (!rg.second) continue;
            for (UINT k = 0; k < rg.second; k += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, rg.first + k, std::min<UINT>(20000, (rg.second - k) / 3));
        }
        d->SetStreamSource(0, NULL, 0, 0);
        W._43 = 0; d->SetTransform(D3DTS_WORLD, &W);
    };
    // 6.39: RTX - the whole sea one mesh made once (small triangles, each point its own gentle slope, its colour by
    // the depth under it) and kept on the card: drawn the same everywhere, nothing made around you as you walk
    static std::vector<BedV> rtxSea, rtxCaps; static uint32_t rtxSeaGen = 0xFFFFFFFFu; static size_t rtxSeaN = 0;
    if (false && drawLit && haveDep && (rtxSeaGen != bedGen || rtxSeaN != waterTris.size())) {   // (7.04: not used any more)
        rtxSeaGen = bedGen; rtxSeaN = waterTris.size(); rtxSea.clear(); rtxCaps.clear();
        KeptRelease(rtxSeaVB); KeptRelease(rtxCapsVB);
        const int n2 = 2;
        for (size_t i = 0; i + 2 < waterTris.size(); i += 3) {
            const wl::Vtx& A = waterTris[i]; const wl::Vtx& B = waterTris[i + 1]; const wl::Vtx& Cv = waterTris[i + 2];
            float dA = waterDepth[i], dB = waterDepth[i + 1], dC = waterDepth[i + 2];
            auto Q = [&](int a, int b, bool caps) {
                float u = a / (float)n2, v = b / (float)n2, w0 = 1 - u - v;
                float x = A.x * w0 + B.x * u + Cv.x * v, y = A.y * w0 + B.y * u + Cv.y * v, z = A.z * w0 + B.z * u + Cv.z * v;
                float gx = 0.06f * sinf(x * 0.0113f + y * 0.0041f) + 0.035f * sinf(x * -0.0057f + y * 0.0149f) + 0.02f * sinf(x * 0.031f + y * 0.023f);
                float gy = 0.06f * cosf(x * 0.0047f - y * 0.0121f) + 0.035f * cosf(x * 0.0163f + y * 0.0069f) + 0.02f * cosf(x * -0.027f + y * 0.035f);
                if (!WaterReflOn()) { gx = 0; gy = 0; }                   // (7.01: flat to the light - no glints)
                float nl = sqrtf(gx * gx + gy * gy + 1);
                float dep = dA * w0 + dB * u + dC * v, t = std::max(0.004f, std::min(0.996f, dep / 900.0f));
                if (!WaterDepthTintOn()) t = std::min(t, 0.13f);          // (7.02: every water as a river's: the same clear teal however deep)
                return BedV{x, y, z + (caps ? 0.4f : 0.0f), -gx / nl, -gy / nl, 1 / nl, 0xFFFFFFFFu, caps ? x / 512.0f : 0.5f, caps ? -y / 512.0f : t};
            };
            for (int a = 0; a < n2; a++) for (int b = 0; a + b < n2; b++) {
                for (int cp = 0; cp < 1; cp++) {
                    auto& dst = rtxSea;
                    dst.push_back(Q(a, b, cp)); dst.push_back(Q(a + 1, b, cp)); dst.push_back(Q(a, b + 1, cp));
                    if (a + b + 1 < n2) { dst.push_back(Q(a + 1, b, cp)); dst.push_back(Q(a + 1, b + 1, cp)); dst.push_back(Q(a, b + 1, cp)); }
                }
            }
        }
        for (size_t i = 0; i < waterTris.size(); i++) { const wl::Vtx& q = waterTris[i]; rtxCaps.push_back(BedV{q.x, q.y, q.z + 0.4f, 0, 0, 1, 0xFFFFFFFFu, q.x / 512.0f, -q.y / 512.0f}); }
        while (rtxCaps.size() % 3) rtxCaps.pop_back();
        Diag("GPU world: RTX sea mesh %u triangles", (unsigned)(rtxSea.size() / 3));
    }
    for (uint32_t i : nearIdx) {
        break;                                                         // (7.04: the one water surface instead - nothing made here)
        const wl::Vtx& A = waterTris[i]; const wl::Vtx& B = waterTris[i + 1]; const wl::Vtx& Cv = waterTris[i + 2];
        float dA = haveDep ? waterDepth[i] : 200, dB = haveDep ? waterDepth[i + 1] : 200, dC = haveDep ? waterDepth[i + 2] : 200;
        cur = &outs[bucketOf((dA + dB + dC) / 3)];
        float mx = (A.x + B.x + Cv.x) / 3, my = (A.y + B.y + Cv.y) / 3;
        if (drawLit || (mx - ex) * (mx - ex) + (my - ey) * (my - ey) > (RW + 500) * (RW + 500)) {   // (6.38: RTX - the same everywhere, no ring of waves round you)
            wl::Vtx a2 = A, b2 = B, c2 = Cv; a2.z += lap; b2.z += lap; c2.z += lap;
            // (6.22: the waves' slopes on the far water too, though it stays flat - flat as a mirror, RTX Remix showed
            //  it dark at a low angle, the near water bright; and past 7000 units the open sea's own solid turquoise)
            // (6.39: RTX - every point its own gentle slope, swaying with the swell: RTX Remix did not show flat
            //  see-through water (all its points facing straight up) at all - the near water, with its waves, it did)
            if (drawLit) for (wl::Vtx* q : {&a2, &b2, &c2}) {
                float gx = 0.07f * sinf(q->x * 0.0113f + q->y * 0.0041f + tsec * 0.9f) + 0.04f * sinf(q->x * -0.0057f + q->y * 0.0149f + tsec * 1.3f);
                float gy = 0.07f * cosf(q->x * 0.0047f - q->y * 0.0121f + tsec * 0.8f) + 0.04f * cosf(q->x * 0.0163f + q->y * 0.0069f + tsec * 1.1f);
                float nl = sqrtf(gx * gx + gy * gy + 1); q->nx = -gx / nl; q->ny = -gy / nl; q->nz = 1 / nl;
            }
            if (!drawLit) for (wl::Vtx* q : {&a2, &b2, &c2}) { float h, gx, gy; wave(q->x, q->y, h, gx, gy); gx *= 2.0f; gy *= 2.0f; float nl = sqrtf(gx * gx + gy * gy + 1); q->nx = -gx / nl; q->ny = -gy / nl; q->nz = 1 / nl; }
            float d2 = (mx - ex) * (mx - ex) + (my - ey) * (my - ey);
            if (drawLit && rtxFarTrans && d2 < 14000.0f * 14000.0f) {
                // (6.23: see-through out to 14000 units - in smaller triangles, as the near water: RTX Remix showed the
                //  see-through water in whole 512-unit tiles black from a low angle, in small ones bright)
                const int n2 = 3;
                auto Q = [&](int a, int b) {
                    float u = a / (float)n2, v = b / (float)n2, w0 = 1 - u - v;
                    float x = A.x * w0 + B.x * u + Cv.x * v, y = A.y * w0 + B.y * u + Cv.y * v, z = A.z * w0 + B.z * u + Cv.z * v + lap, h, gx, gy;
                    wave(x, y, h, gx, gy); gx = gx * 2.0f + 0.04f * sinf(x * 0.011f + y * 0.007f + tsec * 0.9f); gy = gy * 2.0f + 0.04f * cosf(x * 0.008f - y * 0.012f + tsec * 0.7f);
                    float nl = sqrtf(gx * gx + gy * gy + 1);
                    return WV{x, y, z, -gx / nl, -gy / nl, 1 / nl, colOf(dA * w0 + dB * u + dC * v), A.u * w0 + B.u * u + Cv.u * v, A.v * w0 + B.v * u + Cv.v * v};
                };
                for (int a = 0; a < n2; a++) for (int b = 0; a + b < n2; b++) {
                    cur->push_back(Q(a, b)); cur->push_back(Q(a + 1, b)); cur->push_back(Q(a, b + 1));
                    if (a + b + 1 < n2) { cur->push_back(Q(a + 1, b)); cur->push_back(Q(a + 1, b + 1)); cur->push_back(Q(a, b + 1)); }
                }
                continue;
            }
            if (drawLit) cur = &farOut;   // (6.23: RTX - past that the flat water drawn solid, below)
            push(a2, dA); push(b2, dB); push(c2, dC); continue;
        }
        auto P = [&](int a, int b) {                                     // the point a / N along A->B, b / N along A->C
            float u = a / (float)N, v = b / (float)N, w0 = 1 - u - v;
            wl::Vtx o(A.x * w0 + B.x * u + Cv.x * v, A.y * w0 + B.y * u + Cv.y * v, A.z * w0 + B.z * u + Cv.z * v, A.u * w0 + B.u * u + Cv.u * v, A.v * w0 + B.v * u + Cv.v * v);
            float h, gx, gy; wave(o.x, o.y, h, gx, gy);
            if (drawLit) { gx *= 0.45f; gy *= 0.45f; }                    // (6.28: gentler slopes - the light glinted off them as you moved)
            if (!WaterReflOn()) { gx = 0; gy = 0; }                       // (7.01: flat to the light - no glints off the waves)
            o.z += h + lap; float nl = sqrtf(gx * gx + gy * gy + 1); o.nx = -gx / nl; o.ny = -gy / nl; o.nz = 1 / nl;
            WV r{o.x, o.y, o.z, o.nx, o.ny, o.nz, colOf(dA * w0 + dB * u + dC * v), o.u, o.v};
            return r;
        };
        for (int a = 0; a < N; a++) for (int b = 0; a + b < N; b++) {
            cur->push_back(P(a, b)); cur->push_back(P(a + 1, b)); cur->push_back(P(a, b + 1));
            if (a + b + 1 < N) { cur->push_back(P(a + 1, b)); cur->push_back(P(a + 1, b + 1)); cur->push_back(P(a, b + 1)); }
        }
    }
    // the texture drifting, the sky's mirror (not RTX Remix: it makes its own)
    D3DMATRIX m = {}; m._11 = m._22 = m._33 = m._44 = 1; m._31 = tsec * 0.010f; m._32 = tsec * 0.006f;
    d->SetTransform(D3DTS_TEXTURE0, &m); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    bool mirror = !drawLit && g_cfg.realSky && WaterReflOn();
    if (mirror) {
        IDirect3DCubeTexture9* cube = SkyCube(d, SkyWeatherId(SkyPal()));
        if (cube) {
            D3DMATRIX inv = {}; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) (&inv._11)[i * 4 + j] = V.m[j][i]; inv._44 = 1;
            D3DMATRIX sw = {}; sw._11 = 1; sw._23 = 1; sw._32 = 1; sw._44 = 1;
            D3DMATRIX m2 = {}; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int k = 0; k < 4; k++) s2 += (&inv._11)[i * 4 + k] * (&sw._11)[k * 4 + j]; (&m2._11)[i * 4 + j] = s2; }
            d->SetTexture(1, cube); d->SetTransform(D3DTS_TEXTURE1, &m2);
            d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR); d->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT3);
            d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(Dx9WaterLook() ? 60 : 175, 255, 255, 255));   // (7.00: a light sky sheen, the turquoise showing)
            d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_BLENDFACTORALPHA); d->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
            d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
            d->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
            d->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
        } else mirror = false;
    }
    d->SetTexture(0, w->t);
    // (without RTX the normals only bend the mirror; with RTX Remix's lighting they make the waves)
    DWORD lt; d->GetRenderState(D3DRS_LIGHTING, &lt);
    // the ripples (light) times the depth colour; alpha: the vertices' (5.06: RTX Remix solid - blended it showed
    // patches of water, bed and black)
    DWORD cv, dms, ams; d->GetRenderState(D3DRS_COLORVERTEX, &cv); d->GetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, &dms); d->GetRenderState(D3DRS_AMBIENTMATERIALSOURCE, &ams);
    d->SetRenderState(D3DRS_COLORVERTEX, TRUE); d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1); d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_COLOR1);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    if (!seaTris.empty()) {                                           // the open sea: deep, solid (nothing under it)
        static std::vector<WV> sea; sea.clear();
        for (const wl::Vtx& v : seaTris) { D3DCOLOR c = colOf(400); c |= 0xFF000000u; sea.push_back({v.x, v.y, v.z + lap, 0, 0, 1, c, v.u, v.v}); }
        static int encW0 = -1; if (encW0 < 0) encW0 = GetPrivateProfileIntA("Display", "RtxEnhancerWater", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) != 0;
        Tex* wenc = (drawLit && waterTexId >= 0 && encW0) ? BitmapTex(waterTexId) : nullptr;
        if (wenc && wenc->t) { d->SetTexture(0, wenc->t); for (WV& q : sea) { q.u = q.x / 512.0f; q.v = -q.y / 512.0f; } }   // (6.54: the enhancer's water out to the horizon)
        Tex* wd = drawLit && !(wenc && wenc->t) ? SeaSurfTex() : nullptr;   // (6.35: the open sea the far water's colour)
        if (wd) { d->SetTexture(0, wd->t); for (WV& q : sea) { q.u = 0.5f; q.v = 0.92f; } d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE); d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP); }
        PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(sea.size() / 3), sea.data(), sizeof(WV));
        if (wd) { d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2); }
        d->SetTexture(0, w->t);
        // 6.18: the distant islands (solid ground)
        Tex* isl = IslandTex();
        if (isl && !islandTris.empty()) {
            DWORD abI, zwI; d->GetRenderState(D3DRS_ALPHABLENDENABLE, &abI); d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            d->GetRenderState(D3DRS_ZWRITEENABLE, &zwI); d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE); d->SetRenderState(D3DRS_COLORVERTEX, FALSE);
            d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE); d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); d->SetTexture(0, isl->t);
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
            // (6.66: kept on the graphics card - the same every frame)
            const DWORD fvfV = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
            if (KeptReady(islandVB, d, islandTris, fvfV)) KeptDraw(d, islandVB, sizeof(wl::Vtx)); else DrawTris(d, islandTris);
            Tex* bch = BeachTex(); if (bch && !beachTris.empty()) { d->SetTexture(0, bch->t); if (KeptReady(beachVB, d, beachTris, fvfV)) KeptDraw(d, beachVB, sizeof(wl::Vtx)); else DrawTris(d, beachTris); }
            Tex* rf = ReefTex();
            if (rf && !reefTris.empty()) {                              // (the reef's shallow water, over the sea)
                d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
                d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
                d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
                d->SetTexture(0, rf->t); if (KeptReady(reefVB, d, reefTris, fvfV)) KeptDraw(d, reefVB, sizeof(wl::Vtx)); else DrawTris(d, reefTris);
                d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            }
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
            d->SetTexture(0, w->t); d->SetRenderState(D3DRS_ALPHABLENDENABLE, abI); d->SetRenderState(D3DRS_ZWRITEENABLE, zwI); d->SetRenderState(D3DRS_COLORVERTEX, TRUE);
            d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            if (mirror) d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_BLENDFACTORALPHA);
        }
    }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    (void)rtx;
    // 7.04: the water, one surface (DrawOneWater) - the older drawings of it (6.13 - 7.03: near ring, far blocks, depth
    //  bands, RTX sea meshes, the enhancer's water picture) are gone
    DrawOneWater(d, ex, ey, g_diag.camZ);
    d->SetTexture(0, w->t);
    if (false && !skinVerts.empty()) {                                  // (5.38: none - the shore's foam covers the wet edge; 5.35 - 5.37's layers showed as strips)
        D3DMATRIX W = {}; W._11 = W._22 = W._33 = W._44 = 1;
        bool kept = KeptReady(skinVB, d, skinVerts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        for (int layer = 0; layer < 3; layer++) {
            W._43 = layer * 0.25f; d->SetTransform(D3DTS_WORLD, &W);
            if (kept) KeptDraw(d, skinVB, sizeof(BedV));
            else for (size_t i = 0; i < skinVerts.size(); i += 3 * 20000) PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (skinVerts.size() - i) / 3), &skinVerts[i], sizeof(BedV));
        }
        W._43 = 0; d->SetTransform(D3DTS_WORLD, &W);
    }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetRenderState(D3DRS_COLORVERTEX, cv); d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, dms); d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE, ams);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    if (mirror) {
        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE); d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1); d->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        d->SetTexture(1, NULL);
    }
    // 6.31: RTX - the water's own look laid lightly over the clear translucent water: its turquoise and its ripples,
    // the bed and the sea life still showing through
    if (false && drawLit) {                                              // (6.32: off - one translucent water only)
        Tex* wl6 = WaterTexK(6);
        if (wl6) {
            DWORD zw3; d->GetRenderState(D3DRS_ZWRITEENABLE, &zw3); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            d->SetTexture(0, wl6->t);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            D3DMATRIX W = {}; W._11 = W._22 = W._33 = W._44 = 1; W._43 = 0.25f; d->SetTransform(D3DTS_WORLD, &W);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            for (const auto* o : {&outs[0], &outs[1], &outs[2], &farOut}) for (size_t i = 0; i < o->size(); i += 3 * 20000)
                PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (o->size() - i) / 3), &(*o)[i], sizeof(WV));
            W._43 = 0; d->SetTransform(D3DTS_WORLD, &W);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, zw3);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        }
    }
    // 5.31: white lines on the moving water - thin, broken streaks of foam on the waves, drifting with the wind
    if (!outs[0].empty() || !outs[1].empty() || !outs[2].empty() || (drawLit && !rtxCaps.empty())) {
        Tex* ct = WaveCapsTex();
        if (ct) {
            DWORD zw2; d->GetRenderState(D3DRS_ZWRITEENABLE, &zw2); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            d->SetTexture(0, ct->t);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
            D3DMATRIX m = {}; m._11 = 0.4f; m._22 = 0.4f; m._33 = m._44 = 1; m._31 = fmodf(tsec * 0.012f, 1.0f); m._32 = fmodf(tsec * 0.007f, 1.0f);   // (6.34: larger, so its repeats do not show in rows)
            d->SetTransform(D3DTS_TEXTURE0, &m); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            D3DMATRIX W = {}; W._11 = W._22 = W._33 = W._44 = 1; W._43 = 0.4f; d->SetTransform(D3DTS_WORLD, &W);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            for (const auto& o : outs) for (size_t i = 0; i < o.size(); i += 3 * 20000)
                PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (o.size() - i) / 3), &o[i], sizeof(WV));
            for (size_t i = 0; i < farOut.size(); i += 3 * 20000)             // (6.36: the foam on all of the sea, not only near you)
                PerfUP(d, D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (farOut.size() - i) / 3), &farOut[i], sizeof(WV));

            // (6.46: no foam layer over the sea - see the solid sea above)
            if (false && drawLit && !rtxCaps.empty() && KeptReady(rtxCapsVB, d, rtxCaps, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)) {
                W._43 = lap; d->SetTransform(D3DTS_WORLD, &W); KeptDraw(d, rtxCapsVB, sizeof(BedV));   // (6.39: on all of the sea)
            }
            W._43 = 0; d->SetTransform(D3DTS_WORLD, &W);
            drawFar(lap + 0.4f, -1);                                            // (5.48: the far water's white lines too)
            d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, zw2);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        }
    }
    DrawShoreFoam(d);                                                   // (5.30)
    (void)lt;
}
static float extL = 0, extT = 0, extR = 0, extB = 0;                 // 4.98: the window past the frame's sides, in frame pixels
void GpuWorld_SetExtend(float l, float t, float r, float b) { extL = std::max(0.0f, l); extT = std::max(0.0f, t); extR = std::max(0.0f, r); extB = std::max(0.0f, b); }
// 4.98: RTX Remix takes the frame's first draw for the sky (rtx.skyDrawcallIdThreshold = 1, launch.exe): where there
// is no sky dome (indoors, a picture alone) this tiny, invisible draw comes first instead
void GpuWorld_SkyFirst(IDirect3DDevice9* d) {
    D3DVIEWPORT9 vpOld; d->GetViewport(&vpOld);
    D3DVIEWPORT9 vp = vpOld; vp.MinZ = 1.0f; vp.MaxZ = 1.0f; d->SetViewport(&vp);
    DWORD z; d->GetRenderState(D3DRS_ZENABLE, &z); d->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    // (5.13: the frame's first SKY_DRAWS draw calls are sky - in a frame without the world, see-through patches)
    D3DMATRIX m0, m1, m2; d->GetTransform(D3DTS_WORLD, &m0); d->GetTransform(D3DTS_VIEW, &m1); d->GetTransform(D3DTS_PROJECTION, &m2);
    D3DMATRIX id = {}; id._11 = id._22 = id._33 = id._44 = 1;
    wl::Mat pr = wl::ProjMatrix(500, 320, 240, 640, 480, 16.0f, 90000.0f);
    d->SetTransform(D3DTS_WORLD, &id); d->SetTransform(D3DTS_VIEW, &id); SetMat(d, D3DTS_PROJECTION, pr);
    { Ctx* o = C; C = &ctxMain; if (!texDev) texDev = d; if (texDev == d) { skyDrawN = 0; SkyPad(d); } C = o; }
    d->SetTransform(D3DTS_WORLD, &m0); d->SetTransform(D3DTS_VIEW, &m1); d->SetTransform(D3DTS_PROJECTION, &m2);
    d->SetRenderState(D3DRS_ZENABLE, z); d->SetViewport(&vpOld);
}
static bool DrawImpl(IDirect3DDevice9* d, int vx, int vy, int vw, int vh, int fw, int fh);
static float lastYaw = 0;
static wl::Mat rxV, rxP; static int rxVX = 0, rxVY = 0, rxVW = 0, rxVH = 0; static DWORD rxAt = 0;   // 6.03: RTX Remix's camera this frame                // the camera of the last DrawImpl
// 6.53: MM6's own screen (Game.Screen, 640x480) gets the GPU world's picture in its 3D view (8,8 - 468,352) every few
// seconds: MM6 takes the saved game's picture (and the autosave's when travelling) from there, and with the world on
// the graphics card it held old pieces - a close-up of the ground. RTX mode: RTX Remix's own picture cannot be read
// back, so it is the same world drawn on MM6 DX9's own device.
static void FillMM6Screen() {
    static DWORD at = 0; DWORD now = GetTickCount();
    if (now - at < (g_cfg.dx9Output == 2 ? 2000u : 500u)) return;
    at = now;
    const uint32_t SCR = 0x971068;
    if (!Readable((void*)(uintptr_t)SCR, 0x40028)) return;
    int w = Rd<int32_t>(SCR + 4), h = Rd<int32_t>(SCR + 8), pitch = Rd<int32_t>(SCR + 0xC); uint32_t buf = Rd<uint32_t>(SCR + 0x40024);
    if (pitch >= 1280) pitch /= 2;                                       // (in pixels)
    if (w != 640 || h != 480 || pitch < 640 || pitch > 4096 || !buf || !Readable((void*)(uintptr_t)buf, (size_t)pitch * 2 * 352)) return;
    if (g_cfg.dx9Output == 2) ShotPrivate();
    ShotLock(true);
    if (shotOk && shotPx.size() == 640 * 400) {
        const int X0 = 8, Y0 = 8, X1 = 468, Y1 = 352;
        for (int y = Y0; y < Y1; y++) {
            uint16_t* row = (uint16_t*)(uintptr_t)buf + (size_t)y * pitch;
            int sy = (y - Y0) * 400 / (Y1 - Y0);
            for (int x = X0; x < X1; x++) row[x] = shotPx[(size_t)sy * 640 + (x - X0) * 640 / (X1 - X0)];
        }
    }
    ShotLock(false);
}
bool GpuWorld_Draw(IDirect3DDevice9* d, int vx, int vy, int vw, int vh, int fw, int fh) {
    C = &ctxMain; drawLit = g_cfg.dx9Output == 2;
    AutoKeepFrame();                                                   // (9.37)
    perf::Begin(); double perfT0 = perf::on ? perf::Now() : 0; perf::GpuBegin(d);
    bool ok = DrawImpl(d, vx, vy, vw, vh, fw, fh);
    perf::Lap(perf::S_REST); perf::GpuEnd(); if (perf::on) perf::FrameEnd(d, perf::Now() - perfT0);
    if (ok) g_diag.worldDrawn++; else g_diag.worldFailed++;
    if (ok) FillMM6Screen();
    return ok;
}
static bool DrawImpl(IDirect3DDevice9* d, int vx, int vy, int vw, int vh, int fw, int fh) {
    if (!GpuWorld_Enabled()) { Diag_Fail(DR_WORLD, "GPU world off"); return false; }
    if (vw <= 0 || vh <= 0 || fw <= 0 || fh <= 0) { Diag_Fail(DR_WORLD, "empty viewport"); return false; }
    int where = Rd<int32_t>(mm::INDOOR_OR_OUTDOOR);
    if (where != 1 && where != 2) { Diag_Fail(DR_WORLD, "not in a map"); return false; }
    OpenFiles();
    if (!lodBmp.p) { Diag_Fail(DR_WORLD, "Data\\BITMAPS.LOD could not be opened"); return false; }
    if (d != texDev) { ReleaseAll(); texDev = d; }
    // 5.09: the game is a 32-bit program (2 - 4 GB for everything): when the textures of all the maps visited add up
    // past ~300 MB they are let go and the current map's are loaded again ("Out of memory" in MM6patch.dll otherwise)
    // (5.10: checked only when a new map is entered - 5.09 checked every frame, and a map whose own textures pass
    // 300 MB was let go and rebuilt, geometry and all, every single frame: the lag)
    {
        uint32_t key = (uint32_t)where << 28 ^ (where == 2 ? Rd<uint32_t>(mm::OUTDOOR + 216) ^ (Rd<uint32_t>(mm::OUTDOOR + 176) << 20) ^ Rd<uint32_t>(mm::OUTDOOR + 180)
                                                         : Rd<uint32_t>(mm::INDOOR + 636) ^ Rd<uint32_t>(mm::INDOOR + 624) << 12);
        static uint32_t lastKey = 0;
        if (C == &ctxMain && key != lastKey) {
            // 6.93 (9.32: 1000 MB with Large Address Aware, was 700): how much texture memory is kept between maps: 300 MB before; with MM6 Large Address Aware (4 GB to
            //  use, launch.exe sets it) 700 MB - fewer textures made again on entering a map. [Display] TextureBudgetMB
            static size_t budget = 0;
            if (!budget) {
                bool laa = false; HMODULE exe = GetModuleHandleA(NULL);
                if (exe) { const IMAGE_DOS_HEADER* dh = (const IMAGE_DOS_HEADER*)exe; const IMAGE_NT_HEADERS* nh = (const IMAGE_NT_HEADERS*)((const uint8_t*)exe + dh->e_lfanew); laa = (nh->FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) != 0; }
                int mb = GetPrivateProfileIntA("Display", "TextureBudgetMB", laa ? 1000 : 300, (ExeDirPath() + "MM6_DX9.ini").c_str());
                budget = (size_t)std::max(100, std::min(1500, mb)) * 1024 * 1024;
                Diag("GPU world: textures kept between maps up to %u MB (Large Address Aware %s)", (unsigned)(budget >> 20), laa ? "on" : "off");
            }
            if (lastKey && texBytesMain > budget) { Diag("GPU world: textures past %u MB - released on entering a new map", (unsigned)(budget >> 20)); ReleaseAll(); texDev = d; }
            lastKey = key;
        }
    }
    // the camera: MM6's own
    float px = (float)Rd<int32_t>(mm::PARTY_X), py = (float)Rd<int32_t>(mm::PARTY_X + 4), pz = (float)Rd<int32_t>(mm::PARTY_X + 8);
    float ex = (float)Rd<int32_t>(mm::CAMERA_X), ey = (float)Rd<int32_t>(mm::CAMERA_X + 4), ez = (float)Rd<int32_t>(mm::CAMERA_X + 8);
    if (fabsf(ex - px) > 200 || fabsf(ey - py) > 200 || fabsf(ez - pz - 160) > 200) { ex = px; ey = py; ez = pz + 160; }
    // 9.61: the eye from the party itself, every frame. MM6's camera block (read above) is written only when MM6 sets
    //  up its own 3D view - with the world drawn here, not every frame: the motion log of MM6 DX9 showed the eye standing
    //  still for 4 frames (130 ms) while the party already walked 72 units, then jumping after it, at every start of
    //  walking; and 25 units behind the party when standing, on it when walking - a jolt at each start and stop. Now:
    //  the party's place, MM6's eye level above it (0x908C78) and its constant step back along the facing (0x908C84).
    //  [Display] EyeFromCamera = 1: MM6's camera block as before.
    static int eyeCam = -1; if (eyeCam < 0) eyeCam = GetPrivateProfileIntA("Display", "EyeFromCamera", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
    if (!eyeCam) {
        float back = (float)Rd<int32_t>(0x908C84), lvl = (float)Rd<int32_t>(0x908C78);
        if (back < 0 || back > 400) back = 0;
        if (lvl <= 0 || lvl > 400) lvl = 160;
        float yw = Rd<int32_t>(mm::PARTY_DIR) * 3.14159265f / 1024;
        ex = px - cosf(yw) * back; ey = py - sinf(yw) * back; ez = pz + lvl;
    }
    float yaw = Rd<int32_t>(mm::PARTY_DIR) * 3.14159265f / 1024, pitch = Rd<int32_t>(mm::PARTY_LOOK) * 3.14159265f / 1024;
    {   // 9.32: mouse look - the finer view the mouse asked for (MM6 keeps whole steps of 1/2048 turn: small mouse moves
        //  went in visible ticks) while it still agrees with MM6's own
        extern volatile float g_mlYawF, g_mlPitchF; extern volatile DWORD g_mlStamp;
        bool Look_Fine(float& dir, float& look); float lfD = 0, lfL = 0;
        // 9.57: as GrayFace's patch - the view drawn is MM6's own facing of this frame, the one the party moved by, not
        //  the facing with the mouse / stick movement still to come (9.40). The motion log of GrayFace's patch showed
        //  it: there the view and the walking always agree; here the view ran up to a whole frame ahead of the direction
        //  the party was walking (at 13 - 28 frames a second a large turn), so turning while walking or strafing felt
        //  like looking one way and being pushed another. [Display] LookAhead = 1: the 9.40 way.
        // 9.68: the view is where the mouse / stick is at the moment the picture is drawn (a modern game's way: the camera
        //  never waits for the simulation). Under RTX Remix a picture takes ~55 ms and MM6's frame waits for it: drawn at
        //  MM6's facing, a mouse move waited for MM6's next frame and then a whole picture - the view trailed the hand by
        //  up to two pictures (~110 ms), the "lag". Now every raw mouse count already received is in the picture (MM6's
        //  facing plus what is still to be handed to it - Look_Fine), the walking follows on MM6's next frame as in any
        //  game. [Display] LookAhead = 0: 9.57's way (MM6's facing only).
        // 9.82: back to GrayFace's way by default - the view drawn is MM6's own facing, the one the party walks by. With
        //  his MM6patch.dll running the game this same renderer drew exactly that (neither the fine look nor the patch's
        //  late look exist there) and walking while turning felt right; with the view ahead of the facing (9.68, 9.76)
        //  the picture turned before the walk did and the party caught up in a jump every MM6 frame - the stutter when
        //  W is held while looking around, none when standing. [Display] ViewAhead = 1: the view ahead as in 9.68-9.81.
        static int lookAhead = -1; if (lookAhead < 0) lookAhead = GetPrivateProfileIntA("Display", "ViewAhead", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
        if (!lookAhead) { /* MM6's own facing, as read above */ }
        else if (Look_Fine(lfD, lfL)) { yaw = lfD * 3.14159265f / 1024; pitch = lfL * 3.14159265f / 1024; }   // (9.40: MM6's facing with what is still to come)
        else if (lookAhead && GetTickCount() - g_mlStamp < 250) {
            float yu = (float)Rd<int32_t>(mm::PARTY_DIR), pu = (float)Rd<int32_t>(mm::PARTY_LOOK), yf = g_mlYawF, pf = g_mlPitchF;
            float dy = yf - yu; while (dy > 1024) dy -= 2048; while (dy < -1024) dy += 2048;
            if (fabsf(dy) <= 1.5f) yaw = (yu + dy) * 3.14159265f / 1024;
            if (fabsf(pf - pu) <= 1.5f) pitch = pf * 3.14159265f / 1024;
        }
    }
    {   // 9.76: plus what the mouse turned since MM6's loop last took it (GrayFace's mouse look in the patch) - the view
        //  where the hand is at this moment
        typedef int (*PL_t)(float*, float*); static PL_t pl = nullptr; static bool tried = false;
        if (!tried) { tried = true; HMODULE m = GetModuleHandleA("MM6DX9.dll"); if (m) pl = (PL_t)GetProcAddress(m, "MM6DX9_PeekLook"); }
        static int va = -1; if (va < 0) va = GetPrivateProfileIntA("Display", "ViewAhead", 0, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
        float pd = 0, pp = 0; if (va && pl && pl(&pd, &pp)) { yaw += pd * 3.14159265f / 1024; pitch += pp * 3.14159265f / 1024; }
    }
    pitch = std::max(-1.45f, std::min(1.45f, pitch));   // (9.39: up to 83 degrees up / down)
    if (!eyeCam) {   // (9.68: the eye's step back along the view drawn, not MM6's facing - it turns with the view)
        float back = (float)Rd<int32_t>(0x908C84); if (back < 0 || back > 400) back = 0;
        ex = px - cosf(yaw) * back; ey = py - sinf(yaw) * back;
    }
    // 4.82: RTX Remix's picture - looking around eased a little (MM6 turns the view in steps of its game ticks; the
    // path-traced world followed every step as a jerk): the drawn view follows MM6's in about 1 / 30 s, a big jump
    // (a teleport, a map change, a fast 90 degree turn key) at once. [Display] LookSmoothing = 0 ... 100 ms (0 = off).
    // (9.41: not while the mouse / stick looks around - GrayFace's mouse look puts the view exactly where the mouse is;
    //  eased after it, the view trailed the hand by a little, a held-back feel)
    extern volatile DWORD g_mlStamp; const bool handLook = GetTickCount() - g_mlStamp < 250;
    // 9.56: the easing is off unless asked for ([Display] LookEase, ms; LookSmoothing is no longer read - its 30 ms
    //  default trailed the view behind MM6's facing while walking and turning with keys, and when the mouse or stick had
    //  just stopped the view swung from where it had been a moment before: the view and the walking drifted apart).
    //  GrayFace's patch eased nothing - the view is MM6's own facing, as it is now.
    static int lookEase = -1; if (lookEase < 0) lookEase = std::max(0, std::min(100, (int)GetPrivateProfileIntA("Display", "LookEase", 0, (ExeDirPath() + "MM6_DX9.ini").c_str())));
    {   static float tYaw = 0, tPitch = 0; tYaw = yaw; tPitch = pitch; (void)tYaw; (void)tPitch; }
    if (C == &ctxMain && g_cfg.dx9Output == 2 && lookEase > 0 && !handLook) {
        static float sYaw = 0, sPitch = 0; static bool have = false; static LARGE_INTEGER qf, ql;
        LARGE_INTEGER qn; QueryPerformanceCounter(&qn); if (!qf.QuadPart) QueryPerformanceFrequency(&qf);
        float dt = have ? (float)((double)(qn.QuadPart - ql.QuadPart) / qf.QuadPart) : 1.0f; ql = qn;
        float dy = yaw - sYaw; while (dy > 3.14159265f) dy -= 6.2831853f; while (dy < -3.14159265f) dy += 6.2831853f;
        float dp = pitch - sPitch;
        if (!have || dt > 0.25f || fabsf(dy) > 1.2f || fabsf(dp) > 0.8f) { sYaw = yaw; sPitch = pitch; have = true; }
        else {
            float k = 1.0f - expf(-dt * 1000.0f / (float)lookEase);
            sYaw += dy * k; sPitch += dp * k;
        }
        yaw = sYaw; pitch = sPitch;
    }
    // 9.56: a motion log - MM6_DX9_motion.log, the first 20 seconds of walking / looking around in each start: every
    //  frame's time, the party's place and facing, what was drawn, MM6's frame time - how even the motion really is.
    //  [Display] MotionLog = 0: none.
    if (C == &ctxMain) {
        static int ml = -1; static FILE* mf = nullptr; static int rows = 0; static double t0 = 0, tPrev = 0; static int32_t lx = 0, ly = 0, ld = 0;
        if (ml < 0) ml = GetPrivateProfileIntA("Display", "MotionLog", 1, (ExeDirPath() + "MM6_DX9.ini").c_str()) ? 1 : 0;
        LARGE_INTEGER qn, qf; QueryPerformanceCounter(&qn); QueryPerformanceFrequency(&qf); double now = (double)qn.QuadPart * 1000.0 / qf.QuadPart;
        int32_t X = Rd<int32_t>(mm::PARTY_X), Y = Rd<int32_t>(mm::PARTY_X + 4), Dd = Rd<int32_t>(mm::PARTY_DIR);
        bool moving = X != lx || Y != ly || Dd != ld || handLook;
        if (ml == 1 && moving && !mf) { mf = fopen((ExeDirPath() + "MM6_DX9_motion.log").c_str(), "w"); if (mf) { t0 = tPrev = now; fprintf(mf, "MM6 DX9 motion log (%s, patch: %s) - one line a drawn frame\nms\tframe_ms\tparty_x\tparty_y\tparty_z\tmove\tdir\tlook\tdrawn_yaw\tdrawn_pitch\thand\tmm6_dt_ticks\tmm6_dtfix\teye_x\teye_y\teye_z\n", g_marker, GetModuleHandleA("MM6DX9.dll") ? "MM6 DX9's own" : GetModuleHandleA("MM6patch.dll") ? "GrayFace's MM6patch.dll" : "none"); } }
        if (mf && rows < 1500) {
            double mv = sqrt((double)(X - lx) * (X - lx) + (double)(Y - ly) * (Y - ly));
            fprintf(mf, "%.1f\t%.1f\t%d\t%d\t%d\t%.1f\t%d\t%d\t%.2f\t%.2f\t%d\t%d\t%d\t%.0f\t%.0f\t%.0f\n", now - t0, now - tPrev, X, Y, Rd<int32_t>(mm::PARTY_X + 8), mv, Dd, Rd<int32_t>(mm::PARTY_LOOK),
                yaw * 1024 / 3.14159265f, pitch * 1024 / 3.14159265f, handLook ? 1 : 0, Rd<int32_t>(0x4D5180 + 0x1C), Rd<int32_t>(0x4D5180 + 0x20), ex, ey, ez);
            if (++rows == 1500 || now - t0 > 20000) { fclose(mf); mf = nullptr; ml = 2; rows = 1500; }
        }
        tPrev = now; lx = X; ly = Y; ld = Dd;
    }
    float S = fh / 480.0f;
    int mul = Rd<int32_t>(mm::VIEW_MUL);
    float f = mul > 0 && mul < 5000 ? mul * S : fw * 0.5f / tanf(37.5f * 3.14159265f / 180);
    int cx640 = Rd<int32_t>(mm::CENTER_X), cy640 = Rd<int32_t>(mm::CENTER_Y);
    float cx = (cx640 > 0 && cx640 < 640) ? fw * 0.5f + (cx640 - 320) * S : fw * 0.5f;
    float cy = (cy640 > 0 && cy640 < 480) ? cy640 * S : fh * 0.5f;
    // the enhancer's "True perspective"; 7.70: without the enhancer always - MM6's look up / down (0x908CA8, the mouse
    //  look of 7.67) was dropped outdoors (pitch 0, no shear either): the view only turned left and right
    bool truePersp = Gfx_Ready() ? Gfx_Get(22) == 1 : true;
    // 6.81: indoors MM6 draws - and finds what the mouse is on - with a camera of its own (0x524720, set up at 0x434480
    //  from 0x437107): the eye at the party's eye level (0x524728 x, y, z), a focal length from its 65 degree view and
    //  the view's width (0x524750, 16.16), its own centre (0x524784 / 0x524788) and the look up / down always as a real
    //  tilt. The outdoor camera's values (used here before) are stale indoors: the picture was a little off from where
    //  MM6 has every face - most of all close up and looking down, as on a panel of puzzle buttons (the clicks hit the
    //  next button). Indoors the picture now uses MM6's indoor camera itself.
    if (where != 2 && IndoorCamOn()) {
        // 6.82: the indoor view's own values, as MM6 works them out each frame (0x437107 -> 0x434480), not the camera
        //  block's (the enhancer's Full HD draws the indoor view in bands and leaves that block holding its last HD
        //  band - 6.81 saw those, found them not sane and kept the outdoor values). From MM6's 640x480 view block
        //  0x9DE398 (x1 y1 x2 y2) and its horizon fraction 0x9DE3C8: centre (x1 + x2) / 2, y2 - h * frac; focal length
        //  (w / 2) / tan(32 degrees) (its 65 degree view, halved as an integer). The eye: the camera block's when it is
        //  by the party, else the party at MM6's eye level (0x908C78) moved back along the view (0x908C84).
        int x1 = Rd<int32_t>(0x9DE398), y1 = Rd<int32_t>(0x9DE39C), x2 = Rd<int32_t>(0x9DE3A0), y2 = Rd<int32_t>(0x9DE3A4);
        int frac = Rd<int32_t>(0x9DE3C8);
        bool vOk = x1 >= 0 && y1 >= 0 && x2 > x1 + 100 && y2 > y1 + 100 && x2 < 640 && y2 < 480;
        if (!vOk) { x1 = 0; y1 = 0; x2 = 639; y2 = 479; vOk = true; }   // (6.83: the whole 640x480 view, as with the New HUD - never the outdoor focal indoors)
        if (frac <= 0 || frac >= 65536) frac = 32768;
        float ifoc = 0; int icx = 0, icy = 0;
        if (vOk) {
            int vwid = x2 - x1 + 1, vhgt = y2 - y1 + 1;
            ifoc = floorf(vwid * 0.5f / tanf(32.0f * 3.14159265f / 180.0f) + 0.5f);
            icx = (x1 + x2) / 2;
            icy = y2 - (int)(((long long)vhgt * frac) >> 16);
            if (icy < y1 - 480 || icy > y2 + 480) icy = (y1 + y2) / 2;
        }
        const uint32_t IC = 0x524720;
        float ix = (float)Rd<int32_t>(IC + 8), iy = (float)Rd<int32_t>(IC + 0xC), iz = (float)Rd<int32_t>(IC + 0x10);
        bool eyeOk = !eyeCam ? false : (fabsf(ix - px) < 400 && fabsf(iy - py) < 400 && iz - pz > 0 && iz - pz < 400);   // (9.61: from the party, every frame)
        if (!eyeOk) {
            float back = (float)Rd<int32_t>(0x908C84), lvl = (float)Rd<int32_t>(0x908C78);
            if (back < 0 || back > 400) back = 0;
            if (lvl <= 0 || lvl > 400) lvl = 160;
            float yw = Rd<int32_t>(mm::PARTY_DIR) * 3.14159265f / 1024;
            ix = px - cosf(yw) * back; iy = py - sinf(yw) * back; iz = pz + lvl;
        }
        ex = ix; ey = iy; ez = iz;
        if (vOk) { f = ifoc * S; cx = fw * 0.5f + (icx - 320) * S; cy = icy * S; }
        truePersp = true;                                             // (MM6 tilts the view indoors - the enhancer's shear is outdoors only)
        static DWORD said = 0;
        if (C == &ctxMain && GetTickCount() - said > 15000) {
            said = GetTickCount();
            Diag("GPU world: indoor camera - view %d,%d-%d,%d frac %d -> focal %.0f centre %d,%d%s; eye %.0f %.0f %.0f (%s; party %.0f %.0f %.0f); frame %dx%d scale %.3f (outdoor values: focal %d, centre %d,%d)",
                 x1, y1, x2, y2, frac, ifoc, icx, icy, vOk ? "" : " - VIEW NOT SANE, outdoor focal kept", ex, ey, ez, eyeOk ? "camera block" : "from the party", px, py, pz, fw, fh, S, mul, cx640, cy640);
        }
    }
    // 7.73: without the enhancer, looking up and down as MM6 itself does it outdoors - the horizon moves up and down,
    //  upright things stay upright - not as a real tilt. A real tilt makes upright lines meet far below or above the
    //  picture's centre; RTX Remix's picture centre is not MM6's view centre (7.61), so in MM6's view they leaned to
    //  one side, more the further one looked up or down - the world looked rolled, "drunk". RTX Remix takes this up /
    //  down shift (it refuses only a sideways one). Outdoors the clicks (ddraw.dll's picking) use the same view.
    // 7.75: the game view over the whole window (no enhancer, RTX): MM6's view's height fills the window's height (the
    //  same view up and down as MM6's), its horizon at the same height in it, the centre in the middle of the window
    const bool fullNow = (C == &ctxMain || regPass) && g_fullView && f > 1;   // (7.77: the regular Direct3D 9 mode too; 8.61: RTX mode's regular picture the same view)
    if (fullNow) {
        int bx1 = Rd<int32_t>(0x9DE398), by1 = Rd<int32_t>(0x9DE39C), bx2 = Rd<int32_t>(0x9DE3A0), by2 = Rd<int32_t>(0x9DE3A4);
        if (!(bx1 >= 0 && bx2 > bx1 + 50 && bx2 < 640 && by1 >= 0 && by2 > by1 + 50 && by2 < 480)) { bx1 = 8; by1 = 8; bx2 = 468; by2 = 351; }
        static float mainFw = 0; if (C == &ctxMain) mainFw = (float)fw;
        float ek = (C == &ctxMain || mainFw <= 0) ? 1.0f : fw / mainFw;   // (8.61: the regular picture is drawn smaller - its sides too)
        float xL = extL * ek, xR = extR * ek, xT = extT * ek, xB = extB * ek;
        float fe = xL + xR, ft = xT, fb = xB;
        float Wt = (float)fw + fe, Ht = (float)fh + ft + fb, bh = (by2 - by1 + 1) * S;
        float hv = (cy - by1 * S) / bh; if (hv < 0.1f || hv > 0.9f) hv = 0.5f;
        f = f * Ht / bh; cx = Wt * 0.5f - xL; cy = -ft + hv * Ht;
        // 8.61: the field of view (the Enhancer's 02_FOV): the focal length shortened - a wider view round the same centre.
        //  The clicks follow by themselves: the picking is drawn with this very camera (g_fullV / g_fullP)
        { static const float k[4] = {1.0f, 1.2f, 1.4f, 1.65f}; int fv = std::max(0, std::min(3, DxIni("FieldOfView", 0))); f /= k[fv]; }
        // 8.70: past about 80 degrees across, a flat picture of the world pulls things out wide towards its sides (they
        //  seemed to stretch and bend as they moved there while turning): the view across is kept within it - on a very
        //  wide window or with a wide field of view the focal length is lengthened to fit. [Display] MaxViewAcross = 60 .. 120
        if (int cap = DxIni("ViewCapAcross", 0)) { float mx = (float)std::max(60, std::min(120, cap)) * 0.5f * 3.14159265f / 180.0f;
          float half = std::max(cx, Wt - cx); float fmin = half / tanf(mx); if (f < fmin) f = fmin; }
        static DWORD said = 0;
        if (GetTickCount() - said > 30000) { said = GetTickCount(); Diag("RTX camera (whole window): focal %.0f, centre %.0f,%.0f of %.0fx%.0f (MM6's view %d,%d-%d,%d; horizon %.0f%% down), width x%.3f for square pixels", f, cx + xL, cy + ft, Wt, Ht, bx1, by1, bx2, by2, hv * 100, g_fullXFix); }
    }
    float vPitch = truePersp ? pitch : 0.0f;
    // 9.39: looking up and down is a real turn of the camera again in the game view over the whole window - not the
    //  picture slid up and down (7.73's horizon shift, kept for MM6's own small view): with the slide, looking around
    //  felt held in a flat picture, never really looking up at a tower or down at your feet. The picture's centre is in
    //  the middle of the window there, so a real tilt no longer leans the world (7.73's "drunk" look came from an
    //  off-centre view). [Display] RealTilt = 0: the slide as before
    const bool realTilt = fullNow && DxIni("RealTilt", 1) != 0;
    if (!realTilt && !Gfx_Ready() && f > 1 && (where == 2 || g_cfg.dx9Output == 2)) {   // (7.74: RTX indoors the picking too - MM6's indoor drawing is skipped there now)
        cy += f * tanf(pitch); vPitch = 0;
    }
    if (realTilt) vPitch = pitch;
    wl::Mat V = wl::ViewMatrix(ex, ey, ez, yaw, vPitch);
    // 4.98: any screen shape - the world drawn over the whole window, past the frame's own sides (the frame's 4:3 /
    // 16:9 picture stays where the enhancer puts it, the view simply goes on beyond it: no black bars)
    float eL = 0, eT = 0, eR = 0, eB = 0;
    if (C == &ctxMain) { eL = extL; eT = extT; eR = extR; eB = extB; }
    // 7.61: RTX Remix takes no camera whose picture centre is off to the side ("CameraManager: rejected an invalid
    //  camera" - it allows no sideways shear): MM6's own view (its interface round it, no enhancer) has its centre at
    //  x 238 of 640, not the middle - Remix found no camera and showed only its empty sky colour (the blue-grey view).
    //  The picture centre is put in the middle and the camera turned by the same amount instead: what MM6 has straight
    //  ahead stays where MM6 has it in its view (a few pixels off at the far edges only)
    if (C == &ctxMain && g_cfg.dx9Output == 2 && f > 1) {
        float cxC = ((float)fw + eL + eR) * 0.5f - eL, dx = cxC - cx;
        if (fabsf(dx) > 0.25f) {
            // 7.72: turned round the world's up axis (the party's facing), not the camera's own up: with the view
            //  tilted up or down, a turn round the camera's up rolled the horizon - the world swayed like drunk
            float th = atanf(dx / f);
            V = wl::ViewMatrix(ex, ey, ez, yaw - th, vPitch); cx = cxC;
            static DWORD said = 0;
            if (GetTickCount() - said > 30000) { said = GetTickCount(); Diag("RTX camera: MM6's view centre %.0f of %d - picture centred, camera turned %.1f degrees (RTX Remix takes no off-centre camera)", cxC - dx, fw, th * 57.29578f); }
        }
    }
    wl::Mat P = wl::ProjMatrix(f, cx + eL, cy + eT, (float)fw + eL + eR, (float)fh + eT + eB, 16.0f, 320000.0f);   // (7.05: far 90000 -> 320000: the far water and the sea to the horizon)
    if (fullNow) P.m[0][0] *= g_fullXFix;
    if (fullNow && C == &ctxMain) { g_fullV = V; g_fullP = P; g_fullAt = GetTickCount(); g_fullEye[0] = ex; g_fullEye[1] = ey; g_fullEye[2] = ez; g_fullEye[3] = yaw; }
    wl::Mat I = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    lastV = V; lastP = P; lastYaw = yaw; lastEx = ex; lastEy = ey;
    if (C == &ctxMain) { SetFrustum(V, P); g_animYaw = yaw; g_animX = ex; g_animY = ey; }   // (7.38; 7.40)
    if (C == &ctxMain && drawLit) { rxV = V; rxP = P; rxVX = vx; rxVY = vy; rxVW = vw; rxVH = vh; rxAt = GetTickCount(); }   // (6.03: the RTX sky drawn to match)
    // 8.62: RTX mode with the regular picture up (Select / Back): it covers the whole world, so RTX Remix is not given the
    //  world to trace underneath it - only the camera (above: the mouse still picks through it). Back to RTX Remix's
    //  picture, the world is given again from the next frame. [Display] RegularViewSkipRtx=0 keeps giving it.
    if (C == &ctxMain && drawLit && GpuWorld_RegularView() && GetTickCount() - rvAt < 400 && DxIni("RegularViewSkipRtx", 1)) {
        static DWORD said = 0; if (GetTickCount() - said > 30000) { said = GetTickCount(); Diag("Regular picture (RTX mode): RTX Remix is not given the world under it (faster)"); }
        return true;
    }

    // geometry
    static wl::Geo inGeo;
    if (where == 2) {
        uint32_t sig = MapReadySig();
        if (sig != outSig) {
            DWORD tb0 = GetTickCount();
            // 7.53: the map's geometry built once and shared - each of the three Direct3D devices (RTX Remix's, the
            //  private one for the mouse, the one for the menu picture) built the whole map again on its own (shores,
            //  sea bed, sea life, the ground made smooth: 0.1 - 1 s each, and each time the water was made again too)
            static wl::Geo sharedGeo; static uint32_t sharedSig = 0; static bool sharedOk = false;
            //  (the main one always builds its own - its ground pictures are made real while it builds; the others copy it)
            if (C != &ctxMain && sharedOk && sharedSig == sig) outGeo = sharedGeo;
            else { BuildOutdoor(outGeo); if (C == &ctxMain) { sharedGeo = outGeo; sharedSig = sig; sharedOk = true; } }
            DWORD tbMs = GetTickCount() - tb0;
            outSig = sig;
            if (outVB) { outVB->Release(); outVB = nullptr; }
            outRanges.clear();
            size_t total = 0; for (auto& kv : outGeo.tris) total += kv.second.size();
            if (total && SUCCEEDED(d->CreateVertexBuffer((UINT)(total * sizeof(wl::Vtx)), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, D3DPOOL_MANAGED, &outVB, NULL))) {
                uint8_t* p;
                if (SUCCEEDED(outVB->Lock(0, 0, (void**)&p, 0))) {
                    UINT first = 0;
                    for (auto& kv : outGeo.tris) {
                        memcpy(p + first * sizeof(wl::Vtx), kv.second.data(), kv.second.size() * sizeof(wl::Vtx));
                        outRanges.push_back({kv.first, {first, (UINT)kv.second.size()}});
                        first += (UINT)kv.second.size();
                    }
                    outVB->Unlock();
                } else { outVB->Release(); outVB = nullptr; }
            }
            Log("GPU world: outdoor map, %u triangles, %u textures%s", (unsigned)outGeo.count, (unsigned)outGeo.tris.size(), outVB ? "" : " (no vertex buffer)");
            Diag("GPU world: outdoor map built in %lu ms - %u triangles with %u textures%s (shore: %u foam, %u water-edge vertices)", (unsigned long)tbMs, (unsigned)outGeo.count, (unsigned)outGeo.tris.size(), outVB ? "" : " (no vertex buffer: drawn the slow way)", (unsigned)foamVerts.size(), (unsigned)skinVerts.size());
        }
    } else BuildIndoor(inGeo);
    perf::Lap(perf::S_SETUP);
    CollectSprites(ex, ey);
    perf::Lap(perf::S_COLLECT);
    g_diag.tris = (int)(where == 2 ? outGeo.count : inGeo.count); g_diag.sprites = (int)bills.size(); g_diag.textures = (int)texCache.size();
    if (where == 2 && !outGeo.count) Diag_Fail(DR_WORLD, "drawn, but the outdoor map gave no triangles (map data not read)");
    if (where == 1 && !inGeo.count) Diag_Fail(DR_WORLD, "drawn, but the dungeon gave no triangles (map data not read)");
    if (pickOnlyPass) return true;                                    // (7.52: only the camera and the sprites wanted)

    // states
    D3DVIEWPORT9 vp = {(DWORD)vx, (DWORD)vy, (DWORD)vw, (DWORD)vh, 0.0f, 1.0f};
    d->SetViewport(&vp);
    IDirect3DSurface9* ds = nullptr;
    bool haveZ = SUCCEEDED(d->GetDepthStencilSurface(&ds)) && ds;
    if (ds) ds->Release();
    // 8.75: DxWrapper's device without a depth buffer (render log: the town wall drawn over the houses in front of it,
    //  the castle over the trees, the sun shadows laid over people and benches - everything in the order it was drawn).
    //  The world was drawn with the depth test off then; it gets its own depth buffer, the render target's size.
    if (!haveZ && C == &ctxMain) {
        IDirect3DSurface9* rt = nullptr; D3DSURFACE_DESC rd = {};
        if (SUCCEEDED(d->GetRenderTarget(0, &rt)) && rt) { rt->GetDesc(&rd); rt->Release(); }
        if (rd.Width && rd.Height) {
            if (ownDS && (ownDSDev != d || ownDSW < rd.Width || ownDSH < rd.Height)) { if (ownDSDev == d) ownDS->Release(); ownDS = nullptr; }
            if (!ownDS) {
                if (FAILED(d->CreateDepthStencilSurface(rd.Width, rd.Height, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &ownDS, NULL))
                    && FAILED(d->CreateDepthStencilSurface(rd.Width, rd.Height, D3DFMT_D16, D3DMULTISAMPLE_NONE, 0, TRUE, &ownDS, NULL))) ownDS = nullptr;
                ownDSDev = d; ownDSW = rd.Width; ownDSH = rd.Height;
                Diag(ownDS ? "GPU world: DxWrapper's device has no depth buffer - the world's own made (%ux%u): things in front are drawn in front again"
                           : "PROBLEM: DxWrapper's device has no depth buffer and none could be made (%ux%u) - things are drawn in the order they come", rd.Width, rd.Height);
            }
            if (ownDS && SUCCEEDED(d->SetDepthStencilSurface(ownDS))) haveZ = true;
        }
    }
    D3DRECT rc = {vx, vy, vx + vw, vy + vh};
    // (4.93: outdoors the clear colour is the sky's own colour at the horizon, by time of day and clouds - RTX Remix shows
    //  it wherever no sky was drawn)
    D3DCOLOR clr = D3DCOLOR_XRGB(0, 0, 0);
    if (where == 2) {
        int64_t gt0 = Rd<int64_t>(0x908D08); int hr0 = (int)((gt0 / 256 / 60) % 24);
        const sky::Pal& p0 = sky::pals[hr0 < 5 || hr0 >= 21 ? 0 : hr0 < 8 ? 1 : hr0 < 18 ? 2 : 3];
        float c0 = wx::cur.cloud, r0 = (p0.zen[0] + p0.hor[0]) * 0.5f, g0 = (p0.zen[1] + p0.hor[1]) * 0.5f, b0 = (p0.zen[2] + p0.hor[2]) * 0.5f, l0 = r0 * 0.3f + g0 * 0.59f + b0 * 0.11f;
        r0 += (l0 * 0.8f - r0) * c0; g0 += (l0 * 0.8f - g0) * c0; b0 += (l0 * 0.85f - b0) * c0;
        clr = D3DCOLOR_XRGB((int)r0, (int)g0, (int)b0);
    }
    if (where == 2 && drawLit && rsClearAt && GetTickCount() - rsClearAt < 1000) {
        // (5.97: RTX - the painted sky's own colour; 6.04: its hue only, at the brightness of the hour - RTX Remix lights
        //  the world with this colour too, and the brighter painted colour lit the world up at night)
        auto lum = [](D3DCOLOR c) { return ((c >> 16) & 255) * 0.3f + ((c >> 8) & 255) * 0.59f + (c & 255) * 0.11f; };
        float k = lum(clr) / std::max(1.0f, lum(rsClear)); k = std::min(k, 1.0f);
        clr = D3DCOLOR_XRGB((int)(((rsClear >> 16) & 255) * k), (int)(((rsClear >> 8) & 255) * k), (int)((rsClear & 255) * k));
    }
    // (6.05: RTX - the sky is a dome in the world, added on as light of its own over this background: the background
    //  dimmed so the two together are the painted sky's own brightness)
    if (where == 2 && RtxWorldSkyOn()) clr = D3DCOLOR_XRGB((int)(((clr >> 16) & 255) * 0.55f), (int)(((clr >> 8) & 255) * 0.55f), (int)((clr & 255) * 0.55f));   // (6.07: 0.55 - it lights the shade too: 0.3 left the shadows black, 0.8 drowned the dome)
    if (skyPassMode == 1) clr = D3DCOLOR_XRGB(255, 0, 255);
    d->Clear(1, &rc, D3DCLEAR_TARGET | (haveZ ? D3DCLEAR_ZBUFFER : 0), clr, 1.0f, 0);
    d->SetVertexShader(NULL); d->SetPixelShader(NULL);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    SetMat(d, D3DTS_WORLD, I); SetMat(d, D3DTS_VIEW, V); SetMat(d, D3DTS_PROJECTION, P);
    d->SetRenderState(D3DRS_ZENABLE, haveZ ? D3DZB_TRUE : D3DZB_FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_LIGHTING, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_FOGENABLE, FALSE); d->SetRenderState(D3DRS_STENCILENABLE, FALSE); d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    // drawn at the full resolution of the target (the display / window): mipmaps plus anisotropic filtering keep the
    // textures sharp and calm at a distance
    static int aniso = -1;
    if (aniso < 0) { D3DCAPS9 caps; aniso = SUCCEEDED(d->GetDeviceCaps(&caps)) && (caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) ? std::min<int>(8, std::max<int>(1, caps.MaxAnisotropy)) : 0; }
    d->SetSamplerState(0, D3DSAMP_MINFILTER, aniso > 1 ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    if (aniso > 1) d->SetSamplerState(0, D3DSAMP_MAXANISOTROPY, aniso);
    d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    // RTX mode: lights for RTX Remix (it turns Direct3D 9's lights into its own): MM6 itself gives it none, and a
    // path-traced world without light is black. Outdoors the sun by the game's clock (a dim moon at night), indoors a
    // light at the party like a torch. Fixed-function lighting is on with a white ambient material, so the picture
    // Direct3D 9 itself would draw stays the plain textures.
    bool lit = drawLit;
    if (lit) {
        int64_t gt = Rd<int64_t>(0x908D08);                            // Game.Time: 256 a minute
        // 4.82: the sun moved every game minute - RTX Remix took each step for a new light (its light history starts
        // again: shimmering). It moves in 10-minute steps now.
        float hour = (float)((gt / 256 / 10 * 10) % (24 * 60)) / 60.0f;
        float a = (hour - 6.0f) / 12.0f * 3.14159265f;              // 6:00 east, 12:00 high in the south, 18:00 west
        float sx = cosf(a), sy = -0.35f * sinf(a), sz = sinf(a);
        bool day = sz > 0.05f;
        if (!day) { sx = 0.3f; sy = 0.2f; sz = 0.9f; }              // moonlight from above
        float sl = sqrtf(sx * sx + sy * sy + sz * sz); sx /= sl; sy /= sl; sz /= sl;
        D3DLIGHT9 L = {};
        if (where == 2) {
            L.Type = D3DLIGHT_DIRECTIONAL;
            L.Direction = {-sx, -sy, -sz};
            float k = day ? 1.0f : 0.15f;
            k *= 1.0f - 0.7f * wx::cur.cloud - 0.15f * wx::cur.storm;           // 4.93: clouds dim the sun
            // 7.22: a warm, golden, stronger sun as in shader packs (and warmer still low in the morning and evening)
            float low = day ? std::max(0.0f, 1.0f - sz / 0.5f) : 0.0f;
            k *= day ? 1.6f : 1.0f;                                         // (7.23: a strong sun - bright sunlit sides, real shade)
            if (day) L.Diffuse = {1.35f * k, (1.18f - 0.18f * low) * k, (0.92f - 0.30f * low) * k, 1};
            else L.Diffuse = {1.0f * k, 0.95f * k, 0.85f * k, 1};
        } else {
            L.Type = D3DLIGHT_POINT;
            // 4.82: the party's light moved with every step - a new light for RTX Remix every frame (shimmering, noisy
            // shadows). It stays put until the party is 128 units away, then jumps to it.
            static float lx = 1e9f, ly = 1e9f, lz = 1e9f;
            if (fabsf(ex - lx) + fabsf(ey - ly) + fabsf(ez - lz) > 128) { lx = ex; ly = ey; lz = ez; }
            L.Position = {lx, ly, lz};
            L.Range = 4000; L.Attenuation0 = 1; L.Attenuation1 = 0.0004f;
            L.Diffuse = {1.0f, 0.82f, 0.6f, 1};
        }
        L.Specular = L.Diffuse;
        d->SetLight(0, &L); d->LightEnable(0, TRUE);
        // 4.93: lightning - a bright blue-white flash over the whole world for a moment
        if (where == 2 && wx::flashK > 0.02f) {
            D3DLIGHT9 F = {}; F.Type = D3DLIGHT_DIRECTIONAL; F.Direction = {0.3f, 0.25f, -0.92f};
            float f = 3.0f * wx::flashK; F.Diffuse = {0.8f * f, 0.85f * f, 1.0f * f, 1}; F.Specular = F.Diffuse;
            d->SetLight(1, &F); d->LightEnable(1, TRUE);
        } else d->LightEnable(1, FALSE);
        // 6.74: the sky's own light - RTX Remix gets no light from MM6's sky, so everything the sun does not reach
        //  (shade under trees, the far side of a house) was nearly black. Five soft lights from the sky all round
        //  (four from high up round the compass, one from straight above), sky-blue by day, faint at night, dimmer
        //  under clouds: shade is lit from the open sky as outdoors. They stand still (no shimmering).
        //  [Display] RtxSkyFill = 0 ... 200 (percent, 100; 0 = off)
        {
            static int fillPct = -1; if (fillPct < 0) fillPct = std::max(0, std::min(200, (int)GetPrivateProfileIntA("Display", "RtxSkyFill", 60, (ExeDirPath() + "MM6_DX9.ini").c_str())));
            // 6.77: brighter (0.30 by day, 0.10 at night, a smooth twilight in between) and the four round the compass
            //  come in lower (35 degrees up) so they reach in under the trees' crowns from the side
            float tw = std::max(0.0f, std::min(1.0f, (sinf(a) + 0.15f) / 0.35f));
            float f = where == 2 ? (0.10f + 0.20f * tw) * (1.0f - 0.30f * wx::cur.cloud) * fillPct / 100.0f : 0.0f;
            f = floorf(f * 40 + 0.5f) / 40;                               // (in steps: no new lights every frame)
            // 6.98: three lights instead of five, as much light in all (fewer lights for RTX Remix to sample: less work
            //  for the graphics card) - one from above, two low from opposite sides
            static const float dirs[3][3] = {{0.0f, 0.0f, -1.0f}, {0.579f, 0.579f, -0.574f}, {-0.579f, -0.579f, -0.574f}};
            const float fk[3] = {1.4f, 1.8f, 1.8f};
            for (int i = 0; i < 3; i++) {
                if (f <= 0.001f) { d->LightEnable(2 + i, FALSE); continue; }
                D3DLIGHT9 S = {}; S.Type = D3DLIGHT_DIRECTIONAL; S.Direction = {dirs[i][0], dirs[i][1], dirs[i][2]};
                float g = f * fk[i];
                S.Diffuse = {0.80f * g, 0.90f * g, 1.10f * g, 1}; S.Specular = {0, 0, 0, 1};
                d->SetLight(2 + i, &S); d->LightEnable(2 + i, TRUE);
            }
            if (where != 2) for (int i = 2; i < 5; i++) d->LightEnable(i, FALSE);
        }
        // 6.98: MM6's own lights as real lights for RTX Remix - before, only the party's torch (indoors) and the sky lit
        //  the world; MM6's lit places (a dungeon's lamps and braziers, torches on walls, camp fires, fire pans outdoors)
        //  were only painted brighter. Indoors the map's own lights (0x5F7AA8 + 656: x y z, bits (8 = off), brightness,
        //  radius), and everywhere the burning decorations (torches, fires, braziers, lamps, candles) by their pictures'
        //  names: the nearest of them (up to 5 indoors, 3 outdoors) become warm point lights where they stand. Chosen
        //  again twice a second and only changed when the set changes, standing still (no shimmering).
        //  [Display] RtxMapLights = 0 ... 200 (percent, 100; 0 = off)
        {
            static int mlPct = -1; if (mlPct < 0) mlPct = std::max(0, std::min(200, (int)GetPrivateProfileIntA("Display", "RtxMapLights", 100, (ExeDirPath() + "MM6_DX9.ini").c_str())));
            static int maxL = -1;
            if (maxL < 0) { D3DCAPS9 caps; maxL = SUCCEEDED(d->GetDeviceCaps(&caps)) ? (int)caps.MaxActiveLights : 8; if (maxL <= 0 || maxL > 64) maxL = 8; Diag("RTX lighting: the device takes %d lights at once", maxL); }
            const int first = where == 2 ? 5 : 2, last = std::min(maxL, 8) - 1;
            struct ML { float x, y, z, r, k; };
            static std::vector<ML> chosen; static DWORD pickAt = 0; static int pickWhere = -1;
            DWORD nowL = GetTickCount();
            if (mlPct > 0 && (nowL - pickAt > 500 || pickWhere != where)) {
                pickAt = nowL; pickWhere = where;
                std::vector<ML> cand;
                if (where != 2) {
                    int nl = Rd<int32_t>(mm::INDOOR + 656); uint32_t lp = Rd<uint32_t>(mm::INDOOR + 660);
                    if (nl > 0 && nl < 4000 && Readable((void*)(uintptr_t)lp, (size_t)nl * 12))
                        for (int i = 0; i < nl; i++) {
                            const uint8_t* q = (const uint8_t*)(uintptr_t)lp + (size_t)i * 12;
                            if (Get<uint16_t>(q + 6) & 0x8) continue;
                            float br = (float)Get<int16_t>(q + 8), rad = (float)Get<int16_t>(q + 10);
                            cand.push_back({(float)Get<int16_t>(q), (float)Get<int16_t>(q + 2), (float)Get<int16_t>(q + 4), rad > 0 ? rad : 512.0f, std::max(0.35f, std::min(1.3f, 0.45f + br / 40.0f))});
                        }
                }
                for (const Bill& b : bills) {
                    if ((b.pid & 7) != 5 || !b.t) continue;
                    const std::string& nm = b.t->name;
                    if (nm.find("torch") == std::string::npos && nm.find("fire") == std::string::npos && nm.find("fyr") == std::string::npos && nm.find("brzier") == std::string::npos
                        && nm.find("brazier") == std::string::npos && nm.find("lamp") == std::string::npos && nm.find("candl") == std::string::npos && nm.find("fpan") == std::string::npos) continue;
                    cand.push_back({b.x, b.y, b.z + b.h * 0.65f, 900.0f, 1.1f});
                }
                float ex0 = ex, ey0 = ey, ez0 = ez;
                std::sort(cand.begin(), cand.end(), [&](const ML& a, const ML& c) { return (a.x - ex0) * (a.x - ex0) + (a.y - ey0) * (a.y - ey0) + (a.z - ez0) * (a.z - ez0) < (c.x - ex0) * (c.x - ex0) + (c.y - ey0) * (c.y - ey0) + (c.z - ez0) * (c.z - ez0); });
                std::vector<ML> pick;
                for (const ML& c : cand) {
                    if ((int)pick.size() >= last - first + 1) break;
                    float dd = sqrtf((c.x - ex0) * (c.x - ex0) + (c.y - ey0) * (c.y - ey0) + (c.z - ez0) * (c.z - ez0));
                    if (dd > 4000) break;
                    bool dup = false; for (const ML& p2 : pick) if (fabsf(p2.x - c.x) + fabsf(p2.y - c.y) + fabsf(p2.z - c.z) < 64) dup = true;
                    if (!dup) pick.push_back(c);
                }
                // keep the old order where the same lights are still chosen (no light moving to another slot)
                std::vector<ML> ord;
                for (const ML& o2 : chosen) for (const ML& p2 : pick) if (fabsf(o2.x - p2.x) + fabsf(o2.y - p2.y) + fabsf(o2.z - p2.z) < 1) ord.push_back(p2);
                for (const ML& p2 : pick) { bool in = false; for (const ML& o2 : ord) if (fabsf(o2.x - p2.x) + fabsf(o2.y - p2.y) + fabsf(o2.z - p2.z) < 1) in = true; if (!in) ord.push_back(p2); }
                static size_t saidN = (size_t)-1;
                if (ord.size() != saidN) { saidN = ord.size(); Diag("RTX lighting: %u of MM6's own lights near the party lit (of %u candidates)", (unsigned)ord.size(), (unsigned)cand.size()); }
                chosen.swap(ord);
            }
            if (mlPct == 0) chosen.clear();
            for (int i = first; i <= last; i++) {
                int k = i - first;
                if (k >= (int)chosen.size()) { d->LightEnable(i, FALSE); continue; }
                const ML& c = chosen[k];
                D3DLIGHT9 P = {}; P.Type = D3DLIGHT_POINT; P.Position = {c.x, c.y, c.z};
                P.Range = std::max(600.0f, std::min(3000.0f, c.r * 2.2f)); P.Attenuation0 = 1; P.Attenuation1 = 0.0009f;
                float g = c.k * mlPct / 100.0f;
                P.Diffuse = {1.0f * g, 0.74f * g, 0.45f * g, 1}; P.Specular = {0, 0, 0, 1};
                d->SetLight(i, &P); d->LightEnable(i, TRUE);
            }
        }
        D3DMATERIAL9 m = {}; m.Diffuse = {1, 1, 1, 1}; m.Ambient = {1, 1, 1, 1};
        d->SetMaterial(&m);
        d->SetRenderState(D3DRS_LIGHTING, TRUE); d->SetRenderState(D3DRS_AMBIENT, 0xFFFFFFFF);
        d->SetRenderState(D3DRS_NORMALIZENORMALS, TRUE);
        static int lastKind = -1; int kind = where == 2 ? (day ? 1 : 2) : 3;
        if (kind != lastKind) { lastKind = kind; Diag("RTX lighting: %s", kind == 1 ? "sun (by the game's clock)" : kind == 2 ? "moonlight (night)" : "a torch light at the party (indoors)"); }
    }
    // 4.93: the weather - its state, the world dimmed under clouds (without RTX Remix: lighting with a grey ambient and
    // no lights, so the textures are only darkened), fog thickening with rain, snow and sand (RTX Remix turns the fog
    // into its volumetric fog with rtx.volumetrics.enableFogRemap)
    if (C == &ctxMain) wx::Update();
    bool fogOn = false;
    if (where == 2 && g_cfg.realWeather) {
        float c = wx::cur.cloud, fl = wx::flashK;
        if (!lit && (c > 0.02f || fl > 0.02f)) {
            float k = std::min(1.0f, 1.0f - 0.38f * c - 0.12f * wx::cur.storm + 0.9f * fl);
            int g = (int)(255 * k);
            D3DMATERIAL9 m = {}; m.Diffuse = {1, 1, 1, 1}; m.Ambient = {1, 1, 1, 1}; d->SetMaterial(&m);
            for (int i = 0; i < 8; i++) d->LightEnable(i, FALSE);
            d->SetRenderState(D3DRS_LIGHTING, TRUE); d->SetRenderState(D3DRS_AMBIENT, D3DCOLOR_XRGB(g, g, std::min(255, g + 6)));
        }
        float dens = 0.04f + 0.25f * c + ((wx::Snow() || wx::Sand()) ? 0.0f : 0.55f * wx::cur.rain + 0.8f * wx::cur.storm);
        { float a = std::min(1.0f, wx::cur.rain * 1.6f);                  // (8.84: as thick as the snow / sand is - MM6 DX9's own weather grows and eases)
          if (wx::Snow()) dens += (0.5f + 0.9f * wx::cur.storm) * a;
          if (wx::Sand()) dens += 1.8f * a; }
        float fend = 70000.0f / (1.0f + 5.0f * dens), fstart = fend * (wx::Sand() ? 0.02f : 0.12f);
        int64_t gt = Rd<int64_t>(0x908D08); int hr = (int)((gt / 256 / 60) % 24);
        const sky::Pal& pp = sky::pals[hr < 5 || hr >= 21 ? 0 : hr < 8 ? 1 : hr < 18 ? 2 : 3];
        float fr = pp.hor[0], fg = pp.hor[1], fb = pp.hor[2], lum = fr * 0.3f + fg * 0.59f + fb * 0.11f, gk = std::min(1.0f, c * 0.9f);
        fr += (lum * 0.85f - fr) * gk; fg += (lum * 0.85f - fg) * gk; fb += (lum * 0.9f - fb) * gk;
        if (wx::Sand()) { fr = 186; fg = 152; fb = 104; }
        if (wx::Snow()) { fr = fr * 0.4f + 200 * 0.6f; fg = fg * 0.4f + 206 * 0.6f; fb = fb * 0.4f + 214 * 0.6f; }
        // (4.98: only in real weather - in clear weather RTX Remix's volumetric fog, driven by this fog, washed the whole
        //  view and the sky out to white)
        bool weatherFog = wx::cur.rain > 0.05f || wx::cur.storm > 0.05f || wx::cur.cloud > 0.6f || wx::Snow() || wx::Sand();
        if (weatherFog) {
        d->SetRenderState(D3DRS_FOGENABLE, TRUE); d->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR); d->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
        d->SetRenderState(D3DRS_FOGSTART, *(DWORD*)&fstart); d->SetRenderState(D3DRS_FOGEND, *(DWORD*)&fend);
        d->SetRenderState(D3DRS_FOGCOLOR, D3DCOLOR_XRGB((int)fr, (int)fg, (int)fb));
        fogOn = true;
        } else d->SetRenderState(D3DRS_FOGENABLE, FALSE);
        static DWORD lastW = 0; DWORD nw = GetTickCount();
        if (nw - lastW > 10000) { lastW = nw; Diag("Weather: clouds %.2f, rain %.2f, storm %.2f, %s%s, fog to %.0f", wx::cur.cloud, wx::cur.rain, wx::cur.storm, wx::Snow() ? "snow" : wx::Sand() ? "sand" : "rain", wx::cur.roof ? ", under a roof" : "", fend); }
    }
    bool inScene = SUCCEEDED(d->BeginScene());
    if (where != 2 && drawLit) { GpuWorld_SkyFirst(d); d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1); }
    if (where == 2) {
        if (skyPassMode != 1) DrawSky(d, V);
        if (skyPassMode == 2) { if (inScene) d->EndScene(); return true; }
        // 6.07: the textures repeat (the sky left V clamped: every wall whose texture repeats downwards showed its
        // last row smeared into stripes below the first repeat)
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
        if (skyPassMode != 1 && !shotPass && ((C == &ctxMain && !drawLit) || regPass)) fx::ShadowMask(d, ex, ey, ez);   // (8.58: the sun's shadow picture)
        else { int ci = C == &ctxMain ? 0 : 1; fx::shOk[ci] = false; }
        if (outVB) {
            d->SetStreamSource(0, outVB, 0, sizeof(wl::Vtx));
            for (auto& r : outRanges) {
                const bool rib = (r.first >> 20) == 1;                          // (5.28: a beach's edge ribbon - its picture, no cut-out)
                const bool objW = (r.first >> 20) == 2;                         // (7.45: water in wells, fountains, pools)
                Tex* t = BitmapTex(r.first & ((1 << 20) - 1)); if (!t) continue;
                bool realW = !rib && !objW && r.first == waterTexId && g_cfg.realWater;
                if (objW) {
                    if (g_cfg.realWater) { Tex* w = WaterTex(); if (w) t = w; }
                    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                    realW = true;   // (moving, the sky mirrored in it, blending ended after - as the sea)
                }
                if (realW && !objW) {
                    Tex* w = WaterTex(); if (w) t = w;
                    // 4.93: clear water - a sandy, pebbled bed a little below, seen through the water
                    Tex* bed = SeabedTex();
                    if (bed) {
                        D3DMATRIX Wd = {}; Wd._11 = Wd._22 = Wd._33 = Wd._44 = 1; Wd._43 = -120;
                        d->SetTransform(D3DTS_WORLD, &Wd);
                        d->SetTexture(0, bed->t); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
                        for (UINT k = 0; k < r.second.second; k += 3 * 20000)
                            PerfDP(d, D3DPT_TRIANGLELIST, r.second.first + k, std::min<UINT>(20000, (r.second.second - k) / 3));
                        SetMat(d, D3DTS_WORLD, I);
                    }
                    if (OneWaterOn() && !waterTris.empty()) continue;      // (7.03: the bed only - the water itself is the one surface)
                    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                }
                d->SetTexture(0, t->t);
                d->SetRenderState(D3DRS_ALPHATESTENABLE, t->cut && !rib ? TRUE : FALSE);
                if (t->cut) { d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL); }
                // 4.44: the water moves (its texture drifts slowly, as the enhancer's waves did); RTX Remix keeps the
                // texture transform, and with the water texture marked "Animated Water" in ALT+X it makes it reflect
                bool moving = r.first == waterTexId || objW;
                // 5.08: running water (the fountain's streams): their texture runs down as the enhancer scrolls it
                float flowSp = 0;
                if (!geFlow.empty() && r.first >= 0 && r.first < (int)bmpName.size()) { auto fi = geFlow.find(wl::Lower(bmpName[r.first])); if (fi != geFlow.end()) flowSp = fi->second; }
                if (flowSp > 0) {
                    // 5.09: clear running water, like the rivers' (the clear teal water texture, blended)
                    if (g_cfg.realWater) { Tex* wt2 = WaterTex(); if (wt2) { t = wt2; d->SetTexture(0, t->t); d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA); } }
                    float tsec = (GetTickCount() % 600000) / 1000.0f;
                    int th = t->uh; { auto gs = geTexSize.find(wl::Lower(bmpName[r.first])); if (gs != geTexSize.end()) th = gs->second.second; }   // (the size its coordinates use)
                    float sc = fmodf(tsec * flowSp / std::max(1, th), 1.0f);
                    D3DMATRIX m = {}; m._11 = m._22 = m._33 = m._44 = 1; m._32 = -sc;
                    d->SetTransform(D3DTS_TEXTURE0, &m);
                    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
                    moving = true;
                }
                if (moving && flowSp <= 0) {
                    float tsec = (GetTickCount() % 600000) / 1000.0f;
                    D3DMATRIX m = {}; m._11 = m._22 = m._33 = m._44 = 1; m._31 = tsec * 0.010f; m._32 = tsec * 0.006f;   // (2D: the offsets go in row 3)
                    d->SetTransform(D3DTS_TEXTURE0, &m);
                    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
                }
                // 4.91: the sky mirrored in the water (not for RTX Remix: it makes its own reflections)
                bool mirror = realW && !drawLit && g_cfg.realSky && WaterReflOn();
                if (mirror) {
                    IDirect3DCubeTexture9* cube = SkyCube(d, SkyWeatherId(SkyPal()));
                    if (cube) {
                        D3DMATRIX inv = {};                                          // camera space -> the world: the view's rotation, transposed
                        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) (&inv._11)[i * 4 + j] = V.m[j][i];
                        inv._44 = 1;
                        // (world z up -> cube y up: the cube's x, y, z = world x, z, y)
                        D3DMATRIX sw = {}; sw._11 = 1; sw._23 = 1; sw._32 = 1; sw._44 = 1;
                        D3DMATRIX m2 = {}; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int k = 0; k < 4; k++) s2 += (&inv._11)[i * 4 + k] * (&sw._11)[k * 4 + j]; (&m2._11)[i * 4 + j] = s2; }
                        d->SetTexture(1, cube);
                        d->SetTransform(D3DTS_TEXTURE1, &m2);
                        d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR);
                        d->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT3);
                        d->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(Dx9WaterLook() ? 60 : 175, 255, 255, 255));   // (4.93: more mirror-like still; 7.00: a light sheen)
                        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_BLENDFACTORALPHA);
                        d->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE); d->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
                        d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
                        d->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
                        d->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
                    } else mirror = false;
                }
                for (UINT k = 0; k < r.second.second; k += 3 * 20000)
                    PerfDP(d, D3DPT_TRIANGLELIST, r.second.first + k, std::min<UINT>(20000, (r.second.second - k) / 3));
                if (realW) d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                if (moving) d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
                if (flowSp > 0) d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                if (mirror) {
                    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE); d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
                    d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1); d->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
                    d->SetTexture(1, NULL);
                }
            }
            if (skyPassMode != 1 && !shotPass && ((C == &ctxMain && !drawLit) || regPass))   // (8.57: cloud shadows on the ground and the buildings)
                fx::CloudShadows(d, V, ex, ey, ez, [&](bool (*)(int)) {
                    for (auto& r : outRanges) {
                        if ((r.first >> 20) != 0 || r.first == waterTexId) continue;
                        Tex* t = BitmapTex(r.first & ((1 << 20) - 1)); if (!t || t->cut) continue;
                        for (UINT k = 0; k < r.second.second; k += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, r.second.first + k, std::min<UINT>(20000, (r.second.second - k) / 3));
                    }
                });
            if (skyPassMode != 1 && !shotPass && ((C == &ctxMain && !drawLit) || regPass))   // (8.58: the sun shadows on the ground)
                fx::ShadowGround(d, V, ex, ey, ez, [&]() {
                    d->SetStreamSource(0, outVB, 0, sizeof(wl::Vtx));
                    for (auto& r : outRanges) {
                        if ((r.first >> 20) != 0 || r.first == waterTexId || !terrainTex.count(r.first)) continue;
                        for (UINT k = 0; k < r.second.second; k += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, r.second.first + k, std::min<UINT>(20000, (r.second.second - k) / 3));
                    }
                });
            d->SetStreamSource(0, NULL, 0, 0);
            perf::Lap(perf::S_TERRAIN);
            DrawWater(d, ex, ey, V);
            perf::Lap(perf::S_WATER);
            // 4.92: the surf: foam running up the shore and back (three groups a little apart in time)
            // (4.97: a thin line of foam right at the shore, riding the water's lapping up the beach and back - blended,
            //  not cut out, so RTX Remix shows it right too)
            if (g_cfg.realWater && !shoreQ.empty() && !drawLit && !OneWaterOn()) {   // (5.00: not RTX Remix - white outlines and seams there; 7.03: no foam strip)
                d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
                std::map<Tex*, std::vector<wl::Vtx>> by;
                for (const ShoreQ& s : shoreQ) {
                    Tex* st = BitmapTex(s.bmp); if (!st || !st->foam) continue;
                    auto& v = by[st->foam];
                    wl::Vtx q[4]; for (int k = 0; k < 4; k++) { q[k] = s.q[k]; q[k].z += waterLap; }
                    v.push_back(q[0]); v.push_back(q[1]); v.push_back(q[2]); v.push_back(q[0]); v.push_back(q[2]); v.push_back(q[3]);
                }
                for (auto& kv : by) { d->SetTexture(0, kv.first->t); DrawTris(d, kv.second); }
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
                d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
            }
        } else for (auto& kv : outGeo.tris) { bool rib = (kv.first >> 20) == 1; Tex* t = BitmapTex(kv.first & ((1 << 20) - 1)); if (t) { d->SetTexture(0, t->t); d->SetRenderState(D3DRS_ALPHATESTENABLE, t->cut && !rib ? TRUE : FALSE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL); DrawTris(d, kv.second); } }
        d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    } else { d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
             // 6.66: the dungeon kept on the graphics card (a vertex buffer, made again only when the dungeon changes - a
             //  door moving, an animated texture) instead of sent from the game's memory every frame: the same picture
             if (C->m_inGen != inGeoGen || !C->m_inVB) {
                 if (C->m_inVB) { GWREL(C->m_inVB); C->m_inVB = nullptr; }
                 C->m_inRanges.clear(); C->m_inGen = inGeoGen;
                 size_t total = 0; for (auto& kv : inGeo.tris) total += kv.second.size();
                 if (total && SUCCEEDED(d->CreateVertexBuffer((UINT)(total * sizeof(wl::Vtx)), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, D3DPOOL_MANAGED, &C->m_inVB, NULL))) {
                     uint8_t* p;
                     if (SUCCEEDED(C->m_inVB->Lock(0, 0, (void**)&p, 0))) {
                         UINT first = 0;
                         for (auto& kv : inGeo.tris) { memcpy(p + first * sizeof(wl::Vtx), kv.second.data(), kv.second.size() * sizeof(wl::Vtx)); C->m_inRanges.push_back({kv.first, {first, (UINT)kv.second.size()}}); first += (UINT)kv.second.size(); }
                         C->m_inVB->Unlock();
                     } else { C->m_inVB->Release(); C->m_inVB = nullptr; }
                 } else C->m_inVB = nullptr;
             }
             if (C->m_inVB) {
                 d->SetStreamSource(0, C->m_inVB, 0, sizeof(wl::Vtx));
                 for (auto& r : C->m_inRanges) { Tex* t = BitmapTex(r.first); if (!t) continue; d->SetTexture(0, t->t);
                     for (UINT k = 0; k < r.second.second; k += 3 * 20000) PerfDP(d, D3DPT_TRIANGLELIST, r.second.first + k, std::min<UINT>(20000, (r.second.second - k) / 3)); }
                 d->SetStreamSource(0, NULL, 0, 0);
             } else for (auto& kv : inGeo.tris) { Tex* t = BitmapTex(kv.first); if (t) { d->SetTexture(0, t->t); DrawTris(d, kv.second); } }
             // (6.76: the lit buttons' glow, added on)
             if (!buttonGlow.empty()) if (Tex* gt = GlowTex()) {
                 DWORD ab, sb, db, zw, lt; d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_LIGHTING, &lt);
                 d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
                 d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
                 d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
                 d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
                 d->SetTexture(0, gt->t); DrawTris(d, buttonGlow);
                 d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
                 d->SetRenderState(D3DRS_ALPHABLENDENABLE, ab); d->SetRenderState(D3DRS_SRCBLEND, sb); d->SetRenderState(D3DRS_DESTBLEND, db); d->SetRenderState(D3DRS_ZWRITEENABLE, zw); d->SetRenderState(D3DRS_LIGHTING, lt);
             } }
    // sprites: upright quads facing the eye, cut out by alpha
    if (!bills.empty()) {
        d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); d->SetRenderState(D3DRS_ALPHAREF, 0x80); d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);                         // (HD sprites: calm at a distance)
        float rx = sinf(yaw), ry = -cosf(yaw);                       // the eye's right, flat
        std::sort(bills.begin(), bills.end(), [](const Bill& a, const Bill& b) { return a.t < b.t; });
        std::vector<wl::Vtx> q;
        // 4.88: decorations as solid shapes (Sprite3DMesh); the rest (monsters, items, spells) face where the eye stands,
        // not where it looks: turning the view no longer swings every sprite (and in RTX Remix its shadow) around
        bool any3D = false;
        meshBudget = 6;
        if (g_cfg.sprites3D) for (const Bill& b : bills) if (b.t && !b.o3d) {
            if ((b.pid & 7) == 5) {
                if (IsBuoy(b)) continue;                                         // (7.36: drawn as its own round body)
                if (g_cfg.realTrees && TreeMesh(d, b.t)) any3D = true;
                else if (SolidDecor() && Sprite3DMesh(d, b.t)) any3D = true;
            } else if (g_cfg.sprites3DAll && (b.lying || SolidMonsters()) && Sprite3DMesh(d, b.t, 1)) any3D = true;
        }
        DWORD spCull = D3DCULL_NONE; d->GetRenderState(D3DRS_CULLMODE, &spCull); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);   // (8.70: the plants' crossed pictures seen from both sides)
        for (size_t i = 0; i < bills.size(); i++) {
            const Bill& b = bills[i];
            if (!b.o3d && !Is3D(b) && !Is3DFacing(b) && !(g_cfg.sprites3D && IsBuoy(b))) {
                float hw = b.w * 0.5f, u0 = b.mirror ? 1.0f : 0.0f, u1 = 1 - u0;
                float bx = rx, by = ry, nx = -cosf(yaw), ny = -sinf(yaw);
                if (g_cfg.steadySprites) { float fx = b.x - ex, fy = b.y - ey, l = sqrtf(fx * fx + fy * fy); if (l > 1) { fx /= l; fy /= l; bx = fy; by = -fx; nx = -fx; ny = -fy; } }
                wl::Vtx a(b.x - bx * hw, b.y - by * hw, b.z + b.h, u0, 0), c(b.x + bx * hw, b.y + by * hw, b.z + b.h, u1, 0);
                wl::Vtx e(b.x + bx * hw, b.y + by * hw, b.z, u1, 1), g(b.x - bx * hw, b.y - by * hw, b.z, u0, 1);
                for (wl::Vtx* t : {&a, &c, &e, &g}) { t->nx = nx; t->ny = ny; t->nz = 0; }   // facing the eye
                if ((b.pid & 7) == 5 && !b.lying && IsPlantName(b.t->name) && DxIni("StillPlants", 1)) {   // (8.70: a plant: three crossed pictures fixed in the world)
                    float a0 = b.moved ? SolidTurn(b.sx, b.sy) : SolidTurn(b.x, b.y);
                    for (int k = 0; k < 3; k++) { float an = a0 + k * 1.0471976f, px = cosf(an), py = sinf(an);
                        wl::Vtx A(b.x - px * hw, b.y - py * hw, b.z + b.h, u0, 0), Cc(b.x + px * hw, b.y + py * hw, b.z + b.h, u1, 0);
                        wl::Vtx E(b.x + px * hw, b.y + py * hw, b.z, u1, 1), G(b.x - px * hw, b.y - py * hw, b.z, u0, 1);
                        for (wl::Vtx* t : {&A, &Cc, &E, &G}) { t->nx = -py; t->ny = px; t->nz = 0.35f; }
                        q.push_back(A); q.push_back(Cc); q.push_back(E); q.push_back(A); q.push_back(E); q.push_back(G); }
                } else {
                q.push_back(a); q.push_back(c); q.push_back(e); q.push_back(a); q.push_back(e); q.push_back(g);
                }
            }
            if ((i + 1 == bills.size() || bills[i + 1].t != b.t) && !q.empty()) { d->SetTexture(0, b.t->t); DrawTris(d, q); q.clear(); }
        }
        d->SetRenderState(D3DRS_CULLMODE, spCull);
        if (g_cfg.sprites3D) DrawBuoys(d, bills);                          // (7.36)
        if (any3D) {
            // 7.55: the decorations (bushes, rocks, flowers, statues - hundreds, all standing still) were one draw call
            //  each, every frame - and RTX Remix spends processor time on every draw call (it looks each one up, keeps
            //  its own record of it). Now all the decorations with the same picture are put together, already in place,
            //  into one kept vertex buffer: one draw per picture instead of one per decoration (hundreds fewer each
            //  frame), made again only when the decorations of that picture change. The same shapes, the same places.
            if (C == &ctxMain) {
                struct Batch { uint64_t sig = 0; std::vector<wl::Vtx> v; DynVB vb; uint32_t ver = 0; DWORD seen = 0; };
                static std::map<Tex*, Batch> batches; static DWORD frameN = 0; frameN++;
                static unsigned batchGen = 0;                             // (8.72: keyed by textures let go of since: emptied)
                if (batchGen != g_texGen) { batchGen = g_texGen; for (auto& kv : batches) if (kv.second.vb.vb && kv.second.vb.dev == d) kv.second.vb.vb->Release(); batches.clear(); }
                size_t i0 = 0;
                while (i0 < bills.size()) {
                    size_t i1 = i0; Tex* t = bills[i0].t;
                    while (i1 < bills.size() && bills[i1].t == t) i1++;
                    uint64_t sig = 1469598103934665603ull; size_t cnt = 0;
                    for (size_t i = i0; i < i1; i++) { const Bill& b = bills[i]; if (!Is3D(b) || IsTree(b) || IsBuoy(b)) continue; cnt++;
                        float k[6] = {b.x, b.y, b.z, b.w, b.h, b.mirror ? 1.0f : 0.0f}; const uint8_t* pb = (const uint8_t*)k; for (int j = 0; j < 24; j++) { sig ^= pb[j]; sig *= 1099511628211ull; } }
                    if (cnt && t && !t->meshCpu.empty()) {
                        Batch& bt = batches[t]; bt.seen = frameN;
                        if (bt.sig != sig || bt.v.empty()) {
                            bt.sig = sig; bt.v.clear(); bt.v.reserve(cnt * t->meshCpu.size()); bt.ver++;
                            for (size_t i = i0; i < i1; i++) { const Bill& b = bills[i]; if (!Is3D(b) || IsTree(b) || IsBuoy(b)) continue;
                                float a = b.moved ? SolidTurn(b.sx, b.sy) : SolidTurn(b.x, b.y), ca = cosf(a), sa = sinf(a), sxw = b.mirror ? -b.w : b.w;
                                float m11 = sxw * ca, m12 = sxw * sa, m21 = -b.w * sa, m22 = b.w * ca, m33 = b.h;
                                float det = m11 * m22 - m12 * m21; if (fabsf(det) < 1e-9f) continue;
                                // (normals by the inverse transpose of the 2 x 2 turn-and-scale, and 1 / height upwards)
                                float i11 = m22 / det, i12 = -m12 / det, i21 = -m21 / det, i22 = m11 / det;
                                for (const wl::Vtx& q : t->meshCpu) {
                                    wl::Vtx o = q;
                                    o.x = q.x * m11 + q.y * m21 + b.x; o.y = q.x * m12 + q.y * m22 + b.y; o.z = q.z * m33 + b.z;
                                    float nx = q.nx * i11 + q.ny * i12, ny = q.nx * i21 + q.ny * i22, nz = q.nz / m33, nl = sqrtf(nx * nx + ny * ny + nz * nz);
                                    if (nl > 1e-9f) { o.nx = nx / nl; o.ny = ny / nl; o.nz = nz / nl; }
                                    bt.v.push_back(o);
                                }
                            }
                        }
                        SetMat(d, D3DTS_WORLD, I);
                        d->SetTexture(0, t->t);
                        DrawKept(d, bt.vb, bt.v, bt.ver, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
                    }
                    i0 = i1;
                }
                for (auto it = batches.begin(); it != batches.end();) { if (frameN - it->second.seen > 600) { if (it->second.vb.vb) it->second.vb.vb->Release(); it = batches.erase(it); } else ++it; }
                d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
            } else
            for (const Bill& b : bills) if (Is3D(b) && !IsTree(b) && !IsBuoy(b)) { d->SetTexture(0, b.t->t); DrawSprite3D(d, b); }
            for (const Bill& b : bills) if (Is3DFacing(b)) { d->SetTexture(0, b.t->t); DrawSpriteFacing(d, b, ex, ey); }
            DrawTrees(d, bills);
            d->SetStreamSource(0, NULL, 0, 0);
            SetMat(d, D3DTS_WORLD, I);
        }
        DrawObjects3D(d);                                                  // (8.48)
    }
    perf::Lap(perf::S_SPRITES);
    if (where == 2 && !shotPass) DrawGrass(d, ex, ey, yaw);
    perf::Lap(perf::S_GRASS);
    if (where == 2 && skyPassMode != 1 && !shotPass) DrawReeds(d, ex, ey);
    if (where == 2 && skyPassMode != 1 && !shotPass && (C == &ctxMain || regPass)) wild::Draw(d, ex, ey, ez, yaw);   // (8.54)
    if (where == 2 && skyPassMode != 1 && !shotPass && ((C == &ctxMain && !drawLit) || regPass)) { fx::Occlusion(d, ex, ey); fx::Splashes(d, ex, ey, yaw); fx::FireLights(d, ex, ey, yaw); fx::Mist(d, ex, ey, ez); fx::Ambient(d, ex, ey, ez, yaw); fx::Flare(d, V, P, ex, ey, ez); }   // (8.56 / 8.57: the regular picture's effects)
    perf::Lap(perf::S_REEDS);           // (6.55)                          // (6.02: in the sky check too - the sky was laid over grass)
    if (where == 2 && !shotPass) DrawClouds3D(d, ex, ey, ez);                       // (5.98: RTX - the clouds as 3D shapes)
    if (where == 2 && RtxWorldSkyOn()) DrawSkyWorld(d, ex, ey, ez);   // (5.94 / 6.05: the sky as a dome in the world, behind everything)
    if (where == 2 && g_cfg.realWeather && !shotPass) DrawPrecip(d, ex, ey, ez);
    perf::Lap(perf::S_SKY);
    if (fogOn) d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    if (inScene) d->EndScene();
    d->SetTexture(0, NULL);
    if (lit) { for (int i = 0; i < 8; i++) d->LightEnable(i, FALSE); d->SetRenderState(D3DRS_LIGHTING, FALSE); }
    return true;
}

// called by the bridge script (Scripts\General\MM6DX9Bridge.lua) with the frame in the shared block
void GpuWorld_KeyFromShared(int32_t buf, int32_t w, int32_t h, int32_t pitch) { GpuWorld_KeyFrame((uint16_t*)(uintptr_t)(uint32_t)buf, w, h, pitch); }

// ================================================================ 4.29: the enhancer's Full HD world on the graphics card
// With GrayFace's patch and the Graphics Enhancer, MM6's own software renderer draws the Full HD world on the CPU into
// the enhancer's HD buffers (colour 565 and MM6's 32-bit reference / depth buffer: depth << 16 | object reference, the
// latter is how MM6 knows what is under the mouse). Here it is drawn on the graphics card instead, through Direct3D 9
// on a private device (its own, never RTX Remix's): the same world as the GPU world, into an offscreen picture of the
// HD size, plus a second pass with a small shader that writes each pixel's object reference and depth. Both are read
// back into the enhancer's buffers; MM6's CPU render of the HD world is skipped (MM6GE_57_FullHD.lua, one line added
// by launch.exe; the bridge script calls MM6DX9_HDWorld). Outdoors only - indoors stays on the CPU (MM6 marks the
// rooms it draws as seen for the map). Off = the enhancer's own CPU render, as before.
extern volatile bool g_privateDeviceCreate;
namespace hdw {
static HMODULE sysD3d = nullptr; static IDirect3D9* d3d = nullptr; static IDirect3DDevice9* dev = nullptr; static HWND wnd = nullptr;
static IDirect3DSurface9 *colRT = nullptr, *pickRT = nullptr, *ds = nullptr, *colSys = nullptr, *pickSys = nullptr;
static int W = 0, H = 0; static bool failed = false;
static IDirect3DVertexShader9* vs = nullptr; static IDirect3DPixelShader9* ps = nullptr; static IDirect3DVertexDeclaration9* decl = nullptr;
struct PV { float x, y, z, pid, u, v; };
static std::vector<PV> pickTris; static uint32_t pickSig = 0;

static const char* VS_SRC =
    "row_major float4x4 WVP : register(c0); row_major float4x4 WV : register(c4);\n"
    "struct I { float3 p : POSITION; float pid : TEXCOORD0; float2 uv : TEXCOORD1; };\n"
    "struct O { float4 p : POSITION; float2 uv : TEXCOORD0; float2 pz : TEXCOORD1; };\n"
    "O main(I i) { O o; float4 q = float4(i.p, 1); o.p = mul(q, WVP); o.uv = i.uv; o.pz = float2(i.pid, mul(q, WV).z); return o; }\n";
static const char* PS_SRC =
    "sampler s : register(s0); float4 cut : register(c0);\n"
    "float4 main(float2 uv : TEXCOORD0, float2 pz : TEXCOORD1) : COLOR {\n"
    "  if (cut.x > 0.5) clip(tex2D(s, uv).a - 0.5);\n"
    "  float pid = pz.x + 0.5; float ph = floor(pid / 256); float pl = floor(pid - ph * 256);\n"
    "  float z = clamp(pz.y, 0, 65535); float zh = floor(z / 256); float zl = floor(z - zh * 256);\n"
    "  return float4(zl, ph, pl, zh) / 255.0; }\n";       // A8R8G8B8 read back: zh << 24 | zl << 16 | ph << 8 | pl

static void ReleaseTargets() {
    IDirect3DSurface9* a[5] = {colRT, pickRT, ds, colSys, pickSys};
    colRT = pickRT = ds = colSys = pickSys = nullptr; W = H = 0;
    for (auto* x : a) if (x) x->Release();
}
static bool Compile(const char* src, const char* prof, std::vector<char>& out) {
    static HMODULE dc = nullptr;
    if (!dc) dc = LoadLibraryA("d3dcompiler_47.dll");
    if (!dc) dc = LoadLibraryA("d3dcompiler_43.dll");
    typedef HRESULT(WINAPI * Comp_t)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
    Comp_t f = dc ? (Comp_t)GetProcAddress(dc, "D3DCompile") : nullptr;
    if (!f) { Diag("Full HD on the graphics card: no shader compiler (d3dcompiler_47.dll) - the enhancer draws on the CPU"); return false; }
    ID3DBlob *code = nullptr, *err = nullptr;
    HRESULT hr = f(src, strlen(src), "mm6dx9", nullptr, nullptr, "main", prof, 0, 0, &code, &err);
    if (FAILED(hr) || !code) {
        Diag("Full HD on the graphics card: shader %s failed: %s", prof, err ? (const char*)err->GetBufferPointer() : "?");
        if (err) err->Release(); if (code) code->Release(); return false;
    }
    out.assign((const char*)code->GetBufferPointer(), (const char*)code->GetBufferPointer() + code->GetBufferSize());
    code->Release(); if (err) err->Release();
    return true;
}
static bool Init() {
    if (dev) return true;
    if (failed) return false;
    failed = true;                                       // (until it worked)
    char sys[MAX_PATH]; GetSystemDirectoryA(sys, MAX_PATH);
    // 4.33: Windows' own d3d9.dll under another name. Loaded by its own path it came back as the d3d9.dll already in
    // the process - RTX Remix's in RTX mode (the device then went to RTX Remix and the game hung). A copy named
    // mm6dx9_d3d9.dll in %TEMP%\MM6DX9 is a module of its own: Windows' Direct3D 9 on the graphics card, next to RTX Remix.
    {
        char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
        std::string dirT = std::string(tmp) + "MM6DX9", copy = dirT + "\\mm6dx9_d3d9.dll", src = std::string(sys) + "\\d3d9.dll";
        CreateDirectoryA(dirT.c_str(), NULL);
        WIN32_FILE_ATTRIBUTE_DATA a = {}, b = {};
        bool have = GetFileAttributesExA(copy.c_str(), GetFileExInfoStandard, &a) && GetFileAttributesExA(src.c_str(), GetFileExInfoStandard, &b)
                    && a.nFileSizeLow == b.nFileSizeLow && a.nFileSizeHigh == b.nFileSizeHigh;
        if (!have) CopyFileA(src.c_str(), copy.c_str(), FALSE);
        sysD3d = LoadLibraryA(copy.c_str());
        if (!sysD3d && g_cfg.dx9Output != 2) sysD3d = LoadLibraryA(src.c_str());
        if (sysD3d && sysD3d == GetModuleHandleA("d3d9.dll") && g_cfg.dx9Output == 2) sysD3d = nullptr;   // never RTX Remix's
    }
    typedef IDirect3D9*(WINAPI * Create_t)(UINT);
    Create_t cr = sysD3d ? (Create_t)GetProcAddress(sysD3d, "Direct3DCreate9") : nullptr;
    d3d = cr ? cr(D3D_SDK_VERSION) : nullptr;
    if (!d3d) { Diag("Full HD on the graphics card: Windows' d3d9.dll not usable"); return false; }
    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "MM6DX9HDWorld";
    RegisterClassA(&wc);
    wnd = CreateWindowA("MM6DX9HDWorld", "", WS_POPUP, 0, 0, 16, 16, NULL, NULL, wc.hInstance, NULL);
    D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferWidth = 16; pp.BackBufferHeight = 16;
    pp.BackBufferFormat = D3DFMT_UNKNOWN; pp.hDeviceWindow = wnd; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    DWORD fl = D3DCREATE_MULTITHREADED | D3DCREATE_FPU_PRESERVE;
    // (4.32: Windows hands back the d3d9.dll already loaded - RTX Remix's in RTX mode: the 4.30 render log showed this
    //  device taken for RTX Remix's own "back buffer 16x16" and one frame taking 28 s. Not done in RTX mode any more,
    //  and the device hook leaves it alone.)
    g_privateDeviceCreate = true;
    if (FAILED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, wnd, fl | D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev))
        && FAILED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, wnd, fl | D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev))) {
        dev = nullptr; g_privateDeviceCreate = false; Diag("Full HD on the graphics card: no Direct3D 9 device"); return false;
    }
    g_privateDeviceCreate = false;
    std::vector<char> vb, pb;
    if (!Compile(VS_SRC, "vs_2_0", vb) || !Compile(PS_SRC, "ps_2_0", pb)
        || FAILED(dev->CreateVertexShader((const DWORD*)vb.data(), &vs)) || FAILED(dev->CreatePixelShader((const DWORD*)pb.data(), &ps))) {
        dev->Release(); dev = nullptr; return false;
    }
    D3DVERTEXELEMENT9 el[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_FLOAT1, 0, D3DDECLUSAGE_TEXCOORD, 0},
                              {0, 16, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 1}, D3DDECL_END()};
    if (FAILED(dev->CreateVertexDeclaration(el, &decl))) { dev->Release(); dev = nullptr; return false; }
    failed = false;
    Diag("Full HD on the graphics card: private Direct3D 9 device ready");
    return true;
}
static bool Targets(int w, int h) {
    if (colRT && W == w && H == h) return true;
    ReleaseTargets();
    if (FAILED(dev->CreateRenderTarget(w, h, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &colRT, NULL))
        || FAILED(dev->CreateRenderTarget(w, h, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &pickRT, NULL))
        || FAILED(dev->CreateDepthStencilSurface(w, h, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &ds, NULL))
        || FAILED(dev->CreateOffscreenPlainSurface(w, h, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &colSys, NULL))
        || FAILED(dev->CreateOffscreenPlainSurface(w, h, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &pickSys, NULL))) {
        ReleaseTargets(); Diag("Full HD on the graphics card: no %dx%d pictures on the card", w, h); return false;
    }
    W = w; H = h;
    return true;
}
// outdoor pick geometry: terrain (reference 0) and every model facet (model << 6 | facet) << 3 | 6
// 4.56: indoors - every visible face of the dungeon with MM6's reference (face << 3 | 6)
static void BuildPickIndoor() {
    int nv = Rd<int32_t>(mm::INDOOR + 624), nf = Rd<int32_t>(mm::INDOOR + 632);
    uint32_t vp = Rd<uint32_t>(mm::INDOOR + 628), fp = Rd<uint32_t>(mm::INDOOR + 636);
    uint32_t sig = vp ^ (fp << 7) ^ (uint32_t)nf ^ ((uint32_t)nv << 16) ^ 0x5A5A0001u;
    if (sig == pickSig && !pickTris.empty()) return;
    pickSig = sig; pickTris.clear();
    if (nv <= 0 || nf <= 0 || nv > 100000 || nf > 8191) return;
    if (!Readable((void*)(uintptr_t)vp, (size_t)nv * 6) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x50)) return;
    const int16_t* V = (const int16_t*)(uintptr_t)vp;
    for (int i = 0; i < nf; i++) {
        const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)i * 0x50;
        uint32_t bits = Get<uint32_t>(f + 0x1C);
        int n = f[0x4D];
        if ((bits & (wl::FB_INVISIBLE | wl::FB_PORTAL)) || n < 3 || n > 64) continue;
        const uint16_t* ids = (const uint16_t*)(uintptr_t)Get<uint32_t>(f + 0x20);
        if (!Readable(ids, n * 2)) continue;
        float pid = (float)((i << 3) | 6);
        PV p[64]; bool ok = true;
        for (int k = 0; k < n; k++) { int vi = ids[k]; if (vi >= nv) { ok = false; break; } p[k] = {(float)V[vi * 3], (float)V[vi * 3 + 1], (float)V[vi * 3 + 2], pid, 0, 0}; }
        if (!ok) continue;
        for (int q = 1; q + 1 < n; q++) { pickTris.push_back(p[0]); pickTris.push_back(p[q]); pickTris.push_back(p[q + 1]); }
    }
}
static void BuildPick() {
    uint32_t sig = MapReadySig();
    if (sig == pickSig && !pickTris.empty()) return;
    pickSig = sig; pickTris.clear();
    // terrain: the heights, every cell (no textures needed)
    uint32_t hm = Rd<uint32_t>(mm::OUTDOOR + 180);
    if (Readable((void*)(uintptr_t)hm, 16384)) {
        const uint8_t* hgt = (const uint8_t*)(uintptr_t)hm;
        auto Hh = [&](int x, int y) { return (float)hgt[y * 128 + x] * 32; };
        for (int y = 0; y < 127; y++)
            for (int x = 0; x < 127; x++) {
                float x0 = (float)(x - 64) * 512, x1 = x0 + 512, y0 = (float)(64 - y) * 512, y1 = y0 - 512;
                PV a = {x0, y0, Hh(x, y), 0, 0, 0}, b = {x1, y0, Hh(x + 1, y), 0, 0, 0}, c = {x1, y1, Hh(x + 1, y + 1), 0, 0, 0}, d = {x0, y1, Hh(x, y + 1), 0, 0, 0};
                pickTris.push_back(a); pickTris.push_back(b); pickTris.push_back(c);
                pickTris.push_back(a); pickTris.push_back(c); pickTris.push_back(d);
            }
    }
    int nm = Rd<int32_t>(mm::OUTDOOR + 176); uint32_t models = Rd<uint32_t>(mm::OUTDOOR + 216);
    if (nm <= 0 || nm > 1000 || !Readable((void*)(uintptr_t)models, (size_t)nm * 0xBC)) return;
    for (int k = 0; k < nm; k++) {
        const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
        int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C);
        uint32_t vp = Get<uint32_t>(b + 0x48), fp = Get<uint32_t>(b + 0x54);
        if (nv <= 0 || nf <= 0 || nv > 10000 || nf > 10000) continue;
        if (!Readable((void*)(uintptr_t)vp, (size_t)nv * 12) || !Readable((void*)(uintptr_t)fp, (size_t)nf * 0x134)) continue;
        const uint8_t* verts = (const uint8_t*)(uintptr_t)vp;
        for (int i = 0; i < nf && i < 64; i++) {
            const uint8_t* f = (const uint8_t*)(uintptr_t)fp + (size_t)i * 0x134;
            uint32_t bits = Get<uint32_t>(f + 0x1C);
            int n = f[0x12E];
            if ((bits & (wl::FB_INVISIBLE | wl::FB_PORTAL)) || n < 3 || n > 20) continue;
            // MM6's 16-bit ref: (model * 64 + facet) * 8 | 6; models 128..511 (the enhancer's raised limit, 39_ModelLimit)
            // as kinds 7, 4, 1 counted from 128, 256, 384
            static const int kinds[4] = {6, 7, 4, 1};
            int grp = k >> 7; if (grp > 3) continue;
            float pid = (float)(((((k & 127) << 6) | i) << 3) | kinds[grp]);
            PV p[20]; bool ok = true;
            for (int q = 0; q < n; q++) {
                int vi = Get<int16_t>(f + 0x20 + 2 * q);
                if (vi < 0 || vi >= nv) { ok = false; break; }
                const uint8_t* v = verts + (size_t)vi * 12;
                p[q] = {(float)Get<int32_t>(v), (float)Get<int32_t>(v + 4), (float)Get<int32_t>(v + 8), pid, 0, 0};
            }
            if (!ok) continue;
            for (int q = 1; q + 1 < n; q++) { pickTris.push_back(p[0]); pickTris.push_back(p[q]); pickTris.push_back(p[q + 1]); }
        }
    }
}
static wl::Mat Mul(const wl::Mat& a, const wl::Mat& b) {
    wl::Mat r = {};
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s2 = 0; for (int k = 0; k < 4; k++) s2 += a.m[i][k] * b.m[k][j]; r.m[i][j] = s2; }
    return r;
}
static void DrawPV(const std::vector<PV>& v) {
    for (size_t i = 0; i + 2 < v.size(); i += 3 * 20000)
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)std::min<size_t>(20000, (v.size() - i) / 3), &v[i], sizeof(PV));
}
}  // namespace hdw

// (never while a map loads: only once the game has shown world frames for a while; 4.33: in RTX mode too - the private
//  device is Windows' own Direct3D 9 now, see Init)
static DWORD hdWorldSince = 0;
bool GpuWorld_HDOn() { return GpuWorld_Enabled() && g_cfg.hdGpu; }
// the picking picture (object reference + depth of every pixel) into pickRT-like target rt, size w x h, with the camera
// of the last DrawImpl on this device
static void DrawPickScene(IDirect3DSurface9* rt, int where, int w, int h) {
    using namespace hdw;
    if (where == 2) BuildPick(); else BuildPickIndoor();
    dev->SetRenderTarget(0, rt);
    D3DVIEWPORT9 vp = {0, 0, (DWORD)w, (DWORD)h, 0.0f, 1.0f}; dev->SetViewport(&vp);
    dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_ARGB(255, 255, 0, 0), 1.0f, 0);   // nothing: depth 65535, ref 0
    wl::Mat useV = lastV, WVP = Mul(lastV, lastP);
    // 7.75: the game view over the whole window - MM6 looks up what is under its mouse in its own 3D view (8,8 - 468,351):
    //  the whole window's view is laid into that box (the mouse is moved to match, companion.cpp), so a click anywhere
    //  on the world finds what is drawn there
    // 7.82: laid out the way GrayFace hands MM6 its mouse: MM6's point m is the window's point q = GrayFace's box (where
    //  it takes the mouse) + m scaled to it, and the world drawn at q is what the picking buffer holds at m - so a click
    //  anywhere on MM6's 3D view area lands on what is drawn under the cursor, with no mouse moved at all (7.75 - 7.81
    //  squeezed the whole window's view into MM6's 3D view box and moved the mouse to match: GrayFace hands MM6 its
    //  point its own way, the move never reached MM6 and every click looked at the wrong spot)
    if (g_fullView && w == 640 && h == 480 && GetTickCount() - g_fullAt < 500 && g_fullCW > 0 && g_fullCH > 0 && g_fullGf.right > g_fullGf.left && g_fullGf.bottom > g_fullGf.top) {
        float W = (float)g_fullCW, H = (float)g_fullCH, Bw = (float)(g_fullGf.right - g_fullGf.left), Bh = (float)(g_fullGf.bottom - g_fullGf.top);
        float ax = W / Bw, bxo = (W - 2.0f * g_fullGf.left) / Bw - 1, ay = H / Bh, byo = 1 - (H - 2.0f * g_fullGf.top) / Bh;
        wl::Mat P2 = g_fullP;
        for (int i = 0; i < 4; i++) { P2.m[i][0] = ax * g_fullP.m[i][0] + bxo * g_fullP.m[i][3]; P2.m[i][1] = ay * g_fullP.m[i][1] + byo * g_fullP.m[i][3]; }
        useV = g_fullV; WVP = Mul(g_fullV, P2);
        g_pickUsedFull = 1; memcpy(g_pickEye, g_fullEye, sizeof g_pickEye);
    } else { g_pickUsedFull = 0; g_pickEye[0] = lastEx; g_pickEye[1] = lastEy; g_pickEye[2] = 0; g_pickEye[3] = lastYaw; }
    g_pickAt = GetTickCount();
    dev->SetVertexShader(vs); dev->SetPixelShader(ps); dev->SetVertexDeclaration(decl);
    dev->SetVertexShaderConstantF(0, &WVP.m[0][0], 4); dev->SetVertexShaderConstantF(4, &useV.m[0][0], 4);
    float cut0[4] = {0, 0, 0, 0}, cut1[4] = {1, 0, 0, 0};
    dev->SetPixelShaderConstantF(0, cut0, 1);
    dev->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE); dev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE); dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    if (SUCCEEDED(dev->BeginScene())) {
        DrawPV(pickTris);
        // sprites (cut out by their pictures, as MM6 picks them)
        dev->SetPixelShaderConstantF(0, cut1, 1);
        dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT); dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT); dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        std::vector<PV> q;
        for (const Bill& b : bills) {
            float rx = sinf(lastYaw), ry = -cosf(lastYaw);
            if (g_cfg.steadySprites || Is3D(b)) { float fx = b.x - lastEx, fy = b.y - lastEy, l = sqrtf(fx * fx + fy * fy); if (l > 1) { rx = fy / l; ry = -fx / l; } }
            float hw = b.w * 0.5f, u0 = b.mirror ? 1.0f : 0.0f, u1 = 1 - u0, pid = (float)b.pid;
            PV a = {b.x - rx * hw, b.y - ry * hw, b.z + b.h, pid, u0, 0}, c = {b.x + rx * hw, b.y + ry * hw, b.z + b.h, pid, u1, 0};
            PV e = {b.x + rx * hw, b.y + ry * hw, b.z, pid, u1, 1}, g = {b.x - rx * hw, b.y - ry * hw, b.z, pid, u0, 1};
            if (b.lying && g_cfg.sprites3D && g_cfg.sprites3DAll && b.t && b.t->mesh) {   // (5.84: where it lies, flat)
                float ca = cosf(b.ang), sa = sinf(b.ang), hh = b.h * 0.5f, z0 = b.z + 2;
                float wx = ca * hw, wy = sa * hw, hx = -sa * hh, hy = ca * hh;
                a = {b.x - wx + hx, b.y - wy + hy, z0, pid, u0, 0}; c = {b.x + wx + hx, b.y + wy + hy, z0, pid, u1, 0};
                e = {b.x + wx - hx, b.y + wy - hy, z0, pid, u1, 1}; g = {b.x - wx - hx, b.y - wy - hy, z0, pid, u0, 1};
            }
            q.clear(); q.push_back(a); q.push_back(c); q.push_back(e); q.push_back(a); q.push_back(e); q.push_back(g);
            dev->SetTexture(0, b.t ? b.t->t : NULL);
            DrawPV(q);
        }
        dev->SetTexture(0, NULL);
        dev->EndScene();
    }
    dev->SetVertexShader(NULL); dev->SetPixelShader(NULL);
}
// draws the outdoor HD world into the enhancer's buffers; false = not done (the enhancer draws it on the CPU)
static std::vector<uint32_t> g_pickSave; static int g_pickSaveW = 0, g_pickSaveH = 0, g_pickSavePitch = 0; static uint32_t g_pickSaveRef = 0; static DWORD g_pickSaveAt = 0;
static volatile LONG g_pickRestored = 0;
int GpuWorld_RestorePick() {
    uint32_t ref = Rd<uint32_t>(0x9B1090);
    if (!GpuWorld_Enabled() || g_pickSave.empty() || !ref || ref != g_pickSaveRef || GetTickCount() - g_pickSaveAt > 400) return 0;
    if (!Readable((void*)(uintptr_t)ref, (size_t)g_pickSavePitch * 4 * (g_pickSaveH - 1) + g_pickSaveW * 4)) return 0;
    for (int y = 0; y < g_pickSaveH; y++) memcpy((uint8_t*)(uintptr_t)ref + (size_t)y * g_pickSavePitch * 4, &g_pickSave[(size_t)y * g_pickSaveW], (size_t)g_pickSaveW * 4);
    InterlockedIncrement(&g_pickRestored);
    return 1;
}
LONG GpuWorld_PickRestored() { return g_pickRestored; }
bool GpuWorld_HDWorld(int w, int h, int pitch, uint32_t colBuf, uint32_t refBuf) {
    using namespace hdw;
    static DWORD lastDiag = 0;
    static DWORD whyAt = 0;                                           // 7.69: why not, in the render log (10 s)
    auto no = [&](const char* m) { if (GetTickCount() - whyAt > 10000) { whyAt = GetTickCount(); Diag("Full HD / MM6's picking on the graphics card: not done - %s (%dx%d pitch %d)", m, w, h, pitch); } return false; };
    // (7.71: MM6's own 640x480 view, without the enhancer - MM6DX9Bridge.lua skips MM6's drawing of it: needs only the
    //  GPU world; FullHDOnGraphicsCard is the enhancer's Full HD world's own switch - it was 0 here and every frame went
    //  back to MM6's drawing on the processor)
    const bool ownView = w == 640 && h == 480;
    if (!(ownView ? GpuWorld_Enabled() : GpuWorld_HDOn())) return no(ownView ? "the GPU world is off" : "off ([General] FullHDOnGraphicsCard=0, or the GPU world off)");
    int where = Rd<int32_t>(mm::INDOOR_OR_OUTDOOR);
    static int lastWhere = 0;
    if (where != lastWhere) { lastWhere = where; hdWorldSince = 0; }
    if (where != 1 && where != 2) { hdWorldSince = 0; return false; }   // (4.56: indoors too)
    if (g_diag.worldDrawn == 0 && !hdWorldSince) return false;        // the GPU world itself not drawing yet (loading)
    if (!hdWorldSince) hdWorldSince = GetTickCount();
    if (GetTickCount() - hdWorldSince < 3000) return false;           // the map settled first
    if (w < 640 || h < 480 || w > 4096 || h > 2160 || pitch < w) return no("buffer size not sane");
    if (!Readable((void*)(uintptr_t)colBuf, (size_t)pitch * 2 * (h - 1) + w * 2) || !Readable((void*)(uintptr_t)refBuf, (size_t)pitch * 4 * (h - 1) + w * 4)) return no("MM6's buffers not readable");
    if (!Init() || !Targets(w, h)) return no("our own Direct3D 9 device or its pictures could not be made");
    if (dev->TestCooperativeLevel() != D3D_OK) return no("our own device lost");
    // 4.81: RTX Remix output - this whole pass (the HD world drawn and read back for MM6's mouse picking) took 30 - 50 ms a
    // frame, on the same graphics card RTX Remix path-traces with: the game ran at about 15 frames a second in the world
    // (60 in the menus). In RTX mode the picture itself is never seen (the world is the key colour, RTX Remix draws its
    // own), so it is not read back at all, and the picking buffer is made every third frame only (MM6 reads it for what
    // is under the mouse - a frame or two old is not noticed). Set [Display] RtxPickEvery=1 for every frame.
    const bool rtx = g_cfg.dx9Output == 2;
    if (rtx && hdLastOk && GetTickCount() - hdLastOk < 300) {
        static int skip = 0;
        int every = g_cfg.rtxPickEvery < 1 ? 1 : g_cfg.rtxPickEvery;
        if (++skip % every != 0) { g_diag.hdGpuFrames++; return true; }
    }
    DWORD t0 = GetTickCount();
    // 1. the picture (the GPU world's own drawing, at the HD size)
    Ctx* oldC = C; bool oldLit = drawLit;
    C = &ctxHD; drawLit = false;
    dev->SetRenderTarget(0, colRT); dev->SetDepthStencilSurface(ds);
    double hdT0 = perf::on ? perf::Now() : 0;
    // 7.52: RTX mode - this picture was drawn in full (the whole world: water, grass, trees, sky - on the same graphics
    //  card RTX Remix path-traces with) every third frame and then never used: only MM6's picking picture is read.
    //  Now only the camera and the sprites are worked out here, and the picking picture (simple, untextured but for the
    //  sprites' cut-outs) is drawn - the same objects under the mouse, a large piece of work less for the card and the
    //  processor.
    pickOnlyPass = rtx;
    bool ok = DrawImpl(dev, 0, 0, w, h, w, h);
    pickOnlyPass = false;
    if (perf::on) { perf::secMs[perf::S_HDWORLD] += perf::Now() - hdT0; perf::lapAt = perf::Now(); }
    if (!ok) { C = oldC; drawLit = oldLit; return false; }
    // 2. object reference + depth of every pixel
    // 6.99: Direct3D 9 output: MM6's picking picture every second frame (as RTX mode does every third: what is under
    //  the mouse a frame old is not noticed) - one draw of the world and one wait for the graphics card less every
    //  other frame. [Display] Dx9PickEvery = 1 for every frame.
    static int pickN = 0;
    static int dx9Every = -1; if (dx9Every < 0) dx9Every = std::max(1, std::min(4, (int)GetPrivateProfileIntA("Display", "Dx9PickEvery", 2, (ExeDirPath() + "MM6_DX9.ini").c_str())));
    const bool doPick = rtx || (++pickN % dx9Every) == 0 || !hdLastOk || GetTickCount() - hdLastOk > 300;
    if (doPick) DrawPickScene(pickRT, where, w, h);
    C = oldC; drawLit = oldLit;
    // 3. back into the enhancer's buffers
    D3DLOCKED_RECT lr;
    if (!rtx) {                                       // (RTX: the picture is the key colour anyway - not read back)
        if (FAILED(dev->GetRenderTargetData(colRT, colSys))) return false;
        if (FAILED(colSys->LockRect(&lr, NULL, D3DLOCK_READONLY))) return false;
        // (6.99: the conversion to the enhancer's 16-bit picture on all cores)
        const uint8_t* src0 = (const uint8_t*)lr.pBits; const int sp = lr.Pitch;
        wpool::Rows(h, [&](int y) {
            const uint32_t* s2 = (const uint32_t*)(src0 + (size_t)y * sp);
            uint16_t* d2 = (uint16_t*)(uintptr_t)colBuf + (size_t)y * pitch;
            for (int x = 0; x < w; x++) { uint32_t c = s2[x]; d2[x] = (uint16_t)(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31)); }
        });
        colSys->UnlockRect();
    }
    if (!doPick) { g_diag.hdGpuFrames++; hdLastOk = GetTickCount(); return true; }
    if (FAILED(dev->GetRenderTargetData(pickRT, pickSys))) return false;
    if (FAILED(pickSys->LockRect(&lr, NULL, D3DLOCK_READONLY))) return false;
    for (int y = 0; y < h; y++) memcpy((uint8_t*)(uintptr_t)refBuf + (size_t)y * pitch * 4, (const uint8_t*)lr.pBits + (size_t)y * lr.Pitch, (size_t)w * 4);
    // 7.85: kept - GrayFace's patch puts its own copy of MM6's picking buffer back after the world is drawn (MM6 at
    //  0x4352A5 outdoors, 0x4371C3 indoors: "GrayFace's refs copy"), a copy of the last time MM6 drew the world itself:
    //  every click looked at that old picture (7.84's pictures: the same view wherever the party stood). The bridge
    //  script writes ours back right after it (MM6DX9_RestorePick).
    g_pickSave.resize((size_t)w * h);
    for (int y = 0; y < h; y++) memcpy(&g_pickSave[(size_t)y * w], (const uint8_t*)lr.pBits + (size_t)y * lr.Pitch, (size_t)w * 4);
    g_pickSaveW = w; g_pickSaveH = h; g_pickSavePitch = pitch; g_pickSaveRef = refBuf; g_pickSaveAt = GetTickCount();
    pickSys->UnlockRect();
    g_diag.hdGpuFrames++;
    DWORD now = GetTickCount();
    hdLastOk = now;
    if (now - lastDiag > 10000) { lastDiag = now; Diag("Full HD on the graphics card (%s): %dx%d world drawn and read back in %lu ms (%u pick triangles, %u sprites)", where == 2 ? "outdoors" : "indoors", w, h, (unsigned long)(now - t0), (unsigned)(pickTris.size() / 3), (unsigned)bills.size()); }
    return true;
}

// 5.95: RTX mode - the sky laid over RTX Remix's picture. RTX Remix shows only the clear colour where the sky is (flat
// blue): none of the sky draws ever reached its picture. So the sky is made on our own Direct3D 9 device, at half the
// frame's size, every frame: (1) the world without its sky, cleared to pure magenta - where magenta is left, nothing
// is in front of the sky; (2) the painted sky alone (clouds, sun, moon, stars, by the hour and the weather - the sky
// seen without RTX). In the frame's interface layer (GePresent) those see-through pixels get the sky's colour, solid:
// RTX Remix lays the interface over its picture, so the sky is there, behind the HUD, in front of nothing.
static std::vector<uint32_t> rsImg; static int rsW = 0, rsH = 0; static bool rsOk = false; static DWORD rsSerial = 0; static DWORD rsMadeAt = 0;
static bool RsTarget(IDirect3DSurface9*& rt, IDirect3DSurface9*& dsS, IDirect3DSurface9*& sys, int& tw, int& th, int w, int h) {
    using namespace hdw;
    if (rt && tw == w && th == h) return true;
    if (rt) rt->Release(); if (dsS) dsS->Release(); if (sys) sys->Release(); rt = dsS = sys = nullptr; tw = th = 0;
    if (FAILED(dev->CreateRenderTarget(w, h, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL))
        || FAILED(dev->CreateDepthStencilSurface(w, h, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &dsS, NULL))
        || FAILED(dev->CreateOffscreenPlainSurface(w, h, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL))) {
        if (rt) rt->Release(); if (dsS) dsS->Release(); if (sys) sys->Release(); rt = dsS = sys = nullptr;
        Diag("RTX sky: no %dx%d pictures on our own device", w, h); return false;
    }
    tw = w; th = h; return true;
}
bool GpuWorld_SkyPrepare(int fw, int fh) {
    using namespace hdw;
    rsOk = false;
    static DWORD whyAt = 0;
    auto why = [&](const char* m) { if (GetTickCount() - whyAt > 10000) { whyAt = GetTickCount(); Diag("RTX sky: not laid in - %s", m); } return false; };
    if (!RtxSkyOverlayOn()) return why("off ([Display] RtxSkyOverlay=0, or Real sky off)");
    if (!GpuWorld_Enabled()) return why("the GPU world is off");
    if (Rd<int32_t>(mm::INDOOR_OR_OUTDOOR) != 2) return false;
    if (g_diag.worldDrawn == 0) return why("the world is not drawn yet");
    if (fw < 64 || fh < 48 || fw > 8192 || fh > 4096) return why("the frame's size is not sane");
    static int fails = 0;
    static IDirect3DSurface9 *mRt = nullptr, *mDs = nullptr, *mSys = nullptr;
    static int mtw = 0, mth = 0;
    if (fails > 5) return why("our own Direct3D 9 device failed 6 times");
    if (!Init()) { fails++; return why("our own Direct3D 9 device could not be made"); }
    // the world (only where something stands in front of the sky), at half the frame's size
    int mw = std::max(32, fw / 2), mh = std::max(24, fh / 2);   // (6.03: only the world check - the sky itself is drawn on RTX Remix's device)
    if (!RsTarget(mRt, mDs, mSys, mtw, mth, mw, mh)) { fails++; return why("no pictures on our own device"); }
    if (dev->TestCooperativeLevel() != D3D_OK) return why("our own device is lost");
    DWORD t0 = GetTickCount();
    Ctx* oldC = C; bool oldLit = drawLit; int oldMode = skyPassMode;
    C = &ctxHD; drawLit = false;
    static std::vector<uint32_t> world;
    bool ok = false;
    {
        dev->SetRenderTarget(0, mRt); dev->SetDepthStencilSurface(mDs);
        skyPassMode = 1;
        ok = DrawImpl(dev, 0, 0, mw, mh, mw, mh);
        skyPassMode = 0;
        D3DLOCKED_RECT lr;
        if (ok && SUCCEEDED(dev->GetRenderTargetData(mRt, mSys)) && SUCCEEDED(mSys->LockRect(&lr, NULL, D3DLOCK_READONLY))) {
            world.resize((size_t)mw * mh);
            for (int y = 0; y < mh; y++) memcpy(&world[(size_t)y * mw], (const uint8_t*)lr.pBits + (size_t)y * lr.Pitch, (size_t)mw * 4);
            mSys->UnlockRect();
        } else ok = false;
    }
    C = oldC; drawLit = oldLit; skyPassMode = oldMode;
    if (!ok) { static DWORD n = 0; if (GetTickCount() - n > 10000) { n = GetTickCount(); Diag("RTX sky: our own device did not draw the world check"); } return false; }
    // where the sky is (magenta left): sky pixels right beside the world a little see-through (smoothly scaled up)
    static std::vector<uint8_t> m; m.resize((size_t)mw * mh);
    for (size_t i = 0; i < m.size(); i++) { uint32_t c = world[i]; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255; m[i] = (r >= 240 && g <= 16 && b >= 240) ? 1 : 0; }
    rsImg.resize((size_t)mw * mh);
    size_t nsky = 0;
    for (int y = 0; y < mh; y++) for (int x = 0; x < mw; x++) {
        int A = 0;
        if (m[(size_t)y * mw + x]) {
            bool edge = (x > 0 && !m[(size_t)y * mw + x - 1]) || (x + 1 < mw && !m[(size_t)y * mw + x + 1]) || (y > 0 && !m[(size_t)(y - 1) * mw + x]) || (y + 1 < mh && !m[(size_t)(y + 1) * mw + x]);
            A = edge ? 150 : 255; nsky++;
        }
        rsImg[(size_t)y * mw + x] = (uint32_t)A << 24 | 0xFFFFFF;
    }
    // RTX Remix's own background: the painted sky's colour a little above the horizon (where edges mostly are)
    {
        static int clrFor = -2;
        if (skyLastId != clrFor && !skyLast.px.empty()) {
            clrFor = skyLastId; uint64_t r = 0, g = 0, b = 0, n = 0;
            int v0 = skyLast.h * 50 / 100, v1 = skyLast.h * 85 / 100;
            for (int y = v0; y < v1; y += 4) for (int x = 0; x < skyLast.w; x += 8) { uint32_t c = skyLast.px[(size_t)y * skyLast.w + x]; r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; n++; }
            if (n) rsClear = D3DCOLOR_XRGB((int)(r / n), (int)(g / n), (int)(b / n));
        }
        if (clrFor != -2) rsClearAt = GetTickCount();
    }
    rsW = mw; rsH = mh; rsSerial++; rsMadeAt = GetTickCount();
    rsOk = true;
    static DWORD lastD = 0; DWORD now = GetTickCount();
    if (now - lastD > 15000) { lastD = now; Diag("RTX sky: %u of %u pixels are sky (world check %dx%d in %lu ms)", (unsigned)nsky, (unsigned)rsImg.size(), mw, mh, (unsigned long)(now - t0)); }
    return true;
}
// 6.03: the painted sky drawn straight on RTX Remix's device, in screen space (its interface), under the frame's
// interface: the dome's corners worked out with RTX Remix's own camera this frame, so it is full sharpness and needs
// no picture read back; its see-through from the world check (mask, laid over the frame's place fx0..fy1)
bool GpuWorld_DrawSkyScreen(IDirect3DDevice9* d, IDirect3DTexture9* mask, float fx0, float fy0, float fx1, float fy1) {
    if (!d || !mask || !rxAt || GetTickCount() - rxAt > 500 || rxVW <= 0 || rxVH <= 0) return false;
    Ctx* oldC = C; C = &ctxMain;
    Tex* t = texDev == d ? SkyTex(SkyWeatherId(SkyPal()) + (Clouds3DOn() ? 100 : 0)) : nullptr;
    C = oldC;
    if (!t || !t->t) return false;
    struct SV { float x, y, z, rhw, u, v, mu, mv; };
    const int RINGS = 24, SEG = 64;
    static std::vector<SV> grid, tri; grid.resize((size_t)(RINGS + 1) * (SEG + 1)); tri.clear();
    static std::vector<uint8_t> ok; ok.assign(grid.size(), 0);
    float tsec = (float)((double)(GetTickCount() % 7200000) / 1000.0), drift = fmodf(tsec * (0.0006f + 0.002f * wx::cur.storm), 1.0f);
    const float e0 = -0.25f;
    for (int r = 0; r <= RINGS; r++) for (int sg = 0; sg <= SEG; sg++) {
        float el = e0 + (1.5707963f - e0) * r / RINGS, az = 6.2831853f * sg / SEG;
        float c = cosf(el), w[3] = {c * cosf(az), c * sinf(az), sinf(el)}, e[4] = {0, 0, 0, 0}, k[4] = {0, 0, 0, 0};
        for (int j = 0; j < 4; j++) for (int i = 0; i < 3; i++) e[j] += w[i] * rxV.m[i][j];   // (direction: no position)
        for (int j = 0; j < 4; j++) for (int i = 0; i < 3; i++) k[j] += e[i] * rxP.m[i][j];
        SV& v = grid[(size_t)r * (SEG + 1) + sg];
        float pv = std::max(0.002f, std::min(0.998f, (1.5707963f - el) / (1.5707963f + 0.15f)));
        v.u = (float)sg / SEG + drift; v.v = pv; v.z = 0.5f; v.rhw = 1.0f;
        if (k[3] > 0.08f) {
            float nx = k[0] / k[3], ny = k[1] / k[3];
            v.x = rxVX + (nx + 1) * 0.5f * rxVW - 0.5f; v.y = rxVY + (1 - ny) * 0.5f * rxVH - 0.5f;
            v.mu = (v.x + 0.5f - fx0) / std::max(1.0f, fx1 - fx0); v.mv = (v.y + 0.5f - fy0) / std::max(1.0f, fy1 - fy0);
            ok[(size_t)r * (SEG + 1) + sg] = std::fabs(nx) < 40 && std::fabs(ny) < 40;
        }
    }
    for (int r = 0; r < RINGS; r++) for (int sg = 0; sg < SEG; sg++) {
        size_t a = (size_t)r * (SEG + 1) + sg, b = a + 1, c = a + SEG + 1, dd = c + 1;
        if (!(ok[a] && ok[b] && ok[c] && ok[dd])) continue;
        tri.push_back(grid[a]); tri.push_back(grid[c]); tri.push_back(grid[b]);
        tri.push_back(grid[b]); tri.push_back(grid[c]); tri.push_back(grid[dd]);
    }
    if (tri.empty()) return false;
    d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX2);
    d->SetTexture(0, t->t); d->SetTexture(1, mask);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0); d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_SELECTARG2); d->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1); d->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    d->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); d->SetSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    PerfUP(d, D3DPT_TRIANGLELIST, (UINT)(tri.size() / 3), tri.data(), sizeof(SV));
    d->SetTexture(1, NULL);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE); d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE); d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP); d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    return true;
}
// the sky picture made for this frame (A8R8G8B8, alpha = how much is sky): false = none
bool GpuWorld_SkyImage(const uint32_t** px, int* w, int* h, unsigned* serial) {
    // (6.01: a frame the sky could not be made for keeps the last one for a moment - no blue flash)
    if (rsImg.empty() || (!rsOk && GetTickCount() - rsMadeAt > 500)) return false;
    *px = rsImg.data(); *w = rsW; *h = rsH; *serial = rsSerial; return true;
}
// 8.56: RTX mode, Select / Back - the regular picture: the 3D world drawn on our own Direct3D 9 device the way the
//  regular (Direct3D 9) mode draws it - no ray tracing, its own shading, sky, water and night - read back and laid over
//  RTX Remix's picture under the interface (gepresent.cpp). [Display] RegularViewScale = percent of the window
//  (default 75; 100 = full size, sharpest, slowest - the picture goes to RTX Remix every frame).
static std::vector<uint32_t> rvImg; static int rvW = 0, rvH = 0; static unsigned rvSerial = 0;
bool GpuWorld_RegularImage(int fw, int fh, const uint32_t** px, int* w, int* h, unsigned* serial) {
    using namespace hdw;
    if (!GpuWorld_RegularView() || !GpuWorld_Enabled()) return false;
    int where = Rd<int32_t>(mm::INDOOR_OR_OUTDOOR); if (where != 1 && where != 2) return false;
    if (fw < 64 || fh < 48 || fw > 8192 || fh > 4096) return false;
    static int fails = 0; static IDirect3DSurface9 *rt = nullptr, *dsS = nullptr, *sys = nullptr; static int tw = 0, th = 0;
    if (fails > 5 || !Init()) { fails++; return false; }
    int pct = std::max(25, std::min(100, DxIni("RegularViewScale", 75)));
    int mw = std::max(64, fw * pct / 100), mh = std::max(48, fh * pct / 100);
    if (!RsTarget(rt, dsS, sys, tw, th, mw, mh)) { fails++; return false; }
    if (dev->TestCooperativeLevel() != D3D_OK) return false;
    DWORD t0 = GetTickCount();
    Ctx* oldC = C; bool oldLit = drawLit; C = &ctxHD; drawLit = false;
    dev->SetRenderTarget(0, rt); dev->SetDepthStencilSurface(dsS);
    regPass = true; bool ok = DrawImpl(dev, 0, 0, mw, mh, mw, mh); regPass = false;
    D3DLOCKED_RECT lr;
    if (ok && SUCCEEDED(dev->GetRenderTargetData(rt, sys)) && SUCCEEDED(sys->LockRect(&lr, NULL, D3DLOCK_READONLY))) {
        rvImg.resize((size_t)mw * mh);
        for (int y = 0; y < mh; y++) { const uint32_t* src = (const uint32_t*)((const uint8_t*)lr.pBits + (size_t)y * lr.Pitch); uint32_t* o = &rvImg[(size_t)y * mw]; for (int x = 0; x < mw; x++) o[x] = src[x] | 0xFF000000u; }
        sys->UnlockRect();
    } else ok = false;
    C = oldC; drawLit = oldLit;
    if (!ok) { static DWORD n = 0; if (GetTickCount() - n > 10000) { n = GetTickCount(); Diag("Regular picture (RTX mode): our own device did not draw the world"); } return false; }
    rvW = mw; rvH = mh; rvSerial++; rvAt = GetTickCount();
    static DWORD said = 0; if (GetTickCount() - said > 15000) { said = GetTickCount(); Diag("Regular picture (RTX mode): the world drawn on the graphics card at %dx%d in %lu ms ([Display] RegularViewScale=%d)", mw, mh, (unsigned long)(GetTickCount() - t0), pct); }
    *px = rvImg.data(); *w = rvW; *h = rvH; *serial = rvSerial; return true;
}
// RTX mode: the menus' world picture (640x400) drawn on the private device
static void ShotPrivate() {
    using namespace hdw;
    static DWORD at = 0; static int fails = 0;
    static IDirect3DSurface9 *rt = nullptr, *dsS = nullptr, *sys = nullptr;
    DWORD now = GetTickCount();
    if (fails > 3 || (shotOk && now - at < 500)) return;
    at = now;
    int where = Rd<int32_t>(mm::INDOOR_OR_OUTDOOR);
    if (where != 1 && where != 2) return;
    if (!Init()) { fails++; return; }
    if (!rt && (FAILED(dev->CreateRenderTarget(640, 480, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL))
                || FAILED(dev->CreateDepthStencilSurface(640, 480, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &dsS, NULL))
                || FAILED(dev->CreateOffscreenPlainSurface(640, 480, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL)))) {
        if (rt) rt->Release(); if (dsS) dsS->Release(); if (sys) sys->Release(); rt = dsS = sys = nullptr; fails++; return;
    }
    if (dev->TestCooperativeLevel() != D3D_OK) return;
    Ctx* oldC = C; bool oldLit = drawLit;
    C = &ctxHD; drawLit = false;
    dev->SetRenderTarget(0, rt); dev->SetDepthStencilSurface(dsS);
    double pkT0 = perf::on ? perf::Now() : 0;
    shotPass = true;
    bool ok = DrawImpl(dev, 0, 0, 640, 480, 640, 480);
    shotPass = false;
    if (perf::on) { perf::secMs[perf::S_PICK] += perf::Now() - pkT0; perf::lapAt = perf::Now(); }
    C = oldC; drawLit = oldLit;
    if (!ok || FAILED(dev->GetRenderTargetData(rt, sys))) return;
    D3DLOCKED_RECT lr;
    if (FAILED(sys->LockRect(&lr, NULL, D3DLOCK_READONLY))) return;
    ShotLock(true);
    shotPx.resize(640 * 400);
    for (int y = 0; y < 400; y++) {
        const uint32_t* row = (const uint32_t*)((const uint8_t*)lr.pBits + (size_t)y * lr.Pitch);
        for (int x = 0; x < 640; x++) { uint32_t c = row[x]; shotPx[y * 640 + x] = (uint16_t)(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31)); }
    }
    shotOk = true; shotAt = now;
    ShotLock(false);
    sys->UnlockRect();
}
