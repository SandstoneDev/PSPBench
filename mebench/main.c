/*
 * MEBENCH - Media Engine benchmark, phase 1 + phase 2 (build 12; docs: README.md, results: RESULTS.md).
 *
 * Only numbers from a real PSP count. PPSSPP does not emulate the Media Engine: there this
 * program runs the main-CPU rows only and says so.
 *
 * One clock per launch, chosen by a button HELD while the program starts:
 *   nothing   333/333/166 (scePowerSetClockFrequency, before the ME is touched)
 *   SQUARE    222/222/111
 *   TRIANGLE  333/166/166 (PLL 333, main CPU 166: does the ME follow the PLL or the CPU clock?)
 *   R         do not touch the clocks (CFW overclock runs, e.g. ARK "443")
 * The clock is never changed after the ME has been taken over (the OS ME driver's power-event
 * handler waits for the OS ME program without a timeout - uofw me_wrapper.c sysevent 0x1000002).
 *
 * The ME part runs only when the file me_on.txt is next to the EBOOT (recovery from any freeze:
 * delete it in a card reader). Without it, or in an emulator: main-CPU rows only.
 * The T9 eDRAM tests run only when t9_on.txt is next to the EBOOT as well (phase-2 writes E1/G2/G3).
 *
 * Run order:
 *   S   main CPU: dependent-chain timing (its clock), cache-op costs           - before any ME work
 *   R   clock registers, read-only, from kernel mode
 *   T0  ME start / park / kernel-call cost (20 cycles)
 *   T1  ME clock: the same dependent chains on the ME, timed by the main CPU; ME CP0 Count rate
 *   T2  main CPU <-> ME round trips (spin, back-off, delay-thread waits, 4 KB publish)
 *   T3  ME memory: pointer chase, sequential read / write / copy
 *   T4  ME cache-op costs; coherency probes (stale read, lost update)
 *   T2e how the main CPU should wait for the ME: 5 wait methods x ME jobs of 0 / 50 / 500 us
 *   T9  (t9_on.txt only) eDRAM sizes: T9b GE registers + getters (read only), T9a ME eDRAM aliasing from
 *       the ME, T9c (not on a PSP-1000) GE 4 MB switch + VRAM markers + T9a again in GE 4 MB mode
 *   T9d (always) memory: model, free memory at start; RAM-size bits in the R row
 * Results on screen and appended line by line to mebench_log.txt next to the EBOOT.
 * X (or HOME) after the run: the ME is parked (held in reset), then the program exits.
 *
 * Writes: see me_boot.c (W1-W10, W4' in build 10, G2) and me_work.c (E1). This file writes its own
 * heap/static memory, the log, and in T9c (G3) two VRAM words at 0x44000000 / 0x44200000 that it
 * restores right after.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <kubridge.h>
#include <pspge.h>
#include <pspsysmem.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include "mebench.h"
#include "me_boot.h"
#include "ui.h"

#ifndef BUILD_NUM
#define BUILD_NUM 0
#endif

PSP_MODULE_INFO("MEBENCH", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(16384);

const uint32_t chain_ops[CH_COUNT] = { 64, 128, 32, 64, 32, 64, 16, 32 };
static const char *const chain_name[CH_COUNT / 2] = { "addu", "add.s", "mul.s", "mult+mflo" };

#define REPS_PER_CHUNK 512u
#define CHASE_MAX      (4u * 1024u * 1024u)
#define BUF_BYTES      (1024u * 1024u)

static MeCtl g_ctl_mem __attribute__((aligned(64)));
static volatile MeCtl *C;                    /* uncached view */
static uint32_t g_seq;
static int g_me_ok;                          /* ME started and answering */
static double g_count_mhz;                   /* ME CP0 Count rate (T1) */
static double g_sc_mhz;                      /* main CPU clock by the addu chain (S) */
static volatile int g_exit;
char g_dir[256];
static char g_logpath[300];
static uint8_t *g_chase, *g_a, *g_b;

/* ------------------------------------------------------------------ output: screen ring + log file */
#define SCR_LINES 33
#define SCR_COLS  68
static char scr[SCR_LINES][SCR_COLS + 1];
static int scr_n;

static void screen_add(const char *s)
{
	while (*s) {
		const char *nl = strchr(s, '\n');
		int len = nl ? (int)(nl - s) : (int)strlen(s);
		do {
			int take = len > SCR_COLS ? SCR_COLS : len;
			if (scr_n == SCR_LINES) { memmove(scr[0], scr[1], sizeof scr[0] * (SCR_LINES - 1)); scr_n--; }
			memcpy(scr[scr_n], s, take);
			scr[scr_n][take] = 0;
			scr_n++;
			s += take;
			len -= take;
		} while (len > 0);
		if (nl) s++;
	}
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	for (int i = 0; i < scr_n; i++) pspDebugScreenPrintf("%s\n", scr[i]);
}

static void say(const char *fmt, ...)
{
	char b[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	screen_add(b);
	SceUID fd = sceIoOpen(g_logpath, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);   /* F1 */
	if (fd >= 0) {
		sceIoWrite(fd, b, strlen(b));
		sceIoClose(fd);
	}
}

/* say() that also keeps the line for results page 6 (T9 / T2e) */
static void say6(const char *fmt, ...)
{
	char b[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	say("%s", b);
	if (g_res.p6_n < P6_LINES) {
		char *nl = strchr(b, '\n');
		if (nl) *nl = 0;
		snprintf(g_res.p6[g_res.p6_n++], sizeof g_res.p6[0], "%s", b);
	}
}

static inline uint32_t now(void) { return sceKernelGetSystemTimeLow(); }
static inline void sc_sync(void) { __asm__ volatile("sync" ::: "memory"); }

/* build 14, R1 + R2: a snapshot of the 17 sysreg words (reads only, k_regs) with the time since the program
   started. The full line goes to the log; a results-page line only when a word differs from the first snapshot. */
static const uint8_t g_r1off[R1_N] = R1_OFFSETS;
static uint64_t g_t0_us;
static MeRegs g_r1base;
static int g_r1have, g_t10_on;
static void snap(const char *label)
{
	MeRegs r;
	me_boot_read_regs(&r);
	unsigned ms = (unsigned)((sceKernelGetSystemTimeWide() - g_t0_us) / 1000u);
	char line[400];
	int n = snprintf(line, sizeof line, "  [R1 %s, t+%u ms, kcall %d]", label, ms, r.kcall_rc);
	for (int i = 0; i < R1_N && n < (int)sizeof line - 16; i++)
		n += snprintf(line + n, sizeof line - n, " %02x:%08x", (unsigned)g_r1off[i], (unsigned)r.sys[i]);
	say("%s\n", line);
	if (!g_r1have) { g_r1base = r; g_r1have = 1; return; }
	char d[200];
	int m = 0, nd = 0;
	for (int i = 0; i < R1_N; i++)
		if (r.sys[i] != g_r1base.sys[i]) {
			nd++;
			if (m < (int)sizeof d - 24)
				m += snprintf(d + m, sizeof d - m, " %02x:%08x>%08x", (unsigned)g_r1off[i], (unsigned)g_r1base.sys[i],
				              (unsigned)r.sys[i]);
		}
	if (nd) say6("  R1 %s (t+%u ms): %d changed:%s\n", label, ms, nd, d);
}

static int file_exists(const char *name)
{
	char p[300];
	snprintf(p, sizeof p, "%s%s", g_dir, name);
	SceUID fd = sceIoOpen(p, PSP_O_RDONLY, 0);
	if (fd < 0) return 0;
	sceIoClose(fd);
	return 1;
}

static void sort_u32(uint32_t *a, int n)
{
	for (int i = 1; i < n; i++) {
		uint32_t v = a[i];
		int j = i - 1;
		while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; j--; }
		a[j + 1] = v;
	}
}

static void sort_d(double *a, int n)
{
	for (int i = 1; i < n; i++) {
		double v = a[i];
		int j = i - 1;
		while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; j--; }
		a[j + 1] = v;
	}
}

/* ------------------------------------------------------------------ exit */
static void leave(void)
{
	if (me_boot_running()) {
		uint32_t ack = 0;
		int a = me_boot_stop(100, &ack);
		say("exit: ME stop %s (%u us), held in reset\n", a ? "acknowledged" : "NOT acknowledged", ack);
	}
	sceKernelExitGame();
}

static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	if (me_boot_running()) me_boot_stop(100, 0);   /* W10 */
	sceKernelExitGame();
	return 0;
}

static int exit_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cb = sceKernelCreateCallback("mebench_exit", exit_cb, NULL);
	sceKernelRegisterExitCallback(cb);
	sceKernelSleepThreadCB();
	return 0;
}

/* ------------------------------------------------------------------ ME commands */
static void me_issue(uint32_t cmd, uint32_t flags, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	C->cmd = cmd;
	C->flags = flags;
	C->stop = 0;
	C->a0 = a0; C->a1 = a1; C->a2 = a2; C->a3 = a3; C->a4 = a4;
	sc_sync();
	C->seq = ++g_seq;
	sc_sync();
}

static void me_dead(const char *what)
{
	uint32_t cause, epc, bad;
	int exc = me_boot_exception(&cause, &epc, &bad);
	say("ME TIMEOUT %s: ack %u seq %u state %u heartbeat %u%s\n", what, (unsigned)C->ack, (unsigned)g_seq,
	    (unsigned)C->state, (unsigned)C->heartbeat, exc ? "" : " (no exception recorded)");
	if (exc) say("  ME EXCEPTION: Cause %08x EPC %08x BadVAddr %08x\n", (unsigned)cause, (unsigned)epc, (unsigned)bad);
	me_boot_park();
	g_me_ok = 0;
	say("  ME held in reset; the remaining ME rows are skipped\n");
}

/* wait for the ack of the last command. spin = 1: poll the uncached word; 0: sleep 50 us between polls
   (the main CPU stays off the bus). Returns the wall time issue -> seen, or 0xFFFFFFFF on timeout. */
