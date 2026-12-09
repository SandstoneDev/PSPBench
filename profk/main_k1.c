/*
 * main_k1.c - PROFK1: which of the 20 ALLEGREX counter registers (0xBC400000..0xBC40004C) counts what.
 * Approved step K1 of SandstonePSPTools docs/PROFILER_V2_KERNEL_WRITE_TABLE.md.
 *
 * The three functions below are the ONLY code that runs in kernel mode (through ARK's kubridge kuKernelCall,
 * as in PSPBench MEBENCH / CMPBENCH, which ran this way on a PSP-3008 and a PSP-1000). Every hardware access
 * of this program is in them:
 *   k1_start  K1-R0 read 0xBC400000, keep it; K1-W1 write 0xBC400000 = 1        (once)
 *   k1_read   K1-R1 read 0xBC400000 + 4*i, i = 0..19, into the EBOOT's buffer   (each snapshot)
 *   k1_stop   K1-W2 write 0xBC400000 = the value K1-R0 read                      (end, HOME exit)
 * 0xBC400050 is never accessed (reading it killed a kernel thread on a PSP-3000, sdbg.prx history).
 * The counters are never written: a window is the difference of two snapshots (unsigned, so a wrap is fine;
 * the 32-bit CPU-cycle counter wraps every ~12.9 s at 333 MHz and every window here is under 0.3 s).
 *
 * Test: each workload alone, between two snapshots, 3 times; the median delta of every register is logged.
 * Pass (decided on the PC): each register moves only under its own load, by the expected amount +-2%.
 * The pspsdk order (pspdebug.h PspDebugProfilerRegs) is printed as the candidate label; PSPTEK differs by one.
 *
 * Build 2 (after build 1 powered a PSP-1000 off at the start of the "fpu" workload). Cause, from PROFK2A's frame
 * dump: the firmware starts every thread with its FPU registers set to the signalling NaN 0x7F800001 and FCR31 =
 * 0x00000E00 (traps on invalid, divide-by-zero and overflow enabled). Build 1's w_fpu added 0 to $f0..$f7, which
 * this program had never written (its double maths is soft-float), so the first add.s raised an invalid-operation
 * trap. The kernel half was not involved; the K1 functions are byte-for-byte those of build 1. Build 2:
 *   - fpu_safe(): FCR31 enables and causes cleared, flush-to-zero set (the main thread's own register, user mode,
 *     as a port's audio thread does); w_fpu and w_vfpu set their registers to 0 and 1.0 first;
 *   - a dry pass of every workload BEFORE k1_start, with the counters off: a workload that kills the program
 *     now does it with the enable bit untouched;
 *   - a trail line, flushed to the card, before every workload and every kernel call, with the battery level.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <psppower.h>
#include <string.h>
#include <stdio.h>
#include "profk.h"

PSP_MODULE_INFO("PROFK1", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

#define KMODE __attribute__((noinline, no_instrument_function))

/* ------------------------------------------------------------------ kernel mode (kuKernelCall) */
#define PERF_BASE  0xBC400000u
#define PERF_WORDS 20u                          /* 0x00 .. 0x4C; 0x50 is never accessed */
_Static_assert(PERF_BASE + PERF_WORDS * 4u == 0xBC400050u, "K1 reads stop before 0xBC400050");

static volatile uint32_t g_k1_orig, g_k1_on;

static KMODE int k1_start(uint32_t a1, uint32_t a2)
{
	(void)a1; (void)a2;
	volatile uint32_t *r = (volatile uint32_t *)PERF_BASE;
	if (g_k1_on) return 1;
	g_k1_orig = r[0];          /* K1-R0 */
	r[0] = 1u;                 /* K1-W1 */
	g_k1_on = 1;
	return 0;
}

static KMODE int k1_read(uint32_t a1, uint32_t a2)
{
	(void)a2;
	if ((a1 & 3u) || a1 < USER_LO || a1 > USER_HI - PERF_WORDS * 4u) return -1;
	volatile uint32_t *r = (volatile uint32_t *)PERF_BASE;
	uint32_t *d = (uint32_t *)a1;
	for (uint32_t i = 0; i < PERF_WORDS; i++) d[i] = r[i];   /* K1-R1 */
	return (int)PERF_WORDS;
}

