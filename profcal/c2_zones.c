/*
 * c2_zones.c - C2: what one profiler zone costs.
 *
 * Each variant runs REPS repeats of a loop of N zones; every repeat is timed from outside, and the
 * same loop without zones (Z_EMPTY_LOOP) is subtracted. The figure is ns per zone; median and p99
 * are over the repeats. The cold-cache variant pairs every repeat with a repeat of the flushes alone
 * and subtracts pair by pair.
 *
 * The "quick" column is what a profiler would measure at init in about a millisecond: best of 5 runs
 * of 200 zones, minus best of 5 runs of the empty loop. The test reports how far it lands from the
 * long median.
 *
 * The minimal zone is what a v2 C zone would do: begin stores a timestamp and an id on a small
 * stack; end takes a second timestamp and writes one record into a ring (12 bytes as today's WPRF,
 * or 8 bytes packed: 24-bit start relative to a frame base, 20-bit duration, 12-bit id, 4-bit depth).
 */
#include <pspkernel.h>
#include <string.h>
#include "profcal.h"

C2Res g_c2;
const char *const g_zone_name[Z_COUNT] = {
	"empty loop (ref)", "2 timer reads", "zone, 12 B record", "zone, 8 B record", "4 nested, per zone",
	"cold D-cache", "sprof Scope", "sprof Scope + capture",
};

/* c2_sprof.cpp */
int sp_init(const char *dir);
uint32_t sp_rep(uint32_t zones, int capture);
void sp_shutdown(void);

#define N    2000
#define REPS 101
#define NCOLD 200

typedef struct { uint32_t t0, t1; uint16_t id; uint8_t depth, kind; } Ev12;
typedef struct { uint32_t w0, w1; } Ev8;
#define RING 65536u     /* events, power of two */

static Ev12 g_ev12[RING];
static Ev8 g_ev8[RING];
static struct { uint32_t t0[16]; uint16_t id[16]; uint32_t depth, n, base; } zs;

static inline __attribute__((always_inline)) void zbegin(uint16_t id)
{
	uint32_t d = zs.depth++;
	zs.t0[d & 15] = sceKernelGetSystemTimeLow();
	zs.id[d & 15] = id;
}

static inline __attribute__((always_inline)) void zend12(void)
{
	uint32_t t = sceKernelGetSystemTimeLow();
	uint32_t d = --zs.depth & 15;
	Ev12 *e = &g_ev12[zs.n++ & (RING - 1)];
	e->t0 = zs.t0[d];
	e->t1 = t;
	e->id = zs.id[d];
	e->depth = (uint8_t)d;
	e->kind = 0;
}

static inline __attribute__((always_inline)) void zend8(void)
{
	uint32_t t = sceKernelGetSystemTimeLow();
	uint32_t d = --zs.depth & 15;
	uint32_t t0 = zs.t0[d];
	Ev8 *e = &g_ev8[zs.n++ & (RING - 1)];
	e->w0 = ((t0 - zs.base) & 0xFFFFFFu) | (d << 24);
	e->w1 = ((t - t0) & 0xFFFFFu) | ((uint32_t)zs.id[d] << 20);
}

static uint32_t __attribute__((noinline)) loop_variant(int v, uint32_t n)
{
	uint32_t acc = 0;
	uint32_t t0 = now_us();
	switch (v) {
	case Z_EMPTY_LOOP:
		for (uint32_t i = 0; i < n; i++) __asm__ volatile("");
		break;
	case Z_TIMER_PAIR:
		for (uint32_t i = 0; i < n; i++) { acc += sceKernelGetSystemTimeLow(); acc ^= sceKernelGetSystemTimeLow(); }
		break;
	case Z_MIN12:
		for (uint32_t i = 0; i < n; i++) { zbegin(1); __asm__ volatile(""); zend12(); }
		break;
	case Z_MIN8:
		for (uint32_t i = 0; i < n; i++) { zbegin(1); __asm__ volatile(""); zend8(); }
		break;
	case Z_NEST4:
		for (uint32_t i = 0; i < n / 4; i++) {
			zbegin(1); zbegin(2); zbegin(3); zbegin(4);
			__asm__ volatile("");
			zend12(); zend12(); zend12(); zend12();
		}
		break;
	}
	g_sink += acc;
	return now_us() - t0;
}

/* NCOLD flushes, with or without a zone after each; returns the time */
static uint32_t __attribute__((noinline)) loop_cold(int with_zone)
{
	uint32_t t0 = now_us();
	for (uint32_t i = 0; i < NCOLD; i++) {
		sceKernelDcacheWritebackInvalidateAll();
		if (with_zone) { zbegin(1); __asm__ volatile(""); zend12(); }
	}
	return now_us() - t0;
}

