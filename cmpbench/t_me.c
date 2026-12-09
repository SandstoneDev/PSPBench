/*
 * t_me.c - T5: LZ4 decompression on the Media Engine, alone and in parallel with the main CPU.
 *
 * Only with me_on.txt next to the EBOOT, never in an emulator (PPSSPP does not emulate the ME). The ME is
 * started once (about 0.5 ms), used for all rows and parked at the end (README "Safety").
 *
 * Data: the 2.5 MB pool (all ten data sets) as 40 blocks of 64 KB, each LZ4HC 9; the same decoder
 * (lz4own.h) on both cores. Every output is checked against the pool (CRC per block).
 *   T5a CPU alone: all 40 blocks, cold cache
 *   T5b ME alone: one command with 40 jobs; the main CPU spins on the acknowledge word (uncached)
 *   T5c both: the ME takes every other block, the CPU the rest; wall time until both are done
 *   T5d split 2/3 to the CPU, 1/3 to the ME, and 1/3 / 2/3 (in case one core is slower)
 *   T5e the CPU does "game work" while the ME decodes everything: a memory-bound loop (sum of a 1 MB
 *       buffer, cached) and a compute loop (dependent adds, no memory). Reported: the work's time alone
 *       and while the ME decodes (how much the ME's DDR traffic slows the CPU), and the ME's time
 *       alone vs under each load.
 * Cache rules (MEBENCH T4): before a command the CPU writes back the input and writes back +
 * invalidates the output range; after it, it invalidates the output before reading it.
 *
 * Build 4 (builds 2 and 3 on a PSP-3008: the ME took a data bus error at the first swl of its output, every time):
 *   - probes before the rows: the ME does one kind of access (aligned sw, lw, sb, unaligned swl/swr) to a 128-byte
 *     buffer low in RAM (.bss) and high in RAM (the end of arena C, above 0x09000000), the main CPU checks the bytes;
 *     the riskiest probe (swl) runs last; a probe that faults costs one of the two approved restarts;
 *   - the ME decodes with lz4own_decode_aligned (whole aligned words only) and so does the CPU in these rows (the
 *     same code on both cores), plus one CPU row with the T1 decoder (lz4own_decode) for comparison;
 *   - the ME's input and output buffers are the lowest in the heap (arena A and B, allocated at start).
 * Build 6 (R5, owner-approved, READS ONLY): the memory-protection words 0xBC000000..0xBC000044 are logged as the main
 *   CPU reads them (kernel, k_prot) before the ME start, after the window scan and after the ME stop, and as the ME
 *   reads them (cmd_protread) as the last ME command before the stop. Everything else is build 5's.
 * Build 5 (build 4 on a PSP-3008: sw/lw at 0x092B1F40 faulted, sb and swl/swr low were fine, the decode ran):
 *   - the high probes are replaced by a window scan: lw probes at rising addresses inside our own arena (above the
 *     ME's input), stopping at the first fault - which costs one restart - to find where the ME's view of main RAM ends;
 *   - the ME decodes with the fast decoder again (DEC_FAST, the T1 decoder), and once with the aligned one;
 *   - ME rows run only if every ME buffer lies below the first address that faulted.
 */
#include <pspkernel.h>
#include <psppower.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <lz4hc.h>
#include "cmpbench.h"
#include "me_boot.h"
#include "lz4own.h"

#define POOL (D_COUNT * DATA_BYTES)
#define BLK (64u * KiB)
#define NBLK (POOL / BLK)

static MeCtl g_ctl_mem __attribute__((aligned(64)));
static MeJob g_jobs_mem[NBLK] __attribute__((aligned(64)));
static volatile MeCtl *g_ctl;
static volatile MeJob *g_jobs;
static uint8_t *g_pool, *g_cmp, *g_out;
static uint32_t g_off[NBLK + 1], g_crc[NBLK];
static uint32_t g_seq;
static uint32_t g_me_dec = DEC_FAST;   /* the ME's decoder for CMD_DECODE (build 5) */
static uint32_t g_me_limit;            /* first address the ME could not reach (window scan), 0 = none found */
char g_me_status[96] = "not run";