static uint32_t me_wait(uint32_t t_issue, uint32_t timeout_us, int spin, const char *what)
{
	for (;;) {
		if (C->ack == g_seq) return now() - t_issue;
		if (now() - t_issue > timeout_us) {
			C->stop = 1;
			sc_sync();
			uint32_t t = now();
			while (now() - t < 100000u) if (C->ack == g_seq) break;
			if (C->ack != g_seq) { me_dead(what); return 0xFFFFFFFFu; }
			return now() - t_issue;
		}
		if (!spin) sceKernelDelayThread(50);
	}
}

/* run one command, return wall us (0xFFFFFFFF = dead) */
static uint32_t me_run(uint32_t cmd, uint32_t flags, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                       uint32_t timeout_us, int spin, const char *what)
{
	if (!g_me_ok) return 0xFFFFFFFFu;
	uint32_t t = now();
	me_issue(cmd, flags, a0, a1, a2, a3, a4);
	return me_wait(t, timeout_us, spin, what);
}

static double ticks_us(uint32_t ticks) { return g_count_mhz > 1.0 ? ticks / g_count_mhz : 0.0; }

/* ------------------------------------------------------------------ S: main CPU */
static double sc_us_per_rep(uint32_t v)
{
	const uint32_t reps = 100000u;
	uint32_t best = 0xFFFFFFFFu;
	for (int k = 0; k < 3; k++) {
		uint32_t t0 = now();
		chain_run(v, reps);
		uint32_t t = now() - t0;
		if (t < best) best = t;
	}
	return (double)best / reps;
}

static void test_sc_chains(double *sc_us)
{
	say("-- S1 main CPU dependent chains (best of 3, 100000 reps)\n");
	for (uint32_t v = 0; v < CH_COUNT; v++) sc_us[v] = sc_us_per_rep(v);
	double op_addu = (sc_us[1] - sc_us[0]) / (chain_ops[1] - chain_ops[0]);
	g_sc_mhz = op_addu > 0 ? 1.0 / op_addu : 0;
	memcpy(g_res.sc_us, sc_us, sizeof g_res.sc_us);
	g_res.sc_mhz = g_sc_mhz;
	for (uint32_t k = 0; k < CH_COUNT / 2; k++) {
		double op = (sc_us[2 * k + 1] - sc_us[2 * k]) / (chain_ops[2 * k + 1] - chain_ops[2 * k]);
		say("  SC %-9s %.4f/%.4f us per rep -> %.3f ns per op = %.2f cycles\n", chain_name[k], sc_us[2 * k],
		    sc_us[2 * k + 1], op * 1000.0, op * g_sc_mhz);
	}
	say("  SC clock by addu: %.2f MHz (getters: cpu %d bus %d)\n", g_sc_mhz, scePowerGetCpuClockFrequencyInt(),
	    scePowerGetBusClockFrequencyInt());
}

static void test_sc_cacheops(void)
{
	say("-- S2 main CPU cache-op cost per call (us, 200 calls; clean / dirty lines)\n");
	static const uint32_t sizes[3] = { 64, 1024, 16384 };
	uint8_t *buf = g_b;
	uint32_t o0 = now(), ovh = 0;
	for (int i = 0; i < 200; i++) { uint32_t t = now(); ovh += now() - t; }
	(void)o0;
	for (int s = 0; s < 3; s++) {
		uint32_t n = sizes[s];
		double res[3][2];
		for (int op = 0; op < 3; op++) {
			for (int dirty = 0; dirty < 2; dirty++) {
				uint32_t acc = 0;
				for (int i = 0; i < 200; i++) {
					sceKernelDcacheWritebackInvalidateRange(buf, n);
					for (uint32_t a = 0; a < n; a += 64) {
						if (dirty) ((volatile uint32_t *)buf)[a / 4] = i;
						else (void)((volatile uint32_t *)buf)[a / 4];
					}
					uint32_t t = now();
					if (op == 0) sceKernelDcacheWritebackRange(buf, n);
					else if (op == 1) sceKernelDcacheInvalidateRange(buf, n);
					else sceKernelDcacheWritebackInvalidateRange(buf, n);
					acc += now() - t;
				}
				res[op][dirty] = acc > ovh ? (double)(acc - ovh) / 200.0 : 0.0;
				g_res.scop[s][op][dirty] = res[op][dirty];
			}
		}
		say("  %5u B: WB %.2f/%.2f  INV %.2f/%.2f  WBINV %.2f/%.2f\n", n, res[0][0], res[0][1], res[1][0],
		    res[1][1], res[2][0], res[2][1]);
	}
	uint32_t acc[2] = { 0, 0 };
	for (int dirty = 0; dirty < 2; dirty++)
		for (int i = 0; i < 200; i++) {
			for (uint32_t a = 0; a < 16384; a += 64) {
				if (dirty) ((volatile uint32_t *)buf)[a / 4] = i;
				else (void)((volatile uint32_t *)buf)[a / 4];
			}
			uint32_t t = now();
			sceKernelDcacheWritebackInvalidateAll();
			acc[dirty] += now() - t;
		}
	g_res.sc_all[0] = (acc[0] > ovh ? acc[0] - ovh : 0) / 200.0;
	g_res.sc_all[1] = (acc[1] > ovh ? acc[1] - ovh : 0) / 200.0;
	say("  WritebackInvalidateAll: %.2f / %.2f us (16 KB clean / dirty)\n", (acc[0] > ovh ? acc[0] - ovh : 0) / 200.0,
	    (acc[1] > ovh ? acc[1] - ovh : 0) / 200.0);
}

/* ------------------------------------------------------------------ T1: ME clock */
static int wait_edge(uint32_t *p, uint32_t *cnt, uint32_t *t, uint32_t deadline_us)
{
	uint32_t p0 = C->progress, t0 = now();
	for (uint32_t k = 0;; k++) {
		uint32_t p1 = C->progress;
		if (p1 != p0) {
			*t = now();
			*p = p1;
			*cnt = C->pcount;
			return 1;
		}
		if ((k & 63u) == 0 && now() - t0 > deadline_us) return 0;
	}
}

/* ME time per rep (us) of chain v, by sampling its progress counter over `window_us`; count_mhz out */
static int me_us_per_rep(uint32_t v, uint32_t window_us, double *us_rep, double *count_mhz)
{
	if (!g_me_ok) return 0;
	uint32_t t_issue = now();
	me_issue(CMD_SPIN, 0, v, REPS_PER_CHUNK, 0, 0, 0);
	sceKernelDelayThread(20000);                 /* warm-up: caches, first chunks */
	uint32_t pa, ca, ta, pb, cb, tb;
	int ok = wait_edge(&pa, &ca, &ta, 100000u);
	if (ok) {
		sceKernelDelayThread(window_us);
		ok = wait_edge(&pb, &cb, &tb, 100000u);
	}
	C->stop = 1;
	sc_sync();
	if (me_wait(t_issue, window_us + 400000u, 1, "T1 spin") == 0xFFFFFFFFu) return 0;
	if (!ok || pb == pa || tb == ta) { say("  T1 v%u: progress did not move\n", v); return 0; }
	*us_rep = (double)(tb - ta) / ((double)(pb - pa) * REPS_PER_CHUNK);
	*count_mhz = (double)(uint32_t)(cb - ca) / (double)(tb - ta);
	return 1;
}

static void test_me_clock(const double *sc_us)
{
	say("-- T1 ME clock: same chains as S1, timed by the main CPU (median of 3 x 200 ms)\n");
	double me_us[CH_COUNT], cnt_all[CH_COUNT * 3];
	int nc = 0;
	for (uint32_t v = 0; v < CH_COUNT; v++) {
		double r[3];
		int n = 0;
		for (int k = 0; k < 3; k++) {
			double u, c;
			if (me_us_per_rep(v, 200000u, &u, &c)) { r[n++] = u; cnt_all[nc++] = c; }
			if (!g_me_ok) return;
		}
		if (n == 0) return;
		sort_d(r, n);
		me_us[v] = r[n / 2];
	}
	sort_d(cnt_all, nc);
	g_count_mhz = cnt_all[nc / 2];
	double op_addu = (me_us[1] - me_us[0]) / (chain_ops[1] - chain_ops[0]);
	double me_mhz = op_addu > 0 ? 1.0 / op_addu : 0;
	memcpy(g_res.me_us, me_us, sizeof g_res.me_us);
	g_res.me_mhz = me_mhz;
	g_res.count_mhz = g_count_mhz;
	g_res.count_min = cnt_all[0];
	g_res.count_max = cnt_all[nc - 1];
	g_res.t1_ok = 1;
	for (uint32_t k = 0; k < CH_COUNT / 2; k++) {
		double op = (me_us[2 * k + 1] - me_us[2 * k]) / (chain_ops[2 * k + 1] - chain_ops[2 * k]);
		double sop = (sc_us[2 * k + 1] - sc_us[2 * k]) / (chain_ops[2 * k + 1] - chain_ops[2 * k]);
		say("  ME %-9s %.4f/%.4f us per rep -> %.3f ns per op = %.2f ME cycles (SC %.3f ns)\n", chain_name[k],
		    me_us[2 * k], me_us[2 * k + 1], op * 1000.0, op * me_mhz, sop * 1000.0);
	}
	say("  ME CORE CLOCK (addu, differential): %.2f MHz; main CPU %.2f MHz; ME/SC %.4f\n", me_mhz, g_sc_mhz,
	    g_sc_mhz > 0 ? me_mhz / g_sc_mhz : 0.0);
	say("  addu64 loop: %.2f ME cycles per rep (64 ops + loop); SC %.2f\n", me_us[0] * me_mhz, sc_us[0] * g_sc_mhz);
	say("  ME CP0 Count: %.2f MHz (min %.2f max %.2f over %d windows); Count / core %.4f\n", g_count_mhz, cnt_all[0],
	    cnt_all[nc - 1], nc, me_mhz > 0 ? g_count_mhz / me_mhz : 0.0);
}

