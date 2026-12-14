/*
 * hwtests.c - PROFV2 build 6: the hardware counters of sprof2 (sprof2_hw.c, write-table item K3) against known
 * truth. Run after the build 5 scenarios, while the counters are attached. Every kernel access is in sprof2_hw.c
 * (its header lists them; tools/hwcheck.py checks the linked ELF). This file only calls sprof2's API.
 *
 *   H1 identity    one workload per frame, inside one zone, the sampler paused: the frame delta minus an empty
 *                  frame's against the count of the workload (cached loads, D-miss, uncached loads, I-miss,
 *                  writebacks); the zone delta for D-miss and I-miss. Pass: within +-2%.
 *   H2 memory      an ALU zone (spin) and a pointer-chase zone in each frame: stall share of the cycles.
 *                  Pass: ALU < 5%, chase > 80%.
 *   H3 cost        interleaved blocks with the per-zone counters on and off, 400 empty zones per frame: the
 *                  measured difference against the calibrated per-zone cost. Pass: within +-20%.
 *   H4 health      the counter enable cleared on purpose between frames (K1-W2): the next frame is flagged,
 *                  the counters are enabled again once (K1-W1), and counting resumes.
 *   H7 threads     a registered worker doing pointer chases next to a main-thread ALU zone: the zone's stall
 *                  share with and without the worker (the counters are global; the PC tool flags such zones).
 *   H5 close       by the exit paths: X (sprof_shutdown) and HOME (the exit callback); the read-back of the bus
 *                  register after closing goes into the log.
 *   (H6, the kernel-snapshot fallback, was removed in build 7 together with the fallback.)
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include "profv2.h"
#include "sprof2/sprof2.h"

/* ------------------------------------------------------------------ workloads (as PSPBench PROFK1) */
__asm__(
	".set push\n.set noreorder\n.text\n"
	".align 6\n.global hw_l1load\nhw_l1load:\n"          /* a0 iterations, a1 buffer: 8 loads each */
	"1: lw $8,0($5)\n lw $9,4($5)\n lw $10,8($5)\n lw $11,12($5)\n"
	"   lw $12,16($5)\n lw $13,20($5)\n lw $14,24($5)\n lw $15,28($5)\n"
	"   addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global hw_chase\nhw_chase:\n"            /* a0 steps of p = *p: one DDR miss each */
	"1: lw $5,0($5)\n addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n move $2,$5\n"
	".align 6\n.global hw_wb\nhw_wb:\n"                  /* a0 lines, a1 start: one store per 64-byte line */
	"1: sw $0,0($5)\n addiu $5,$5,64\n addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".align 6\n.global hw_imiss\nhw_imiss:\n"            /* 64 KB of straight code: 1024 I-cache lines */
	".rept 16383\n nop\n.endr\n jr $31\n nop\n"
	".set pop\n");
void hw_l1load(uint32_t n, void *buf);
uint32_t hw_chase(uint32_t n, void *start);
void hw_wb(uint32_t lines, void *start);
void hw_imiss(void);

#define BIG_BYTES (4u << 20)
static uint32_t *g_big;
static uint32_t g_small[1024] __attribute__((aligned(64)));
#define UNCACHED(p) ((void *)((uintptr_t)(p) | 0x40000000u))

static void chase_build(void)
{
	const uint32_t n = BIG_BYTES / 64u;
	uint16_t *perm = (uint16_t *)malloc(n * sizeof *perm);
	if (!perm) return;
	for (uint32_t i = 0; i < n; i++) perm[i] = (uint16_t)i;
	uint32_t s = 0x2545F491u;
	for (uint32_t i = n - 1; i > 0; i--) {
		s ^= s << 13; s ^= s >> 17; s ^= s << 5;
		uint32_t j = s % i;
		uint16_t t = perm[i]; perm[i] = perm[j]; perm[j] = t;
	}
	for (uint32_t i = 0; i < n; i++) g_big[perm[i] * 16u] = (uint32_t)(uintptr_t)&g_big[perm[(i + 1) % n] * 16u];
	free(perm);
	sceKernelDcacheWritebackInvalidateAll();
}

/* the word positions in the default masks (ascending word numbers) */
#define FW_CYC 0   /* 2 */
#define FW_STALL 1 /* 4 */
#define FW_UNC 3   /* 9 */
#define FW_LOAD 4  /* 11 */
#define FW_IMISS 5 /* 13 */
#define FW_DMISS 6 /* 14 */
#define FW_WB 7    /* 15 */
#define ZW_CYC 0   /* 2 */
#define ZW_STALL 1 /* 4 */
#define ZW_IMISS 2 /* 13 */
#define ZW_DMISS 3 /* 14 */

