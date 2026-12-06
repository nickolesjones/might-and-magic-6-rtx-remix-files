// 8.56: the Enhancer's 3D objects on MM6's real outdoor maps (Linux; run.sh builds and runs it).
//  The o3 part of gpuworld.cpp is compiled as it is (run.sh cuts it out into work/o3_region.inc) with small stand-ins
//  for Windows; each map's models are laid into low memory as MM6 has them (32-bit pointers), with a bitmap table of
//  its textures. Prints per map what was rebuilt and every model the Enhancer's name checks match that was not;
//  fails if a placed object has no geometry or a placeholder texture left. FOOT=1: each new model's box against the
//  original's.
#include <sys/mman.h>
#include <cstdint>
#include <cstring>
#include <cstdarg>
#include <string>
#include <vector>
#include <set>
#include <map>
#include <algorithm>
#include <climits>
#include <cstdio>
#include "../../src/obj3d.h"
namespace wl { static inline std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; } }
template <class T> static inline T Get(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
static bool Readable(const void* p, size_t) { return p != nullptr; }
template <class T> static T Rd(uint32_t a) { T v{}; if (Readable((const void*)(uintptr_t)a, sizeof v)) memcpy(&v, (const void*)(uintptr_t)a, sizeof v); return v; }
namespace mm { static uint32_t OUTDOOR, BITMAPS_LOD, INDOOR; }
static int DxIni(const char*, int d) { return d; }
static std::string g_dir;
std::string ExeDirPath() { return g_dir; }
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
static unsigned GetFileAttributesA(const char*) { return INVALID_FILE_ATTRIBUTES; }
static int GetPrivateProfileIntA(const char*, const char*, int d, const char*) { return d; }
static bool g_quiet = false;
void Diag(const char* fmt, ...) { if (g_quiet) return; va_list a; va_start(a, fmt); printf("  [log] "); vprintf(fmt, a); printf("\n"); va_end(a); }
#include "work/o3_region.inc"
// ---- arena in the low 4 GB (the game's pointers are 32-bit)
static uint8_t* arena; static size_t used;
static uint32_t Alloc(size_t n) { used = (used + 15) & ~(size_t)15; uint32_t a = (uint32_t)(uintptr_t)(arena + used); memset(arena + used, 0, n); used += n; return a; }
static std::vector<uint8_t> ReadAll(const char* p) { FILE* f = fopen(p, "rb"); std::vector<uint8_t> v; if (!f) return v; fseek(f, 0, SEEK_END); v.resize(ftell(f)); fseek(f, 0, SEEK_SET); fread(v.data(), 1, v.size(), f); fclose(f); return v; }
int main(int argc, char** argv) {
    arena = (uint8_t*)mmap((void*)0x20000000, 1u << 29, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (arena == MAP_FAILED) { puts("no low memory"); return 1; }
    g_dir = argv[1];
    int fails = 0; size_t totalTris = 0;
    std::map<std::string, int> kindTotals;
    for (int ai = 2; ai < argc; ai++) {
        used = 0;
        std::vector<uint8_t> u = ReadAll(argv[ai]); const uint8_t* d = u.data();
        std::string mapName = argv[ai]; mapName = mapName.substr(mapName.rfind('/') + 1);
        // ODM (MM6): 176-byte header, heights, tiles, attributes, then the models
        uint32_t hm = Alloc(16384); memcpy((void*)(uintptr_t)hm, d + 176, 16384);
        size_t o = 176 + 3 * 16384; int nm = Get<int32_t>(d + o); o += 4;
        uint32_t models = Alloc((size_t)nm * 0xBC); memcpy((void*)(uintptr_t)models, d + o, (size_t)nm * 0xBC); o += (size_t)nm * 0xBC;
        // MM6's bitmap table: a fresh one per map, ids in first-use order (as MM6 loads a map's textures)
        mm::BITMAPS_LOD = Alloc(0x23C + 500 * 0x48 + 0x9000);
        std::map<std::string, int> ids; int nid = 0;
        for (int k = 0; k < nm; k++) {
            uint8_t* b = (uint8_t*)(uintptr_t)models + (size_t)k * 0xBC;
            int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C), nb = Get<int32_t>(b + 0x5C);
            uint32_t vp = Alloc((size_t)nv * 12); memcpy((void*)(uintptr_t)vp, d + o, (size_t)nv * 12); o += (size_t)nv * 12;
            uint32_t fp = Alloc((size_t)nf * 0x134); memcpy((void*)(uintptr_t)fp, d + o, (size_t)nf * 0x134); o += (size_t)nf * 0x134;
            o += (size_t)nf * 2 + (size_t)nb * 8;
            for (int i = 0; i < nf; i++) {
                char nmx[11] = {}; memcpy(nmx, d + o + i * 10, 10); std::string t = wl::Lower(nmx);
                auto it = ids.find(t); int id; if (it == ids.end()) { id = nid++; ids[t] = id; char* e = (char*)(uintptr_t)(mm::BITMAPS_LOD + 0x23C + id * 0x48); strncpy(e, nmx, 16); } else id = it->second;
                memcpy((uint8_t*)(uintptr_t)fp + (size_t)i * 0x134 + 0x110, &id, 2);
            }
            o += (size_t)nf * 10;
            memcpy(b + 0x48, &vp, 4); memcpy(b + 0x54, &fp, 4);
        }
        int32_t cnt = nid; memcpy((void*)(uintptr_t)(mm::BITMAPS_LOD + 0x8EDC), &cnt, 4);
        mm::OUTDOOR = Alloc(512); memcpy((void*)(uintptr_t)(mm::OUTDOOR + 180), &hm, 4); memcpy((void*)(uintptr_t)(mm::OUTDOOR + 176), &nm, 4); memcpy((void*)(uintptr_t)(mm::OUTDOOR + 216), &models, 4);
        printf("== %s: %d models, %d textures\n", mapName.c_str(), nm, nid);
        o3::PlanMapModels(models, nm);
        std::map<std::string, int> byKind;
        for (auto& p : o3::mapPlaces) {
            std::map<std::string, obj3d::Group> geo; obj3d::Build(p.k->data, p.x, p.y, p.z, p.q, geo, nullptr, &p.opt);
            size_t tris = 0; for (auto& g : geo) tris += g.second.v.size() / 3; totalTris += tris;
            byKind[p.k->dec]++; kindTotals[p.k->dec]++;
            bool part3 = std::string("signpost waypost well stonebridge archbridge pier bigdock").find(p.k->dec) != std::string::npos;
            if (part3 && getenv("FOOT")) {   // footprint of the new model against the original's box
                double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
                for (auto& g : geo) for (auto& t : g.second.v) { double v[3] = {t.x, t.y, t.z}; for (int j = 0; j < 3; j++) { lo[j] = std::min(lo[j], v[j]); hi[j] = std::max(hi[j], v[j]); } }
                double best = 0; std::string bn; int bb[6] = {};
                for (int k = 0; k < nm; k++) { const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC; int m[6]; for (int j = 0; j < 6; j++) m[j] = Get<int32_t>(b + 0x7C + 4 * j);
                    double ix = std::max(0.0, std::min(hi[0], (double)m[3]) - std::max(lo[0], (double)m[0])), iy = std::max(0.0, std::min(hi[1], (double)m[4]) - std::max(lo[1], (double)m[1]));
                    double inter = ix * iy, uni = (hi[0] - lo[0]) * (hi[1] - lo[1]) + (double)(m[3] - m[0]) * (m[4] - m[1]) - inter, iou = uni > 0 ? inter / uni : 0;
                    if (iou > best) { best = iou; char n0[33] = {}; memcpy(n0, b, 32); bn = n0; memcpy(bb, m, sizeof m); } }
                printf("   FOOT %-11s new %6.0f..%6.0f x %6.0f..%6.0f z %4.0f..%4.0f | %-10s old %6d..%6d x %6d..%6d z %4d..%4d | overlap %.2f\n", p.k->dec, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], bn.c_str(), bb[0], bb[3], bb[1], bb[4], bb[2], bb[5], best);
            }
            if (part3) {
                std::string sub; for (auto& e : p.opt.subst) sub += " " + e.first + "=" + e.second;
                printf("   %-11s at (%6.0f,%6.0f,%5.0f) q%d  %5zu tris  %zu textures%s%s%s\n", p.k->dec, p.x, p.y, p.z, p.q, tris, geo.size(),
                       p.opt.skip.empty() ? "" : "  piles left out:", p.opt.skip.empty() ? "" : std::to_string(p.opt.skip.size()).c_str(), sub.c_str());
                if (tris == 0) { printf("   !! no geometry\n"); fails++; }
                for (auto& g : geo) if (g.first.empty() || g.first[0] == '@') { printf("   !! placeholder left: %s\n", g.first.c_str()); fails++; }
            }
        }
        // the models a kind's name/facet check matched but its collector did not take (as the Enhancer's stats: matched/recognised)
        for (int k = 0; k < nm; k++) {
            const uint8_t* b = (const uint8_t*)(uintptr_t)models + (size_t)k * 0xBC; char n0[33] = {}; memcpy(n0, b, 32); std::string n = wl::Lower(n0); int nf = Get<int32_t>(b + 0x4C);
            auto pre = [&](const char* p) { return n.compare(0, strlen(p), p) == 0; };
            bool cand = ((pre("pier") || pre("docks1")) && nf == 30) || (pre("docks3") && nf == 61) || (n == "docks" && nf == 53) || ((pre("bridgee") || pre("bridgen")) && nf == 50)
                     || (n.find("bridge") != std::string::npos && (nf == 56 || nf == 62 || nf == 64)) || (n.find("well") != std::string::npos && nf == 54)
                     || ((pre("signpost") || pre("roadsign")) && (nf == 24 || nf == 25 || nf == 32));
            if (!cand) continue;
            bool hid = false; for (int i = 0; i < nf && !hid; i++) hid = o3::hiddenFacets.count((uint64_t)k << 16 | (uint32_t)i) > 0;
            if (!hid) printf("   -- matched by name but not rebuilt: %s (%d facets, %d x %d)\n", n0, nf, Get<int32_t>(b + 0x88) - Get<int32_t>(b + 0x7C), Get<int32_t>(b + 0x8C) - Get<int32_t>(b + 0x80));
        }
        std::string sum; for (auto& kv : byKind) sum += " " + kv.first + "=" + std::to_string(kv.second);
        printf("   placed:%s\n", sum.c_str());
    }
    std::string sum; for (auto& kv : kindTotals) sum += " " + kv.first + "=" + std::to_string(kv.second);
    printf("\nALL MAPS:%s\ntriangles %zu, problems %d\n", sum.c_str(), totalTris, fails);
    return fails ? 1 : 0;
}
