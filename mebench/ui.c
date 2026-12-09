/*
 * ui.c - MEBENCH results pages, shown after the run (the run itself scrolls its log on screen).
 *
 *   page 1  summary: clock setup, measured CPU clock, the ME CORE CLOCK in large digits, one line per test
 *   page 2  T1: dependent chains on both cores, Count
 *   page 3  T0 start/park, T2 handoff
 *   page 4  T3 ME memory
 *   page 5  T4 cache ops + coherency probes, S2 main-CPU cache ops, clock registers
 *   page 6-8 build 10+: T9d memory, E3 registers, T2e wait methods, T9 eDRAM sizes, T10 ME eDRAM (logged lines)
 *
 * L/R page, SELECT = screenshot (shotNNN.bmp next to the EBOOT), X = exit (HOME also exits).
 * Text: pspDebugScreen on the 8888 frame buffer at 0x44000000 (stride 512). Large digits: the same
 * 8x8 font (libpspdebug's `msx`), drawn scaled straight into that frame buffer.
 * Screenshots (as GEBENCH screen.c): the number from ONE directory listing (max + 1), PSP_O_EXCL so a
 * file is never overwritten, absolute path, the whole BMP built in memory and written with one sceIoWrite.
 * User mode only; writes nothing but the frame buffer and the screenshot files.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "ui.h"

#ifndef BUILD_NUM
#define BUILD_NUM 0
#endif

Results g_res;
extern const uint32_t chain_ops[CH_COUNT];
extern unsigned char msx[];                 /* libpspdebug's 8x8 font, 8 bytes per character */

#define FB        ((volatile uint32_t *)0x44000000u)
#define BUF_W     512
#define SCR_W     480
#define SCR_H     272
#define NPAGES    8
#define WHITE     0xFFFFFFFFu
#define GREEN     0xFF00FF00u
#define YELLOW    0xFF00FFFFu
#define RED       0xFF4040FFu
#define GREY      0xFFA0A0A0u
#define CYAN      0xFFFFFF00u

static int page;
static char note[64];

void results_init(void)
{
	memset(&g_res, 0, sizeof g_res);
}

/* ------------------------------------------------------------------ text helpers */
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

/* a number, or "-" when it was not measured (<= 0) */
static const char *num(char *out, double v, int decimals)
{
	if (v <= 0.0) strcpy(out, "-");
	else snprintf(out, 16, "%.*f", decimals, v);
	return out;
}

static void big_text(int px, int py, int scale, uint32_t color, const char *s)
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

static const char *me_state_text(void)
{
	switch (g_res.me_state) {
	case MES_EMULATOR: return "ME not run: emulator (PPSSPP has no Media Engine)";
	case MES_NO_GATE:  return "ME not run: no me_on.txt next to the EBOOT";
	case MES_SKIPPED:  return "ME not run: skipped (battery)";
	case MES_RAN:      return "ME: all tests ran";
	default:           return "ME: FAILED or incomplete - see mebench_log.txt";
	}
}

/* ------------------------------------------------------------------ pages */
static void header(const char *title)
{
	char a[16];
	at(0, 0, WHITE, "MEBENCH b%d  %-22s page %d/%d", BUILD_NUM, title, page + 1, NPAGES);
	at(0, 1, GREY, "clock %.22s | CPU measured %s MHz | get %d/%d", g_res.clk_req, num(a, g_res.sc_mhz, 1),
	   g_res.getter_cpu, g_res.getter_bus);
	if (g_res.clock_warn)
		at(0, 2, RED, "WARNING: measured CPU clock != request: ARK clock setting overrides?");
}

