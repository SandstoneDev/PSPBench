/*
 * report.c - what the user sees and keeps.
 *
 *  - 7 on-screen pages (text on an 8888 frame buffer via pspDebugScreen);
 *  - membench_log.txt, appended ONCE at the end of a run (Memory Stick
 *    writes during a benchmark would disturb it); tools/mktables.py parses
 *    this exact format, so change both together;
 *  - BMP screenshots of the page on screen (SELECT), as proof of a result.
 */
#include "bench.h"
#include <pspdebug.h>
#include <psppower.h>
#include <pspge.h>
#include <pspsysmem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static int current_page = 0;
static char status_line[96] = "";
static char note_line[64] = "";      /* bottom line: e.g. "saved shot001.bmp" */

/* ------------------------------------------------------------------ statistics */

float max_f(const float *v, int n) { float b = v[0]; int i; for (i = 1; i < n; ++i) if (v[i] > b) b = v[i]; return b; }
float min_f(const float *v, int n) { float b = v[0]; int i; for (i = 1; i < n; ++i) if (v[i] < b) b = v[i]; return b; }

static int cmp_float(const void *a, const void *b)
{
	float x = *(const float *)a, y = *(const float *)b;
	return (x > y) - (x < y);
}

float median_f(const float *v, int n)
{
	float t[8];
	memcpy(t, v, sizeof(float) * (unsigned)n);
	qsort(t, (unsigned)n, sizeof(float), cmp_float);
	return t[n / 2];
}

/* ------------------------------------------------------------------ screen */

/* Prints one line padded with spaces, so a shorter line fully overwrites a
 * longer one from the previous redraw (the screen is not cleared between). */
#define LINE_W 60
static void line(const char *fmt, ...)
{
	char buf[128];
	int n;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	n = (int)strlen(buf);
	if (n > LINE_W) n = LINE_W;
	while (n < LINE_W) buf[n++] = ' ';
	buf[n] = 0;
	pspDebugScreenPrintf("%s\n", buf);
}

/* Six characters: best MB/s, or why there is no number. */
static void cell_text(const CellResult *c, char *out, unsigned outsize)
{
	float best;
	switch (c->status) {
	case ST_PENDING: snprintf(out, outsize, "     ."); return;
	case ST_NA:      snprintf(out, outsize, "     -"); return;
	case ST_BAD:     snprintf(out, outsize, "   BAD"); return;
	case ST_ERR:     snprintf(out, outsize, "   ERR"); return;
	}
	best = max_f(c->mbs, RUNS);
	if (best >= 99999.5f) snprintf(out, outsize, "  >99k");   /* keeps a separating space (emulator only) */
	else snprintf(out, outsize, best >= 99.95f ? "%6.0f" : "%6.1f", best);
}

static void show_route_table(int ri)
{
	const Route *r = &routes[ri];
	char text[128], cell[16];
	int m, si;

	line("%s  MB/s, best of %d%s", r->title, RUNS, r->hot ? " (repeat in L1)" : " (cold, 1MB walk)");
	strcpy(text, "method");
	for (si = 0; si < NSIZES; ++si) { snprintf(cell, sizeof(cell), "%6s", size_name[si]); strcat(text, cell); }
	line("%s", text);
	for (m = 0; m < NMETH; ++m) {
		if (!method_applies(r, m)) continue;
		snprintf(text, sizeof(text), "%-6s", method_name[m]);
		for (si = 0; si < NSIZES; ++si) { cell_text(&copy_results[ri][m][si], cell, sizeof(cell)); strcat(text, cell); }
		line("%s", text);
	}
	strcpy(text, " best ");
	for (si = 0; si < NSIZES; ++si) {
		int w = best_method(ri, si);
		snprintf(cell, sizeof(cell), "%6s", w >= 0 ? method_name[w] : "-");
		strcat(text, cell);
	}
	line("%s", text);
}

