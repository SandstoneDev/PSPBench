/*
 * ui.c - the run screen, the results pages and screenshots.
 *
 * Results pages (after the run):
 *   page 1  summary: the real clock, the battery, the phase table (mA, hours, deg C), total errors
 *           in large green / red digits
 *   page 2  per-phase details (normal run) or the stress timeline (stress run)
 *   page 3  stability details: checksums, error counts, the first failing repeat
 *   page 4  how to run it
 * L/R page, SELECT = screenshot (shotNNN.bmp next to the EBOOT), X or HOME = exit.
 *
 * Text: pspDebugScreen on the 8888 frame buffer at VRAM offset 0 (stride 512), the buffer the
 * display shows the whole time; the GE never draws there. Large digits: libpspdebug's 8x8 font
 * (`msx`) drawn scaled straight into that buffer (as MEBENCH).
 * Screenshots (as GEBENCH / MEBENCH): the number from ONE directory listing (max + 1), PSP_O_EXCL
 * so no file is ever overwritten, an absolute path, the whole BMP built in RAM and written with
 * one sceIoWrite.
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
#include "powerbench.h"

extern unsigned char msx[];                 /* libpspdebug's 8x8 font, 8 bytes per character */

#define FB      ((volatile uint32_t *)(VRAM_UNCACHED + TEXT_FB_OFS))
#define NPAGES  4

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

static void __attribute__((format(printf, 4, 5))) at(int x, int y, uint32_t color, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	text_at(x, y, color, fmt, ap);
	va_end(ap);
}

void ui_big(int px, int py, int scale, uint32_t color, const char *s)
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

/* a number, or "-" when there is none */
static const char *num(char *out, double v, int decimals, int have)
{
	if (!have) strcpy(out, "-");
	else snprintf(out, 16, "%.*f", decimals, v);
	return out;
}

/* The clock line: red when the request was not honoured (ARK's fixed cpuclock?), yellow for the
 * R run, where a measured clock above the getter is what ARK's "443" profile looks like. */
void ui_clock_warning(int y)
{
	if (g_run.clock_warn == 1)
		at(0, y, C_RED, "WARNING: measured %.0f MHz != requested %d: ARK clock setting?", g_run.real_mhz, g_run.req_mhz);
	else if (g_run.clock_warn == 2)
		at(0, y, C_YELLOW, "NOTE: measured %.0f MHz, getter says %d: ARK's clock is in effect", g_run.real_mhz,
		   g_run.getter_cpu);
}

/* A battery reading for the screen: the value, or "err" for a power-service error code (negative,
 * e.g. "detecting" right after the AC state changes). 8 rotating buffers: up to 8 per printf. */
const char *ui_iv(int v)
{
	static char buf[8][12];
	static int k;
	char *o = buf[k++ & 7];
	if (v < -100000) strcpy(o, "err");
	else snprintf(o, sizeof buf[0], "%d", v);
	return o;
}

/* ------------------------------------------------------------------ during the run */
/* repeats checked so far outside the reference round */
static unsigned run_repeats(int ck)
{
	unsigned t = 0;
	for (int p = PH_P0; p < PH_COUNT; p++) t += (unsigned)g_ck[ck].repeats[p];
	return t;
}

void ui_run_screen(const char *phase, uint32_t t_s, uint32_t total_s, const Sample *s)
{
	char a[16];
	uint32_t e = check_total_errors();
	pspDebugScreenClear();
	at(0, 0, C_WHITE, "POWERBENCH b%d   %s", BUILD_NUM, g_run.stress ? "LONG STRESS" : "battery and stability");
	at(0, 1, C_GREY, "clock %s | CPU measured %.1f MHz", g_run.clk_req, g_run.real_mhz);
	if (g_run.clock_warn) ui_clock_warning(2);
	ui_big(8, 4 * 8, 3, C_CYAN, phase);
	at(0, 8, C_WHITE, "%u / %u s", (unsigned)t_s, (unsigned)total_s);
	at(0, 10, C_WHITE, "current %s (raw, src %c)   %s mV   %s C", num(a, s->elec, 0, s->elec != ELEC_NONE), s->elec_src,
	   ui_iv(s->volt), ui_iv(s->temp));
	at(0, 11, C_WHITE, "battery %s%%   remain %s / %s mAh   life %s min", ui_iv(s->pct), ui_iv(s->remain), ui_iv(s->full),
	   ui_iv(s->life_min));
	if (s->online > 0) at(0, 12, C_RED, "CHARGER CONNECTED");
	at(0, 14, e ? C_RED : C_GREEN, "errors so far: %u", (unsigned)e);
	at(0, 15, C_GREY, "int %u  fpu %u  vfpu %u  ge %u (frames %u)  mem %u", run_repeats(CK_INT), run_repeats(CK_FPU),
	   run_repeats(CK_VFPU), run_repeats(CK_GE), (unsigned)g_ge_frames, (unsigned)mem_passes());
	at(0, 16, C_GREY, "(checks so far: CPU repeats, GE CRC frames, memory passes)");
	at(0, 19, C_YELLOW, "Do not touch the PSP: brightness, Wi-Fi, charger stay as they are.");
	at(0, 20, C_GREY, "HOME quits (the finished phases are already in powerbench_log.txt).");
}

