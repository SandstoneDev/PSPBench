/*
 * c5_sampler.c - C5: a shadow-stack sampler driven by a VTimer, against known truth.
 *
 * Part 1, four rates (VTimer periods 1999 / 997 / 499 / 251 us).
 *   The mixed workload is hk_round_s(): fA (4 units + fA_inner 1 unit), fB (3), fC (0.5 + four 16 KB
 *   memsets: libc, charged to fC), fD (0.5); one unit is about 100 us. The truth is each function timed
 *   on its own (hk_measure_truth_s). The handler copies the depth, the wait flag and the top 4 entries
 *   of the shadow stack into a ring slot, and how late it ran. Three series:
 *     fixed  - a fixed period, as build 1 (which showed fD +2.1 points at 997 us: aliasing?)
 *     jitter - each period drawn uniformly from 0.75..1.25 x the period (xorshift32 in the handler)
 *     reg    - fixed period, a register-only workload (spin_cycles, no memory): the cost of a sample
 *              without any cache refill afterwards
 *   The sampler's cost = (workload time with the sampler on - off) / samples.
 *   One more run at 997 us times the handler body itself with two sceKernelGetSystemTimeLow reads.
 *
 * Part 2 (build 2), 1 kHz jittered, two threads and blocking waits. Build 1 found that
 *   sceKernelGetThreadId() fails in the handler, so the running thread now comes from wait markers
 *   (track.c). A worker (priority 0x18, above main's 0x20) spins about 3 ms in its instrumented
 *   hk_worker_busy_m, then sleeps 7 ms inside trk_wait_begin/end. The main thread runs
 *   hk_round_wait_m(2000): the round, then a 2 ms wait inside the markers. The handler reads the tracked
 *   current thread and the top of that thread's own shadow stack. Truth: the worker times its busy part,
 *   main times its waits, the idle thread's clocks come from sceKernelReferSystemStatus.
 *   C7 rides along: sceKernelReferThreadRunStatus run clocks of both threads over the same window, the
 *   thread switch count, and the cost of both status calls. Hold L at launch to skip part 2.
 */
#include <pspkernel.h>
#include <string.h>
#include "profcal.h"

C5Res g_c5;
const char *const g_fn_name[C5_NFUNC] = { "fA (self)", "fA_inner", "fB", "fC (+memset)", "fD", "fWait" };

enum { MODE_S = 0, MODE_BODY, MODE_TRK };

#define SLOT_WORDS 8
#define RING_SLOTS 32768u
static uint32_t g_ring[RING_SLOTS * SLOT_WORDS];
static volatile uint32_t g_ring_n, g_ring_drops;
static volatile uint32_t g_period, g_jitter, g_rng = 0x9E3779B9u;
static volatile int g_mode;
static volatile uint32_t g_body_us, g_body_n;

static inline uint32_t next_period(void)
{
	uint32_t p = g_period;
	if (!g_jitter) return p;
	uint32_t x = g_rng;
	x ^= x << 13; x ^= x >> 17; x ^= x << 5;
	g_rng = x;
	return p - p / 4 + x % (p / 2 + 1);
}

/* interrupt context: no instrumentation in this file, no libc, nothing that can block */
static SceUInt vt_handler(SceUID uid, SceKernelSysClock *sched, SceKernelSysClock *cur, void *common)
{
	(void)uid; (void)common;
	uint32_t tb = g_mode == MODE_BODY ? sceKernelGetSystemTimeLow() : 0;
	uint32_t i = g_ring_n;
	if (i < RING_SLOTS) {
		uint32_t *s = &g_ring[i * SLOT_WORDS];
		const Shadow *sh;
		if (g_mode == MODE_TRK) {
			uint32_t c = g_trk_cur;
			sh = c < TRK_SLOTS ? &g_trk_slot[c].sh : 0;
			s[0] = c | (c < TRK_SLOTS ? g_trk_slot[c].wait << 8 : 0) | (g_trk_slot[0].wait << 9);
		} else {
			sh = &g_shadow;
			s[0] = g_shadow.depth | (g_shadow.wait << 16);
		}
		s[1] = 0;
		s[2] = 0;
		s[3] = cur->low - sched->low;
		uint32_t d = sh ? sh->depth : 0;
		uint32_t n = d < SHADOW_MAX ? d : SHADOW_MAX;
		for (uint32_t k = 0; k < 4; k++) s[4 + k] = k < n ? sh->fn[n - 1 - k] : 0;
		g_ring_n = i + 1;
	} else {
		g_ring_drops++;
	}
	if (g_mode == MODE_BODY) { g_body_us += sceKernelGetSystemTimeLow() - tb; g_body_n++; }
	return next_period();
}

