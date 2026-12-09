/*
 * PROFGE - hardware validation of gesamp's pass replay (SandstonePSPTools profiler/gesamp.h,
 * gesamp_request_pass_replay). Tests G1-G3 of SandstonePSPTools docs/PROFILER_V2_RESEARCH.md
 * section 11.
 *
 *   G1  per-pass GE time. A frame of 3 passes: fill-bound quads (with the clear), small strips,
 *       sprites; each pass starts with sceGuSignal(CONTINUE, 0x7000 + pass), as sprof marks them.
 *       truth  = each pass baked alone into a CALL list and timed saturated: (T(21 calls) - T(1)) / 20
 *       replay = gesamp's prefix replay (pass_ms)
 *       signal = SIGNAL-to-SIGNAL (FINISH for the last pass) callback times, sprof's method today
 *       Four frames: built fast (the GE command reader runs ahead), CPU-starved (20 us per draw),
 *       passes as CALLs plus a non-pass SIGNAL (filtered out), and the frame split over two lists.
 *   G2  vertex/fill split. Every probe also replays with a 1x1 scissor (GESAMP_PASS_FILL).
 *       truth  = the baked pass timed saturated under sceGuScissor(0, 0, 1, 1) ("vbake")
 *       geb    = vertices x 30.56 ns (GEBENCH test A at 333/166: 2 px triangles, all culled,
 *                32.72 Mvert/s), for the strip passes
 *       Frames: the G1 frame (fill / vertex / mixed passes), VB = 4 x 64 strips (vertex-bound,
 *       GEBENCH B geometry), J16 = 4 x a 128 px-triangle carpet (fill-bound, GEBENCH J16 cells).
 *   G3  safety. 1000 pass replays (reps 1, FILL) over all six frames, including CALL lists, a
 *       frame of two lists, a frame without markers and a non-pass signal. Each: status ok, the
 *       patched words read back, the image (sampled checksum of the render target) the same
 *       before and after the probe, the GE context (sceGeSaveContext) the same before and after.
 *       A watchdog thread writes the log if the main thread stops for 5 s (a replay that hangs).
 *
 * USER MODE ONLY. The only "writes" outside this program's memory are GE commands.
 * The log is written ONCE at the end: <EBOOT dir>/profge_log.txt (append). SELECT saves
 * shotNNN.bmp next to the EBOOT. START = run again. HOME = quit.
 *
 * PPSSPP only shows that this runs (no crash, statuses ok): its GE times are not real.
 * Only numbers from a real PSP count.
 *
 * Build 2 (build 1 powered the PSP-1000 off during its run, no log on the card):
 *  - a crash-safe trail: profge_trail.txt gets one line (open, append, close) at every stage,
 *    before every G1/G2 frame and its probe, before every G3 iteration, on page switches. The
 *    last line on the card names the step that was running;
 *  - test groups can be run alone: hold TRIANGLE (G1), CIRCLE (G2), CROSS (G3) during the
 *    3 s prompt at start (any combination; none = all). SQUARE adds a trail line before every
 *    GE replay inside gesamp (gesamp_set_trace);
 *  - G1 probes run without the fill split, G2 probes with it, so the in-place cut and the
 *    scissor patching are tested apart;
 *  - the watchdog's stack was 4 KB while pspDebugScreenPrintf alone puts 2 KB on it: now
 *    16 KB. On a hang it writes the trail, the log, then tries sceGeBreak;
 *  - HOME stops gesamp's thread before sceKernelExitGame;
 *  - gesamp: the D-cache lines of its own small lists (prologue, empty list) are written back
 *    and invalidated before their uncached writes.
 *
 * Build 3 (b2 on a PSP-1000: every case passed except F3c, CALLed passes plus a non-pass SIGNAL
 * right before the second marker, where the cuts at markers 1 and 2 were ignored, and one G3
 * probe of F3c left a word unrestored and the image changed):
 *  - gesamp turns every SIGNAL + END into NOP NOP for the replays (they run without callbacks)
 *    and puts them back afterwards; it checks the GE is idle after every replay, resets the
 *    queue with sceGeBreak if it is still busy 100 ms later (status "runaway"), and restores
 *    every word with read-back and up to 3 tries;
 *  - two more frames tell the two suspects apart: F3k = passes as CALLs, no extra signal;
 *    F3a = passes drawn directly, an extra signal right before the second marker;
 *  - G4 (opt-in, L at the prompt, research): pass replays that KEEP the signals (b2's way) on
 *    F3, F3c, F3k and F3a, to see which shape breaks the cut on hardware. It may misbehave by
 *    design; gesamp's runaway guard is on;
 *  - three pages: G1 per pass; G1 frames + G3 + G4; G2.
 *
 * Build 4 (b3 on a PSP-1000: everything passed, and G4 too, so b2's F3c failure did not
 * reproduce with the signals kept). The one layout difference found: b2's frame_list started
 * 48 bytes into a 64-byte cache line (0x088FCFB0), b3's on a line boundary (0x088FE840). F3c's
 * top-level list is a few dozen words (CALLs and signals), so all its markers sit in its first
 * cache lines; F3's markers are deep in a long list.
 *  - G5 (opt-in, SELECT at the prompt, research): F3, F3c, F3k, F3a drawn into a 64-byte-aligned
 *    buffer at start offsets 0, 16, 32 and 48 bytes (the CALLed pass lists re-baked at the same
 *    offset; b2 had both at +48), each replayed with the signals neutralized
 *    (the default) and kept (b2's way). Shows whether the alignment brings b2's failure back,
 *    and whether the default method holds at every alignment;
 *  - the log gives the address of every list buffer.
 *
 * Build 5 (b4 on a PSP-3008: G1-G3 all pass, but in G5 F3c/F3k at offset 0, frame list and
 * CALLed lists both on a 64-byte boundary, every replay ran almost nothing - the whole-frame
 * one too, signals kept or not - while the frame itself drew normally; F3/F3a fine everywhere):
 *  - G5 becomes a diagnosis of that: F3k with the frame-list offset x the CALL-list offset
 *    (0/16/32/48 each). In every cell: the pass probe, the same with GESAMP_PASS_FLUSH (an
 *    untimed CALL/RET list before every replay), gesamp's frame replay, and two replays by PROFGE
 *    itself without gesamp; after each one the time and the GE command shadows (last CALL, JUMP,
 *    BASE, VADDR, PRIM) go to the log. Page 4 shows the 16 cells.
 *
 * Build 6 (b5 on a PSP-3008: the frame-list offset decided - at +0 every in-place pass replay ran
 * nothing, at +48 the cuts were ignored - while gesamp's frame replay and PROFGE's own replays
 * of the same lists were fine; b5's own frame_list sat at +0, so G1/G2 failed widely and G3
 * counted 1000 empty replays as ok):
 *  - gesamp replays fresh COPIES of the lists (cuts and signal NOPs in the copy, JUMPs moved),
 *    never the patched originals;
 *  - G3 also fails a probe whose whole-frame replay is under 90% of the frame's truth (empty or
 *    cut short); over 110% is counted as "slow" only (one rep: an interrupted replay);
 *  - G5 compares copies, copies at one fixed address and the old in-place way for F3k, F3a and
 *    VB with the frame list at +0/+16/+32/+48.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspiofilemgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "gesamp.h"

#define BUILD_NUM 6
#define TRAIL_FILE "profge_trail.txt"
#define LOG_FILE "profge_log.txt"

PSP_MODULE_INFO("PROFGE", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(4096);

#ifdef PROFGE_SMOKE
#define G1_FRAMES 6
#define G3_PROBES 24
#else
#define G1_FRAMES 30
#define G3_PROBES 1000
#endif

/* ------------------------------------------------------------------ VRAM map */
#define VRAM_UNCACHED 0x44000000u
#define FB0_OFS   0x000000u   /* render target 5650 (never displayed) */
#define FB1_OFS   0x088000u   /* text screen 8888 */
#define ZB_OFS    0x110000u
#define MESH_OFS  0x155000u   /* small strips: 64 x 242 verts x 6 B = 92928 B */
#define J16_OFS   0x16C000u   /* 128 px carpet: 17 x 62 verts x 6 B = 6324 B */
#define SPR_OFS   0x16E000u   /* sprites: 256 x 2 verts x 6 B = 3072 B */
#define BIG_OFS   0x1F8000u   /* big quads: 16 x 4 verts x 6 B */
#define SCR_W 480
#define SCR_H 272
#define BUF_W 512

#define VT6   (GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define VT6_2D (GU_VERTEX_16BIT | GU_TRANSFORM_2D)
#define SMALL_STRIPS 64
#define SMALL_VPS 242          /* 120 cells of 2 px -> 240 triangles of 2 px (GEBENCH B) */
#define BIG_N 16               /* 240 x 136 px quads: 4 screens */
#define J16_ROWS 17
#define J16_VPS 62             /* 30 cells of 16 px -> 60 triangles of 128 px */
#define SPR_N 256              /* 24 x 24 px sprites, through mode */
#define GEB_A_NS 30.56f        /* GEBENCH A at 333/166: 32.72 Mvert/s */

#define PASS_ID0 0x7000

static unsigned char *const g_small = (unsigned char *)(VRAM_UNCACHED + MESH_OFS);
static unsigned char *const g_j16 = (unsigned char *)(VRAM_UNCACHED + J16_OFS);
static unsigned char *const g_spr = (unsigned char *)(VRAM_UNCACHED + SPR_OFS);
static unsigned char *const g_big = (unsigned char *)(VRAM_UNCACHED + BIG_OFS);

static unsigned int __attribute__((aligned(16))) setup_list[4096];
static unsigned int __attribute__((aligned(16))) frame_list[32768];
/* G5: a 64-byte-aligned buffer; the frame's main list starts at g_fbuf (offset 0/16/32/48 bytes) */
static unsigned int __attribute__((aligned(64))) align_list[16384 + 16];
static unsigned int *g_fbuf = frame_list;
static unsigned int __attribute__((aligned(16))) frame_list2[32768];
static unsigned int __attribute__((aligned(16))) time_list[4096];

static inline unsigned now_us(void) { return sceKernelGetSystemTimeLow(); }