static KMODE int k1_stop(uint32_t a1, uint32_t a2)
{
	(void)a1; (void)a2;
	volatile uint32_t *r = (volatile uint32_t *)PERF_BASE;
	if (!g_k1_on) return 1;
	r[0] = g_k1_orig;          /* K1-W2 */
	g_k1_on = 0;
	return 0;
}

/* ------------------------------------------------------------------ workloads (user mode) */
__asm__(
	".set push\n.set noreorder\n.text\n"
	".align 6\n.global w_l1load\nw_l1load:\n"            /* a0 iterations, a1 4 KB buffer: 8 cached loads each */
	"1: lw $8,0($5)\n lw $9,4($5)\n lw $10,8($5)\n lw $11,12($5)\n"
	"   lw $12,16($5)\n lw $13,20($5)\n lw $14,24($5)\n lw $15,28($5)\n"
	"   addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global w_store\nw_store:\n"              /* 8 cached stores each */
	"1: sw $0,0($5)\n sw $0,4($5)\n sw $0,8($5)\n sw $0,12($5)\n"
	"   sw $0,16($5)\n sw $0,20($5)\n sw $0,24($5)\n sw $0,28($5)\n"
	"   addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global w_chase\nw_chase:\n"              /* a0 steps of p = *p, a1 start: one DDR miss each */
	"1: lw $5,0($5)\n addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n move $2,$5\n"
	".align 6\n.global w_fpu\nw_fpu:\n"                  /* 8 add.s each; registers set first (build 2) */
	"   mtc1 $0,$f0\n mtc1 $0,$f1\n mtc1 $0,$f2\n mtc1 $0,$f3\n"
	"   mtc1 $0,$f4\n mtc1 $0,$f5\n mtc1 $0,$f6\n mtc1 $0,$f7\n"
	"   lui $8,0x3F80\n mtc1 $8,$f8\n"                            /* 1.0f */
	"1: add.s $f0,$f0,$f8\n add.s $f1,$f1,$f8\n add.s $f2,$f2,$f8\n add.s $f3,$f3,$f8\n"
	"   add.s $f4,$f4,$f8\n add.s $f5,$f5,$f8\n add.s $f6,$f6,$f8\n add.s $f7,$f7,$f8\n"
	"   addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global w_vfpu\nw_vfpu:\n"                /* 8 vadd.s each; registers set first (build 2) */
	"   vzero.q C000\n vzero.q C010\n vone.s S100\n"
	"1: vadd.s S000, S000, S100\n vadd.s S001, S001, S100\n vadd.s S002, S002, S100\n vadd.s S003, S003, S100\n"
	"   vadd.s S010, S010, S100\n vadd.s S011, S011, S100\n vadd.s S012, S012, S100\n vadd.s S013, S013, S100\n"
	"   addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global w_wb\nw_wb:\n"                    /* a0 lines, a1 start: one store per 64-byte line */
	"1: sw $0,0($5)\n addiu $5,$5,64\n addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global w_imiss\nw_imiss:\n"              /* 64 KB of straight code: 1024 I-cache lines */
	".rept 16383\n nop\n.endr\n jr $31\n nop\n"
	".set pop\n");
void w_l1load(uint32_t n, void *buf);
void w_store(uint32_t n, void *buf);
uint32_t w_chase(uint32_t n, void *start);
void w_fpu(uint32_t n);
void w_vfpu(uint32_t n);
void w_wb(uint32_t lines, void *start);
void w_imiss(void);

/* FCR31 of this thread: enables (bits 7-11) and causes (12-17) cleared, flush-to-zero (bit 24) set */
static void fpu_safe(void)
{
	uint32_t f;
	__asm__ volatile("cfc1 %0, $31" : "=r"(f));
	f = (f & ~0x0003FF80u) | (1u << 24);
	__asm__ volatile("ctc1 %0, $31" : : "r"(f));
}

static uint32_t fcr31(void)
{
	uint32_t f;
	__asm__ volatile("cfc1 %0, $31" : "=r"(f));
	return f;
}

/* a line on the card before each step: if the program dies, the last line names the step */
static void trail(const char *what)
{
	log_printf("> %s (battery %d%%, external power %d, t %u ms)\n", what, scePowerGetBatteryLifePercent(),
	           scePowerIsPowerOnline(), (unsigned)(now_us() / 1000u));
	log_flush();
}