/* ------------------------------------------------------------------ T0: start / park / kernel call */
static void t0_trace(const char *s) { say("    [T0 trace] %s\n", s); }

static int test_me_start_cycles(void)
{
	say("-- T0 ME start / park, 20 cycles (us)\n");
	uint32_t kc[20], al[20], pk[20];
	int n = 0;
	char why[160];
	for (int i = 0; i < 20; i++) {
		uint32_t a, b, c;
		me_boot_set_trace(i < 2 ? t0_trace : NULL);              /* build 12 breadcrumbs: the first two starts */
		if (i < 2) say("  T0 cycle %d: start\n", i);
		int ok = me_boot_start(&g_ctl_mem, why, sizeof why, &a, &b);
		me_boot_set_trace(NULL);
		if (!ok) {
			say("  start %d FAILED: %s\n", i, why);
			return 0;
		}
		if (!me_boot_stop(100, &c)) {
			say("  park %d NOT acknowledged within 100 ms (ME held in reset anyway)\n", i);
			return 0;
		}
		/* cycles 0-1 include log writes in the alive time: kept out of the statistics */
		say("  T0 cycle %2d: kernel call %u us, alive %u us, parked %u us%s\n", i, (unsigned)a, (unsigned)b, (unsigned)c,
		    i < 2 ? " (traced, not in the stats)" : "");
		if (i >= 2) { kc[n] = a; al[n] = b; pk[n] = c; n++; }
	}
	sort_u32(kc, n); sort_u32(al, n); sort_u32(pk, n);
	g_res.t0_kc[0] = kc[0]; g_res.t0_kc[1] = kc[n / 2]; g_res.t0_kc[2] = kc[n - 1];
	g_res.t0_al[0] = al[0]; g_res.t0_al[1] = al[n / 2]; g_res.t0_al[2] = al[n - 1];
	g_res.t0_pk[0] = pk[0]; g_res.t0_pk[1] = pk[n / 2]; g_res.t0_pk[2] = pk[n - 1];
	say("  T0a kernel call (stub copy + caches + release): best %u median %u max %u\n", kc[0], kc[n / 2], kc[n - 1]);
	say("  T0a release -> first heartbeat: best %u median %u max %u\n", al[0], al[n / 2], al[n - 1]);
	say("  T0c exit request -> parked (state 2): best %u median %u max %u\n", pk[0], pk[n / 2], pk[n - 1]);
	uint32_t t0 = now();
	int rc = 0;
	for (int i = 0; i < 1000; i++) rc |= me_boot_kcall_nop();
	g_res.t0_kcall_us = (now() - t0) / 1000.0;
	g_res.t0_ok = 1;
	say("  T0d kuKernelCall(empty): %.2f us per call (rc %d)\n", g_res.t0_kcall_us, rc);
	return 1;
}

/* ------------------------------------------------------------------ T2: round trips */
static void test_roundtrips(void)
{
	say("-- T2 main CPU <-> ME round trips\n");
	/* command round trip: issue -> ack, the ME skips its cache flush (KEEP) */
	{
		const int N = 10000;
		uint32_t t0 = now();
		for (int i = 0; i < N; i++) {
			me_issue(CMD_NOP, CF_KEEP_CACHE, 0, 0, 0, 0, 0);
			uint32_t t = now();
			while (C->ack != g_seq) if (now() - t > 100000u) { me_dead("T2 nop"); return; }
		}
		g_res.t2_nop_us = (now() - t0) / (double)N;
		say("  command (NOP) issue -> ack: %.3f us mean over %d\n", g_res.t2_nop_us, N);
	}
	/* T2a/b: ping/pong on two uncached lines, ME back-off between polls */
	static const uint32_t backoff[4] = { 0, 64, 1024, 8192 };
	for (int b = 0; b < 4; b++) {
		const int batch = 100, nb = backoff[b] >= 1024 ? 20 : 200;
		const uint32_t total = (uint32_t)(batch * nb);
		C->ping = 0;
		C->pong = 0;
		sc_sync();
		uint32_t t_issue = now();
		me_issue(CMD_ECHO, CF_KEEP_CACHE, total, backoff[b], 0, 0, 0);
		sceKernelDelayThread(2000);
		double means[200];
		uint32_t v = 0;
		int ok = 1;
		for (int k = 0; k < nb && ok; k++) {
			uint32_t t0 = now();
			for (int i = 0; i < batch; i++) {
				C->ping = ++v;
				uint32_t s = 0;
				while (C->pong != v) if ((++s & 1023u) == 0 && now() - t0 > 200000u) { ok = 0; break; }
				if (!ok) break;
			}
			means[k] = (now() - t0) / (double)batch;
		}
		if (me_wait(t_issue, 2000000u, 1, "T2 echo") == 0xFFFFFFFFu) return;
		if (!ok) { say("  echo back-off %u: TIMEOUT (ME answered %u)\n", backoff[b], (unsigned)C->r0); continue; }
		sort_d(means, nb);
		g_res.t2_echo[b][0] = means[nb / 2];
		g_res.t2_echo[b][1] = means[(nb * 99) / 100];
		g_res.t2_echo[b][2] = means[nb - 1];
		say("  T2%c echo, ME back-off %5u loops: round trip median %.3f us, p99 %.3f, max %.3f (batch means)\n",
		    b == 0 ? 'a' : 'b', backoff[b], means[nb / 2], means[(nb * 99) / 100], means[nb - 1]);
	}
	/* T2c: the main CPU sleeps between polls, as a game thread would */
	static const int delays[3] = { 0, 1, 100 };
	for (int d = 0; d < 3; d++) {
		const int N = 200;
		uint32_t rt[200];
		C->ping = 0;
		C->pong = 0;
		sc_sync();
		uint32_t t_issue = now();
		me_issue(CMD_ECHO, CF_KEEP_CACHE, N, 0, 0, 0, 0);
		sceKernelDelayThread(2000);
		int ok = 1;
		for (int i = 0; i < N && ok; i++) {
			uint32_t t0 = now();
			C->ping = (uint32_t)i + 1;
			while (C->pong != (uint32_t)i + 1) {
				sceKernelDelayThread(delays[d]);
				if (now() - t0 > 200000u) { ok = 0; break; }
			}
			rt[i] = now() - t0;
		}
		if (me_wait(t_issue, 2000000u, 1, "T2c echo") == 0xFFFFFFFFu) return;
		if (!ok) { say("  T2c delay %d: TIMEOUT\n", delays[d]); continue; }
		sort_u32(rt, N);
		g_res.t2_delay[d][0] = rt[N / 2];
		g_res.t2_delay[d][1] = rt[(N * 99) / 100];
		g_res.t2_delay[d][2] = rt[N - 1];
		say("  T2c main CPU sceKernelDelayThread(%3d) between polls: round trip median %u us, p99 %u, max %u\n",
		    delays[d], rt[N / 2], rt[(N * 99) / 100], rt[N - 1]);
	}
	/* T2d: one-way publish of 4 KB, ME cached + writeback vs uncached stores; main CPU invalidates + verifies */
	for (int mode = 1; mode >= 0; mode--) {
		const int N = 200;
		uint32_t t[200];
		int bad = 0;
		uint8_t *buf = g_b;
		uint32_t addr = mode ? (uint32_t)(uintptr_t)buf : (uint32_t)(uintptr_t)UNCACHED(buf);
		sceKernelDcacheWritebackInvalidateAll();
		for (int i = 0; i < N; i++) {
			uint32_t seed = 0x1000u + (uint32_t)i;
			uint32_t t0 = now();
			me_issue(CMD_PUBLISH, CF_KEEP_CACHE, addr, 4096, seed, (uint32_t)mode, 0);
			while (C->ack != g_seq) if (now() - t0 > 100000u) { me_dead("T2d"); return; }
			sceKernelDcacheInvalidateRange(buf, 4096);
			const volatile uint32_t *p = (const volatile uint32_t *)buf;
			for (uint32_t w = 0; w < 1024; w++) bad += p[w] != (seed ^ (w * 0x9E3779B1u));
			t[i] = now() - t0;
		}
		sort_u32(t, N);
		g_res.t2_pub[mode][0] = t[N / 2];
		g_res.t2_pub[mode][1] = t[N - 1];
		g_res.t2_pub_bad[mode] = bad;
		if (mode == 0) g_res.t2_ok = 1;
		say("  T2d publish 4 KB, ME %s: issue -> verified median %u us, max %u; %s (%d bad words)\n",
		    mode ? "cached + hit-writeback" : "uncached stores", t[N / 2], t[N - 1], bad ? "BAD" : "OK", bad);
	}
}

/* ------------------------------------------------------------------ T3: ME memory */
static uint32_t build_chase(uint8_t *base, uint32_t bytes, int uncached)
{
	uint32_t n = bytes / 64u;
	uint32_t *idx = (uint32_t *)malloc(n * sizeof(uint32_t));
	if (!idx) return 0;
	for (uint32_t i = 0; i < n; i++) idx[i] = i;
	uint32_t s = 0x2545F491u;
	for (uint32_t i = n - 1; i > 0; i--) {                       /* Sattolo: one cycle through every node */
		s = s * 1664525u + 1013904223u;
		uint32_t j = s % i;
		uint32_t tmp = idx[i]; idx[i] = idx[j]; idx[j] = tmp;
	}
	uintptr_t off = uncached ? 0x40000000u : 0;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t a = idx[i], b = idx[(i + 1) % n];
		*(uint32_t *)(base + a * 64u) = (uint32_t)(((uintptr_t)(base + b * 64u)) | off);
	}
	uint32_t first = (uint32_t)(((uintptr_t)(base + idx[0] * 64u)) | off);
	free(idx);
	sceKernelDcacheWritebackInvalidateAll();
	return first;
}