static void page_summary(void)
{
	char a[16], b[16], c[16];
	header("summary");
	if (g_res.t1_ok) {
		char big[32];
		snprintf(big, sizeof big, "ME %.1f MHz", g_res.me_mhz);
		big_text(8, 4 * 8, 4, GREEN, big);
		at(0, 8, WHITE, "ME core clock (addu chain, 128 vs 64 ops, timed by the main CPU)");
		at(0, 9, WHITE, "ME / main CPU = %.4f    ME CP0 Count %s MHz (Count/core %.3f)", g_res.me_mhz / g_res.sc_mhz,
		   num(a, g_res.count_mhz, 2), g_res.me_mhz > 0 ? g_res.count_mhz / g_res.me_mhz : 0.0);
	} else {
		big_text(8, 4 * 8, 3, YELLOW, "ME clock: -");
		if (g_res.me_why[0]) at(0, 9, YELLOW, "%.66s", g_res.me_why);
	}
	at(0, 11, g_res.me_state == MES_RAN ? GREEN : YELLOW, "%s", me_state_text());
	int y = 13;
	if (g_res.t0_ok)
		at(0, y, WHITE, "T0 start %u us + boot %u us, park %u us, kuKernelCall %s us", g_res.t0_kc[1], g_res.t0_al[1],
		   g_res.t0_pk[1], num(a, g_res.t0_kcall_us, 2));
	y++;
	if (g_res.t2_ok)
		at(0, y, WHITE, "T2 command %s us, ping-pong %s us, 4 KB publish %u us",
		   num(a, g_res.t2_nop_us, 2), num(b, g_res.t2_echo[0][0], 2), g_res.t2_pub[1][0]);
	y++;
	if (g_res.t3_ok)
		at(0, y, WHITE, "T3 RAM load %s ns, read %s MiB/s, copy %s MiB/s", num(a, g_res.t3_chase[4][0], 0),
		   num(b, g_res.t3_rd_c, 0), num(c, g_res.t3_cp, 0));
	y++;
	if (g_res.t4_probe_ok) {
		int ok = g_res.t4_p1[1] == 0 && g_res.t4_p2[1] == 0;
		at(0, y, ok ? GREEN : RED, "T4 coherency rules: %s (stale %u, lost %u when broken)", ok ? "OK" : "BAD",
		   g_res.t4_p1[0], g_res.t4_p2[0]);
	}
	y++;
	if (g_res.t9_verdict[0]) {
		static const char *const vt[8] = { "-", "not memory", "2 MB", "FAULT", "4 MB", ">= 4 MB", "unclear",
		                                   "inactive" };
		at(0, y, CYAN, "T9 ME eDRAM %s (W5''=7: %s, GE 4MB: %s) VRAM 4 MB: %s", vt[g_res.t9_verdict[0] % 8],
		   vt[g_res.t9_verdict[2] % 8], vt[g_res.t9_verdict[1] % 8],
		   g_res.t9_vram4 == 1 ? "yes" : g_res.t9_vram4 == 2 ? "NO" : "-");
	}
	y++;
	if (g_res.t10_ok)
		at(0, y, CYAN, "T10 ME eDRAM load %s ns (RAM %s), read %s MiB/s, 5 s drift %u, indep %s",
		   num(a, g_res.t10_lat[4], 0), num(b, g_res.t3_chase[4][0], 0), num(c, g_res.t10_bw[0], 0),
		   (unsigned)g_res.t10_drift, g_res.t10_indep == 1 ? "OK" : g_res.t10_indep == 2 ? "NO" : "-");
	y++;
	if (g_res.t10_pt[0]) {
		static const char lp[3] = { '-', 'L', 'D' };
		at(0, y, CYAN, "T10 eDRAM live P0..P3 (4MB on/off): %c %c %c %c  revive: %s", lp[g_res.t10_pt[0] % 3],
		   lp[g_res.t10_pt[1] % 3], lp[g_res.t10_pt[2] % 3], lp[g_res.t10_pt[3] % 3],
		   g_res.t10_revive == 1 ? "back" : g_res.t10_revive == 2 ? "still dead" : "-");
	}
	y += 2;
	at(0, y++, GREY, "main CPU addu: %s MHz (getter %d) - the ME figure", num(a, g_res.sc_mhz, 2), g_res.getter_cpu);
	at(0, y++, GREY, "uses the same loop, so both are real clocks, not getters.");
	at(0, y++, GREY, "model %d  fw %08x  set-clock rc %08x", g_res.model, g_res.fw, (unsigned)g_res.clk_rc);
}