/* ------------------------------------------------------------------ results pages */
static void header(const char *title)
{
	at(0, 0, C_WHITE, "POWERBENCH b%d  %-28s page %d/%d", BUILD_NUM, title, page + 1, NPAGES);
	at(0, 1, C_GREY, "clock %s | CPU measured %.1f MHz | getters %d/%d", g_run.clk_req, g_run.real_mhz, g_run.getter_cpu,
	   g_run.getter_bus);
	if (g_run.clock_warn) ui_clock_warning(2);
}

static uint32_t errors_of(int ck)
{
	uint32_t t = 0;
	for (int p = 0; p < PH_COUNT; p++) t += g_ck[ck].errors[p];
	return t;
}

static uint32_t repeats_of(int ck)
{
	uint32_t t = 0;
	for (int p = 0; p < PH_COUNT; p++) t += g_ck[ck].repeats[p];
	return t;
}

/* the RemainCapacity drop over a phase, "err" when either end is an error code */
static const char *drop_text(const PhaseStats *ps)
{
	if (ps->remain_start <= 0 || ps->remain_end <= 0) return "err";
	return ui_iv(ps->remain_start - ps->remain_end);
}

static void page_summary(void)
{
	char a[16], b[16], c[16], big[32];
	header(g_run.stress ? "summary (STRESS)" : "summary");
	const Sample *s0 = &g_run.bat_start, *s1 = &g_run.bat_end;
	at(0, 3, C_WHITE, "battery %s%% -> %s%%  %s -> %s mV  full %s mAh  Wi-Fi %s", ui_iv(s0->pct), ui_iv(s1->pct),
	   ui_iv(s0->volt), ui_iv(s1->volt), ui_iv(s1->full), g_run.wlan_switch < 0 ? "?" : g_run.wlan_switch ? "ON" : "off");
	uint32_t e = check_total_errors();
	snprintf(big, sizeof big, "ERRORS %u", (unsigned)e);
	ui_big(8, 5 * 8, 4, e ? C_RED : C_GREEN, big);
	at(0, 10, e ? C_RED : C_GREEN, "int %u  fpu %u  vfpu %u  ge %u/%u frames  mem %u bad words", (unsigned)errors_of(CK_INT),
	   (unsigned)errors_of(CK_FPU), (unsigned)errors_of(CK_VFPU), (unsigned)errors_of(CK_GE), (unsigned)repeats_of(CK_GE),
	   (unsigned)errors_of(CK_MEM));
	int y = 12;
	if (g_run.no_power) {
		ui_big(8, y * 8, 2, C_RED, "CHARGER CONNECTED");
		at(0, y + 3, C_RED, "Current cannot be measured on AC: no power numbers for this run.");
		y += 5;
	}
	if (!g_run.stress) {
		at(0, y++, C_CYAN, "phase     current mA  hours (full)  temp C    drop mAh  clock after");
		for (int p = PH_P0; p <= PH_P3; p++) {
			const PhaseStats *ps = &g_ps[p];
			if (ps->n == 0) { at(0, y++, C_GREY, "%-8s  not run", g_phase_name[p]); continue; }
			at(0, y++, ps->valid ? C_WHITE : C_YELLOW, "%-8s  %8s%s  %8s      %3s -> %-3s %6s   %6.1f%s", g_phase_name[p],
			   num(a, ps->cur_ma, 0, ps->cur_ma > 0), ps->cur_from_slope ? "s" : " ", num(b, ps->hours, 2, ps->hours > 0),
			   ui_iv(ps->temp_start), ui_iv(ps->temp_end), drop_text(ps), ps->mhz_end,
			   ps->valid ? "" : " CUT");
		}
		y++;
		const PhaseStats *ref = &g_ps[PH_P3];
		if (ref->elec_n && ref->slope_ma > 0)
			at(0, y++, C_GREY, "P3 Elec/slope %.2f (1.00 = Elec in mA), Elec sign %s, src %c", ref->cur_ma / ref->slope_ma,
			   ref->elec_neg > ref->elec_pos ? "-" : "+", ref->elec_src);
		else
			at(0, y++, C_GREY, "s = current from the RemainCapacity slope (Elec unavailable)");
		at(0, y++, C_GREY, "hours = FullCapacity / mean current, at this brightness and Wi-Fi");
	} else {
		const PhaseStats *ps = &g_ps[PH_STRESS];
		at(0, y++, C_CYAN, "stress %.0f s of full load (P3: CPU + VFPU + GE + memory)", ps->seconds);
		at(0, y++, C_WHITE, "current %s mA%s   hours (full) %s   %s -> %s C", num(a, ps->cur_ma, 0, ps->cur_ma > 0),
		   ps->cur_from_slope ? " (slope)" : "", num(b, ps->hours, 2, ps->hours > 0), ui_iv(ps->temp_start),
		   ui_iv(ps->temp_end));
		float mn = 1e9f, mx = 0;
		for (int r = 0; r < g_run.st_rows; r++) {
			if (g_run.st[r].mhz < mn) mn = g_run.st[r].mhz;
			if (g_run.st[r].mhz > mx) mx = g_run.st[r].mhz;
		}
		at(0, y++, C_WHITE, "clock during the run %s .. %s MHz (every %d s)", num(a, mn, 1, g_run.st_rows > 0),
		   num(c, mx, 1, g_run.st_rows > 0), STRESS_LOG_S);
		if (g_run.bat_start.online > 0 || ps->ac_seen) at(0, y++, C_YELLOW, "ran on AC: the current is not the battery's");
	}
	if (g_run.stop_reason[0]) at(0, y + 1, C_YELLOW, "stopped early: %s", g_run.stop_reason);
	at(0, 30, C_GREY, "boot clock %.1f MHz  end %.1f MHz  set rc %08x  fw %08x", g_run.boot_mhz, g_run.end_mhz,
	   (unsigned)g_run.set_rc, g_run.fw);
}