/* median + best of 5 runs of one command, in us by the ME Count (wall as fallback) */
static int me_timed5(uint32_t cmd, uint32_t flags, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                     double *best, double *med, const char *what)
{
	double r[5];
	for (int k = 0; k < 5; k++) {
		uint32_t w = me_run(cmd, flags, a0, a1, a2, a3, 0, 3000000u, 0, what);
		if (w == 0xFFFFFFFFu) return 0;
		double c = ticks_us(C->count_end - C->count_start);
		r[k] = c > 0 ? c : (double)w;
	}
	sort_d(r, 5);
	*best = r[0];
	*med = r[2];
	return 1;
}

/* MiB/s (2^20 bytes per second) from mebibytes moved and a time in microseconds (me_timed5 gives us) */
static double mbps(double mb, double us) { return us > 0 ? mb * 1e6 / us : 0.0; }

static void test_memory(void)
{
	say("-- T3 ME memory (main CPU asleep, GE idle; times by the ME Count)\n");
	static const uint32_t sizes[5] = { 4096, 16384, 32768, 262144, CHASE_MAX };
	for (int u = 0; u < 2; u++) {
		for (int s = 0; s < 5; s++) {
			if (u && sizes[s] != 16384) continue;
			uint32_t first = build_chase(g_chase, sizes[s], u);
			if (!first) { say("  chase: out of memory\n"); return; }
			uint32_t steps = sizes[s] <= 32768 ? 1000000u : 200000u;
			if (u) steps = 100000u;
			/* empty the ME cache (the buffer was rebuilt: old lines would hold old pointers), then a warm-up
			   pass and the timed passes, both keeping the cache */
			if (me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "T3 flush") == 0xFFFFFFFFu) return;
			if (me_run(CMD_CHASE, CF_KEEP_CACHE, first, sizes[s] / 64u, 0, 0, 0, 3000000u, 0, "T3 warm") ==
			    0xFFFFFFFFu)
				return;
			double b, m;
			double r[5];
			for (int k = 0; k < 5; k++) {
				if (me_run(CMD_CHASE, CF_KEEP_CACHE, first, steps, 0, 0, 0, 3000000u, 0, "T3 chase") == 0xFFFFFFFFu)
					return;
				r[k] = ticks_us(C->count_end - C->count_start) * 1000.0 / steps;
			}
			sort_d(r, 5);
			b = r[0]; m = r[2];
			g_res.t3_chase[u ? 5 : s][0] = m;
			g_res.t3_chase[u ? 5 : s][1] = b;
			say("  T3 chase %s %7u B: %.1f ns per load (best %.1f)\n", u ? "UNCACHED" : "cached  ", sizes[s], m, b);
		}
	}
	me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "T3 flush");   /* empty the ME cache */
	double b, m;
	const double mb = BUF_BYTES / 1048576.0;
	uintptr_t A = (uintptr_t)g_a, B = (uintptr_t)g_b, AU = (uintptr_t)UNCACHED(g_a);
	memset(g_a, 0x5A, BUF_BYTES);
	sceKernelDcacheWritebackInvalidateAll();
	if (me_timed5(CMD_READ, 0, A, BUF_BYTES, 4, 0, &b, &m, "T3 read"))
		say("  T3 read 1 MB lw cached:   %.1f MiB/s (best %.1f)\n", g_res.t3_rd_c = mbps(4 * mb, m), mbps(4 * mb, b));
	if (me_timed5(CMD_READ, 0, AU, BUF_BYTES, 1, 0, &b, &m, "T3 read unc"))
		say("  T3 read 1 MB lw UNCACHED: %.1f MiB/s (best %.1f)\n", g_res.t3_rd_u = mbps(mb, m), mbps(mb, b));
	if (me_timed5(CMD_WRITE, 0, A, BUF_BYTES, 4, 1, &b, &m, "T3 write"))
		say("  T3 write 1 MB cached + hit-writeback: %.1f MiB/s (best %.1f)\n", g_res.t3_wr_c = mbps(4 * mb, m), mbps(4 * mb, b));
	if (me_timed5(CMD_WRITE, 0, AU, BUF_BYTES, 4, 0, &b, &m, "T3 write unc"))
		say("  T3 write 1 MB UNCACHED sw: %.1f MiB/s (best %.1f)\n", g_res.t3_wr_u = mbps(4 * mb, m), mbps(4 * mb, b));
	memset(g_a, 0x3C, BUF_BYTES);
	sceKernelDcacheWritebackInvalidateAll();
	if (me_timed5(CMD_COPY, 0, B, A, BUF_BYTES, 4, &b, &m, "T3 copy")) {
		sceKernelDcacheInvalidateRange(g_b, BUF_BYTES);
		int ok = memcmp(g_a, g_b, BUF_BYTES) == 0;
		g_res.t3_cp = mbps(4 * mb, m);
		g_res.t3_cp_ok = ok;
		g_res.t3_ok = 1;
		say("  T3 copy 1 MB RAM->RAM (words, unrolled 16): %.1f MiB/s (best %.1f) %s\n", mbps(4 * mb, m), mbps(4 * mb, b),
		    ok ? "OK" : "BAD");
	}
}

/* ------------------------------------------------------------------ T4: coherency */
static void test_coherency(void)
{
	say("-- T4 ME cache-op cost per call (ns, by the ME Count; not-cached / clean / dirty)\n");
	static const uint32_t sizes[3] = { 64, 1024, 16384 };
	static const char *const opn[4] = { "", "hit-WB   ", "hit-INV  ", "hit-WBINV" };
	uintptr_t buf = (uintptr_t)g_b;
	sceKernelDcacheWritebackInvalidateAll();
	for (int op = 1; op <= 3; op++) {
		char line[160];
		int o = snprintf(line, sizeof line, "  %s", opn[op]);
		for (int s = 0; s < 3; s++) {
			double v[3];
			for (int prep = 0; prep < 3; prep++) {
				if (me_run(CMD_CACHEOP, 0, (uint32_t)op, buf, sizes[s], 100, prep, 3000000u, 0, "T4 op") ==
				    0xFFFFFFFFu)
					return;
				v[prep] = ticks_us(C->r0) * 1000.0 / 100.0;
				g_res.t4_op[op - 1][s][prep] = v[prep];
			}
			o += snprintf(line + o, sizeof line - o, " %5uB %.0f/%.0f/%.0f", sizes[s], v[0], v[1], v[2]);
		}
		say("%s\n", line);
	}
	{
		double v[3];
		for (int prep = 0; prep < 3; prep++) {
			if (me_run(CMD_CACHEOP, 0, COP_INDEX_WBINV_ALL, buf, 16384, 100, prep, 3000000u, 0, "T4 all") ==
			    0xFFFFFFFFu)
				return;
			v[prep] = ticks_us(C->r0) * 1000.0 / 100.0;
		}
		memcpy(g_res.t4_all, v, sizeof v);
		g_res.t4_ok = 1;
		say("  index-WBINV all (16 KB filled): %.0f / %.0f / %.0f ns\n", v[0], v[1], v[2]);
	}

	say("-- T4 coherency probes (rule broken -> hazard count; rule followed -> must be 0 = OK)\n");
	/* P1 stale: the ME caches a block, the main CPU rewrites it in RAM, the ME reads again */
	for (int follow = 0; follow < 2; follow++) {
		uint32_t *blk = (uint32_t *)g_b;
		volatile uint32_t *u = (volatile uint32_t *)UNCACHED(blk);
		sceKernelDcacheWritebackInvalidateAll();
		for (int i = 0; i < 1024; i++) u[i] = 0x11111111u;
		me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "P1 flush");
		me_run(CMD_TOUCH, CF_KEEP_CACHE, (uint32_t)(uintptr_t)blk, 4096, 0, 0, 0, 100000u, 1, "P1 touch");
		for (int i = 0; i < 1024; i++) u[i] = 0x22222222u;
		sc_sync();
		int inval = follow;
#ifdef MEBENCH_MUTATE
		inval = 0;
#endif
		if (me_run(CMD_COUNT_NE, CF_KEEP_CACHE, (uint32_t)(uintptr_t)blk, 1024, 0x22222222u, (uint32_t)inval, 0,
		           100000u, 1, "P1 count") == 0xFFFFFFFFu)
			return;
		uint32_t stale = C->r0;
		g_res.t4_p1[follow] = stale;
		if (follow) say("  P1 ME invalidates before reading:  %4u stale of 1024 words -> %s\n", stale, stale ? "BAD" : "OK");
		else say("  P1 ME reads without invalidating:  %4u stale of 1024 words (hazard %s)\n", stale,
		         stale ? "reproduced" : "NOT reproduced");
		me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "P1 flush");
	}
	/* P2 lost update: the ME dirties word 0 of a line (cached), the main CPU stores word 1 of a line
	   (uncached), the ME writes its lines back. Broken: same line. Followed: separate 64-byte lines. */
	for (int follow = 0; follow < 2; follow++) {
		uint32_t *blk = (uint32_t *)g_b;
		volatile uint32_t *u = (volatile uint32_t *)UNCACHED(blk);
		int sep = follow;
#ifdef MEBENCH_MUTATE
		sep = 0;
#endif
		sceKernelDcacheWritebackInvalidateAll();
		for (int i = 0; i < 128 * 16; i++) u[i] = 0;
		me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "P2 flush");
		me_run(CMD_DIRTY, CF_KEEP_CACHE, (uint32_t)(uintptr_t)blk, 64, 0xAAAA5555u, 0, 0, 100000u, 1, "P2 dirty");
		for (int i = 0; i < 64; i++) u[(sep ? 64 + i : i) * 16 + 1] = 0x5C5C0000u | (uint32_t)i;
		sc_sync();
		if (me_run(CMD_WB, CF_KEEP_CACHE, (uint32_t)(uintptr_t)blk, 64 * 64, 0, 0, 0, 100000u, 1, "P2 wb") ==
		    0xFFFFFFFFu)
			return;
		int lost = 0, me_lost = 0;
		for (int i = 0; i < 64; i++) {
			lost += u[(sep ? 64 + i : i) * 16 + 1] != (0x5C5C0000u | (uint32_t)i);
			me_lost += u[i * 16] != 0xAAAA5555u;
		}
		g_res.t4_p2[follow] = (uint32_t)lost;
		g_res.t4_p2_me_lost[follow] = me_lost;
		if (follow) g_res.t4_probe_ok = 1;
		if (follow) say("  P2 shared words in separate lines: %2d of 64 main-CPU words lost -> %s (ME words lost %d)\n",
		                lost, lost ? "BAD" : "OK", me_lost);
		else say("  P2 shared words in ONE line:      %2d of 64 main-CPU words lost (hazard %s; ME words lost %d)\n",
		         lost, lost ? "reproduced" : "NOT reproduced - no write-allocate?", me_lost);
		me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "P2 flush");
	}
}

