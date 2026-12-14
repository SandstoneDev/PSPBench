/*
 * PROFV2 - the SandstoneProfiler v2 prototype against known truth (see profv2.h).
 *
 * Hold R at launch to keep the boot clock. A clock request that was not applied is logged and shown.
 * Writes: its own RAM, VRAM (the GE buffer and the text screen), profNNN.spr captures between scenarios,
 * profv2_log.txt once at the end, shotNNN.bmp on SELECT. Build 6 adds the K3 hardware counters (sprof2_hw.c).
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "profv2.h"
#include "sprof2/sprof2.h"

PSP_MODULE_INFO("PROFV2", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(-4096);
PSP_HEAP_THRESHOLD_SIZE_KB(4096);

char g_dir[256];
volatile int g_exit;
static volatile int g_exit_ready;
volatile uint32_t g_sink;

#define MS(x) ((uint32_t)((x) * 1000))       /* microseconds; spin_us() is calibrated at boot */
#define FRAMES 300
#define WARMUP 30
enum { SC_CPU = 0, SC_GE, SC_PRESENT, SC_PACING, SC_IO, SC_THREADS, SC_MEMIO, SC_COUNT };
static const Scenario g_sc[SC_COUNT] = {
	{ "CPU",     MS(12), MS(8), 0,      20,  0,  SPROF_VERDICT_CPU, 0, 0 },
	{ "GE",      MS(1),  MS(1), 0,      110, 0,  SPROF_VERDICT_GE, 0, 0 },
	{ "PRESENT", MS(1),  MS(1), 0,      10,  0,  SPROF_VERDICT_PRESENT, 0, 0 },
	{ "PACING",  MS(4),  MS(4), MS(14), 10,  0,  -1, 0, 0 },
	{ "IO",      MS(1),  MS(1), 0,      10,  30, -1, 0, 0 },
	{ "THREADS", MS(4),  MS(4), 0,      10,  0,  -1, 0, 1 },
	{ "MEMIO",   MS(1),  MS(1), 0,      10,  10, -1, 1, 0 },
};

typedef struct {
	int have, capture;
	uint32_t verdicts[5], vbl[5];
	uint32_t frame_p50, active_p50, prof_p50, work_p50, ge_p50, vbl_p50, io_frames_io;
	uint32_t pacing_ok;            /* PACING: frames whose vblank count matched the even/odd plan */
	uint32_t mem_ok, io_ok, io_frames, mem_frames;   /* MEMIO: frames whose counters were exact */
	uint32_t n;
} ScRes;
static ScRes g_res[SC_COUNT];
static uint32_t g_off_work_p50, g_off_frame_p50;
/* C12, build 3: interleaved A/B blocks of the CPU scenario, the sampler paused in the "off" blocks */
#define AB_BLOCKS 10
#define AB_FRAMES 30
#define AB_SKIP   5
static uint32_t g_on_work_p50, g_ab_prof_p50, g_ab_prof_hi_p50, g_ab_samples_p50, g_ab_oncpu_p50, g_ab_n;
static int g_ab_capture = -1;
static double g_mhz;
static int g_clock_ok = 1;

