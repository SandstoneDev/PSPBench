/*
 * dlgdiag.c - build 3: why does the system message dialog never appear on a real PSP?
 *
 * The facts from build 2 (PSP-3008, 6.61 ARK, with ARK's extra memory on and off):
 *   - sceUtilityMsgDialogInitStart returns 0, the status stays 1 (INIT) for 60 s, never 2 (VISIBLE);
 *   - sceUtilityMsgDialogAbort returns 0x80110001 (wrong status: Abort works only while VISIBLE);
 *   - afterwards a TryLock of the volatile block fails (0x802B0200): the dialog took the lock.
 *   PPSSPP shows the same dialog after 0.3 s. So the status never leaves INIT on hardware only.
 *
 * What INIT covers (a decompile of the firmware's utility module, github.com/yne/js-psp,
 * reverse/utility.c): InitStart sets the status to 1 and starts a thread "SceUtilityInit"
 * (priority = the param's accessThread field, 2 KB stack). That thread takes the volatile lock with
 * the BLOCKING sceKernelVolatileMemLock, then loads flash0:/vsh/module/pafmini.prx (if PAF is not
 * loaded), common_gui.prx, common_util.prx and dialogmain.prx into partition 5 (the 4 MB volatile
 * area). The dialog module then switches the status to 2. Sony's own SDK change log says the same
 * from the other side: "the volatile memory area cannot be used when the utility is in process"
 * (Library history, Power Service, release 1.5.0 beta). So a dialog stuck in INIT that holds the
 * lock is stuck AFTER the lock: loading or starting its modules, or one of the threads they start.
 *
 * This file is the "dialog diagnostics" mode: no S1-S5, the volatile block never taken, the dialog
 * run once per variant (see dv_info below) with a full status timeline and, while it is stuck,
 * what the system is doing:
 *   - the new threads (name, state, priority, what each one waits on: semaphore / event flag name);
 *   - the new modules (did pafmini / common_gui / common_util / dialogmain load?);
 *   - partition 2's free memory over time (does the dialog take user memory, and how much?);
 *   - at the give-up: a TryLock + Unlock of the volatile block (who holds it now?);
 *   - afterwards: did the dialog write VRAM above our two frame buffers (0x110000..0x1FFFFF)?
 * The same probes (dlg_probe_base / dlg_dump / dlg_p2) also run in the normal run's dialog test
 * (systest.c), so a b3 normal run answers the same questions for the b2 situation.
 *
 * A dialog that never leaves INIT cannot be closed (Abort needs VISIBLE, ShutdownStart needs
 * QUIT), and the utility then refuses every later InitStart. So a run stops at the first variant
 * that gets stuck; the next variants need a fresh launch (the page says which one to select).
 *
 * Every probe is user mode: SysMemUserForUser, ThreadManForUser, ModuleMgrForUser, sceSuspend,
 * sceDisplay, sceGe, sceUtility. Reads of other modules' objects may be refused: the rc is logged.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspge.h>
#include <psppower.h>
#include <pspgu.h>
#include <psputility.h>
#include <pspsuspend.h>
#include <psputils.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "memmap.h"

int sceKernelTotalMemSize(void);       /* stubs.S */

#ifdef MEMMAP_SMOKE
#define DV_CLOSE_TIMEOUT_MS 1500       /* nobody presses the button in the emulator */
#else
#define DV_CLOSE_TIMEOUT_MS 30000      /* the owner closes a visible dialog with X */
#endif
#define DV_VISIBLE_TIMEOUT_MS 20000    /* not VISIBLE after 20 s: dump, lock probe, Abort */
#define DV_GIVEUP_MS          5000     /* after that Abort: wait this long for NONE, then give up */
#define DV_TOTAL_MS           60000
#define DV_EARLY_DUMP_MS      3000     /* still INIT after 3 s: one dump (PPSSPP needs 0.3 s) */

/* VRAM in this mode: the pspsdk sample's layout. Two 512-wide frame buffers at 0 and 0x88000, a
 * depth buffer pointer at 0x110000 that is never written (we clear colour only, depth test off).
 * So 0x110000..0x1FFFFF (S4's 960 KB test area) is never touched by this program during a dialog:
 * zero before every variant (D4: S4's pattern), checked after it. */
#define DV_FB1      0x088000u
#define DV_ZBUF     0x110000u
#define DV_AREA     VTEST_OFS
#define DV_AREA_LEN VTEST_SIZE
#define DV_SEED     0x7E57AB1Eu        /* S4's pattern seed */

