// MM6 Texture Smoother - removes the blocky "jaggies" from the MM6 Graphics Enhancer's 4x textures.
//
// The enhancer's Data\zz_MM6GraphicsEnhancer-Test.bitmaps.lod stores every texture at 4x size; the ones
// nobody has repainted yet are plain nearest-neighbour copies of MM6's originals (each pixel a 4x4 block).
// For exactly those, this tool rebuilds the 4x image from the original pixels with a smooth cubic
// upscale (tiles wrap, so walls and floors don't get seams), a light sharpening, and maps it back to
// the texture's own 256-colour palette with a fine dither. Mip levels are rebuilt from the result.
// Hand-made textures, the enhancer's own new ones and everything else are copied unchanged.
// Colour index 0 (MM6's see-through colour on transparent walls) is never blended: it keeps its shape.
//
// A backup (...lod.orig) is made once; the tool always reads from it, so it can be run again safely.
// "MM6TextureSmoother.exe restore" puts the original back.
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <string>
#include <vector>
#include <map>
#include <thread>
#include <atomic>
#include <algorithm>
#include <zlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

static std::string g_err;
static bool ReadAll(const std::string& p, std::vector<uint8_t>& out) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    out.resize(n); bool ok = fread(out.data(), 1, n, f) == (size_t)n; fclose(f); return ok;
}
static bool WriteAll(const std::string& p, const std::vector<uint8_t>& d) {
    FILE* f = fopen(p.c_str(), "wb"); if (!f) return false;
    bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return fclose(f) == 0 && ok;
}
static bool Exists(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (f) fclose(f); return f != nullptr; }
template <class T> static T Get(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
template <class T> static void Put(uint8_t* p, T v) { memcpy(p, &v, sizeof v); }
static std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }

// ------------------------------------------------------------------ LOD
struct Entry { std::string name; uint32_t off, size; const uint8_t* rec; };
struct Lod { std::vector<uint8_t> file; uint32_t base = 0; std::vector<Entry> e; };
static bool LoadLod(const std::string& p, Lod& L) {
    if (!ReadAll(p, L.file) || L.file.size() < 0x120 || memcmp(L.file.data(), "LOD", 3)) { g_err = "not an MM6 LOD: " + p; return false; }
    L.base = Get<uint32_t>(&L.file[0x110]);
    uint32_t cnt = Get<uint32_t>(&L.file[0x11C]);
    if (L.base + (uint64_t)cnt * 32 > L.file.size()) { g_err = "damaged LOD directory: " + p; return false; }
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t* d = &L.file[L.base + i * 32];
        Entry en; en.name.assign((const char*)d, strnlen((const char*)d, 16));
        en.off = Get<uint32_t>(d + 16); en.size = Get<uint32_t>(d + 20);
        if (L.base + (uint64_t)en.off + en.size > L.file.size() || en.size < 48) { g_err = "damaged LOD entry " + en.name; return false; }
        en.rec = &L.file[L.base + en.off];
        L.e.push_back(en);
    }
    return true;
}
struct Bmp { int w = 0, h = 0; std::vector<uint8_t> px; const uint8_t* pal = nullptr; };   // level-0 pixels only
static bool DecodeBmp(const Entry& en, Bmp& b, std::vector<uint8_t>* all = nullptr) {
    const uint8_t* r = en.rec;
    uint32_t dataSize = Get<uint32_t>(r + 20), unpacked = Get<uint32_t>(r + 40);
    b.w = Get<uint16_t>(r + 24); b.h = Get<uint16_t>(r + 26);
    if (!b.w || !b.h || 48ull + dataSize + 768 > en.size) return false;
    std::vector<uint8_t> data;
    if (unpacked && unpacked != dataSize) {
        data.resize(unpacked); uLongf n = unpacked;
        if (uncompress(data.data(), &n, r + 48, dataSize) != Z_OK || n != unpacked) return false;
    } else data.assign(r + 48, r + 48 + dataSize);
    if (data.size() < (size_t)b.w * b.h) return false;
    b.px.assign(data.begin(), data.begin() + (size_t)b.w * b.h);
    b.pal = r + 48 + dataSize;
    if (all) *all = std::move(data);
    return true;
}