/* ------------------------------------------------------------------ text screen */
static void at(int x, int y, uint32_t color, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void at(int x, int y, uint32_t color, const char *fmt, ...)
{
	char b[128];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	pspDebugScreenSetXY(x, y);
	pspDebugScreenSetTextColor(color);
	pspDebugScreenPrintf("%s", b);
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

static uint32_t median(uint32_t *v, uint32_t n)
{
	if (!n) return 0;
	qsort(v, n, sizeof *v, cmp_u32);
	return v[n / 2];
}

/* ------------------------------------------------------------------ callbacks */
static volatile uint32_t g_home_back = 0xFFFFFFFFu;
static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	/* H5 (HOME): close the counter window first, whatever the main thread is doing (sprof2_hw waits for a read in
	   flight); the read-back of the bus register goes into the log by the main thread */
	uint32_t info[12];
	sprof_hw_close();
	sprof_hw__info(info);
	g_home_back = info[3];
	for (int i = 0; i < 50 && !g_exit_ready; i++) sceKernelDelayThread(20000);
	sceKernelExitGame();
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cb = sceKernelCreateCallback("profv2_exit", exit_cb, NULL);
	sceKernelRegisterExitCallback(cb);
	sceKernelSleepThreadCB();
	return 0;
}

/* ------------------------------------------------------------------ runs */
static uint32_t s_frame[FRAMES], s_work[FRAMES], s_active[FRAMES], s_prof[FRAMES], s_ge[FRAMES], s_vbl[FRAMES];

/* C12: off, on, off, on ... blocks of AB_FRAMES frames of the CPU scenario; the first AB_SKIP frames of each
 * block are dropped. Off = game_off (no profiler code) with the sampler's timer stopped; on = game_on with
 * everything. Both halves see the same drift, which build 2's two separate runs did not. */
static uint32_t s_off[FRAMES], s_offf[FRAMES], s_on[FRAMES], s_hi[FRAMES], s_smp[FRAMES], s_oncpu[FRAMES];

static void run_ab(void)
{
	uint32_t noff = 0, non = 0;
	for (int b = 0; b < AB_BLOCKS && !g_exit; b++) {
		int on = b & 1;
		at(0, 3, C_YELLOW, "C12: A/B block %d of %d (%s)...%30s", b + 1, AB_BLOCKS, on ? "profiler on" : "off", "");
		sprof_sampler_pause(!on);
		for (uint32_t f = 0; f < AB_FRAMES && !g_exit; f++) {
			uint32_t work, total;
			if (on) total = game_frame_on(&g_sc[SC_CPU], f, &work);
			else total = game_frame_off(&g_sc[SC_CPU], f, &work);
			if (f < AB_SKIP) continue;
			if (on) {
				const sprof_frame_info *L = sprof_last_frame();
				s_on[non] = work; s_prof[non] = L->prof_us; s_hi[non] = L->prof_hi_us; s_smp[non] = L->samples; s_oncpu[non] = L->samples_on_cpu;
				non++;
			} else {
				s_off[noff] = work; s_offf[noff] = total;
				noff++;
			}
			(void)total;
		}
	}
	sprof_sampler_pause(0);
	g_ab_n = non;
	g_off_work_p50 = median(s_off, noff);
	g_off_frame_p50 = median(s_offf, noff);
	g_on_work_p50 = median(s_on, non);
	g_ab_prof_p50 = median(s_prof, non);
	g_ab_prof_hi_p50 = median(s_hi, non);
	g_ab_samples_p50 = median(s_smp, non);
	g_ab_oncpu_p50 = median(s_oncpu, non);
	g_ab_capture = sprof_capture_save();
}

/* THREADS: a registered worker above the main thread */
static volatile int g_worker_stop;
static int worker_main(SceSize args, void *argp)
{
	(void)args; (void)argp;
	sprof_thread_register("worker");
	while (!g_worker_stop) {
		game_worker_busy_on(3000);
		sprof_wait_begin(SPROF_WAIT_OTHER);
		sceKernelDelayThread(7000);
		sprof_wait_end();
	}
	sprof_wait_begin(SPROF_WAIT_OTHER);   /* leaving: the preempted thread runs again */
	return 0;
}

static void run_on(int sc)
{
	const Scenario *s = &g_sc[sc];
	ScRes *r = &g_res[sc];
	memset(r, 0, sizeof *r);
	at(0, 3, C_YELLOW, "scenario %-8s with the profiler, %d frames...%20s", s->name, FRAMES, "");
	uint32_t n = 0;
	SceUID worker = -1;
	if (s->threads) {
		g_worker_stop = 0;
		worker = sceKernelCreateThread("profv2_worker", worker_main, 0x18, 0x4000, PSP_THREAD_ATTR_USER, NULL);
		if (worker >= 0) sceKernelStartThread(worker, 0, NULL);
	}
	for (uint32_t f = 0; f < FRAMES && !g_exit; f++) {
		uint32_t work;
		game_frame_on(s, f, &work);
		if (f < WARMUP) continue;
		const sprof_frame_info *L = sprof_last_frame();
		if (L->verdict >= 0 && L->verdict < 5) r->verdicts[L->verdict]++;
		r->vbl[L->vblanks < 4 ? L->vblanks : 4]++;
		if (sc == SC_PACING && L->vblanks == ((f & 1) ? 2u : 1u)) r->pacing_ok++;
		if (sc == SC_IO && L->wait_us[SPROF_WAIT_IO] && L->verdict == SPROF_VERDICT_IO) r->io_frames_io++;
		if (s->mem) {
			r->mem_frames++;
			if (L->allocs == MEM_ALLOCS && L->frees == MEM_FREES && L->alloc_bytes == MEM_BYTES) r->mem_ok++;
		}
		if (s->io_every && f % s->io_every == s->io_every - 1) {
			r->io_frames++;
			if (L->io_calls == IO_CALLS && L->io_bytes == IO_BYTES) r->io_ok++;
		}
		s_frame[n] = L->frame_us;
		s_active[n] = L->cpu_active_us;
		s_prof[n] = L->prof_us;
		s_work[n] = work;
		s_ge[n] = L->wait_us[SPROF_WAIT_GE];
		s_vbl[n] = L->wait_us[SPROF_WAIT_VBLANK];
		n++;
	}
	if (worker >= 0) {
		g_worker_stop = 1;
		sceKernelWaitThreadEnd(worker, NULL);
		sceKernelDeleteThread(worker);
	}
	if (s->mem) game_mem_release_on();
	r->n = n;
	r->frame_p50 = median(s_frame, n);
	r->active_p50 = median(s_active, n);
	r->prof_p50 = median(s_prof, n);
	r->work_p50 = median(s_work, n);
	r->ge_p50 = median(s_ge, n);
	r->vbl_p50 = median(s_vbl, n);
	r->capture = sprof_capture_save();    /* between scenarios: one open, writes, one close */
	r->have = 1;
}

/* ------------------------------------------------------------------ results */
static void results_page(const char *note)
{
	pspDebugScreenClear();
	at(0, 0, C_WHITE, "PROFV2 b%d - profiler v2 prototype", BUILD_NUM);
	at(0, 1, g_clock_ok ? C_GREY : C_RED, "clock %.1f MHz%s", g_mhz, g_clock_ok ? "" : "  CLOCK NOT APPLIED (333 asked)");
	at(0, 3, C_CYAN, "scenario  expect   verdicts b/C/G/p/IO      vbl 1/2/3+  frame  prof");
	for (int sc = 0; sc < SC_COUNT; sc++) {
		const ScRes *r = &g_res[sc];
		if (!r->have) continue;
		const Scenario *s = &g_sc[sc];
		int ok = s->expect_verdict < 0 || r->verdicts[s->expect_verdict] * 10 >= r->n * 9;
		if (sc == SC_PACING) ok = r->pacing_ok * 10 >= r->n * 9;
		if (sc == SC_IO) ok = r->io_frames_io >= 8;
		if (sc == SC_THREADS) ok = 1;                         /* judged on the PC against the run clocks */
		if (sc == SC_MEMIO) ok = r->mem_ok == r->mem_frames && r->io_ok == r->io_frames && r->mem_frames;
		at(0, 4 + sc, ok ? C_GREEN : C_YELLOW, "%-8s %-8s %3u/%3u/%3u/%3u/%3u  %3u/%3u/%3u %5.1f %5u", s->name,
		   s->expect_verdict >= 0 ? sprof_verdict_name(s->expect_verdict) : (sc == SC_PACING ? "1,2,1,2" :
		   sc == SC_IO ? "IO x9" : sc == SC_THREADS ? "on PC" : "exact"),
		   (unsigned)r->verdicts[0], (unsigned)r->verdicts[1], (unsigned)r->verdicts[2], (unsigned)r->verdicts[3],
		   (unsigned)r->verdicts[4], (unsigned)r->vbl[1], (unsigned)r->vbl[2], (unsigned)(r->vbl[3] + r->vbl[4]),
		   r->frame_p50 / 1000.0, (unsigned)r->prof_p50);
	}
	if (g_ab_n) {
		int32_t diff = (int32_t)g_on_work_p50 - (int32_t)g_off_work_p50;
		int in = diff >= (int32_t)(g_ab_prof_p50 * 8 / 10) && diff <= (int32_t)(g_ab_prof_hi_p50 * 12 / 10);
		at(0, 11, C_WHITE, "C12 A/B interleaved: off %.2f ms, on %.2f ms: +%d us", g_off_work_p50 / 1000.0,
		   g_on_work_p50 / 1000.0, (int)diff);
		at(0, 12, in ? C_GREEN : C_YELLOW, "    estimate %u..%u us (%u of %u samples on CPU)", (unsigned)g_ab_prof_p50,
		   (unsigned)g_ab_prof_hi_p50, (unsigned)g_ab_oncpu_p50, (unsigned)g_ab_samples_p50);
	}
	at(0, 14, C_GREY, "PACING ok %u of %u frames; IO frames judged IO %u (of ~9)",
	   (unsigned)g_res[SC_PACING].pacing_ok, (unsigned)g_res[SC_PACING].n, (unsigned)g_res[SC_IO].io_frames_io);
	at(0, 15, C_GREY, "captures prof%03d..prof%03d.spr; C6 on the PC:", g_res[0].capture, g_res[SC_COUNT - 1].capture);
	{
		static const char *const st[] = { "off", "window", "kernel" };
#define HW_R(x) ((x) > 0 ? "PASS" : (x) < 0 ? "FAIL" : "-")
		at(0, 18, g_hw.state ? C_WHITE : C_YELLOW, "hw counters: %s   H1 %s  H2 %s  H3 %s  H4 %s  H7 %s",
		   g_hw.state >= 0 && g_hw.state < 3 ? st[g_hw.state] : "?", HW_R(g_hw.h1), HW_R(g_hw.h2), HW_R(g_hw.h3),
		   HW_R(g_hw.h4), g_hw.h7 > 0 ? "seen" : g_hw.h7 < 0 ? "NOT seen" : "-");
		at(0, 19, C_GREY, "  details in profv2_log.txt; H5 = exit by X / HOME");
		at(0, 20, (g_pipe.g1 > 0 && g_pipe.p1 > 0 && g_pipe.p2 > 0) ? C_GREEN : C_YELLOW,
		   "capture v3: G1 GEDIAG %s  P1 pipeline GE-bound %s  P2 CPU-bound %s", HW_R(g_pipe.g1), HW_R(g_pipe.p1),
		   HW_R(g_pipe.p2));
	}
	at(0, 16, C_GREY, "  tools/sprof2.py funcs prof%03d.spr PROFV2.sym", g_res[SC_CPU].capture);
	at(0, 33, C_GREY, "SELECT shot  X exit  %s", note ? note : "");
}

static int shot_number(const char *name)
{
	if (strlen(name) != 11 || strncasecmp(name, "shot", 4) != 0 || strcasecmp(name + 7, ".bmp") != 0) return -1;
	return (name[4] - '0') * 100 + (name[5] - '0') * 10 + (name[6] - '0');
}

static void put_u32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static int screenshot(void)
{
	enum { HDR = 54, PIX = SCR_W * 3 * SCR_H };
	static SceIoDirent e;
	char dir[256], path[300];
	snprintf(dir, sizeof dir, "%s", g_dir);
	size_t len = strlen(dir);
	if (len > 1 && dir[len - 1] == '/') dir[--len] = 0;
	int next = 0;
	SceUID d = sceIoDopen(dir);
	if (d < 0) return -1;
	for (;;) {
		memset(&e, 0, sizeof e);
		if (sceIoDread(d, &e) <= 0) break;
		int n = shot_number(e.d_name);
		if (n >= next) next = n + 1;
	}
	sceIoDclose(d);
	snprintf(path, sizeof path, "%s/shot%03d.bmp", dir, next);
	unsigned char *bmp = (unsigned char *)malloc(HDR + PIX);
	if (!bmp) return -1;
	memset(bmp, 0, HDR);
	bmp[0] = 'B'; bmp[1] = 'M';
	put_u32(bmp + 2, HDR + PIX); put_u32(bmp + 10, HDR); put_u32(bmp + 14, 40);
	put_u32(bmp + 18, SCR_W); put_u32(bmp + 22, SCR_H);
	bmp[26] = 1; bmp[28] = 24;
	put_u32(bmp + 34, PIX);
	volatile uint32_t *fb = (volatile uint32_t *)(VRAM_UNCACHED + FB1_OFS);
	unsigned char *p = bmp + HDR;
	for (int y = SCR_H - 1; y >= 0; y--)
		for (int x = 0; x < SCR_W; x++) {
			uint32_t c = fb[y * BUF_W + x];
			*p++ = (unsigned char)(c >> 16); *p++ = (unsigned char)(c >> 8); *p++ = (unsigned char)c;
		}
	SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_EXCL, 0777);
	int w = fd < 0 ? -1 : sceIoWrite(fd, bmp, HDR + PIX);
	if (fd >= 0) sceIoClose(fd);
	free(bmp);
	return w == HDR + PIX ? next : -1;
}

