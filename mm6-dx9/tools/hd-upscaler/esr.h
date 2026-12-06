#pragma once
bool ESR_Init(bool* avx2);
void ESR_Run(const float* rgb, int H, int W, float* out);
