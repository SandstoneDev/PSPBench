/*
 * PROFV2: the SandstoneProfiler v2 prototype (sprof2/, a copy of SandstonePSPTools profiler/sprof2.*) on a
 * synthetic game frame, against known truth. Validation tests C6, C8 and C12 of
 * SandstonePSPTools docs/PROFILER_V2_RESEARCH.md, section 11. USER MODE ONLY.
 *
 * The "game" (game.c) is compiled twice:
 *   game_on.o  - with SPROF_ENABLE=1 and -finstrument-functions: zones, waits, shadow-stack hooks;
 *   game_off.o - with SPROF_ENABLE=0 and no instrumentation: the same code, no profiler at all.
 * Every function gets a suffix (GV(name) -> name_on / name_off).
 *
 * A frame: physics() and ai() spin a known number of cycles; build() puts N full-screen sprites into a
 * GU_DIRECT list (the GE fills ~0.24 ms each at 333); then the GE wait, the vblank wait, the swap. The
 * frame draws off screen; the display shows the text screen.
 *
 * Run order:
 *   sprof_init (sampler 1 kHz jittered, run clocks on), then each scenario 300 frames of game_on, a
 *   capture saved between scenarios (profNNN.spr next to the EBOOT):
 *     CPU      physics 12 ms + ai 8 ms, 20 sprites            -> 2 vblanks, verdict CPU   (C8; C6; C12 on)
 *     GE       physics 1 ms + ai 1 ms, 110 sprites            -> GE ~26 ms, verdict GE    (C8)
 *     PRESENT  physics 1 ms + ai 1 ms, 10 sprites             -> 1 vblank, verdict present (C8)
 *     PACING   physics 4 ms + ai 4 or 14 ms alternating       -> vblanks 1, 2, 1, 2       (C8)
 *     IO       PRESENT + every 30th frame a 128 KB read of this EBOOT inside an IO wait -> verdict IO (C8)
 *   C6: the CPU scenario's samples (physics vs ai, self) against the zones around the same functions;
 *       on the PC with tools/sprof2.py funcs and PROFV2.sym (psp-nm -n).
 *   C12: interleaved blocks of game_off and game_on in the CPU scenario, against the profiler's own estimate.
 * The log is written once at the end (profv2_log.txt). SELECT on the results page = shotNNN.bmp.
 *
 * Build 2 (after build 1 on a PSP-1000): the loads are microseconds, not cycles. Build 1 assumed 11 cycles per
 * spin iteration; the hardware takes about 13, so every load ran ~20% long and the PACING scenario's light
 * frame no longer fitted one vblank. spin_us() is calibrated against the timer at boot. PACING is now
 * physics 4 ms + ai 4 or 14 ms (about 11 and 21 ms with the GE wait: 1 and 2 vblanks with margin, the odd
 * frame over one vblank even without any GE time).
 *
 * Build 3: C12 is interleaved: 10 blocks of 30 CPU-scenario frames, off / on / off / on, the first 5 of each
 * block dropped, the sampler's timer paused in the off blocks (sprof_sampler_pause). The profiler's estimate
 * is a range: the sampler at its register-only floor and at its memory-workload cost (both calibrated at init),
 * and the zone cost is the median of 10 run means instead of a best-of-5.
 *
 * Build 4: the profiler's estimate counts only the samples that interrupted a running registered thread
 * (samples_on_cpu). Builds 2-3 counted every sample, also the ~13 of 33 per frame that land in the GE and vblank
 * waits and cost idle time, not frame work: b3 on a PSP-3008 estimated 420..635 us for an A/B of +287 us; the
 * same captures recounted give 275..405.
 *
 * Build 5: the memory and Memory Stick counters (sprof2_wrap.c, linker wraps) and two scenarios:
 *   THREADS  PRESENT-like frame + a registered worker thread (priority 0x18) that spins 3 ms and sleeps 7 ms
 *            inside a marked wait: sampled thread shares against the kernel's run clocks, per frame (PC side);
 *   MEMIO    every frame 20 mallocs (64..672 B, 7360 B) and 19 frees (one leaks), every 10th frame a 128 KB
 *            read of this EBOOT (open, read, close): the counters must be exact.
 * The IO scenario's read is no longer marked by hand: the wraps mark every I/O call of a registered thread.
 *
 * Build 6: the hardware counters (sprof2_hw.c, write-table item K3, owner-approved 2026-12-10): the counter block
 * read from user mode through the window, per frame (8 words) and per zone (cycles, stall, I-miss, D-miss). The
 * build 5 scenarios run with the counters attached; then hwtests.c runs H1-H4 and H7. H5 is the close on the exit
 * paths (X and HOME).
 *
 * Build 7: the kernel-snapshot fallback is removed from sprof2_hw.c, and with it H6 (L held). On a PSP-1000 build 6
 * passed every window test (H1-H5, H7) in runs A and B; run C (H6) read nothing, because the bench attached the
 * fallback without its flag, and one of its two attempts powered the console off with only empty kuKernelCall
 * round trips (one per frame) on the kernel side. No path now calls the kernel per frame.
 *
 * Build 8: sprof2 capture version 3 against known answers (pipetests.c): G1, a GEDIAG run with two toggles whose
 * effect is known (half the sprites; a 1-pixel scissor = the fill share), and P1 / P2, a real CPU/GE pipeline
 * (GE-bound and CPU-bound) for the overlap formula. Each test is its own scene (sprof_scene); run-header notes;
 * the crash-safe session log (session.txt, WATCH.TXT).
 * Every kernel access is in sprof2_hw.c; build.sh checks the linked ELF with tools/hwcheck.py.
 */
