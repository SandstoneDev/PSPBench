/*
 * c1_timers.c - C1: what a timestamp costs in user mode, how fine it is, and whether it ever goes back.
 *
 * Cost: a batch of k calls of one source is timed with two sceKernelGetSystemTimeLow reads around it;
 * k is chosen so that a batch lasts about 250 us (at least 256 calls), and 1500 batches are taken.
 * The figure per call is batch time / k, so it includes the loop (about 3 cycles) and 1/k of the
 * bracketing reads. Median and p99 are over the 1500 batches; an interrupt that lands in a batch
 * shows up in its p99 and max.
 *
 * Back-to-back reads: 100000 reads of a time source in a row. The differences between consecutive
 * reads give the resolution (smallest non-zero step), how often two reads return the same value,
 * the spread (p50 / p99 / p99.9 / max), and every step backwards.
 *
 * The CP0 Count register is not offered: no user-mode syscall reads it (see profcal.h).
 */
#include <pspkernel.h>
#include <psputils.h>
#include <psprtc.h>
#include <malloc.h>
#include <string.h>
#include "profcal.h"

C1Res g_c1[2];
const char *const g_src_name[SRC_COUNT] = {
	"empty call (ref)", "GetThreadId (ref)", "GetSystemTimeLow", "GetSystemTimeWide",
	"GetSystemTime", "RtcGetCurrentTick", "LibcClock", "LibcGettimeofday",
};

static volatile uint32_t g_acc;

static void __attribute__((noinline)) empty_call(void) { __asm__ volatile(""); }

/* k calls of source s, nothing else in the loop but the call and an add */
static void __attribute__((noinline)) run_src(int s, uint32_t k)
{
	uint32_t acc = 0;
	SceKernelSysClock clk;
	u64 tick;
	SceKernelTimeval tv;
	switch (s) {
	case SRC_FUNC:    for (uint32_t i = 0; i < k; i++) empty_call(); break;
	case SRC_THID:    for (uint32_t i = 0; i < k; i++) acc += (uint32_t)sceKernelGetThreadId(); break;
	case SRC_LOW:     for (uint32_t i = 0; i < k; i++) acc += sceKernelGetSystemTimeLow(); break;
	case SRC_WIDE:    for (uint32_t i = 0; i < k; i++) acc += (uint32_t)sceKernelGetSystemTimeWide(); break;
	case SRC_SYSTIME: for (uint32_t i = 0; i < k; i++) { sceKernelGetSystemTime(&clk); acc += clk.low; } break;
	case SRC_RTC:     for (uint32_t i = 0; i < k; i++) { sceRtcGetCurrentTick(&tick); acc += (uint32_t)tick; } break;
	case SRC_CLOCK:   for (uint32_t i = 0; i < k; i++) acc += (uint32_t)sceKernelLibcClock(); break;
	case SRC_GTOD:    for (uint32_t i = 0; i < k; i++) { sceKernelLibcGettimeofday(&tv, NULL); acc += (uint32_t)tv.tv_usec; } break;
	}
	g_acc += acc;
}

/* one read of a time source as a 64-bit value in its own unit */
static uint64_t read_src(int s)
{
	SceKernelSysClock clk;
	u64 tick;
	SceKernelTimeval tv;
	switch (s) {
	case SRC_LOW:     return sceKernelGetSystemTimeLow();
	case SRC_WIDE:    return (uint64_t)sceKernelGetSystemTimeWide();
	case SRC_SYSTIME: sceKernelGetSystemTime(&clk); return ((uint64_t)clk.hi << 32) | clk.low;
	case SRC_RTC:     sceRtcGetCurrentTick(&tick); return tick;
	case SRC_CLOCK:   return (uint64_t)(uint32_t)sceKernelLibcClock();
	case SRC_GTOD:    sceKernelLibcGettimeofday(&tv, NULL); return (uint64_t)tv.tv_sec * 1000000u + (uint32_t)tv.tv_usec;
	}
	return 0;
}

#define NBATCH 1500
#define NREAD  100000

static void cost(int s, SrcRes *r, double mhz)
{
	static float per[NBATCH];
	/* size the batch: about 250 us, at least 256 calls */
	uint32_t k = 256;
	for (int tries = 0; tries < 12; tries++) {
		uint32_t t0 = now_us();
		run_src(s, k);
		uint32_t t = now_us() - t0;
		if (t >= 250 || k >= (1u << 20)) break;
		k = t < 8 ? k * 16 : (uint32_t)((uint64_t)k * 250u / t) + 1u;
	}
	for (int i = 0; i < NBATCH; i++) {
		uint32_t t0 = now_us();
		run_src(s, k);
		uint32_t t = now_us() - t0;
		per[i] = (float)((double)t * 1000.0 / (double)k);
	}
	stats_f(per, NBATCH, &r->ns);
	r->cycles_p50 = r->ns.p50 * mhz / 1000.0;
	r->have = 1;
}