static void page_phases(void)
{
	char a[4][16];
	header("phase details");
	static const char *const rows[] = { "samples used/all", "Elec mean (raw)", "Elec min", "Elec max", "Elec changes",
		"slope mA (capacity)", "Elec / slope", "volt mean mV", "temp start C", "temp end C", "remain start mAh",
		"remain end mAh", "drop mAh", "percent start/end", "life min start/end", "hours (current)", "hours (slope)",
		"AC / charging seen", "clock after MHz" };
	at(0, 3, C_CYAN, "%-20s %11s %11s %11s %11s", "", "P0 idle", "P1 CPU", "P2 GE", "P3 full");
	for (int r = 0; r < (int)(sizeof rows / sizeof rows[0]); r++) {
		for (int p = 0; p < 4; p++) {
			const PhaseStats *ps = &g_ps[PH_P0 + p];
			char *o = a[p];
			int e = ps->elec_n > 0, run = ps->n > 0;
			if (!run) { strcpy(o, "-"); continue; }
			switch (r) {
			case 0: snprintf(o, 16, "%d/%d", ps->n_used, ps->n); break;
			case 1: num(o, ps->elec_mean, 1, e); break;
			case 2: num(o, ps->elec_min, 0, e); break;
			case 3: num(o, ps->elec_max, 0, e); break;
			case 4: snprintf(o, 16, "%d", ps->elec_changes); break;
			case 5: num(o, ps->slope_ma, 1, ps->slope_ma != 0); break;
			case 6: num(o, ps->slope_ma > 0 ? ps->cur_ma / ps->slope_ma : 0, 2, e && ps->slope_ma > 0); break;
			case 7: num(o, ps->volt_mean, 0, ps->volt_mean > 0); break;
			case 8: snprintf(o, 16, "%s", ui_iv(ps->temp_start)); break;
			case 9: snprintf(o, 16, "%s", ui_iv(ps->temp_end)); break;
			case 10: snprintf(o, 16, "%s", ui_iv(ps->remain_start)); break;
			case 11: snprintf(o, 16, "%s", ui_iv(ps->remain_end)); break;
			case 12: snprintf(o, 16, "%s", drop_text(ps)); break;
			case 13: snprintf(o, 16, "%s/%s", ui_iv(ps->pct_start), ui_iv(ps->pct_end)); break;
			case 14: snprintf(o, 16, "%s/%s", ui_iv(ps->life_start), ui_iv(ps->life_end)); break;
			case 15: num(o, ps->hours, 2, ps->hours > 0); break;
			case 16: num(o, ps->hours_slope, 2, ps->hours_slope > 0); break;
			case 17: snprintf(o, 16, "%d/%d", ps->ac_seen, ps->charging_seen); break;
			default: num(o, ps->mhz_end, 1, ps->mhz_end > 0); break;
			}
		}
		at(0, 4 + r, C_WHITE, "%-20s %11s %11s %11s %11s", rows[r], a[0], a[1], a[2], a[3]);
	}
	at(0, 24, C_GREY, "Elec: scePowerGetBatteryElec, raw sign; source P = written via the");
	at(0, 25, C_GREY, "pointer argument, R = return value. Means use samples after %d s.", SETTLE_SECONDS);
	at(0, 26, C_GREY, "slope = least-squares drop of RemainCapacity (mAh/h = mA), apart");
	at(0, 27, C_GREY, "from Elec: Elec/slope near 1.00 means Elec is in mA.");
}