static void log_results(void)
{
	log_printf("--- PROFV2 results (clock %.1f MHz%s) ---\n", g_mhz, g_clock_ok ? "" : ", CLOCK NOT APPLIED");
	for (int sc = 0; sc < SC_COUNT; sc++) {
		const ScRes *r = &g_res[sc];
		if (!r->have) continue;
		log_printf("%-8s n %u capture prof%03d.spr; verdicts balanced %u CPU %u GE %u present %u IO %u; vblanks 1:%u 2:%u "
		           "3+:%u; median frame %.2f ms, CPU active %.2f, work %.2f, GE wait %.2f, vblank wait %.2f, profiler %u us\n",
		           g_sc[sc].name, (unsigned)r->n, r->capture, (unsigned)r->verdicts[0], (unsigned)r->verdicts[1],
		           (unsigned)r->verdicts[2], (unsigned)r->verdicts[3], (unsigned)r->verdicts[4], (unsigned)r->vbl[1],
		           (unsigned)r->vbl[2], (unsigned)(r->vbl[3] + r->vbl[4]), r->frame_p50 / 1000.0, r->active_p50 / 1000.0,
		           r->work_p50 / 1000.0, r->ge_p50 / 1000.0, r->vbl_p50 / 1000.0, (unsigned)r->prof_p50);
	}
	log_printf("C8 PACING: %u of %u frames had the planned vblank count (1 even, 2 odd)\n",
	           (unsigned)g_res[SC_PACING].pacing_ok, (unsigned)g_res[SC_PACING].n);
	log_printf("C8 IO: %u frames with an IO wait judged IO (9 or 10 expected)\n", (unsigned)g_res[SC_IO].io_frames_io);
	log_printf("C9 in the prototype, MEMIO: %u of %u frames with exactly %d allocs, %d frees, %u bytes\n",
	           (unsigned)g_res[SC_MEMIO].mem_ok, (unsigned)g_res[SC_MEMIO].mem_frames, MEM_ALLOCS, MEM_FREES, MEM_BYTES);
	log_printf("C10 in the prototype: MEMIO %u of %u read frames with exactly %u I/O calls and %u bytes; IO scenario %u of %u\n",
	           (unsigned)g_res[SC_MEMIO].io_ok, (unsigned)g_res[SC_MEMIO].io_frames, IO_CALLS, IO_BYTES,
	           (unsigned)g_res[SC_IO].io_ok, (unsigned)g_res[SC_IO].io_frames);
	log_printf("THREADS: sampled shares against run clocks on the PC: python tools/sprof2.py summary prof%03d.spr\n",
	           g_res[SC_THREADS].capture);
	log_printf("C12 interleaved A/B, CPU scenario work (frame minus GE and vblank waits), %d blocks of %d frames, first "
	           "%d of each dropped: off %.3f ms (frame %.2f), on %.3f ms: +%d us; profiler's own estimate %u us (sampler "
	           "at its register-only floor) .. %u us (at the memory-workload cost), %u samples per frame of which %u on "
	           "CPU (only these count, build 4); on-blocks capture prof%03d.spr; PASS if the A/B lies in [0.8 x low, "
	           "1.2 x high]: %s\n", AB_BLOCKS, AB_FRAMES, AB_SKIP, g_off_work_p50 / 1000.0,
	           g_off_frame_p50 / 1000.0, g_on_work_p50 / 1000.0, (int)((int32_t)g_on_work_p50 - (int32_t)g_off_work_p50),
	           (unsigned)g_ab_prof_p50, (unsigned)g_ab_prof_hi_p50, (unsigned)g_ab_samples_p50, (unsigned)g_ab_oncpu_p50,
	           g_ab_capture,
	           ((int32_t)g_on_work_p50 - (int32_t)g_off_work_p50) >= (int32_t)(g_ab_prof_p50 * 8 / 10) &&
	           ((int32_t)g_on_work_p50 - (int32_t)g_off_work_p50) <= (int32_t)(g_ab_prof_hi_p50 * 12 / 10) ? "PASS" : "FAIL");
	log_printf("C12 (build 2 method, for comparison) CPU scenario run: work %.3f ms, estimate %u us\n",
	           g_res[SC_CPU].work_p50 / 1000.0, (unsigned)g_res[SC_CPU].prof_p50);
	log_printf("C6: on the PC, python tools/sprof2.py funcs prof%03d.spr PROFV2.sym, and summary for the zone self "
	           "times of physics and ai\n", g_res[SC_CPU].capture);
}