static void prep_out(void)
{
	sceKernelDcacheWritebackInvalidateRange(g_out, POOL);
}

/* issue a CMD_DECODE for the blocks in `list` (n of them); returns immediately */
static void me_issue(const uint32_t *list, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) {
		uint32_t b = list[i];
		g_jobs[i].src = (uint32_t)(uintptr_t)(g_cmp + g_off[b]);
		g_jobs[i].n = g_off[b + 1] - g_off[b];
		g_jobs[i].dst = (uint32_t)(uintptr_t)(g_out + b * BLK);
		g_jobs[i].cap = BLK;
		g_jobs[i].result = -999;
	}
	g_ctl->cmd = n ? CMD_DECODE : CMD_NOP;
	g_ctl->a0 = (uint32_t)(uintptr_t)g_jobs;
	g_ctl->a1 = n;
	g_ctl->a2 = g_me_dec;
	__asm__ volatile("sync" ::: "memory");
	g_ctl->seq = ++g_seq;
}
static int me_done(void) { return g_ctl->ack == g_seq; }

/* build 3: everything the main CPU can see of the ME, after a timeout or a failed probe */
static int g_restarts;
static void me_diag(const char *where)
{
	uint32_t hb0 = g_ctl->heartbeat;
	sceKernelDelayThread(10000);
	uint32_t hb1 = g_ctl->heartbeat, cause = 0, epc = 0, bva = 0;
	int exc = me_boot_exception(&cause, &epc, &bva);
	log_printf("T5 DIAG %s: seq %u ack %u cmd %u a0 %08x a1 %u | heartbeat %u->%u (%s) state %u boots %u | r0 %u r1 %u err %u | "
	           "job %u/%u src %08x n %u dst %08x cap %u table %08x first_bad %d | exception %s cause %08x epc %08x\n",
	           where, (unsigned)g_ctl->seq, (unsigned)g_ctl->ack, (unsigned)g_ctl->cmd, (unsigned)g_ctl->a0, (unsigned)g_ctl->a1,
	           (unsigned)hb0, (unsigned)hb1, hb1 != hb0 ? "alive" : "STOPPED", (unsigned)g_ctl->state, (unsigned)g_ctl->boots,
	           (unsigned)g_ctl->r0, (unsigned)g_ctl->r1, (unsigned)g_ctl->err, (unsigned)g_ctl->p_index, (unsigned)g_ctl->p_count,
	           (unsigned)g_ctl->p_src, (unsigned)g_ctl->p_n, (unsigned)g_ctl->p_dst, (unsigned)g_ctl->p_cap, (unsigned)g_ctl->p_jobs,
	           (int)g_ctl->p_bad_index, exc ? "YES" : "no", (unsigned)cause, (unsigned)epc);
	for (uint32_t i = 0; i < 4; i++)
		log_printf("T5 DIAG job[%u] as the CPU sees it: src %08x n %u dst %08x cap %u result %d\n", (unsigned)i,
		           (unsigned)g_jobs[i].src, (unsigned)g_jobs[i].n, (unsigned)g_jobs[i].dst, (unsigned)g_jobs[i].cap,
		           (int)g_jobs[i].result);
}

/* park the ME and start it again (the same writes W1-W10 as the first start), at most twice per run */
static int me_restart(void)
{
	char why[96];
	if (g_restarts >= 2) {
		log_printf("T5 no more restarts (2 done): ME parked, the remaining ME rows are skipped\n");
		me_boot_stop(20);
		return 0;
	}
	g_restarts++;
	me_boot_stop(20);
	memset((void *)g_ctl, 0, sizeof(MeCtl));
	int ok = me_boot_start(&g_ctl_mem, why, sizeof why);
	g_seq = g_ctl->seq;
	log_printf("T5 ME restart %d: %s %s\n", g_restarts, ok ? "ok" : "FAILED", why);
	return ok;
}
static int me_wait(uint32_t timeout_us)
{
	uint32_t t0 = now_us();
	while (!me_done())
		if (now_us() - t0 > timeout_us) return 0;
	return 1;
}