#define BIG_BYTES (4u << 20)
static uint32_t g_big[BIG_BYTES / 4] __attribute__((aligned(64)));
static uint32_t g_small[1024] __attribute__((aligned(64)));
#define UNCACHED(p) ((void *)((uintptr_t)(p) | 0x40000000u))

static void chase_build(void)
{
	/* a random cycle through the 65536 64-byte lines of g_big (Sattolo): every step lands on a line the D-cache
	   (16 KB) cannot hold */
	const uint32_t n = BIG_BYTES / 64u;
	static uint16_t perm[65536];
	for (uint32_t i = 0; i < n; i++) perm[i] = (uint16_t)i;
	uint32_t s = 0x2545F491u;
	for (uint32_t i = n - 1; i > 0; i--) {
		s ^= s << 13; s ^= s >> 17; s ^= s << 5;
		uint32_t j = s % i;
		uint16_t t = perm[i]; perm[i] = perm[j]; perm[j] = t;
	}
	for (uint32_t i = 0; i < n; i++) {
		uint32_t a = perm[i], b = perm[(i + 1) % n];
		g_big[a * 16u] = (uint32_t)(uintptr_t)&g_big[b * 16u];
	}
	sceKernelDcacheWritebackInvalidateAll();
}

/* ------------------------------------------------------------------ the test */
static const char *const SDK_NAME[PERF_WORDS] = {
	"enable", "systemck", "cpuck", "internal", "memory", "copz", "vfpu", "sleep", "bus_access",
	"uncached_load", "uncached_store", "cached_load", "cached_store", "i_miss", "d_miss", "d_writeback",
	"cop0_inst", "fpu_inst", "vfpu_inst", "local_bus" };

enum { W_EMPTY, W_L1LOAD, W_STORE, W_CHASE, W_UNCLOAD, W_UNCSTORE, W_FPU, W_VFPU, W_IMISS, W_WB, W_SLEEP, W_N };
static const struct { const char *name; uint32_t expect; int sdk; const char *what; } WL[W_N] = {
	{ "empty",     0,               -1, "two snapshots back to back: the cost of the read path itself" },
	{ "l1load",    2000000,         11, "2,000,000 cached loads from a 4 KB buffer (L1 hits)" },
	{ "store",     2000000,         12, "2,000,000 cached stores into a 4 KB buffer" },
	{ "chase",     262144,          14, "262,144 dependent loads, each a D-cache miss to DDR (pointer chase, 4 MB)" },
	{ "uncload",   262144,          9,  "262,144 uncached loads" },
	{ "uncstore",  262144,          10, "262,144 uncached stores" },
	{ "fpu",       2000000,         17, "2,000,000 add.s" },
	{ "vfpu",      2000000,         18, "2,000,000 vadd.s" },
	{ "imiss",     65536,           13, "64 passes over 64 KB of straight code: 65,536 I-cache line fills" },
	{ "wb",        196352,          15, "3 passes of one store per line over 4 MB: ~196,352 dirty-line writebacks" },
	{ "sleep",     0,               7,  "sceKernelDelayThread(200 ms): the CPU idles" },
};

static void run_workload(int w)
{
	switch (w) {
	case W_EMPTY: break;
	case W_L1LOAD: w_l1load(250000, g_small); break;
	case W_STORE: w_store(250000, g_small); break;
	case W_CHASE: g_sink += w_chase(262144, g_big); break;
	case W_UNCLOAD: w_l1load(32768, UNCACHED(g_small)); break;
	case W_UNCSTORE: w_store(32768, UNCACHED(g_small)); break;
	case W_FPU: w_fpu(250000); break;
	case W_VFPU: w_vfpu(250000); break;
	case W_IMISS: for (int i = 0; i < 64; i++) w_imiss(); break;
	case W_WB: for (int i = 0; i < 3; i++) w_wb(BIG_BYTES / 64u, g_big); break;
	case W_SLEEP: sceKernelDelayThread(200000); break;
	}
}

static uint32_t s0[PERF_WORDS] __attribute__((aligned(64))), s1[PERF_WORDS] __attribute__((aligned(64)));
static uint32_t g_delta[W_N][3][PERF_WORDS], g_us[W_N][3];
static int g_k1_started;

static void on_exit_k1(void)
{
	if (g_k1_started) {
		int r = kcall(k1_stop, 0, 0);
		log_printf("k1_stop (K1-W2, restore 0xBC400000 = 0x%08X): rc %d\n", (unsigned)g_k1_orig, r);
	}
}