/* ------------------------------------------------------------------ T2e: how the main CPU waits for the ME */
static void test_wait_methods(void)
{
	say6("-- T2e wait for an ME job of 0/50/500 us: issue->seen minus job, us (median/p99, %% under 50)\n");
	if (g_count_mhz < 1.0) { say6("  skipped: no ME Count rate (T1 did not run)\n"); return; }
	static const uint32_t job_us[3] = { 0, 50, 500 };
	static const char *const mname[5] = { "spin", "spin+Delay(0)", "RotateReadyQueue", "spin100+Delay(1)",
	                                       "vblank-paced" };
	for (int m = 0; m < 5; m++) {
		char line[200];
		int o = snprintf(line, sizeof line, "  %-16s", mname[m]);
		for (int j = 0; j < 3; j++) {
			const int N = m == 4 ? 20 : 100;
			uint32_t d[100];
			int fast = 0;
			uint32_t ticks = (uint32_t)(job_us[j] * g_count_mhz);
			for (int i = 0; i < N; i++) {
				uint32_t t0 = now();
				me_issue(CMD_JOB, CF_KEEP_CACHE, ticks, 0, 0, 0, 0);
				while (C->ack != g_seq) {
					uint32_t t = now() - t0;
					if (t > 200000u) { me_dead("T2e"); return; }
					if (m == 1) sceKernelDelayThread(0);
					else if (m == 2) sceKernelRotateThreadReadyQueue(0);
					else if (m == 3 && t > 100u) sceKernelDelayThread(1);
					else if (m == 4) sceDisplayWaitVblankStart();
				}
				uint32_t t = now() - t0;
				d[i] = t > job_us[j] ? t - job_us[j] : 0;
				fast += d[i] < 50u;
			}
			sort_u32(d, N);
			g_res.t2e[m][j][0] = d[N / 2];
			g_res.t2e[m][j][1] = d[(N * 99) / 100];
			g_res.t2e[m][j][2] = (uint32_t)(fast * 100 / N);
			o += snprintf(line + o, sizeof line - o, " %5u/%5u %3d%%", (unsigned)d[N / 2], (unsigned)d[(N * 99) / 100], fast * 100 / N);
		}
		say6("%s\n", line);
	}
	g_res.t2e_ok = 1;
}

/* ------------------------------------------------------------------ T9: eDRAM sizes */
static uint32_t g_edram_out[64] __attribute__((aligned(64)));
static char g_me_why[160];

/* restart the ME after a fault or for the W5'' start (the approved W1-W10 start); 1 = running */
static int me_restart(const char *what)
{
	uint32_t a, b;
	char lab[96];
	snprintf(lab, sizeof lab, "before the start (%s)", what);
	snap(lab);
	g_me_ok = me_boot_start(&g_ctl_mem, g_me_why, sizeof g_me_why, &a, &b);
	say6("  ME restarted (%s): %s, W5 stored %u\n", what, g_me_ok ? "running" : g_me_why, (unsigned)me_boot_w5_value());
	snprintf(lab, sizeof lab, "after the start (%s)", what);
	snap(lab);
	return g_me_ok;
}

/* T9a: ME eDRAM size by aliasing, run from the ME (build 11: one command, restore inside, nothing past 0x3FFFFC).
   The result buffer is printed even if the ME faults. Returns the verdict (see ui.h). */
static int edram_aliasing(const char *label, int slot)
{
	say6("-- T9a ME eDRAM aliasing (%s; W5 = %u)\n", label, (unsigned)me_boot_w5_value());
	if (!g_me_ok) { say6("  skipped: ME not running\n"); return 0; }
	snap("T9a");
	if (me_run(CMD_EDRAM_PROBE, CF_KEEP_CACHE, 0, 0, 0, 0, 0, 100000u, 1, "T9a probe (ME eDRAM read)") == 0xFFFFFFFFu) {
		say6("  probe: the ME STALLED or FAULTED reading eDRAM offset 0 - parked\n");
		g_res.t9_verdict[slot] = 3;
		return 3;
	}
	say6("  probe: eDRAM offset 0 reads %08x\n", (unsigned)C->r0);
	volatile uint32_t *out = (volatile uint32_t *)UNCACHED(g_edram_out);
	for (int i = 0; i < 64; i++) out[i] = 0xCCCCCCCCu;
	sc_sync();
	uint32_t gap = (uint32_t)(100000.0 * g_count_mhz);                  /* 100 ms between the re-reads */
	int dead = me_run(CMD_EDRAM_TEST, CF_KEEP_CACHE, (uint32_t)(uintptr_t)out, gap, 0, 0, 0, 1000000u, 1,
	                  "T9a test") == 0xFFFFFFFFu;
	/* print what the ME got to write, fault or not (0xCCCCCCCC = never written) */
	say6("  saved  %08x %08x %08x %08x %08x %08x\n", out[0], out[1], out[2], out[3], out[4], out[5]);
	say6("  pass A %08x %08x %08x %08x %08x %08x\n", out[6], out[7], out[8], out[9], out[10], out[11]);
	say6("  pass B %08x %08x %08x %08x %08x %08x\n", out[12], out[13], out[14], out[15], out[16], out[17]);
	say6("  after restore %08x %08x %08x %08x %08x %08x\n", out[36], out[37], out[38], out[39], out[40], out[41]);
	if (dead) {
		say6("  T9a test FAULTED or timed out (see the ME EXCEPTION line); words above as far as written\n");
		g_res.t9_verdict[slot] = 3;
		return 3;
	}
	uint32_t ra[EDRAM_N_MARK], rb[EDRAM_N_MARK];
	int okA = 1, okB = 1, zeros = 0, drift = 0, restored = 0;
	for (int i = 0; i < EDRAM_N_MARK; i++) {
		ra[i] = out[6 + i];
		rb[i] = out[12 + i];
		okA &= ra[i] == (EDRAM_MARK_A | (uint32_t)i);
		okB &= rb[i] == (EDRAM_MARK_B | (uint32_t)i);
		zeros += (ra[i] == 0) + (rb[i] == 0);
		for (int k = 0; k < 3; k++) drift += out[18 + k * 6 + i] != rb[i];
		restored += out[36 + i] == out[i];
	}
	/* 2 MB, decoded mod 2 MB: pass A ascending leaves 0x200000/0x300000/0x3FFFFC on top of 0/0x100000/0x1FFFFC,
	   pass B descending leaves the opposite */
	int two = ra[0] == (EDRAM_MARK_A | 2) && ra[1] == (EDRAM_MARK_A | 3) && ra[4] == (EDRAM_MARK_A | 5) &&
	          rb[2] == (EDRAM_MARK_B | 0) && rb[3] == (EDRAM_MARK_B | 1) && rb[5] == (EDRAM_MARK_B | 4);
	int v;
	const char *txt;
	if (okA && okB) { v = 4; txt = "4 MB (6 distinct markers; 0x400000 is a bus error, b10)"; }
	else if (two) { v = 2; txt = "2 MB (0x200000 aliases 0, 0x300000 aliases 0x100000)"; }
	else if (zeros == 2 * EDRAM_N_MARK) { v = 7; txt = "INACTIVE: reads 0, ignores writes"; }
	else { v = 6; txt = "UNCLEAR (see the raw words)"; }
	g_res.t9_verdict[slot] = v;
	say6("  ME eDRAM: %s; drift %d/18; restored %d/6\n", txt, drift, restored);
	return v;
}

/* T9a with W5 = 6; if it reads only zeros: once more with W5'' = 7 (owner-approved, one start), then back to W5 = 6 */
__attribute__((noinline)) static void edram_with_w5pp(const char *label, int slot)
{
	int v = edram_aliasing(label, slot);
	if (v == 3) { me_restart("after the T9a fault"); return; }
	if (v != 7) return;
	say6("-- W5'': the eDRAM read only zeros with W5 = 6 - one start with 0xBC100050 = 7, T9a only\n");
	if (me_boot_running()) me_boot_stop(100, 0);
	g_me_ok = 0;
	if (!me_boot_arm_w5(W5_T9A)) { say6("  W5'' refused (already used)\n"); me_restart("W5 = 6"); return; }
	if (!me_restart("W5'' = 7")) return;
	int v2 = edram_aliasing("W5'' = 7", 2);
	if (me_boot_running()) me_boot_stop(100, 0);                     /* park after the W5'' T9a */
	g_me_ok = 0;
	say6("  W5'' T9a done (verdict %d); ME parked; back to W5 = 6\n", v2);
	me_restart("back to W5 = 6");
}