static void page_clock(void)
{
	static const char *const kind[4] = { "addu", "add.s", "mul.s", "mult+mflo" };
	char a[16], b[16], c[16], d[16];
	header("T1 ME clock");
	at(0, 4, CYAN, "chain       main CPU            Media Engine");
	at(0, 5, CYAN, "            ns/op  cycles       ns/op  cycles");
	for (int k = 0; k < 4; k++) {
		double dn = chain_ops[2 * k + 1] - chain_ops[2 * k];
		double sop = (g_res.sc_us[2 * k + 1] - g_res.sc_us[2 * k]) / dn * 1000.0;
		double mop = g_res.t1_ok ? (g_res.me_us[2 * k + 1] - g_res.me_us[2 * k]) / dn * 1000.0 : 0;
		at(0, 6 + k, WHITE, "%-10s %6s  %6s       %6s  %6s", kind[k], num(a, sop, 3), num(b, sop * g_res.sc_mhz / 1000, 2),
		   num(c, mop, 3), num(d, mop * g_res.me_mhz / 1000, 2));
	}
	at(0, 11, WHITE, "clock by addu:   main CPU %s MHz    ME %s MHz", num(a, g_res.sc_mhz, 2), num(b, g_res.me_mhz, 2));
	if (g_res.t1_ok) {
		at(0, 12, WHITE, "ME / main CPU    %.4f", g_res.me_mhz / g_res.sc_mhz);
		at(0, 13, WHITE, "addu64 loop      %.2f ME cycles per rep (64 ops + loop)", g_res.me_us[0] * g_res.me_mhz);
		at(0, 14, WHITE, "ME CP0 Count     %s MHz (min %s max %s)", num(a, g_res.count_mhz, 2),
		   num(b, g_res.count_min, 2), num(c, g_res.count_max, 2));
		at(0, 15, WHITE, "Count / core     %.4f", g_res.count_mhz / g_res.me_mhz);
	}
	at(0, 17, GREY, "Method: the same code on both cores; the main CPU samples the");
	at(0, 18, GREY, "ME progress counter against its 1 MHz timer (3 x 200 ms).");
	at(0, 19, GREY, "128-op minus 64-op body = 64 ops: loop overhead cancels.");
	at(0, 20, GREY, "The clock is set once at launch, before the ME is taken over.");
}

static void page_handoff(void)
{
	static const int bo[4] = { 0, 64, 1024, 8192 };
	static const int dl[3] = { 0, 1, 100 };
	char a[16], b[16], c[16];
	header("T0 / T2 handoff");
	if (!g_res.t0_ok) { at(0, 4, YELLOW, "%s", me_state_text()); return; }
	at(0, 4, CYAN, "T0 start / park, 20 cycles (us)     best  median     max");
	at(0, 5, WHITE, "kernel call (stub+caches+release) %6u  %6u  %6u", g_res.t0_kc[0], g_res.t0_kc[1], g_res.t0_kc[2]);
	at(0, 6, WHITE, "release -> first heartbeat        %6u  %6u  %6u", g_res.t0_al[0], g_res.t0_al[1], g_res.t0_al[2]);
	at(0, 7, WHITE, "exit request -> parked            %6u  %6u  %6u", g_res.t0_pk[0], g_res.t0_pk[1], g_res.t0_pk[2]);
	at(0, 8, WHITE, "kuKernelCall(empty)               %s us", num(a, g_res.t0_kcall_us, 2));
	if (!g_res.t2_ok) return;
	at(0, 10, CYAN, "T2 round trip main CPU <-> ME (us) median     p99     max");
	at(0, 11, WHITE, "command issue -> ack              %s", num(a, g_res.t2_nop_us, 3));
	for (int i = 0; i < 4; i++)
		at(0, 12 + i, WHITE, "ping-pong, ME back-off %5d      %7s %7s %7s", bo[i], num(a, g_res.t2_echo[i][0], 2),
		   num(b, g_res.t2_echo[i][1], 2), num(c, g_res.t2_echo[i][2], 2));
	for (int i = 0; i < 3; i++)
		at(0, 16 + i, WHITE, "main CPU DelayThread(%3d) polls   %7u %7u %7u", dl[i], g_res.t2_delay[i][0],
		   g_res.t2_delay[i][1], g_res.t2_delay[i][2]);
	at(0, 20, CYAN, "4 KB ME -> main CPU, verified       median     max");
	at(0, 21, WHITE, "ME cached + hit-writeback         %7u %7u  %s", g_res.t2_pub[1][0], g_res.t2_pub[1][1],
	   g_res.t2_pub_bad[1] ? "BAD" : "OK");
	at(0, 22, WHITE, "ME uncached stores                %7u %7u  %s", g_res.t2_pub[0][0], g_res.t2_pub[0][1],
	   g_res.t2_pub_bad[0] ? "BAD" : "OK");
	at(0, 24, GREY, "ping-pong = batch means of 100 round trips (timer is 1 us).");
}

