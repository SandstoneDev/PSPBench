/*
 * hooked.c - code that a profiler instruments with -finstrument-functions.
 *
 * The Makefile compiles this file five times, with HKV = p, e, s, t or m:
 *   p  without -finstrument-functions (the plain reference)
 *   e  with it, hooks renamed to hook_enter_e / hook_exit_e (empty hooks)
 *   s  with it, hooks renamed to hook_enter_s / hook_exit_s (shadow-stack hooks: the design)
 *   t  with it, hooks renamed to hook_enter_t / hook_exit_t (a timestamp on enter and exit)
 *   m  with it, hooks renamed to hook_enter_m / hook_exit_m (per-thread shadow stacks, track.c), and
 *      -DHK_MULTI: fWait reports its wait to the thread tracker instead of g_shadow (build 2)
 * psp-objcopy --redefine-sym renames GCC's __cyg_profile_func_enter / _exit in each object, so the
 * variants live in one EBOOT and each calls its own hooks directly, with no dispatch in between.
 * Every function here gets the variant's suffix (HK(name) -> name_p, name_s, ...).
 *
 * The C5 workload (variant s) has functions of known cost: fA (with fA_inner inside), fB, fC (which
 * calls memset, a libc function that is not instrumented, so its time must be charged to fC), fD,
 * and fWait, which blocks in sceKernelDelayThread with the shadow stack's wait flag set.
 */
#include <pspkernel.h>
#include <string.h>
#include "profcal.h"

#define CAT_(a, b) a##_##b
#define CAT(a, b) CAT_(a, b)
#define HK(name) CAT(name, HKV)

#define UNIT 33300u   /* cycles: about 100 us at 333 MHz */

uint32_t HK(hk_tiny_loop)(uint32_t calls);
void HK(hk_round)(void);
void HK(hk_round_wait)(uint32_t wait_us);
void HK(hk_measure_truth)(double self_us[C5_NFUNC], double incl_us[C5_NFUNC]);
void HK(hk_worker_busy)(uint32_t cycles);
void *HK(hk_worker_busy_addr)(void);
extern void *const HK(hk_fn_addr)[C5_NFUNC];
extern volatile uint32_t HK(hk_wait_us);

/* ------------------------------------------------------------------ C4: a tiny function */
static uint32_t __attribute__((noinline)) HK(tiny)(uint32_t x)
{
	return x * 3u + 1u;
}

uint32_t HK(hk_tiny_loop)(uint32_t calls)
{
	uint32_t x = 7;
	for (uint32_t i = 0; i < calls; i++) x = HK(tiny)(x);
	return x;
}

/* ------------------------------------------------------------------ C5: functions of known cost */
static uint8_t g_buf_c[16 * 1024] __attribute__((aligned(64)));
volatile uint32_t HK(hk_wait_us);

static void __attribute__((noinline)) HK(fA_inner)(void) { spin_cycles(UNIT * 1); }
static void __attribute__((noinline)) HK(fA)(void) { spin_cycles(UNIT * 4); HK(fA_inner)(); }
static void __attribute__((noinline)) HK(fB)(void) { spin_cycles(UNIT * 3); }
static void __attribute__((noinline)) HK(fC)(void)
{
	spin_cycles(UNIT / 2);
	for (int k = 0; k < 4; k++) memset(g_buf_c, k, sizeof g_buf_c);   /* libc, not instrumented */
}
static void __attribute__((noinline)) HK(fD)(void) { spin_cycles(UNIT / 2); }
static void __attribute__((noinline)) HK(fWait)(uint32_t us)
{
	uint32_t t0 = now_us();
#ifdef HK_MULTI
	trk_wait_begin(0);                     /* slot 0 = the main thread */
	sceKernelDelayThread(us);
	trk_wait_end(0);
#else
	g_shadow.wait = 1;
	sceKernelDelayThread(us);
	g_shadow.wait = 0;
#endif
	HK(hk_wait_us) += now_us() - t0;
}

/* the worker thread's instrumented busy part (C5 part 2, build m) */
void __attribute__((noinline)) HK(hk_worker_busy)(uint32_t cycles) { spin_cycles(cycles); }
void *HK(hk_worker_busy_addr)(void) { return (void *)HK(hk_worker_busy); }

void *const HK(hk_fn_addr)[C5_NFUNC] = {
	(void *)HK(fA), (void *)HK(fA_inner), (void *)HK(fB), (void *)HK(fC), (void *)HK(fD), (void *)HK(fWait),
};

void HK(hk_round)(void)
{
	HK(fA)();
	HK(fB)();
	HK(fC)();
	HK(fD)();
}

void HK(hk_round_wait)(uint32_t wait_us)
{
	HK(hk_round)();
	HK(fWait)(wait_us);
}

/* The truth for C5: each piece timed on its own, 100 calls, best of 5 (us per call). Inclusive
 * times are what a call costs with everything below it; self = inclusive minus the instrumented
 * callees. The hooks of this variant run here too, exactly as in the sampled run. */
static double HK(time_us)(void (*fn)(void))
{
	double best = 1e30;
	for (int r = 0; r < 5; r++) {
		uint32_t t0 = now_us();
		for (int i = 0; i < 100; i++) fn();
		double t = (double)(now_us() - t0) / 100.0;
		if (t < best) best = t;
	}
	return best;
}

void HK(hk_measure_truth)(double self_us[C5_NFUNC], double incl_us[C5_NFUNC])
{
	incl_us[F_A] = HK(time_us)(HK(fA));
	incl_us[F_AINNER] = HK(time_us)(HK(fA_inner));
	incl_us[F_B] = HK(time_us)(HK(fB));
	incl_us[F_C] = HK(time_us)(HK(fC));
	incl_us[F_D] = HK(time_us)(HK(fD));
	incl_us[F_WAIT] = 0;
	for (int f = 0; f < C5_NFUNC; f++) self_us[f] = incl_us[f];
	self_us[F_A] = incl_us[F_A] - incl_us[F_AINNER];
}
