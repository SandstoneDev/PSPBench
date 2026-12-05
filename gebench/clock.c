/*
 * CPU/bus clock control and the CPU-loop clock check.
 *
 * Two traps with custom firmware (ARK) and a PLL overclock:
 *  - scePowerGetCpuClockFrequencyInt / scePowerGetBusClockFrequencyInt keep
 *    reporting 333/166 even when the CPU really runs at 443 MHz, so the "clk"
 *    column of the table cannot be trusted there;
 *  - once the clock has been raised, a request for a lower clock is silently ignored.
 * cpu_loop_us() is the honest indicator: a fixed loop whose time scales as
 * 1 / real CPU clock (443 MHz gives about 0.75x the stock time).
 * Holding R at boot sets g_keep_clocks: the program then never changes the clocks.
 */
#include <pspkernel.h>
#include <psppower.h>
#include "gebench.h"

int g_keep_clocks = 0;
unsigned int g_boot_loop_us = 0;

/* Times a fixed 2M-iteration CPU loop, best of 3, in microseconds. */
unsigned int cpu_loop_us(void)
{
	unsigned int best = 0xFFFFFFFFu;
	int k;
	for (k = 0; k < 3; ++k) {
		int n = 2000000;
		SceInt64 t0 = sceKernelGetSystemTimeWide();
		/* Hand-written so the compiler cannot change or remove it: 1 add + 1 branch per iteration. */
		__asm__ volatile(".set push\n\t.set noreorder\n1:\taddiu %0, %0, -1\n\tbnez %0, 1b\n\tnop\n\t.set pop\n" : "+r"(n));
		SceInt64 dt = sceKernelGetSystemTimeWide() - t0;
		if ((unsigned int)dt < best) best = (unsigned int)dt;
	}
	return best;
}

/* slow = 1: 222/222/111 MHz (test I), otherwise the stock 333/333/166. */
void set_clock(int slow)
{
	if (g_keep_clocks) return;
	if (slow) scePowerSetClockFrequency(222, 222, 111);
	else      scePowerSetClockFrequency(333, 333, 166);
}