enum { DV_D1 = 0, DV_D2, DV_D3, DV_D4, DV_D5, DV_D6, DV_COUNT };

static const struct {
	const char *tag;                /* on the page, 34 characters at most */
	const char *what;               /* in the log */
} dv_info[DV_COUNT] = {
	{ "boot state, 8888, block free", "at boot, before any memory test: 8888 frame buffers at stride 512 (MEMMAP's "
	                                  "own format), volatile block never taken, system language" },
	{ "16-bit 5650 frame buffer", "as D1, but the draw buffer is 16-bit 5650 (MEMMAP is already 8888 / 512: this is "
	                              "the control that says whether the format matters at all)" },
	{ "newlib heap malloc'ed full", "as D1, with the whole newlib heap malloc'ed and held (256 KB, then 4 KB chunks, "
	                                "each touched): the 'exhausted heap' of a port" },
	{ "VRAM pattern at +0x110000", "as D1, with S4's test pattern written over VRAM 0x110000..0x1FFFFF (what S4 and "
	                               "the library's VRAM arena leave there)" },
	{ "language forced to English", "as D1, with the dialog's language forced to English (1) instead of the system "
	                                "language (a font the dialog must load?)" },
	{ "partition 2 squeezed: 512 KB", "as D1, with partition 2 taken down to 512 KB free (what pspsdk's default heap "
	                                  "threshold leaves a port)" },
};

typedef struct {
	int ran;
	int init_rc;
	int nsteps;
	DlgStep step[DLG_STEPS];
	int visible_ms, none_ms;
	int user_closed, aborted, abort_rc, button;
	int stuck;                      /* never back to NONE: the utility is busy for the rest of this launch */
	int lock_rc, unlock_rc;         /* TryLock / Unlock of the volatile block at the give-up (1 = not probed) */
	uint32_t p2_total0, p2_max0;    /* partition 2 free before InitStart */
	uint32_t p2_total_min, p2_max_min;
	uint32_t vram_changed, vram_first, vram_last;
	char setup[64];                 /* what the variant's setup did */
} DvRes;

static DvRes g_dv[DV_COUNT];
static int g_busy;                  /* a dialog never went back to NONE in this launch */
static int g_sel;
static const char *g_mode_name;
static unsigned int __attribute__((aligned(16))) g_dv_list[4096];
static pspUtilityMsgDialogParams g_prm;   /* Sony: the param must stay in memory while the dialog runs */

/* ================================================================== probes shared with systest.c */
#define MAX_IDS 96
static SceUID g_base_thr[MAX_IDS], g_base_mod[MAX_IDS];
static int g_nbase_thr, g_nbase_mod;

void dlg_p2(uint32_t *total, uint32_t *maxb)
{
	*total = (uint32_t)sceKernelTotalFreeMemSize();
	*maxb = (uint32_t)sceKernelMaxFreeMemSize();
}

static int in_list(const SceUID *l, int n, SceUID id)
{
	for (int i = 0; i < n; i++)
		if (l[i] == id) return 1;
	return 0;
}

/* the threads and modules that exist before InitStart: a dump lists only what the dialog added */
void dlg_probe_base(void)
{
	int n = 0;
	g_nbase_thr = g_nbase_mod = 0;
	if (sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, g_base_thr, MAX_IDS, &n) >= 0)
		g_nbase_thr = n < MAX_IDS ? n : MAX_IDS;
	n = 0;
	if (sceKernelGetModuleIdList(g_base_mod, MAX_IDS * (int)sizeof(SceUID), &n) >= 0)
		g_nbase_mod = n < MAX_IDS ? n : MAX_IDS;
}

static const char *wait_name(int t)
{
	/* SCE_KERNEL_WAITTYPE numbers of the firmware's thread manager (pspsdk pspthreadman.h, uOFW) */
	static const char *const n[] = { "-", "sleep", "delay", "sema", "eventflag", "mbx", "vpl", "fpl", "msgpipe",
	                                 "thread end" };
	return t >= 0 && t < (int)(sizeof n / sizeof n[0]) ? n[t] : "other";
}

static const char *state_name(int s)
{
	static char b[24];
	b[0] = 0;
	if (s & PSP_THREAD_RUNNING) strcat(b, "run ");
	if (s & PSP_THREAD_READY) strcat(b, "ready ");
	if (s & PSP_THREAD_WAITING) strcat(b, "WAIT ");
	if (s & PSP_THREAD_SUSPEND) strcat(b, "susp ");
	if (s & PSP_THREAD_STOPPED) strcat(b, "dormant ");
	if (s & PSP_THREAD_KILLED) strcat(b, "dead ");
	return b;
}