static void test_edram(int model)
{
	char why[96];
	say6("-- T9b GE eDRAM (reads): BD400008 %08x  BD400400 %08x  user GetSize %08x\n",
	     (unsigned)g_res.regs0.ge_hw_size, (unsigned)g_res.regs0.ge_en_size, (unsigned)sceGeEdramGetSize());
	int ge = me_boot_ge_init(why, sizeof why);
	if (ge) {
		int hw = me_boot_ge(0, 0), sz = me_boot_ge(1, 0);
		g_res.t9_ge_hw = hw;
		say6("  sceGe_driver: GetHwSize %08x  GetSize %08x (slim firmware hard-codes HwSize 4 MB)\n", (unsigned)hw,
		     (unsigned)sz);
	} else {
		say6("  sceGe_driver getters: %s\n", why);
	}
	edram_with_w5pp("GE 2 MB mode", 0);
}

static int live_point(const char *label, uint32_t seed);

/* T9c (build 13: run LAST, after T10): the GE 4 MB round trip with its VRAM markers, T9a in GE 4 MB mode (W5 = 6) */
static void test_edram_t9c(int model)
{
	char why[96];
	if (model == 0) { say6("-- T9c skipped: PSP-1000 (the firmware refuses a 4 MB GE eDRAM)\n"); return; }
	if (!me_boot_ge_init(why, sizeof why)) { say6("-- T9c skipped: %s\n", why); return; }
	if (me_boot_running()) me_boot_stop(100, 0);                     /* T9c's T9a uses W5 = 6 */
	g_me_ok = 0;
	me_restart("W5 = 6 for T9c");
	/* build 14: liveness right after the restart and again after SetSize(4 MB), so a change can be pinned on the
	   start or on the GE call (E5 4 KB fill + check at offset 0, as P0-P4; only with t10_on.txt) */
	if (g_t10_on && g_me_ok) live_point("T9c-0 after the restart, before SetSize(4 MB)", 0x60606060u);
	int rc = me_boot_ge(2, 0x400000u);                                       /* G2 */
	unsigned gs = sceGeEdramGetSize();
	say6("-- T9c sceGeEdramSetSize(4 MB) rc %08x, GetSize %08x\n", (unsigned)rc, gs);
	if (g_t10_on && g_me_ok) live_point("T9c-1 after SetSize(4 MB), before the VRAM markers", 0x61616161u);
	if (gs == 0x400000u) {
		volatile uint32_t *v0 = (volatile uint32_t *)0x44000000u, *v2 = (volatile uint32_t *)0x44200000u;   /* G3 */
		uint32_t o0 = *v0, o2 = *v2;
		*v0 = 0x6E3A0000u;
		*v2 = 0x6E3B0002u;
		sc_sync();
		uint32_t r0 = *v0, r2 = *v2;
		*v2 = o2;                                                            /* restore, upper first */
		*v0 = o0;
		sc_sync();
		int real = r0 == 0x6E3A0000u && r2 == 0x6E3B0002u;
		g_res.t9_vram4 = real ? 1 : 2;
		say6("  VRAM +0 reads %08x, +2 MB reads %08x: %s; restored %s\n", (unsigned)r0, (unsigned)r2,
		     real ? "4 MB GE eDRAM, upper 2 MB is real memory" : "upper 2 MB ALIASES the lower (not 4 MB)",
		     (*v0 == o0 && *v2 == o2) ? "yes" : "NO");
		int v = edram_aliasing("GE 4 MB mode", 1);                         /* W5 = 6 only */
		if (v == 3) me_restart("after the T9a fault");
	}
	rc = me_boot_ge(2, 0x200000u);                                           /* G2: back to 2 MB */
	say6("  sceGeEdramSetSize(2 MB) rc %08x, GetSize %08x\n", (unsigned)rc, (unsigned)sceGeEdramGetSize());
}

/* ------------------------------------------------------------------ T10 (build 12): the ME's own eDRAM as memory
   Owner-approved writes: W5''' (one ME start with 0xBC100050 = 7 for this block), E5 (the ME writes its own eDRAM,
   whole window: 4 MB on a PSP-2000+, 2 MB on a PSP-1000), G2/G3' (slim only: GE 4 MB mode + four VRAM marker words
   in the upper 2 MB while the ME fills its eDRAM, restored, back to 2 MB). Runs only with t10_on.txt. */
static uint32_t eop(uint32_t op, uint32_t off, uint32_t bytes, uint32_t arg, uint32_t ef, uint32_t cf,
                    uint32_t timeout_us, const char *what)
{
	return me_run(CMD_EDRAM_OPS, cf, op, off, bytes, arg, ef, timeout_us, 1, what);
}

/* median of 5 runs of one eDRAM op, us by the ME Count (0 = the ME died) */
static double eop_us5(uint32_t op, uint32_t off, uint32_t bytes, uint32_t arg, uint32_t ef, const char *what)
{
	double r[5];
	for (int k = 0; k < 5; k++) {
		if (eop(op, off, bytes, arg, ef, 0, 3000000u, what) == 0xFFFFFFFFu) return 0;
		r[k] = ticks_us(C->count_end - C->count_start);
	}
	sort_d(r, 5);
	return r[2];
}

static void t10_trace(const char *s) { say("  [start trace] %s\n", s); }

__attribute__((noinline)) static void test_edram_mem(int model)
{
	const uint32_t W = model == 0 ? 0x200000u : 0x400000u;              /* the window measured in T9 / build 10-11 */
	say6("-- T10 ME eDRAM as memory (window %u KB, model %d): one start with W5''' = 7\n", (unsigned)(W >> 10), model);
	if (me_boot_running()) me_boot_stop(100, 0);
	g_me_ok = 0;
	if (!me_boot_arm_w5(W5_T10)) { say6("  W5''' refused (already used)\n"); return; }   /* W5''' #1 */
	me_boot_set_trace(t10_trace);
	me_restart("W5''' = 7");
	me_boot_set_trace(NULL);
	if (!g_me_ok) return;
	/* live? 4 KB pattern at offset 0, uncached */
	if (eop(EOP_FILL, 0, 4096, 0x11111111u, EF_UNCACHED, 0, 100000u, "T10 live fill") == 0xFFFFFFFFu ||
	    eop(EOP_CHECK, 0, 4096, 0x11111111u, EF_UNCACHED, 0, 100000u, "T10 live check") == 0xFFFFFFFFu)
		return;
	snap("T10 first check");
	/* build 14 (R3): if not live, check again after 100 ms, 1 s and 5 s more - does it come up late? */
	static const uint32_t again_us[3] = { 100000u, 1000000u, 5000000u };
	uint32_t wrong = C->r0;
	for (int k = 0; wrong && k < 3; k++) {
		say6("  eDRAM not live (%u of 1024 words wrong); again after %u ms\n", (unsigned)wrong,
		     (unsigned)(again_us[k] / 1000u));
		sceKernelDelayThread(again_us[k]);
		uint32_t seed = 0x12121212u + 0x01010101u * (uint32_t)k;
		if (eop(EOP_FILL, 0, 4096, seed, EF_UNCACHED, 0, 100000u, "T10 re-check fill") == 0xFFFFFFFFu ||
		    eop(EOP_CHECK, 0, 4096, seed, EF_UNCACHED, 0, 100000u, "T10 re-check check") == 0xFFFFFFFFu)
			return;
		wrong = C->r0;
	}
	if (wrong) {
		say6("  eDRAM NOT live with W5 = 7 (%u of 1024 words wrong; 4 checks over 6.1 s) - T10 stopped\n",
		     (unsigned)wrong);
		return;
	}
	say6("  eDRAM live (4 KB pattern OK)\n");

	/* latency: pointer chase, one dependent load per 64 B line, by the ME Count */
	static const uint32_t sizes[5] = { 4096, 16384, 65536, 1048576, 0 };
	for (int u = 0; u < 2; u++) {
		for (int s = 0; s < 5; s++) {
			uint32_t bytes = sizes[s] ? sizes[s] : W;
			if (u && bytes != 16384) continue;
			uint32_t ef = u ? EF_UNCACHED : 0;
			if (me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "T10 flush") == 0xFFFFFFFFu) return;
			if (eop(EOP_CHASE_BUILD, 0, bytes, 0, ef, 0, 3000000u, "T10 chase build") == 0xFFFFFFFFu) return;
			uint32_t first = C->r0;
			if (!first) { say6("  chase build refused (err %u)\n", (unsigned)C->err); return; }
			if (me_run(CMD_CHASE, CF_KEEP_CACHE, first, bytes / 64u, 0, 0, 0, 3000000u, 1, "T10 warm") == 0xFFFFFFFFu)
				return;
			uint32_t steps = u ? 100000u : bytes <= 65536 ? 1000000u : 200000u;
			double r[5];
			for (int k = 0; k < 5; k++) {
				if (me_run(CMD_CHASE, CF_KEEP_CACHE, first, steps, 0, 0, 0, 3000000u, 1, "T10 chase") == 0xFFFFFFFFu)
					return;
				r[k] = ticks_us(C->count_end - C->count_start) * 1000.0 / steps;
			}
			sort_d(r, 5);
			if (u) g_res.t10_lat_u = r[2]; else g_res.t10_lat[s] = r[2];
			say6("  chase %s %7u B: %.1f ns per load (%.1f cycles)\n", u ? "UNCACHED" : "cached  ", (unsigned)bytes, r[2],
			     r[2] * g_count_mhz / 1000.0);
		}
	}
	me_run(CMD_NOP, 0, 0, 0, 0, 0, 0, 100000u, 1, "T10 flush");

	/* bandwidth: 1 MB inside the eDRAM, and copies to / from main RAM (MiB/s, median of 5) */
	const double mb = 1.0;
	double t;
	t = eop_us5(EOP_READ, 0, 0x100000u, 4, 0, "T10 read c");
	g_res.t10_bw[0] = mbps(4 * mb, t);
	t = eop_us5(EOP_READ, 0, 0x100000u, 1, EF_UNCACHED, "T10 read u");
	g_res.t10_bw[1] = mbps(mb, t);
	t = eop_us5(EOP_WRITE, 0, 0x100000u, 4, 0, "T10 write c");
	g_res.t10_bw[2] = mbps(4 * mb, t);
	t = eop_us5(EOP_WRITE, 0, 0x100000u, 4, EF_UNCACHED, "T10 write u");
	g_res.t10_bw[3] = mbps(4 * mb, t);
	sceKernelDcacheWritebackInvalidateAll();
	t = eop_us5(EOP_COPY_FROM_RAM, 0, 0x100000u, (uint32_t)(uintptr_t)g_a, 0, "T10 copy in");
	g_res.t10_bw[4] = mbps(mb, t);
	t = eop_us5(EOP_COPY_TO_RAM, 0, 0x100000u, (uint32_t)(uintptr_t)g_b, 0, "T10 copy out");
	g_res.t10_bw[5] = mbps(mb, t);
	if (!g_me_ok) return;
	say6("  1 MB, MiB/s: read cached %.1f, uncached %.1f; write cached+WB %.1f, uncached %.1f\n", g_res.t10_bw[0],
	     g_res.t10_bw[1], g_res.t10_bw[2], g_res.t10_bw[3]);
	say6("  copy main RAM -> eDRAM %.1f, eDRAM -> main RAM %.1f (cached + hit-writeback)\n", g_res.t10_bw[4],
	     g_res.t10_bw[5]);

	/* 5-second check: the whole window filled, left alone 5 s, compared (background rewriting?) */
	if (eop(EOP_FILL, 0, W, 0x5EED1234u, EF_UNCACHED, 0, 3000000u, "T10 fill") == 0xFFFFFFFFu) return;
	sceKernelDelayThread(5000000);
	if (eop(EOP_CHECK, 0, W, 0x5EED1234u, EF_UNCACHED, 0, 3000000u, "T10 check") == 0xFFFFFFFFu) return;
	g_res.t10_drift = C->r0;
	say6("  whole %u KB after 5 s: %u words changed%s%08x\n", (unsigned)(W >> 10), (unsigned)C->r0,
	     C->r0 ? ", first at offset " : " (none) ", C->r0 ? (unsigned)C->r1 : 0u);
	g_res.t10_ok = 1;

}

