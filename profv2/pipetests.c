/*
 * pipetests.c - PROFV2 build 8: sprof2 capture version 3 against known answers. User mode only; runs after the
 * hardware-counter tests. Also exercises scenes (sprof_scene: one capture per test), run-header notes and the
 * crash-safe session log (sprof2_log.c: session.txt and WATCH.TXT next to the EBOOT).
 *
 *   G1 GEDIAG   80 full-screen sprites per frame, serial (build, GE sync, vblank). The GE time of each frame is
 *               measured (list start to GE done) and given to sprof_ge_time. Toggles: "half" (40 sprites) and
 *               "scissor1" (a 1-pixel scissor: the GE reads every vertex and command but fills almost no pixel).
 *               Pass: half saves 50% +-5 points of the GE time; scissor1's fill share >= 85%.
 *   P1, P2      a real CPU/GE pipeline: the GE draws frame N-1's list while the CPU works on frame N; then the CPU
 *               waits for that list (GE done before this frame's list is built: flagged "pipelined"), builds and
 *               starts its own, and the frame ends without a vblank wait.
 *                 P1 GE-bound:  CPU 14 ms, GE ~20 ms;  P2 CPU-bound: CPU 20 ms, GE ~14 ms.
 *               The GE time comes from a serial calibration of the same list. Known answer: frame = the longer of
 *               the two (+ the list build), CPU work = frame - GE wait = the CPU time, overlap = CPU + GE - frame =
 *               the shorter of the two. Pass (device): frame within 10% of the longer, overlap within 15% of the
 *               shorter, pipelined flag on >= 90% of the frames; the PC report must say the same.
 */
#include <pspkernel.h>
#include <pspgu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "profv2.h"
#include "sprof2/sprof2.h"

SPROF_ZONE_DEF(z_cpu, "pipe_cpu");
SPROF_ZONE_DEF(z_build, "pipe_build");
SPROF_ZONE_DEF(z_gbuild, "gediag_build");

PipeResult g_pipe;

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}
static uint32_t med(uint32_t *v, uint32_t n) { qsort(v, n, sizeof *v, cmp_u32); return n ? v[n / 2] : 0; }

/* the GE time of a list of n sprites, serial: list start to GE done, median of 9 */
static uint32_t ge_time_serial(uint32_t n, int scissor1)
{
	uint32_t v[9];
	for (int k = 0; k < 9; k++) {
		uint32_t t0 = now_us();
		gfx_build_ex(n, scissor1);
		gfx_ge_wait();
		v[k] = now_us() - t0;
	}
	return med(v, 9);
}

/* ------------------------------------------------------------------ G1 */
static volatile int g_toggle = -1;
static void apply(int flag, void *user) { (void)user; g_toggle = flag; sprof_log("G1 apply toggle %d\n", flag); }

#define G1_SPRITES 80
static void g1(void)
{
	static const char *const names[] = { "half", "scissor1" };
	static uint32_t ge[3][200];
	uint32_t nge[3] = { 0, 0, 0 };
	sprof_scene("G1-gediag");
	int r = sprof_gediag_start(names, 2, 20, 2, apply, NULL);
	uint32_t frame = 0;
	while (r == 0 && sprof_gediag_running() && !g_exit && frame < 400) {
		sprof_frame_begin();                      /* GEDIAG applies the step's toggle here */
		int t = g_toggle;
		uint32_t t0 = now_us();
		SPROF_BEGIN(z_gbuild);
		gfx_build_ex(t == 0 ? G1_SPRITES / 2 : G1_SPRITES, t == 1);
		SPROF_END();
		sprof_list_built();
		sprof_wait_begin(SPROF_WAIT_GE); gfx_ge_wait(); sprof_wait_end();
		uint32_t g = now_us() - t0;
		sprof_ge_done();
		sprof_ge_time(g, 0);
		sprof_wait_begin(SPROF_WAIT_VBLANK); gfx_vblank_wait(); sprof_wait_end();
		gfx_swap();
		sprof_frame_end();
		uint32_t in_step = frame % 20;
		if (in_step >= 3) { int k = t + 1; if (nge[k] < 200) ge[k][nge[k]++] = g; }
		frame++;
		sprof_log_tick(frame, "G1");
	}
	uint32_t base = med(ge[0], nge[0]), half = med(ge[1], nge[1]), sc = med(ge[2], nge[2]);
	double dh = base ? 100.0 * (base - (double)half) / base : 0, fill = base ? 100.0 * (base - (double)sc) / base : 0;
	int pass = r == 0 && base && dh > 45.0 && dh < 55.0 && fill >= 85.0;
	log_printf("G1 GEDIAG (%u frames, %d sprites): GE baseline %.2f ms, half %.2f ms (%.1f%% saved, want 50 +-5), "
	           "scissor1 %.2f ms (fill share %.1f%%, want >= 85): %s\n", (unsigned)frame, G1_SPRITES, base / 1000.0,
	           half / 1000.0, dh, sc / 1000.0, fill, pass ? "PASS" : "FAIL");
	sprof_log("G1 done: %s\n", pass ? "PASS" : "FAIL");
	g_pipe.g1 = pass ? 1 : -1;
}