SPROF_ZONE_DEF(z_work, "hw_workload");
SPROF_ZONE_DEF(z_alu, "hw_alu");
SPROF_ZONE_DEF(z_chase, "hw_chase");
SPROF_ZONE_DEF(z_empty, "hw_empty");
SPROF_ZONE_DEF(z_main, "hw_main_alu");

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}
static uint32_t med(uint32_t *v, uint32_t n) { qsort(v, n, sizeof *v, cmp_u32); return n ? v[n / 2] : 0; }

HwResult g_hw;

/* ------------------------------------------------------------------ H1 */
enum { W_EMPTY, W_LOAD, W_CHASE, W_UNC, W_IMISS, W_WB, W_N };
static const struct { const char *name; uint32_t expect; int fw, zw; } H1W[W_N] = {
	{ "empty",  0,       -1,       -1 },
	{ "l1load", 2000000, FW_LOAD,  -1 },
	{ "chase",  262144,  FW_DMISS, ZW_DMISS },
	{ "uncload", 262144, FW_UNC,   -1 },
	{ "imiss",  65536,   FW_IMISS, ZW_IMISS },
	{ "wb",     196352,  FW_WB,    -1 },
};

static void run_w(int w)
{
	switch (w) {
	case W_LOAD: hw_l1load(250000, g_small); break;
	case W_CHASE: g_sink += hw_chase(262144, g_big); break;
	case W_UNC: hw_l1load(32768, UNCACHED(g_small)); break;
	case W_IMISS: for (int i = 0; i < 64; i++) hw_imiss(); break;
	case W_WB: for (int i = 0; i < 3; i++) hw_wb(BIG_BYTES / 64u, g_big); break;
	default: break;
	}
}

#define H1_FRAMES 15
static void h1(void)
{
	uint32_t fr[W_N][9], zn[W_N][5], v[H1_FRAMES], f[9], z[5];
	sprof_sampler_pause(1);                      /* identity: no sampler footprint in these frames */
	for (int w = 0; w < W_N; w++) {
		static uint32_t fv[9][H1_FRAMES], zv[5][H1_FRAMES];
		uint32_t got = 0;
		for (int k = 0; k < H1_FRAMES + 2 && !g_exit; k++) {
			if (w == W_CHASE && k == 0) chase_build();
			sprof_frame_begin();
			SPROF_BEGIN(z_work);
			run_w(w);
			SPROF_END();
			sprof_frame_end();
			sprof_hw__last_frame(f);
			sprof_hw__last_zone(z);
			if (k < 2 || (f[0] & 5u)) continue;       /* two warm-up frames; invalid frames dropped */
			for (int i = 0; i < 9; i++) fv[i][got] = f[i];
			for (int i = 0; i < 5; i++) zv[i][got] = z[i];
			got++;
		}
		for (int i = 1; i < 9; i++) { memcpy(v, fv[i], got * 4); fr[w][i] = med(v, got); }
		for (int i = 1; i < 5; i++) { memcpy(v, zv[i], got * 4); zn[w][i] = med(v, got); }
		fr[w][0] = got;
		if (w == W_WB) chase_build();             /* wb overwrote the chase links */
	}
	sprof_sampler_pause(0);
	int pass = 1;
	log_printf("H1 identity (median of %d frames, minus the empty frame; sampler paused):\n", H1_FRAMES);
	for (int w = 1; w < W_N; w++) {
		int i = 1 + H1W[w].fw;
		int32_t d = (int32_t)(fr[w][i] - fr[W_EMPTY][i]);
		double r = (double)d / H1W[w].expect;
		int ok = r > 0.98 && r < 1.02;
		pass &= ok;
		log_printf("  %-8s frame word pos %d: %d for %u: x%.4f %s", H1W[w].name, H1W[w].fw, (int)d,
		           (unsigned)H1W[w].expect, r, ok ? "ok" : "FAIL");
		if (H1W[w].zw >= 0 && sprof_hw_state() == SPROF_HW_WINDOW) {
			int j = 1 + H1W[w].zw;
			int32_t dz = (int32_t)(zn[w][j] - zn[W_EMPTY][j]);
			double rz = (double)dz / H1W[w].expect;
			int okz = rz > 0.98 && rz < 1.02;
			pass &= okz;
			log_printf("; zone: %d x%.4f %s", (int)dz, rz, okz ? "ok" : "FAIL");
		}
		log_printf(" (%u frames)\n", (unsigned)fr[w][0]);
	}
	log_printf("  empty frame: cycles %u, stall %u, I-miss %u, D-miss %u\n", (unsigned)fr[W_EMPTY][1 + FW_CYC],
	           (unsigned)fr[W_EMPTY][1 + FW_STALL], (unsigned)fr[W_EMPTY][1 + FW_IMISS], (unsigned)fr[W_EMPTY][1 + FW_DMISS]);
	g_hw.h1 = pass ? 1 : -1;
	g_hw.cap_h1 = sprof_capture_save();
}