static SceUID sampler_start(uint32_t period, int jitter, int mode)
{
	g_ring_n = 0;
	g_ring_drops = 0;
	g_period = period;
	g_jitter = jitter;
	g_mode = mode;
	g_body_us = g_body_n = 0;
	SceUID vt = sceKernelCreateVTimer("profcal_sampler", NULL);
	if (vt < 0) return vt;
	SceKernelSysClock first = { period, 0 };
	int rc = sceKernelSetVTimerHandler(vt, &first, vt_handler, NULL);
	if (rc >= 0) rc = sceKernelStartVTimer(vt);
	if (rc < 0) { sceKernelDeleteVTimer(vt); return rc; }
	return vt;
}

static void sampler_stop(SceUID vt)
{
	if (vt < 0) return;
	sceKernelStopVTimer(vt);
	sceKernelCancelVTimerHandler(vt);
	sceKernelDeleteVTimer(vt);
}

static int fn_id(void *const *table, uint32_t addr)
{
	for (int f = 0; f < C5_NFUNC; f++)
		if ((uint32_t)table[f] == addr) return f;
	return -1;
}

#define REG_ROUND_CYCLES 400000u   /* about 1.2 ms, like a mixed round */

static double rounds_time_us(int workload, uint32_t rounds)
{
	uint32_t t0 = now_us();
	for (uint32_t r = 0; r < rounds; r++) {
		if (workload == C5W_MIX) hk_round_s();
		else spin_cycles(REG_ROUND_CYCLES);
	}
	return (double)(now_us() - t0);
}

static double med3(double a, double b, double c)
{
	return a > b ? (b > c ? b : (a > c ? c : a)) : (a > c ? a : (b > c ? c : b));
}

/* ------------------------------------------------------------------ part 1 */
#define ROUNDS_ON  2000u
#define ROUNDS_OFF 200u
static const uint32_t g_periods[4] = { 1999, 997, 499, 251 };
static uint32_t g_late[RING_SLOTS];

static void rate_run(C5Rate *r, uint32_t period, int jitter, int workload, const double self_us[],
                     const double incl_us[])
{
	memset(r, 0, sizeof *r);
	r->period_us = period;
	r->jitter = jitter;
	r->workload = workload;
	double round_us = 0;
	for (int f = F_A; f <= F_D; f++) if (f != F_AINNER) round_us += incl_us[f];
	for (int f = 0; f < C5_NFUNC; f++) {
		r->truth_self[f] = round_us > 0 ? self_us[f] / round_us : 0;
		r->truth_incl[f] = round_us > 0 ? incl_us[f] / round_us : 0;
	}
	double off_med = med3(rounds_time_us(workload, ROUNDS_OFF), rounds_time_us(workload, ROUNDS_OFF),
	                      rounds_time_us(workload, ROUNDS_OFF)) / ROUNDS_OFF;

	SceUID vt = sampler_start(period, jitter, MODE_S);
	if (vt < 0) { log_printf("C5 period %u: VTimer start failed 0x%08X\n", (unsigned)period, (unsigned)vt); return; }
	double on = rounds_time_us(workload, ROUNDS_ON);
	sampler_stop(vt);

	uint32_t n = g_ring_n;
	r->samples = n;
	r->ring_drops = g_ring_drops;
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t *s = &g_ring[i * SLOT_WORDS];
		g_late[i] = s[3];
		int top = fn_id(hk_fn_addr_s, s[4]);
		if (top >= 0) { r->self[top]++; r->samples_main_work++; }
		uint32_t seen = 0;
		for (int k = 0; k < 4; k++) {
			int f = fn_id(hk_fn_addr_s, s[4 + k]);
			if (f >= 0 && !(seen & (1u << f))) { r->incl[f]++; seen |= 1u << f; }
		}
	}
	Stats ls;
	stats_u32(g_late, n, &ls);
	r->late_p50 = (uint32_t)ls.p50;
	r->late_p99 = (uint32_t)ls.p99;
	r->late_max = (uint32_t)ls.max;
	r->work_off_us = off_med * ROUNDS_ON;
	r->work_on_us = on;
	r->cost_us_per_sample = n ? (on - r->work_off_us) / n : 0;
	r->cpu_pct = on > 0 ? n * r->cost_us_per_sample / on * 100.0 : 0;
	if (workload == C5W_MIX && n)
		for (int f = F_A; f <= F_D; f++) {
			double e = 100.0 * r->self[f] / n - 100.0 * r->truth_self[f];
			if (e < 0) e = -e;
			if (e > r->max_err_pts) r->max_err_pts = e;
		}
	r->have = 1;
}

