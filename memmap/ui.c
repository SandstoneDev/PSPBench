/*
 * ui.c - the run screen, the results pages and screenshots.
 *
 * Results pages (L/R page, SELECT = screenshot shotNNN.bmp next to the EBOOT, X or HOME = exit,
 * TRIANGLE = the system-dialog test, SQUARE = give the volatile block back / take it back):
 *   1 summary: every kind of memory, its size, how to get it, its speed; the total beyond the heap;
 *     the measured CPU clock in large type (yellow warning when it is not 333 MHz)
 *   2 partition map (S1)        3 heap and partition 2 (S1)    4 volatile memory (S2)
 *   5 scratchpad (S3)           6 VRAM (S4)                    7 the library, live state
 *   8 the sleep and dialog tests (systest.c), live           9 how to run it
 * Every frame the loop calls systest_frame(): pspmem_poll(), the library's trace into the log, the
 * checks after a sleep.
 * Text: pspDebugScreen on the 8888 frame buffer at VRAM offset 0 (stride 512), the buffer the
 * display shows the whole time. Large digits: libpspdebug's 8x8 font drawn scaled (as MEBENCH /
 * POWERBENCH). Screenshots (as GEBENCH / MEBENCH / POWERBENCH): the number from ONE directory
 * listing (max + 1), PSP_O_EXCL so no file is ever overwritten, the whole BMP built in RAM and
 * written with one sceIoWrite.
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
#include "memmap.h"
#include "lib/pspmem.h"

int scePowerIsRequest(void);                /* libpsppower; not in psppower.h */

extern unsigned char msx[];                 /* libpspdebug's 8x8 font, 8 bytes per character */

#define FB      ((volatile uint32_t *)(VRAM_UNCACHED + TEXT_FB_OFS))
#define NPAGES  9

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

/* ------------------------------------------------------------------ formatting helpers */
const char *ui_size(uint32_t b)
{
	static char buf[8][16];
	static int k;
	char *o = buf[k++ & 7];
	if (b >= MB) snprintf(o, 16, "%.2f MB", b / 1048576.0);
	else if (b >= KB) snprintf(o, 16, "%u KB", (unsigned)(b / KB));
	else snprintf(o, 16, "%u B", (unsigned)b);
	return o;
}

const char *ui_rc(int rc)
{
	static char buf[8][12];
	static int k;
	char *o = buf[k++ & 7];
	if (rc >= 0) strcpy(o, "ok");
	else snprintf(o, 12, "%08X", (unsigned)rc);
	return o;
}

const char *err_name(int rc)
{
	switch ((unsigned)rc) {
	case 0x800200D1u: return "ILLEGAL_PERMISSION";
	case 0x800200D2u: return "ILLEGAL_ARGUMENT";
	case 0x800200D3u: return "ILLEGAL_ADDR";
	case 0x800200D6u: return "ILLEGAL_PARTITION_ID";
	case 0x800200D8u: return "ILLEGAL_ALLOC_TYPE";
	case 0x800200D9u: return "FAILED_ALLOC_MEMBLOCK";
	case 0x80020149u: return "ILLEGAL_PERMISSION_CALL";
	case 0x802B0200u: return "CANNOT_LOCK_VMEM";
	case 0x80000023u: return "PRIV_REQUIRED";
	case 0x80000107u: return "INVALID_MODE";
	default: return "";
	}
}

/* a speed figure in at most 5 characters, "-" when not measured */
static const char *f(double v)
{
	static char buf[16][8];
	static int k;
	char *o = buf[k++ & 15];
	if (v <= 0.0) strcpy(o, "-");
	else if (v >= 1000.0) snprintf(o, 8, "%.0f", v);
	else snprintf(o, 8, "%.1f", v);
	return o;
}

static const char *part_name(int pid)
{
	static const char *const n[NPART] = { "", "kernel", "user", "kernel 3", "kernel 4", "vshell=volatile",
		"SC user", "ME user", "ext SC kernel", "ext SC2 kernel", "ext ME kernel", "vshell kernel",
		"ext kernel" };
	return pid > 0 && pid < NPART ? n[pid] : "";
}