/* build 13: one liveness point. 4 KB fill + check at eDRAM offset 0 (E5, uncached), the first word read back,
   and the approved E3 register reads. Returns 1 if the ME eDRAM holds data. */
static int live_point(const char *label, uint32_t seed)
{
	MeRegs r;
	me_boot_read_regs(&r);
	snap(label);
	int ok = eop(EOP_FILL, 0, 4096, seed, EF_UNCACHED, 0, 100000u, "T10 point fill") != 0xFFFFFFFFu &&
	         eop(EOP_CHECK, 0, 4096, seed, EF_UNCACHED, 0, 100000u, "T10 point check") != 0xFFFFFFFFu;
	uint32_t wrong = ok ? C->r0 : 0xFFFFFFFFu;
	uint32_t w0 = 0xFFFFFFFFu;
	if (ok && me_run(CMD_EDRAM_PROBE, CF_KEEP_CACHE, 0, 0, 0, 0, 0, 100000u, 1, "T10 point word") != 0xFFFFFFFFu)
		w0 = C->r0;
	int live = ok && wrong == 0;
	say6("  %s: eDRAM %s (%u/1024 wrong, word 0 %08x, expected %08x); BC100050 %08x BC100040 %08x BD400008 %08x "
	     "BD400400 %08x\n", label, live ? "LIVE" : "DEAD", (unsigned)wrong, (unsigned)w0, (unsigned)seed,
	     (unsigned)r.busclk_50, (unsigned)r.ramsize_40, (unsigned)r.ge_hw_size, (unsigned)r.ge_en_size);
	return live;
}

/* build 13 (owner-approved): ONE more W5''' start, only if the eDRAM is dead after the GE round trip */
__attribute__((noinline)) static void t10_revive_after_ge(void)
{
	me_boot_mark_dead_after_ge();
	say6("  eDRAM dead after the GE round trip: one more start with W5''' = 7\n");
	if (me_boot_running()) me_boot_stop(100, 0);
	g_me_ok = 0;
	if (!me_boot_arm_w5(W5_T10_REVIVE)) { say6("  second W5''' refused\n"); return; }
	if (!me_restart("W5''' = 7, second")) return;
	int live = live_point("P4 after a fresh W5''' start", 0x4E4E4E4Eu);
	g_res.t10_revive = live ? 1 : 2;
	say6("  -> %s\n", live ? "a fresh 7-start brings the eDRAM back (the GE switch only affects the running ME)"
	                       : "still DEAD: the GE size switch disables the ME eDRAM until something else resets it");
}

/* T10 independence from the GE's 4 MB mode (slim only): G2 + G3', instrumented at four points */
static void test_edram_independence(int model)
{
	const uint32_t W = 0x400000u;
	say6("-- T10 independence: GE 4 MB mode vs the ME eDRAM (W5 = %u)\n", (unsigned)me_boot_w5_value());
	if (model == 0) { say6("  skipped: PSP-1000 (no 4 MB GE mode)\n"); return; }
	if (!g_me_ok) { say6("  skipped: ME not running\n"); return; }
	char why[96];
	if (!me_boot_ge_init(why, sizeof why)) { say6("  skipped: %s\n", why); return; }
	g_res.t10_pt[0] = live_point("P0 before SetSize(4 MB)", 0x50505050u) ? 1 : 2;
	int rc = me_boot_ge(2, 0x400000u);                                       /* G2 */
	say6("  sceGeEdramSetSize(4 MB) rc %08x, GetSize %08x\n", (unsigned)rc, (unsigned)sceGeEdramGetSize());
	g_res.t10_pt[1] = live_point("P1 after SetSize(4 MB)", 0x51515151u) ? 1 : 2;
	if (sceGeEdramGetSize() == 0x400000u) {
		static const uint32_t vw[4] = { 0x44200000u, 0x44280000u, 0x44300000u, 0x443FFFFCu };   /* G3' */
		uint32_t orig[4];
		volatile uint32_t *v[4];
		for (int i = 0; i < 4; i++) { v[i] = (volatile uint32_t *)vw[i]; orig[i] = *v[i]; *v[i] = 0x6E3C0000u | (uint32_t)i; }
		sc_sync();
		int ok_fill = eop(EOP_FILL, 0, W, 0x1DE7A5EDu, EF_UNCACHED, 0, 3000000u, "T10 indep fill") != 0xFFFFFFFFu;
		int vram1 = 0;
		for (int i = 0; i < 4; i++) vram1 += *v[i] == (0x6E3C0000u | (uint32_t)i);
		for (int i = 0; i < 4; i++) *v[i] = 0x6E3D0000u | (uint32_t)i;
		sc_sync();
		int ok_chk = ok_fill && eop(EOP_CHECK, 0, W, 0x1DE7A5EDu, EF_UNCACHED, 0, 3000000u, "T10 indep check") != 0xFFFFFFFFu;
		uint32_t me_bad = ok_chk ? C->r0 : 0xFFFFFFFFu;
		int vram2 = 0;
		for (int i = 0; i < 4; i++) vram2 += *v[i] == (0x6E3D0000u | (uint32_t)i);
		for (int i = 3; i >= 0; i--) *v[i] = orig[i];                        /* restore */
		sc_sync();
		int restored = 0;
		for (int i = 0; i < 4; i++) restored += *v[i] == orig[i];
		g_res.t10_indep = vram1 == 4 && vram2 == 4 && me_bad == 0 ? 1 : 2;
		say6("  VRAM markers kept %d/4 and %d/4, ME pattern errors %u -> %s; VRAM restored %d/4\n", vram1, vram2,
		     (unsigned)me_bad, g_res.t10_indep == 1 ? "INDEPENDENT memories" : "interference or dead eDRAM (see P1/P2)",
		     restored);
		g_res.t10_pt[2] = live_point("P2 after the VRAM marker phase", 0x52525252u) ? 1 : 2;
	}
	rc = me_boot_ge(2, 0x200000u);                                           /* G2: back to 2 MB */
	say6("  sceGeEdramSetSize(2 MB) rc %08x, GetSize %08x\n", (unsigned)rc, (unsigned)sceGeEdramGetSize());
	int live3 = live_point("P3 after SetSize(2 MB)", 0x53535353u);
	g_res.t10_pt[3] = live3 ? 1 : 2;
	if (!live3) t10_revive_after_ge();
}

/* ------------------------------------------------------------------ main */
static uint32_t wait_buttons(uint32_t mask)
{
	SceCtrlData pad;
	uint32_t prev = 0xFFFFFFFFu;
	for (;;) {
		sceCtrlPeekBufferPositive(&pad, 1);
		uint32_t b = pad.Buttons & mask;
		if (b && !(prev & b)) return b;
		prev = pad.Buttons;
		sceKernelDelayThread(20000);
		if (g_exit) return 0;
	}
}