/* the name of what a waiting thread waits on, when user mode may read it */
static void wait_obj(int type, SceUID id, char *out, int n)
{
	int rc;
	if (type == 3) {
		SceKernelSemaInfo si;
		memset(&si, 0, sizeof si);
		si.size = sizeof si;
		rc = sceKernelReferSemaStatus(id, &si);
		if (rc >= 0) { snprintf(out, n, "sema \"%s\" count %d", si.name, si.currentCount); return; }
	} else if (type == 4) {
		SceKernelEventFlagInfo ei;
		memset(&ei, 0, sizeof ei);
		ei.size = sizeof ei;
		rc = sceKernelReferEventFlagStatus(id, &ei);
		if (rc >= 0) { snprintf(out, n, "eventflag \"%s\" bits %08X", ei.name, (unsigned)ei.currentPattern); return; }
	} else {
		snprintf(out, n, "%s id %08X", wait_name(type), (unsigned)id);
		return;
	}
	snprintf(out, n, "%s id %08X (refer rc %08X)", wait_name(type), (unsigned)id, (unsigned)rc);
}

/* one dump into the log: partition 2, the new threads, the new modules */
void dlg_dump(const char *tag)
{
	static SceUID ids[MAX_IDS];
	uint32_t tot, mx;
	int n = 0, rc;
	dlg_p2(&tot, &mx);
	log_printf("  [%s] partition 2 free %u B (largest %u B)\n", tag, (unsigned)tot, (unsigned)mx);

	rc = sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, ids, MAX_IDS, &n);
	if (rc < 0) {
		log_printf("  [%s] threads: sceKernelGetThreadmanIdList rc %08X\n", tag, (unsigned)rc);
	} else {
		int shown = 0;
		if (n > MAX_IDS) n = MAX_IDS;
		for (int i = 0; i < n; i++) {
			if (in_list(g_base_thr, g_nbase_thr, ids[i])) continue;
			SceKernelThreadInfo ti;
			memset(&ti, 0, sizeof ti);
			ti.size = sizeof ti;
			rc = sceKernelReferThreadStatus(ids[i], &ti);
			if (rc < 0) {
				log_printf("  [%s] new thread %08X: refer rc %08X\n", tag, (unsigned)ids[i], (unsigned)rc);
			} else {
				char w[80] = "-";
				if (ti.status & PSP_THREAD_WAITING) wait_obj(ti.waitType, ti.waitId, w, sizeof w);
				log_printf("  [%s] new thread \"%s\" %s prio %d stack %d B attr %08X; waits: %s\n", tag, ti.name,
				           state_name(ti.status), ti.currentPriority, ti.stackSize, (unsigned)ti.attr, w);
			}
			shown++;
		}
		log_printf("  [%s] threads visible to user mode: %d (%d existed before InitStart, %d new)\n", tag, n,
		           g_nbase_thr, shown);
	}

	n = 0;
	rc = sceKernelGetModuleIdList(ids, MAX_IDS * (int)sizeof(SceUID), &n);
	if (rc < 0) {
		log_printf("  [%s] modules: sceKernelGetModuleIdList rc %08X\n", tag, (unsigned)rc);
		return;
	}
	if (n > MAX_IDS) n = MAX_IDS;
	char line[400];
	int o = snprintf(line, sizeof line, "  [%s] new modules:", tag), shown = 0;
	for (int i = 0; i < n; i++) {
		if (in_list(g_base_mod, g_nbase_mod, ids[i])) continue;
		SceKernelModuleInfo mi;
		memset(&mi, 0, sizeof mi);
		mi.size = sizeof mi;
		rc = sceKernelQueryModuleInfo(ids[i], &mi);
		if (o < (int)sizeof line - 48) {
			if (rc >= 0) o += snprintf(line + o, sizeof line - o, " %.27s@%08X", mi.name, mi.text_addr);
			else o += snprintf(line + o, sizeof line - o, " %08X(rc %08X)", (unsigned)ids[i], (unsigned)rc);
		}
		shown++;
	}
	if (!shown) o += snprintf(line + o, sizeof line - o, " none");
	log_printf("%s (%d listed, %d before InitStart)\n", line, n, g_nbase_mod);
}

/* the largest block partition 5 (the volatile area) would give right now; every block is freed at
 * once and never touched (S1's probe). Only while no dialog is running. */
