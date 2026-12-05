/*
 * On-screen tables and the log file.
 *
 * Every screen table and every log block of every suite is written here, so the
 * log format can be checked in one place. Tools parse existing logs by this format:
 * the block headers ("=== GEBENCH build N ... ===") and the ';'-separated columns
 * must not change. Each run appends one block to LOG_FILE next to the EBOOT.
 *
 * The text screen is pspDebugScreen, drawn by the CPU into its own 8888 frame buffer
 * (TEXT_FB_OFS), which the GE never draws to.
 */
#include <pspdebug.h>
#include <pspgu.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include "gebench.h"

#define WHITE  0xFFFFFFFF
#define GREEN  0xFF00FF00
#define YELLOW 0xFF00FFFF

static FILE *open_log(void)
{
	return fopen(LOG_FILE, "a");
}

static const char *visible_face_name(void)
{
	return g_visible_face == GU_CCW ? "CCW" : "CW";
}

/* ------------------------------------------------------------------ main table */

/* Draws the header and the first rows_done rows; the button help once all are done. */
void print_main_table(int rows_done, const char *status)
{
	int i;
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(WHITE);
	pspDebugScreenPrintf("GEBENCH build %d  - GE triangle throughput        \n", BUILD_NUM);
	pspDebugScreenPrintf("Sony: 33M (2003, T&L max) / 35M (HotChips 2004)    \n");
	if (g_probe_blind)
		pspDebugScreenPrintf("PROBE BLIND (emulator?): cov invalid, cull off%s   \n",
			g_keep_clocks ? " KEEP-CLK" : "");
	else
		pspDebugScreenPrintf("face=%s (cov ccw %.1f / cw %.1f)%s   \n", visible_face_name(),
			g_cov_ccw, g_cov_cw, g_keep_clocks ? " KEEP-CLK" : "");
	pspDebugScreenPrintf("%-30s cpu loop %u us        \n", status, g_boot_loop_us);
	pspDebugScreenPrintf("ID   test                        best  median  cov%%  clk\n");
	for (i = 0; i < rows_done && i < g_num_tests; ++i) {
		const Result *r = &g_results[i];
		double best = best_of(r);
		/* Row B is the headline: green when it reaches Sony's 33M, yellow below. */
		if (strcmp(g_tests[i].id, "B") == 0)
			pspDebugScreenSetTextColor(best >= 33.0 ? GREEN : YELLOW);
		else
			pspDebugScreenSetTextColor(WHITE);
		pspDebugScreenPrintf("%-4s %-26s %6.2f %6.2f %5.1f %d/%d\n",
			g_tests[i].id, g_tests[i].desc, best, median_of(r), r->coverage, r->cpu_mhz, r->bus_mhz);
	}
	pspDebugScreenSetTextColor(WHITE);
	if (rows_done >= g_num_tests) {
		pspDebugScreenPrintf("\nMtri/s = million triangles per second, GE finished.\n");
		pspDebugScreenPrintf("START again SQUARE view TRIANGLE sampler DOWN GE cost\n");
		pspDebugScreenPrintf("SELECT = screenshot (shotNNN.bmp)  HOME = quit\n");
	}
}