/* ------------------------------------------------------------------ pages */
static void header(const char *title)
{
	at(0, 0, C_WHITE, "MEMMAP b%d  %-34s page %d/%d", BUILD_NUM, title, page + 1, NPAGES);
	at(0, 1, C_GREY, "CPU %.1f MHz | fw %08X | p2 %s %s", g_s1.mhz, g_s1.fw, ui_size(g_s1.total_mem),
	   g_s1.ram64 ? "(64 MB layout)" : "(24 MB layout)");
}

static void speed_row(int y, uint32_t color, const char *name, const char *size, const Speed *s)
{
	if (!s || !s->have) {
		at(0, y, color, "%-10s %-9s  (not measured)", name, size);
		return;
	}
	at(0, y, color, "%-10s %-9s %5s %5s  %5s %5s  %5s %5s %5s", name, size, f(s->rd_c), f(s->rd_u), f(s->wr_c),
	   f(s->wr_u), f(s->lat_c), f(s->lat_u), f(s->dma_in));
}

static void page_summary(void)
{
	char big[32];
	header("summary");
	at(0, 3, C_CYAN, "%-10s %-9s %-11s  %-11s  %-11s %5s", "kind", "usable", "read MB/s", "write MB/s", "lat ns", "DMA");
	at(0, 4, C_CYAN, "%-10s %-9s %5s %5s  %5s %5s  %5s %5s %5s", "", "", "cach", "unc", "cach", "unc", "cach", "unc", "MB/s");
	speed_row(5, C_WHITE, "heap", ui_size(g_s1.heap_malloc_total), &g_speed[K_HEAP]);
	at(0, 6, C_WHITE, "%-10s %-9s  same DDR as the heap", "p2 rest", ui_size(g_s1.heap_max_free_after));
	speed_row(7, g_s2.try_rc == 0 ? C_WHITE : C_RED, "volatile", ui_size(vol_bytes()), &g_speed[K_VOL]);
	speed_row(8, g_s3.reached ? C_WHITE : C_RED, "scratch", ui_size(scr_bytes()), &g_speed[K_SCR]);
	speed_row(9, C_WHITE, "VRAM free", ui_size(vram_free_typical()), &g_speed[K_VRAM]);
	speed_row(10, C_GREY, "L1 16 KB", "(cache)", &g_speed[K_L1]);
	at(0, 12, C_GREY, "how: heap malloc | p2 rest sceKernelAllocPartitionMemory(2)");
	at(0, 13, C_GREY, " volatile sceKernelVolatileMemTryLock | scratch 0x00010000");
	at(0, 14, C_GREY, " VRAM: above a 16-bit double buffer + depth (0xCC000 used)");
	at(0, 15, C_YELLOW, "caveats: volatile must be given back for sleep and system");
	at(0, 16, C_YELLOW, " dialogs, then its contents are gone | CPU access to VRAM");
	at(0, 17, C_YELLOW, " stalls a drawing GE | p2 rest feeds thread stacks and IO");
	snprintf(big, sizeof big, "+%.2f MB", beyond_heap() / 1048576.0);
	at(0, 19, C_WHITE, "Total usable beyond the default heap (volatile + VRAM + scratch):");
	ui_big(8, 20 * 8 + 4, 4, beyond_heap() >= 4u * MB ? C_GREEN : C_YELLOW, big);
	at(0, 25, C_GREY, "plus the partition 2 reserve: %s (keep ~1 MB of it free)", ui_size(g_s1.heap_max_free_after));
	at(0, 26, C_GREY, "heap %s with p2 = %s; 64 MB layout gives up to 51 MB p2",
	   ui_size(g_s1.heap_malloc_total), ui_size(g_s1.total_mem));
	at(0, 27, C_GREY, "lat: cold random 64 B lines (L1: hot 8 KB) | DMA: heap -> kind");
	/* the clock every number above was measured at: large, measured (getters lie under ARK) */
	double off = g_s1.mhz / 333.0 - 1.0;
	int bad = off > 0.03 || off < -0.03;
	snprintf(big, sizeof big, "CPU %.0f MHz", g_s1.mhz);
	ui_big(8, 28 * 8 + 2, 3, bad ? C_YELLOW : C_GREEN, big);
	at(42, 29, C_GREY, "(measured)");
	if (bad)
		at(0, 31, C_YELLOW, "WARNING: not 333 MHz (%+.0f%%): speeds not comparable to 333 runs", off * 100.0);
	else
		at(0, 31, C_GREY, "the requested 333 MHz (within 3%%)");
}

