/*
 * MEBENCH - Media Engine benchmark, phase 1 (docs: README.md, results: RESULTS.md).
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
 *
 * Run order:
 *   S   main CPU: dependent-chain timing (its clock), cache-op costs           - before any ME work
 *   R   clock registers, read-only, from kernel mode
 *   T0  ME start / park / kernel-call cost (20 cycles)
 *   T1  ME clock: the same dependent chains on the ME, timed by the main CPU; ME CP0 Count rate
 *   T2  main CPU <-> ME round trips (spin, back-off, delay-thread waits, 4 KB publish)
 *   T3  ME memory: pointer chase, sequential read / write / copy
 *   T4  ME cache-op costs; coherency probes (stale read, lost update)
 * Results on screen and appended line by line to mebench_log.txt next to the EBOOT.
 * X (or HOME) after the run: the ME is parked (held in reset), then the program exits.
 *
 * Writes: see me_boot.c (W1-W10). This file writes only its own heap/static memory and the log.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <kubridge.h>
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

static inline uint32_t now(void) { return sceKernelGetSystemTimeLow(); }
static inline void sc_sync(void) { __asm__ volatile("sync" ::: "memory"); }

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
static int test_me_start_cycles(void)
{
	say("-- T0 ME start / park, 20 cycles (us)\n");
	uint32_t kc[20], al[20], pk[20];
	int n = 0;
	char why[160];
	for (int i = 0; i < 20; i++) {
		uint32_t a, b, c;
		if (!me_boot_start(&g_ctl_mem, why, sizeof why, &a, &b)) {
			say("  start %d FAILED: %s\n", i, why);
			return 0;
		}
		if (!me_boot_stop(100, &c)) {
			say("  park %d NOT acknowledged within 100 ms (ME held in reset anyway)\n", i);
			return 0;
		}
		kc[n] = a; al[n] = b; pk[n] = c; n++;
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

/* MB/s from megabytes moved and a time in microseconds (me_timed5 gives us; build 5 divided by us as if seconds) */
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
		say("  T3 read 1 MB lw cached:   %.1f MB/s (best %.1f)\n", g_res.t3_rd_c = mbps(4 * mb, m), mbps(4 * mb, b));
	if (me_timed5(CMD_READ, 0, AU, BUF_BYTES, 1, 0, &b, &m, "T3 read unc"))
		say("  T3 read 1 MB lw UNCACHED: %.1f MB/s (best %.1f)\n", g_res.t3_rd_u = mbps(mb, m), mbps(mb, b));
	if (me_timed5(CMD_WRITE, 0, A, BUF_BYTES, 4, 1, &b, &m, "T3 write"))
		say("  T3 write 1 MB cached + hit-writeback: %.1f MB/s (best %.1f)\n", g_res.t3_wr_c = mbps(4 * mb, m), mbps(4 * mb, b));
	if (me_timed5(CMD_WRITE, 0, AU, BUF_BYTES, 4, 0, &b, &m, "T3 write unc"))
		say("  T3 write 1 MB UNCACHED sw: %.1f MB/s (best %.1f)\n", g_res.t3_wr_u = mbps(4 * mb, m), mbps(4 * mb, b));
	memset(g_a, 0x3C, BUF_BYTES);
	sceKernelDcacheWritebackInvalidateAll();
	if (me_timed5(CMD_COPY, 0, B, A, BUF_BYTES, 4, &b, &m, "T3 copy")) {
		sceKernelDcacheInvalidateRange(g_b, BUF_BYTES);
		int ok = memcmp(g_a, g_b, BUF_BYTES) == 0;
		g_res.t3_cp = mbps(4 * mb, m);
		g_res.t3_cp_ok = ok;
		g_res.t3_ok = 1;
		say("  T3 copy 1 MB RAM->RAM (words, unrolled 16): %.1f MB/s (best %.1f) %s\n", mbps(4 * mb, m), mbps(4 * mb, b),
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
	say("==== MEBENCH phase 1, build %d ====\n", BUILD_NUM);
	say("clock request %s -> rc %08x\n", clk, (unsigned)clk_rc);
	say("model %d  fw %08x  clock %s  getters cpu %d bus %d  battery %d%% %s\n", kuKernelGetModel(),
	    (unsigned)sceKernelDevkitVersion(), clk, scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(),
	    scePowerGetBatteryLifePercent(), scePowerIsPowerOnline() ? "AC" : "battery");
	say("stub %d bytes (limit 512)  ME %s\n", me_boot_stub_bytes(),
	    emu ? "OFF: emulator" : gate ? "ON (me_on.txt found)" : "OFF: no me_on.txt next to the EBOOT");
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
	if (want_me && !scePowerIsPowerOnline() && scePowerGetBatteryLifePercent() < 50) {
		say("Battery below 50%% and no AC: X = run the ME part anyway, O = skip it\n");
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
			}
			test_me_clock(sc_us);
			if (g_me_ok) test_roundtrips();
			if (g_me_ok) test_memory();
			if (g_me_ok) test_coherency();
			if (g_me_ok && g_res.t1_ok && g_res.t2_ok && g_res.t3_ok && g_res.t4_ok) g_res.me_state = MES_RAN;
			if (g_me_ok) {
				uint32_t ack;
				int a2 = me_boot_stop(100, &ack);
				say("ME stopped: %s (%u us), held in reset; power-callback parks %u\n",
				    a2 ? "acknowledged" : "NOT acknowledged", ack, (unsigned)me_boot_power_parks());
			}
		}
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
