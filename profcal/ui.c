/*
 * ui.c - the run screen, the results pages and screenshots.
 *
 * Results pages: L/R page, SELECT = screenshot shotNNN.bmp next to the EBOOT, X or HOME = exit.
 *   1 summary  2 C1 at 333  3 C1 at 222  4 C2 zones  5 C3 compensation  6 C4 hooks  7 C5 accuracy
 *   8 C5 cost  9 C5 threads + C7  10 C9 / C10 / C11  11 help
 * Text: pspDebugScreen on the 8888 frame buffer at VRAM offset 0 (stride 512), the buffer the display
 * shows the whole time. Large digits: libpspdebug's 8x8 font drawn scaled. Screenshots as in the other
 * PSPBench programs: the number from ONE directory listing (max + 1), PSP_O_EXCL so no file is ever
 * overwritten, the whole BMP built in RAM and written with one sceIoWrite.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "profcal.h"

extern unsigned char msx[];                 /* libpspdebug's 8x8 font, 8 bytes per character */

#define FB      ((volatile uint32_t *)(VRAM_UNCACHED + TEXT_FB_OFS))
#define NPAGES  11

static int page;
static char note[64];

void ui_init(void)
{
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + TEXT_FB_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
}

void ui_clear(void) { pspDebugScreenClear(); }

static void text_at(int x, int y, uint32_t color, const char *fmt, va_list ap)
{
	char b[128];
	vsnprintf(b, sizeof b, fmt, ap);
	pspDebugScreenSetXY(x, y);
	pspDebugScreenSetTextColor(color);
	pspDebugScreenPrintf("%s", b);
}

void ui_message(int y, uint32_t color, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	text_at(0, y, color, fmt, ap);
	va_end(ap);
}

void progress(const char *fmt, ...)
{
	char b[80];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	ui_message(4, C_YELLOW, "%-66s", b);
}

static void __attribute__((format(printf, 4, 5))) at(int x, int y, uint32_t color, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	text_at(x, y, color, fmt, ap);
	va_end(ap);
}

static void big(int px, int py, int scale, uint32_t color, const char *s)
{
	for (; *s; s++, px += 8 * scale) {
		const unsigned char *g = &msx[(unsigned char)*s * 8];
		for (int row = 0; row < 8; row++)
			for (int col = 0; col < 8; col++) {
				if (!(g[row] & (0x80 >> col))) continue;
				for (int dy = 0; dy < scale; dy++)
					for (int dx = 0; dx < scale; dx++) {
						int x = px + col * scale + dx, y = py + row * scale + dy;
						if (x < SCR_W && y < SCR_H) FB[y * BUF_W + x] = color;
					}
			}
	}
}

static uint32_t clock_color(double mhz, int want)
{
	double d = mhz - want;
	if (d < 0) d = -d;
	return d <= want * 0.03 ? C_GREEN : C_YELLOW;
}

static void header(const char *title)
{
	at(0, 0, C_WHITE, "PROFCAL b%d - %s", BUILD_NUM, title);
	at(0, 1, C_GREY, "user mode only; numbers from this PSP; PPSSPP = boot check only");
}