static void page_parts(void)
{
	header("partition map (S1)");
	at(0, 3, C_CYAN, "pid name             result of sceKernelAllocPartitionMemory");
	for (int pid = 1; pid <= 12; pid++) {
		const PartRes *r = &g_s1.part[pid];
		if (r->rc_small < 0)
			at(0, 3 + pid, C_GREY, "%3d %-16s %08X %-22s", pid, part_name(pid), (unsigned)r->rc_small,
			   err_name(r->rc_small));
		else
			at(0, 3 + pid, C_GREEN, "%3d %-16s ok, largest %-9s at %08X", pid, part_name(pid),
			   ui_size(r->max_bytes), (unsigned)r->addr);
	}
	at(0, 17, C_WHITE, "p6 vs p2: %s", g_s1.p6_same_as_p2 == 1 ? "p6 is the same memory as p2 (alias)"
	                                   : g_s1.p6_same_as_p2 == 0 ? "p6 has memory of its own" : "not tested");
	at(0, 18, C_WHITE, "p5 can be ALLOCATED unlocked, but its memory faults until");
	at(0, 19, C_WHITE, "sceKernelVolatileMemLock opens it: use the lock, not p5.");
	at(0, 21, C_GREY, "User mode may allocate only from partitions whose attribute has");
	at(0, 22, C_GREY, "the user bit (uOFW sysmem partition.c): 2, 5, 6. The rest return");
	at(0, 23, C_GREY, "800200D6 ILLEGAL_PARTITION_ID (kernel, or does not exist).");
	at(0, 24, C_GREY, "largest = binary search in 4 KB steps; each block freed at once.");
}

static void page_heap(void)
{
	header("heap and partition 2 (S1)");
	at(0, 3, C_WHITE, "at main(): TotalFreeMemSize %s  MaxFreeMemSize %s", ui_size(g_s1.total_free0),
	   ui_size(g_s1.max_free0));
	at(0, 4, C_WHITE, "sceKernelTotalMemSize (partition 2 size): %s", ui_size(g_s1.total_mem));
	at(0, 6, C_CYAN, "newlib heap (PSP_HEAP_SIZE_KB(-4096) + THRESHOLD 4096)");
	at(0, 7, C_WHITE, "  malloc gave %s in %d chunks", ui_size(g_s1.heap_malloc_total), g_s1.heap_chunks);
	at(0, 8, C_WHITE, "  addresses %08X .. %08X", (unsigned)g_s1.heap_lo, (unsigned)g_s1.heap_hi);
	at(0, 9, C_WHITE, "  p2 still free with the heap full: %s", ui_size(g_s1.heap_max_free_after));
	at(0, 11, C_CYAN, "partition 2");
	at(0, 12, C_WHITE, "  largest block %s at %08X", ui_size(g_s1.part[2].max_bytes), (unsigned)g_s1.part[2].addr);
	at(0, 13, C_WHITE, "  greedy: %d blocks, %s in all", g_s1.p2_nblocks, ui_size(g_s1.p2_total_blocks));
	at(0, 15, C_CYAN, "addresses");
	at(0, 16, C_WHITE, "  main() %08X  stack %08X  first malloc %08X", (unsigned)g_s1.text_addr,
	   (unsigned)g_s1.stack_addr, (unsigned)g_s1.heap_first);
	at(0, 17, C_GREY, "  stack near 0x0B... = 64 MB layout, near 0x09F... = 24 MB");
	at(0, 19, C_YELLOW, "pspsdk today: ANY negative PSP_HEAP_SIZE_KB = largest free");
	at(0, 20, C_YELLOW, "block minus PSP_HEAP_THRESHOLD_SIZE_KB (default 512 KB).");
	at(0, 21, C_YELLOW, "So -1 and -4096 alone both leave only 512 KB for threads/IO;");
	at(0, 22, C_YELLOW, "set the threshold to keep a real reserve.");
	at(0, 24, C_GREY, "model: no user-mode API (sceKernelGetModel is kernel-only).");
}

