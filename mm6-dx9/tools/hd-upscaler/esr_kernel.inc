// One 3x3 convolution layer (+ PReLU) over an HWC image with a 1-pixel zero border.
// in: (H+2) x (W+2) x C, out: written into (H+2) x (W+2) x O with its border left zero (or plain H x W x O when
// outPadded is false). wt: [dy][dx][c][o]. Compiled twice (plain SSE2 and AVX2+FMA); picked at run time.
static void ESR_FUNC(const float* in, int H, int W, int C, int O, const float* bias, const float* wt,
                     const float* prelu, float* out, bool outPadded) {
    const int Wp = W + 2;
    float acc0[64], acc1[64];
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x += 2) {
            const bool two = x + 1 < W;
            for (int o = 0; o < O; o++) acc0[o] = acc1[o] = bias[o];
            for (int dy = 0; dy < 3; dy++) {
                const float* row = in + ((size_t)(y + dy) * Wp + x) * C;      // 3 (or 4) pixels, channels contiguous
                const float* wr = wt + (size_t)dy * 3 * C * O;
                const int K = 3 * C;
                for (int k = 0; k < K; k++) {
                    const float v0 = row[k], v1 = row[k + C];
                    const float* w = wr + (size_t)k * O;
                    for (int o = 0; o < O; o++) { acc0[o] += v0 * w[o]; acc1[o] += v1 * w[o]; }
                }
            }
            float* d0 = outPadded ? out + ((size_t)(y + 1) * Wp + x + 1) * O : out + ((size_t)y * W + x) * O;
            for (int o = 0; o < O; o++) {
                float a = acc0[o]; if (prelu && a < 0) a *= prelu[o]; d0[o] = a;
            }
            if (two) {
                float* d1 = d0 + O;
                for (int o = 0; o < O; o++) {
                    float a = acc1[o]; if (prelu && a < 0) a *= prelu[o]; d1[o] = a;
                }
            }
        }
    }
}