static uint32_t med3(uint32_t a, uint32_t b, uint32_t c)
{
	if (a > b) { uint32_t t = a; a = b; b = t; }
	if (b > c) { uint32_t t = b; b = c; c = t; }
	if (a > b) { uint32_t t = a; a = b; b = t; }
	return b;
}

int main(int argc, char **argv)
{
	common_start(argc, argv, "ms0:/PSP/GAME/PROFK1/", "profk1_log.txt", on_exit_k1);
	say("PROFK1 b%d - kernel counters (K1)\n", K1_BUILD_NUM);
	say("Kernel step: 0xBC400000 enable + 20 counter reads. ~30 s.\n");
	say("Do not press HOME or sleep the PSP until 'Done'.\n\n");
	log_printf("=== PROFK1 build %d ===\n", K1_BUILD_NUM);
	log_printf("FCR31 at start 0x%08X", (unsigned)fcr31());
	fpu_safe();
	log_printf(", after fpu_safe 0x%08X\n", (unsigned)fcr31());
	int crc = scePowerSetClockFrequency(333, 333, 166);
	sceKernelDelayThread(200000);
	double mhz = cpu_mhz_windowed();
	log_printf("clock: rc 0x%08X, measured %.1f MHz, getters %d/%d\n", (unsigned)crc, mhz,
	           scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
	if (g_emulator) {
		say("Emulator detected: no kernel step runs (PPSSPP has no counter block). Workloads only.\n");
		chase_build();
		for (int w = 0; w < W_N; w++) {
			uint32_t t0 = now_us();
			run_workload(w);
			log_printf("emulator workload %-9s %u us\n", WL[w].name, (unsigned)(now_us() - t0));
		}
		log_flush();
		wait_exit_button();
		finish();
		return 0;
	}
	chase_build();
	log_flush();

	/* dry pass: every workload once with the counters off */
	for (int w = 0; w < W_N; w++) {
		char t[64];
		snprintf(t, sizeof t, "dry %s", WL[w].name);
		trail(t);
		uint32_t t0 = now_us();
		run_workload(w);
		log_printf("  dry %-9s %u us\n", WL[w].name, (unsigned)(now_us() - t0));
	}
	chase_build();                                   /* the "wb" workload overwrote the chase links */
	say("dry pass done: every workload ran with the counters off\n");

	/* K1-R0 + K1-W1 */
	trail("k1_start");
	int r = kcall(k1_start, 0, 0);
	g_k1_started = (r == 0 || r == 1);
	say("k1_start: rc %d, original enable 0x%08X\n", r, (unsigned)g_k1_orig);
	log_flush();
	if (!g_k1_started) {
		say("k1_start failed (kubridge missing? rc %d). No counters.\n", r);
		wait_exit_button();
		finish();
		return 0;
	}
	/* the read path: cost and a first look */
	int rr = kcall(k1_read, (uint32_t)(uintptr_t)s0, 0);
	log_printf("first k1_read: rc %d;", rr);
	for (uint32_t i = 0; i < PERF_WORDS; i++) log_printf(" %08X", (unsigned)s0[i]);
	log_printf("\n");
	uint32_t rc_us[21];
	for (int k = 0; k < 21; k++) {
		uint32_t t0 = now_us();
		kcall(k1_read, (uint32_t)(uintptr_t)s1, 0);
		rc_us[k] = now_us() - t0;
	}
	for (int a = 0; a < 21; a++) for (int b = a + 1; b < 21; b++) if (rc_us[b] < rc_us[a]) { uint32_t t = rc_us[a]; rc_us[a] = rc_us[b]; rc_us[b] = t; }
	say("k1_read through kuKernelCall: median %u us, min %u, max %u (21 calls)\n",
	    (unsigned)rc_us[10], (unsigned)rc_us[0], (unsigned)rc_us[20]);
	log_flush();

	for (int w = 0; w < W_N; w++) {
		trail(WL[w].name);
		say("%-9s", WL[w].name);
		for (int k = 0; k < 3; k++) {
			run_workload(w);                         /* warm: caches, code, TLB-free but branch state */
			kcall(k1_read, (uint32_t)(uintptr_t)s0, 0);
			uint32_t t0 = now_us();
			run_workload(w);
			uint32_t t1 = now_us();
			kcall(k1_read, (uint32_t)(uintptr_t)s1, 0);
			g_us[w][k] = t1 - t0;
			for (uint32_t i = 0; i < PERF_WORDS; i++) g_delta[w][k][i] = s1[i] - s0[i];
			say(" .");
		}
		say(" %u us\n", (unsigned)med3(g_us[w][0], g_us[w][1], g_us[w][2]));
		log_printf("W %-9s expect %u (%s) - %s\n", WL[w].name, (unsigned)WL[w].expect,
		           WL[w].sdk >= 0 ? SDK_NAME[WL[w].sdk] : "-", WL[w].what);
		for (int k = 0; k < 3; k++) {
			log_printf("  run%d %7u us:", k, (unsigned)g_us[w][k]);
			for (uint32_t i = 0; i < PERF_WORDS; i++) log_printf(" %u", (unsigned)g_delta[w][k][i]);
			log_printf("\n");
		}
		log_flush();
	}

	/* on the device: per register, the workloads where its median moved by more than 1000 over "empty" */
	log_printf("\nmedian delta minus 'empty', per register (pspsdk label); '.' = within 1000 of empty\n");
	log_printf("%-16s", "reg");
	for (int w = 1; w < W_N; w++) log_printf(" %10s", WL[w].name);
	log_printf("\n");
	for (uint32_t i = 0; i < PERF_WORDS; i++) {
		uint32_t e = med3(g_delta[W_EMPTY][0][i], g_delta[W_EMPTY][1][i], g_delta[W_EMPTY][2][i]);
		log_printf("%2u %-13s", (unsigned)i, SDK_NAME[i]);
		for (int w = 1; w < W_N; w++) {
			uint32_t m = med3(g_delta[w][0][i], g_delta[w][1][i], g_delta[w][2][i]);
			int32_t d = (int32_t)(m - e);
			if (d > -1000 && d < 1000) log_printf(" %10s", ".");
			else log_printf(" %10d", (int)d);
		}
		log_printf("\n");
	}
	log_printf("\nexpected register (pspsdk order) per workload, median minus empty, against the expected count:\n");
	for (int w = 1; w < W_N; w++) {
		if (WL[w].sdk < 0 || !WL[w].expect) continue;
		int i = WL[w].sdk;
		uint32_t e = med3(g_delta[W_EMPTY][0][i], g_delta[W_EMPTY][1][i], g_delta[W_EMPTY][2][i]);
		uint32_t m = med3(g_delta[w][0][i], g_delta[w][1][i], g_delta[w][2][i]);
		double ratio = (double)(int32_t)(m - e) / (double)WL[w].expect;
		int best = -1; double bestd = 1e9;
		for (uint32_t j = 1; j < PERF_WORDS; j++) {
			uint32_t ej = med3(g_delta[W_EMPTY][0][j], g_delta[W_EMPTY][1][j], g_delta[W_EMPTY][2][j]);
			uint32_t mj = med3(g_delta[w][0][j], g_delta[w][1][j], g_delta[w][2][j]);
			double dj = (double)(int32_t)(mj - ej) / (double)WL[w].expect - 1.0;
			if (dj < 0) dj = -dj;
			if (dj < bestd) { bestd = dj; best = (int)j; }
		}
		log_printf("  %-9s reg %2d %-14s x%.4f of expected; closest to the expected count: reg %d (%s), off by %.2f%%\n",
		           WL[w].name, i, SDK_NAME[i], ratio, best, best >= 0 ? SDK_NAME[best] : "-", bestd * 100.0);
	}
	{
		uint32_t c = med3(g_delta[W_SLEEP][0][2], g_delta[W_SLEEP][1][2], g_delta[W_SLEEP][2][2]);
		uint32_t us = med3(g_us[W_SLEEP][0], g_us[W_SLEEP][1], g_us[W_SLEEP][2]);
		log_printf("reg 2 (cpuck) over the sleep window: %.1f per us (the measured clock is %.1f MHz)\n",
		           us ? (double)c / us : 0.0, mhz);
	}
	log_flush();

	trail("k1_stop");
	r = kcall(k1_stop, 0, 0);
	g_k1_started = 0;
	say("k1_stop (restore 0x%08X): rc %d\n", (unsigned)g_k1_orig, r);
	log_flush();
	wait_exit_button();
	finish();
	return 0;
}
