// Pass-through for the internal ddraw.dll exports that other Windows components link to by
// name (d3dim.dll / d3dim700.dll, used when Direct3D runs on top of DirectDraw). Because a module
// called ddraw.dll - this one - is already loaded, Windows binds them to us, so every export of the
// system ddraw.dll must exist here. Each stub jumps straight into the real function with the
// caller's stack untouched, so no signatures are needed.
#include "common.h"

extern "C" FARPROC WINAPI Fwd_Resolve(const char* name) {
    FARPROC p = RealDDraw(name);
    if (!p) Log("ddraw pass-through: %s not found in system ddraw.dll", name);
    return p;
}

// stub: load cached pointer; resolve on first use; jump (eax/ecx/edx are free at a stdcall entry)
#define FWD(name)                                                              \
    extern "C" FARPROC fwdp_##name;                                            \
    FARPROC fwdp_##name = nullptr;                                             \
    asm(".text\n.globl _fwd_" #name "\n_fwd_" #name ":\n"                      \
        "  movl _fwdp_" #name ", %eax\n"                                       \
        "  testl %eax, %eax\n"                                                 \
        "  jnz 1f\n"                                                           \
        "  pushl $fwdn_" #name "\n"                                            \
        "  call _Fwd_Resolve@4\n"                                              \
        "  movl %eax, _fwdp_" #name "\n"                                       \
        "  testl %eax, %eax\n"                                                 \
        "  jnz 1f\n"                                                           \
        "  movl $0x80004001, %eax\n" /* E_NOTIMPL if the system lacks it */    \
        "  ret\n"                                                              \
        "1: jmp *%eax\n"                                                       \
        ".section .rdata,\"dr\"\nfwdn_" #name ": .asciz \"" #name "\"\n.text\n");

FWD(CompleteCreateSysmemSurface)
FWD(D3DParseUnknownCommand)
FWD(DDGetAttachedSurfaceLcl)
FWD(DDInternalLock)
FWD(DDInternalUnlock)
FWD(DSoundHelp)
FWD(GetDDSurfaceLocal)
FWD(GetOLEThunkData)
FWD(GetSurfaceFromDC)
FWD(RegisterSpecialCase)
