/*
 * Linker wraps that let sceGeDrawSync(1) report STALLING.
 *
 * The firmware quirk (seen with GEBENCH on hardware, confirmed in the uOFW
 * reimplementation of ge.prx: src/kd/ge/stall.S and ge.c):
 *  - ge.prx writes the stall address to the hardware register masked to 29 bits,
 *    but keeps the caller's value unchanged in its own list record (dl->stall);
 *  - sceGeDrawSync(1) and sceGeListSync(id, 1) report STALLING only when
 *    dl->stall equals the hardware list address, which is always 29-bit;
 *  - pspsdk's libgu passes the UNCACHED list pointer (address | 0x40000000) as
 *    the stall address, so the two never match and STALLING is never reported.
 *
 * The Makefile links with -Wl,--wrap=<name> for the three calls that take a stall
 * address, so every call from libgu lands in a __wrap_ function below, which passes
 * the 29-bit form on to the real function (__real_). The GE sees the same address
 * either way, because the firmware masks it anyway: drawing does not change, only
 * the driver's status report does.
 *
 * g_stall_fix = 0 restores the raw libgu behaviour. The sampler validation uses it
 * to run V3 both ways ("V3 starved raw" and "V3 starved fix").
 */
#include <pspge.h>
#include "gebench.h"

volatile int g_stall_fix = 1;

int __real_sceGeListUpdateStallAddr(int qid, void *stall);
int __real_sceGeListEnQueue(const void *list, void *stall, int cbid, PspGeListArgs *arg);
int __real_sceGeListEnQueueHead(const void *list, void *stall, int cbid, PspGeListArgs *arg);

static inline void *to_29bit(void *stall)
{
	return (g_stall_fix && stall) ? (void *)((unsigned)stall & 0x1FFFFFFFu) : stall;
}

int __wrap_sceGeListUpdateStallAddr(int qid, void *stall)
{
	return __real_sceGeListUpdateStallAddr(qid, to_29bit(stall));
}

int __wrap_sceGeListEnQueue(const void *list, void *stall, int cbid, PspGeListArgs *arg)
{
	return __real_sceGeListEnQueue(list, to_29bit(stall), cbid, arg);
}

int __wrap_sceGeListEnQueueHead(const void *list, void *stall, int cbid, PspGeListArgs *arg)
{
	return __real_sceGeListEnQueueHead(list, to_29bit(stall), cbid, arg);
}