/* ------------------------------------------------------------------ H2 */
static void h2(void)
{
	static uint32_t sa[30], sc[30];
	uint32_t n = 0, z[5];
	for (int k = 0; k < 32 && !g_exit; k++) {
		sprof_frame_begin();
		SPROF_BEGIN(z_alu); spin_us(4000); SPROF_END();
		sprof_hw__last_zone(z);
		uint32_t a = z[1 + ZW_CYC] ? (uint32_t)((uint64_t)z[1 + ZW_STALL] * 10000u / z[1 + ZW_CYC]) : 0;
		SPROF_BEGIN(z_chase); g_sink += hw_chase(18000, g_big); SPROF_END();
		sprof_hw__last_zone(z);
		uint32_t c = z[1 + ZW_CYC] ? (uint32_t)((uint64_t)z[1 + ZW_STALL] * 10000u / z[1 + ZW_CYC]) : 0;
		sprof_frame_end();
		if (k < 2) continue;
		sa[n] = a; sc[n] = c; n++;
	}
	uint32_t ma = med(sa, n), mc = med(sc, n);
	int pass = n && ma < 500 && mc > 8000;
	log_printf("H2 memory-bound: stall share of the cycles, median of %u frames: ALU zone %.2f%%, chase zone %.2f%% %s "
	           "(want < 5%% and > 80%%)\n", (unsigned)n, ma / 100.0, mc / 100.0, pass ? "PASS" : "FAIL");
	g_hw.h2 = pass ? 1 : -1;
	g_hw.cap_h2 = sprof_capture_save();
}

/* ------------------------------------------------------------------ H3 */
#define H3_BLOCKS 10
#define H3_FRAMES 30
#define H3_SKIP 5
static void h3(void)
{
	static uint32_t on[H3_BLOCKS / 2 * (H3_FRAMES - H3_SKIP)], off[H3_BLOCKS / 2 * (H3_FRAMES - H3_SKIP)];
	uint32_t non = 0, noff = 0, info[12];
	for (int b = 0; b < H3_BLOCKS && !g_exit; b++) {
		int zon = b & 1;
		sprof_hw_zone_counters(zon);
		for (int k = 0; k < H3_FRAMES; k++) {
			sprof_frame_begin();
			uint32_t t0 = now_us();
			for (int i = 0; i < 400; i++) { SPROF_BEGIN(z_empty); SPROF_END(); }
			uint32_t t = now_us() - t0;
			spin_us(2000);
			sprof_frame_end();
			if (k < H3_SKIP) continue;
			if (zon) on[non++] = t; else off[noff++] = t;
		}
	}
	sprof_hw_zone_counters(1);
	sprof_hw__info(info);
	uint32_t mon = med(on, non), moff = med(off, noff);
	double diff = (double)mon - (double)moff, est = 400.0 * info[8] / 1000.0;
	int pass = est > 0 && diff > 0.8 * est && diff < 1.2 * est;
	log_printf("H3 cost of the per-zone counters: 400 empty zones, interleaved blocks: on %u us, off %u us, +%.1f us; "
	           "estimate 400 x %u ns = %.1f us: %s (want within +-20%%)\n", (unsigned)mon, (unsigned)moff, diff,
	           (unsigned)info[8], est, pass ? "PASS" : "FAIL");
	log_printf("   frame snapshot %u ns (2 per frame)\n", (unsigned)info[7]);
	g_hw.h3 = pass ? 1 : -1;
	g_hw.cap_h3 = sprof_capture_save();
}