int main(int argc, char **argv)
{
	SceUID th = sceKernelCreateThread("profv2_cb", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	gfx_init();
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + FB1_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + FB1_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
	                      PSP_DISPLAY_SETBUF_NEXTFRAME);
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	uint32_t held = pad.Buttons;
#ifdef PROFV2_SMOKE
	held = 0;
#endif
	if (argc > 0 && argv[0]) {
		strncpy(g_dir, argv[0], sizeof g_dir - 1);
		char *sl = strrchr(g_dir, '/');
		if (sl) sl[1] = 0; else g_dir[0] = 0;
	}
	if (!g_dir[0]) strcpy(g_dir, "ms0:/PSP/GAME/PROFV2/");
	log_init(g_dir);

	at(0, 0, C_WHITE, "PROFV2 b%d - profiler v2 prototype", BUILD_NUM);
	at(0, 1, C_GREY, "Counters through the K3 window. About 2 minutes. Do not sleep.");
	int rc = 0;
	if (!(held & PSP_CTRL_RTRIGGER)) rc = scePowerSetClockFrequency(333, 333, 166);
	sceKernelDelayThread(200000);
	g_mhz = cpu_mhz_windowed();
	if (!(held & PSP_CTRL_RTRIGGER) && (g_mhz < 333 * 0.97 || g_mhz > 333 * 1.03)) g_clock_ok = 0;
	log_printf("=== PROFV2 build %d ===\n", BUILD_NUM);
#ifdef PROFV2_SMOKE
	log_printf("SMOKE BUILD (emulator only): the results page is saved, then exit - numbers are NOT real\n");
#endif
	double arg_per_us = spin_calibrate();
	log_printf("clock: rc 0x%08X, measured %.1f MHz (windowed), getters %d/%d%s; spin calibrated: %.1f cycle-args "
	           "per us (%.2f cycles per spin iteration)\n", (unsigned)rc, g_mhz, scePowerGetCpuClockFrequencyInt(),
	           scePowerGetBusClockFrequencyInt(), g_clock_ok ? "" : " - CLOCK NOT APPLIED", arg_per_us,
	           arg_per_us > 0 ? g_mhz * 11.0 / arg_per_us : 0);

	char capdir[256];
	snprintf(capdir, sizeof capdir, "%s", g_dir);
	size_t len = strlen(capdir);
	if (len > 1 && capdir[len - 1] == '/') capdir[len - 1] = 0;
	sprof_config cfg;
	sprof_default_config(&cfg);
	cfg.capture_dir = capdir;
	cfg.build = BUILD_NUM;
	cfg.sampler_hz = 1000;
	cfg.sample_kb = 512;
	int irc = sprof_init(&cfg);
	log_printf("sprof_init rc %d\n", irc);
	{
		/* build 6: the hardware counters through the K3 window (build 7: the kernel-snapshot fallback and its
		   test H6 are gone) */
		sprof_hw_config hc;
		sprof_hw_default_config(&hc);
		int hs = sprof_hw_attach(&hc);
		uint32_t info[12];
		sprof_hw__info(info);
		log_printf("sprof_hw: %s, state %d (0 off, 1 window, 2 kernel); bus register 0x%08X, enable original 0x%08X; "
		           "frame snapshot %u ns, zone +%u ns, kernel snapshot %u ns; %u calibration samples\n",
		           "attach", hs, (unsigned)info[1],
		           (unsigned)info[2], (unsigned)info[7], (unsigned)info[8], (unsigned)info[9], (unsigned)info[10]);
		log_flush();
	}
#ifndef PROFV2_QUICK                         /* PROFV2_QUICK: the capture-v3 tests only (emulator debugging) */
	for (int sc = 0; sc < SC_COUNT && !g_exit; sc++) run_on(sc);
	if (!g_exit) run_ab();
	if (!g_exit) hw_tests_run();
#endif
	if (!g_exit) pipe_tests_run();
	log_flush();
	sprof_shutdown();
	{
		uint32_t info[12];
		sprof_hw__info(info);
		if (g_exit && g_home_back != 0xFFFFFFFFu)
			log_printf("H5 HOME: the exit callback closed the window; bus register read back 0x%08X %s\n",
			           (unsigned)g_home_back, g_home_back == 0 ? "PASS" : (g_home_back == 0x7FFFFFFFu ? "(was not open)" : "FAIL"));
		else
			log_printf("H5 X: sprof_shutdown closed the window; bus register read back 0x%08X %s\n", (unsigned)info[3],
			           info[3] == 0 ? "PASS" : (info[3] == 0x7FFFFFFFu ? "(was not open)" : "FAIL"));
	}
	log_results();

	int w = log_flush();
	char note[48];
	snprintf(note, sizeof note, "log %s", w >= 0 ? "written" : "write FAILED");
	results_page(note);
#ifdef PROFV2_SMOKE
	screenshot();
#else
	uint32_t old = 0xFFFFFFFFu;
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);
		uint32_t pressed = pad.Buttons & ~old;
		old = pad.Buttons;
		if ((pressed & PSP_CTRL_CROSS) || g_exit) break;
		if (pressed & PSP_CTRL_SELECT) {
			results_page(NULL);
			int n = screenshot();
			snprintf(note, sizeof note, n >= 0 ? "saved shot%03d.bmp" : "screenshot FAILED", n);
			results_page(note);
		}
		scePowerTick(0);
	}
#endif
	log_printf("exit (%s)\n\n", g_exit ? "HOME" : "X");
	log_flush();
	g_exit_ready = 1;
	sceKernelExitGame();
	return 0;
}
