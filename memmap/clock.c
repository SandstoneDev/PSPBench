/*
 * clock.c - the real CPU clock, measured, never taken from a getter.
 *
 * Under ARK's "443" profile scePowerGetCpuClockFrequencyInt still says 333 while the CPU runs at
 * about 454 MHz, and ARK's fixed cpuclock makes scePowerSetClockFrequency return 0 without
 * changing anything (PSPBench GEBENCH / MEBENCH / POWERBENCH). So every log line about a clock carries this
 * measurement.
 *
 * Method (as MEBENCH S1): two loops of dependent addu, 64 and 128 per iteration. One addu takes
 * one cycle; the difference of the two loop times per iteration, divided by 64, is one cycle,
 * free of the loop overhead. Timed against the 1 MHz system timer, best of 3, 100000 iterations
 * (about 38 ms for the long loop at 333 MHz).
 */
#include <pspkernel.h>
#include "memmap.h"

#define CHAIN_LOOP(BODY) \
	__asm__ volatile(".set push\n.set noreorder\n" \
	                 "    li $8, 1\n    li $9, 3\n" \
	                 "1:\n" BODY \
	                 "    addiu %0, %0, -1\n" \
	                 "    bnez  %0, 1b\n" \
	                 "    nop\n" \
	                 ".set pop\n" : "+r"(reps) : : "$8", "$9")
#define REPT(n, ins) ".rept " #n "\n" ins "\n.endr\n"

static __attribute__((noinline)) void chain64(uint32_t reps)  { CHAIN_LOOP(REPT(64, "addu $8, $8, $9")); }
static __attribute__((noinline)) void chain128(uint32_t reps) { CHAIN_LOOP(REPT(128, "addu $8, $8, $9")); }

static uint32_t best_us(void (*fn)(uint32_t), uint32_t reps)
{
	uint32_t best = 0xFFFFFFFFu;
	for (int k = 0; k < 3; k++) {
		uint32_t t0 = now_us();
		fn(reps);
		uint32_t t = now_us() - t0;
		if (t < best) best = t;
	}
	return best;
}

double cpu_mhz_measure(void)
{
	const uint32_t reps = 100000u;
	uint32_t a = best_us(chain64, reps), b = best_us(chain128, reps);
	if (b <= a) return 0.0;
	/* (b - a) us for reps * 64 cycles */
	return (double)reps * 64.0 / (double)(b - a);
}
