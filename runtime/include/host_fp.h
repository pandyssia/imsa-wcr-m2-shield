// host_fp.h — host floating-point modes the guest arithmetic depends on.
#pragma once

#include <stdint.h>

// PPC has gradual underflow (see ppc_ctx.h), so the calling thread must not
// flush denormals to zero. Threads created afterwards inherit the mode.
static inline void recomp_host_fp_enable_denormals(void) {
#if defined(__x86_64__) || defined(_M_X64)
    unsigned int mxcsr = 0;
    __asm__ volatile("stmxcsr %0" : "=m"(mxcsr));
    mxcsr &= ~0x8040u; // clear FTZ (bit 15) and DAZ (bit 6)
    __asm__ volatile("ldmxcsr %0" :: "m"(mxcsr));
#elif defined(__arm__) && defined(__ARM_FP)
    // VFP only; Advanced SIMD (NEON) always flushes to zero.
    uint32_t fpscr = 0;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
    fpscr &= ~(1u << 24); // clear FZ
    __asm__ volatile("vmsr fpscr, %0" :: "r"(fpscr));
#endif
}