int main(int argc, char **argv)
{
	pspDebugScreenInitEx((void *)0x44000000, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);   /* known base: ui.c draws there */
	results_init();
	SceUID th = sceKernelCreateThread("mebench_exit", exit_thread, 0x11, 0xFA0, 0, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	uint32_t held = pad.Buttons;

	if (argc > 0 && argv[0]) {
		strncpy(g_dir, argv[0], sizeof g_dir - 1);
		char *sl = strrchr(g_dir, '/');
		if (sl) sl[1] = 0; else g_dir[0] = 0;
	}
	if (!g_dir[0]) strcpy(g_dir, "ms0:/PSP/GAME/MEBENCH/");
	snprintf(g_logpath, sizeof g_logpath, "%smebench_log.txt", g_dir);

	const char *clk = "333/333/166";
	int clk_rc = 0, req_cpu = 333;
	if (held & PSP_CTRL_RTRIGGER) { clk = "as booted (R held)"; req_cpu = 0; }
	else if (held & PSP_CTRL_SQUARE) { clk = "222/222/111"; req_cpu = 222; clk_rc = scePowerSetClockFrequency(222, 222, 111); }
	else if (held & PSP_CTRL_TRIANGLE) { clk = "333/166/166"; req_cpu = 166; clk_rc = scePowerSetClockFrequency(333, 166, 166); }
	else clk_rc = scePowerSetClockFrequency(333, 333, 166);
	snprintf(g_res.clk_req, sizeof g_res.clk_req, "%s", clk);
	g_res.clk_req_cpu = req_cpu;
	g_res.clk_rc = clk_rc;
	sceKernelDelayThread(100000);

	C = (volatile MeCtl *)UNCACHED(&g_ctl_mem);
	memset(&g_ctl_mem, 0, sizeof g_ctl_mem);
	sceKernelDcacheWritebackInvalidateAll();

	int emu = me_boot_is_emulator();
	int gate = file_exists("me_on.txt");
	g_res.model = kuKernelGetModel();
	g_res.fw = (unsigned)sceKernelDevkitVersion();
	g_res.getter_cpu = scePowerGetCpuClockFrequencyInt();
	g_res.getter_bus = scePowerGetBusClockFrequencyInt();
	g_res.me_state = emu ? MES_EMULATOR : gate ? MES_FAILED : MES_NO_GATE;
	int t9 = file_exists("t9_on.txt"), t10 = file_exists("t10_on.txt");
	g_t10_on = t10;
	g_t0_us = sceKernelGetSystemTimeWide();
	say("==== MEBENCH phase 1 + phase 2 (T2e, T9, T10 ME eDRAM; build 13 order + R1 snapshots), build %d ====\n",
	    BUILD_NUM);
	say("system time at start: %u.%03u s (kernel timer; a cold/warm hint only)\n", (unsigned)(g_t0_us / 1000000u),
	    (unsigned)(g_t0_us / 1000u % 1000u));
	say("clock request %s -> rc %08x\n", clk, (unsigned)clk_rc);
	say("model %d  fw %08x  clock %s  getters cpu %d bus %d  battery %d%% %s\n", kuKernelGetModel(),
	    (unsigned)sceKernelDevkitVersion(), clk, scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(),
	    scePowerGetBatteryLifePercent(), scePowerIsPowerOnline() ? "AC" : "battery");
	say("stub %d bytes (limit 512)  ME %s\n", me_boot_stub_bytes(),
	    emu ? "OFF: emulator" : gate ? "ON (me_on.txt found)" : "OFF: no me_on.txt next to the EBOOT");
	say("T9 eDRAM tests %s; T10 ME eDRAM memory tests %s\n", t9 ? "ON (t9_on.txt found)" : "OFF (no t9_on.txt)",
	    t10 ? "ON (t10_on.txt found)" : "OFF (no t10_on.txt)");
	g_res.free_total_kb = (unsigned)(sceKernelTotalFreeMemSize() / 1024);
	g_res.free_max_kb = (unsigned)(sceKernelMaxFreeMemSize() / 1024);
	say6("-- T9d memory: model %d (0 = PSP-1000)  free %u KB total, largest block %u KB at start\n", g_res.model,
	     g_res.free_total_kb, g_res.free_max_kb);
#ifdef MEBENCH_MUTATE
	say("MUTATION BUILD: every 'rule followed' probe must read BAD\n");
#endif

	g_chase = (uint8_t *)memalign(64, CHASE_MAX);
	g_a = (uint8_t *)memalign(64, BUF_BYTES);
	g_b = (uint8_t *)memalign(64, BUF_BYTES);
	if (!g_chase || !g_a || !g_b) { say("out of memory\n"); wait_buttons(PSP_CTRL_CROSS); leave(); return 0; }

	double sc_us[CH_COUNT];
	test_sc_chains(sc_us);
	test_sc_cacheops();
	{   /* ARK's own CPU clock setting can override scePowerSetClockFrequency: compare with the measured loop */
		int ref = g_res.clk_req_cpu ? g_res.clk_req_cpu : g_res.getter_cpu;
		double dev = ref > 0 ? (g_sc_mhz - ref) / ref : 0.0;
		if (dev > 0.03 || dev < -0.03) {
			g_res.clock_warn = 1;
			say("WARNING: CPU measured %.1f MHz, but %s %d MHz - ARK's clock setting overrides the request? "
			    "Set ARK's CPU clock to default for this row.\n", g_sc_mhz,
			    g_res.clk_req_cpu ? "requested" : "the getter says", ref);
		}
	}

	int want_me = gate && !emu;
	int batt = scePowerGetBatteryLifePercent();
	if (want_me && ((!scePowerIsPowerOnline() && batt < 50) || batt < 40)) {
		/* build 12: below 40 % even on AC (a PSP-1000 powered off at 21 % during the first ME start) */
		say("Battery %d%%%s: X = run the ME part anyway, O = skip it\n", batt,
		    scePowerIsPowerOnline() ? " (below 40 percent, even on AC)" : " and no AC");
		want_me = wait_buttons(PSP_CTRL_CROSS | PSP_CTRL_CIRCLE) == PSP_CTRL_CROSS;
		if (!want_me) g_res.me_state = MES_SKIPPED;
	}
	if (want_me) {
		MeRegs r;
		me_boot_read_regs(&r);
		g_res.regs0 = r;
		g_res.have_regs = 1;
		say("-- R clock registers (read only): kcall %d  BC1000FC %08x  BC100068 %08x  BC200000 %08x  "
		    "BC200004 %08x  BC200008 %08x  BC10004C %08x\n", r.kcall_rc, (unsigned)r.pll_fc, (unsigned)r.pll_68,
		    (unsigned)r.div0, (unsigned)r.div1, (unsigned)r.div2, (unsigned)r.reset_4c);
		say6("-- R/E3 (read only, before the takeover): BC100040 %08x (RAM bits %u: 1 = 32 MB, 2 = 64 MB)  "
		     "BC100050 %08x  BD400008 %08x  BD400400 %08x\n", (unsigned)r.ramsize_40, (unsigned)(r.ramsize_40 & 3u),
		     (unsigned)r.busclk_50, (unsigned)r.ge_hw_size, (unsigned)r.ge_en_size);
		snap("before the takeover (baseline)");
		me_boot_power_init();
		if (test_me_start_cycles()) {
			char why[160];
			uint32_t a, b;
			g_me_ok = me_boot_start(&g_ctl_mem, why, sizeof why, &a, &b);
			if (!g_me_ok) { say("ME start FAILED: %s\n", why); snprintf(g_res.me_why, sizeof g_res.me_why, "%s", why); }
			else {
				uint32_t r40, r50;
				me_boot_regs_found(&r40, &r50);
				say("ME running: 0xBC100040 was %08x, 0xBC100050 was %08x (as the ME read them); "
				    "0xBC10004C before the first start %08x; scePowerLock %d\n", (unsigned)r40, (unsigned)r50,
				    (unsigned)me_boot_reset_reg_seen(), me_boot_power_lock_rc());
				uint32_t cfg = C->config;
				g_res.me_config = cfg;
				/* R4000-style Config: I-cache size field bits 11:9, D-cache bits 8:6; index range = 2048 << field
				   (as Sony's ME boot code computes it); our stub and me_work.c assume 8192 (16 KB, 2-way) */
				uint32_t ic = 2048u << ((cfg >> 9) & 7u), dc = 2048u << ((cfg >> 6) & 7u);
				g_res.me_cache_ok = ic == 8192u && dc == 8192u;
				say6("ME: W4' wrote %u to 0xBC100040; Config %08x -> I %u / D %u bytes of index range (expected 8192)%s\n",
				     (unsigned)me_boot_w4_value(), (unsigned)cfg, (unsigned)ic, (unsigned)dc,
				     g_res.me_cache_ok ? "" : "  CACHE ROWS INVALID");
				MeRegs m;
				me_boot_read_regs(&m);
				say6("-- E3 while the ME runs: BC100040 %08x  BC100050 %08x  BD400008 %08x  BD400400 %08x\n",
				     (unsigned)m.ramsize_40, (unsigned)m.busclk_50, (unsigned)m.ge_hw_size, (unsigned)m.ge_en_size);
			}
			test_me_clock(sc_us);
			if (g_me_ok) test_roundtrips();
			if (g_me_ok) test_memory();
			if (g_me_ok) test_coherency();
			if (g_me_ok) test_wait_methods();
			/* build 13 order: T9b + T9a (GE 2 MB, W5'') -> T10 measurements (W5''') -> T10 independence (GE round
			   trip, four liveness points, conditional second W5''') -> T9c (its own GE round trip) last */
			if (g_me_ok && t9) test_edram(g_res.model);
			else if (t9) say6("-- T9 skipped: the ME is not running\n");
			if (g_me_ok && t10) { test_edram_mem(g_res.model); test_edram_independence(g_res.model); }
			else if (t10) say6("-- T10 skipped: the ME is not running\n");
			if (t9) test_edram_t9c(g_res.model);
			if (g_me_ok && g_res.t1_ok && g_res.t2_ok && g_res.t3_ok && g_res.t4_ok) g_res.me_state = MES_RAN;
			if (g_me_ok) {
				uint32_t ack;
				int a2 = me_boot_stop(100, &ack);
				say("ME stopped: %s (%u us), held in reset; power-callback parks %u\n",
				    a2 ? "acknowledged" : "NOT acknowledged", ack, (unsigned)me_boot_power_parks());
			}
		}
		snap("at the end, ME held in reset");
		me_boot_read_regs(&r);
		g_res.regs1 = r;
		say("-- R after: BC1000FC %08x  BC100068 %08x  BC200000 %08x  BC200004 %08x  BC200008 %08x  BC10004C %08x\n",
		    (unsigned)r.pll_fc, (unsigned)r.pll_68, (unsigned)r.div0, (unsigned)r.div1, (unsigned)r.div2,
		    (unsigned)r.reset_4c);
	}
	say("==== DONE ====\n");
	sceKernelDelayThread(500000);
	ui_results_loop();
	leave();
	return 0;
}
