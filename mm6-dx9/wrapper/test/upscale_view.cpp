// Offline look at MM6 DX9's own HD pictures (src/upscale.h) against MM6's originals and the Graphics Enhancer's HD art.
// usage: upscale_view <Data dir> <out dir> name[:s] ...   (":s" = a sprite)   writes <name>.ppm: original x4 | ours | enhancer
#include "../src/upscale.h"
#include <stdio.h>
using namespace wl;
static std::vector<uint8_t> ReadAll(const std::string& p) { std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); v.resize(n); if (fread(v.data(), 1, n, f) != (size_t)n) v.clear(); fclose(f); return v; }
int main(int argc, char** argv) {
    std::string dir = argv[1], od = argv[2];
    auto fb = ReadAll(dir + "/BITMAPS.LOD"), fs = ReadAll(dir + "/SPRITES.LOD"), fhb = ReadAll(dir + "/zz_MM6GraphicsEnhancer-Test.bitmaps.lod"), fhs = ReadAll(dir + "/hd.sprites.lod");
    Lod B, S, HB, HS; B.Open(fb.data(), fb.size()); S.Open(fs.data(), fs.size()); HB.Open(fhb.data(), fhb.size()); HS.Open(fhs.data(), fhs.size());
    if (argc == 3) { int n = 0; for (auto& kv : (getenv("SPR") ? S : B).files) { if (n++ % 40 == 0) printf("%s ", kv.first.c_str()); } printf("\n"); return 0; }
    for (int a = 3; a < argc; a++) {
        std::string nm = argv[a]; bool spr = nm.size() > 2 && nm.substr(nm.size() - 2) == ":s"; if (spr) nm.resize(nm.size() - 2);
        const uint8_t* r; uint32_t sz; Image o, ge; bool haveGe = false;
        if (spr) { if (!S.Find(nm, r, sz) || !DecodeSprite(r, sz, B, o)) { printf("no %s\n", nm.c_str()); continue; } haveGe = HS.Find(nm, r, sz) && DecodeSprite(r, sz, B, ge); }
        else { if (!B.Find(nm, r, sz) || !DecodeBitmap(r, sz, o)) { printf("no %s\n", nm.c_str()); continue; } haveGe = HB.Find(nm, r, sz) && DecodeBitmap(r, sz, ge); }
        int f = std::max(o.w, o.h) * 4 <= 1024 ? 4 : 2;
        Image u; up::Upscale(o, u, f, spr);
        int W = u.w, H = u.h, cols = 3;
        std::vector<uint8_t> img((size_t)W * cols * H * 3, 0);
        auto put = [&](int col, int x, int y, uint32_t c) { float a = spr ? (c >> 24) / 255.0f : 1; uint8_t bg = ((x / 16 + y / 16) & 1) ? 90 : 60;
            size_t i = ((size_t)y * W * cols + col * W + x) * 3; img[i] = (uint8_t)(((c >> 16) & 255) * a + bg * (1 - a)); img[i + 1] = (uint8_t)(((c >> 8) & 255) * a + bg * (1 - a)); img[i + 2] = (uint8_t)((c & 255) * a + bg * (1 - a)); };
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            put(0, x, y, o.px[(size_t)(y * o.h / H) * o.w + x * o.w / W]);
            put(1, x, y, u.px[(size_t)y * W + x]);
            if (haveGe) put(2, x, y, ge.px[(size_t)(y * ge.h / H) * ge.w + x * ge.w / W]); else put(2, x, y, 0xFF202020u);
        }
        std::string p = od + "/" + nm + ".ppm"; FILE* fo = fopen(p.c_str(), "wb"); fprintf(fo, "P6 %d %d 255\n", W * cols, H); fwrite(img.data(), 1, img.size(), fo); fclose(fo);
        printf("%s %dx%d -> %dx%d (enhancer %s %dx%d)\n", nm.c_str(), o.w, o.h, W, H, haveGe ? "yes" : "no", ge.w, ge.h);
    }
}
