/*
 * c3_comp.c - C3: does subtracting the calibrated zone cost give back the true times?
 *
 * A call tree with known work runs with zones on and with zones off (a runtime switch in the zone
 * macros, the same code both ways):
 *   root { 8 x L1 (about 1 us of spin), 4 x L10 (10 us), 1 x L100 (100 us), M { 50 x T (empty) } }
 * Truth: each leaf kind timed alone with zones off (200 calls), the whole tree with zones off.
 * Recorded: every zone's begin/end timestamps (1 us resolution; means over 300 trees are finer).
 * Compensation, as the host tools will do it:
 *   c_inner = mean recorded duration of an empty zone T (the part of a zone's own cost that falls
 *             between its two timestamps);
 *   c_zone  = full cost of one zone, from the init-style quick calibration (best of 5 x 200);
 *   compensated(Z) = raw(Z) - c_inner - descendants(Z) x c_zone.
 * The A/B part compares the tree's time with zones on and off against the predicted overhead
 * (zones per tree x c_zone).
 */
#include <pspkernel.h>
#include <string.h>
#include "profcal.h"

C3Res g_c3;
const char *const g_c3_name[C3_NZ] = { "root", "L1", "L10", "L100", "M (50 empty)", "T (empty)" };
static const uint32_t g_desc[C3_NZ] = { 64, 0, 0, 0, 50, 0 };   /* zones below each kind */

#define TREES 300
#define RING  32768u
typedef struct { uint32_t t0, t1; uint16_t id; uint16_t depth; } Ev;
static Ev g_ev[RING];
static struct { uint32_t t0[16]; uint16_t id[16]; uint32_t depth, n; int on; } zs;

static inline __attribute__((always_inline)) void zb(uint16_t id)
{
	if (!zs.on) return;
	uint32_t d = zs.depth++;
	zs.t0[d & 15] = sceKernelGetSystemTimeLow();
	zs.id[d & 15] = id;
}

static inline __attribute__((always_inline)) void ze(void)
{
	if (!zs.on) return;
	uint32_t t = sceKernelGetSystemTimeLow();
	uint32_t d = --zs.depth & 15;
	Ev *e = &g_ev[zs.n++ & (RING - 1)];
	e->t0 = zs.t0[d];
	e->t1 = t;
	e->id = zs.id[d];
	e->depth = (uint16_t)d;
}

#define W1   300u      /* cycles: about 1 us */
#define W10  3300u
#define W100 33000u

static void __attribute__((noinline)) leaf(uint16_t id, uint32_t cycles) { zb(id); spin_cycles(cycles); ze(); }

static void __attribute__((noinline)) tree(void)
{
	zb(C3_ROOT);
	for (int i = 0; i < 8; i++) leaf(C3_L1, W1);
	for (int i = 0; i < 4; i++) leaf(C3_L10, W10);
	leaf(C3_L100, W100);
	zb(C3_M);
	for (int i = 0; i < 50; i++) { zb(C3_T); __asm__ volatile(""); ze(); }
	ze();
	ze();
}

static double time_leaf(uint32_t cycles)
{
	double best = 1e30;
	for (int r = 0; r < 5; r++) {
		uint32_t t0 = now_us();
		for (int i = 0; i < 200; i++) leaf(C3_T, cycles);
		double t = (double)(now_us() - t0) / 200.0;
		if (t < best) best = t;
	}
	return best;
}

static double time_trees(int n)
{
	uint32_t t0 = now_us();
	for (int i = 0; i < n; i++) tree();
	return (double)(now_us() - t0) / n;
}