void write_main_log(void)
{
	int i, k;
	FILE *f = open_log();
	if (!f) return;
	fprintf(f, "=== GEBENCH build %d ===\n", BUILD_NUM);
	fprintf(f, "visible front face: %s; cov_ccw=%.2f cov_cw=%.2f; probe_blind=%d; keep_clocks=%d; cpu=%d bus=%d\n",
		visible_face_name(), g_cov_ccw, g_cov_cw, g_probe_blind, g_keep_clocks,
		scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
	fprintf(f, "boot_cpu_loop_us=%u (2M-iteration loop; scales 1/real CPU clock)\n", g_boot_loop_us);
	fprintf(f, "id;desc;format;cell_px;tri_area_px;strips;verts_per_strip;tris_per_pass;passes;bytes;"
		"cpu_mhz_reported;bus_mhz_reported;cpu_loop_us;cov_pct");
	for (k = 0; k < RUNS; ++k) fprintf(f, ";ms_%d;mtris_%d", k, k);
	fprintf(f, ";best;median\n");
	for (i = 0; i < g_num_tests; ++i) {
		const Test *t = &g_tests[i];
		const Result *r = &g_results[i];
		fprintf(f, "%s;%s;%s;%d;%.2f;%d;%d;%d;%d;%u;%d;%d;%u;%.2f",
			t->id, t->desc, g_formats[t->format].name, t->cell, t->cell * t->cell * 0.5f,
			r->strips, r->verts_per_strip, r->tris_per_pass, r->passes, r->bytes,
			r->cpu_mhz, r->bus_mhz, r->cpu_loop_us, r->coverage);
		for (k = 0; k < RUNS; ++k) fprintf(f, ";%.3f;%.3f", r->ms[k], r->mtris[k]);
		fprintf(f, ";%.3f;%.3f\n", best_of(r), median_of(r));
	}
	fprintf(f, "\n");
	fclose(f);
}

/* ------------------------------------------------------------------ sampler validation */

void print_validation(void)
{
	const ValidationRow *v4 = &g_validation[V_ATTRIBUTION], *v5 = &g_validation[V_PERTURB];
	int i;
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(WHITE);
	pspDebugScreenPrintf("GEBENCH build %d - GE SAMPLER VALIDATION (period %u us)\n", BUILD_NUM, g_sampler_period_us);
	pspDebugScreenPrintf("drawing = GE busy, stalling = GE waits for CPU, done = idle\n\n");
	pspDebugScreenPrintf("test            truth  draw  stall  done  smpl  kHz\n");
	for (i = 0; i < NUM_VALIDATION_ROWS; ++i) {
		const ValidationRow *s = &g_validation[i];
		if (!s->id) continue;   /* not run */
		pspDebugScreenPrintf("%-15s %5.1f %5.1f %6.1f %5.1f %5u %4.1f\n",
			s->id, s->truth_busy, s->drawing, s->stalling, s->done, s->samples, s->rate_khz);
	}
	pspDebugScreenPrintf("\nV4 mesh1 share: truth %.1f%%  sampled %.1f%%  (M1 %.1f ms, M2 %.1f ms)\n",
		v4->truth_m1, v4->attr_m1, v4->extra1, v4->extra2);
	pspDebugScreenPrintf("V5 B throughput: sampler off %.2f  on %.2f Mtri/s\n", v5->extra1, v5->extra2);
	pspDebugScreenPrintf("\nTRIANGLE again  CIRCLE main table  SELECT screenshot  HOME quit\n");
}

void write_validation_log(void)
{
	int i;
	FILE *f = open_log();
	if (!f) return;
	fprintf(f, "=== GEBENCH build %d SAMPLER VALIDATION ===\n", BUILD_NUM);
	fprintf(f, "period_us=%u; keep_clocks=%d; cpu_loop_us=%u\n", g_sampler_period_us, g_keep_clocks, cpu_loop_us());
	fprintf(f, "id;truth_busy_pct;drawing_pct;stalling_pct;done_pct;queued_pct;samples;rate_khz;elapsed_ms;"
		"attr_m1_pct;truth_m1_pct;extra1;extra2\n");
	for (i = 0; i < NUM_VALIDATION_ROWS; ++i) {
		const ValidationRow *s = &g_validation[i];
		if (!s->id) continue;
		fprintf(f, "%s;%.2f;%.2f;%.2f;%.2f;%.2f;%u;%.2f;%.2f;%.2f;%.2f;%.3f;%.3f\n",
			s->id, s->truth_busy, s->drawing, s->stalling, s->done, s->queued, s->samples,
			s->rate_khz, s->elapsed_ms, s->attr_m1, s->truth_m1, s->extra1, s->extra2);
	}
	fprintf(f, "\n");
	fclose(f);
}

/* ------------------------------------------------------------------ cost model */

void print_cost_model(void)
{
	int i;
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(WHITE);
	pspDebugScreenPrintf("GEBENCH build %d - GE COST MODEL (cpu loop %u us)\n", BUILD_NUM, cpu_loop_us());
	pspDebugScreenPrintf("ID    test                       Mtri/s   cost\n");
	for (i = 0; i < g_num_cost_rows; ++i)
		pspDebugScreenPrintf("%-5s %-25s %7.2f %8.3f %s\n", g_cost[i].id, g_cost[i].desc,
			g_cost[i].mtris, g_cost[i].cost, g_cost[i].unit);
	pspDebugScreenPrintf("\nDOWN again  CIRCLE main table  SELECT screenshot  HOME quit\n");
}

void write_cost_log(void)
{
	int i;
	FILE *f = open_log();
	if (!f) return;
	fprintf(f, "=== GEBENCH build %d GE COST MODEL ===\n", BUILD_NUM);
	fprintf(f, "keep_clocks=%d; cpu_loop_us=%u\n", g_keep_clocks, cpu_loop_us());
	fprintf(f, "id;desc;mtris_s;cost;unit;tris_per_pass;draws_per_pass\n");
	for (i = 0; i < g_num_cost_rows; ++i)
		fprintf(f, "%s;%s;%.3f;%.4f;%s;%d;%d\n", g_cost[i].id, g_cost[i].desc, g_cost[i].mtris,
			g_cost[i].cost, g_cost[i].unit, g_cost[i].tris_per_pass, g_cost[i].draws_per_pass);
	fprintf(f, "\n");
	fclose(f);
}

/* ------------------------------------------------------------------ big scenes */

/* Best ms per pass over the runs: ms per frame for the GTA-like frame. */
static double best_ms_per_pass(const BigResult *r)
{
	double best = 0;
	int k;
	for (k = 0; k < RUNS; ++k)
		if (k == 0 || r->ms[k] < best) best = r->ms[k];
	return r->passes ? best / r->passes : 0.0;
}

/* "!" when the probe saw clearly fewer pixels than the test should have drawn. */
static char coverage_flag(const BigResult *r)
{
	return r->coverage < 0.9f * r->coverage_expected ? '!' : ' ';
}

/* One cell of a two-column table (big scenes, texture formats): 24 characters. */
static void print_result_cell(const char *id, const BigResult *r, int done)
{
	if (!done)
		pspDebugScreenPrintf("%-24s", "");
	else if (r->skip_reason)
		pspDebugScreenPrintf("%-6s skip: %-11.11s", id, r->skip_reason);
	else
		pspDebugScreenPrintf("%-6s %6.1f %5.2f %3.0f%c", id, big_best(r->mpix), big_best(r->mtris),
			r->coverage, coverage_flag(r));
}

static void print_big_cell(int i, int rows_done)
{
	print_result_cell(g_big_tests[i].id, &g_big_results[i], i < rows_done);
}

/*
 * The layer and switching tests in two columns (best Mpix/s, best Mtri/s, coverage %),
 * then the GTA-like frames with ms per frame and frames per second.
 */
void print_big_scenes(int rows_done, const char *status)
{
	int i, cells = 0, lines;
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(WHITE);
	pspDebugScreenPrintf("GEBENCH build %d - BIG SCENES (best of %d)%s        \n", BUILD_NUM, RUNS,
		g_keep_clocks ? " KEEP-CLK" : "");
	pspDebugScreenPrintf("%-30s cpu loop %u us        \n", status, g_boot_loop_us);
	pspDebugScreenPrintf("VRAM pool peak %u KB%s   ! = fewer pixels than expected   \n", g_big_vram_peak / 1024,
		g_big_vram_overflow ? " OVERFLOW" : "");
	pspDebugScreenPrintf("ID       Mpix  Mtri cov  | ID       Mpix  Mtri cov\n");
	while (cells < g_num_big_tests && g_big_tests[cells].kind != BIG_FRAME) ++cells;
	lines = (cells + 1) / 2;
	for (i = 0; i < lines; ++i) {
		print_big_cell(i, rows_done);
		pspDebugScreenPrintf(" | ");
		if (i + lines < cells) print_big_cell(i + lines, rows_done);
		else pspDebugScreenPrintf("%-24s", "");
		pspDebugScreenPrintf("\n");
	}
	pspDebugScreenPrintf("\nGTA-like frame  ms/frame   fps  Mtri/s  Mpix/s cov\n");
	for (i = cells; i < g_num_big_tests; ++i) {
		const BigResult *r = &g_big_results[i];
		double ms = best_ms_per_pass(r);
		if (i >= rows_done)
			pspDebugScreenPrintf("%-60s\n", g_big_tests[i].id);
		else if (r->skip_reason)
			pspDebugScreenPrintf("%-15s skip: %-38s\n", g_big_tests[i].id, r->skip_reason);
		else
			pspDebugScreenPrintf("%-15s %8.2f %5.1f %7.2f %7.1f %3.0f%c          \n", g_big_tests[i].id, ms,
				ms > 0 ? 1000.0 / ms : 0.0, big_best(r->mtris), big_best(r->mpix), r->coverage, coverage_flag(r));
	}
	if (rows_done >= g_num_big_tests)
		pspDebugScreenPrintf("\nUP again  CIRCLE main table  SELECT screenshot  HOME quit\n");
}

void write_big_log(void)
{
	int i, k;
	FILE *f = open_log();
	if (!f) return;
	fprintf(f, "=== GEBENCH build %d BIG SCENES ===\n", BUILD_NUM);
	fprintf(f, "keep_clocks=%d; cpu_loop_us=%u; cpu=%d bus=%d; visible_face=%s; probe_blind=%d\n",
		g_keep_clocks, cpu_loop_us(), scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(),
		visible_face_name(), g_probe_blind);
	fprintf(f, "vram_pool=0x%06X-0x%06X; vram_peak_bytes=%u; vram_overflow=%d; gta_textures_in_vram=%d; "
		"list_peak_bytes=%u\n", MESH_OFS, VRAM_END, g_big_vram_peak, g_big_vram_overflow, g_big_gta_vram_textures,
		g_big_list_peak);
	fprintf(f, "id;desc;texture;tex_in;filter;mips;texels_per_px;tri_px;blend;depth;fog;fb;layers_per_pass;"
		"draws_per_pass;tris_per_pass;px_per_pass;passes;cov_pct;cov_expected_pct");
	for (k = 0; k < RUNS; ++k) fprintf(f, ";ms_%d;mtris_%d;mpix_%d", k, k, k);
	fprintf(f, ";best_mtris;median_mtris;best_mpix;median_mpix;best_ms_per_pass;skipped\n");
	for (i = 0; i < g_num_big_tests; ++i) {
		const BigTest *t = &g_big_tests[i];
		const BigResult *r = &g_big_results[i];
		int textured = strcmp(big_texture_place(t), "-") != 0;
		fprintf(f, "%s;%s;%s;%s;%s;%d;%d;%d;%d;%d;%d;%s;%d;%d;%d;%.0f;%d;%.2f;%.2f",
			t->id, t->desc, big_texture_label(t), big_texture_place(t),
			textured ? (t->nearest ? "nearest" : "bilinear") : "-", t->mipmaps, t->span,
			t->kind == BIG_FRAME ? 0 : t->cell * t->cell / 2, t->blend, t->depth, t->fog, t->fb_8888 ? "8888" : "5650",
			r->layers_per_pass, r->draws_per_pass, r->tris_per_pass, r->px_per_pass, r->passes, r->coverage,
			r->coverage_expected);
		for (k = 0; k < RUNS; ++k) fprintf(f, ";%.3f;%.3f;%.3f", r->ms[k], r->mtris[k], r->mpix[k]);
		fprintf(f, ";%.3f;%.3f;%.3f;%.3f;%.4f;%s\n", big_best(r->mtris), big_median(r->mtris), big_best(r->mpix),
			big_median(r->mpix), best_ms_per_pass(r), r->skip_reason ? r->skip_reason : "-");
	}
	fprintf(f, "\n");
	fclose(f);
}

/* ------------------------------------------------------------------ texture formats */

/* The rows in two columns: best Mpix/s, best Mtri/s, coverage %. */
void print_tex_formats(int rows_done, const char *status)
{
	int i, lines = (g_num_tex_tests + 1) / 2;
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(WHITE);
	pspDebugScreenPrintf("GEBENCH build %d - TEXTURE FORMATS (best of %d)%s        \n", BUILD_NUM, RUNS,
		g_keep_clocks ? " KEEP-CLK" : "");
	pspDebugScreenPrintf("%-30s cpu loop %u us        \n", status, g_boot_loop_us);
	pspDebugScreenPrintf("VRAM pool peak %u KB%s   ! = fewer pixels than expected   \n", g_big_vram_peak / 1024,
		g_big_vram_overflow ? " OVERFLOW" : "");
	pspDebugScreenPrintf("ID       Mpix  Mtri cov  | ID       Mpix  Mtri cov\n");
	for (i = 0; i < lines; ++i) {
		print_result_cell(g_tex_tests[i].id, &g_tex_results[i], i < rows_done);
		pspDebugScreenPrintf(" | ");
		if (i + lines < g_num_tex_tests)
			print_result_cell(g_tex_tests[i + lines].id, &g_tex_results[i + lines], i + lines < rows_done);
		else
			pspDebugScreenPrintf("%-24s", "");
		pspDebugScreenPrintf("\n");
	}
	if (rows_done >= g_num_tex_tests)   /* no blank line first: 28 lines of rows fill the screen */
		pspDebugScreenPrintf("RIGHT again  CIRCLE main table  SELECT screenshot  HOME quit\n");
}

/* The BIG SCENES columns, plus `variant` and `correctness` at the end. */
void write_tex_log(void)
{
	int i, k;
	FILE *f = open_log();
	if (!f) return;
	fprintf(f, "=== GEBENCH build %d TEXTURE FORMATS ===\n", BUILD_NUM);
	fprintf(f, "keep_clocks=%d; cpu_loop_us=%u; cpu=%d bus=%d; visible_face=%s; probe_blind=%d\n",
		g_keep_clocks, cpu_loop_us(), scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(),
		visible_face_name(), g_probe_blind);
	fprintf(f, "vram_pool=0x%06X-0x%06X; vram_peak_bytes=%u; vram_overflow=%d; list_peak_bytes=%u\n",
		MESH_OFS, VRAM_END, g_big_vram_peak, g_big_vram_overflow, g_big_list_peak);
	fprintf(f, "id;desc;texture;tex_in;filter;mips;texels_per_px;tri_px;blend;depth;fog;fb;layers_per_pass;"
		"draws_per_pass;tris_per_pass;px_per_pass;passes;cov_pct;cov_expected_pct");
	for (k = 0; k < RUNS; ++k) fprintf(f, ";ms_%d;mtris_%d;mpix_%d", k, k, k);
	fprintf(f, ";best_mtris;median_mtris;best_mpix;median_mpix;best_ms_per_pass;skipped;variant;correctness\n");
	for (i = 0; i < g_num_tex_tests; ++i) {
		const TexTest *t = &g_tex_tests[i];
		const BigResult *r = &g_tex_results[i];
		fprintf(f, "%s;%s;%s;%s;%s;%d;%d;%d;%d;%d;%d;%s;%d;%d;%d;%.0f;%d;%.2f;%.2f",
			t->id, t->desc, tex_texture_label(t), tex_texture_place(t), tex_filter_label(t),
			t->levels > 1 ? t->levels - 1 : 0, t->span ? t->span : 1, 128, t->blend, t->depth, 0, "5650",
			r->layers_per_pass, r->draws_per_pass, r->tris_per_pass, r->px_per_pass, r->passes, r->coverage,
			r->coverage_expected);
		for (k = 0; k < RUNS; ++k) fprintf(f, ";%.3f;%.3f;%.3f", r->ms[k], r->mtris[k], r->mpix[k]);
		fprintf(f, ";%.3f;%.3f;%.3f;%.3f;%.4f;%s;%s;%s\n", big_best(r->mtris), big_median(r->mtris), big_best(r->mpix),
			big_median(r->mpix), best_ms_per_pass(r), r->skip_reason ? r->skip_reason : "-", t->variant,
			t->may_be_stale ? "image may be stale" : "ok");
	}
	fprintf(f, "\n");
	fclose(f);
}

/* ------------------------------------------------------------------ port geometry */

/* One cell: GE rows as the big scenes; CPU rows in us per call; flush checks with their verdict. */
static void print_port_cell(int i, int rows_done)
{
	const PortTest *t = &g_port_tests[i];
	const PortResult *pr = &g_port_results[i];
	if (i >= rows_done || pr->r.skip_reason || (t->group != PG_CPU && !(t->group == PG_FLUSH && pr->verdict)))
		print_result_cell(t->id, &pr->r, i < rows_done);
	else if (t->group == PG_CPU)
		pspDebugScreenPrintf("%-6s %8.3f us/call ", t->id, pr->derived);
	else
		pspDebugScreenPrintf("%-6s %-7.7s %6d px ", t->id, pr->verdict, pr->mismatch_px);
}

/* Two columns per page, PORT_ROWS_PER_PAGE rows per page; L/R turns the page (main.c). */
void print_port_geometry(int rows_done, const char *status, int page)
{
	static int last_page = -1;
	const int pages = (g_num_port_tests + PORT_ROWS_PER_PAGE - 1) / PORT_ROWS_PER_PAGE;
	const int first = page * PORT_ROWS_PER_PAGE;
	const int lines = PORT_ROWS_PER_PAGE / 2;
	int i;

	if (page != last_page) {
		pspDebugScreenClear();
		last_page = page;
	}
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenSetTextColor(WHITE);
	pspDebugScreenPrintf("GEBENCH build %d - PORT GEOMETRY page %d/%d%s        \n", BUILD_NUM, page + 1, pages,
		g_keep_clocks ? " KEEP-CLK" : "");
	pspDebugScreenPrintf("%-30s cpu loop %u us        \n", status, g_boot_loop_us);
	pspDebugScreenPrintf("VRAM peak %u KB%s  sprites: Mrect = Mtri/2  ! = cov low  \n", g_big_vram_peak / 1024,
		g_big_vram_overflow ? " OVERFLOW" : "");
	pspDebugScreenPrintf("ID       Mpix  Mtri cov  | ID       Mpix  Mtri cov\n");
	for (i = 0; i < lines; ++i) {
		int left = first + i, right = first + lines + i;
		if (left < g_num_port_tests) print_port_cell(left, rows_done);
		else pspDebugScreenPrintf("%-24s", "");
		pspDebugScreenPrintf(" | ");
		if (right < g_num_port_tests) print_port_cell(right, rows_done);
		else pspDebugScreenPrintf("%-24s", "");
		pspDebugScreenPrintf("\n");
	}
	if (rows_done >= g_num_port_tests)   /* no blank line first: 28 lines of rows fill the screen */
		pspDebugScreenPrintf("LEFT again  L/R page  CIRCLE main  SELECT shot  HOME quit\n");
}

/*
 * The BIG SCENES columns, then: variant; vertices the GE processed and distinct vertices per
 * pass; rects per pass; CPU microseconds per call (best, median) and calls per run; the
 * row's own figure and its unit; the flush check's mismatching pixels, A/B difference and
 * verdict; correctness.
 */
void write_port_log(void)
{
	int i, k;
	FILE *f = open_log();
	if (!f) return;
	fprintf(f, "=== GEBENCH build %d PORT GEOMETRY ===\n", BUILD_NUM);
	fprintf(f, "keep_clocks=%d; cpu_loop_us=%u; cpu=%d bus=%d; visible_face=%s; probe_blind=%d\n",
		g_keep_clocks, cpu_loop_us(), scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(),
		visible_face_name(), g_probe_blind);
	fprintf(f, "vram_pool=0x%06X-0x%06X; vram_peak_bytes=%u; vram_overflow=%d; list_peak_bytes=%u\n",
		MESH_OFS, VRAM_END, g_big_vram_peak, g_big_vram_overflow, g_big_list_peak);
	fprintf(f, "id;desc;texture;tex_in;filter;mips;texels_per_px;tri_px;blend;depth;fog;fb;layers_per_pass;"
		"draws_per_pass;tris_per_pass;px_per_pass;passes;cov_pct;cov_expected_pct");
	for (k = 0; k < RUNS; ++k) fprintf(f, ";ms_%d;mtris_%d;mpix_%d", k, k, k);
	fprintf(f, ";best_mtris;median_mtris;best_mpix;median_mpix;best_ms_per_pass;skipped;variant;verts_per_pass;"
		"unique_verts_per_pass;rects_per_pass;cpu_us_best;cpu_us_median;cpu_calls;derived;derived_unit;"
		"mismatch_px;ab_diff_px;verdict;correctness\n");
	for (i = 0; i < g_num_port_tests; ++i) {
		const PortTest *t = &g_port_tests[i];
		const PortResult *pr = &g_port_results[i];
		const BigResult *r = &pr->r;
		double cpu_best = 0, cpu_median = 0;
		if (t->group == PG_CPU) {
			cpu_best = pr->derived;
			cpu_median = big_median(pr->cpu_us);
		}
		fprintf(f, "%s;%s;%s;%s;%s;%d;%d;%d;%d;%d;%d;%s;%d;%d;%d;%.0f;%d;%.2f;%.2f",
			t->id, t->desc, port_texture_label(t), port_texture_place(t),
			strcmp(port_texture_place(t), "-") == 0 ? "-" : "bilinear", 0, 1, t->cell * t->cell / 2,
			t->blend, t->depth, t->fog, t->fb_8888 ? "8888" : "5650",
			r->layers_per_pass, r->draws_per_pass, r->tris_per_pass, r->px_per_pass, r->passes, r->coverage,
			r->coverage_expected);
		for (k = 0; k < RUNS; ++k) fprintf(f, ";%.3f;%.3f;%.3f", r->ms[k], r->mtris[k], r->mpix[k]);
		fprintf(f, ";%.3f;%.3f;%.3f;%.3f;%.4f;%s", big_best(r->mtris), big_median(r->mtris), big_best(r->mpix),
			big_median(r->mpix), best_ms_per_pass(r), r->skip_reason ? r->skip_reason : "-");
		fprintf(f, ";%s;%d;%d;%d;%.4f;%.4f;%d;%.4f;%s;%d;%d;%s;%s\n", t->variant, pr->verts_per_pass,
			pr->unique_verts_per_pass, pr->rects_per_pass, cpu_best, cpu_median, pr->calls, pr->derived,
			pr->derived_unit ? pr->derived_unit : "-", pr->mismatch_px, pr->ab_diff_px,
			pr->verdict ? pr->verdict : "-", t->may_be_stale ? "image may be stale" : "ok");
	}
	fprintf(f, "\n");
	fclose(f);
}