static void page_memory(void)
{
	static const char *const sz[6] = { "4 KB", "16 KB", "32 KB", "256 KB", "4 MB", "16 KB UNCACHED" };
	char a[16], b[16];
	header("T3 ME memory");
	if (!g_res.t3_ok) { at(0, 4, YELLOW, "%s", me_state_text()); return; }
	at(0, 4, CYAN, "pointer chase (ns per dependent load)  median    best");
	for (int i = 0; i < 6; i++)
		at(0, 5 + i, WHITE, "  %-16s                    %7s %7s", sz[i], num(a, g_res.t3_chase[i][0], 1),
		   num(b, g_res.t3_chase[i][1], 1));
	at(0, 12, CYAN, "1 MB, ME alone (MiB/s, median of 5)");
	at(0, 13, WHITE, "  read  lw cached                       %7s", num(a, g_res.t3_rd_c, 1));
	at(0, 14, WHITE, "  read  lw UNCACHED                     %7s", num(a, g_res.t3_rd_u, 1));
	at(0, 15, WHITE, "  write cached + hit-writeback          %7s", num(a, g_res.t3_wr_c, 1));
	at(0, 16, WHITE, "  write UNCACHED sw                     %7s", num(a, g_res.t3_wr_u, 1));
	at(0, 17, WHITE, "  copy RAM->RAM (words, unrolled 16)    %7s  %s", num(a, g_res.t3_cp, 1),
	   g_res.t3_cp_ok ? "OK" : "BAD");
	at(0, 19, GREY, "Times by the ME's CP0 Count (rate from T1). Main CPU asleep,");
	at(0, 20, GREY, "GE idle. Compare: main CPU DDR miss 218 ns (MEMBENCH).");
}

static void page_cache(void)
{
	static const char *const opn[3] = { "hit-WB", "hit-INV", "hit-WBINV" };
	static const int sz[3] = { 64, 1024, 16384 };
	char a[16], b[16], c[16];
	header("T4 / S2 cache");
	if (g_res.t4_ok) {
		at(0, 4, CYAN, "ME cache op, ns per call   not-cached / clean / dirty");
		for (int op = 0; op < 3; op++)
			for (int s = 0; s < 3; s++)
				at(0, 5 + op * 3 + s, WHITE, "  %-9s %5d B          %7s %7s %7s", opn[op], sz[s],
				   num(a, g_res.t4_op[op][s][0], 0), num(b, g_res.t4_op[op][s][1], 0), num(c, g_res.t4_op[op][s][2], 0));
		at(0, 14, WHITE, "  index-WBINV all (16 KB)  %7s %7s %7s", num(a, g_res.t4_all[0], 0), num(b, g_res.t4_all[1], 0),
		   num(c, g_res.t4_all[2], 0));
	} else {
		at(0, 4, YELLOW, "%s", me_state_text());
	}
	if (g_res.t4_probe_ok) {
		at(0, 16, CYAN, "coherency probe          rule broken   rule followed");
		at(0, 17, g_res.t4_p1[1] ? RED : WHITE, "  stale read (of 1024)      %6u        %6u  %s", g_res.t4_p1[0], g_res.t4_p1[1],
		   g_res.t4_p1[1] ? "BAD" : "OK");
		at(0, 18, g_res.t4_p2[1] ? RED : WHITE, "  lost update (of 64)       %6u        %6u  %s", g_res.t4_p2[0], g_res.t4_p2[1],
		   g_res.t4_p2[1] ? "BAD" : "OK");
	}
	at(0, 20, CYAN, "main CPU sceKernelDcache*Range, us (clean/dirty)");
	for (int s = 0; s < 3; s++)
		at(0, 21 + s, WHITE, "  %5d B  WB %4.2f/%4.2f  INV %4.2f/%4.2f  WBINV %4.2f/%4.2f", sz[s], g_res.scop[s][0][0],
		   g_res.scop[s][0][1], g_res.scop[s][1][0], g_res.scop[s][1][1], g_res.scop[s][2][0], g_res.scop[s][2][1]);
	at(0, 24, WHITE, "  WritebackInvalidateAll 16 KB   %.2f / %.2f", g_res.sc_all[0], g_res.sc_all[1]);
	if (g_res.have_regs) {
		const MeRegs *r = &g_res.regs0;
		at(0, 26, CYAN, "clock registers (read only, before the ME run)");
		at(0, 27, WHITE, "  BC1000FC %08x  BC100068 %08x  BC10004C %08x", (unsigned)r->pll_fc, (unsigned)r->pll_68,
		   (unsigned)r->reset_4c);
		at(0, 28, WHITE, "  BC200000 %08x  BC200004 %08x  BC200008 %08x", (unsigned)r->div0, (unsigned)r->div1,
		   (unsigned)r->div2);
	}
}