static uint32_t p5_largest(int *rc_small)
{
	SceUID id = sceKernelAllocPartitionMemory(5, "memmap_p5", PSP_SMEM_Low, 256, NULL);
	*rc_small = id;
	if (id < 0) return 0;
	sceKernelFreePartitionMemory(id);
	uint32_t lo = 256, hi = 16u * MB;
	while (hi - lo > 4096u) {
		uint32_t mid = ((lo + hi) / 2u) & ~4095u;
		if (mid <= lo) mid = lo + 4096u;
		if (mid >= hi) break;
		id = sceKernelAllocPartitionMemory(5, "memmap_p5", PSP_SMEM_Low, mid, NULL);
		if (id >= 0) { sceKernelFreePartitionMemory(id); lo = mid; }
		else hi = mid;
	}
	return lo;
}

/* ================================================================== the variants' setups */
#define MAX_CHUNKS 2048
static void *g_chunk[MAX_CHUNKS];
static int g_nchunk;
static SceUID g_squeeze[32];
static int g_nsqueeze;

static void heap_fill(DvRes *r)
{
	static const uint32_t steps[2] = { 256u * KB, 4u * KB };
	uint32_t total = 0;
	g_nchunk = 0;
	for (int s = 0; s < 2; s++)
		while (g_nchunk < MAX_CHUNKS) {
			void *p = malloc(steps[s]);
			if (!p) break;
			((volatile char *)p)[0] = 1;          /* touched: gcc cannot drop the malloc */
			g_chunk[g_nchunk++] = p;
			total += steps[s];
		}
	snprintf(r->setup, sizeof r->setup, "malloc'ed %u B in %d chunks", (unsigned)total, g_nchunk);
}

static void heap_release(void)
{
	while (g_nchunk > 0) free(g_chunk[--g_nchunk]);
}

static void p2_squeeze(DvRes *r)
{
	const uint32_t keep = 512u * KB;
	g_nsqueeze = 0;
	while (g_nsqueeze < 32) {
		uint32_t m = (uint32_t)sceKernelMaxFreeMemSize();
		if (m <= keep + 4096u) break;
		SceUID id = sceKernelAllocPartitionMemory(2, "memmap_squeeze", PSP_SMEM_Low, m - keep, NULL);
		if (id < 0) break;
		g_squeeze[g_nsqueeze++] = id;
	}
	uint32_t tot, mx;
	dlg_p2(&tot, &mx);
	snprintf(r->setup, sizeof r->setup, "%d p2 blocks held; p2 free %u B, largest %u B", g_nsqueeze, (unsigned)tot,
	         (unsigned)mx);
}

static void p2_release(void)
{
	while (g_nsqueeze > 0) sceKernelFreePartitionMemory(g_squeeze[--g_nsqueeze]);
}

static void vram_area_prepare(int pattern)
{
	if (pattern) {
		void *vc = (void *)(VRAM_CACHED + DV_AREA);
		k_pattern_fill((volatile uint32_t *)vc, DV_AREA_LEN, DV_SEED);
		sceKernelDcacheWritebackInvalidateRange(vc, DV_AREA_LEN);
	} else {
		memset((void *)(VRAM_UNCACHED + DV_AREA), 0, DV_AREA_LEN);
	}
}

/* words of the area that differ from what we left there (zero, or the pattern), and where */
static void vram_area_check(DvRes *r, int pattern)
{
	const volatile uint32_t *p = (const volatile uint32_t *)(VRAM_UNCACHED + DV_AREA);
	r->vram_changed = 0;
	r->vram_first = r->vram_last = 0;
	for (uint32_t i = 0; i < DV_AREA_LEN / 4u; i++) {
		uint32_t want = pattern ? k_pattern_word(i, DV_SEED) : 0u;
		if (p[i] == want) continue;
		if (!r->vram_changed) r->vram_first = DV_AREA + i * 4u;
		r->vram_last = DV_AREA + i * 4u;
		r->vram_changed++;
	}
}

/* ================================================================== GU, the way the pspsdk sample does it */
static void dv_gu_setup(int psm)
{
	sceGuInit();
	sceGuStart(GU_DIRECT, g_dv_list);
	sceGuDrawBuffer(psm, (void *)0, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)DV_FB1, BUF_W);
	sceGuDepthBuffer((void *)DV_ZBUF, BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuDepthRange(0xC350, 0x2710);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_TRUE);              /* no depth writes: VRAM above 0x110000 stays ours to check */
	sceGuFrontFace(GU_CW);
	sceGuShadeModel(GU_SMOOTH);
	sceGuEnable(GU_CULL_FACE);
	sceGuEnable(GU_CLIP_PLANES);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
}

static void dv_gu_frame(uint32_t color)
{
	sceGuStart(GU_DIRECT, g_dv_list);
	sceGuClearColor(color);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
}

