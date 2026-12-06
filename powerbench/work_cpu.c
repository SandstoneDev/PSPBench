/*
 * work_cpu.c - the CPU checksum workloads: integer, FPU, VFPU.
 *
 * Each call runs a fixed number of iterations of the same instruction sequence and returns a
 * 32-bit checksum. On a correct CPU every call returns the same value; a different value means
 * the CPU computed something wrong (the stability test counts them in main.c / check_result).
 *
 * The integer and FPU loops live in kernels.h, which tools/refcalc.c also compiles on the host:
 * their checksums can be compared with constants (REF_INT_CONST, REF_FPU_CONST in powerbench.h).
 * This file is compiled with -ffp-contract=off -fno-math-errno (Makefile), as the host is.
 *
 * The VFPU loop is one inline-asm block (so the compiler cannot split register lifetimes across
 * asm statements). It needs the calling thread to have PSP_THREAD_ATTR_VFPU (main.c sets it on
 * the main thread), otherwise the VFPU state is not saved across thread switches.
 */
#include <pspkernel.h>
#include "powerbench.h"
#include "kernels.h"

static volatile uint32_t g_int_iters = INT_ITERS, g_fpu_iters = FPU_ITERS;   /* not foldable */

uint32_t work_int(void) { return kernel_int(g_int_iters); }
uint32_t work_fpu(void) { return kernel_fpu(g_fpu_iters); }

/* ------------------------------------------------------------------ VFPU
 * M000 = A, an orthogonal matrix (two plane rotations, cos 0.6 / sin 0.8), so repeated products
 * neither grow nor shrink (apart from rounding). M100 = B, the running matrix.
 * One iteration:
 *     vmmul.q M200, M000, M100     M2 = A x B         (vd never overlaps vs / vt: VFPU manual 5.5.1)
 *     vmmul.q M100, M000, M200     B  = A x M2
 *     vdot.q  S300, C100, C200     a dot product of a column of B and of M2
 *     vadd.s  S301, S301, S300     accumulated
 * At the end B (16 floats) and C300 (4 floats) are stored and hashed bit for bit.
 * The inputs are read by the CPU first, so the lv.q at the start hit the D-cache (the lv.q
 * cache-miss erratum, VFPU Users Manual 2.4.1, concerns a refill caused by lv.q). */
static float g_vin[32] __attribute__((aligned(64))) = {
	/* A, column by column */
	0.6f, 0.8f, 0.0f, 0.0f,
	-0.8f, 0.6f, 0.0f, 0.0f,
	0.0f, 0.0f, 0.8f, 0.6f,
	0.0f, 0.0f, -0.6f, 0.8f,
	/* B */
	1.0f, 0.25f, -0.5f, 0.125f,
	0.5f, 1.0f, 0.25f, -0.75f,
	-0.25f, 0.5f, 1.0f, 0.375f,
	0.75f, -0.125f, 0.5f, 1.0f,
};
static float g_vout[20] __attribute__((aligned(64)));
static volatile uint32_t g_vfpu_iters = VFPU_ITERS;

uint32_t work_vfpu(void)
{
	uint32_t n = g_vfpu_iters;
	volatile uint32_t touch = 0;
	for (int i = 0; i < 32; i += 16) touch += ((volatile uint32_t *)g_vin)[i];   /* 2 cache lines */
	(void)touch;
	__asm__ volatile(
		".set push\n"
		".set noreorder\n"
		"lv.q    C000, 0(%1)\n"
		"lv.q    C010, 16(%1)\n"
		"lv.q    C020, 32(%1)\n"
		"lv.q    C030, 48(%1)\n"
		"lv.q    C100, 64(%1)\n"
		"lv.q    C110, 80(%1)\n"
		"lv.q    C120, 96(%1)\n"
		"lv.q    C130, 112(%1)\n"
		"vzero.q C300\n"
		"1:\n"
		"vmmul.q M200, M000, M100\n"
		"vmmul.q M100, M000, M200\n"
		"vdot.q  S300, C100, C200\n"
		"vadd.s  S301, S301, S300\n"
		"addiu   %0, %0, -1\n"
		"bnez    %0, 1b\n"
		"nop\n"
		"sv.q    C100, 0(%2)\n"
		"sv.q    C110, 16(%2)\n"
		"sv.q    C120, 32(%2)\n"
		"sv.q    C130, 48(%2)\n"
		"sv.q    C300, 64(%2)\n"
		".set pop\n"
		: "+r"(n)
		: "r"(g_vin), "r"(g_vout)
		: "memory");
	uint32_t h = 0x811C9DC5u;
	for (int i = 0; i < 20; i++) h = (h ^ f2u(g_vout[i])) * 0x01000193u;
	return h;
}