void c3_run(void)
{
	double mhz = g_c3.mhz;
	memset(&g_c3, 0, sizeof g_c3);
	g_c3.mhz = mhz;
	progress("C3: truth with zones off...");
	zs.on = 0;
	g_c3.truth[C3_L1] = time_leaf(W1);
	g_c3.truth[C3_L10] = time_leaf(W10);
	g_c3.truth[C3_L100] = time_leaf(W100);
	{
		uint32_t t0 = now_us();
		for (int i = 0; i < 200; i++) { for (int k = 0; k < 50; k++) __asm__ volatile(""); }
		g_c3.truth[C3_M] = (double)(now_us() - t0) / 200.0;
	}
	g_c3.truth[C3_T] = 0;
	double off[3];
	for (int k = 0; k < 3; k++) off[k] = time_trees(100);
	double a = off[0], b = off[1], c = off[2];
	g_c3.tree_off_us = a > b ? (b > c ? b : (a > c ? c : a)) : (a > c ? a : (b > c ? c : b));
	g_c3.truth[C3_ROOT] = g_c3.tree_off_us;

	progress("C3: quick calibration and zones on...");
	zs.on = 1;
	/* the init-style quick calibration of a full zone (as C2) */
	uint32_t qz = 0xFFFFFFFFu, qe = 0xFFFFFFFFu;
	for (int r = 0; r < 5; r++) {
		uint32_t t0 = now_us();
		for (int i = 0; i < 200; i++) { zb(C3_T); __asm__ volatile(""); ze(); }
		uint32_t t = now_us() - t0;
		if (t < qz) qz = t;
		zs.on = 0;
		t0 = now_us();
		for (int i = 0; i < 200; i++) { zb(C3_T); __asm__ volatile(""); ze(); }
		t = now_us() - t0;
		if (t < qe) qe = t;
		zs.on = 1;
	}
	g_c3.c_zone_us = ((double)qz - (double)qe) / 200.0;

	zs.n = 0;
	zs.depth = 0;
	uint32_t t0 = now_us();
	for (int i = 0; i < TREES; i++) tree();
	g_c3.tree_on_us = (double)(now_us() - t0) / TREES;
	zs.on = 0;

	double sum[C3_NZ] = { 0 };
	uint32_t cnt[C3_NZ] = { 0 };
	uint32_t n = zs.n < RING ? zs.n : RING;
	for (uint32_t i = 0; i < n; i++) {
		const Ev *e = &g_ev[i];
		if (e->id < C3_NZ) { sum[e->id] += (double)(e->t1 - e->t0); cnt[e->id]++; }
	}
	g_c3.events = n;
	g_c3.c_inner_us = cnt[C3_T] ? sum[C3_T] / cnt[C3_T] : 0;
	for (int z = 0; z < C3_NZ; z++) {
		g_c3.raw[z] = cnt[z] ? sum[z] / cnt[z] : 0;
		g_c3.comp[z] = g_c3.raw[z] - g_c3.c_inner_us - g_desc[z] * g_c3.c_zone_us;
		double t = g_c3.truth[z];
		g_c3.raw_err_pct[z] = t > 0 ? (g_c3.raw[z] - t) / t * 100.0 : 0;
		g_c3.comp_err_pct[z] = t > 0 ? (g_c3.comp[z] - t) / t * 100.0 : 0;
	}
	g_c3.ab_actual_us = g_c3.tree_on_us - g_c3.tree_off_us;
	g_c3.ab_predicted_us = 65 * g_c3.c_zone_us;   /* 65 zones per tree */
	g_c3.have = 1;

	log_printf("--- C3 compensation (measured %.1f MHz; %d trees, %u events) ---\n", g_c3.mhz, TREES,
	           (unsigned)g_c3.events);
	log_printf("C3 calibration: c_zone %.3f us (quick, full zone), c_inner %.3f us (mean recorded empty zone)\n",
	           g_c3.c_zone_us, g_c3.c_inner_us);
	log_printf("C3 columns: zone, descendants, truth us, raw mean us (err %%), compensated us (err %%)\n");
	for (int z = 0; z < C3_NZ; z++)
		log_printf("C3 %-13s desc %2u truth %8.2f raw %8.2f (%+7.1f%%) comp %8.2f (%+7.1f%%)\n", g_c3_name[z],
		           (unsigned)g_desc[z], g_c3.truth[z], g_c3.raw[z], g_c3.raw_err_pct[z], g_c3.comp[z],
		           g_c3.comp_err_pct[z]);
	log_printf("C3 A/B: tree %.2f us with zones, %.2f us without: overhead %.2f us, predicted 65 x c_zone = %.2f us "
	           "(%+.1f%%)\n", g_c3.tree_on_us, g_c3.tree_off_us, g_c3.ab_actual_us, g_c3.ab_predicted_us,
	           g_c3.ab_actual_us > 0 ? (g_c3.ab_predicted_us - g_c3.ab_actual_us) / g_c3.ab_actual_us * 100.0 : 0);
}