static int g_cpu_unaligned;   /* 1: the CPU rows use lz4own_decode (T1's decoder), 0: lz4own_decode_aligned (the ME's) */
static int cpu_decode(const uint32_t *list, uint32_t n)
{
	int bad = 0;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t b = list[i];
		int r = g_cpu_unaligned ? lz4own_decode(g_cmp + g_off[b], g_off[b + 1] - g_off[b], g_out + b * BLK, BLK)
		                        : lz4own_decode_aligned(g_cmp + g_off[b], g_off[b + 1] - g_off[b], g_out + b * BLK, BLK);
		if (r != (int)BLK) bad++;
	}
	return bad;
}

/* ------------------------------------------------------------------ build 6: R5, memory-protection words (reads) */
static uint32_t g_prot_me[32] __attribute__((aligned(64)));
static void r5_log(const char *who, const char *when, int rc, const uint32_t *w)
{
	log_printf("T5 R5 %s %s (rc %d): 00 %08x 04 %08x 08 %08x 0C %08x 10 %08x 14 %08x 18 %08x 1C %08x 20 %08x\n", who,
	           when, rc, (unsigned)w[0], (unsigned)w[1], (unsigned)w[2], (unsigned)w[3], (unsigned)w[4], (unsigned)w[5],
	           (unsigned)w[6], (unsigned)w[7], (unsigned)w[8]);
	log_printf("T5 R5 %s %s (rc %d): 24 %08x 28 %08x 2C %08x 30 %08x 34 %08x 38 %08x 3C %08x 40 %08x 44 %08x\n", who,
	           when, rc, (unsigned)w[9], (unsigned)w[10], (unsigned)w[11], (unsigned)w[12], (unsigned)w[13],
	           (unsigned)w[14], (unsigned)w[15], (unsigned)w[16], (unsigned)w[17]);
}
static void r5_main(const char *when)
{
	uint32_t w[PROT_WORDS];
	int rc = me_boot_read_prot(w);
	r5_log("main CPU", when, rc, w);
}
static void r5_me(void)
{
	if (!me_boot_running()) { log_printf("T5 R5 ME: skipped, ME not running\n"); return; }
	volatile uint32_t *out = (volatile uint32_t *)UNCACHED(g_prot_me);
	for (uint32_t i = 0; i < 32; i++) out[i] = 0xCCCCCCCCu;
	g_ctl->cmd = CMD_PROTREAD;
	g_ctl->a0 = (uint32_t)(uintptr_t)out;
	g_ctl->a1 = 0;
	__asm__ volatile("sync" ::: "memory");
	g_ctl->seq = ++g_seq;
	uint32_t t0 = now_us();
	int ok = me_wait(100000u);
	uint32_t w[PROT_WORDS];
	for (uint32_t i = 0; i < PROT_WORDS; i++) w[i] = out[i];
	if (!ok) {
		log_printf("T5 R5 ME: NO ANSWER in %u us (cccccccc = not written)\n", (unsigned)(now_us() - t0));
		me_diag("R5 ME read");
	} else if (g_ctl->err) {
		log_printf("T5 R5 ME: refused, err %u\n", (unsigned)g_ctl->err);
	}
	r5_log("ME", ok ? "before the stop" : "before the stop, FAULTED", ok ? (int)g_ctl->err : -1, w);
}

/* ------------------------------------------------------------------ build 4: access probes */
static uint8_t g_probe_low[256] __attribute__((aligned(64)));
static const char *const k_probe_name[PROBE_COUNT] = { "sw", "lw", "sb", "swl/swr" };