static void dv_gu_done(void)
{
	sceGuTerm();
	/* the text screen again: 8888 at VRAM offset 0 */
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_FB_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
	                      PSP_DISPLAY_SETBUF_NEXTFRAME);
}

/* ================================================================== one dialog */
static void step_add(DvRes *r, uint32_t ms, int st)
{
	if (r->nsteps > 0 && r->step[r->nsteps - 1].status == st) return;
	if (r->nsteps < DLG_STEPS) {
		r->step[r->nsteps].ms = ms;
		r->step[r->nsteps].status = st;
		r->nsteps++;
	}
}

/* who holds the volatile block? Our TryLock wins only if nobody does, and gives it back at once */
static void lock_probe(DvRes *r)
{
	void *a = NULL;
	int sz = 0;
	r->lock_rc = sceKernelVolatileMemTryLock(0, &a, &sz);
	if (r->lock_rc == 0) r->unlock_rc = sceKernelVolatileMemUnlock(0);
}

static void dv_dialog(int v, DvRes *r, int language)
{
	memset(&g_prm, 0, sizeof g_prm);
	g_prm.base.size = sizeof g_prm;
	g_prm.base.language = language;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &g_prm.base.buttonSwap);
	/* Sony's recommended priorities (Utility Reference, sceUtilityMsgDialogInitStart): highest user
	 * priority (16) + 1 / +3 / +2 / +0, as the pspsdk sample */
	g_prm.base.graphicsThread = 0x11;
	g_prm.base.accessThread = 0x13;
	g_prm.base.fontThread = 0x12;
	g_prm.base.soundThread = 0x10;
	g_prm.mode = PSP_UTILITY_MSGDIALOG_MODE_TEXT;
	g_prm.options = PSP_UTILITY_MSGDIALOG_OPTION_TEXT;
	snprintf(g_prm.message, sizeof g_prm.message, "MEMMAP b%d dialog test D%d:\n%s.\n\nPress the confirm button (X).",
	         BUILD_NUM, v + 1, dv_info[v].tag);

	r->visible_ms = r->none_ms = -1;
	r->lock_rc = r->unlock_rc = 1;
	dlg_probe_base();
	dlg_p2(&r->p2_total0, &r->p2_max0);
	r->p2_total_min = r->p2_total0;
	r->p2_max_min = r->p2_max0;

	uint32_t t0 = now_us();
	r->init_rc = sceUtilityMsgDialogInitStart(&g_prm);
	if (r->init_rc < 0) {
		log_printf("D%d: sceUtilityMsgDialogInitStart rc %08X - not run%s\n", v + 1, (unsigned)r->init_rc,
		           g_busy ? " (an earlier dialog of this launch never closed)" : "");
		return;
	}
	int seen = 0, shut = 0, abort_tried = 0, early_dump = 0;
	uint32_t abort_ms = 0, last_p2_ms = 0;
	for (;;) {
		uint32_t ms = (now_us() - t0) / 1000u;
		dv_gu_frame(0xFF000000u | (0x302010u + (uint32_t)v * 0x081008u));
		int st = sceUtilityMsgDialogGetStatus();
		step_add(r, ms, st);
		if (st != 0) seen = 1;
		if (st == 2) {
			if (r->visible_ms < 0) r->visible_ms = (int)ms;
			sceUtilityMsgDialogUpdate(1);
		} else if (st == 3 && !shut) {
			sceUtilityMsgDialogShutdownStart();
			r->user_closed = !r->aborted;
			shut = 1;
		} else if (st == 0 && (seen || ms > 1000)) {
			r->none_ms = (int)ms;
			break;
		}
		/* partition 2 every 100 ms: the lowest it went */
		if (ms - last_p2_ms >= 100u) {
			uint32_t tot, mx;
			dlg_p2(&tot, &mx);
			if (tot < r->p2_total_min) r->p2_total_min = tot;
			if (mx < r->p2_max_min) r->p2_max_min = mx;
			last_p2_ms = ms;
		}
#ifdef MEMMAP_SMOKE
		/* the emulator shows the dialog at once, so the stuck-path probes never run there: run them
		 * once while VISIBLE, to prove the calls themselves */
		if (st == 2 && !early_dump) {
			early_dump = 1;
			dlg_dump("smoke: while VISIBLE");
			lock_probe(r);
		}
#endif
		if (st == 1 && !early_dump && ms >= DV_EARLY_DUMP_MS) {
			early_dump = 1;
			log_printf("D%d: still INIT after %u ms:\n", v + 1, (unsigned)ms);
			dlg_dump("3 s");
		}
		if (r->visible_ms < 0 && !abort_tried && ms >= DV_VISIBLE_TIMEOUT_MS) {
			log_printf("D%d: not VISIBLE after %u ms (status %d):\n", v + 1, (unsigned)ms, st);
			dlg_dump("20 s");
			lock_probe(r);
			r->abort_rc = sceUtilityMsgDialogAbort();
			r->aborted = 1;
			abort_tried = 1;
			abort_ms = ms;
		}
		if (r->visible_ms >= 0 && !shut && !abort_tried && ms > (uint32_t)r->visible_ms + DV_CLOSE_TIMEOUT_MS) {
			r->abort_rc = sceUtilityMsgDialogAbort();    /* nobody closed it */
			r->aborted = 1;
			abort_tried = 1;
			abort_ms = ms;
		}
		if (abort_tried && r->visible_ms < 0 && ms > abort_ms + DV_GIVEUP_MS) break;
		if (ms > DV_TOTAL_MS) break;
		sceDisplayWaitVblankStart();
		sceGuSwapBuffers();
	}
	r->button = g_prm.buttonPressed;
	r->stuck = r->none_ms < 0;
}

