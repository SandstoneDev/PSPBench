/*
 * refcalc.c - computes the integer and FPU checksums of kernels.h on the host, so the PSP can
 * compare every repeat against a constant that does not depend on the PSP being correct.
 *
 *   gcc -O2 -ffp-contract=off -fno-math-errno -o refcalc tools/refcalc.c -lm && ./refcalc
 *
 * Needs IEEE single precision without excess precision (x86-64 SSE, AArch64: yes; x87: no).
 * The iteration counts come from powerbench.h, the same ones the PSP uses; build.sh runs this
 * and stops if the constants in powerbench.h are stale.
 */
#include <stdio.h>
#define POWERBENCH_HOST 1
#include "../powerbench.h"
#include "../kernels.h"

int main(void)
{
	volatile uint32_t ni = INT_ITERS, nf = FPU_ITERS;   /* not folded at compile time */
	printf("#define REF_INT_CONST    0x%08Xu\n", kernel_int(ni));
	printf("#define REF_FPU_CONST    0x%08Xu\n", kernel_fpu(nf));
	return 0;
}