/* returns 1 = the ME did it and the bytes are right, 0 = wrong bytes, -1 = the ME did not answer (faulted) */
static int me_probe(const char *where, uint8_t *buf, uint32_t kind, int quiet)
{
	char name[48];
	snprintf(name, sizeof name, "probe %s %s %08x", k_probe_name[kind], where, (unsigned)(uintptr_t)buf);
	if (!me_boot_running()) { log_printf("T5 %s: skipped, ME not running\n", name); return -1; }
	/* the CPU sets the bytes, writes them to RAM and drops its lines */
	for (uint32_t i = 0; i < 128; i++) buf[i] = (uint8_t)(0x11u * (i & 15u));
	if (kind == PROBE_LW) for (uint32_t i = 0; i < 16; i++) ((uint32_t *)buf)[i] = PROBE_WORD(i) ^ 0x5A5A0000u;
	sceKernelDcacheWritebackInvalidateRange(buf, 128);
	g_ctl->cmd = CMD_PROBE;
	g_ctl->a0 = (uint32_t)(uintptr_t)buf;
	g_ctl->a1 = kind;
	__asm__ volatile("sync" ::: "memory");
	g_ctl->seq = ++g_seq;
	uint32_t t0 = now_us();
	int ok = me_wait(100000u);
	if (!ok) {
		log_printf("T5 %s: NO ANSWER in %u us\n", name, (unsigned)(now_us() - t0));
		if (!quiet) page_line(COLOR_RED, "%-38s FAULT", name);
		me_diag(name);
		me_restart();
		return -1;
	}
	sceKernelDcacheInvalidateRange(buf, 128);
	uint32_t bad = 0, expect_sum = 0;
	if (g_ctl->err) bad = 1000;
	else if (kind == PROBE_SW) { for (uint32_t i = 0; i < 16; i++) bad += ((uint32_t *)buf)[i] != PROBE_WORD(i); }
	else if (kind == PROBE_LW) { for (uint32_t i = 0; i < 16; i++) expect_sum += PROBE_WORD(i) ^ 0x5A5A0000u; bad = g_ctl->r0 != expect_sum; }
	else if (kind == PROBE_SB) { for (uint32_t i = 0; i < 64; i++) bad += buf[i] != PROBE_BYTE(i); }
	else {
		for (uint32_t i = 0; i < 15; i++) { uint32_t v; memcpy(&v, buf + 1 + 4 * i, 4); bad += v != PROBE_WORD(i); }
		bad += buf[0] != 0;                                  /* the byte before must be untouched */
	}
	log_printf("T5 %s: answered in %u us, %s (%u wrong, err %u)\n", name, (unsigned)(now_us() - t0), bad ? "WRONG" : "ok",
	           (unsigned)bad, (unsigned)g_ctl->err);
	if (!quiet) page_line(bad ? COLOR_RED : COLOR_WHITE, "%-38s %s", name, bad ? "WRONG" : "ok");
	return bad ? 0 : 1;
}

static int verify(void)
{
	int bad = 0;
	/* CPU blocks may still be dirty in the CPU cache: write back. ME blocks have no CPU lines (prep_out cleaned
	   them and the CPU never touched them): for them this is a plain invalidate, and the CRC reads RAM. */
	sceKernelDcacheWritebackInvalidateRange(g_out, POOL);
	for (uint32_t b = 0; b < NBLK; b++) if (crc32_buf(g_out + b * BLK, BLK) != g_crc[b]) bad++;
	return bad;
}

/* game work: kind 0 = memory (sum 1 MB, cached, 4 passes), 1 = compute (dependent adds) */
static uint8_t *g_work;
static volatile uint32_t g_sink;
static uint32_t game_work(int kind)
{
	uint32_t t0 = now_us(), s = 0;
	if (kind == 0) {
		const uint32_t *w = (const uint32_t *)g_work;
		for (int pass = 0; pass < 4; pass++)
			for (uint32_t i = 0; i < MiB / 4; i += 4) s += w[i] + w[i + 1] + w[i + 2] + w[i + 3];
	} else {
		uint32_t x = 1;
		for (uint32_t i = 0; i < 4000000u; i++) x = x * 3u + i;
		s = x;
	}
	g_sink += s;
	return now_us() - t0;
}

