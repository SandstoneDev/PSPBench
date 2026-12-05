/*
 * The main throughput table: 21 tests of how many triangles per second the GE draws.
 *
 * Each test draws a carpet of triangle strips (mesh.c) with one combination of vertex
 * format, triangle size, texture, lighting, buffers and memory placement. README.md
 * explains every row in plain words. The IDs, descriptions and order below are part of
 * the log format: change them only together with the tools that read the logs.
 *
 * Per test: set the clock, measure the CPU loop, build the carpet and bake one pass,
 * warm up once, then RUNS timed runs of TRI_TARGET_RUN triangles (~12M) each. After the
 * runs the coverage probe reads the frame, and the picture stays on screen for 0.5 s.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gebench.h"

const Test g_tests[] = {
	/* id      desc                              format       cell  other settings */
	{ "A",   "geometry only, all culled",      FMT_S16,     2, .all_culled = 1 },
	{ "B",   "MAIN: visible 2px tris",         FMT_S16,     2 },
	{ "B1",  "sub-pixel 0.5px tris",           FMT_S16,     1 },
	{ "C",   "8B vertex + T8 texture",         FMT_UV8_S16, 2, .texture = TEX_SMALL_VRAM },
	{ "D",   "SPP 10B vertex + texture",       FMT_SPP10,   2, .texture = TEX_SMALL_VRAM },
	{ "D8",  "SPP 10B, fb8888 + depth",        FMT_SPP10,   2, .texture = TEX_SMALL_VRAM, .fb_8888 = 1, .depth = 1 },
	{ "E",   "float 36B vertex + texture",     FMT_FLOAT36, 2, .texture = TEX_SMALL_VRAM },
	{ "F",   "float 36B + GE light",           FMT_FLOAT36, 2, .texture = TEX_SMALL_VRAM, .light = 1 },
	{ "G",   "SPP 10B indexed u16",            FMT_SPP10,   2, .texture = TEX_SMALL_VRAM, .indexed = 1 },
	{ "H",   "SPP 10B from main RAM",          FMT_SPP10,   2, .texture = TEX_SMALL_VRAM, .verts_in_ram = 1 },
	{ "I",   "B at bus 111MHz",                FMT_S16,     2, .slow_clock = 1 },
	{ "J4",  "8px tris",                       FMT_S16,     4 },
	{ "J8",  "32px tris",                      FMT_S16,     8 },
	{ "J16", "128px tris",                     FMT_S16,    16 },
	/* the geometry tests again, vertices in main RAM */
	{ "AR",  "A, verts in RAM",                FMT_S16,     2, .all_culled = 1, .verts_in_ram = 1 },
	{ "BR",  "B, verts in RAM",                FMT_S16,     2, .verts_in_ram = 1 },
	{ "B1R", "B1, verts in RAM",               FMT_S16,     1, .verts_in_ram = 1 },
	/* texture x vertex placement, with a texture that does NOT fit the texture cache */
	{ "T1",  "SPP10 tex256 VRAM, verts VRAM",  FMT_SPP10,   2, .texture = TEX_BIG_VRAM },
	{ "T2",  "SPP10 tex256 VRAM, verts RAM",   FMT_SPP10,   2, .texture = TEX_BIG_VRAM, .verts_in_ram = 1 },
	{ "T3",  "SPP10 tex256 RAM, verts VRAM",   FMT_SPP10,   2, .texture = TEX_BIG_RAM },
	{ "T4",  "SPP10 tex256 RAM, verts RAM",    FMT_SPP10,   2, .texture = TEX_BIG_RAM, .verts_in_ram = 1 },
};
const int g_num_tests = (int)(sizeof(g_tests) / sizeof(g_tests[0]));

Result g_results[sizeof(g_tests) / sizeof(g_tests[0])];

static int compare_double(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;
	return (x > y) - (x < y);
}

double best_of(const Result *r)
{
	double best = 0;
	int i;
	for (i = 0; i < RUNS; ++i)
		if (r->mtris[i] > best) best = r->mtris[i];
	return best;
}

double median_of(const Result *r)
{
	double sorted[RUNS];
	memcpy(sorted, r->mtris, sizeof(sorted));
	qsort(sorted, RUNS, sizeof(double), compare_double);
	return sorted[RUNS / 2];
}

/*
 * Builds the carpet of test t (in VRAM, or in main RAM for verts_in_ram), adds the
 * index array for indexed tests, fills the pass geometry in r and bakes g_pass_list.
 */
void prepare_test(const Test *t, Result *r)
{
	unsigned char *verts;
	unsigned short *indices = NULL;
	unsigned int bytes;

	if (t->verts_in_ram) {
		verts = g_ram_mesh;
		bytes = build_carpet(verts, t->format, t->cell, &r->strips, &r->verts_per_strip);
		/* The GE reads main RAM directly, not through the CPU cache. */
		sceKernelDcacheWritebackInvalidateRange(verts, bytes);
	} else {
		verts = (unsigned char *)(VRAM_UNCACHED + MESH_OFS);
		bytes = build_carpet(verts, t->format, t->cell, &r->strips, &r->verts_per_strip);
	}
	if (t->indexed) {
		/* One index array 0..n-1, shared by every strip, right after the vertices in VRAM. */
		int i;
		unsigned int index_ofs = (MESH_OFS + bytes + 15) & ~15u;
		indices = (unsigned short *)(VRAM_UNCACHED + index_ofs);
		for (i = 0; i < r->verts_per_strip; ++i) indices[i] = (unsigned short)i;
		bytes += r->verts_per_strip * 2;
	}
	r->bytes = bytes;
	r->tris_per_pass = r->strips * (r->verts_per_strip - 2);
	r->passes = TRI_TARGET_RUN / r->tris_per_pass;
	if (r->passes < 1) r->passes = 1;
	bake_pass(t->format, verts, indices, r->strips, r->verts_per_strip);
}

static void run_test(int i)
{
	const Test *t = &g_tests[i];
	Result *r = &g_results[i];
	char status[64];
	int face = face_for(t);
	int k;

	snprintf(status, sizeof(status), "running %s (%d/%d)...", t->id, i + 1, g_num_tests);
	print_main_table(i, status);

	set_clock(t->slow_clock);
	r->cpu_mhz = scePowerGetCpuClockFrequencyInt();
	r->bus_mhz = scePowerGetBusClockFrequencyInt();
	r->cpu_loop_us = cpu_loop_us();

	prepare_test(t, r);
	apply_state(t, face);
	timed_run(1);   /* warm-up */

	for (k = 0; k < RUNS; ++k) {
		SceInt64 us;
		apply_state(t, face);
		us = timed_run(r->passes);
		r->ms[k] = (double)us / 1000.0;
		r->mtris[k] = us > 0 ? ((double)r->tris_per_pass * r->passes) / (double)us : 0.0;
	}
	r->coverage = coverage(t->fb_8888);
	set_clock(0);
	show_render_target(t->fb_8888, 30);   /* show the test's picture for 30 frames (0.5 s) */
}

/* Runs the whole table, then writes it to the screen and the log. */
void run_throughput(void)
{
	int i;
	memset(g_results, 0, sizeof(g_results));
	make_small_texture();
	make_big_texture();   /* sampler check V4 and cost row M8 overwrite part of it */
	pspDebugScreenClear();
	calibrate_face();
	for (i = 0; i < g_num_tests && !g_exit; ++i)
		run_test(i);
	print_main_table(g_num_tests, "done");
	write_main_log();
}