/* ------------------------------------------------------------------ pages */
static void page_summary(void)
{
	char b[64];
	header("profiler calibration: summary");
	const C1Res *a = &g_c1[0], *c = &g_c1[1];
	snprintf(b, sizeof b, "%.0f MHz", a->mhz);
	big(0, 24, 3, clock_color(a->mhz, 333), b);
	if (c->have) {
		snprintf(b, sizeof b, "/ %.0f", c->mhz);
		big(220, 24, 3, clock_color(c->mhz, 222), b);
	}
	int y = 7;
	if (a->have) {
		at(0, y++, C_WHITE, "GetSystemTimeLow  p50 %6.0f ns  p99 %6.0f ns  @333",
		   a->src[SRC_LOW].ns.p50, a->src[SRC_LOW].ns.p99);
		if (c->have)
			at(0, y++, C_WHITE, "GetSystemTimeLow  p50 %6.0f ns  p99 %6.0f ns  @222",
			   c->src[SRC_LOW].ns.p50, c->src[SRC_LOW].ns.p99);
		at(0, y++, C_GREY, "Low: min step %u us, repeated values %.1f%%, backwards %u", (unsigned)a->src[SRC_LOW].min_step,
		   a->src[SRC_LOW].reads ? 100.0 * a->src[SRC_LOW].zero_deltas / a->src[SRC_LOW].reads : 0,
		   (unsigned)a->src[SRC_LOW].backwards);
	}
	y++;
	if (g_c2.have) {
		at(0, y++, C_WHITE, "zone (2 reads + 12 B record)   p50 %6.0f ns  %5.0f cyc",
		   g_c2.z[Z_MIN12].ns.p50, g_c2.z[Z_MIN12].cycles_p50);
		at(0, y++, C_WHITE, "sprof Scope, capture running   p50 %6.0f ns  %5.0f cyc",
		   g_c2.z[Z_SPROF_CAP].ns.p50, g_c2.z[Z_SPROF_CAP].cycles_p50);
	}
	if (g_c4.have) {
		at(0, y++, C_WHITE, "shadow-stack hook pair         p50 %6.0f ns  %5.0f cyc",
		   g_c4.pair_ns[H_SHADOW], g_c4.pair_cycles[H_SHADOW]);
		at(0, y++, C_WHITE, "timestamp hook pair            p50 %6.0f ns  %5.0f cyc",
		   g_c4.pair_ns[H_TIMED], g_c4.pair_cycles[H_TIMED]);
	}
	if (g_c5.have && g_c5.jit[1].have)
		at(0, y++, C_WHITE, "sampler 1 kHz jittered: %.2f us/sample, %.2f%% CPU, err %.2f pt",
		   g_c5.jit[1].cost_us_per_sample, g_c5.jit[1].cpu_pct, g_c5.jit[1].max_err_pts);
	if (g_c3.have)
		at(0, y++, C_WHITE, "C3 root compensated %+.1f%%, A/B %.1f vs predicted %.1f us",
		   g_c3.comp_err_pct[C3_ROOT], g_c3.ab_actual_us, g_c3.ab_predicted_us);
	if (g_c5.th.have) {
		const C5Threads *t = &g_c5.th;
		double n = t->samples ? t->samples : 1, w = t->wall_us > 0 ? t->wall_us : 1;
		at(0, y++, C_WHITE, "threads: worker %.1f%% sampled vs %.1f%% truth",
		   100.0 * t->cur_worker / n, 100.0 * t->truth_worker_us / w);
	}
	if (!g_clock_ok)
		at(0, 31, C_RED, "CLOCK NOT APPLIED: see the log. Set ARK's CPU clock, rerun");
}

static void page_c1(int which)
{
	const C1Res *r = &g_c1[which];
	header(which ? "C1 time sources at 222 MHz" : "C1 time sources at 333 MHz");
	if (!r->have) { at(0, 3, C_GREY, "not run"); return; }
	at(0, 2, clock_color(r->mhz, r->want), "measured %.1f MHz, getters %d/%d, set rc 0x%08X", r->mhz, r->getter_cpu,
	   r->getter_bus, (unsigned)r->set_rc);
	at(0, 4, C_CYAN, "source              ns p50    p99    max  cyc");
	int y = 5;
	for (int s = 0; s < SRC_COUNT; s++) {
		const SrcRes *x = &r->src[s];
		at(0, y++, C_WHITE, "%-18s %7.0f %6.0f %6.0f %4.0f", g_src_name[s], x->ns.p50, x->ns.p99, x->ns.max,
		   x->cycles_p50);
	}
	y++;
	at(0, y++, C_CYAN, "back-to-back     min  zero%%  back  p50  p99 p99.9  max");
	for (int s = SRC_LOW; s < SRC_COUNT; s++) {
		const SrcRes *x = &r->src[s];
		at(0, y++, x->backwards ? C_RED : C_WHITE, "%-16s %3u %6.2f %5u %4u %4u %5u %5u", g_src_name[s],
		   (unsigned)x->min_step, x->reads ? 100.0 * x->zero_deltas / x->reads : 0, (unsigned)x->backwards,
		   (unsigned)x->d_p50, (unsigned)x->d_p99, (unsigned)x->d_p999, (unsigned)x->d_max);
	}
	y++;
	at(0, y++, C_GREY, "Low vs Wide max |diff| %lld us. CP0 Count: no user syscall.", (long long)r->low_vs_wide_max);
	at(0, y++, C_GREY, "ns per call: 1500 batches of >=256 calls, loop included");
}

