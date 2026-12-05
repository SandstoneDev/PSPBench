/*
 * Does the card slow down when something else is busy? Both rows repeat S64K
 * (sequential 64 KB reads) while a load runs, so compare them with S64K.
 *
 * LG: the GE draws full-screen sprites textured from main RAM, so it competes for the
 *     same memory bus the card's DMA writes into. The GE work is queued before the reads
 *     and must outlast them (ge_busy_whole_io=1 in the log confirms it did).
 * LC: a lower-priority thread copies memory. It only runs while the main thread is
 *     blocked, so "cpu_free_while_reading" says how much CPU a blocking sceIoRead leaves.
 */
#include <pspkernel.h>
#include <pspgu.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "msbench.h"

#define READ_BLOCK (64u << 10)

/* ------------------------------------------------------------------ GE load */

static unsigned int __attribute__((aligned(16))) s_ge_setup_list[4096];
static unsigned int __attribute__((aligned(16))) s_ge_pass_list[1024];
static unsigned int __attribute__((aligned(16))) s_ge_kick_list[16384];
static short __attribute__((aligned(16))) s_sprite[2 * 5];   /* two vertices: u, v, x, y, z */
static unsigned int *s_texture;                              /* 256x256 8888, in main RAM */

#define SPRITES_PER_PASS 32
#define MAX_PASSES 1000
/*
 * 32 full-screen sprites are 4.18 Mpx; even at Sony's 664 Mpx/s fill peak that is >= 6.3 ms.
 * A faster pass means the GE is not real (PPSSPP executes lists lazily). There we keep the
 * load tiny, because thousands of passes made the host GPU time out ("device lost").
 */
#define PLAUSIBLE_PASS_US 2000
#define PASSES_IF_IMPLAUSIBLE 8

static int prepare_ge_load(void)
{
	int x, y;
	if (!s_texture)
		s_texture = (unsigned int *)memalign(16, 256 * 256 * 4);
	if (!s_texture)
		return 0;
	for (y = 0; y < 256; ++y)
		for (x = 0; x < 256; ++x)
			s_texture[y * 256 + x] = 0xFF000000u | ((unsigned)(x ^ y) << 16) | ((unsigned)x << 8) | (unsigned)y;
	/* one sprite from (0,0) to the screen's corner, texture coordinates 0..256 */
	s_sprite[0] = 0;   s_sprite[1] = 0;   s_sprite[2] = 0;        s_sprite[3] = 0;        s_sprite[4] = 0;
	s_sprite[5] = 256; s_sprite[6] = 256; s_sprite[7] = SCREEN_W; s_sprite[8] = SCREEN_H; s_sprite[9] = 0;
	sceKernelDcacheWritebackAll();          /* the GE reads RAM directly, not through the CPU cache */

	sceGuStart(GU_DIRECT, s_ge_setup_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)GE_TARGET_OFS, FRAME_STRIDE);
	sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
	sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
	sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_TRUE);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(GU_PSM_8888, 0, 0, 0);       /* linear (not swizzled) layout: many texture-cache misses */
	sceGuTexImage(0, 256, 256, 256, s_texture);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexFlush();
	sceGuFinish();
	sceGuSync(0, 0);

	/* one "pass" = a call list of 32 sprites; the load is that list called many times */
	sceGuStart(GU_CALL, s_ge_pass_list);
	for (x = 0; x < SPRITES_PER_PASS; ++x)
		sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, s_sprite);
	sceGuFinish();
	return 1;
}

/* Queues `passes` passes and returns at once: the GE starts working when sceGuFinish hands the list over. */
static void start_ge_load(int passes)
{
	int i;
	sceGuStart(GU_DIRECT, s_ge_kick_list);
	for (i = 0; i < passes; ++i)
		sceGuCallList(s_ge_pass_list);
	sceGuFinish();
}

static unsigned int measure_pass_us(void)
{
	unsigned int t0 = now_us(), pass_us;
	start_ge_load(4);
	sceGuSync(0, 0);
	pass_us = (now_us() - t0) / 4;
	return pass_us ? pass_us : 1;
}