static void show_read_and_latency(void)
{
	int i;
	line("READ MB/s, 1MB sweep, best of %d", RUNS);
	line("method            RAM    VRAM");
	for (i = 0; i < NREAD; ++i)
		line("%-14s %7.1f %7.1f", read_name[i], max_f(read_results[i][MEM_RAM], RUNS), max_f(read_results[i][MEM_VRAM], RUNS));
	line("");
	line("LATENCY per dependent load, best of %d", RUNS);
	line("test      ns   cycles  region");
	for (i = 0; i < NLAT; ++i) {
		float ns = min_f(latency_results[i], RUNS);
		if (ns <= 0.0f) line("%-6s %6s %7s  %s", latency_tests[i].id, ".", "", latency_tests[i].desc);
		else line("%-6s %6.1f %7.1f  %s", latency_tests[i].id, ns, ns * g_cpu_mhz / 1000.0f, latency_tests[i].desc);
	}
}

static void show_contention(int load)
{
	const GeLoadInfo *g = &ge_loads[load];
	float ge_alone = median_f(contention[load][H_BLOCK].ge_mtris, CRUNS);
	int h;

	line("GE %s: %s", g->id, g->desc);
	line("  %d tris/pass x %d passes, cov %.1f%%", g->tris_per_pass, g->passes, g->coverage);
	line("cpu op         soloMB  +GE MB cpu x  GE Mt/s  GE x");
	for (h = 0; h < NHAMMER; ++h) {
		const ContentionResult *c = &contention[load][h];
		int moves_bytes = (h >= H_RAM_READ);
		float alone = moves_bytes ? median_f(cpu_alone[h], CRUNS) : 0.0f;
		float with_ge = moves_bytes ? median_f(c->cpu_mbs, CRUNS) : 0.0f;
		float ge = median_f(c->ge_mtris, CRUNS);
		int nvalid = c->valid[0] + c->valid[1] + c->valid[2];
		char a[12] = "     -", b[12] = "     -", x[12] = "    -", gm[12] = "      .", gx[12] = "    -";

		if (alone > 0.0f) snprintf(a, sizeof(a), "%6.1f", alone);
		if (with_ge > 0.0f) snprintf(b, sizeof(b), "%6.1f", with_ge);
		if (alone > 0.0f && with_ge > 0.0f) snprintf(x, sizeof(x), "%5.2f", with_ge / alone);
		if (ge > 0.0f) snprintf(gm, sizeof(gm), "%7.2f", ge);
		if (ge > 0.0f && ge_alone > 0.0f) snprintf(gx, sizeof(gx), "%5.2f", ge / ge_alone);
		line("%-13s %s %s %s %s %s%s", hammer_name[h], a, b, x, gm, gx, (nvalid < CRUNS && ge > 0.0f) ? " ?" : "");
	}
}

static void show_info(void)
{
	line("sceKernelMemcpy %s (ret %08X), Memset %s (ret %08X)",
		g_kern_copy_ok ? "ok" : "FAIL", g_kern_copy_ret, g_kern_set_ok ? "ok" : "FAIL", g_kern_set_ret);
	line("free mem %u KB (max blk %u KB), eDRAM %u KB", g_free_total / 1024, g_free_max / 1024, sceGeEdramGetSize() / 1024);
	line("cpu loop us: start %u  mid %u  end %u", g_loop_us[0], g_loop_us[1], g_loop_us[2]);
	line("MB = 10^6 bytes. -: n/a  .: pending  ?: some runs invalid");
}

void report_redraw(void)
{
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(0xFFFFFFFF);
	line("MEMBENCH b%d cpu %.0fMHz(loop %uus) rep %d/%d%s p%d/%d", BUILD_NUM, g_cpu_mhz, g_loop_us[0],
		scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(),
		g_keep_clocks ? " KEEP" : "", current_page + 1, NPAGES);
	pspDebugScreenSetTextColor(g_done ? 0xFF00FF00 : 0xFF00FFFF);   /* green when done, yellow while running */
	line("%s", status_line);
	pspDebugScreenSetTextColor(0xFFFFFFFF);
	switch (current_page) {
	case 0: show_route_table(0); line(""); show_route_table(1); break;
	case 1: show_route_table(2); line(""); show_route_table(3); break;
	case 2: show_route_table(4); line(""); show_route_table(5); break;
	case 3: show_route_table(6); line(""); show_route_table(7); break;
	case 4: show_read_and_latency(); break;
	case 5: show_contention(L_GEO_RAM); line(""); show_contention(L_GEO_VRAM); break;
	case 6: show_contention(L_FILL); line(""); show_info(); break;
	}
	if (g_done) line("L/R page  SELECT screenshot  START rerun  HOME quit");
	if (note_line[0]) line("%s", note_line);
}

