#include <stddef.h>
#define ESR_FUNC ESR_Conv_Plain
#include "esr_kernel.inc"
void (*ESR_PlainPtr())(const float*, int, int, int, int, const float*, const float*, const float*, float*, bool) { return ESR_Conv_Plain; }