static void log_rate(const char *series, const C5Rate *r)
{
	log_printf("C5 %s %4u us: samples %u drops %u, other %u; late us p50 %u p99 %u max %u; work off %.0f on %.0f us "
	           "-> %.2f us per sample, %.2f%% CPU", series, (unsigned)r->period_us, (unsigned)r->samples,
	           (unsigned)r->ring_drops, (unsigned)(r->samples - r->samples_main_work), (unsigned)r->late_p50,
	           (unsigned)r->late_p99, (unsigned)r->late_max, r->work_off_us, r->work_on_us, r->cost_us_per_sample,
	           r->cpu_pct);
	if (r->workload != C5W_MIX) { log_printf("\n"); return; }
	log_printf("; worst share error %.2f points\n", r->max_err_pts);
	for (int f = F_A; f <= F_D; f++)
		log_printf("C5 %s %4u %-13s self %5u = %5.2f%% (truth %5.2f%%)  incl %5u = %5.2f%% (truth %5.2f%%)\n", series,
		           (unsigned)r->period_us, g_fn_name[f], (unsigned)r->self[f],
		           r->samples ? 100.0 * r->self[f] / r->samples : 0, 100.0 * r->truth_self[f], (unsigned)r->incl[f],
		           r->samples ? 100.0 * r->incl[f] / r->samples : 0, 100.0 * r->truth_incl[f]);
}

/* ------------------------------------------------------------------ part 2 */
static volatile int g_worker_stop;
static volatile uint32_t g_worker_busy_us;
static volatile SceUID g_worker_thid;

static int worker(SceSize args, void *argp)
{
	(void)args; (void)argp;
	trk_register(1);
	trk_wait_end(1);                       /* it runs now: it preempted the main thread */
	while (!g_worker_stop) {
		uint32_t t0 = now_us();
		hk_worker_busy_m(999000);          /* about 3 ms at 333 MHz */
		g_worker_busy_us += now_us() - t0;
		trk_wait_begin(1);
		sceKernelDelayThread(7000);
		trk_wait_end(1);
	}
	trk_wait_begin(1);                     /* leaving: the preempted thread runs again */
	return 0;
}

static uint64_t idle_clocks(uint32_t *switches)
{
	SceKernelSystemStatus st;
	memset(&st, 0, sizeof st);
	st.size = sizeof st;
	if (sceKernelReferSystemStatus(&st) < 0) return 0;
	if (switches) *switches = st.threadSwitchCount;
	return ((uint64_t)st.idleClocks.hi << 32) | st.idleClocks.low;
}

static int run_status(SceUID th, SceKernelThreadRunStatus *rs)
{
	memset(rs, 0, sizeof *rs);
	rs->size = sizeof *rs;
	return sceKernelReferThreadRunStatus(th, rs);
}

static uint64_t clk64(const SceKernelSysClock *c) { return ((uint64_t)c->hi << 32) | c->low; }

