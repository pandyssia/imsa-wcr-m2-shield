// Denormals must survive: the guest relies on gradual underflow.
#include <float.h>
#include <stdio.h>

#include "host_fp.h"

int main(void) {
#if defined(__arm__) && defined(__ARM_FP)
    // Start with flush-to-zero set, so the call has something to undo.
    unsigned int fpscr = 0;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
    fpscr |= 1u << 24;
    __asm__ volatile("vmsr fpscr, %0" :: "r"(fpscr));
#endif
    recomp_host_fp_enable_denormals();

    volatile float f = FLT_MIN;
    volatile double d = DBL_MIN;
    volatile float half_f = f * 0.5f;
    volatile double half_d = d * 0.5;
    if (half_f == 0.0f || half_d == 0.0) {
        fprintf(stderr, "denormal result was flushed to zero\n");
        return 1;
    }
    return 0;
}