static void page_stress(void)
{
	char a[16];
	header("stress timeline");
	at(0, 3, C_CYAN, " t s   elec    mV   C    %%   clock MHz   errors");
	int first = g_run.st_rows > 26 ? g_run.st_rows - 26 : 0;
	for (int r = first, y = 4; r < g_run.st_rows; r++, y++) {
		const typeof(g_run.st[0]) *x = &g_run.st[r];
		at(0, y, x->errors ? C_RED : C_WHITE, "%4u  %5d  %5d  %3d  %3u   %s   %6u", x->t_s, x->elec, x->volt, x->temp, x->pct,
		   num(a, x->mhz, 1, x->mhz > 0), (unsigned)x->errors);
	}
	if (!g_run.st_rows) at(0, 4, C_GREY, "no stress rows (this was not a stress run)");
	if (first) at(0, 30, C_GREY, "(the last 26 rows; all of them are in powerbench_log.txt)");
}

static void page_stability(void)
{
	header("stability");
	at(0, 3, C_CYAN, "test  reference   host const  repeats  errors  first fail");
	for (int k = 0; k < CK_COUNT; k++) {
		const Check *c = &g_ck[k];
		char ref[16], kc[16], ff[32];
		if (k == CK_MEM) strcpy(ref, "pattern");
		else if (c->have_ref) snprintf(ref, sizeof ref, "%08X", (unsigned)c->ref);
		else strcpy(ref, "-");
		if (c->konst) snprintf(kc, sizeof kc, "%08X%s", (unsigned)c->konst, c->ref == c->konst ? " =" : " !=");
		else strcpy(kc, "-");
		if (c->first_fail_phase >= 0)
			snprintf(ff, sizeof ff, "%s #%u", g_phase_name[c->first_fail_phase], (unsigned)c->first_fail_repeat);
		else strcpy(ff, "none");
		uint32_t e = errors_of(k);
		at(0, 4 + k, e ? C_RED : C_WHITE, "%-5s %-10s  %-11s %7u %7u  %s", g_check_name[k], ref, kc, (unsigned)repeats_of(k),
		   (unsigned)e, ff);
	}
	at(0, 10, C_CYAN, "errors per phase   REF     P1     P2     P3  STRESS");
	for (int k = 0; k < CK_COUNT; k++) {
		const Check *c = &g_ck[k];
		at(0, 11 + k, C_WHITE, "  %-14s %5u  %5u  %5u  %5u  %5u", g_check_name[k], (unsigned)c->errors[PH_REF],
		   (unsigned)c->errors[PH_P1], (unsigned)c->errors[PH_P2], (unsigned)c->errors[PH_P3], (unsigned)c->errors[PH_STRESS]);
	}
	const Check *f = &g_ck[CK_FPU];
	uint32_t fm = 0, fr = 0;
	for (int p = 0; p < PH_COUNT; p++) { fm += f->const_miss[p]; fr += f->repeats[p]; }
	at(0, 17, fm == 0 ? C_WHITE : C_YELLOW, "FPU vs host IEEE constant: %u of %u repeats differ%s", (unsigned)fm, (unsigned)fr,
	   (fm && fm == fr) ? " (all: systematic, not counted)" : "");
	at(0, 18, C_WHITE, "memory: %u MB block, %u passes, %.0f MB verified (even passes",
	   (unsigned)(g_run.mem_bytes >> 20), (unsigned)mem_passes(), (double)mem_words_checked() * 4.0 / 1048576.0);
	at(0, 19, C_WHITE, "uncached, odd cached after invalidate); GE: %u frames drawn", (unsigned)g_ge_frames);
	at(0, 21, C_GREY, "int: compared with the host constant (exact integer arithmetic).");
	at(0, 22, C_GREY, "fpu, vfpu, ge: compared with the run's first result, computed at the");
	at(0, 23, C_GREY, "boot clock before the clock change (REF). mem: bad 32-bit words.");
	at(0, 24, C_GREY, "ge repeats = CRC frames (256x256, %d blended textured triangles).", GE_CRC_TRIS);
}

