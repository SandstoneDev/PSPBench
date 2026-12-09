/*
 * c4_hooks.c - C4: what -finstrument-functions hooks cost per instrumented call.
 *
 * hk_tiny_loop_X(CALLS) calls a tiny noinline function CALLS times; X is one of the builds of
 * hooked.c (p plain, e empty hooks, s shadow stack, t timestamps, m per-thread shadow stacks picked by
 * the stack pointer, with two threads registered as in C5 part 2). Each variant runs REPS repeats,
 * interleaved (p, e, s, t, p, e, ...) so that slow drift hits all of them alike. The figure is ns
 * per call of the tiny function; the hook pair alone is the variant's median minus the plain median.
 *
 * "quick" is the init-style calibration of the shadow pair: best of 5 runs of 5000 calls, shadow minus
 * plain. The test reports how far it lands from the long medians.
 */
#include <pspkernel.h>
#include <string.h>
#include "profcal.h"

C4Res g_c4;
static const char *const g_hname[H_COUNT] = { "plain", "empty hooks", "shadow stack", "timestamp hooks",
                                               "per-thread stacks" };

#define CALLS 100000u
#define REPS  31

static uint32_t run(int v, uint32_t calls)
{
	uint32_t t0 = now_us(), x = 0;
	switch (v) {
	case H_PLAIN:  x = hk_tiny_loop_p(calls); break;
	case H_EMPTY:  x = hk_tiny_loop_e(calls); break;
	case H_SHADOW: x = hk_tiny_loop_s(calls); break;
	case H_TIMED:  x = hk_tiny_loop_t(calls); break;
	case H_MULTI:  x = hk_tiny_loop_m(calls); break;
	}
	uint32_t t = now_us() - t0;
	g_sink += x;
	return t;
}

static uint32_t best5(int v, uint32_t calls)
{
	uint32_t best = 0xFFFFFFFFu;
	for (int r = 0; r < 5; r++) {
		uint32_t t = run(v, calls);
		if (t < best) best = t;
	}
	return best;
}

void c4_run(void)
{
	static float ns[H_COUNT][REPS];
	g_c4.calls = CALLS;
	g_shadow.depth = 0;
	g_shadow.overflows = 0;
	/* variant m: the main thread is slot 0; an empty slot 1 makes the lookup do the one compare it does
	 * with a worker registered */
	uint32_t nslots = g_trk_nslots;
	if (g_trk_nslots < 2) g_trk_nslots = 2;
	for (int r = 0; r < REPS; r++) {
		progress("C4: hooks, repeat %d of %d...", r + 1, REPS);
		for (int v = 0; v < H_COUNT; v++) {
			/* the timestamp hooks are ~100x slower: a tenth of the calls keeps the run short */
			uint32_t calls = v == H_TIMED ? CALLS / 10 : CALLS;
			ns[v][r] = (float)((double)run(v, calls) * 1000.0 / calls);
		}
	}
	for (int v = 0; v < H_COUNT; v++) stats_f(ns[v], REPS, &g_c4.ns_per_call[v]);
	for (int v = 0; v < H_COUNT; v++) {
		g_c4.pair_ns[v] = g_c4.ns_per_call[v].p50 - g_c4.ns_per_call[H_PLAIN].p50;
		g_c4.pair_cycles[v] = g_c4.pair_ns[v] * g_c4.mhz / 1000.0;
	}
	uint32_t qs = best5(H_SHADOW, 5000), qp = best5(H_PLAIN, 5000);
	g_c4.quick_pair_ns = ((double)qs - (double)qp) * 1000.0 / 5000.0;
	g_c4.quick_err_pct = g_c4.pair_ns[H_SHADOW] > 0
	                     ? (g_c4.quick_pair_ns - g_c4.pair_ns[H_SHADOW]) / g_c4.pair_ns[H_SHADOW] * 100.0 : 0;
	g_trk_nslots = nslots;
	g_c4.overflows = g_shadow.overflows + g_trk_slot[0].sh.overflows;
	g_c4.max_depth_seen = g_shadow.depth + g_trk_slot[0].sh.depth;   /* must be back at 0 */
	g_c4.have = 1;

	log_printf("--- C4 -finstrument-functions hooks (measured %.1f MHz; %u calls x %d repeats, timestamp hooks %u "
	           "calls) ---\n", g_c4.mhz, (unsigned)CALLS, REPS, (unsigned)(CALLS / 10));
	log_printf("C4 columns: ns per call of the tiny function min p50 p90 p99 max, hook pair = p50 - plain p50 "
	           "(ns, cycles)\n");
	for (int v = 0; v < H_COUNT; v++) {
		const Stats *s = &g_c4.ns_per_call[v];
		log_printf("C4 %-16s ns %.1f %.1f %.1f %.1f %.1f pair %.1f ns %.1f cyc\n", g_hname[v], s->min, s->p50,
		           s->p90, s->p99, s->max, g_c4.pair_ns[v], g_c4.pair_cycles[v]);
	}
	log_printf("C4 shadow quick calibration %.1f ns per pair (%+.1f%% vs the long median); shadow depth after the "
	           "run %u (must be 0), overflows %u\n", g_c4.quick_pair_ns, g_c4.quick_err_pct,
	           (unsigned)g_c4.max_depth_seen, (unsigned)g_c4.overflows);
}