/* pages 6-7: the T9d / E3 / T2e / T9 lines as logged, wrapped at 60 columns, 29 rows per page */
static void page_lines(int part)
{
	header(part ? "T9 / T10 (cont.)" : "T2e / T9 / T10");
	int row = 0, y = 4;
	for (int i = 0; i < g_res.p6_n; i++) {
		const char *s = g_res.p6[i];
		int len = (int)strlen(s);
		for (int o = 0; o < len || o == 0; o += 60) {
			int show = row >= part * 29 && row < (part + 1) * 29;
			if (show) {
				char t[61];
				snprintf(t, sizeof t, "%.60s", s + o);
				uint32_t col = s[0] == '-' ? CYAN : (strstr(s, "STALL") || strstr(s, "INVALID") ||
				                                    strstr(s, "NOT ") || strstr(s, "ALIASES")) ? YELLOW : WHITE;
				at(0, y++, col, "%s", t);
			}
			row++;
			if (len == 0) break;
		}
	}
	if (!g_res.p6_n) at(0, 4, YELLOW, "%s", "no T2e / T9 lines (ME not run)");
}

static void redraw(void)
{
	pspDebugScreenClear();
	switch (page) {
	case 0: page_summary(); break;
	case 1: page_clock(); break;
	case 2: page_handoff(); break;
	case 3: page_memory(); break;
	case 4: page_cache(); break;
	case 5: page_lines(0); break;
	case 6: page_lines(1); break;
	default: page_lines(2); break;
	}
	at(0, 33, GREY, "L/R page  SELECT screenshot  X exit   %s", note);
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

static int save_screenshot(void)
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
	uint32_t old = 0xFFFFFFFFu;               /* ignore buttons still held from the run */
	page = 0;
	note[0] = 0;
#ifdef MEBENCH_SMOKE
	/* emulator smoke build (never deploy): FAKE ME numbers (the emulator has no ME) so every table is drawn,
	   a screenshot of every page, then exit */
	if (!g_res.t1_ok) {
		g_res.t0_ok = g_res.t1_ok = g_res.t2_ok = g_res.t3_ok = g_res.t4_ok = g_res.t4_probe_ok = 1;
		g_res.me_state = MES_RAN;
		snprintf(g_res.clk_req, sizeof g_res.clk_req, "SMOKE: FAKE ME NUMBERS");
		for (int v = 0; v < CH_COUNT; v++) g_res.me_us[v] = g_res.sc_us[v] * 1.001;
		g_res.me_mhz = 332.7; g_res.count_mhz = 332.7; g_res.count_min = 332.6; g_res.count_max = 332.8;
		for (int i = 0; i < 3; i++) { g_res.t0_kc[i] = 40 + i; g_res.t0_al[i] = 9 + i; g_res.t0_pk[i] = 2 + i; }
		g_res.t0_kcall_us = 1.23; g_res.t2_nop_us = 0.95;
		for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) g_res.t2_echo[i][j] = 0.8 + i + j;
		for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) g_res.t2_delay[i][j] = 100u * (i + 1) + j;
		g_res.t2_pub[0][0] = 31; g_res.t2_pub[0][1] = 40; g_res.t2_pub[1][0] = 28; g_res.t2_pub[1][1] = 35;
		for (int i = 0; i < 6; i++) { g_res.t3_chase[i][0] = 3.0 + 50 * i; g_res.t3_chase[i][1] = 2.9 + 50 * i; }
		g_res.t3_rd_c = 140; g_res.t3_rd_u = 30; g_res.t3_wr_c = 110; g_res.t3_wr_u = 115; g_res.t3_cp = 95;
		g_res.t3_cp_ok = 1;
		for (int o = 0; o < 3; o++) for (int z = 0; z < 3; z++) for (int q = 0; q < 3; q++) g_res.t4_op[o][z][q] = 10 * (o + z + q + 1);
		g_res.t4_all[0] = 2000; g_res.t4_all[1] = 2100; g_res.t4_all[2] = 5000;
		g_res.t4_p1[0] = 1024; g_res.t4_p2[0] = 64;
		g_res.have_regs = 1;
	}
	for (page = 0; page < NPAGES; page++) {
		redraw();
		save_screenshot();
	}
	return;
#endif
	redraw();
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);
		uint32_t pressed = pad.Buttons & ~old;
		old = pad.Buttons;
		if (pressed & PSP_CTRL_CROSS) return;
		if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
			page = (page + (pressed & PSP_CTRL_RTRIGGER ? 1 : NPAGES - 1)) % NPAGES;
			note[0] = 0;
			redraw();
		}
		if (pressed & PSP_CTRL_SELECT) {
			note[0] = 0;
			redraw();                          /* the shot shows no note */
			int n = save_screenshot();
			if (n >= 0) snprintf(note, sizeof note, "saved shot%03d.bmp", n);
			else snprintf(note, sizeof note, "screenshot FAILED");
			redraw();
		}
		sceDisplayWaitVblankStart();
	}
}