static void page_volatile(void)
{
	const Speed *v = &g_speed[K_VOL];
	header("volatile memory (S2)");
	at(0, 3, C_WHITE, "TryLock rc %s %s", ui_rc(g_s2.try_rc), err_name(g_s2.try_rc));
	at(0, 4, C_WHITE, "  address %08X  size %s", (unsigned)g_s2.addr, ui_size(g_s2.size));
	at(0, 5, C_WHITE, "TryLock again while held: %s %s", ui_rc(g_s2.try2_rc), err_name(g_s2.try2_rc));
	at(0, 6, C_WHITE, "blocking Lock (2 s timeout): %s", g_s2.lock_timed_out ? "TIMED OUT (someone holds it)"
	                                                       : ui_rc(g_s2.lock_rc));
	at(0, 7, C_WHITE, "  address %08X  size %s", (unsigned)g_s2.lock_addr, ui_size(g_s2.lock_size));
	at(0, 8, C_WHITE, "p5 alloc while held: %s, largest %s", ui_rc(g_s2.p5_rc_locked), ui_size(g_s2.p5_max_locked));
	at(0, 9, g_s2.bad_words ? C_RED : C_GREEN, "pattern over the block: %u bad words", (unsigned)g_s2.bad_words);
	at(0, 11, C_CYAN, "speed, 1 MB      volatile    heap");
	at(0, 12, C_WHITE, "read cached     %8s  %8s MB/s", f(v->rd_c), f(g_speed[K_HEAP].rd_c));
	at(0, 13, C_WHITE, "read uncached   %8s  %8s MB/s", f(v->rd_u), f(g_speed[K_HEAP].rd_u));
	at(0, 14, C_WHITE, "write cached    %8s  %8s MB/s", f(v->wr_c), f(g_speed[K_HEAP].wr_c));
	at(0, 15, C_WHITE, "write uncached  %8s  %8s MB/s", f(v->wr_u), f(g_speed[K_HEAP].wr_u));
	at(0, 16, C_WHITE, "latency cached  %8s  %8s ns", f(v->lat_c), f(g_speed[K_HEAP].lat_c));
	at(0, 17, C_WHITE, "latency uncach. %8s  %8s ns", f(v->lat_u), f(g_speed[K_HEAP].lat_u));
	at(0, 18, C_WHITE, "DMA heap->vol   %8s  rc %s", f(v->dma_in), ui_rc(v->dma_in_rc));
	at(0, 19, C_WHITE, "DMA vol->heap   %8s  rc %s", f(v->dma_out), ui_rc(v->dma_out_rc));
	at(0, 21, C_CYAN, "power callback: suspends %u  resumes %u  given back %u",
	   (unsigned)g_pw_suspends, (unsigned)g_pw_resumes, (unsigned)g_pw_vol_unlocks);
	at(0, 23, C_GREY, "A suspend cannot finish while a program holds the block: the");
	at(0, 24, C_GREY, "kernel saves the GE eDRAM there (uOFW power/powerSwitch.c).");
	at(0, 25, C_GREY, "Give it back on PSP_POWER_CB_SUSPENDING; contents are lost.");
}