static void page_c2(void)
{
	header("C2 cost of one zone (333)");
	if (!g_c2.have) { at(0, 3, C_GREY, "not run"); return; }
	at(0, 3, C_CYAN, "variant                 p50 ns  p99 ns  cyc  quick  err%%");
	for (int v = 0; v < Z_COUNT; v++) {
		const ZoneRes *z = &g_c2.z[v];
		if (!z->have) { at(0, 4 + v, C_GREY, "%-22s not run", g_zone_name[v]); continue; }
		if (v == Z_COLD)
			at(0, 4 + v, C_WHITE, "%-22s %7.0f %7.0f %4.0f      -     -", g_zone_name[v], z->ns.p50, z->ns.p99,
			   z->cycles_p50);
		else
			at(0, 4 + v, C_WHITE, "%-22s %7.0f %7.0f %4.0f %6.0f %+5.1f", g_zone_name[v], z->ns.p50, z->ns.p99,
			   z->cycles_p50, z->quick_ns, z->quick_err_pct);
	}
	at(0, 14, C_GREY, "%u zones x %u repeats, empty loop subtracted", (unsigned)g_c2.zones_per_rep,
	   (unsigned)g_c2.reps);
	at(0, 15, C_GREY, "quick = init-style calibration: best of 5 x 200 zones");
}

static void page_c4(void)
{
	static const char *const n[H_COUNT] = { "plain", "empty hooks", "shadow stack", "timestamp hooks",
	                                        "per-thread stacks" };
	header("C4 -finstrument-functions hooks (333)");
	if (!g_c4.have) { at(0, 3, C_GREY, "not run"); return; }
	at(0, 3, C_CYAN, "variant          ns/call p50   p99  pair ns  pair cyc");
	for (int v = 0; v < H_COUNT; v++)
		at(0, 4 + v, C_WHITE, "%-16s %10.1f %6.1f %8.1f %8.1f", n[v], g_c4.ns_per_call[v].p50,
		   g_c4.ns_per_call[v].p99, g_c4.pair_ns[v], g_c4.pair_cycles[v]);
	at(0, 9, C_WHITE, "shadow quick calibration %.1f ns (%+.1f%%)", g_c4.quick_pair_ns, g_c4.quick_err_pct);
	at(0, 10, g_c4.max_depth_seen ? C_RED : C_GREY, "shadow depth after run %u (must be 0), overflows %u",
	   (unsigned)g_c4.max_depth_seen, (unsigned)g_c4.overflows);
}

static void page_c3(void)
{
	header("C3 compensation: raw vs compensated zones (333)");
	if (!g_c3.have) { at(0, 3, C_GREY, "not run"); return; }
	at(0, 3, C_WHITE, "c_zone %.3f us (quick)  c_inner %.3f us (empty zone)", g_c3.c_zone_us, g_c3.c_inner_us);
	at(0, 5, C_CYAN, "zone          truth us   raw us   err%%   comp us   err%%");
	for (int z = 0; z < C3_NZ; z++) {
		double e = g_c3.comp_err_pct[z];
		at(0, 6 + z, (e > 5 || e < -5) && z != C3_T ? C_YELLOW : C_WHITE, "%-13s %8.2f %8.2f %6.1f %8.2f %6.1f",
		   g_c3_name[z], g_c3.truth[z], g_c3.raw[z], g_c3.raw_err_pct[z], g_c3.comp[z], e);
	}
	at(0, 13, C_WHITE, "A/B per tree: %.2f us on, %.2f off", g_c3.tree_on_us, g_c3.tree_off_us);
	at(0, 14, C_WHITE, "overhead %.2f us, predicted 65 x c_zone %.2f us", g_c3.ab_actual_us, g_c3.ab_predicted_us);
}

static void page_c5(void)
{
	header("C5 sampler accuracy: fixed vs jittered period");
	if (!g_c5.have) { at(0, 3, C_GREY, "not run"); return; }
	int y = 3;
	at(0, y++, C_CYAN, "period   worst share error, points");
	at(0, y++, C_CYAN, "          fixed   jitter");
	for (int k = 0; k < 4; k++)
		at(0, y++, C_WHITE, "%5u   %6.2f   %6.2f", (unsigned)g_c5.fixed[k].period_us, g_c5.fixed[k].max_err_pts,
		   g_c5.jit[k].max_err_pts);
	y++;
	const C5Rate *r = &g_c5.jit[1];
	if (!r->have) return;
	at(0, y++, C_CYAN, "jitter 997 us  self%%  truth   incl%%  truth");
	for (int f = F_A; f <= F_D; f++)
		at(0, y++, C_WHITE, "%-13s %6.2f %6.2f %7.2f %6.2f", g_fn_name[f],
		   r->samples ? 100.0 * r->self[f] / r->samples : 0, 100.0 * r->truth_self[f],
		   r->samples ? 100.0 * r->incl[f] / r->samples : 0, 100.0 * r->truth_incl[f]);
	at(0, y++, C_GREY, "samples %u, other %u", (unsigned)r->samples, (unsigned)(r->samples - r->samples_main_work));
}