static void threads_run(C5Threads *t)
{
	memset(t, 0, sizeof *t);
	SceUID main_th = sceKernelGetThreadId();

	/* C7: cost of the status calls, 1000 each */
	SceKernelThreadRunStatus rs;
	uint32_t t0 = now_us();
	for (int i = 0; i < 1000; i++) run_status(main_th, &rs);
	t->cost_runstatus_us = (double)(now_us() - t0) / 1000.0;
	t0 = now_us();
	for (int i = 0; i < 1000; i++) idle_clocks(NULL);
	t->cost_sysstatus_us = (double)(now_us() - t0) / 1000.0;

	trk_reset();
	g_trk_cur = 0;                         /* the main thread (slot 0) is running */
	g_worker_stop = 0;
	g_worker_busy_us = 0;
	SceUID th = sceKernelCreateThread("profcal_worker", worker, 0x18, 0x2000, PSP_THREAD_ATTR_USER, NULL);
	if (th < 0) { log_printf("C5 part 2: worker thread create failed 0x%08X\n", (unsigned)th); return; }
	g_worker_thid = th;
	sceKernelStartThread(th, 0, NULL);
	sceKernelDelayThread(20000);           /* let the worker register and settle */

	SceKernelThreadRunStatus m0, m1, w0, w1;
	uint32_t sw0 = 0, sw1 = 0;
	uint32_t wait0 = hk_wait_us_m, busy0 = g_worker_busy_us;
	run_status(main_th, &m0);
	run_status(th, &w0);
	uint64_t idle0 = idle_clocks(&sw0);
	SceUID vt = sampler_start(997, 1, MODE_TRK);
	if (vt < 0) {
		log_printf("C5 part 2: VTimer start failed 0x%08X\n", (unsigned)vt);
		g_worker_stop = 1;
		sceKernelWaitThreadEnd(th, NULL);
		sceKernelDeleteThread(th);
		return;
	}
	uint32_t s0 = now_us(), rounds = 0;
	while (now_us() - s0 < 6000000u) { hk_round_wait_m(2000); rounds++; }
	uint32_t wall = now_us() - s0;
	sampler_stop(vt);
	uint64_t idle1 = idle_clocks(&sw1);
	run_status(main_th, &m1);
	run_status(th, &w1);
	uint32_t busy1 = g_worker_busy_us, wait1 = hk_wait_us_m;
	g_worker_stop = 1;
	sceKernelWaitThreadEnd(th, NULL);
	sceKernelDeleteThread(th);

	t->rounds = rounds;
	t->wall_us = wall;
	t->truth_worker_us = busy1 - busy0;
	t->truth_wait_us = wait1 - wait0;
	t->idle_us = (double)(idle1 - idle0);
	t->truth_main_us = t->wall_us - t->truth_worker_us - t->idle_us;
	t->run_main_us = (double)(clk64(&m1.runClocks) - clk64(&m0.runClocks));
	t->run_worker_us = (double)(clk64(&w1.runClocks) - clk64(&w0.runClocks));
	t->main_preempt_thread = m1.threadPreemptCount - m0.threadPreemptCount;
	t->main_preempt_intr = m1.intrPreemptCount - m0.intrPreemptCount;
	t->worker_releases = w1.releaseCount - w0.releaseCount;
	t->switches = sw1 - sw0;
	t->stack_errors = g_trk_stack_errors;

	uint32_t n = g_ring_n;
	t->samples = n;
	uint32_t busy_addr = (uint32_t)hk_worker_busy_addr_m();
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t *s = &g_ring[i * SLOT_WORDS];
		uint32_t cur = s[0] & 0xFF;
		if (cur == 0) t->cur_main++;
		else if (cur == 1) t->cur_worker++;
		else if (cur == TRK_NONE) t->cur_none++;
		else t->cur_bad++;
		if ((s[0] >> 8) & 1) t->cur_waiting++;
		if ((s[0] >> 9) & 1) t->main_wait_flag++;
		int top = fn_id(hk_fn_addr_m, s[4]);
		if (cur == 0 && top >= 0 && top != F_WAIT) t->main_top_work++;
		if (cur == 1 && s[4] == busy_addr) t->worker_top_busy++;
	}
	t->have = 1;
}