// ------------------------------------------------------------------ smoothing
struct RGB { float r, g, b; };
static void Cubic(float t, float* w) {
    float t2 = t * t, t3 = t2 * t;
    w[0] = -0.5f * t3 + t2 - 0.5f * t; w[1] = 1.5f * t3 - 2.5f * t2 + 1;
    w[2] = -1.5f * t3 + 2 * t2 + 0.5f * t; w[3] = 0.5f * t3 - 0.5f * t2;
}
// 4x cubic upscale of an indexed image; colour 0 is excluded from blending and stays hard. Tiles wrap.
static void Upscale4(const Bmp& s, std::vector<RGB>& out, std::vector<uint8_t>& hard) {
    int W = s.w * 4, H = s.h * 4;
    out.assign((size_t)W * H, RGB{0, 0, 0}); hard.assign((size_t)W * H, 0);
    std::vector<RGB> src((size_t)s.w * s.h);
    for (size_t i = 0; i < src.size(); i++) { const uint8_t* c = s.pal + 3 * s.px[i]; src[i] = RGB{(float)c[0], (float)c[1], (float)c[2]}; }
    for (int y = 0; y < H; y++) {
        float fy = (y + 0.5f) / 4 - 0.5f; int iy = (int)floorf(fy); float wy[4]; Cubic(fy - iy, wy);
        for (int x = 0; x < W; x++) {
            int sy0 = (int)((y) / 4), sx0 = x / 4;
            if (s.px[(size_t)sy0 * s.w + sx0] == 0) { hard[(size_t)y * W + x] = 1; continue; }
            float fx = (x + 0.5f) / 4 - 0.5f; int ix = (int)floorf(fx); float wx[4]; Cubic(fx - ix, wx);
            float ar = 0, ag = 0, ab = 0, ws = 0;
            for (int a = 0; a < 4; a++) {
                int ry = ((iy - 1 + a) % s.h + s.h) % s.h;
                for (int b = 0; b < 4; b++) {
                    int rx = ((ix - 1 + b) % s.w + s.w) % s.w;
                    if (s.px[(size_t)ry * s.w + rx] == 0) continue;
                    float w = wy[a] * wx[b]; const RGB& c = src[(size_t)ry * s.w + rx];
                    ar += w * c.r; ag += w * c.g; ab += w * c.b; ws += w;
                }
            }
            if (fabsf(ws) < 1e-4f) { const RGB& c = src[(size_t)sy0 * s.w + sx0]; out[(size_t)y * W + x] = c; }
            else out[(size_t)y * W + x] = RGB{ar / ws, ag / ws, ab / ws};
        }
    }
    // light unsharp mask (wraps), so the textures don't go soft
    std::vector<RGB> o2 = out;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        auto at = [&](int yy, int xx) -> const RGB& { return out[(size_t)((yy + H) % H) * W + (xx + W) % W]; };
        const RGB &c = at(y, x), &u = at(y - 1, x), &d = at(y + 1, x), &l = at(y, x - 1), &r = at(y, x + 1);
        RGB& o = o2[(size_t)y * W + x];
        o.r = c.r + 0.35f * (c.r - (c.r + u.r + d.r + l.r + r.r) / 5);
        o.g = c.g + 0.35f * (c.g - (c.g + u.g + d.g + l.g + r.g) / 5);
        o.b = c.b + 0.35f * (c.b - (c.b + u.b + d.b + l.b + r.b) / 5);
    }
    out.swap(o2);
}
// Nearest palette colour (weighted RGB, never index 0) through a lazily filled 64^3 table.
struct PalMap {
    const uint8_t* pal; std::vector<int16_t> lut;
    explicit PalMap(const uint8_t* p) : pal(p), lut(64 * 64 * 64, -1) {}
    uint8_t Map(float r, float g, float b) {
        int ri = std::min(63, std::max(0, (int)(r * 64 / 256))), gi = std::min(63, std::max(0, (int)(g * 64 / 256))), bi = std::min(63, std::max(0, (int)(b * 64 / 256)));
        int16_t& e = lut[(ri * 64 + gi) * 64 + bi];
        if (e < 0) {
            float cr = ri * 4 + 2, cg = gi * 4 + 2, cb = bi * 4 + 2, bd = 1e30f; int best = 1;
            for (int k = 1; k < 256; k++) {
                float dr = cr - pal[3 * k], dg = cg - pal[3 * k + 1], db = cb - pal[3 * k + 2];
                float d = 0.30f * dr * dr + 0.59f * dg * dg + 0.11f * db * db;
                if (d < bd) { bd = d; best = k; }
            }
            e = (int16_t)best;
        }
        return (uint8_t)e;
    }
};
static const float BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static void Quantize(const std::vector<RGB>& img, const std::vector<uint8_t>& hard, int W, int H, PalMap& pm, uint8_t* dst) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        size_t i = (size_t)y * W + x;
        if (hard[i]) { dst[i] = 0; continue; }
        float d = (BAYER[y & 3][x & 3] / 16.0f - 0.47f) * 5.0f;
        dst[i] = pm.Map(img[i].r + d, img[i].g + d, img[i].b + d);
    }
}
static void Half(const std::vector<RGB>& in, const std::vector<uint8_t>& hin, int W, int H, std::vector<RGB>& out, std::vector<uint8_t>& hout) {
    int w = W / 2, h = H / 2; out.assign((size_t)w * h, RGB{0, 0, 0}); hout.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float r = 0, g = 0, b = 0; int n = 0, nh = 0;
        for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
            size_t i = (size_t)(2 * y + dy) * W + 2 * x + dx;
            if (hin[i]) { nh++; continue; }
            r += in[i].r; g += in[i].g; b += in[i].b; n++;
        }
        size_t o = (size_t)y * w + x;
        if (nh > n) hout[o] = 1; else if (n) out[o] = RGB{r / n, g / n, b / n};
    }
}