static void page_scratch(void)
{
	const Speed *s = &g_speed[K_SCR], *l = &g_speed[K_L1];
	header("scratchpad 0x00010000 (S3)");
	if (!g_s3.reached) {
		ui_big(8, 4 * 8, 3, C_RED, "NOT TESTED");
		at(0, 8, C_WHITE, "S3 was skipped (L held at launch) or did not reach its end.");
		at(0, 9, C_WHITE, "If the program crashed in S3, memmap_log.txt names the step.");
		return;
	}
	ui_big(8, 3 * 8, 2, C_GREEN, "USER MODE: OK");
	at(0, 6, C_WHITE, "word 0 at start 0x%08X; %u of 4096 words not zero", (unsigned)g_s3.first_word,
	   (unsigned)g_s3.nonzero_words);
	at(0, 7, g_s3.bad_words ? C_RED : C_GREEN, "pattern: %u bad words; original 16 KB restored: %s",
	   (unsigned)g_s3.bad_words, g_s3.restored ? "yes" : "NO");
	at(0, 8, C_WHITE, "store via 0x00010000 seen at once via 0x40010000: %s",
	   g_s3.cached_alias_coherent ? "yes" : "no");
	at(0, 10, C_CYAN, "speed (16 KB x64)  scratch     RAM L1    RAM uncached");
	at(0, 11, C_WHITE, "read cached view   %8s  %8s  %8s MB/s", f(s->rd_c), f(l->rd_c), f(l->rd_u));
	at(0, 12, C_WHITE, "read uncached      %8s", f(s->rd_u));
	at(0, 13, C_WHITE, "write cached view  %8s  %8s  %8s MB/s", f(s->wr_c), f(l->wr_c), f(l->wr_u));
	at(0, 14, C_WHITE, "write uncached     %8s", f(s->wr_u));
	at(0, 15, C_WHITE, "latency cold/cach. %8s  %8s  %8s ns", f(s->lat_c), f(l->lat_c), f(l->lat_u));
	at(0, 16, C_WHITE, "latency uncached   %8s", f(s->lat_u));
	at(0, 17, C_WHITE, "DMA heap->scratch  %8s MB/s rc %s", f(s->dma_in), ui_rc(s->dma_in_rc));
	at(0, 18, C_WHITE, "DMA scratch->heap  %8s MB/s rc %s", f(s->dma_out), ui_rc(s->dma_out_rc));
	at(0, 20, C_GREY, "RAM L1 = the same loops on 16 KB of heap after the first pass");
	at(0, 21, C_GREY, "(latency: 8 KB hot). The firmware clears the scratchpad when a");
	at(0, 22, C_GREY, "game starts and keeps it over a suspend (uOFW init.c, power).");
}

static void page_vram(void)
{
	const Speed *v = &g_speed[K_VRAM];
	header("VRAM (S4)");
	at(0, 3, C_WHITE, "sceGeEdramGetSize %s (0x%X)  GetAddr %08X", ui_size(g_s4.edram_size),
	   (unsigned)g_s4.edram_size, (unsigned)g_s4.edram_addr);
	at(0, 5, C_CYAN, "speed, 960 KB    VRAM        heap");
	at(0, 6, C_WHITE, "read cached     %8s  %8s MB/s", f(v->rd_c), f(g_speed[K_HEAP].rd_c));
	at(0, 7, C_WHITE, "read uncached   %8s  %8s MB/s", f(v->rd_u), f(g_speed[K_HEAP].rd_u));
	at(0, 8, C_WHITE, "write cached    %8s  %8s MB/s", f(v->wr_c), f(g_speed[K_HEAP].wr_c));
	at(0, 9, C_WHITE, "write uncached  %8s  %8s MB/s", f(v->wr_u), f(g_speed[K_HEAP].wr_u));
	at(0, 10, C_WHITE, "latency cached  %8s  %8s ns", f(v->lat_c), f(g_speed[K_HEAP].lat_c));
	at(0, 11, C_WHITE, "latency uncach. %8s  %8s ns", f(v->lat_u), f(g_speed[K_HEAP].lat_u));
	at(0, 12, C_WHITE, "DMA heap->VRAM  %8s MB/s rc %s", f(v->dma_in), ui_rc(v->dma_in_rc));
	at(0, 13, C_WHITE, "DMA VRAM->heap  %8s MB/s rc %s", f(v->dma_out), ui_rc(v->dma_out_rc));
	uint32_t sz = g_s4.edram_size;
	at(0, 15, C_CYAN, "free VRAM, 480x272 stride 512     at %s     at 4 MB", ui_size(sz));
	at(0, 16, C_WHITE, "16-bit x2, no depth            %10s  %10s", ui_size(sz - 0x88000u), ui_size(4u * MB - 0x88000u));
	at(0, 17, C_WHITE, "16-bit x2 + 16-bit depth       %10s  %10s", ui_size(sz - 0xCC000u), ui_size(4u * MB - 0xCC000u));
	at(0, 18, C_WHITE, "32-bit x2 + 16-bit depth       %10s  %10s", ui_size(sz - 0x154000u),
	   ui_size(4u * MB - 0x154000u));
	at(0, 20, C_GREY, "4 MB mode: sceGeEdramSetSize is sceGe_driver (kernel) only and");
	at(0, 21, C_GREY, "needs a PSP-2000+: phase 2, not used here. The GE was idle; CPU");
	at(0, 22, C_GREY, "access to VRAM stalls a drawing GE (MEMBENCH section 5).");
}

