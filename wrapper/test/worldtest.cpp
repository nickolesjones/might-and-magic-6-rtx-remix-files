// Offline check of the GPU world's geometry, textures and camera (src/wlod.h) against MM6's real files:
// builds an outdoor map's terrain and models exactly like gpuworld.cpp does from the game's memory (the .odm layout
// is the same), then draws it with a small software rasterizer using the same view / projection matrices.
// usage: worldtest <Data dir> <map.odm> <out.ppm> [x y z yawUnits pitchUnits]
#include "../src/wlod.h"
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
using namespace wl;
static std::vector<uint8_t> ReadAll(const std::string& p) {
    std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); v.resize(n); if (fread(v.data(), 1, n, f) != (size_t)n) v.clear(); fclose(f); return v;
}
static std::vector<uint8_t> Unpack(const uint8_t* r, uint32_t sz, bool bitmapHeader) {
    std::vector<uint8_t> out;
    if (bitmapHeader) {          // name[16], .., dataSize@20, unpacked@40, data@48
        uint32_t ds = Get<uint32_t>(r + 20), un = Get<uint32_t>(r + 40);
        out.resize(un ? un : ds); uLongf n = out.size();
        if (un && un != ds) { if (uncompress(out.data(), &n, r + 48, ds) != Z_OK) out.clear(); } else memcpy(out.data(), r + 48, ds);
    } else {                     // games.lod: packed size, size, zlib
        uint32_t cs = Get<uint32_t>(r), un = Get<uint32_t>(r + 4);
        out.resize(un); uLongf n = un;
        if (uncompress(out.data(), &n, r + 8, cs) != Z_OK) out.clear();
    }
    return out;
}
int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage\n"); return 1; }
    std::string dir = argv[1];
    auto fb = ReadAll(dir + "/BITMAPS.LOD"), fg = ReadAll(dir + "/Games.lod"), fi = ReadAll(dir + "/icons.lod"), fs = ReadAll(dir + "/SPRITES.LOD");
    Lod B, G, I, S; if (!B.Open(fb.data(), fb.size()) || !G.Open(fg.data(), fg.size()) || !I.Open(fi.data(), fi.size()) || !S.Open(fs.data(), fs.size())) { fprintf(stderr, "lod\n"); return 1; }
    const uint8_t* r; uint32_t sz;
    if (!G.Find(argv[2], r, sz)) { fprintf(stderr, "no map\n"); return 1; }
    std::vector<uint8_t> m = Unpack(r, sz, false);
    if (!I.Find("dtile.bin", r, sz)) return 1;
    std::vector<uint8_t> dt = Unpack(r, sz, true);
    int nTiles = Get<int32_t>(dt.data());
    // textures by name -> key (as the game's BitmapId would be)
    std::vector<std::string> texName; std::map<std::string, int> texKey; std::vector<Image> tex;
    auto keyOf = [&](std::string n) {
        n = Lower(n); auto it = texKey.find(n); if (it != texKey.end()) return it->second;
        Image im; const uint8_t* rr; uint32_t ss; int k = -1;
        if (B.Find(n, rr, ss) && DecodeBitmap(rr, ss, im)) { k = (int)tex.size(); tex.push_back(im); texName.push_back(n); }
        texKey[n] = k; return k;
    };
    TexSize size = [&](int t, int& w, int& h) { if (t < 0 || t >= (int)tex.size()) return false; w = tex[t].w; h = tex[t].h; return true; };
    Geo g;
    int16_t offs[4]; for (int i = 0; i < 4; i++) offs[i] = Get<int16_t>(&m[162 + 4 * i]);
    const uint8_t* hm = &m[176]; const uint8_t* tm = &m[176 + 16384];
    AddTerrain(g, hm, tm, [&](int raw) {
        int idx = TileIndex(raw, offs); if (idx < 0 || idx >= nTiles) return -1;
        const uint8_t* t = &dt[4 + idx * 26];
        if (Get<uint16_t>(t + 24) & 0x40) return -1;
        return keyOf(std::string((const char*)t, strnlen((const char*)t, 16)));
    });
    size_t p = 176 + 3 * 16384; int nm = Get<int32_t>(&m[p]); p += 4;
    size_t hdr = p; p += (size_t)nm * 0xBC;
    for (int k = 0; k < nm; k++) {
        const uint8_t* b = &m[hdr + (size_t)k * 0xBC];
        int nv = Get<int32_t>(b + 0x44), nf = Get<int32_t>(b + 0x4C), nb = Get<int32_t>(b + 0x5C);
        size_t vs = p; p += (size_t)nv * 12; size_t fsx = p; p += (size_t)nf * 0x134; p += nf * 2; p += (size_t)nb * 8; size_t names = p; p += (size_t)nf * 10;
        AddModel(g, &m[fsx], nf, &m[vs], nv, size, [&](int fi2, const uint8_t*) {
            const char* n = (const char*)&m[names + fi2 * 10]; return keyOf(std::string(n, strnlen(n, 10))); });
    }
    printf("map %s: %d models, %zu triangles, %zu textures\n", argv[2], nm, g.count, tex.size());
    // camera
    float ex = argc > 4 ? atof(argv[4]) : -9700, ey = argc > 5 ? atof(argv[5]) : -14000, ez = argc > 6 ? atof(argv[6]) : 0;
    if (ez == 0) { int cx = (int)(64 + ex / 512), cy = (int)(64 - ey / 512); ez = hm[cy * 128 + cx] * 32.0f + 160; }
    float yaw = (argc > 7 ? atof(argv[7]) : 512) * 3.14159265f / 1024, pitch = (argc > 8 ? atof(argv[8]) : 0) * 3.14159265f / 1024;
    const int W = 960, H = 540; float f = 0.5f * H / tanf(30 * 3.14159265f / 180);   // 60 degrees vertical
    Mat V = ViewMatrix(ex, ey, ez, yaw, pitch), P = ProjMatrix(f, W / 2.0f, H / 2.0f, W, H, 8, 60000);
    std::vector<uint32_t> img(W * H, 0xFF6080C0); std::vector<float> zb(W * H, 1e30f);
    for (auto& kv : g.tris) {
        const Image& T = tex[kv.first]; const auto& v = kv.second;
        for (size_t i = 0; i + 2 < v.size(); i += 3) {
            float sx[3], sy[3], d[3]; bool ok = true;
            for (int j = 0; j < 3; j++) ok &= Project(V, P, W, H, v[i + j].x, v[i + j].y, v[i + j].z, sx[j], sy[j], d[j]);
            if (!ok) continue;
            int x0 = std::max(0, (int)std::min({sx[0], sx[1], sx[2]})), x1 = std::min(W - 1, (int)std::max({sx[0], sx[1], sx[2]}) + 1);
            int y0 = std::max(0, (int)std::min({sy[0], sy[1], sy[2]})), y1 = std::min(H - 1, (int)std::max({sy[0], sy[1], sy[2]}) + 1);
            float a = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]); if (fabsf(a) < 1e-6f) continue;
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                float w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / a;
                float w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / a, w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                float iz = w0 / d[0] + w1 / d[1] + w2 / d[2], z = 1 / iz;
                if (z >= zb[y * W + x]) continue;
                float u = (w0 * v[i].u / d[0] + w1 * v[i + 1].u / d[1] + w2 * v[i + 2].u / d[2]) * z;
                float vv = (w0 * v[i].v / d[0] + w1 * v[i + 1].v / d[1] + w2 * v[i + 2].v / d[2]) * z;
                int tx = ((int)floorf(u * T.w) % T.w + T.w) % T.w, ty = ((int)floorf(vv * T.h) % T.h + T.h) % T.h;
                zb[y * W + x] = z; img[y * W + x] = T.px[ty * T.w + tx];
            }
        }
    }
    FILE* o = fopen(argv[3], "wb"); fprintf(o, "P6 %d %d 255\n", W, H);
    for (uint32_t c : img) { uint8_t b[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; fwrite(b, 1, 3, o); }
    fclose(o);
    // a sprite decode check
    if (S.Find("gobfia0", r, sz)) { Image si; printf("sprite gobfia0: %s %dx%d\n", DecodeSprite(r, sz, B, si) ? "ok" : "FAILED", si.w, si.h); }
    return 0;
}