static void log_result(int v, const DvRes *r)
{
	char tl[DLG_STEPS * 14 + 8];
	int o = 0;
	tl[0] = 0;
	for (int i = 0; i < r->nsteps && o < (int)sizeof tl - 14; i++)
		o += snprintf(tl + o, sizeof tl - o, " %u:%d", (unsigned)r->step[i].ms, r->step[i].status);
	log_printf("D%d result: InitStart rc %08X; timeline ms:status%s\n", v + 1, (unsigned)r->init_rc, tl);
	log_printf("D%d result: VISIBLE at %d ms; NONE at %d ms; %s; Abort rc %08X; button %d; %s\n", v + 1, r->visible_ms,
	           r->none_ms, r->user_closed ? "closed by the owner" : r->aborted ? "aborted by the test" : "not closed",
	           (unsigned)r->abort_rc, r->button,
	           r->stuck ? "STUCK: the utility stays busy until the program exits" : "the utility is free again");
	if (r->lock_rc != 1)
	{
		if (r->lock_rc == 0)
			log_printf("D%d result: volatile TryLock probe rc 0: nobody held the block (given back at once, Unlock rc "
			           "%08X)\n", v + 1, (unsigned)r->unlock_rc);
		else
			log_printf("D%d result: volatile TryLock probe rc %08X %s: someone holds the block (the dialog)\n", v + 1,
			           (unsigned)r->lock_rc, err_name(r->lock_rc));
	}
	log_printf("D%d result: partition 2 free before %u B (largest %u B), lowest during %u B (largest %u B)\n", v + 1,
	           (unsigned)r->p2_total0, (unsigned)r->p2_max0, (unsigned)r->p2_total_min, (unsigned)r->p2_max_min);
	if (r->vram_changed)
		log_printf("D%d result: VRAM 0x%06X..0x%06X: %u words changed during the dialog, first at 0x%06X, last at "
		           "0x%06X (the dialog writes VRAM above the frame buffers)\n", v + 1, (unsigned)DV_AREA,
		           (unsigned)(DV_AREA + DV_AREA_LEN - 1), (unsigned)r->vram_changed, (unsigned)r->vram_first,
		           (unsigned)r->vram_last);
	else
		log_printf("D%d result: VRAM 0x%06X..0x%06X unchanged during the dialog\n", v + 1, (unsigned)DV_AREA,
		           (unsigned)(DV_AREA + DV_AREA_LEN - 1));
}

