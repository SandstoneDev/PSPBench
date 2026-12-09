/*
 * hooks.c - the -finstrument-functions hooks of the three instrumented variants of hooked.c.
 * Not instrumented itself (the Makefile adds the flag to hooked.c only).
 *
 *   e  empty: the cost of the two calls GCC inserts, and nothing else
 *   s  shadow stack: enter stores the function's address and raises the depth, exit lowers it.
 *      No timestamp. A sampler (c5_sampler.c) reads the stack from a timer interrupt. Enter writes
 *      fn[d] before it publishes depth = d + 1, so an interrupt between the two stores sees the old
 *      depth; exit lowers depth only, so the entry above it may stay stale, which a reader never
 *      looks at. Interrupts preempt this code but never run it, so no lock is needed.
 *   t  timestamp hooks: one sceKernelGetSystemTimeLow on enter and one on exit, the minimum an
 *      instrumenting profiler with a time per call would pay (option B, rejected in the design)
 */
#include <pspkernel.h>
#include "profcal.h"

Shadow g_shadow;
volatile uint32_t g_timed_sink;

void hook_enter_e(void *fn, void *site);
void hook_exit_e(void *fn, void *site);
void hook_enter_s(void *fn, void *site);
void hook_exit_s(void *fn, void *site);
void hook_enter_t(void *fn, void *site);
void hook_exit_t(void *fn, void *site);

void hook_enter_e(void *fn, void *site) { (void)fn; (void)site; }
void hook_exit_e(void *fn, void *site) { (void)fn; (void)site; }

void hook_enter_s(void *fn, void *site)
{
	(void)site;
	uint32_t d = g_shadow.depth;
	if (d < SHADOW_MAX) g_shadow.fn[d] = (uint32_t)fn;
	else g_shadow.overflows++;
	g_shadow.depth = d + 1;
}

void hook_exit_s(void *fn, void *site)
{
	(void)fn; (void)site;
	g_shadow.depth--;
}

void hook_enter_t(void *fn, void *site)
{
	(void)fn; (void)site;
	g_timed_sink += sceKernelGetSystemTimeLow();
}

void hook_exit_t(void *fn, void *site)
{
	(void)fn; (void)site;
	g_timed_sink += sceKernelGetSystemTimeLow();
}
