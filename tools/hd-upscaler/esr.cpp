// Real-ESRGAN "realesr-general-x4v3" (SRVGGNetCompact; BSD-3-Clause, Xintao Wang et al.), weights mixed 50/50 with
// its no-denoise twin (denoise strength 0.5). Plain C++ inference: 34 3x3 convolutions with PReLU, pixel shuffle x4,
// plus the nearest-neighbour upscaled input. The AVX2+FMA kernel is used when the CPU has it.
#include <stdint.h>
#include <string.h>
#include <vector>
#include <algorithm>
#include "esr.h"
typedef void (*ConvFn)(const float*, int, int, int, int, const float*, const float*, const float*, float*, bool);
ConvFn ESR_PlainPtr();
ConvFn ESR_AVX2Ptr();
#ifdef _WIN32
__asm__(".section .rdata,\"dr\"\n");
#else
__asm__(".section .rodata\n");
#endif
__asm__(".globl esr_weights_blob\n.balign 16\nesr_weights_blob:\n.incbin \"esr_weights.bin\"\n.globl esr_weights_end\nesr_weights_end:\n.text\n");
extern "C" const uint8_t esr_weights_blob[], esr_weights_end[];

struct Layer { int C, O; const float *b, *w, *a; };
static std::vector<Layer> g_layers;
static ConvFn g_conv = nullptr;

bool ESR_Init(bool* avx2) {
    const uint8_t* p = esr_weights_blob;
    if (memcmp(p, "ESR1", 4)) return false;
    int32_t n; memcpy(&n, p + 4, 4); p += 8;
    g_layers.clear();
    for (int l = 0; l < n; l++) {
        Layer L; int32_t c, o; memcpy(&c, p, 4); memcpy(&o, p + 4, 4); p += 8;
        L.C = c; L.O = o;
        L.b = (const float*)p; p += 4 * o;
        L.w = (const float*)p; p += 4ull * 9 * c * o;
        L.a = l < n - 1 ? (const float*)p : nullptr; if (l < n - 1) p += 4 * o;
        g_layers.push_back(L);
    }
    if (p != esr_weights_end) return false;
    bool has = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
    g_conv = has ? ESR_AVX2Ptr() : ESR_PlainPtr();
    if (avx2) *avx2 = has;
    return true;
}

// rgb: H x W x 3, 0..1. out: 4H x 4W x 3.
void ESR_Run(const float* rgb, int H, int W, float* out) {
    const size_t P = (size_t)(H + 2) * (W + 2);
    std::vector<float> in(P * 3 + 64, 0.0f), a(P * 64 + 128, 0.0f), b(P * 64 + 128, 0.0f), last((size_t)H * W * 48 + 128);
    for (int y = 0; y < H; y++) memcpy(&in[((size_t)(y + 1) * (W + 2) + 1) * 3], rgb + (size_t)y * W * 3, (size_t)W * 3 * 4);
    const float* src = in.data();
    float* bufs[2] = {a.data(), b.data()};
    int n = (int)g_layers.size();
    for (int l = 0; l < n; l++) {
        const Layer& L = g_layers[l];
        bool isLast = l == n - 1;
        float* dst = isLast ? last.data() : bufs[l & 1];
        g_conv(src, H, W, L.C, L.O, L.b, L.w, L.a, dst, !isLast);
        src = dst;
    }
    const int W4 = W * 4;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const float* t = &last[((size_t)y * W + x) * 48];
        const float* s = rgb + ((size_t)y * W + x) * 3;
        for (int c = 0; c < 3; c++) for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++)
            out[((size_t)(4 * y + i) * W4 + 4 * x + j) * 3 + c] = t[c * 16 + i * 4 + j] + s[c];
    }
}