int report_page(void) { return current_page; }

void report_show_page(int page)
{
	if (page != current_page) {
		current_page = page;
		pspDebugScreenClear();
	}
	note_line[0] = 0;
	report_redraw();
}

void report_status(int page, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(status_line, sizeof(status_line), fmt, ap);
	va_end(ap);
	report_show_page(page);
}

/* ------------------------------------------------------------------ screenshot */

/*
 * Saves the text screen as shotNNN.bmp next to the EBOOT (first free NNN).
 * 480x272, 24-bit, rows bottom-up as BMP requires. The frame buffer holds
 * 8888 pixels as 0xAABBGGRR (red in the low byte); BMP wants B, G, R.
 * The whole file is built in memory and written with one fwrite.
 * Returns NNN, or -1.
 */
#define BMP_HEADER 54
#define BMP_ROW (SCR_W * 3)               /* 1440, already a multiple of 4 */
#define BMP_SIZE (BMP_HEADER + BMP_ROW * SCR_H)

static void put_le32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static void put_le16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }

static int next_free_shot(char *name, unsigned size)
{
	int i;
	for (i = 0; i < 1000; ++i) {
		FILE *f;
		snprintf(name, size, "shot%03d.bmp", i);
		f = fopen(name, "rb");
		if (!f) return i;
		fclose(f);
	}
	return -1;
}

int report_save_screenshot(void)
{
	const unsigned *fb = (const unsigned *)(VRAM_UNCACHED + TEXT_FB_OFS);
	unsigned char *bmp, *row;
	char name[32];
	int idx, x, y;
	FILE *f;
	size_t written;

	idx = next_free_shot(name, sizeof(name));
	if (idx < 0) return -1;
	bmp = (unsigned char *)malloc(BMP_SIZE);
	if (!bmp) return -1;

	memset(bmp, 0, BMP_HEADER);
	bmp[0] = 'B'; bmp[1] = 'M';
	put_le32(bmp + 2, BMP_SIZE);
	put_le32(bmp + 10, BMP_HEADER);     /* pixel data offset   */
	put_le32(bmp + 14, 40);             /* BITMAPINFOHEADER    */
	put_le32(bmp + 18, SCR_W);
	put_le32(bmp + 22, SCR_H);          /* positive: bottom-up */
	put_le16(bmp + 26, 1);              /* planes              */
	put_le16(bmp + 28, 24);             /* bits per pixel      */
	put_le32(bmp + 34, BMP_ROW * SCR_H);
	put_le32(bmp + 38, 2835);           /* 72 dpi              */
	put_le32(bmp + 42, 2835);

	for (y = 0; y < SCR_H; ++y) {
		const unsigned *src = fb + (SCR_H - 1 - y) * BUF_W;
		row = bmp + BMP_HEADER + y * BMP_ROW;
		for (x = 0; x < SCR_W; ++x) {
			unsigned px = src[x];
			row[x * 3 + 0] = (unsigned char)(px >> 16);   /* B */
			row[x * 3 + 1] = (unsigned char)(px >> 8);    /* G */
			row[x * 3 + 2] = (unsigned char)px;           /* R */
		}
	}

	f = fopen(name, "wb");
	written = f ? fwrite(bmp, 1, BMP_SIZE, f) : 0;
	if (f) fclose(f);
	free(bmp);
	if (written != BMP_SIZE) {
		snprintf(note_line, sizeof(note_line), "screenshot FAILED (%s)", name);
		report_redraw();
		return -1;
	}
	snprintf(note_line, sizeof(note_line), "saved %s", name);
	report_redraw();          /* after the capture, so the note is not in the picture */
	return idx;
}