static void page_lib(void)
{
	pspmem_stats st;
	pspmem_get_stats(&st);
	header("library pspmem (S5)");
	static const char *const kn[4] = { "HEAP", "VOLATILE", "SCRATCH", "VRAM" };
	at(0, 3, C_CYAN, "kind      allocated   bad words  result");
	for (int k = 0; k < 4; k++) {
		int ok = !g_s5.alloc_fail[k] && !g_s5.bad[k];
		at(0, 4 + k, ok ? C_GREEN : (g_s5.alloc_fail[k] && !g_s5.bad[k] ? C_YELLOW : C_RED), "%-9s %-11s %9u  %s",
		   kn[k], ui_size(g_s5.got[k]), (unsigned)g_s5.bad[k], ok ? "OK" : g_s5.bad[k] ? "BAD" : "not available");
	}
	/* the report, line by line */
	int y = 9;
	const char *p = g_s5.report;
	while (*p && y < 14) {
		const char *e = strchr(p, '\n');
		int n = e ? (int)(e - p) : (int)strlen(p);
		if (n > 66) n = 66;
		at(0, y++, C_GREY, "%.*s", n, p);
		p = e ? e + 1 : p + strlen(p);
	}
	static const char *const vs[] = { "HELD", "given back for SLEEP", "given back for a DIALOG",
		"given back by the program", "WANTED, TryLock failing", "not available" };
	at(0, 15, C_CYAN, "live: volatile %s, generation %u", vs[pspmem_volatile_state()],
	   (unsigned)pspmem_volatile_generation());
	at(0, 16, C_WHITE, "callbacks %u  suspends %u  resumes %u  relocks %u  fails %u", (unsigned)st.callbacks,
	   (unsigned)st.suspends, (unsigned)st.resumes, (unsigned)st.relocks, (unsigned)st.relock_failures);
	at(0, 17, C_WHITE, "last power flags %08X", (unsigned)st.last_power_flags);
	at(0, 19, C_YELLOW, "pspmem_poll() runs every frame: it gives the block back when a");
	at(0, 20, C_YELLOW, "sleep is requested and takes it back (TryLock) after the resume.");
	at(0, 21, C_YELLOW, "Dialogs: pspmem_dialog_begin() before, pspmem_dialog_end() after.");
	at(0, 22, C_YELLOW, "Volatile = a cache: only data you can drop and rebuild.");
	at(0, 24, C_GREY, "The sleep and dialog tests are on the next page (R).");
}

static const char *dlg_line(const DlgRun *r, char *b, int n)
{
	if (!r->ran) { snprintf(b, n, "not run yet"); return b; }
	if (r->init_rc < 0) { snprintf(b, n, "InitStart %08X", (unsigned)r->init_rc); return b; }
	snprintf(b, n, "vis %dms close %dms %s relock %s/%dms", r->visible_ms, r->none_ms,
	         r->user_closed ? "user" : r->aborted ? "ABORT" : "-", ui_rc(r->end_rc), r->relock_ms);
	return b;
}