static void page_c5cost(void)
{
	header("C5 sampler cost per sample (us)");
	if (!g_c5.have) { at(0, 3, C_GREY, "not run"); return; }
	int y = 3;
	at(0, y++, C_CYAN, "period    mixed   jitter  reg-only   late p99");
	for (int k = 0; k < 4; k++)
		at(0, y++, C_WHITE, "%5u   %7.2f  %7.2f  %8.2f   %6u", (unsigned)g_c5.fixed[k].period_us,
		   g_c5.fixed[k].cost_us_per_sample, g_c5.jit[k].cost_us_per_sample, g_c5.reg[k].cost_us_per_sample,
		   (unsigned)g_c5.fixed[k].late_p99);
	y++;
	at(0, y++, C_CYAN, "CPU %% at each rate (mixed fixed)");
	for (int k = 0; k < 4; k++)
		at(0, y++, C_WHITE, "%5u   %5.2f%%", (unsigned)g_c5.fixed[k].period_us, g_c5.fixed[k].cpu_pct);
	y++;
	at(0, y++, C_WHITE, "handler body %.2f us (incl. 2 timer reads), %u calls", g_c5.body_us,
	   (unsigned)g_c5.body_samples);
	at(0, y++, C_GREY, "reg-only = spin loop, no memory: no cache refill");
}

static void page_c5t(void)
{
	header("C5 part 2: threads by wait markers + C7");
	const C5Threads *t = &g_c5.th;
	if (!t->have) { at(0, 3, C_GREY, "not run (L held at launch, or failed: see the log)"); return; }
	double w = t->wall_us > 0 ? t->wall_us : 1, n = t->samples ? t->samples : 1;
	int y = 3;
	at(0, y++, C_WHITE, "%u rounds, %.2f s, %u samples", (unsigned)t->rounds, w / 1e6, (unsigned)t->samples);
	at(0, y++, t->cur_waiting || t->cur_bad || t->stack_errors ? C_YELLOW : C_GREEN,
	   "tracking errors: waiting %u, bad %u, stack %u", (unsigned)t->cur_waiting, (unsigned)t->cur_bad,
	   (unsigned)t->stack_errors);
	y++;
	at(0, y++, C_CYAN, "                 samples%%   truth%%  runClocks%%");
	at(0, y++, C_WHITE, "worker           %7.2f  %7.2f   %7.2f", 100.0 * t->cur_worker / n,
	   100.0 * t->truth_worker_us / w, 100.0 * t->run_worker_us / w);
	at(0, y++, C_WHITE, "main             %7.2f  %7.2f   %7.2f", 100.0 * t->cur_main / n, 100.0 * t->truth_main_us / w,
	   100.0 * t->run_main_us / w);
	at(0, y++, C_WHITE, "none (idle)      %7.2f  %7.2f", 100.0 * t->cur_none / n, 100.0 * t->idle_us / w);
	at(0, y++, C_WHITE, "main in its wait %7.2f  %7.2f", 100.0 * t->main_wait_flag / n, 100.0 * t->truth_wait_us / w);
	y++;
	at(0, y++, C_WHITE, "main: work on top %u of %u", (unsigned)t->main_top_work, (unsigned)t->cur_main);
	at(0, y++, C_WHITE, "worker: busy fn on top %u of %u", (unsigned)t->worker_top_busy, (unsigned)t->cur_worker);
	y++;
	at(0, y++, C_WHITE, "C7: switches %u; main preempted %u (intr %u)", (unsigned)t->switches,
	   (unsigned)t->main_preempt_thread, (unsigned)t->main_preempt_intr);
	at(0, y++, C_WHITE, "C7: RunStatus %.2f us, SystemStatus %.2f us per call", t->cost_runstatus_us,
	   t->cost_sysstatus_us);
}

