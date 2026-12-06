/*
 * kernels.h - the integer and FPU checksum loops, shared by the PSP build (work_cpu.c) and the
 * host reference calculator (tools/refcalc.c), so both compile the very same source.
 *
 * Rules that keep the result the same on every correct machine:
 *   - only 32-bit unsigned integer arithmetic (wraps the same everywhere);
 *   - only IEEE single-precision add / sub / mul / div / sqrt on normal numbers (no denormals,
 *     no infinities, no NaN), no libm except sqrtf; build with -ffp-contract=off (no fused
 *     multiply-add) and -fno-math-errno (sqrtf becomes the sqrt instruction);
 *   - the iteration count arrives as an argument, so the compiler cannot fold the loop.
 */
#ifndef POWERBENCH_KERNELS_H
#define POWERBENCH_KERNELS_H

#include <stdint.h>
#include <string.h>
#include <math.h>

static inline uint32_t f2u(float f)
{
	uint32_t u;
	memcpy(&u, &f, 4);
	return u;
}

/* Integer: xorshift32, multiply, two unsigned divisions (quotient and remainder), rotate. */
static uint32_t kernel_int(uint32_t n)
{
	uint32_t x = 0x12345678u, acc = 0x9E3779B9u;
	for (uint32_t i = 1; i <= n; i++) {
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		acc = acc * 0x01000193u + x;          /* mult */
		acc ^= x / (i | 1u);                  /* divu, quotient */
		acc += x % ((i & 0xFFu) + 3u);        /* divu, remainder */
		acc = (acc << 7) | (acc >> 25);
	}
	return acc;
}

/* FPU: a bounded chain of mul, add, sqrt, div, int->float; every value is hashed bit for bit.
 * x settles near 2.3, y near 0.4-0.8 (the i & 15 term keeps it moving), z stays below ~2000. */
static uint32_t kernel_fpu(uint32_t n)
{
	float x = 1.5f, y = 0.75f, z = 0.0f;
	uint32_t h = 0x811C9DC5u;
	for (uint32_t i = 0; i < n; i++) {
		x = sqrtf(x * 1.75f + y);
		y = (y + 0.5f + (float)(int)(i & 15u) * 0.0625f) / (x + 0.25f);
		z = z * 0.999f + (x - y);
		h = (h ^ f2u(x)) * 0x01000193u;
		h ^= f2u(z) + (h >> 11);
	}
	return h ^ f2u(y);
}

#endif