static void page_help(void)
{
	header("how to run");
	at(0, 3, C_WHITE, "Hold a button while starting from the XMB (one clock per launch):");
	at(0, 4, C_WHITE, "  nothing 333 MHz   SQUARE 222 MHz   R keep ARK's clock (\"443\")");
	at(0, 5, C_WHITE, "  + TRIANGLE: long stress (%u min of full load, errors + battery", STRESS_SECONDS / 60u);
	at(0, 6, C_WHITE, "    every %d s). TRIANGLE alone = stress at 333.", STRESS_LOG_S);
	at(0, 8, C_CYAN, "Before each run");
	at(0, 9, C_WHITE, "  battery above 80%% for the first run, charger UNPLUGGED,");
	at(0, 10, C_WHITE, "  a fixed brightness (the same for all runs), Wi-Fi switch OFF,");
	at(0, 11, C_WHITE, "  for 222/333 runs: ARK's CPU clock setting at default.");
	at(0, 13, C_CYAN, "Phases (normal run, %u s each, START on the check screen)", (unsigned)PHASE_SECONDS);
	at(0, 14, C_WHITE, "  P0 idle   display on, CPU asleep");
	at(0, 15, C_WHITE, "  P1 CPU    integer + FPU + VFPU checksum loops");
	at(0, 16, C_WHITE, "  P2 GE     fill-heavy blended scene, CPU asleep");
	at(0, 17, C_WHITE, "  P3 full   CPU loops + GE + %u MB memory pattern test", (unsigned)(g_run.mem_bytes >> 20));
	at(0, 19, C_CYAN, "Results");
	at(0, 20, C_WHITE, "  powerbench_log.txt next to the EBOOT (one write per phase)");
	at(0, 21, C_WHITE, "  L/R page   SELECT screenshot (shotNNN.bmp)   X or HOME exit");
	at(0, 23, C_GREY, "User mode only: no kernel code, hardware registers or Media Engine.");
	at(0, 24, C_GREY, "Numbers from a real PSP on battery only; an emulator's are not real.");
}

static void redraw(void)
{
	pspDebugScreenClear();
	switch (page) {
	case 0: page_summary(); break;
	case 1: if (g_run.stress) page_stress(); else page_phases(); break;
	case 2: page_stability(); break;
	default: page_help(); break;
	}
	at(0, 33, C_GREY, "L/R page  SELECT screenshot  X exit   %s", note);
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
#ifdef POWERBENCH_SMOKE
	/* emulator smoke build: a screenshot of every page (the stress page included), then exit */
	for (page = 0; page < NPAGES; page++) {
		redraw();
		ui_screenshot();
	}
	g_run.stress = 1;
	page = 1;
	redraw();
	ui_screenshot();
	g_run.stress = 0;
	return;
#endif
	redraw();
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);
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
		scePowerTick(0);                       /* keep the results readable */
	}
}