static void page_tests(void)
{
	pspmem_stats st;
	pspmem_get_stats(&st);
	header("sleep + dialog tests");
	int req = scePowerIsRequest(), sreq = scePowerIsSuspendRequired();
	char rq[16], sq[16];
	if (req >= 0) snprintf(rq, sizeof rq, "%d", req); else strcpy(rq, "n/a");   /* < 0: the NID is missing */
	if (sreq >= 0) snprintf(sq, sizeof sq, "%d", sreq); else strcpy(sq, "n/a");
	static const char *const vs[] = { "HELD", "given back: SLEEP", "given back: DIALOG", "given back: SQUARE",
		"TryLock failing", "n/a" };
	at(0, 3, C_WHITE, "volatile %s g%u | IsRequest %s  IsSuspendRequired %s", vs[pspmem_volatile_state()],
	   (unsigned)pspmem_volatile_generation(), rq, sq);
	at(0, 4, C_WHITE, "callbacks %u last %08X | suspends %u resumes %u relocks %u", (unsigned)st.callbacks,
	   (unsigned)st.last_power_flags, (unsigned)st.suspends, (unsigned)st.resumes, (unsigned)st.relocks);
	at(0, 6, C_CYAN, "SLEEP: slide POWER UP briefly (<2 s), let go. Wait ~5 s.");
	at(0, 7, C_CYAN, "       Slide POWER up again to wake it. Results show here.");
	if (g_sleep.control_released)
		at(0, 8, C_YELLOW, "SQUARE: block GIVEN BACK by hand (SQUARE again: take it)");
	else
		at(0, 8, C_GREY, "SQUARE: control run (gives the block back by hand)");
	if (g_sleep.req_ms < 0) {
		at(0, 10, C_GREY, "no sleep sign seen yet");
	} else {
		at(0, 10, C_WHITE, "sign t%d bits %u | given back t%d rc %s (%s)", (int)g_sleep.req_ms,
		   (unsigned)g_sleep.req_bits, (int)g_sleep.release_ms, ui_rc(g_sleep.release_rc), why_name(g_sleep.release_why));
		at(0, 11, g_sleep.suspending_ms >= 0 ? C_GREEN : C_RED, "SUSPENDING t%d  RESUME t%d  TryLock t%d rc %s",
		   (int)g_sleep.suspending_ms, (int)g_sleep.resume_ms, (int)g_sleep.relock_ms, ui_rc(g_sleep.relock_rc));
		at(0, 12, C_WHITE, "frame gap: RTC %u ms, system timer %u ms; sleeps %d",
		   (unsigned)g_sleep.gap_rtc_ms, (unsigned)g_sleep.gap_sys_ms, g_sleep.sleeps);
	}
	if (g_sleep.checked) {
		at(0, 13, C_WHITE, "kept over sleep: scratch %s  VRAM %s  volatile %s",
		   !g_sleep.scr ? "n/a" : g_sleep.scr_bad ? "NO" : "yes", g_sleep.vram_bad ? "NO" : "yes",
		   !g_sleep.vol_checked ? "?" : g_sleep.vol_bad ? "NO" : "yes");
		at(0, 14, C_GREY, "bad words: scratch %u/4096 VRAM %u/65536 volatile %u/262144", (unsigned)g_sleep.scr_bad,
		   (unsigned)g_sleep.vram_bad, (unsigned)g_sleep.vol_bad);
	}
	char b[80];
	at(0, 16, C_CYAN, "DIALOG (TRIANGLE): two message dialogs; close each one with");
	at(0, 17, C_CYAN, "the confirm button. (a) block given back first; (b) block held,");
	at(0, 18, C_CYAN, "given back after 3 s. Do the sleep test first.");
	at(0, 19, C_WHITE, "(a) %s", dlg_line(&g_dlg[0], b, sizeof b));
	at(0, 20, C_WHITE, "(b) %s", dlg_line(&g_dlg[1], b, sizeof b));
	if (g_dlg[1].ran && g_dlg[1].init_rc >= 0)
		at(0, 21, C_WHITE, "(b) given back at %d ms (-1 = it showed while held)", g_dlg[1].begin_ms);
	for (int k = 0; k < 2; k++) {
		const DlgRun *r = &g_dlg[k];
		if (!r->ran || r->init_rc < 0) continue;
		int o = snprintf(b, sizeof b, "%c ms:st", r->mode);
		for (int i = 0; i < r->nsteps && o < 60; i++)
			o += snprintf(b + o, sizeof b - o, " %u:%d", (unsigned)r->step[i].ms, r->step[i].status);
		at(0, 22 + k, C_GREY, "%.66s", b);
	}
	at(0, 25, C_GREY, "st: 0 none 1 init 2 visible 3 quit 4 finished; t = system ms");
	at(0, 26, C_GREY, "HOME while the block is held: does the exit menu appear?");
	at(0, 27, C_GREY, "(choose No to stay). Every step goes to memmap_log.txt.");
}