/* ================================================================== one variant: setup, dialog, teardown */
static void dv_run(int v)
{
	DvRes *r = &g_dv[v];
	int sys_lang = 1;
	memset(r, 0, sizeof *r);
	r->ran = 1;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &sys_lang);
	int lang = v == DV_D5 ? PSP_SYSTEMPARAM_LANGUAGE_ENGLISH : sys_lang;

	vram_area_prepare(v == DV_D4);
	strcpy(r->setup, "-");
	if (v == DV_D3) heap_fill(r);
	if (v == DV_D4) snprintf(r->setup, sizeof r->setup, "pattern over 0x%06X..0x%06X", (unsigned)DV_AREA,
	                         (unsigned)(DV_AREA + DV_AREA_LEN - 1));
	if (v == DV_D5) snprintf(r->setup, sizeof r->setup, "language %d instead of the system's %d", lang, sys_lang);
	if (v == DV_D6) p2_squeeze(r);
	/* while D3 holds the whole heap only integer formats are printed (newlib's %f allocates) */
	log_printf("--- D%d: %s ---\n", v + 1, dv_info[v].what);
	log_printf("D%d setup: %s; frame buffer %s at 0 / 0x%06X stride %d\n", v + 1, r->setup,
	           v == DV_D2 ? "5650" : "8888", (unsigned)DV_FB1, BUF_W);

	dv_gu_setup(v == DV_D2 ? GU_PSM_5650 : GU_PSM_8888);
	dv_dialog(v, r, lang);
	dv_gu_done();
	vram_area_check(r, v == DV_D4);

	if (v == DV_D3) heap_release();
	if (v == DV_D6) p2_release();
	if (r->stuck) g_busy = 1;
	log_result(v, r);
	if (0) {   /* partition 5 probe removed: never allocate in partition 5 from user mode: even an alloc+free there leaves the system dialogs (sceUtility*) stuck in INIT until the program exits (MEMMAP b3 bisection on a PSP-3008) */
		int rc5;
		uint32_t l5 = p5_largest(&rc5);
		log_printf("D%d after: partition 5 largest block %u B (256 B probe rc %08X %s)\n", v + 1, (unsigned)l5,
		           (unsigned)rc5, rc5 < 0 ? err_name(rc5) : "ok");
	}
	log_flush();
}

/* ================================================================== the page */
static void line_at(int y, uint32_t color, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void line_at(int y, uint32_t color, const char *fmt, ...)
{
	char b[80];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	pspDebugScreenSetXY(0, y);
	pspDebugScreenSetTextColor(color);
	pspDebugScreenPrintf("%-67.67s", b);
}

static const char *dv_short(const DvRes *r, char *b, int n)
{
	if (!r->ran) snprintf(b, n, "not run");
	else if (r->init_rc < 0) snprintf(b, n, "InitStart %08X", (unsigned)r->init_rc);
	else if (r->visible_ms >= 0)
		snprintf(b, n, "VISIBLE %d ms, %s", r->visible_ms, r->user_closed ? "closed (X)" : "aborted");
	else if (r->stuck) snprintf(b, n, "STUCK st %d, Abort %08X", r->nsteps ? r->step[r->nsteps - 1].status : -1,
	                            (unsigned)r->abort_rc);
	else snprintf(b, n, "never visible, back to NONE");
	return b;
}

static void dv_page(const char *note)
{
	char b[48];
	uint32_t tot, mx;
	int lang = -1, swap = -1;
	dlg_p2(&tot, &mx);
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &lang);
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
	pspDebugScreenClear();
	line_at(0, C_WHITE, "%s b%d  dialog diagnostics", g_mode_name, BUILD_NUM);
	line_at(1, C_GREY, "CPU %.0f MHz | p2 %s, free %s (largest %s)", g_s1.mhz, ui_size(g_s1.total_mem), ui_size(tot),
	        ui_size(mx));
	line_at(2, C_GREY, "system language %d, button swap %d (0: O confirms, 1: X)", lang, swap);
	line_at(4, C_CYAN, "   variant                            result");
	for (int v = 0; v < DV_COUNT; v++) {
		const DvRes *r = &g_dv[v];
		uint32_t c = !r->ran ? C_GREY : r->visible_ms >= 0 ? C_GREEN : C_RED;
		line_at(5 + v, c, "%c D%d %-31s %s", v == g_sel ? '>' : ' ', v + 1, dv_info[v].tag, dv_short(r, b, sizeof b));
	}
	if (g_busy) {
		line_at(12, C_YELLOW, "A dialog never closed: the utility stays busy until exit.");
		line_at(13, C_YELLOW, "To run the next variants: TRIANGLE (exit), launch again");
		line_at(14, C_YELLOW, "holding SQUARE, select the next one with DOWN, press START.");
	} else {
		line_at(12, C_GREY, "The utility is free.");
	}
	line_at(16, C_WHITE, "START  run from the selected variant to the end");
	line_at(17, C_WHITE, "       (stops at the first dialog that never appears)");
	line_at(18, C_WHITE, "UP/DOWN select   SELECT screenshot   TRIANGLE exit");
	line_at(20, C_CYAN, "When a dialog appears: press X (confirm). It closes and");
	line_at(21, C_CYAN, "the next variant starts by itself. A dialog that does not");
	line_at(22, C_CYAN, "appear is given up after 20 s (then 5 s more).");
	line_at(24, C_GREY, "Every step goes to memmap_log.txt next to the EBOOT.");
	line_at(25, C_GREY, "No memory tests run in this mode; the volatile block is");
	line_at(26, C_GREY, "never taken by this program.");
	line_at(33, C_GREY, "%s", note ? note : "");
}