/* ------------------------------------------------------------------ log */

static void log_copy_cells(FILE *f)
{
	static const char *const status_name[] = { "PEND", "OK", "BAD", "ERR", "NA" };
	int ri, m, si, k;
	fprintf(f, "## copy/set: route;title;method;size;status;bad_words");
	for (k = 0; k < RUNS; ++k) fprintf(f, ";mbs_%d", k);
	fprintf(f, ";best;median;cpb_best;first_bad_word;got;expected\n");
	for (ri = 0; ri < NROUTES; ++ri)
		for (m = 0; m < NMETH; ++m)
			for (si = 0; si < NSIZES; ++si) {
				const CellResult *c = &copy_results[ri][m][si];
				float best = max_f(c->mbs, RUNS);
				if (c->status == ST_NA) continue;
				fprintf(f, "%s;%s;%s;%u;%s;%u", routes[ri].id, routes[ri].title, method_name[m], test_sizes[si],
					status_name[c->status], c->bad_words);
				for (k = 0; k < RUNS; ++k) fprintf(f, ";%.2f", c->mbs[k]);
				fprintf(f, ";%.2f;%.2f;%.3f", best, median_f(c->mbs, RUNS), best > 0.0f ? g_cpu_mhz / best : 0.0f);
				if (c->bad_words) fprintf(f, ";%u;%08X;%08X\n", c->bad_idx, c->bad_got, c->bad_expect);
				else fprintf(f, ";-;-;-\n");
			}
}

static void log_winners(FILE *f)
{
	int ri, si, m;
	fprintf(f, "## winners: route;size;method;best_mbs;runner_up;runner_up_mbs\n");
	for (ri = 0; ri < NROUTES; ++ri)
		for (si = 0; si < NSIZES; ++si) {
			int w = best_method(ri, si), second = -1;
			float second_mbs = 0.0f;
			if (w < 0) continue;
			for (m = 0; m < NMETH; ++m) {
				const CellResult *c = &copy_results[ri][m][si];
				if (m != w && c->status == ST_OK && max_f(c->mbs, RUNS) > second_mbs) {
					second_mbs = max_f(c->mbs, RUNS);
					second = m;
				}
			}
			fprintf(f, "%s;%u;%s;%.2f;%s;%.2f\n", routes[ri].id, test_sizes[si], method_name[w],
				max_f(copy_results[ri][w][si].mbs, RUNS), second >= 0 ? method_name[second] : "-", second_mbs);
		}
}

static void log_read_latency(FILE *f)
{
	int i, mem;
	fprintf(f, "## read: method;mem;best_mbs;median_mbs;cpb_best\n");
	for (i = 0; i < NREAD; ++i)
		for (mem = MEM_RAM; mem <= MEM_VRAM; ++mem) {
			float best = max_f(read_results[i][mem], RUNS);
			fprintf(f, "%s;%s;%.2f;%.2f;%.3f\n", read_name[i], mem == MEM_VRAM ? "VRAM" : "RAM", best,
				median_f(read_results[i][mem], RUNS), best > 0.0f ? g_cpu_mhz / best : 0.0f);
		}
	fprintf(f, "## latency: id;desc;bytes;loads;best_ns;median_ns;best_cycles\n");
	for (i = 0; i < NLAT; ++i) {
		float best = min_f(latency_results[i], RUNS);
		fprintf(f, "%s;%s;%u;%d;%.2f;%.2f;%.2f\n", latency_tests[i].id, latency_tests[i].desc, latency_tests[i].bytes,
			CHASE_LOADS, best, median_f(latency_results[i], RUNS), best * g_cpu_mhz / 1000.0f);
	}
}

