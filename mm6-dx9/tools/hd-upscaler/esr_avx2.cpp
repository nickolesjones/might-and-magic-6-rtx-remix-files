#include <stddef.h>
#define ESR_FUNC ESR_Conv_AVX2
#include "esr_kernel.inc"
void (*ESR_AVX2Ptr())(const float*, int, int, int, int, const float*, const float*, const float*, float*, bool) { return ESR_Conv_AVX2; }