static void back_to_back(int s, SrcRes *r)
{
	uint32_t *d = (uint32_t *)malloc(NREAD * sizeof(uint32_t));
	if (!d) return;
	uint64_t prev = read_src(s);
	uint32_t zero = 0, back = 0, minstep = 0xFFFFFFFFu;
	for (uint32_t i = 0; i < NREAD; i++) {
		uint64_t v = read_src(s);
		int back_step = (s == SRC_LOW || s == SRC_CLOCK) ? ((int32_t)((uint32_t)v - (uint32_t)prev) < 0) : (v < prev);
		uint64_t step = back_step ? 0 : (s == SRC_LOW || s == SRC_CLOCK ? (uint32_t)((uint32_t)v - (uint32_t)prev) : v - prev);
		if (back_step) back++;
		if (step == 0 && !back_step) zero++;
		if (step && step < minstep) minstep = step > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)step;
		d[i] = step > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)step;
		prev = v;
	}
	Stats st;
	stats_u32(d, NREAD, &st);
	r->reads = NREAD;
	r->zero_deltas = zero;
	r->backwards = back;
	r->min_step = minstep == 0xFFFFFFFFu ? 0 : minstep;
	r->d_p50 = (uint32_t)st.p50;
	r->d_p99 = (uint32_t)st.p99;
	r->d_p999 = d[NREAD - 1 - NREAD / 1000];
	r->d_max = (uint32_t)st.max;
	r->unit = (s == SRC_CLOCK) ? "clock" : "us";
	free(d);
}

void c1_run(C1Res *r)
{
	for (int s = 0; s < SRC_COUNT; s++) {
		progress("C1 @%d: %s cost...", r->want, g_src_name[s]);
		cost(s, &r->src[s], r->mhz);
		if (s >= SRC_LOW) {
			progress("C1 @%d: %s back-to-back reads...", r->want, g_src_name[s]);
			back_to_back(s, &r->src[s]);
		}
	}
	int64_t worst = 0;
	for (int i = 0; i < 10000; i++) {
		uint32_t lo = sceKernelGetSystemTimeLow();
		uint32_t wl = (uint32_t)sceKernelGetSystemTimeWide();
		int64_t diff = (int32_t)(wl - lo);
		if (diff < 0) diff = -diff;
		if (diff > worst) worst = diff;
	}
	r->low_vs_wide_max = worst;
	r->have = 1;

	log_printf("--- C1 time sources at %d (measured %.1f MHz, set rc 0x%08X, getters %d/%d) ---\n", r->want,
	           r->mhz, (unsigned)r->set_rc, r->getter_cpu, r->getter_bus);
	log_printf("C1 columns: ns per call over %d batches (min p50 p90 p99 max mean), cycles at p50; "
	           "back-to-back over %d reads: zero-step count, min step, backwards, step p50/p99/p99.9/max\n",
	           NBATCH, NREAD);
	for (int s = 0; s < SRC_COUNT; s++) {
		const SrcRes *x = &r->src[s];
		if (!x->have) continue;
		log_printf("C1@%d %-18s ns %.1f %.1f %.1f %.1f %.1f %.1f cyc %.0f", r->want, g_src_name[s], x->ns.min,
		           x->ns.p50, x->ns.p90, x->ns.p99, x->ns.max, x->ns.mean, x->cycles_p50);
		if (x->reads)
			log_printf(" | zero %u min %u back %u step %u/%u/%u/%u %s\n", (unsigned)x->zero_deltas,
			           (unsigned)x->min_step, (unsigned)x->backwards, (unsigned)x->d_p50, (unsigned)x->d_p99,
			           (unsigned)x->d_p999, (unsigned)x->d_max, x->unit);
		else
			log_printf("\n");
	}
	log_printf("C1@%d Low vs Wide (low 32 bits), 10000 pairs read back to back: max |diff| %lld us\n", r->want,
	           (long long)r->low_vs_wide_max);
	log_printf("C1@%d CP0 Count: no user-mode syscall (uOFW: InterruptManagerForKernel only); not tried\n", r->want);
}