static void log_contention(FILE *f)
{
	int l, h;
	fprintf(f, "## ge_loads: id;desc;tris_per_pass;passes;vertex_bytes;cov_pct\n");
	for (l = 0; l < NLOADS; ++l)
		fprintf(f, "%s;%s;%d;%d;%u;%.2f\n", ge_loads[l].id, ge_loads[l].desc, ge_loads[l].tris_per_pass,
			ge_loads[l].passes, ge_loads[l].bytes, ge_loads[l].coverage);
	fprintf(f, "## cpu_solo: hammer;mbs_0;mbs_1;mbs_2;median (16KB chunks, 150ms)\n");
	for (h = H_RAM_READ; h < NHAMMER; ++h)
		fprintf(f, "%s;%.2f;%.2f;%.2f;%.2f\n", hammer_name[h], cpu_alone[h][0], cpu_alone[h][1], cpu_alone[h][2],
			median_f(cpu_alone[h], CRUNS));
	fprintf(f, "## contention: load;hammer;valid_0..2;chunks_0..2;cpu_mbs_0..2;cpu_median;cpu_ratio_vs_solo;"
		"ge_mt_0..2;ge_median;ge_ratio_vs_block;end_0..2;busy_peek_0..2\n");
	for (l = 0; l < NLOADS; ++l)
		for (h = 0; h < NHAMMER; ++h) {
			const ContentionResult *c = &contention[l][h];
			float cpu_med = median_f(c->cpu_mbs, CRUNS), ge_med = median_f(c->ge_mtris, CRUNS);
			float alone = h >= H_RAM_READ ? median_f(cpu_alone[h], CRUNS) : 0.0f;
			float ge_alone = median_f(contention[l][H_BLOCK].ge_mtris, CRUNS);
			fprintf(f, "%s;%s;%d;%d;%d;%u;%u;%u;%.2f;%.2f;%.2f;%.2f;%.3f;%.3f;%.3f;%.3f;%.3f;%.3f;%s;%s;%s;%d;%d;%d\n",
				ge_loads[l].id, hammer_name[h], c->valid[0], c->valid[1], c->valid[2],
				c->chunks[0], c->chunks[1], c->chunks[2],
				c->cpu_mbs[0], c->cpu_mbs[1], c->cpu_mbs[2], cpu_med, alone > 0.0f ? cpu_med / alone : 0.0f,
				c->ge_mtris[0], c->ge_mtris[1], c->ge_mtris[2], ge_med, ge_alone > 0.0f ? ge_med / ge_alone : 0.0f,
				ge_end_name[c->end[0]], ge_end_name[c->end[1]], ge_end_name[c->end[2]],
				c->busy_peek[0], c->busy_peek[1], c->busy_peek[2]);
		}
}

void report_write_log(void)
{
	int m;
	FILE *f = fopen("membench_log.txt", "a");
	if (!f) return;
	fprintf(f, "=== MEMBENCH build %d ===\n", BUILD_NUM);
	fprintf(f, "cpu_loop_us start=%u mid=%u end=%u (2M x 5-cycle loop) real_cpu_mhz=%.1f reported_cpu=%d bus=%d keep_clocks=%d\n",
		g_loop_us[0], g_loop_us[1], g_loop_us[2], g_cpu_mhz, scePowerGetCpuClockFrequencyInt(),
		scePowerGetBusClockFrequencyInt(), g_keep_clocks);
	fprintf(f, "free_mem_kb=%u max_block_kb=%u (after 8.3MB of buffers) edram_kb=%u devkit=%08X\n",
		g_free_total / 1024, g_free_max / 1024, sceGeEdramGetSize() / 1024, sceKernelDevkitVersion());
	fprintf(f, "sceKernelMemcpy ok=%d ret=%08X; sceKernelMemset ok=%d ret=%08X\n",
		g_kern_copy_ok, g_kern_copy_ret, g_kern_set_ok, g_kern_set_ret);
	fprintf(f, "units: MB/s = 10^6 bytes/s; cpb = real cpu cycles per byte; runs=%d; cold runs move >=1MB walking a >=1MB span\n", RUNS);
	for (m = 0; m < NMETH; ++m) fprintf(f, "method %s = %s\n", method_name[m], method_desc[m]);
	log_copy_cells(f);
	log_winners(f);
	log_read_latency(f);
	log_contention(f);
	fprintf(f, "\n");
	fclose(f);
}