void c5_run(int skip_threads)
{
	double self_us[C5_NFUNC], incl_us[C5_NFUNC];
	progress("C5: truth (each function timed alone)...");
	hk_measure_truth_s(self_us, incl_us);
	log_printf("--- C5 shadow-stack sampler (measured %.1f MHz) ---\n", g_c5.mhz);
	log_printf("C5 truth us per call: fA %.1f (self %.1f) fA_inner %.1f fB %.1f fC %.1f fD %.1f\n", incl_us[F_A],
	           self_us[F_A], incl_us[F_AINNER], incl_us[F_B], incl_us[F_C], incl_us[F_D]);
	for (int k = 0; k < 4; k++) {
		progress("C5: fixed period %u us (%d of 12)...", (unsigned)g_periods[k], k + 1);
		rate_run(&g_c5.fixed[k], g_periods[k], 0, C5W_MIX, self_us, incl_us);
		if (g_c5.fixed[k].have) log_rate("fixed ", &g_c5.fixed[k]);
		progress("C5: jittered period %u us (%d of 12)...", (unsigned)g_periods[k], k + 5);
		rate_run(&g_c5.jit[k], g_periods[k], 1, C5W_MIX, self_us, incl_us);
		if (g_c5.jit[k].have) log_rate("jitter", &g_c5.jit[k]);
		progress("C5: register-only workload %u us (%d of 12)...", (unsigned)g_periods[k], k + 9);
		rate_run(&g_c5.reg[k], g_periods[k], 0, C5W_REG, self_us, incl_us);
		if (g_c5.reg[k].have) log_rate("reg   ", &g_c5.reg[k]);
	}

	progress("C5: handler body time at 997 us...");
	SceUID vt = sampler_start(997, 0, MODE_BODY);
	if (vt >= 0) {
		rounds_time_us(C5W_MIX, 1000);
		sampler_stop(vt);
		g_c5.body_samples = g_body_n;
		g_c5.body_us = g_body_n ? (double)g_body_us / g_body_n : 0;
		log_printf("C5 handler body (the interval includes one timer read): %.2f us mean over %u calls\n", g_c5.body_us,
		           (unsigned)g_c5.body_samples);
	}

	if (skip_threads) {
		log_printf("C5 part 2 SKIPPED (L held at launch)\n");
	} else {
		progress("C5: two threads + wait markers, 6 s...");
		threads_run(&g_c5.th);
		const C5Threads *t = &g_c5.th;
		if (t->have) {
			double w = t->wall_us, n = t->samples ? t->samples : 1;
			log_printf("C5 part 2: %u rounds in %.0f us; samples %u; tracked current: main %u worker %u none %u bad %u; "
			           "current marked waiting %u; stack errors %u\n", (unsigned)t->rounds, w, (unsigned)t->samples,
			           (unsigned)t->cur_main, (unsigned)t->cur_worker, (unsigned)t->cur_none, (unsigned)t->cur_bad,
			           (unsigned)t->cur_waiting, (unsigned)t->stack_errors);
			log_printf("C5 part 2 shares, samples vs truth: worker %.2f%% vs %.2f%%; main %.2f%% vs %.2f%%; none %.2f%% "
			           "vs idle %.2f%%; main in wait %.2f%% vs %.2f%%\n", 100.0 * t->cur_worker / n,
			           100.0 * t->truth_worker_us / w, 100.0 * t->cur_main / n, 100.0 * t->truth_main_us / w,
			           100.0 * t->cur_none / n, 100.0 * t->idle_us / w, 100.0 * t->main_wait_flag / n,
			           100.0 * t->truth_wait_us / w);
			log_printf("C5 part 2 tops: main samples with a workload function on top %u of %u; worker samples in "
			           "hk_worker_busy %u of %u\n", (unsigned)t->main_top_work, (unsigned)t->cur_main,
			           (unsigned)t->worker_top_busy, (unsigned)t->cur_worker);
			log_printf("C7 run clocks over the window: main %.0f us (%.2f%%; truth ~%.2f%%), worker %.0f us (%.2f%%; "
			           "truth %.2f%%); main preempted by threads %u, by interrupts %u; worker releases %u; thread "
			           "switches %u\n", t->run_main_us, 100.0 * t->run_main_us / w, 100.0 * t->truth_main_us / w,
			           t->run_worker_us, 100.0 * t->run_worker_us / w, 100.0 * t->truth_worker_us / w,
			           (unsigned)t->main_preempt_thread, (unsigned)t->main_preempt_intr,
			           (unsigned)t->worker_releases, (unsigned)t->switches);
			log_printf("C7 cost per call: sceKernelReferThreadRunStatus %.2f us, sceKernelReferSystemStatus %.2f us\n",
			           t->cost_runstatus_us, t->cost_sysstatus_us);
		}
	}
	g_c5.have = 1;
}