/* ------------------------------------------------------------------ log (RAM, one write at the end) */
#define LOG_BYTES (96 * 1024)
static char g_log[LOG_BYTES];
static unsigned g_log_len, g_log_dropped;
static char g_dir[192] = ".";   /* the EBOOT's folder: log + screenshots */

static void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void log_printf(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if (n >= (int)sizeof line) n = sizeof line - 1;
	if (g_log_len + (unsigned)n > LOG_BYTES) { g_log_dropped++; return; }
	memcpy(g_log + g_log_len, line, (size_t)n);
	g_log_len += (unsigned)n;
}

static volatile int g_log_lock;
static int log_flush(void)
{
	char path[224];
	SceUID fd;
	int w;
	if (g_log_lock) return -1;
	g_log_lock = 1;
	if (g_log_dropped) {
		char note[80];
		const int n = snprintf(note, sizeof note, "(log: %u lines dropped)\n", g_log_dropped);
		if (n > 0 && g_log_len + (unsigned)n <= LOG_BYTES) { memcpy(g_log + g_log_len, note, (size_t)n); g_log_len += (unsigned)n; }
		g_log_dropped = 0;
	}
	if (!g_log_len) { g_log_lock = 0; return 0; }
	snprintf(path, sizeof path, "%s/%s", g_dir, LOG_FILE);
	fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
	if (fd < 0) { g_log_lock = 0; return fd; }
	w = sceIoWrite(fd, g_log, g_log_len);
	sceIoClose(fd);
	if (w == (int)g_log_len) g_log_len = 0;
	g_log_lock = 0;
	return w;
}

/* ------------------------------------------------------------------ exit, callbacks, watchdog */
static volatile int g_exit = 0;
static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	gesamp_stop();   /* never leave the GE polling thread running into the exit */
	sceKernelExitGame();
	return 0;
}
static int cb_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cbid = sceKernelCreateCallback("exit_cb", exit_cb, NULL);
	sceKernelRegisterExitCallback(cbid);
	sceKernelSleepThreadCB();
	return 0;
}

#define SIG_MAX 16
static volatile unsigned g_fin_t, g_fin_n;
static volatile unsigned g_sig_t[SIG_MAX], g_sig_id[SIG_MAX], g_sig_n;
static void cb_finish(int id)
{
	(void)id;
	g_fin_t = now_us();
	g_fin_n = g_fin_n + 1;
	gesamp_note_finish();
}
static void cb_signal(int id)
{
	const unsigned n = g_sig_n;
	if (n < SIG_MAX) { g_sig_t[n] = now_us(); g_sig_id[n] = (unsigned)id & 0xFFFFu; }
	g_sig_n = n + 1;
	gesamp_note_signal(id);
}

static volatile unsigned g_beat;        /* main thread heartbeat (us) */
static volatile int g_running;          /* 1 while the tests run */
static const char *volatile g_where = "start";
static volatile unsigned g_where_n;
static volatile int g_hang_logged;

static void beat(const char *where, unsigned n) { g_where = where; g_where_n = n; g_beat = now_us(); }

/* Crash-safe trail: one line, open + append + close, so it is on the card even if the
 * console dies right after. ~15-18 ms per line (MSBENCH): never inside a GE measurement. */