static void page_misc(void)
{
	header("C9 memory, C10 I/O, C11 clock probe");
	int y = 3;
	if (g_c9.have) {
		int ok = g_c9.counted_allocs == g_c9.pattern_allocs && g_c9.counted_frees == g_c9.pattern_frees &&
		         g_c9.counted_bytes == g_c9.pattern_bytes_expected;
		at(0, y++, ok ? C_GREEN : C_RED, "C9 pattern %u/%u/%u B counted %u/%u/%u B", (unsigned)g_c9.pattern_allocs,
		   (unsigned)g_c9.pattern_frees, (unsigned)g_c9.pattern_bytes_expected, (unsigned)g_c9.counted_allocs,
		   (unsigned)g_c9.counted_frees, (unsigned)g_c9.counted_bytes);
		at(0, y++, C_WHITE, "C9 leak 37: live +%u, uordblks %+d B", (unsigned)g_c9.leak_live_delta,
		   (int)g_c9.leak_uord_delta);
		at(0, y++, C_WHITE, "C9 malloc+free %.0f ns wrapped, %.0f real", g_c9.wrap_pair_ns, g_c9.real_pair_ns);
		at(0, y++, C_WHITE, "C9 mallinfo %.2f us, MaxFree %.2f, TotalFree %.2f", g_c9.mallinfo_us, g_c9.maxfree_us,
		   g_c9.totalfree_us);
	}
	y++;
	if (g_c10.have) {
		at(0, y++, C_WHITE, "C10 open+close p50 %.2f ms, max %.2f ms", g_c10.open_ms_p50, g_c10.open_ms_max);
		at(0, y++, g_c10.bytes == g_c10.bytes_expected ? C_GREEN : C_RED,
		   "C10 opens %u reads %u seeks %u bytes %u/%u", (unsigned)g_c10.opens, (unsigned)g_c10.reads,
		   (unsigned)g_c10.seeks, (unsigned)g_c10.bytes, (unsigned)g_c10.bytes_expected);
		at(0, y++, C_WHITE, "C10 4 KB reads %.2f MiB/s; wrap cost %.0f ns", g_c10.read_mib_s,
		   g_c10.wrap_ns - g_c10.real_ns);
	} else {
		at(0, y++, C_YELLOW, "C10 not run: rc 0x%08X", (unsigned)g_c10.file_rc);
	}
	y++;
	if (g_c11.have) {
		at(0, y++, C_WHITE, "C11 alone %.1f %.1f %.1f (%.2f%%)", g_c11.quiet[0], g_c11.quiet[1], g_c11.quiet[2],
		   g_c11.quiet_spread_pct);
		at(0, y++, C_WHITE, "C11 busy  %.1f %.1f %.1f (%.2f%%)", g_c11.busy[0], g_c11.busy[1], g_c11.busy[2],
		   g_c11.busy_spread_pct);
		at(0, y++, C_WHITE, "C11 windowed alone %.1f, busy %.1f MHz (getter %.0f)", g_c11.wq[0], g_c11.wb[0],
		   g_c11.getter);
		at(0, y++, g_c11.busy_disturbed && !g_c11.quiet_disturbed ? C_GREEN : C_YELLOW,
		   "C11 rule long vs windowed >2%%: alone %s, busy %s", g_c11.quiet_disturbed ? "DISTURBED" : "clean",
		   g_c11.busy_disturbed ? "caught" : "MISSED");
	}
}

static void page_help(void)
{
	header("how to run");
	int y = 3;
	at(0, y++, C_WHITE, "Run at ARK's default CPU clock (not a fixed 333/443):");
	at(0, y++, C_WHITE, "the test sets 333, then 222, then 333 again itself.");
	at(0, y++, C_WHITE, "It takes about 2 minutes. Do not press HOME or sleep.");
	y++;
	at(0, y++, C_WHITE, "At launch: hold R = keep the boot clock (no 222 run)");
	at(0, y++, C_WHITE, "           hold L = skip C5 part 2 (handler syscalls)");
	y++;
	at(0, y++, C_WHITE, "Log: profcal_log.txt next to the EBOOT, written once");
	at(0, y++, C_WHITE, "at the end. SELECT here saves shotNNN.bmp.");
	at(0, y++, C_WHITE, "Send the log and one shot of every page (11).");
}

static void redraw(void)
{
	pspDebugScreenClear();
	switch (page) {
	case 0: page_summary(); break;
	case 1: page_c1(0); break;
	case 2: page_c1(1); break;
	case 3: page_c2(); break;
	case 4: page_c3(); break;
	case 5: page_c4(); break;
	case 6: page_c5(); break;
	case 7: page_c5cost(); break;
	case 8: page_c5t(); break;
	case 9: page_misc(); break;
	default: page_help(); break;
	}
	at(0, 33, C_GREY, "page %d/%d  L/R page  SELECT shot  X exit  %s", page + 1, NPAGES, note);
}