static void page_help(void)
{
	header("how to run");
	at(0, 3, C_WHITE, "Start from the XMB. About 15 s of tests, then these pages.");
	at(0, 4, C_WHITE, "Hold L while starting to skip the scratchpad test (S3).");
	at(0, 5, C_WHITE, "Clock 333/333/166; hold R to keep the boot clock (ARK 443).");
	at(0, 6, C_CYAN, "ARK settings that change the answer");
	at(0, 7, C_WHITE, "  highmem / 'Use Extra Memory' (PARAM.SFO MEMSIZE=1 is set):");
	at(0, 8, C_WHITE, "  on a 64 MB PSP partition 2 grows from 24 MB to up to 51 MB.");
	at(0, 9, C_WHITE, "  Run once with it on and once off for both answers.");
	at(0, 11, C_CYAN, "Results");
	at(0, 12, C_WHITE, "  memmap_log.txt next to the EBOOT (one write per section)");
	at(0, 13, C_WHITE, "  L/R page  SELECT screenshot (shotNNN.bmp)  X or HOME exit");
	at(0, 14, C_WHITE, "  TRIANGLE dialog test, SQUARE block back/held (page 8)");
	at(0, 15, C_WHITE, "  Sleep test: page 8 says how (POWER switch briefly)");
	at(0, 17, C_GREY, "User mode only: no kernel code, no kubridge, no hardware");
	at(0, 18, C_GREY, "register writes. 4 MB VRAM and the Media Engine's eDRAM need");
	at(0, 19, C_GREY, "kernel mode: documented in RESEARCH.md, not used.");
	at(0, 20, C_GREY, "Numbers from a real PSP only; an emulator's are not real.");
}

static void redraw(void)
{
	pspDebugScreenClear();
	switch (page) {
	case 0: page_summary(); break;
	case 1: page_parts(); break;
	case 2: page_heap(); break;
	case 3: page_volatile(); break;
	case 4: page_scratch(); break;
	case 5: page_vram(); break;
	case 6: page_lib(); break;
	case 7: page_tests(); break;
	default: page_help(); break;
	}
	at(0, 33, C_GREY, "L/R page SELECT shot TRIANGLE dialog SQUARE block X exit %s", note);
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
	int frame = 0;
	page = 0;
	note[0] = 0;
#ifdef MEMMAP_SMOKE
	/* emulator smoke build: a screenshot of every page, then exit */
	for (page = 0; page < NPAGES; page++) {
		redraw();
		ui_screenshot();
	}
	return;
#endif
	redraw();
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);   /* waits for the next sample: one pass per frame */
		uint32_t ev = systest_frame();         /* pspmem_poll() + the sleep test, every frame */
		uint32_t pressed = pad.Buttons & ~old;
		old = pad.Buttons;
		if (pressed & PSP_CTRL_CROSS) return;
		if (g_exit) return;
		if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
			page = (page + (pressed & PSP_CTRL_RTRIGGER ? 1 : NPAGES - 1)) % NPAGES;
			note[0] = 0;
			redraw();
		}
		if (pressed & PSP_CTRL_TRIANGLE) {
			systest_dialogs();
			page = 7;
			note[0] = 0;
			old = 0xFFFFFFFFu;
			redraw();
		}
		if (pressed & PSP_CTRL_SQUARE) {
			systest_toggle_hold();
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
		/* live pages: at once on a library event, else twice a second */
		if (page == 3 || page == 6 || page == 7) {
			if ((ev & (PSPMEM_EV_LOST | PSPMEM_EV_REGAINED | PSPMEM_EV_RESUMED)) || ++frame % 30 == 0) redraw();
		}
		scePowerTick(0);                       /* keep the results readable (no auto-off) */
	}
}