// Rebuilds a record: same header and palette, new pixel data (level 0 + 3 mips), compressed.
static bool Smooth(const Entry& big, const Bmp& orig, std::vector<uint8_t>& rec) {
    Bmp b; std::vector<uint8_t> data;
    if (!DecodeBmp(big, b, &data)) return false;
    if (b.w != orig.w * 4 || b.h != orig.h * 4 || memcmp(b.pal, orig.pal, 768)) return false;
    for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++)                // only untouched nearest-neighbour copies
        if (b.px[(size_t)y * b.w + x] != orig.px[(size_t)(y / 4) * orig.w + x / 4]) return false;
    std::vector<RGB> img; std::vector<uint8_t> hard;
    Upscale4(orig, img, hard);
    PalMap pm(orig.pal);
    std::vector<uint8_t> pix(data.size(), 0);
    int W = b.w, H = b.h; size_t at = 0;
    for (int level = 0; level < 4 && W > 0 && H > 0; level++) {
        if (at + (size_t)W * H > pix.size()) break;
        Quantize(img, hard, W, H, pm, &pix[at]);
        at += (size_t)W * H;
        std::vector<RGB> ni; std::vector<uint8_t> nh; Half(img, hard, W, H, ni, nh);
        img.swap(ni); hard.swap(nh); W /= 2; H /= 2;
    }
    if (at != pix.size()) return false;                                        // unexpected layout: leave it alone
    uLongf cap = compressBound(pix.size());
    std::vector<uint8_t> z(cap);
    if (compress2(z.data(), &cap, pix.data(), pix.size(), 6) != Z_OK) return false;
    z.resize(cap);
    rec.assign(big.rec, big.rec + 48);
    Put<uint32_t>(&rec[20], (uint32_t)z.size());
    Put<uint32_t>(&rec[40], (uint32_t)pix.size());
    rec.insert(rec.end(), z.begin(), z.end());
    rec.insert(rec.end(), b.pal, b.pal + 768);
    uint32_t dataSize = Get<uint32_t>(big.rec + 20);                           // anything after the palette is kept
    size_t tail = 48 + dataSize + 768;
    if (tail < big.size) rec.insert(rec.end(), big.rec + tail, big.rec + big.size);
    return true;
}

// ------------------------------------------------------------------ main
static int Fail(const std::string& m) {
    fprintf(stderr, "\nERROR: %s\n", m.c_str());
#ifdef _WIN32
    MessageBoxA(NULL, m.c_str(), "MM6 Texture Smoother", MB_ICONERROR);
#endif
    return 1;
}
static std::string Dir() {
#ifdef _WIN32
    char p[MAX_PATH]; GetModuleFileNameA(NULL, p, MAX_PATH);
    char* s = strrchr(p, '\\'); if (s) s[1] = 0;
    return p;
#else
    return "";
#endif
}