static void finish(int v, const float *ns, double quick)
{
	ZoneRes *z = &g_c2.z[v];
	float tmp[REPS];
	memcpy(tmp, ns, sizeof tmp);
	stats_f(tmp, REPS, &z->ns);
	z->cycles_p50 = z->ns.p50 * g_c2.mhz / 1000.0;
	z->quick_ns = quick;
	z->quick_err_pct = z->ns.p50 > 0 ? (quick - z->ns.p50) / z->ns.p50 * 100.0 : 0;
	z->have = 1;
}

static uint32_t best_of5(int v, uint32_t n)
{
	uint32_t best = 0xFFFFFFFFu;
	for (int r = 0; r < 5; r++) {
		uint32_t t = loop_variant(v, n);
		if (t < best) best = t;
	}
	return best;
}

void c2_run(void)
{
	float ns[REPS];
	uint32_t empty[REPS];
	g_c2.zones_per_rep = N;
	g_c2.reps = REPS;
	zs.base = now_us();

	progress("C2: empty loop...");
	for (int r = 0; r < REPS; r++) empty[r] = loop_variant(Z_EMPTY_LOOP, N);
	Stats es;
	uint32_t etmp[REPS];
	memcpy(etmp, empty, sizeof etmp);
	stats_u32(etmp, REPS, &es);
	for (int r = 0; r < REPS; r++) ns[r] = (float)(empty[r] * 1000.0 / N);
	finish(Z_EMPTY_LOOP, ns, best_of5(Z_EMPTY_LOOP, 200) * 1000.0 / 200);
	uint32_t empty_q = best_of5(Z_EMPTY_LOOP, 200);

	for (int v = Z_TIMER_PAIR; v <= Z_NEST4; v++) {
		progress("C2: %s...", g_zone_name[v]);
		for (int r = 0; r < REPS; r++) {
			uint32_t t = loop_variant(v, N);
			ns[r] = (float)(((double)t - es.p50) * 1000.0 / N);
		}
		double quick = ((double)best_of5(v, 200) - empty_q) * 1000.0 / 200;
		finish(v, ns, quick);
	}

	progress("C2: cold D-cache...");
	for (int r = 0; r < REPS; r++) {
		uint32_t a = loop_cold(0), b = loop_cold(1);
		ns[r] = (float)(((double)b - (double)a) * 1000.0 / NCOLD);
	}
	finish(Z_COLD, ns, 0);

	progress("C2: sprof Scope...");
	if (sp_init(g_dir) == 0) {
		for (int cap = 0; cap < 2; cap++) {
			uint32_t qbest = 0xFFFFFFFFu;
			for (int r = 0; r < 5; r++) { uint32_t t = sp_rep(200, cap); if (t < qbest) qbest = t; }
			for (int r = 0; r < REPS; r++) {
				uint32_t t = sp_rep(1000, cap);
				ns[r] = (float)(((double)t - es.p50 / 2.0) * 1000.0 / 1000);
			}
			finish(cap ? Z_SPROF_CAP : Z_SPROF_OFF, ns, ((double)qbest - empty_q) * 1000.0 / 200);
		}
		sp_shutdown();
	}

	log_printf("--- C2 zone cost (measured %.1f MHz; %u zones x %u repeats; empty loop subtracted) ---\n",
	           g_c2.mhz, (unsigned)N, (unsigned)REPS);
	log_printf("C2 columns: ns per zone min p50 p90 p99 max mean, cycles at p50, quick init calibration ns, quick vs "
	           "p50 %%\n");
	for (int v = 0; v < Z_COUNT; v++) {
		const ZoneRes *z = &g_c2.z[v];
		if (!z->have) { log_printf("C2 %-22s not run\n", g_zone_name[v]); continue; }
		if (v == Z_COLD)
			log_printf("C2 %-22s ns %.1f %.1f %.1f %.1f %.1f %.1f cyc %.0f quick -\n", g_zone_name[v], z->ns.min,
			           z->ns.p50, z->ns.p90, z->ns.p99, z->ns.max, z->ns.mean, z->cycles_p50);
		else
			log_printf("C2 %-22s ns %.1f %.1f %.1f %.1f %.1f %.1f cyc %.0f quick %.1f (%+.1f%%)\n", g_zone_name[v],
			           z->ns.min, z->ns.p50, z->ns.p90, z->ns.p99, z->ns.max, z->ns.mean, z->cycles_p50,
			           z->quick_ns, z->quick_err_pct);
	}
	log_printf("C2 notes: cold = %u x sceKernelDcacheWritebackInvalidateAll each followed by one zone, minus the "
	           "flushes alone (paired repeats); sprof rows: 1000 Scopes per frame, frame open, empty loop "
	           "subtracted\n", (unsigned)NCOLD);
	g_c2.have = 1;
}