void t_me(void)
{
	if (!g_me_on) {
		log_printf("T5 skipped: no me_on.txt (or emulator)\n");
		snprintf(g_me_status, sizeof g_me_status, "off (no me_on.txt)");
		page_begin(7, "T5 Media Engine");
		page_line(COLOR_GREY, "not run: no me_on.txt next to the EBOOT (README Safety)");
		return;
	}
	/* owner's condition A: no ME start below 40 % battery without AC (the first PSP-1000 MEBENCH run powered
	   off at a low charge). Read right before the start; a missing battery counts as 0 %. */
	{
		int pct = scePowerGetBatteryLifePercent(), ac = scePowerIsPowerOnline();
		log_printf("T5 battery %d%% ac %d\n", pct, ac);
		if (ac != 1 && pct < 40) {
			log_printf("T5 REFUSED: battery %d%% without AC (needs >= 40%% or the AC adapter)\n", pct);
			snprintf(g_me_status, sizeof g_me_status, "REFUSED: battery %d%%, no AC", pct);
			page_begin(7, "T5 Media Engine");
			page_line(COLOR_RED, "not run: battery %d%% without AC (needs >= 40%% or AC)", pct);
			return;
		}
	}
	/* build 4: the ME's buffers are the LOWEST in the heap: arena A (output) and the start of B (input), both
	   allocated first at start; the raw pool (CPU only, for the CRCs) in C */
	g_out = g_arena[0];
	g_cmp = g_arena[1];
	g_pool = g_arena[2];
	g_work = (uint8_t *)xalloc(MiB);
	if (!g_pool || !g_cmp || !g_out || !g_work) goto out;
	memset(g_work, 3, MiB);
	for (int d = 0; d < D_COUNT; d++) memcpy(g_pool + d * DATA_BYTES, g_data[d].buf, DATA_BYTES);
	uint32_t o = 0;
	for (uint32_t b = 0; b < NBLK; b++) {
		status("T5 compressing block %u/%u", (unsigned)b + 1, (unsigned)NBLK);
		g_off[b] = o;
		g_crc[b] = crc32_buf(g_pool + b * BLK, BLK);
		int r = LZ4_compress_HC((const char *)g_pool + b * BLK, (char *)g_cmp + o, (int)BLK, (int)(g_arena_bytes[1] - o), 9);
		if (r <= 0) goto out;
		o += (uint32_t)r;
	}
	g_off[NBLK] = o;
	sceKernelDcacheWritebackRange(g_cmp, o);         /* the ME reads the input from RAM */

	uint32_t all[NBLK], ev[NBLK], od[NBLK], a3[NBLK], b3[NBLK], na3 = 0, nb3 = 0;
	for (uint32_t b = 0; b < NBLK; b++) {
		all[b] = b;
		if (b & 1) od[b / 2] = b; else ev[b / 2] = b;
		if (b % 3 == 2) b3[nb3++] = b; else a3[na3++] = b;
	}
	log_printf("T5 buffers: ME output %08x..%08x, ME input %08x..%08x, raw pool %08x, probe low %08x, arena C end %08x\n",
	           (unsigned)(uintptr_t)g_out, (unsigned)((uintptr_t)g_out + POOL), (unsigned)(uintptr_t)g_cmp,
	           (unsigned)((uintptr_t)g_cmp + g_off[NBLK]), (unsigned)(uintptr_t)g_pool, (unsigned)(uintptr_t)g_probe_low,
	           (unsigned)((uintptr_t)g_arena[2] + g_arena_bytes[2] - 256u));
	log_printf("T5;row;cpu_blocks;me_blocks;wall_us;cpu_us;me_us;MBps;bad\n");
	page_begin(7, "T5 LZ4 on the Media Engine, 2.5 MB in 64K blocks");
	page_line(COLOR_LIGHT, "row                 wall ms  cpu ms   me ms   MB/s");
#define ROW(name, cpu_list, ncpu, me_list, nme) do { \
	int bad_ = 0; uint32_t best_ = 0xFFFFFFFFu, cpu_ = 0, me_ = 0; \
	for (int run_ = 0; run_ < RUNS; run_++) { \
		if (nme && !me_boot_running()) { bad_ += 1000; log_printf("T5 %s skipped: ME not running\n", name); break; } \
		status("T5 %s run %d", name, run_ + 1); \
		prep_out(); dcache_flush_all(); \
		uint32_t t0_ = now_us(), tc_ = 0, tm_ = 0; \
		if (nme) me_issue(me_list, nme); \
		if (ncpu) { bad_ += cpu_decode(cpu_list, ncpu); tc_ = now_us() - t0_; } \
		if (nme) { if (!me_wait(5000000u)) { bad_ += 1000; log_printf("T5 ME TIMEOUT in %s\n", name); me_diag(name); me_restart(); break; } \
		           tm_ = now_us() - t0_; } \
		uint32_t w_ = now_us() - t0_; \
		if (nme && (g_ctl->r1 || g_ctl->err)) { bad_ += (int)g_ctl->r1 + 1; me_diag(name); } \
		bad_ += verify(); \
		if (w_ < best_) { best_ = w_; cpu_ = tc_; me_ = tm_; } \
	} \
	log_printf("T5;%s;%u;%u;%u;%u;%u;%.2f;%d\n", name, (unsigned)(ncpu), (unsigned)(nme), (unsigned)best_, (unsigned)cpu_, (unsigned)me_, \
	           mbps(POOL, best_), bad_); \
	page_line(bad_ ? COLOR_RED : COLOR_WHITE, "%-19s %7.2f %7.2f %7.2f %6.1f", name, best_ / 1000.0, cpu_ / 1000.0, me_ / 1000.0, \
	          mbps(POOL, best_)); \
} while (0)

	g_ctl = (volatile MeCtl *)UNCACHED(&g_ctl_mem);
	g_jobs = (volatile MeJob *)UNCACHED(g_jobs_mem);
	g_cpu_unaligned = 0;
	ROW("cpu, aligned dec", all, NBLK, all, 0);
	g_cpu_unaligned = 1;                   /* build 5: the fast (T1) decoder on both cores from here on */
	ROW("cpu alone, ME off", all, NBLK, all, 0);

	g_ctl = (volatile MeCtl *)UNCACHED(&g_ctl_mem);
	g_jobs = (volatile MeJob *)UNCACHED(g_jobs_mem);
	sceKernelDcacheWritebackInvalidateRange(&g_ctl_mem, sizeof g_ctl_mem);
	sceKernelDcacheWritebackInvalidateRange(g_jobs_mem, sizeof g_jobs_mem);
	memset((void *)UNCACHED(&g_ctl_mem), 0, sizeof g_ctl_mem);
	g_seq = 0;
	me_boot_power_init();
	char why[96];
	uint32_t ts = now_us();
	r5_main("before the ME start");
	status("T5 starting the Media Engine");
	if (!me_boot_start(&g_ctl_mem, why, sizeof why)) {
		log_printf("T5 ME start FAILED: %s\n", why);
		snprintf(g_me_status, sizeof g_me_status, "START FAILED: %.70s", why);
		goto out;
	}
	log_printf("T5 ME started in %u us; W4' wrote %u; scePowerLock %d\n", (unsigned)(now_us() - ts), (unsigned)me_boot_w4_value(),
	           me_boot_power_lock_rc());
	g_seq = g_ctl->seq;
	g_restarts = 0;

	/* probes before any measurement: an empty command, then a single 64 KB job (block 0) */
	{
		uint32_t t0 = now_us();
		me_issue(all, 0);
		int ok = me_wait(100000u);
		log_printf("T5 probe NOP: %s in %u us, r0 %08x (expect %08x)\n", ok ? "acknowledged" : "TIMEOUT", (unsigned)(now_us() - t0),
		           (unsigned)g_ctl->r0, (unsigned)ME_NOP_MAGIC);
		if (!ok) { me_diag("probe NOP"); me_restart(); }
		/* access probes: the safest first, swl/swr (the access that faulted in builds 2-3) last */
		me_probe("low", g_probe_low, PROBE_SW, 0);
		me_probe("low", g_probe_low, PROBE_SB, 0);
		me_probe("low", g_probe_low, PROBE_SWL, 0);
		/* window scan (build 5): lw at rising addresses, only inside our own arena and above the ME's input (B) or in
		   the raw pool (C, whose CRCs are already taken); stop at the first fault */
		static const uint32_t scan[] = { 0x08F40000u, 0x08F80000u, 0x08FC0000u, 0x08FE0000u, 0x08FF0000u, 0x08FF8000u,
		                                 0x08FFF000u, 0x08FFFF80u, 0x09000000u, 0x09000080u, 0x09001000u, 0x09010000u,
		                                 0x09020000u, 0x09080000u, 0x09100000u, 0x09200000u, 0x09300000u };
		uintptr_t in_end = ((uintptr_t)g_cmp + g_off[NBLK] + 63u) & ~(uintptr_t)63u;
		uintptr_t b_end = (uintptr_t)g_arena[1] + g_arena_bytes[1], c_lo = (uintptr_t)g_arena[2];
		uintptr_t c_end = c_lo + g_arena_bytes[2];
		uint32_t last_ok = 0, tried = 0;
		g_me_limit = 0;
		for (unsigned k = 0; k < sizeof scan / sizeof scan[0] && me_boot_running(); k++) {
			uintptr_t a = scan[k];
			int ours = (a >= in_end && a + 128u <= b_end) || (a >= c_lo && a + 128u <= c_end);
			if (!ours) { log_printf("T5 window scan %08x: not in our arena, skipped\n", (unsigned)a); continue; }
			tried++;
			int r = me_probe("scan", (uint8_t *)a, PROBE_LW, 1);
			if (r == 1) last_ok = (uint32_t)a;
			else { g_me_limit = (uint32_t)a; break; }
		}
		log_printf("T5 ME window: %u addresses tried, last ok %08x, first fault %08x%s\n", (unsigned)tried, (unsigned)last_ok,
		           (unsigned)g_me_limit, g_me_limit ? "" : " (none: every tried address was reachable)");
		page_line(g_me_limit ? COLOR_YELLOW : COLOR_WHITE, "ME window: ok %08x, fault %08x", (unsigned)last_ok, (unsigned)g_me_limit);
		r5_main("after the window scan");
		if (!me_boot_running()) me_restart();
		if (g_me_limit && ((uintptr_t)g_out + POOL > g_me_limit || in_end > g_me_limit)) {
			log_printf("T5 ME buffers reach above the window (%08x): ME rows skipped\n", (unsigned)g_me_limit);
			page_line(COLOR_RED, "ME buffers above the window: ME rows skipped");
			me_boot_stop(20);
		}
		prep_out();
		t0 = now_us();
		me_issue(all, 1);
		ok = me_wait(1000000u);
		sceKernelDcacheInvalidateRange(g_out, BLK);
		int good = ok && g_jobs[0].result == (int)BLK && crc32_buf(g_out, BLK) == g_crc[0];
		log_printf("T5 probe 1 job: %s in %u us, result %d, err %u, crc %s\n", ok ? "acknowledged" : "TIMEOUT",
		           (unsigned)(now_us() - t0), (int)g_jobs[0].result, (unsigned)g_ctl->err, good ? "ok" : "BAD");
		if (!good) { me_diag("probe 1 job"); if (!ok) me_restart(); }
		page_line(good ? COLOR_WHITE : COLOR_RED, "probe: 1 job %s", good ? "ok" : "FAILED (see log T5 DIAG)");
	}

	ROW("cpu alone, ME idle", all, NBLK, all, 0);
	ROW("me alone", all, 0, all, NBLK);
	g_me_dec = DEC_ALIGNED;
	ROW("me alone, aligned", all, 0, all, NBLK);
	g_me_dec = DEC_FAST;
	ROW("both, halves", ev, NBLK / 2, od, NBLK / 2);
	ROW("both, cpu 2/3", a3, na3, b3, nb3);
	ROW("both, me 2/3", b3, nb3, a3, na3);

	/* T5e: CPU work alone, and while the ME decodes the whole pool */
	log_printf("T5e;work;work_alone_us;work_with_me_us;slowdown_pct;me_alone_us;me_with_work_us\n");
	page_line(COLOR_LIGHT, "CPU work while ME decodes: work ms alone/with, ME ms");
	for (int kind = 0; kind < 2; kind++) {
		uint32_t alone = 0xFFFFFFFFu, with = 0xFFFFFFFFu, me_alone = 0xFFFFFFFFu, me_with = 0xFFFFFFFFu;
		for (int run = 0; run < RUNS && me_boot_running(); run++) {
			status("T5e %s run %d", kind ? "compute" : "memory", run + 1);
			uint32_t t = game_work(kind);
			if (t < alone) alone = t;
			prep_out();
			uint32_t t0 = now_us();
			me_issue(all, NBLK);
			if (!me_wait(5000000u)) { log_printf("T5e ME TIMEOUT\n"); me_diag("T5e"); me_restart(); break; }
			t = now_us() - t0;
			if (t < me_alone) me_alone = t;
			prep_out();
			t0 = now_us();
			me_issue(all, NBLK);
			uint32_t w = game_work(kind);            /* the ME decodes during this */
			if (w < with) with = w;
			if (!me_wait(5000000u)) { log_printf("T5e ME TIMEOUT\n"); me_diag("T5e"); me_restart(); break; }
			t = now_us() - t0;
			if (t < me_with) me_with = t;
		}
		if (me_with == 0xFFFFFFFFu || me_alone == 0xFFFFFFFFu) {
			log_printf("T5e;%s;FAILED (ME timeout, see T5 DIAG)\n", kind ? "compute" : "memory 1MB x4");
			page_line(COLOR_RED, "%-8s FAILED (ME timeout)", kind ? "compute" : "memory");
			continue;
		}
		log_printf("T5e;%s;%u;%u;%.1f;%u;%u\n", kind ? "compute" : "memory 1MB x4", (unsigned)alone, (unsigned)with,
		           alone ? 100.0 * ((double)with - alone) / alone : 0.0, (unsigned)me_alone, (unsigned)me_with);
		page_line(COLOR_WHITE, "%-8s work %6.2f/%6.2f (%+5.1f%%) ME %6.2f/%6.2f", kind ? "compute" : "memory", alone / 1000.0,
		          with / 1000.0, alone ? 100.0 * ((double)with - alone) / alone : 0.0, me_alone / 1000.0, me_with / 1000.0);
	}
	{
		uint32_t cause, epc, bad;
		if (me_boot_exception(&cause, &epc, &bad)) log_printf("T5 ME EXCEPTION cause %08x epc %08x badvaddr %08x\n",
		                                                     (unsigned)cause, (unsigned)epc, (unsigned)bad);
	}
	r5_me();                               /* build 6: last ME command (a fault here costs nothing measured) */
	log_printf("T5 ME stop: %s\n", me_boot_stop(100) ? "acknowledged, parked" : "no ack, parked");
	r5_main("after the ME stop");
	snprintf(g_me_status, sizeof g_me_status, "ran, ME parked");
out:
	free(g_work);
	g_pool = g_cmp = g_out = g_work = 0;
}