/* ------------------------------------------------------------------ H4 */
static void h4(void)
{
	uint32_t a[12], b[12], f[9], flags_after[20];
	for (int k = 0; k < 20 && !g_exit; k++) {
		sprof_frame_begin(); SPROF_BEGIN(z_alu); spin_us(2000); SPROF_END(); sprof_frame_end();
	}
	sprof_hw__info(a);
	int rc = sprof_hw__clear_enable();
	uint32_t cyc_last = 0;
	for (int k = 0; k < 20 && !g_exit; k++) {
		sprof_frame_begin(); SPROF_BEGIN(z_alu); spin_us(2000); SPROF_END(); sprof_frame_end();
		sprof_hw__last_frame(f);
		flags_after[k] = f[0];
		cyc_last = f[1 + FW_CYC];
	}
	sprof_hw__info(b);
	uint32_t re = b[4] - a[4], inv = b[5] - a[5];
	int pass = rc == 0 && re == 1 && inv >= 1 && inv <= 2 && flags_after[19] == 0 && cyc_last > 0;
	log_printf("H4 health: enable cleared (K1-W2) rc %d; then re-enables %u, invalid frames %u, flags of the next 4 "
	           "frames %u %u %u %u, last frame cycles %u: %s (want 1 re-enable, 1-2 invalid, counting again)\n", rc,
	           (unsigned)re, (unsigned)inv, (unsigned)flags_after[0], (unsigned)flags_after[1],
	           (unsigned)flags_after[2], (unsigned)flags_after[3], (unsigned)cyc_last, pass ? "PASS" : "FAIL");
	g_hw.h4 = pass ? 1 : -1;
	g_hw.cap_h4 = sprof_capture_save();
}

/* ------------------------------------------------------------------ H7 */
static volatile int g_w_stop;
static int h7_worker(SceSize args, void *argp)
{
	(void)args; (void)argp;
	sprof_thread_register("hw_worker");
	while (!g_w_stop) {
		uint32_t t0 = now_us();
		while (now_us() - t0 < 3000) g_sink += hw_chase(2000, g_big);
		sprof_wait_begin(SPROF_WAIT_OTHER);
		sceKernelDelayThread(7000);
		sprof_wait_end();
	}
	return 0;
}

static uint32_t h7_run(uint32_t *out_n)
{
	static uint32_t v[60];
	uint32_t n = 0, z[5];
	for (int k = 0; k < 62 && !g_exit; k++) {
		sprof_frame_begin();
		SPROF_BEGIN(z_main); spin_us(12000); SPROF_END();
		sprof_hw__last_zone(z);
		sprof_frame_end();
		if (k < 2) continue;
		v[n++] = z[1 + ZW_CYC] ? (uint32_t)((uint64_t)z[1 + ZW_STALL] * 10000u / z[1 + ZW_CYC]) : 0;
	}
	*out_n = n;
	return med(v, n);
}

static void h7(void)
{
	uint32_t n1, n2;
	g_w_stop = 0;
	SceUID th = sceKernelCreateThread("hw_worker", h7_worker, 0x18, 0x4000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	uint32_t with = h7_run(&n1);
	g_w_stop = 1;
	if (th >= 0) { sceKernelWaitThreadEnd(th, NULL); sceKernelDeleteThread(th); }
	uint32_t without = h7_run(&n2);
	int pass = with > without;
	log_printf("H7 threads: main ALU zone stall share, median: with a memory-bound worker %.2f%% (%u frames), "
	           "without %.2f%% (%u frames): %s (the counters are global; the PC tool flags the zone as mixed)\n",
	           with / 100.0, (unsigned)n1, without / 100.0, (unsigned)n2, pass ? "visible" : "NOT visible");
	g_hw.h7 = pass ? 1 : -1;
	g_hw.cap_h7 = sprof_capture_save();
}

/* ------------------------------------------------------------------ entry */
void hw_tests_run(void)
{
	uint32_t info[12];
	sprof_hw__info(info);
	g_hw.state = (int)info[0];
	if (info[0] == SPROF_HW_OFF) { log_printf("H tests skipped: hardware counters off\n"); return; }
	g_big = (uint32_t *)memalign(64, BIG_BYTES);
	if (!g_big) { log_printf("H tests skipped: no 4 MB buffer\n"); return; }
	chase_build();
	h1();
	if (info[0] == SPROF_HW_WINDOW) {
		if (!g_exit) h2();
		if (!g_exit) h3();
		if (!g_exit) h4();
		if (!g_exit) h7();
	}
	sprof_hw__info(info);
	log_printf("hardware counters after the tests: state %u, re-enables %u, invalid frames %u, events %u, kernel "
	           "errors %u\n", (unsigned)info[0], (unsigned)info[4], (unsigned)info[5], (unsigned)info[6],
	           (unsigned)info[11]);
	free(g_big);
	g_big = 0;
}