int main(int argc, char** argv) {
    std::string dir = argc > 2 ? std::string(argv[2]) : Dir();
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += "/";
    std::string target = dir + "Data/zz_MM6GraphicsEnhancer-Test.bitmaps.lod", backup = target + ".orig";
    std::string origLod = dir + "Data/BITMAPS.LOD";
    printf("MM6 Texture Smoother\n====================\n");
    if (argc > 1 && !strcmp(argv[1], "restore")) {
        if (!Exists(backup)) return Fail("No backup found - nothing to restore.");
        std::vector<uint8_t> d; if (!ReadAll(backup, d) || !WriteAll(target, d)) return Fail("Could not restore " + target);
        printf("Original textures restored.\n"); return 0;
    }
    if (!Exists(target)) return Fail("Put this tool in your Might and Magic VI folder (next to MM6.exe).\nNot found: Data\\zz_MM6GraphicsEnhancer-Test.bitmaps.lod (MM6 Graphics Enhancer)");
    if (!Exists(origLod)) return Fail("Not found: Data\\BITMAPS.LOD");
    if (!Exists(backup)) {
        printf("Making a backup of the enhancer's texture file...\n");
        std::vector<uint8_t> d; if (!ReadAll(target, d) || !WriteAll(backup, d)) return Fail("Could not write the backup next to " + target + " (run as administrator, or move the game out of Program Files).");
    }
    Lod T, O;
    printf("Reading textures...\n");
    if (!LoadLod(backup, T) || !LoadLod(origLod, O)) return Fail(g_err);
    std::map<std::string, size_t> orig;
    for (size_t i = 0; i < O.e.size(); i++) orig[Lower(O.e[i].name)] = i;

    std::vector<std::vector<uint8_t>> out(T.e.size());
    std::vector<char> changed(T.e.size(), 0);
    std::atomic<size_t> next(0), done(0), smoothed(0);
    unsigned nt = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    printf("Smoothing on %u threads...\n", nt);
    auto work = [&]() {
        for (size_t i; (i = next++) < T.e.size();) {
            auto it = orig.find(Lower(T.e[i].name));
            if (it != orig.end()) {
                Bmp ob;
                if (DecodeBmp(O.e[it->second], ob) && Smooth(T.e[i], ob, out[i])) { changed[i] = 1; smoothed++; }
            }
            done++;
        }
    };
    std::vector<std::thread> th;
    for (unsigned k = 0; k < nt; k++) th.emplace_back(work);
    while (done < T.e.size()) {
        printf("\r  %zu / %zu textures checked, %zu smoothed", (size_t)done, T.e.size(), (size_t)smoothed); fflush(stdout);
#ifdef _WIN32
        Sleep(250);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
#endif
    }
    for (auto& t : th) t.join();
    printf("\r  %zu / %zu textures checked, %zu smoothed\n", (size_t)done, T.e.size(), (size_t)smoothed);

    // write the new LOD (streamed): same header and order, new offsets
    printf("Writing the new texture file...\n");
    uint32_t cnt = (uint32_t)T.e.size();
    std::vector<uint8_t> head(T.file.begin(), T.file.begin() + T.base);
    std::vector<uint8_t> dirb(T.file.begin() + T.base, T.file.begin() + T.base + (size_t)cnt * 32);
    uint32_t off = cnt * 32;
    for (size_t i = 0; i < T.e.size(); i++) {
        size_t n = changed[i] ? out[i].size() : T.e[i].size;
        Put<uint32_t>(&dirb[i * 32 + 16], off);
        Put<uint32_t>(&dirb[i * 32 + 20], (uint32_t)n);
        off += (uint32_t)n;
    }
    Put<uint32_t>(&head[0x114], off);                                          // folder size
    std::string tmp = target + ".new";
    FILE* wf = fopen(tmp.c_str(), "wb");
    bool ok = wf && fwrite(head.data(), 1, head.size(), wf) == head.size() && fwrite(dirb.data(), 1, dirb.size(), wf) == dirb.size();
    for (size_t i = 0; ok && i < T.e.size(); i++) {
        const uint8_t* r = changed[i] ? out[i].data() : T.e[i].rec;
        size_t n = changed[i] ? out[i].size() : T.e[i].size;
        ok = fwrite(r, 1, n, wf) == n;
    }
    if (wf && fclose(wf) != 0) ok = false;
    if (!ok) { remove(tmp.c_str()); return Fail("Could not write " + tmp + " (disk full, or the game folder needs administrator rights)."); }
    remove(target.c_str());
    if (rename(tmp.c_str(), target.c_str())) return Fail("Could not replace " + target + " - is the game still running?");
    printf("\nDone: %zu textures smoothed. Start the game; HD textures must be on (Graphics Enhancer menu).\n"
           "To undo: run \"MM6TextureSmoother.exe restore\".\n", (size_t)smoothed);
#ifdef _WIN32
    char m[256]; snprintf(m, sizeof m, "Done: %zu textures smoothed.\n\nStart the game - HD textures must be on in the Graphics Enhancer menu.", (size_t)smoothed);
    MessageBoxA(NULL, m, "MM6 Texture Smoother", MB_ICONINFORMATION);
#endif
    return 0;
}