/* ------------------------------------------------------------------ screenshots */
static int shot_number(const char *name)
{
	if (strlen(name) != 11 || strncasecmp(name, "shot", 4) != 0 || strcasecmp(name + 7, ".bmp") != 0) return -1;
	if (name[4] < '0' || name[4] > '9' || name[5] < '0' || name[5] > '9' || name[6] < '0' || name[6] > '9') return -1;
	return (name[4] - '0') * 100 + (name[5] - '0') * 10 + (name[6] - '0');
}

static int next_shot_index(const char *dir)
{
	static SceIoDirent entry;
	int next = 0;
	SceUID d = sceIoDopen(dir);
	if (d < 0) return -1;
	for (;;) {
		memset(&entry, 0, sizeof entry);     /* d_private must be NULL */
		if (sceIoDread(d, &entry) <= 0) break;
		int n = shot_number(entry.d_name);
		if (n >= next) next = n + 1;
	}
	sceIoDclose(d);
	return next;
}

static void put_u32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

int ui_screenshot(void)
{
	enum { HDR = 54, ROW = SCR_W * 3, PIX = ROW * SCR_H };
	char dir[256], path[300];
	snprintf(dir, sizeof dir, "%s", g_dir);
	size_t len = strlen(dir);
	if (len > 1 && dir[len - 1] == '/') dir[--len] = 0;
	int index = next_shot_index(dir);
	if (index < 0 || index > 999) return -1;
	snprintf(path, sizeof path, "%s/shot%03d.bmp", dir, index);
	unsigned char *bmp = (unsigned char *)malloc(HDR + PIX);
	if (!bmp) return -1;
	memset(bmp, 0, HDR);
	bmp[0] = 'B'; bmp[1] = 'M';
	put_u32(bmp + 2, HDR + PIX);
	put_u32(bmp + 10, HDR);
	put_u32(bmp + 14, 40);
	put_u32(bmp + 18, SCR_W);
	put_u32(bmp + 22, SCR_H);                /* bottom-up rows */
	bmp[26] = 1;
	bmp[28] = 24;
	put_u32(bmp + 34, PIX);
	unsigned char *p = bmp + HDR;
	for (int y = SCR_H - 1; y >= 0; y--)
		for (int x = 0; x < SCR_W; x++) {
			uint32_t c = FB[y * BUF_W + x];       /* 0xAABBGGRR */
			*p++ = (unsigned char)(c >> 16);
			*p++ = (unsigned char)(c >> 8);
			*p++ = (unsigned char)c;
		}
	SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_EXCL, 0777);
	int written = fd < 0 ? -1 : sceIoWrite(fd, bmp, HDR + PIX);
	if (fd >= 0) sceIoClose(fd);
	free(bmp);
	return written == HDR + PIX ? index : -1;
}

/* ------------------------------------------------------------------ loop */
void ui_results_loop(void)
{
	SceCtrlData pad;
	uint32_t old = 0xFFFFFFFFu;               /* ignore buttons still held from the launch */
	page = 0;
	note[0] = 0;
#ifdef PROFCAL_SMOKE
	/* emulator boot check: a screenshot of every page, then exit */
	for (page = 0; page < NPAGES; page++) {
		redraw();
		ui_screenshot();
	}
	return;
#endif
	redraw();
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);   /* waits for the next sample: one pass per frame */
		uint32_t pressed = pad.Buttons & ~old;
		old = pad.Buttons;
		if (pressed & PSP_CTRL_CROSS) return;
		if (g_exit) return;
		if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
			page = (page + (pressed & PSP_CTRL_RTRIGGER ? 1 : NPAGES - 1)) % NPAGES;
			note[0] = 0;
			redraw();
		}
		if (pressed & PSP_CTRL_SELECT) {
			note[0] = 0;
			redraw();                          /* the shot shows no note */
			int n = ui_screenshot();
			if (n >= 0) snprintf(note, sizeof note, "saved shot%03d.bmp", n);
			else snprintf(note, sizeof note, "screenshot FAILED");
			redraw();
		}
		scePowerTick(0);                       /* keep the results readable (no auto-off) */
	}
}