/* ------------------------------------------------------------------ P1 / P2 */
static void pipe_run(const char *name, uint32_t cpu_us, uint32_t sprites, int *result)
{
	uint32_t ge_cal = ge_time_serial(sprites, 0);
	static uint32_t fr[120], ov[120];
	uint32_t n = 0, pipelined = 0;
	sprof_scene(name);
	gfx_build_ex(sprites, 0);                    /* frame 0's list: the GE starts on it */
	for (int k = 0; k < 125 && !g_exit; k++) {
		sprof_frame_begin();
		SPROF_BEGIN(z_cpu); spin_us(cpu_us); SPROF_END();     /* the GE draws the previous list meanwhile */
		sprof_wait_begin(SPROF_WAIT_GE); gfx_ge_wait(); sprof_wait_end();
		sprof_ge_done();                         /* the previous list is done: before this frame's list */
		SPROF_BEGIN(z_build); gfx_build_ex(sprites, 0); SPROF_END();   /* starts on the GE at once */
		sprof_list_built();
		sprof_ge_time(ge_cal, 0);
		sprof_frame_end();
		sprof_log_tick((uint32_t)k, name);
		const sprof_frame_info *L = sprof_last_frame();
		if (k < 5) continue;
		int32_t cw = (int32_t)L->frame_us - (int32_t)L->wait_us[SPROF_WAIT_GE] - (int32_t)L->wait_us[SPROF_WAIT_VBLANK];
		int32_t o = cw + (int32_t)ge_cal - (int32_t)L->frame_us;
		fr[n] = L->frame_us;
		ov[n] = o > 0 ? (uint32_t)o : 0;
		pipelined += L->ge_tail_us == 0;          /* sprof2 sets it to 0 when GE done came before the list */
		n++;
	}
	gfx_ge_wait();
	uint32_t mf = med(fr, n), mo = med(ov, n);
	uint32_t longer = cpu_us > ge_cal ? cpu_us : ge_cal, shorter = cpu_us > ge_cal ? ge_cal : cpu_us;
	int pass = n && mf > longer * 0.9 && mf < longer * 1.1 && mo > shorter * 0.85 && mo < shorter * 1.15 &&
	           pipelined * 10 >= n * 9;
	log_printf("%s: CPU %.2f ms, GE %.2f ms (serial calibration, %u sprites): frame median %.2f ms (want ~%.2f), "
	           "overlap %.2f ms (want ~%.2f), pipelined %u of %u frames: %s\n", name, cpu_us / 1000.0, ge_cal / 1000.0,
	           (unsigned)sprites, mf / 1000.0, longer / 1000.0, mo / 1000.0, shorter / 1000.0, (unsigned)pipelined,
	           (unsigned)n, pass ? "PASS" : "FAIL");
	sprof_log("%s done: %s\n", name, pass ? "PASS" : "FAIL");
	*result = pass ? 1 : -1;
}

void pipe_tests_run(void)
{
	char p1[300], p2[300];
	snprintf(p1, sizeof p1, "%ssession.txt", g_dir);
	snprintf(p2, sizeof p2, "%sWATCH.TXT", g_dir);
	sprof_log_open(p1, p2, 2000, 1000);
	sprof_log("=== PROFV2 build %d: capture version 3 tests ===\n", BUILD_NUM);
	sprof_note("bench", "PROFV2");
	sprof_note("tests", "G1 P1 P2");
	/* the GE time per sprite, for choosing P1 / P2's list sizes (~20 ms and ~14 ms) */
	uint32_t per = ge_time_serial(40, 0) / 40u;
	if (!per) per = 1;
	/* at most 200 sprites: the list buffer (gfx.c, 256 KB) holds ~600; in an emulator the GE is nearly free and the
	   division would ask for thousands (an overflow in the first PPSSPP check of build 8) */
	uint32_t s20 = 20000u / per, s14 = 14000u / per;
	if (s20 > 200) s20 = 200;
	if (s14 > 200) s14 = 200;
	log_printf("capture v3 tests: GE %u us per full-screen sprite -> P1 %u sprites, P2 %u sprites\n", (unsigned)per,
	           (unsigned)s20, (unsigned)s14);
	if (!g_exit) g1();
	if (!g_exit) pipe_run("P1-ge-bound", 14000, s20, &g_pipe.p1);
	if (!g_exit) pipe_run("P2-cpu-bound", 20000, s14, &g_pipe.p2);
	sprof_scene("after-tests");                   /* saves P2's frames */
	sprof_log("tests done\n");
	sprof_log_close();
}