void test_read_under_ge_load(Row *row)
{
	unsigned int ge_wait[RUNS], ge_total[RUNS], pass_us, reads_us;
	Row *baseline = row_by_id("S64K");
	char path[256];
	int k, passes, implausible;
	SceUID fd;

	row->bytes = seq_run_bytes(READ_BLOCK);
	row->ops = row->bytes / READ_BLOCK;
	if (!prepare_ge_load()) {
		row_fail(row, ERR_SHORT);
		return;
	}

	/* enough passes to keep the GE busy for about twice the reads' expected time */
	pass_us = measure_pass_us();
	reads_us = (baseline && baseline->runs_done) ? median_us(baseline) : 500000u;
	passes = (int)((2u * reads_us) / pass_us) + 1;
	if (passes > MAX_PASSES)
		passes = MAX_PASSES;
	implausible = pass_us < PLAUSIBLE_PASS_US;
	if (implausible && passes > PASSES_IF_IMPLAUSIBLE)
		passes = PASSES_IF_IMPLAUSIBLE;

	data_path(path, "big.bin");
	fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0) {
		row_fail(row, fd);
		return;
	}
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int start = (k * row->bytes) % BIG_FILE_SIZE, t_kick, t_reads_done;
		if (start + row->bytes > BIG_FILE_SIZE)
			start = 0;
		t_kick = now_us();
		start_ge_load(passes);
		row_run_done(row, k, timed_seq_read(row, fd, start, row->bytes, READ_BLOCK, g_io_buf));
		t_reads_done = now_us();
		sceGuSync(0, 0);                       /* the GE must still be busy here, or it did not cover the reads */
		ge_wait[k] = now_us() - t_reads_done;
		ge_total[k] = now_us() - t_kick;
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	sceIoClose(fd);
	if (row->runs_done == 0)
		return;

	{
		unsigned int total_med = median_of(ge_total, row->runs_done);
		unsigned int wait_med = median_of(ge_wait, row->runs_done);   /* sorted now: ge_wait[0] is the smallest */
		int busy_whole_io = ge_wait[0] > 1000;                        /* the GE outlasted the reads in every run */
		snprintf(row->extra, sizeof(row->extra),
		         "ge_pass_us=%u passes=%d ge_alone_us=%u ge_total_med_us=%u ge_wait_after_io_med_us=%u "
		         "ge_busy_whole_io=%d ge_timing_implausible=%d",
		         pass_us, passes, pass_us * passes, total_med, wait_med, busy_whole_io, implausible);
	}
	if (implausible)
		row_fail(row, ERR_GE_IMPLAUSIBLE);
}

/* ------------------------------------------------------------------ CPU load */

#define HOG_COPY_SIZE (512u << 10)
#define HOG_PRIORITY  0x30           /* below main (0x20): it runs only while main is blocked */

static unsigned char *s_hog_src, *s_hog_dst;
static volatile int s_hog_stop = 0;
static volatile unsigned int s_hog_kib = 0;   /* KiB copied so far */

static int hog_thread(SceSize args, void *argp)
{
	while (!s_hog_stop) {
		unsigned int offset;
		for (offset = 0; offset < HOG_COPY_SIZE && !s_hog_stop; offset += 65536) {
			memcpy(s_hog_dst + offset, s_hog_src + offset, 65536);
			s_hog_kib += 64;
		}
	}
	return 0;
}

static SceUID hog_start(void)
{
	SceUID thread;
	s_hog_stop = 0;
	s_hog_kib = 0;
	thread = sceKernelCreateThread("hog", hog_thread, HOG_PRIORITY, 0x4000, THREAD_ATTR_USER, 0);
	if (thread >= 0)
		sceKernelStartThread(thread, 0, 0);
	return thread;
}

/* Waiting for the thread blocks main, which lets the lower-priority hog run, see the flag and exit. */
static void hog_stop(SceUID thread)
{
	s_hog_stop = 1;
	if (thread >= 0) {
		sceKernelWaitThreadEnd(thread, NULL);
		sceKernelDeleteThread(thread);
	}
}

/* The hog's speed with the CPU to itself: main sleeps 300 ms. */
static double hog_speed_alone(Row *row)
{
	unsigned int t0, kib, us;
	SceUID thread = hog_start();
	if (thread < 0) {
		row_fail(row, thread);
		return -1.0;
	}
	t0 = now_us();
	sceKernelDelayThread(300000);
	kib = s_hog_kib;
	us = now_us() - t0;
	hog_stop(thread);
	return us ? (kib / 1024.0) / (us / 1e6) : 0.0;
}

void test_read_under_cpu_load(Row *row)
{
	unsigned int kib_during[RUNS];
	double alone_mibs, during_mibs;
	char path[256];
	SceUID fd, thread;
	int k;

	if (!s_hog_src)
		s_hog_src = (unsigned char *)memalign(64, HOG_COPY_SIZE);
	if (!s_hog_dst)
		s_hog_dst = (unsigned char *)memalign(64, HOG_COPY_SIZE);
	if (!s_hog_src || !s_hog_dst) {
		row_fail(row, ERR_SHORT);
		return;
	}
	alone_mibs = hog_speed_alone(row);
	if (alone_mibs < 0)
		return;

	data_path(path, "big.bin");
	row->bytes = seq_run_bytes(READ_BLOCK);
	row->ops = row->bytes / READ_BLOCK;
	fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0) {
		row_fail(row, fd);
		return;
	}
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int start = (k * row->bytes) % BIG_FILE_SIZE;
		if (start + row->bytes > BIG_FILE_SIZE)
			start = 0;
		thread = hog_start();
		if (thread < 0) {
			row_fail(row, thread);
			break;
		}
		row_run_done(row, k, timed_seq_read(row, fd, start, row->bytes, READ_BLOCK, g_io_buf));
		kib_during[k] = s_hog_kib;
		hog_stop(thread);
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	sceIoClose(fd);
	if (row->runs_done == 0)
		return;

	{
		unsigned int reads_us = median_us(row);
		unsigned int kib = median_of(kib_during, row->runs_done);
		during_mibs = reads_us ? (kib / 1024.0) / (reads_us / 1e6) : 0.0;
	}
	snprintf(row->extra, sizeof(row->extra),
	         "hog pri 0x30 memcpy: alone=%.1fMiB/s during_io=%.1fMiB/s cpu_free_while_reading=%.0f%%",
	         alone_mibs, during_mibs, alone_mibs > 0 ? 100.0 * during_mibs / alone_mibs : 0.0);
}