static void run_from(int from, uint32_t mask)
{
	for (int v = from; v < DV_COUNT; v++) {
		if (!(mask & (1u << v))) continue;
		char note[64];
		snprintf(note, sizeof note, "running D%d: %s ...", v + 1, dv_info[v].tag);
		g_sel = v;
		dv_page(note);
		sceKernelDelayThread(500000);
		dv_run(v);
		dv_page(NULL);
		if (g_dv[v].stuck) {
			log_printf("D%d never went back to NONE: stopping here. Launch again (SQUARE held) and start at D%d.\n",
			           v + 1, v + 2);
			log_flush();
			break;
		}
		if (g_exit) break;
	}
}

/* ================================================================== entry */
void diag_main(uint32_t autorun_mask, const char *mode_name)
{
	SceCtrlData pad;
	char note[64] = "";
	int lang = -1, swap = -1, rc5;
	void *fb = NULL;
	int fbw = 0, fbf = 0;

	g_mode_name = mode_name;
	g_s1.total_mem = (uint32_t)sceKernelTotalMemSize();
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &lang);
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
	sceDisplayGetFrameBuf(&fb, &fbw, &fbf, PSP_DISPLAY_SETBUF_NEXTFRAME);
	uint32_t l5 = 0; rc5 = 0;   /* no partition 5 probe: never allocate in partition 5 from user mode: even an alloc+free there leaves the system dialogs (sceUtility*) stuck in INIT until the program exits (MEMMAP b3 bisection on a PSP-3008) */
	uint32_t tot, mx;
	dlg_p2(&tot, &mx);
	log_printf("--- dialog diagnostics (%s, build %d): only the dialog test, no S1-S5 ---\n", mode_name, BUILD_NUM);
	log_printf("partition 2 size %u B, free %u B (largest %u B); heap: %s\n", (unsigned)g_s1.total_mem, (unsigned)tot,
	           (unsigned)mx, MEMMAP_HEAP_TEXT);
	log_printf("partition 5 (volatile area) largest block %u B (256 B probe rc %08X %s; blocks freed at once, never "
	           "touched)\n", (unsigned)l5, (unsigned)rc5, rc5 < 0 ? err_name(rc5) : "ok");
	log_printf("system language %d, button swap %d; displayed frame buffer %08X stride %d format %d; "
	           "sceGeEdramGetSize %u\n", lang, swap, (unsigned)(uintptr_t)fb, fbw, fbf,
	           (unsigned)sceGeEdramGetSize());
	log_printf("dialog params: pspsdk pspUtilityMsgDialogParams, size %u; priorities graphics 0x11 access 0x13 "
	           "font 0x12 sound 0x10 (Sony's recommendation)\n", (unsigned)sizeof g_prm);
	log_printf("statuses: 0 none, 1 init, 2 visible, 3 quit, 4 finished; ms after InitStart\n");
	log_flush();

	memset(g_dv, 0, sizeof g_dv);
	g_busy = 0;
	g_sel = 0;
	if (autorun_mask) run_from(0, autorun_mask);
#ifdef MEMMAP_SMOKE
	if (!autorun_mask) run_from(0, 0x3Fu);
	dv_page("smoke build: all done");
	ui_screenshot();
	return;
#endif
	dv_page(NULL);
	uint32_t old = 0xFFFFFFFFu;            /* ignore buttons still held from the launch */
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);
		uint32_t pressed = pad.Buttons & ~old;
		old = pad.Buttons;
		if (g_exit || (pressed & PSP_CTRL_TRIANGLE)) break;
		if (pressed & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
			g_sel = (g_sel + (pressed & PSP_CTRL_DOWN ? 1 : DV_COUNT - 1)) % DV_COUNT;
			note[0] = 0;
			dv_page(note);
		}
		if (pressed & PSP_CTRL_START) {
			run_from(g_sel, 0x3Fu);
			old = 0xFFFFFFFFu;                 /* the X that closed the last dialog must not count here */
			note[0] = 0;
			dv_page(note);
		}
		if (pressed & PSP_CTRL_SELECT) {
			dv_page(NULL);
			int n = ui_screenshot();
			if (n >= 0) snprintf(note, sizeof note, "saved shot%03d.bmp", n);
			else snprintf(note, sizeof note, "screenshot FAILED");
			dv_page(note);
		}
		scePowerTick(0);
	}
}