static unsigned g_t_boot;
static int g_verbose;           /* SQUARE held: a line before every GE replay inside gesamp */
static void crumb(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void crumb(const char *fmt, ...)
{
	char line[200], path[224];
	va_list ap;
	int n, m;
	SceUID fd;
	n = snprintf(line, sizeof line, "%7u ", (now_us() - g_t_boot) / 1000u);
	if (n < 0) return;
	va_start(ap, fmt);
	m = vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
	va_end(ap);
	if (m < 0) m = 0;
	n += m;
	if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
	line[n++] = '\n';
	snprintf(path, sizeof path, "%s/%s", g_dir, TRAIL_FILE);
	fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
	if (fd >= 0) {
		sceIoWrite(fd, line, (SceSize)n);
		sceIoClose(fd);
	}
	g_beat = now_us();
}

static void trace_cb(const char *what, unsigned a, unsigned b)
{
	crumb("    gesamp %s 0x%X 0x%X", what, a, b);
}

static int watchdog_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	for (;;) {
		sceKernelDelayThread(500000);
		if (g_running && !g_hang_logged && now_us() - g_beat > 5000000u) {
			const int ge = sceGeDrawSync(1);
			g_hang_logged = 1;
			crumb("!!! HANG: main thread silent 5 s in %s #%u, GE state %d", g_where, g_where_n, ge);
			log_printf("!!! HANG: main thread silent for 5 s in %s #%u (GE state %d)\n", g_where, g_where_n, ge);
			log_flush();
			if (ge != 0) {
				PspGeBreakParam bp;
				int rc;
				memset(&bp, 0, sizeof(bp));
				rc = sceGeBreak(1, &bp);   /* 1 = reset the queue: unblock the main thread's sync */
				crumb("!!! sceGeBreak(1) = 0x%08X, GE state now %d", (unsigned)rc, sceGeDrawSync(1));
			}
			pspDebugScreenSetXY(0, 32);
			pspDebugScreenSetTextColor(0xFF4040FF);
			pspDebugScreenPrintf("HANG in %s #%u - trail and log written\n", g_where, g_where_n);
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ meshes */
static short s16x(float px) { int v = (int)((px / (SCR_W * 0.5f) - 1.0f) * 32768.0f); return (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
static short s16y(float py) { int v = (int)((1.0f - py / (SCR_H * 0.5f)) * 32768.0f); return (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
static void put6(unsigned char *p, float x, float y) { short *s = (short *)p; s[0] = s16x(x); s[1] = s16y(y); s[2] = 0; }
static void put6s(unsigned char *p, int x, int y) { short *s = (short *)p; s[0] = (short)x; s[1] = (short)y; s[2] = 0; }

static void gen_meshes(void)
{
	int r, i;
	unsigned char *p = g_small;
	for (r = 0; r < SMALL_STRIPS; ++r) {              /* GEBENCH B: 2 px cells */
		const float yt = (float)(8 + r * 2), yb = yt + 2.0f;
		for (i = 0; i <= 120; ++i) {
			const float x = (float)(8 + i * 2);
			put6(p, x, yt); p += 6;
			put6(p, x, yb); p += 6;
		}
	}
	p = g_j16;
	for (r = 0; r < J16_ROWS; ++r) {                  /* GEBENCH J16: 16 px cells */
		const float yt = (float)(r * 16), yb = yt + 16.0f;
		for (i = 0; i <= 30; ++i) {
			const float x = (float)(i * 16);
			put6(p, x, yt); p += 6;
			put6(p, x, yb); p += 6;
		}
	}
	p = g_spr;
	for (i = 0; i < SPR_N; ++i) {                     /* through-mode sprites, screen pixels */
		const int x = (i % 20) * 24, y = (i / 20) * 20;
		put6s(p, x, y); p += 6;
		put6s(p, x + 24, y + 24); p += 6;
	}
	p = g_big;
	for (i = 0; i < BIG_N; ++i) {                     /* 240 x 136 px quads, 4 layers of the screen */
		const float x0 = (float)((i & 1) * 240), y0 = (float)(((i >> 1) & 1) * 136);
		put6(p, x0, y0); p += 6;
		put6(p, x0, y0 + 136); p += 6;
		put6(p, x0 + 240, y0); p += 6;
		put6(p, x0 + 240, y0 + 136); p += 6;
	}
	sceKernelDcacheWritebackAll();
}

/* ------------------------------------------------------------------ passes */
enum { PK_FILL = 0, PK_STRIPS, PK_SPRITES, PK_CLEAR, PK_VB, PK_J16, PK_COUNT };
static const char *const g_pk_name[PK_COUNT] = { "fill", "strips", "sprites", "clear", "vb", "j16" };
static const unsigned g_pk_verts[PK_COUNT] = {
	2 + BIG_N * 4, SMALL_STRIPS * SMALL_VPS, SPR_N * 2, 2, 4 * SMALL_STRIPS * SMALL_VPS, 4 * J16_ROWS * J16_VPS
};
static const int g_pk_geb[PK_COUNT] = { 0, 1, 0, 0, 1, 1 };   /* compare with GEBENCH's per-vertex rate */

static unsigned g_spin;   /* us of CPU work after each draw (starved frames) */
static void spin_us(unsigned us)
{
	const unsigned t0 = now_us();
	while (now_us() - t0 < us) { }
}
static void after_draw(void) { if (g_spin) spin_us(g_spin); }

static void draw_pass(int pk)
{
	int i, k;
	switch (pk) {
	case PK_FILL:
		sceGuColor(0xFF2060FF);
		sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
		for (i = 0; i < BIG_N; ++i) {
			sceGuDrawArray(GU_TRIANGLE_STRIP, VT6, 4, 0, g_big + (unsigned)i * 4 * 6);
			after_draw();
		}
		break;
	case PK_STRIPS:
		sceGuColor(0xFF20C020);
		for (i = 0; i < SMALL_STRIPS; ++i) {
			sceGuDrawArray(GU_TRIANGLE_STRIP, VT6, SMALL_VPS, 0, g_small + (unsigned)i * SMALL_VPS * 6);
			after_draw();
		}
		break;
	case PK_SPRITES:
		sceGuColor(0xFFFFC040);
		for (i = 0; i < SPR_N / 16; ++i) {
			sceGuDrawArray(GU_SPRITES, VT6_2D, 32, 0, g_spr + (unsigned)i * 32 * 6);
			after_draw();
		}
		break;
	case PK_CLEAR:
		sceGuColor(0xFF2060FF);
		sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
		break;
	case PK_VB:
		sceGuColor(0xFF20C020);
		for (k = 0; k < 4; ++k)
			for (i = 0; i < SMALL_STRIPS; ++i) {
				sceGuDrawArray(GU_TRIANGLE_STRIP, VT6, SMALL_VPS, 0, g_small + (unsigned)i * SMALL_VPS * 6);
				after_draw();
			}
		break;
	case PK_J16:
		sceGuColor(0xFFC0C0C0);
		for (k = 0; k < 4; ++k)
			for (i = 0; i < J16_ROWS; ++i) {
				sceGuDrawArray(GU_TRIANGLE_STRIP, VT6, J16_VPS, 0, g_j16 + (unsigned)i * J16_VPS * 6);
				after_draw();
			}
		break;
	default:
		break;
	}
}

/* Baked passes: each pass alone in a CALL list (the truth, and the F3CALL frame's calls). */
static unsigned int __attribute__((aligned(16))) g_bake[PK_COUNT][8192];
/* the lists the CALL frames call: g_bake, or (G5) copies baked at a chosen cache-line offset */
static unsigned int *g_call[PK_COUNT];
static unsigned int __attribute__((aligned(64))) align_bake[3][8192 + 16];

static void bake_into(int pk, unsigned int *buf)
{
	sceGuStart(GU_CALL, buf);
	draw_pass(pk);
	sceGuFinish();
}

static void bake_all(void)
{
	int pk;
	g_spin = 0;
	for (pk = 0; pk < PK_COUNT; ++pk) {
		bake_into(pk, g_bake[pk]);
		g_call[pk] = g_bake[pk];
	}
	sceKernelDcacheWritebackAll();
}

/* ------------------------------------------------------------------ GE state */
static void apply_state(void)
{
	sceGuStart(GU_DIRECT, setup_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)FB0_OFS, BUF_W);
	sceGuDepthBuffer((void *)ZB_OFS, BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuDepthRange(0, 65535);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuEnable(GU_CLIP_PLANES);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_DITHER);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);     /* both windings drawn: no face calibration needed */
	sceGuDepthMask(GU_TRUE);
	sceGuShadeModel(GU_FLAT);
	sceGuColor(0xFF20C0FF);
	sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity(); sceGumOrtho(-1, 1, -1, 1, -1, 1);
	sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
	sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
	sceGumUpdateMatrix();
	sceGuClearColor(0);
	sceGuClearDepth(65535);
	sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Saturated time of one baked list: (T(1 + n calls) - T(1 call)) / n, best of 3, in ms.
 * small = 1 -> under a 1x1 scissor (the vertex side). */
static unsigned timed_calls(const unsigned int *list, int calls, int small)
{
	unsigned t0;
	int k;
	t0 = now_us();
	sceGuStart(GU_DIRECT, time_list);
	if (small) sceGuScissor(0, 0, 1, 1);
	for (k = 0; k < calls; ++k) sceGuCallList(list);
	if (small) sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuFinish();
	sceGuSync(0, 0);
	return now_us() - t0;
}

static float saturated_ms(const unsigned int *list, int small)
{
	float best = 1e9f;
	int r;
	timed_calls(list, 1, small);
	for (r = 0; r < 3; ++r) {
		const unsigned t1 = timed_calls(list, 1, small);
		const unsigned tn = timed_calls(list, 21, small);
		const float ms = (float)(int)(tn - t1) / 20.0f / 1000.0f;
		if (ms < best) best = ms;
	}
	return best;
}

static float g_truth[PK_COUNT], g_vbake[PK_COUNT];

static void measure_truth(void)
{
	int pk;
	for (pk = 0; pk < PK_COUNT; ++pk) {
		crumb("truth %s", g_pk_name[pk]);
		g_truth[pk] = saturated_ms(g_bake[pk], 0);
		g_vbake[pk] = saturated_ms(g_bake[pk], 1);
	}
	apply_state();
}

/* ------------------------------------------------------------------ frames */
enum { FR_F3 = 0, FR_F3S, FR_F3CALL, FR_F3K, FR_F3A, FR_F2L, FR_VB, FR_J16, FR_NOMK, FR_COUNT };
typedef struct {
	const char *id, *desc;
	int npass;          /* marked passes (segments 1..npass) */
	int pk[3];          /* pass kinds, for truth */
	unsigned spin;
} FrameDef;
static const FrameDef g_fr[FR_COUNT] = {
	{ "F3",   "3 passes, built fast",              3, { PK_FILL, PK_STRIPS, PK_SPRITES }, 0 },
	{ "F3s",  "3 passes, CPU-starved 20us/draw",   3, { PK_FILL, PK_STRIPS, PK_SPRITES }, 20 },
	{ "F3c",  "3 passes as CALLs + other SIGNAL",  3, { PK_FILL, PK_STRIPS, PK_SPRITES }, 0 },
	{ "F3k",  "3 passes as CALLs, no other SIGNAL", 3, { PK_FILL, PK_STRIPS, PK_SPRITES }, 0 },
	{ "F3a",  "3 passes + SIGNAL next to marker 1", 3, { PK_FILL, PK_STRIPS, PK_SPRITES }, 0 },
	{ "F2L",  "3 passes over 2 lists",             3, { PK_FILL, PK_STRIPS, PK_SPRITES }, 0 },
	{ "VB",   "clear + 4x64 strips (vertex)",      2, { PK_CLEAR, PK_VB, -1 }, 0 },
	{ "J16",  "clear + 4x 128px carpet (fill)",    2, { PK_CLEAR, PK_J16, -1 }, 0 },
	{ "NOMK", "3 passes, no markers",              0, { PK_FILL, PK_STRIPS, PK_SPRITES }, 0 },
};

static void mark(int p) { sceGuSignal(GU_BEHAVIOR_CONTINUE, PASS_ID0 + p); }

/* Draws one frame of the given kind and waits for the GE (and the last FINISH callback). */
static void draw_frame(int fr)
{
	const FrameDef *d = &g_fr[fr];
	int p;
	g_spin = d->spin;
	switch (fr) {
	case FR_F3CALL:
		sceGuStart(GU_DIRECT, g_fbuf);
		for (p = 0; p < 3; ++p) {
			mark(p);
			sceGuCallList(g_call[d->pk[p]]);
			if (p == 0) sceGuSignal(GU_BEHAVIOR_CONTINUE, 0x0100);   /* not a pass marker */
		}
		sceGuFinish();
		sceGuSync(0, 0);
		break;
	case FR_F3K:
		sceGuStart(GU_DIRECT, g_fbuf);
		for (p = 0; p < 3; ++p) {
			mark(p);
			sceGuCallList(g_call[d->pk[p]]);
		}
		sceGuFinish();
		sceGuSync(0, 0);
		break;
	case FR_F3A:
		sceGuStart(GU_DIRECT, g_fbuf);
		for (p = 0; p < 3; ++p) {
			mark(p);
			draw_pass(d->pk[p]);
			if (p == 0) sceGuSignal(GU_BEHAVIOR_CONTINUE, 0x0100);   /* back to back with marker 1 */
		}
		sceGuFinish();
		sceGuSync(0, 0);
		break;
	case FR_F2L:
		sceGuStart(GU_DIRECT, g_fbuf);
		mark(0);
		draw_pass(d->pk[0]);
		sceGuFinish();
		sceGuSync(0, 0);
		sceGuStart(GU_DIRECT, frame_list2);
		mark(1);
		draw_pass(d->pk[1]);
		mark(2);
		draw_pass(d->pk[2]);
		sceGuFinish();
		sceGuSync(0, 0);
		break;
	case FR_NOMK:
		sceGuStart(GU_DIRECT, g_fbuf);
		for (p = 0; p < 3; ++p) draw_pass(d->pk[p]);
		sceGuFinish();
		sceGuSync(0, 0);
		break;
	default:
		sceGuStart(GU_DIRECT, g_fbuf);
		for (p = 0; p < d->npass; ++p) {
			mark(p);
			draw_pass(d->pk[p]);
		}
		sceGuFinish();
		sceGuSync(0, 0);
		break;
	}
	g_spin = 0;
}

/* Sampled checksum of the render target (every 2nd pixel of every 2nd row, plus pixel 0,0). */
static unsigned image_sum(void)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + FB0_OFS);
	unsigned h = 2166136261u;
	int x, y;
	for (y = 0; y < SCR_H; y += 2)
		for (x = 0; x < SCR_W; x += 2)
			h = (h ^ fb[y * BUF_W + x]) * 16777619u;
	return h;
}

static PspGeContext g_ctx_a __attribute__((aligned(16)));
static PspGeContext g_ctx_b __attribute__((aligned(16)));
static unsigned g_ctx_diff_idx[4], g_ctx_diff_a[4], g_ctx_diff_b[4], g_ctx_ndiff_logged;

static unsigned ctx_diff(void)
{
	unsigned i, n = 0;
	for (i = 0; i < sizeof(g_ctx_a.context) / sizeof(g_ctx_a.context[0]); ++i) {
		if (g_ctx_a.context[i] != g_ctx_b.context[i]) {
			if (g_ctx_ndiff_logged < 4) {
				g_ctx_diff_idx[g_ctx_ndiff_logged] = i;
				g_ctx_diff_a[g_ctx_ndiff_logged] = g_ctx_a.context[i];
				g_ctx_diff_b[g_ctx_ndiff_logged] = g_ctx_b.context[i];
				g_ctx_ndiff_logged++;
			}
			++n;
		}
	}
	return n;
}

/* One frame with an optional probe. Returns the probe's result through the gesamp getters.
 * Checks image and context around frame_end when a probe ran. */
typedef struct {
	unsigned frame_us;          /* draw + GE sync */
	float sig_ms[3];            /* SIGNAL-to-SIGNAL/FINISH per pass, -1 = missing */
	int img_bad, ctx_bad;
	unsigned ctx_words;
} FrameOut;

enum { PROBE_NONE = 0, PROBE_PASS, PROBE_FRAME };
static const char *const g_probe_name[3] = { "none", "pass", "frame" };

/* One frame with an optional probe; checks image and context around frame_end when a probe
 * ran. crumbs: 0 = none, 1 = a trail line before the draw, 2 = also before the probe. */
static void run_frame(int fr, int probe, unsigned reps, unsigned flags, const char *tag, int idx, int crumbs,
                      FrameOut *o)
{
	const FrameDef *d = &g_fr[fr];
	unsigned t0, sum_a = 0, fin0;
	int p;
	memset(o, 0, sizeof(*o));
	beat(tag, (unsigned)idx);
	if (crumbs)
		crumb("%s %s #%d draw, probe %s%s", tag, d->id, idx, g_probe_name[probe],
			(probe == PROBE_PASS && (flags & GESAMP_PASS_FILL)) ? "+fill" : "");
	if (probe == PROBE_PASS) gesamp_request_pass_replay(reps, flags);
	if (probe == PROBE_FRAME) gesamp_request_replay();
	g_sig_n = 0;
	fin0 = g_fin_n;
	gesamp_frame_begin();
	t0 = now_us();
	draw_frame(fr);
	o->frame_us = now_us() - t0;
	{   /* the last FINISH callback may run after sceGuSync returns */
		const unsigned need = (fr == FR_F2L) ? 2u : 1u, tw = now_us();
		while (g_fin_n - fin0 < need && now_us() - tw < 2000) { }
	}
	for (p = 0; p < 3; ++p) o->sig_ms[p] = -1.0f;
	if (d->npass) {
		unsigned ts[3] = { 0, 0, 0 }, i;
		int have[3] = { 0, 0, 0 };
		const unsigned n = g_sig_n < SIG_MAX ? g_sig_n : SIG_MAX;
		for (i = 0; i < n; ++i) {
			const unsigned id = g_sig_id[i];
			if (id >= PASS_ID0 && id < PASS_ID0 + 3u) { ts[id - PASS_ID0] = g_sig_t[i]; have[id - PASS_ID0] = 1; }
		}
		for (p = 0; p < d->npass; ++p) {
			const int last = (p + 1 == d->npass);
			if (!have[p] || (!last && !have[p + 1])) continue;
			o->sig_ms[p] = (float)(int)((last ? g_fin_t : ts[p + 1]) - ts[p]) / 1000.0f;
		}
	}
	if (probe != PROBE_NONE) {
		sum_a = image_sum();
		sceGeSaveContext(&g_ctx_a);
		if (crumbs >= 2) crumb("%s %s #%d drawn, %s probe", tag, d->id, idx, g_probe_name[probe]);
	}
	gesamp_frame_end();
	if (probe != PROBE_NONE) {
		sceGeSaveContext(&g_ctx_b);
		o->img_bad = image_sum() != sum_a;
		o->ctx_words = ctx_diff();
		o->ctx_bad = o->ctx_words != 0;
	}
}

/* ------------------------------------------------------------------ G1 / G2 cases */
typedef struct {
	int fr;
	int frames;
	float wall_ms;                  /* mean frame wall (draw + sync) */
	float truth[3], vbake[3], geb[3];
	float sig[3];                   /* mean */
	float rp[3], rp_min[3], rp_max[3];
	float vtx[3], fill[3];
	float seg0_ms;
	float pr_full_ms, pr_full_spread_ms;   /* pass replay, whole frame: mean, mean(max-min) */
	float rp_frame_ms;              /* gesamp_request_replay, mean (G1 only) */
	float probe_ms;                 /* mean wall of a pass probe */
	int probes, probes_ok, fprobes, fprobes_ok;
	int last_status, last_fstatus;
	int img_bad, ctx_bad, unrestored;
	unsigned patched, words, lists, passes, signals;
	unsigned ge_late;               /* replays where the GE was still busy after its sync returned */
	int runaway;                    /* probes stopped by gesamp's runaway guard */
	int copied;                     /* the last probe replayed copies (gesamp default since b6) */
} CaseRes;

/* [0] = G1 (pass probes without the fill split, plus frame replays), [1] = G2 (with it) */
/* [0] = G1 (no fill split, frame replays too), [1] = G2 (fill split), [2] = G4 (signals kept) */
static CaseRes g_case[3][FR_COUNT];
static int g_ncase[3];
static const char *const g_group_tag[3] = { "G1", "G2", "G4" };
static const unsigned g_group_flags[3] = { 0u, GESAMP_PASS_FILL, GESAMP_PASS_KEEP_SIGNALS };

static const char *st_name(int s)
{
	switch (s) {
	case GESAMP_REPLAY_OK: return "ok";
	case GESAMP_REPLAY_NONE: return "-";
	case GESAMP_REPLAY_NO_LISTS: return "nolist";
	case GESAMP_REPLAY_NOT_CLOSED: return "open";
	case GESAMP_REPLAY_UNSAFE: return "unsafe";
	case GESAMP_REPLAY_TOO_MANY: return "many";
	case GESAMP_REPLAY_ENQUEUE: return "enq";
	case GESAMP_REPLAY_BUSY: return "busy";
	case GESAMP_REPLAY_NO_WRAPS: return "nowrap";
	case GESAMP_REPLAY_CONTEXT: return "ctx";
	case GESAMP_REPLAY_PATCH: return "patch";
	case GESAMP_REPLAY_PASSES: return "passes";
	case GESAMP_REPLAY_RUNAWAY: return "runaway";
	default: return "?";
	}
}

static void run_case(int fr, int group)
{
	const FrameDef *d = &g_fr[fr];
	CaseRes *c = &g_case[group][g_ncase[group]++];
	const unsigned flags = g_group_flags[group];
	float sig_sum[3] = { 0, 0, 0 };
	int sig_n[3] = { 0, 0, 0 };
	unsigned wall = 0;
	int f, p;
	const int np = d->npass ? d->npass : 1;
	memset(c, 0, sizeof(*c));
	c->fr = fr;
	for (p = 0; p < 3; ++p) {
		c->rp_min[p] = 1e9f;
		c->rp_max[p] = -1e9f;
		if (d->pk[p] >= 0) {
			c->truth[p] = g_truth[d->pk[p]];
			c->vbake[p] = g_vbake[d->pk[p]];
			c->geb[p] = g_pk_geb[d->pk[p]] ? (float)g_pk_verts[d->pk[p]] * GEB_A_NS / 1e6f : -1.0f;
		}
	}
	if (!d->npass) {   /* one segment: the whole frame */
		c->truth[0] = g_truth[d->pk[0]] + g_truth[d->pk[1]] + g_truth[d->pk[2]];
		c->vbake[0] = g_vbake[d->pk[0]] + g_vbake[d->pk[1]] + g_vbake[d->pk[2]];
		c->truth[1] = c->truth[2] = c->vbake[1] = c->vbake[2] = 0;
		c->geb[0] = c->geb[1] = c->geb[2] = -1.0f;
	}
	crumb("%s case %s start (%s)", g_group_tag[group], d->id, d->desc);
	draw_frame(fr);   /* warm-up: caches, list memory */
	for (f = 0; f < G1_FRAMES && !g_exit; ++f) {
		FrameOut o;
		const int probe = (f % 3 == 0) ? PROBE_PASS : (group == 0 && f % 3 == 1) ? PROBE_FRAME : PROBE_NONE;
		run_frame(fr, probe, 3, flags, g_group_tag[group], f, 2, &o);
		wall += o.frame_us;
		for (p = 0; p < 3; ++p)
			if (o.sig_ms[p] >= 0) { sig_sum[p] += o.sig_ms[p]; sig_n[p]++; }
		c->img_bad += o.img_bad;
		c->ctx_bad += o.ctx_bad;
		if (probe == PROBE_PASS) {
			const gesamp_pass_replay *r = gesamp_last_pass_replay();
			c->probes++;
			c->last_status = r->status;
			c->patched = r->patched;
			c->signals = r->signals;
			c->copied = r->copied;
			c->ge_late += r->ge_late;
			if (r->status == GESAMP_REPLAY_RUNAWAY) c->runaway++;
			c->words = r->words;
			c->lists = r->lists;
			c->passes = r->passes;
			if (!r->restored) c->unrestored++;
			if (r->status == GESAMP_REPLAY_OK && (int)r->passes == np + (d->npass ? 1 : 0)) {
				const int base = d->npass ? 1 : 0;   /* segment of pass 0 */
				c->probes_ok++;
				c->seg0_ms += d->npass ? r->pass_ms[0] : 0.0f;
				for (p = 0; p < np; ++p) {
					const float v = r->pass_ms[base + p];
					c->rp[p] += v;
					if (v < c->rp_min[p]) c->rp_min[p] = v;
					if (v > c->rp_max[p]) c->rp_max[p] = v;
					c->vtx[p] += r->vtx_ms[base + p];
					c->fill[p] += r->fill_ms[base + p];
				}
				c->pr_full_ms += r->replay_ms;
				c->pr_full_spread_ms += r->replay_max_ms - r->replay_ms;
				c->probe_ms += r->probe_ms;
			}
		} else if (probe == PROBE_FRAME) {
			const gesamp_replay *r = gesamp_last_replay();
			c->fprobes++;
			c->last_fstatus = r->status;
			if (r->status == GESAMP_REPLAY_OK) { c->fprobes_ok++; c->rp_frame_ms += r->replay_ms; }
		}
	}
	c->frames = f;
	c->wall_ms = f ? (float)wall / (float)f / 1000.0f : 0;
	for (p = 0; p < 3; ++p) {
		c->sig[p] = sig_n[p] ? sig_sum[p] / (float)sig_n[p] : -1.0f;
		if (c->probes_ok) {
			c->rp[p] /= (float)c->probes_ok;
			c->vtx[p] /= (float)c->probes_ok;
			c->fill[p] /= (float)c->probes_ok;
		} else {
			c->rp[p] = c->vtx[p] = c->fill[p] = -1.0f;
		}
	}
	if (c->probes_ok) {
		c->seg0_ms /= (float)c->probes_ok;
		c->pr_full_ms /= (float)c->probes_ok;
		c->pr_full_spread_ms /= (float)c->probes_ok;
		c->probe_ms /= (float)c->probes_ok;
	}
	c->rp_frame_ms = c->fprobes_ok ? c->rp_frame_ms / (float)c->fprobes_ok : -1.0f;
	crumb("%s case %s done: pass probes ok %d/%d (last %s), frame probes ok %d/%d, img %d ctx %d patch %d late %u runaway %d",
		g_group_tag[group], d->id, c->probes_ok, c->probes, st_name(c->last_status), c->fprobes_ok, c->fprobes,
		c->img_bad, c->ctx_bad, c->unrestored, c->ge_late, c->runaway);
}

/* ------------------------------------------------------------------ G3 */
static struct {
	int probes, ok, img_bad, ctx_bad, unrestored;
	int by_status[12];             /* [0] = ok, [k] = status -k */
	unsigned ge_late;
	int empty;                     /* whole-frame replay under 90% of the frame's truth: fails the probe */
	int slow;                      /* over 110% (one rep, can be an interrupted replay): counted only */
	float probe_max_ms, probe_sum_ms;
	unsigned ctx_words_max;
	int first_bad_probe;
	unsigned per_frame[FR_COUNT];
} g_g3;

static void run_g3(void)
{
	int i;
	memset(&g_g3, 0, sizeof(g_g3));
	g_g3.first_bad_probe = -1;
	g_ctx_ndiff_logged = 0;
	crumb("G3 start: %d pass replays, reps 1, fill", G3_PROBES);
	for (i = 0; i < G3_PROBES && !g_exit; ++i) {
		const int fr = i % FR_COUNT;
		const gesamp_pass_replay *r;
		FrameOut o;
		int bad;
		if (i % 25 == 0) {
			pspDebugScreenSetXY(0, 4);
			pspDebugScreenSetTextColor(0xFFFFFFFFu);
			pspDebugScreenPrintf("G3 %4d / %d   ok %d   \n", i, G3_PROBES, g_g3.ok);
		}
		run_frame(fr, PROBE_PASS, 1, GESAMP_PASS_FILL, "G3", i, g_verbose ? 2 : 1, &o);
		r = gesamp_last_pass_replay();
		g_g3.probes++;
		g_g3.per_frame[fr]++;
		if (r->status == GESAMP_REPLAY_OK) g_g3.by_status[0]++;
		else if (r->status < 0 && r->status > -12) g_g3.by_status[-r->status]++;
		{
			const FrameDef *d3 = &g_fr[fr];
			float t3 = 0;
			int q;
			for (q = 0; q < 3; ++q)
				if (d3->pk[q] >= 0) t3 += g_truth[d3->pk[q]];
			if (r->replay_ms < 0.9f * t3 || r->replay_ms > 1.1f * t3) {
				if (r->replay_ms < 0.9f * t3) g_g3.empty++;
				else g_g3.slow++;
				if (g_g3.empty + g_g3.slow <= 8)
					crumb("G3 #%d %s replay %.3f ms vs truth %.3f", i, g_fr[fr].id, (double)r->replay_ms, (double)t3);
			}
			bad = r->status != GESAMP_REPLAY_OK || !r->restored || o.img_bad || o.ctx_bad ||
			      r->replay_ms < 0.9f * t3;
		}
		if (!bad) g_g3.ok++;
		else {
			if (g_g3.first_bad_probe < 0) g_g3.first_bad_probe = i;
			crumb("G3 #%d %s BAD: status %s restored %d img %d ctx %u words", i, g_fr[fr].id, st_name(r->status),
				r->restored, o.img_bad, o.ctx_words);
		}
		g_g3.img_bad += o.img_bad;
		g_g3.ctx_bad += o.ctx_bad;
		if (o.ctx_words > g_g3.ctx_words_max) g_g3.ctx_words_max = o.ctx_words;
		g_g3.unrestored += !r->restored;
		g_g3.ge_late += r->ge_late;
		g_g3.probe_sum_ms += r->probe_ms;
		if (r->probe_ms > g_g3.probe_max_ms) g_g3.probe_max_ms = r->probe_ms;
	}
	crumb("G3 done: ok %d of %d, img %d ctx %d patch %d empty %d slow %d", g_g3.ok, g_g3.probes, g_g3.img_bad,
		g_g3.ctx_bad, g_g3.unrestored, g_g3.empty, g_g3.slow);
}

/* ------------------------------------------------------------------ verdicts */
static float absf(float v) { return v < 0 ? -v : v; }
static float pts(float ms, float wall_ms) { return wall_ms > 0 ? 100.0f * ms / wall_ms : 0; }
static int npass_of(const CaseRes *c) { return g_fr[c->fr].npass ? g_fr[c->fr].npass : 1; }

/* G1: the replayed pass time within 1 point of frame time from the baked truth. */
static int g1_ok(const CaseRes *c, int p)
{
	return c->probes_ok && absf(pts(c->rp[p] - c->truth[p], c->wall_ms)) <= 1.0f;
}

/* G2: the replayed vertex side within 10% (or 20 us) of the baked pass under a 1x1 scissor. */
static int g2_ok(const CaseRes *c, int p)
{
	const float tol = c->vbake[p] * 0.10f > 0.020f ? c->vbake[p] * 0.10f : 0.020f;
	return c->probes_ok && absf(c->vtx[p] - c->vbake[p]) <= tol;
}

/* G2, GEBENCH: the vertex side within 10% of vertices x GEBENCH A's rate (strip passes only). */
static int geb_ok(const CaseRes *c, int p)
{
	return c->geb[p] > 0 && c->probes_ok && absf(c->vtx[p] / c->geb[p] - 1.0f) <= 0.10f;
}

static const char *pass_name(const CaseRes *c, int p)
{
	const FrameDef *d = &g_fr[c->fr];
	return d->npass ? g_pk_name[d->pk[p]] : "frame";
}

/* ------------------------------------------------------------------ screen */
#define COL_OK   0xFF00FF00u
#define COL_BAD  0xFF4040FFu
#define COL_TXT  0xFFFFFFFFu
#define COL_DIM  0xFFA0A0A0u

#define GRP_G1      1u
#define GRP_G2      2u
#define GRP_G3      4u
#define GRP_VERBOSE 8u
#define GRP_G4      16u
#define GRP_G5      32u

static int g_page;
static int g_cpu, g_bus;
static unsigned g_status, g_run_ms, g_groups;

static void header(void)
{
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(COL_TXT);
	pspDebugScreenPrintf("PROFGE b%d - GE pass timing   page %d/4 (L/R)\n", BUILD_NUM, g_page + 1);
	pspDebugScreenPrintf("cpu %d bus %d gesamp %03X run %.1fs groups %s%s%s%s%s%s\n", g_cpu, g_bus, g_status,
		(float)g_run_ms / 1000.0f, (g_groups & GRP_G1) ? "1" : "", (g_groups & GRP_G2) ? "2" : "",
		(g_groups & GRP_G3) ? "3" : "", (g_groups & GRP_G4) ? "4" : "", (g_groups & GRP_G5) ? "5" : "",
		(g_groups & GRP_VERBOSE) ? "v" : "");
}

static void pass_rows(int g)
{
	int i, p;
	for (i = 0; i < g_ncase[g]; ++i) {
		const CaseRes *c = &g_case[g][i];
		for (p = 0; p < npass_of(c); ++p) {
			pspDebugScreenSetTextColor(g1_ok(c, p) ? COL_OK : COL_BAD);
			pspDebugScreenPrintf("%-4s %-7s %6.3f %6.3f %+5.1f", p ? "" : g_fr[c->fr].id, pass_name(c, p),
				c->truth[p], c->rp[p], pts(c->rp[p] - c->truth[p], c->wall_ms));
			if (c->sig[p] >= 0)
				pspDebugScreenPrintf(" %6.3f %+6.1f", c->sig[p], pts(c->sig[p] - c->truth[p], c->wall_ms));
			else
				pspDebugScreenPrintf("      -      -");
			if (!p) pspDebugScreenPrintf(" %4.2f", c->wall_ms);
			pspDebugScreenPrintf("\n");
		}
	}
}

/* page 1: G1 per pass */
static void page_g1(void)
{
	pspDebugScreenSetTextColor(COL_DIM);
	if (!g_ncase[0]) {
		pspDebugScreenPrintf("G1 not run (not selected)\n");
		return;
	}
	pspDebugScreenPrintf("G1 per-pass GE ms. err = points of frame wall\n");
	pspDebugScreenPrintf("case pass     truth replay  err  signal    err wall\n");
	pass_rows(0);
}

/* page 2: G1 frames, G3, G4 */
static void page_mid(void)
{
	int i, p;
	pspDebugScreenSetTextColor(COL_DIM);
	if (g_ncase[0]) {
		pspDebugScreenPrintf("G1 frame: pass-replay / frame-replay / truth sum, ms\n");
		for (i = 0; i < g_ncase[0]; ++i) {
			const CaseRes *c = &g_case[0][i];
			float sum = 0;
			for (p = 0; p < npass_of(c); ++p) sum += c->truth[p];
			pspDebugScreenSetTextColor(c->ge_late || c->runaway ? COL_BAD : COL_TXT);
			pspDebugScreenPrintf("%-4s %6.3f / %6.3f / %6.3f  ok %d/%d, %d/%d late %u\n",
				g_fr[c->fr].id, c->pr_full_ms, c->rp_frame_ms, sum, c->probes_ok, c->probes,
				c->fprobes_ok, c->fprobes, c->ge_late);
		}
	} else {
		pspDebugScreenPrintf("G1 not run\n");
	}
	pspDebugScreenSetTextColor(COL_DIM);
	if (!g_g3.probes) {
		pspDebugScreenPrintf("G3 not run (not selected)\n");
	} else {
		pspDebugScreenPrintf("G3 safety: pass replays (reps 1, fill) over %d frames\n", FR_COUNT);
		pspDebugScreenSetTextColor(g_g3.ok == g_g3.probes && g_g3.probes == G3_PROBES ? COL_OK : COL_BAD);
		pspDebugScreenPrintf("ok %d of %d img %d ctx %d patch %d empty %d slow %d\n", g_g3.ok, g_g3.probes,
			g_g3.img_bad, g_g3.ctx_bad, g_g3.unrestored, g_g3.empty, g_g3.slow);
		pspDebugScreenSetTextColor(COL_TXT);
		pspDebugScreenPrintf("probe ms mean %.1f max %.1f late %u first bad #%d\n",
			g_g3.probe_sum_ms / (float)g_g3.probes, g_g3.probe_max_ms, g_g3.ge_late, g_g3.first_bad_probe);
	}
	pspDebugScreenSetTextColor(COL_DIM);
	if (!g_ncase[2]) {
		pspDebugScreenPrintf("G4 not run (L at the prompt)\n");
		return;
	}
	pspDebugScreenPrintf("G4 research: signals KEPT in the replay (b2 way)\n");
	pass_rows(2);
	for (i = 0; i < g_ncase[2]; ++i) {
		const CaseRes *c = &g_case[2][i];
		pspDebugScreenSetTextColor(c->runaway || c->ge_late || c->unrestored ? COL_BAD : COL_DIM);
		pspDebugScreenPrintf("%-4s probes ok %d/%d  late %u  runaway %d  patch %d\n", g_fr[c->fr].id,
			c->probes_ok, c->probes, c->ge_late, c->runaway, c->unrestored);
	}
}

/* page 3: G2 */
static void page_g2(void)
{
	int i, p, g, img = 0, ctx = 0, un = 0;
	pspDebugScreenSetTextColor(COL_DIM);
	if (!g_ncase[1]) {
		pspDebugScreenPrintf("G2 not run (not selected)\n");
	} else {
		pspDebugScreenPrintf("G2 vertex side (1x1 scissor) vs baked, GEBENCH A\n");
		pspDebugScreenPrintf("case pass       vtx  vbake  err%%    geb  ratio   fill\n");
		for (i = 0; i < g_ncase[1]; ++i) {
			const CaseRes *c = &g_case[1][i];
			for (p = 0; p < npass_of(c); ++p) {
				const int ok = g2_ok(c, p) && (c->geb[p] <= 0 || geb_ok(c, p));
				pspDebugScreenSetTextColor(ok ? COL_OK : COL_BAD);
				pspDebugScreenPrintf("%-4s %-7s %6.3f %6.3f %+5.1f", p ? "" : g_fr[c->fr].id, pass_name(c, p),
					c->vtx[p], c->vbake[p], c->vbake[p] > 0 ? 100.0f * (c->vtx[p] / c->vbake[p] - 1.0f) : 0.0f);
				if (c->geb[p] > 0) pspDebugScreenPrintf(" %6.3f %5.2f", c->geb[p], c->vtx[p] / c->geb[p]);
				else pspDebugScreenPrintf("      -     -");
				pspDebugScreenPrintf(" %6.3f\n", c->fill[p]);
			}
		}
	}
	for (g = 0; g < 2; ++g)
		for (i = 0; i < g_ncase[g]; ++i) { img += g_case[g][i].img_bad; ctx += g_case[g][i].ctx_bad; un += g_case[g][i].unrestored; }
	pspDebugScreenSetTextColor(COL_DIM);
	pspDebugScreenPrintf("G1/G2 image/ctx/patch bad: ");
	pspDebugScreenSetTextColor(img || ctx || un ? COL_BAD : COL_OK);
	pspDebugScreenPrintf("%d / %d / %d\n", img, ctx, un);
}

#define NPAGES 4
static void page_g5(void);
static void show_page(void)
{
	header();
	if (g_page == 0) page_g1();
	else if (g_page == 1) page_mid();
	else if (g_page == 2) page_g2();
	else page_g5();
	pspDebugScreenSetTextColor(COL_TXT);
	pspDebugScreenSetXY(0, 33);
	pspDebugScreenPrintf("SELECT shot  START again  L/R page  HOME quit");
}

/* ------------------------------------------------------------------ G5: copies vs in place */
/* b5 on a PSP-3008: the frame-list offset decided (in place, the gesamp default until b5): at +0
 * every replay of a list whose words had just been cut in place ran nothing, at +48 the cuts
 * were ignored; gesamp's frame replay and PROFGE's own replays of the same lists were fine.
 * b6: gesamp replays fresh copies by default. G5 checks it: F3k, F3a and VB with the frame list
 * at +0/+16/+32/+48 in a 64-byte line (CALLed lists at +0), each with copies (the default),
 * copies always at one address (GESAMP_PASS_COPY_SAME) and in place (GESAMP_PASS_IN_PLACE). */
#define G5_OFFS 4
#define G5_FR 3
#define G5_VAR 3
static const int g5_fr[G5_FR] = { FR_F3K, FR_F3A, FR_VB };
static const unsigned g5_flags[G5_VAR] = { 0u, GESAMP_PASS_COPY_SAME, GESAMP_PASS_IN_PLACE };
static const char *const g5_var_name[G5_VAR] = { "copy", "same", "inplace" };
typedef struct {
	int st, copied, passes;
	float err_mean, err_max;        /* |pass - truth|, points of frame wall */
	float full_ms;
	unsigned raw[3];
	unsigned sh[5];
	float wall_ms;
} G5Cell;
static G5Cell g_g5[G5_FR][G5_OFFS][G5_VAR];
static unsigned g_g5_list_at[G5_OFFS];
static int g_g5_run;

static float frame_truth(int fr)
{
	const FrameDef *d = &g_fr[fr];
	float s = 0;
	int p;
	for (p = 0; p < 3; ++p)
		if (d->pk[p] >= 0) s += g_truth[d->pk[p]];
	return s;
}

static int g5_cell_ok(const G5Cell *c, int fr)
{
	const float t = frame_truth(fr);
	return c->st == GESAMP_REPLAY_OK && c->err_mean <= 1.0f && c->full_ms > 0.9f * t && c->full_ms < 1.1f * t;
}

static void run_g5(void)
{
	int fi, oi, v, p;
	g_g5_run = 1;
	memset(g_g5, 0, sizeof(g_g5));
	crumb("G5 start: align_list 0x%08X align_bake 0x%08X", (unsigned)align_list, (unsigned)align_bake);
	for (fi = 0; fi < G5_FR && !g_exit; ++fi)
		for (oi = 0; oi < G5_OFFS && !g_exit; ++oi) {
			const int fr = g5_fr[fi];
			const FrameDef *d = &g_fr[fr];
			g_fbuf = align_list + oi * 4;
			g_g5_list_at[oi] = (unsigned)g_fbuf;
			for (p = 0; p < 3; ++p)
				if (d->pk[p] >= 0) {
					g_call[d->pk[p]] = align_bake[p];
					bake_into(d->pk[p], g_call[d->pk[p]]);
				}
			draw_frame(fr);   /* warm-up */
			for (v = 0; v < G5_VAR && !g_exit; ++v) {
				G5Cell *c = &g_g5[fi][oi][v];
				const gesamp_pass_replay *r;
				char tag[32];
				FrameOut o;
				float sum = 0, mx = 0;
				int np = d->npass;
				snprintf(tag, sizeof tag, "G5 o%d %s", oi * 16, g5_var_name[v]);
				run_frame(fr, PROBE_PASS, 3, g5_flags[v], tag, 0, 2, &o);
				r = gesamp_last_pass_replay();
				c->wall_ms = (float)o.frame_us / 1000.0f;
				c->st = r->status;
				c->copied = r->copied;
				c->passes = (int)r->passes;
				c->full_ms = r->replay_ms;
				for (p = 0; p < 3; ++p) c->raw[p] = r->full_raw_us[p];
				memcpy(c->sh, r->shadow, sizeof(c->sh));
				if (r->status == GESAMP_REPLAY_OK && (int)r->passes == np + 1)
					for (p = 0; p < np; ++p) {
						const float e = absf(pts(r->pass_ms[1 + p] - g_truth[d->pk[p]], c->wall_ms));
						sum += e;
						if (e > mx) mx = e;
					}
				else
					sum = mx = 999.0f * (float)np;
				c->err_mean = sum / (float)np;
				c->err_max = mx;
				crumb("%s %s done: %s copied %d err %.2f/%.2f full %.3f (truth %.3f) raw %u %u %u", tag, d->id,
					st_name(c->st), c->copied, (double)c->err_mean, (double)c->err_max, (double)c->full_ms,
					(double)frame_truth(fr), c->raw[0], c->raw[1], c->raw[2]);
			}
		}
	g_fbuf = frame_list;
	for (p = 0; p < PK_COUNT; ++p) g_call[p] = g_bake[p];
	crumb("G5 done");
}

/* page 4: G5 */
static void page_g5(void)
{
	int fi, oi, v;
	pspDebugScreenSetTextColor(COL_DIM);
	if (!g_g5_run) {
		pspDebugScreenPrintf("G5 not run (SELECT at the prompt)\n");
		return;
	}
	pspDebugScreenPrintf("G5 copies vs in place; frame list at +off in a 64-B\n");
	pspDebugScreenPrintf("line. err = mean pts/pass, full = whole replay ms\n");
	pspDebugScreenPrintf("frame off   copy err/full   same err/full inplace err/full\n");
	for (fi = 0; fi < G5_FR; ++fi)
		for (oi = 0; oi < G5_OFFS; ++oi) {
			pspDebugScreenSetTextColor(COL_TXT);
			pspDebugScreenPrintf("%-4s +%-2d", g_fr[g5_fr[fi]].id, oi * 16);
			for (v = 0; v < G5_VAR; ++v) {
				const G5Cell *c = &g_g5[fi][oi][v];
				pspDebugScreenSetTextColor(g5_cell_ok(c, g5_fr[fi]) ? COL_OK : COL_BAD);
				pspDebugScreenPrintf("  %5.1f/%5.2f", c->err_mean > 99.0f ? 99.0f : c->err_mean, c->full_ms);
			}
			pspDebugScreenPrintf("\n");
		}
	pspDebugScreenSetTextColor(COL_DIM);
	pspDebugScreenPrintf("green = ok (status, err <= 1 pt, full within 10%% of truth)\n");
}

static void log_g5(void)
{
	int fi, oi, v, k;
	if (!g_g5_run) return;
	log_printf("g5;frame;list_off;list_at;variant;status;copied;passes;err_mean;err_max;full_ms;truth_ms;wall_ms;");
	log_printf("raw0;raw1;raw2;sh_call;sh_jump;sh_base;sh_vaddr;sh_prim;ok\n");
	for (fi = 0; fi < G5_FR; ++fi)
		for (oi = 0; oi < G5_OFFS; ++oi)
			for (v = 0; v < G5_VAR; ++v) {
				const G5Cell *c = &g_g5[fi][oi][v];
				log_printf("G5;%s;%d;0x%08X;%s;%s;%d;%d;%.3f;%.3f;%.4f;%.4f;%.4f;%u;%u;%u", g_fr[g5_fr[fi]].id, oi * 16,
					g_g5_list_at[oi], g5_var_name[v], st_name(c->st), c->copied, c->passes, (double)c->err_mean,
					(double)c->err_max, (double)c->full_ms, (double)frame_truth(g5_fr[fi]), (double)c->wall_ms,
					c->raw[0], c->raw[1], c->raw[2]);
				for (k = 0; k < 5; ++k) log_printf(";%08X", c->sh[k]);
				log_printf(";%s\n", g5_cell_ok(c, g5_fr[fi]) ? "PASS" : "FAIL");
			}
}

/* ------------------------------------------------------------------ log */
static void write_log(void)
{
	int i, p, k, g;
	log_printf("=== PROFGE build %d ===\n", BUILD_NUM);
	log_printf("cpu=%d bus=%d devkit=0x%08X gesamp_status=0x%03X run_ms=%u g1_frames=%d g3_probes=%d groups=0x%X\n",
		g_cpu, g_bus, sceKernelDevkitVersion(), g_status, g_run_ms, G1_FRAMES, G3_PROBES, g_groups);
	log_printf("lists: frame_list=0x%08X frame_list2=0x%08X align_list=0x%08X bake=0x%08X (mod 64: %u %u %u %u)\n",
		(unsigned)frame_list, (unsigned)frame_list2, (unsigned)align_list, (unsigned)g_bake,
		(unsigned)frame_list & 63u, (unsigned)frame_list2 & 63u, (unsigned)align_list & 63u, (unsigned)g_bake & 63u);
	log_printf("truth;pass;verts;truth_ms;vbake_ms;geb_ms(A %.2f ns/v)\n", (double)GEB_A_NS);
	for (k = 0; k < PK_COUNT; ++k)
		log_printf("T;%s;%u;%.4f;%.4f;%.4f\n", g_pk_name[k], g_pk_verts[k], (double)g_truth[k], (double)g_vbake[k],
			g_pk_geb[k] ? (double)((float)g_pk_verts[k] * GEB_A_NS / 1e6f) : -1.0);
	log_printf("case;group;id;desc;frames;wall_ms;probes_ok;probes;last;fprobes_ok;fprobes;flast;lists;words;passes;patched;"
		"seg0_ms;pr_full_ms;pr_spread_ms;rp_frame_ms;probe_ms;img_bad;ctx_bad;unrestored;signals;ge_late;runaway;copied\n");
	for (g = 0; g < 3; ++g)
		for (i = 0; i < g_ncase[g]; ++i) {
			const CaseRes *c = &g_case[g][i];
			log_printf("C;%s;%s;%s;%d;%.4f;%d;%d;%s;%d;%d;%s;%u;%u;%u;%u;%.4f;%.4f;%.4f;%.4f;%.2f;%d;%d;%d;%u;%u;%d;%d\n",
				g_group_tag[g], g_fr[c->fr].id, g_fr[c->fr].desc, c->frames, (double)c->wall_ms, c->probes_ok, c->probes,
				st_name(c->last_status), c->fprobes_ok, c->fprobes, st_name(c->last_fstatus), c->lists, c->words,
				c->passes, c->patched, (double)c->seg0_ms, (double)c->pr_full_ms, (double)c->pr_full_spread_ms,
				(double)c->rp_frame_ms, (double)c->probe_ms, c->img_bad, c->ctx_bad, c->unrestored, c->signals,
				c->ge_late, c->runaway, c->copied);
		}
	log_printf("pass;group;case;pass;truth_ms;replay_ms;replay_min;replay_max;err_ms;err_pts;g1;signal_ms;sig_err_ms;"
		"sig_err_pts;vtx_ms;vbake_ms;vtx_err_pct;g2;geb_ms;vtx_geb_ratio;geb_ok;fill_ms\n");
	for (g = 0; g < 3; ++g)
		for (i = 0; i < g_ncase[g]; ++i) {
			const CaseRes *c = &g_case[g][i];
			for (p = 0; p < npass_of(c); ++p)
				log_printf("P;%s;%s;%s;%.4f;%.4f;%.4f;%.4f;%+.4f;%+.2f;%s;%.4f;%+.4f;%+.2f;%.4f;%.4f;%+.1f;%s;%.4f;%.3f;%s;%.4f\n",
					g_group_tag[g], g_fr[c->fr].id, pass_name(c, p), (double)c->truth[p], (double)c->rp[p],
					(double)c->rp_min[p], (double)c->rp_max[p], (double)(c->rp[p] - c->truth[p]),
					(double)pts(c->rp[p] - c->truth[p], c->wall_ms), g1_ok(c, p) ? "PASS" : "FAIL",
					(double)c->sig[p], c->sig[p] >= 0 ? (double)(c->sig[p] - c->truth[p]) : 0.0,
					c->sig[p] >= 0 ? (double)pts(c->sig[p] - c->truth[p], c->wall_ms) : 0.0,
					(double)c->vtx[p], (double)c->vbake[p],
					c->vbake[p] > 0 ? (double)(100.0f * (c->vtx[p] / c->vbake[p] - 1.0f)) : 0.0,
					g == 1 ? (g2_ok(c, p) ? "PASS" : "FAIL") : "-", (double)c->geb[p],
					c->geb[p] > 0 ? (double)(c->vtx[p] / c->geb[p]) : -1.0,
					(g == 1 && c->geb[p] > 0) ? (geb_ok(c, p) ? "PASS" : "FAIL") : "-", (double)c->fill[p]);
		}
	if (g_g3.probes) {
		log_printf("G3;probes=%d;ok=%d;empty=%d;slow=%d;img_bad=%d;ctx_bad=%d;ctx_words_max=%u;unrestored=%d;first_bad=%d;probe_mean_ms=%.2f;probe_max_ms=%.2f;verdict=%s\n",
			g_g3.probes, g_g3.ok, g_g3.empty, g_g3.slow, g_g3.img_bad, g_g3.ctx_bad, g_g3.ctx_words_max, g_g3.unrestored, g_g3.first_bad_probe,
			(double)(g_g3.probe_sum_ms / (float)g_g3.probes), (double)g_g3.probe_max_ms,
			(g_g3.ok == g_g3.probes && g_g3.probes == G3_PROBES) ? "PASS" : "FAIL");
		log_printf("G3 ge_late=%u status counts (ok,nolist,open,unsafe,many,enq,busy,nowrap,ctx,patch,passes,runaway):",
			g_g3.ge_late);
		for (k = 0; k < 12; ++k) log_printf("%s%d", k ? "," : "", g_g3.by_status[k]);
		log_printf("\nG3 probes per frame:");
		for (k = 0; k < FR_COUNT; ++k) log_printf(" %s=%u", g_fr[k].id, g_g3.per_frame[k]);
		log_printf("\n");
	}
	log_g5();
	for (k = 0; k < (int)g_ctx_ndiff_logged; ++k)
		log_printf("ctx_diff[%d]: word %u before=0x%08X after=0x%08X\n", k, g_ctx_diff_idx[k], g_ctx_diff_a[k], g_ctx_diff_b[k]);
	log_printf("\n");
}

/* ------------------------------------------------------------------ screenshot
 * SELECT saves the text screen to shotNNN.bmp next to the EBOOT (480x272, 24-bit BMP).
 * The next number comes from ONE directory listing (every open on a Memory Stick costs
 * ~15-18 ms, MSBENCH). */
static int next_shot_index(void)
{
	SceIoDirent e;
	int best = -1;
	const SceUID d = sceIoDopen(g_dir);
	if (d < 0) return 0;
	memset(&e, 0, sizeof(e));
	while (sceIoDread(d, &e) > 0) {
		const char *n = e.d_name;
		if (tolower((unsigned char)n[0]) == 's' && tolower((unsigned char)n[1]) == 'h' &&
		    tolower((unsigned char)n[2]) == 'o' && tolower((unsigned char)n[3]) == 't' &&
		    isdigit((unsigned char)n[4]) && isdigit((unsigned char)n[5]) && isdigit((unsigned char)n[6])) {
			const int v = (n[4] - '0') * 100 + (n[5] - '0') * 10 + (n[6] - '0');
			if (v > best) best = v;
		}
		memset(&e, 0, sizeof(e));
	}
	sceIoDclose(d);
	return best + 1;
}

static int save_screenshot(void)
{
	static unsigned char img[54 + SCR_W * 3 * SCR_H];
	const unsigned *fb = (const unsigned *)(VRAM_UNCACHED + FB1_OFS);
	const unsigned pix = SCR_W * 3 * SCR_H, size = 54 + pix;
	const unsigned off = 54, dib = 40, planes_bpp = 1u | (24u << 16);
	const int w = SCR_W, h = SCR_H;
	char name[224];
	int idx = next_shot_index(), x, y, ok;
	SceUID fd;
	if (idx > 999) return -1;
	snprintf(name, sizeof(name), "%s/shot%03d.bmp", g_dir, idx);
	memset(img, 0, 54);
	img[0] = 'B'; img[1] = 'M';
	memcpy(img + 2, &size, 4); memcpy(img + 10, &off, 4); memcpy(img + 14, &dib, 4);
	memcpy(img + 18, &w, 4); memcpy(img + 22, &h, 4); memcpy(img + 26, &planes_bpp, 4);
	memcpy(img + 34, &pix, 4);
	for (y = 0; y < SCR_H; ++y) {
		unsigned char *row = img + 54 + (unsigned)(SCR_H - 1 - y) * SCR_W * 3;
		for (x = 0; x < SCR_W; ++x) {
			const unsigned c = fb[y * BUF_W + x];
			row[x * 3 + 0] = (unsigned char)(c >> 16);
			row[x * 3 + 1] = (unsigned char)(c >> 8);
			row[x * 3 + 2] = (unsigned char)c;
		}
	}
	fd = sceIoOpen(name, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	if (fd < 0) return -1;
	ok = sceIoWrite(fd, img, sizeof(img)) == (int)sizeof(img);
	ok = (sceIoClose(fd) >= 0) && ok;
	return ok ? idx : -1;
}

static void screenshot(void)
{
	const int idx = save_screenshot();
	pspDebugScreenSetXY(0, 32);
	pspDebugScreenSetTextColor(COL_TXT);
	if (idx >= 0) pspDebugScreenPrintf("saved shot%03d.bmp      ", idx);
	else pspDebugScreenPrintf("screenshot FAILED       ");
}

/* ------------------------------------------------------------------ run */
static void progress(const char *what)
{
	pspDebugScreenSetXY(0, 3);
	pspDebugScreenSetTextColor(COL_TXT);
	pspDebugScreenPrintf("running %-40s\n", what);
}

/* The 3 s prompt: which groups to run. A button counts only once it was pressed during the
 * prompt (CROSS that launched the EBOOT may still be down: it must be released first). */
static unsigned select_groups(void)
{
	SceCtrlData pad;
	unsigned sel = 0, prev = 0xFFFFFFFFu;
	const unsigned mask = PSP_CTRL_TRIANGLE | PSP_CTRL_CIRCLE | PSP_CTRL_CROSS | PSP_CTRL_SQUARE | PSP_CTRL_LTRIGGER |
	                      PSP_CTRL_SELECT;
	int k;
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(COL_TXT);
	pspDebugScreenPrintf("PROFGE build %d - GE pass timing\n\n", BUILD_NUM);
	pspDebugScreenPrintf("Press now to run only some groups (3 s):\n");
	pspDebugScreenPrintf("  TRIANGLE  G1  per-pass time (in-place cut only)\n");
	pspDebugScreenPrintf("  CIRCLE    G2  vertex / fill (cut + scissor patch)\n");
	pspDebugScreenPrintf("  CROSS     G3  1000 replays (safety)\n");
	pspDebugScreenPrintf("  (any combination; nothing = all three)\n");
	pspDebugScreenPrintf("  SQUARE    + trail line before every GE replay (slow)\n");
	pspDebugScreenPrintf("  L         + G4 research: replays keep the signals (b2 way)\n");
	pspDebugScreenPrintf("  SELECT    + G5: copies vs in place, list offsets\n");
	for (k = 0; k < 30 && !g_exit; ++k) {
		unsigned now;
		sceCtrlPeekBufferPositive(&pad, 1);
		now = pad.Buttons & mask;
		if (prev == 0xFFFFFFFFu) prev = now;            /* held since launch: ignore until released */
		sel |= now & ~prev;
		prev &= now;
		pspDebugScreenSetXY(0, 10);
		pspDebugScreenPrintf("  %d.%d s   selected: %s%s%s%s%s%s          \n", (30 - k) / 10, (30 - k) % 10,
			(sel & PSP_CTRL_TRIANGLE) ? "G1 " : "", (sel & PSP_CTRL_CIRCLE) ? "G2 " : "",
			(sel & PSP_CTRL_CROSS) ? "G3 " : "", (sel & PSP_CTRL_LTRIGGER) ? "G4 " : "",
			(sel & PSP_CTRL_SELECT) ? "G5 " : "",
			(sel & PSP_CTRL_SQUARE) ? "trace" : "");
		sceKernelDelayThread(100000);
	}
	{
		unsigned g = 0;
		if (sel & PSP_CTRL_TRIANGLE) g |= GRP_G1;
		if (sel & PSP_CTRL_CIRCLE) g |= GRP_G2;
		if (sel & PSP_CTRL_CROSS) g |= GRP_G3;
		if (!g) g = GRP_G1 | GRP_G2 | GRP_G3;   /* G4 never by default */
		if (sel & PSP_CTRL_SQUARE) g |= GRP_VERBOSE;
		if (sel & PSP_CTRL_LTRIGGER) g |= GRP_G4;
		if (sel & PSP_CTRL_SELECT) g |= GRP_G5;
		return g;
	}
}

static void run_all(unsigned groups)
{
	const unsigned t0 = now_us();
	char what[64];
	int fr;
	g_groups = groups;
	g_verbose = (groups & GRP_VERBOSE) != 0;
	gesamp_set_trace(g_verbose ? trace_cb : 0);
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenPrintf("PROFGE build %d - running, do not press anything\n", BUILD_NUM);
	g_cpu = scePowerGetCpuClockFrequencyInt();
	g_bus = scePowerGetBusClockFrequencyInt();
	g_ncase[0] = g_ncase[1] = g_ncase[2] = 0;
	memset(&g_g3, 0, sizeof(g_g3));
	g_hang_logged = 0;
	g_running = 1;
	crumb("run start: groups G1=%d G2=%d G3=%d G4=%d G5=%d trace=%d cpu %d bus %d", !!(groups & GRP_G1),
		!!(groups & GRP_G2), !!(groups & GRP_G3), !!(groups & GRP_G4), !!(groups & GRP_G5), g_verbose, g_cpu, g_bus);
	progress("truth: baked passes, saturated");
	apply_state();
	measure_truth();
	if (groups & GRP_G1)
		for (fr = 0; fr < FR_COUNT && !g_exit; ++fr) {
			snprintf(what, sizeof what, "G1 %s", g_fr[fr].desc);
			progress(what);
			run_case(fr, 0);
		}
	if (groups & GRP_G2)
		for (fr = 0; fr < FR_COUNT && !g_exit; ++fr) {
			snprintf(what, sizeof what, "G2 %s", g_fr[fr].desc);
			progress(what);
			run_case(fr, 1);
		}
	if (groups & GRP_G3) {
		progress("G3: replay safety");
		run_g3();
	}
	if (groups & GRP_G4) {   /* research, last: it may misbehave by design */
		static const int g4_frames[4] = { FR_F3, FR_F3CALL, FR_F3K, FR_F3A };
		int k;
		for (k = 0; k < 4 && !g_exit; ++k) {
			snprintf(what, sizeof what, "G4 (signals kept) %s", g_fr[g4_frames[k]].desc);
			progress(what);
			run_case(g4_frames[k], 2);
		}
	}
	g_g5_run = 0;
	if (groups & GRP_G5) {   /* research, last */
		progress("G5: copies vs in place");
		run_g5();
	}
	g_running = 0;
	g_status = gesamp_status();
	g_run_ms = (now_us() - t0) / 1000u;
	crumb("run done in %u ms, writing the log", g_run_ms);
	write_log();
	crumb("log flush rc %d", log_flush());
	g_page = (groups & GRP_G1) ? 0 : (groups & GRP_G2) ? 2 : 1;
	show_page();
}

int main(int argc, char **argv)
{
	SceCtrlData pad;
	unsigned old = 0;
	gesamp_config cfg;
	int th;
	g_t_boot = now_us();
	th = sceKernelCreateThread("cb_thread", cb_thread, 0x11, 0xFA0, 0, 0);
	if (th >= 0) sceKernelStartThread(th, 0, 0);

	if (argc > 0 && argv[0]) {   /* ms0:/PSP/GAME/PROFGE/EBOOT.PBP -> its folder */
		const char *slash = strrchr(argv[0], '/');
		if (slash && (size_t)(slash - argv[0]) < sizeof(g_dir)) {
			memcpy(g_dir, argv[0], (size_t)(slash - argv[0]));
			g_dir[slash - argv[0]] = 0;
		}
	}
	crumb("=== boot PROFGE b%d, devkit 0x%08X", BUILD_NUM, sceKernelDevkitVersion());

	sceGuInit();
	sceGuSetCallback(GU_CALLBACK_SIGNAL, cb_signal);
	sceGuSetCallback(GU_CALLBACK_FINISH, cb_finish);
	sceGuStart(GU_DIRECT, setup_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)FB0_OFS, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)FB1_OFS, BUF_W);
	sceGuDepthBuffer((void *)ZB_OFS, BUF_W);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	sceDisplaySetMode(0, SCR_W, SCR_H);
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + FB1_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + FB1_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	sceCtrlReadBufferPositive(&pad, 1);
	if (!(pad.Buttons & PSP_CTRL_RTRIGGER)) crumb("clock 333/166 rc %d", scePowerSetClockFrequency(333, 333, 166));
	else crumb("R held: clock unchanged");

	/* 16 KB: on a hang the watchdog calls the debug-screen printf (2 KB buffer on the stack) */
	th = sceKernelCreateThread("watchdog", watchdog_thread, 0x12, 0x4000, 0, 0);
	if (th >= 0) sceKernelStartThread(th, 0, 0);

	crumb("gen meshes");
	gen_meshes();
	/* gesamp's sampler thread must run (frame hooks need it), but it does not sample here:
	 * the replay probes are what PROFGE tests */
	gesamp_default_config(&cfg);
	crumb("gesamp start");
	if (!gesamp_start(&cfg)) {
		crumb("gesamp_start FAILED (status %X)", gesamp_status());
		pspDebugScreenPrintf("gesamp_start FAILED (status %X)\n", gesamp_status());
		sceKernelSleepThread();
	}
	gesamp_set_active(0);
	gesamp_set_pass_ids(PASS_ID0, PASS_ID0 + 0x1F);
	crumb("bake passes");
	bake_all();
#ifdef PROFGE_SMOKE
	run_all(select_groups() | GRP_VERBOSE | GRP_G4 | GRP_G5);   /* emulator: also the trace, G4 and G5 */
#else
	run_all(select_groups());
#endif
#ifdef PROFGE_SMOKE
	for (int pg = 0; pg < NPAGES; ++pg) {   /* emulator smoke build: every page */
		g_page = pg;
		show_page();
		screenshot();
	}
#endif

	while (!g_exit) {
		sceCtrlReadBufferPositive(&pad, 1);
		const unsigned now = pad.Buttons & ~old;
		if (now & PSP_CTRL_START) run_all(select_groups());
		if (now & PSP_CTRL_SELECT) { crumb("screenshot, page %d", g_page + 1); screenshot(); }
		if (now & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
			g_page = (g_page + ((now & PSP_CTRL_RTRIGGER) ? 1 : NPAGES - 1)) % NPAGES;
			crumb("page %d", g_page + 1);
			show_page();
		}
		old = pad.Buttons;
		sceDisplayWaitVblankStart();
	}
	crumb("exit");
	gesamp_stop();
	sceGuTerm();
	sceKernelExitGame();
	return 0;
}