#ifndef PROFV2_H
#define PROFV2_H

#include <stdint.h>

#define BUILD_NUM 8
#define LOG_FILE  "profv2_log.txt"

#define SCR_W          480
#define SCR_H          272
#define BUF_W          512
#define VRAM_UNCACHED  0x44000000u
#define FB0_OFS        0x000000u      /* GE draw buffer, 5650 */
#define FB1_OFS        0x088000u      /* text screen, 8888, the one displayed */

#define C_WHITE  0xFFFFFFFFu
#define C_GREEN  0xFF00FF00u
#define C_YELLOW 0xFF00FFFFu
#define C_RED    0xFF4040FFu
#define C_GREY   0xFFA0A0A0u
#define C_CYAN   0xFFFFFF00u

extern char g_dir[256];
extern volatile int g_exit;
extern volatile uint32_t g_sink;

uint32_t now_us(void);
double cpu_mhz_measure(void);          /* clock.c */
double cpu_mhz_windowed(void);
double cpu_mhz_measure_once(void);
void spin_cycles(uint32_t n);          /* gfx.c: about n cycles of dependent addu */
double spin_calibrate(void);           /* gfx.c: spin iterations per microsecond, timed at boot */
void spin_us(uint32_t us);             /* gfx.c: about `us` microseconds of spin, from the calibration */

/* scenario parameters */
typedef struct {
	const char *name;
	uint32_t physics_us, ai_us, ai_us_odd;   /* odd frames use ai_us_odd when non-zero */
	uint32_t sprites;
	uint32_t io_every;                 /* 0 = no IO */
	int expect_verdict;                /* SPROF_VERDICT_* */
	uint32_t mem;                      /* 1 = the MEMIO allocation pattern every frame */
	uint32_t threads;                  /* 1 = a registered worker thread runs during the scenario */
} Scenario;

/* gfx.c: the frame's GE work and the waits (not instrumented) */
void gfx_init(void);
void gfx_build(uint32_t sprites);      /* sceGuStart .. draws .. sceGuFinish */
void gfx_build_ex(uint32_t sprites, int scissor1);   /* build 8: optionally a 1-pixel scissor */
void gfx_ge_wait(void);                /* sceGuSync */
void gfx_vblank_wait(void);            /* sceDisplayWaitVblankStart */
void gfx_swap(void);
int gfx_io_read(void);                 /* 128 KB read of this EBOOT, returns bytes */

/* game.c, two builds */
uint32_t game_frame_on(const Scenario *s, uint32_t frame, uint32_t *work_us);
uint32_t game_frame_off(const Scenario *s, uint32_t frame, uint32_t *work_us);
void *game_fn_on(int which);           /* 0 physics, 1 ai, 2 build: addresses for the device-side C6 */
void game_worker_busy_on(uint32_t us); /* the worker's instrumented busy part (THREADS) */
void game_mem_release_on(void);        /* frees what MEMIO leaked on purpose */
#define MEM_ALLOCS 20
#define MEM_FREES  19
#define MEM_BYTES  7360u               /* 64 + 96 + ... + 672 */
#define IO_CALLS   3u                  /* open, read, close */
#define IO_BYTES   131072u

/* hwtests.c (build 6) */
typedef struct { int state, h1, h2, h3, h4, h7, cap_h1, cap_h2, cap_h3, cap_h4, cap_h7; } HwResult;
extern HwResult g_hw;
void hw_tests_run(void);
/* pipetests.c (build 8) */
typedef struct { int g1, p1, p2; } PipeResult;
extern PipeResult g_pipe;
void pipe_tests_run(void);

void log_init(const char *dir);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int log_flush(void);

#endif
