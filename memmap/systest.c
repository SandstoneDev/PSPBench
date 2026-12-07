/*
 * systest.c - the hardware tests on the results pages (build 2): sleep and system dialogs, run
 * against the pspmem library while it holds the volatile block.
 *
 * Every frame (systest_frame, called by the results loop):
 *   - pspmem_poll(): the library notices a sleep request, gives the block back, takes it back
 *     after the resume;
 *   - the library's trace (power callbacks, request changes, release / TryLock rc) goes into the
 *     RAM log with its time; the log goes to the card only when no sleep request is pending
 *     (a card write must not race the suspend) and at most once a second;
 *   - after a resume: the patterns written before the sleep are checked: scratchpad and VRAM at
 *     once, the volatile block when the library holds it again. Then they are written again.
 *
 * The sleep test (page 8): slide POWER up briefly (under 2 s, else it is standby = power off), wait
 * about 5 s, slide POWER up again to wake the PSP. SQUARE gives the block back by hand (and takes it
 * back): a control run, to see whether sleep works when nobody holds the block.
 *
 * The dialog test (TRIANGLE): a sceUtility message dialog, run the way the pspsdk sample does it:
 * every frame a GU frame (start, clear, finish, sync), GetStatus, Update while VISIBLE,
 * ShutdownStart on QUIT, vblank, swap; until NONE again. Twice:
 *   (a) pspmem_dialog_begin() first (the block is given back), then InitStart: it should show;
 *   (b) InitStart while the library holds the block; after 3 s without VISIBLE the block is given
 *       back (pspmem_dialog_begin) and the test watches whether the dialog then shows.
 * The owner closes each dialog with the confirm button. Timeouts: 10 s to become visible (after
 * the block was given back), 30 s for the owner to close it (then Abort), 60 s in all.
 * Statuses: 0 none, 1 init, 2 visible, 3 quit, 4 finished.
 *
 * Build 3 adds dlgdiag.c's probes to the dialog test (read-only, logged): the system language and
 * button swap; partition 2 free before and the lowest during the dialog; a dump of the threads and
 * modules the dialog added (with what each thread waits on) after 3 s still in INIT and again
 * before the Abort of a dialog that never became visible; and whether the sleep test's VRAM
 * pattern (0x110000, 256 KB, above the frame buffers) changed while the dialog ran.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <psputility.h>
#include <psppower.h>
#include <psprtc.h>
#include <psputils.h>
#include <stdio.h>
#include <string.h>
#include "memmap.h"
#include "lib/pspmem.h"

/* in libpsppower but not in psppower.h (uOFW src/kd/power/exports.exp: scePower, user) */
int scePowerIsRequest(void);
int scePowerGetPowerSwMode(void);
int scePowerGetResumeCount(void);

#define CB_SLEEP_SIGNS 0xB0090000u   /* POWER_SWITCH | SUSPEND/STANDBY_REQUESTED | SUSPENDING | STANDBY */

#ifdef MEMMAP_SMOKE
#define DLG_CLOSE_TIMEOUT_MS 1500    /* nobody presses the button in the emulator */
#else
#define DLG_CLOSE_TIMEOUT_MS 30000
#endif
#define DLG_VISIBLE_TIMEOUT_MS 10000
#define DLG_TOTAL_TIMEOUT_MS   60000
#define DLG_HELD_WAIT_MS       3000

DlgRun g_dlg[2];
SleepRes g_sleep;

static int g_cycle_open;             /* a sleep request was seen and its relock is not logged yet */
static uint64_t g_rtc_prev;
static uint32_t g_sys_prev, g_last_flush_us;
static int g_need_vol_check;
static int g_quiet_frames;           /* frames without a pending request while a cycle is open */
static uint32_t g_ev_kept;           /* events from polls inside the dialog loops, for systest_frame */

/* pspmem_poll() for the loops outside systest_frame: keep the events for it */
static void poll_keep(void) { g_ev_kept |= pspmem_poll(); }

const char *why_name(int why)
{
	switch (why) {
	case PSPMEM_WHY_POLL: return "poll: sleep request";
	case PSPMEM_WHY_CALLBACK: return "power callback";
	case PSPMEM_WHY_DIALOG: return "dialog";
	case PSPMEM_WHY_APP: return "program";
	case PSPMEM_WHY_SHUTDOWN: return "shutdown";
	default: return "-";
	}
}

static const char *cb_bits(uint32_t f)
{
	static char b[96];
	b[0] = 0;
	if (f & 0x80000000u) strcat(b, " POWER_SWITCH");
	if (f & 0x40000000u) strcat(b, " HOLD_SWITCH");
	if (f & 0x20000000u) strcat(b, " SUSPEND_REQ");
	if (f & 0x10000000u) strcat(b, " STANDBY_REQ");
	if (f & PSP_POWER_CB_STANDBY) strcat(b, " STANDBY");
	if (f & PSP_POWER_CB_RESUME_COMPLETE) strcat(b, " RESUME_COMPLETE");
	if (f & PSP_POWER_CB_RESUMING) strcat(b, " RESUMING");
	if (f & PSP_POWER_CB_SUSPENDING) strcat(b, " SUSPENDING");
	if (f & PSP_POWER_CB_AC_POWER) strcat(b, " AC");
	if (f & PSP_POWER_CB_BATTERY_LOW) strcat(b, " BATT_LOW");
	return b;
}

static uint32_t ms_of(uint32_t us) { return us / 1000u; }

/* ------------------------------------------------------------------ patterns */
/* all through the uncached views: no D-cache line can hide a lost word */
static void fill(void *p, uint32_t bytes, uint32_t seed)
{
	if (p) k_pattern_fill((volatile uint32_t *)UNCACHED(p), bytes, seed);
}

static uint32_t check(void *p, uint32_t bytes, uint32_t seed)
{
	return p ? k_pattern_check((const volatile uint32_t *)UNCACHED(p), bytes, seed) : 0;
}

static void arm_vol(void)
{
	if (g_sleep.vol && pspmem_volatile_enter() == 0) {
		fill(g_sleep.vol, g_sleep.vol_size, g_sleep.seed ^ 0x0000F00Du);
		pspmem_volatile_leave();
	}
}

static void arm(void)
{
	g_sleep.seed = 0x51EE9000u + (uint32_t)g_sleep.arms * 0x101u;
	fill(g_sleep.scr, g_sleep.scr_size, g_sleep.seed ^ 0x5C000000u);
	fill(g_sleep.vram, g_sleep.vram_size, g_sleep.seed ^ 0x0E000000u);
	arm_vol();
	g_sleep.armed = 1;
	g_sleep.arms++;
}

static const char *kept(uint32_t bad) { return bad ? "LOST / changed" : "kept"; }

/* ------------------------------------------------------------------ start */
void systest_init(void)
{
	memset(&g_sleep, 0, sizeof g_sleep);
	memset(g_dlg, 0, sizeof g_dlg);
	g_sleep.req_ms = g_sleep.release_ms = g_sleep.suspending_ms = g_sleep.resume_ms = g_sleep.relock_ms = -1;
	g_sleep.vol_size = 1u * MB;
	g_sleep.scr_size = SCRATCH_SIZE;
	g_sleep.vram_size = 256u * KB;
	g_sleep.vol = pspmem_alloc(PSPMEM_VOLATILE, g_sleep.vol_size, 64);
	g_sleep.scr = pspmem_alloc(PSPMEM_SCRATCH, g_sleep.scr_size, 64);
	g_sleep.vram = pspmem_alloc(PSPMEM_VRAM, g_sleep.vram_size, 64);
	g_sleep.swmode = scePowerGetPowerSwMode();
	g_sleep.resume_count0 = g_sleep.resume_count = scePowerGetResumeCount();
	arm();
	sceRtcGetCurrentTick(&g_rtc_prev);
	g_sys_prev = now_us();
	g_last_flush_us = g_sys_prev;
	log_printf("--- hardware tests on the results pages (build %d) ---\n", BUILD_NUM);
	/* a value with the top bit set is an error code (PPSSPP does not implement IsRequest / GetPowerSwMode / GetResumeCount) */
	log_printf("power: scePowerIsRequest 0x%X, scePowerIsSuspendRequired 0x%X (low battery), scePowerGetPowerSwMode 0x%X, "
	           "scePowerGetResumeCount 0x%X; library volatile %s, generation %u\n", (unsigned)scePowerIsRequest(),
	           (unsigned)scePowerIsSuspendRequired(), (unsigned)g_sleep.swmode, (unsigned)g_sleep.resume_count0,
	           pspmem_volatile_held() ? "held" : "NOT held", (unsigned)pspmem_volatile_generation());
	log_printf("sleep test blocks: volatile %08X (%u B), scratchpad %08X (%u B), VRAM %08X (%u B); patterns written "
	           "(uncached views)\n", (unsigned)(uintptr_t)g_sleep.vol, (unsigned)g_sleep.vol_size,
	           (unsigned)(uintptr_t)g_sleep.scr, (unsigned)g_sleep.scr_size, (unsigned)(uintptr_t)g_sleep.vram,
	           (unsigned)g_sleep.vram_size);
	log_printf("time stamps below: t = system timer in ms (sceKernelGetSystemTimeLow / 1000)\n");
	log_flush();
}

/* ------------------------------------------------------------------ the trace -> log, the sleep record */
static void open_cycle(uint32_t t_ms, uint32_t bits)
{
	if (g_cycle_open) return;
	g_cycle_open = 1;
	g_sleep.req_ms = (int32_t)t_ms;
	g_sleep.req_bits = bits;
	g_sleep.release_ms = g_sleep.suspending_ms = g_sleep.resume_ms = g_sleep.relock_ms = -1;
	g_sleep.release_rc = g_sleep.relock_rc = 0;
	g_sleep.release_why = 0;
	g_sleep.gap_rtc_ms = g_sleep.gap_sys_ms = 0;
	log_printf("t %u ms  SLEEP SIGN seen (bits %u: 1 IsRequest, 2 IsSuspendRequired, 4 POWER switch held)\n",
	           (unsigned)t_ms, (unsigned)bits);
}

static void close_cycle(void)
{
	g_sleep.resume_count = scePowerGetResumeCount();
	log_printf("sleep summary: sign t %d, block given back t %d (rc 0x%08X, %s), SUSPENDING t %d, RESUME_COMPLETE t %d, "
	           "TryLock t %d (rc 0x%08X); longest frame gap: RTC %u ms, system timer %u ms; resume count %d -> %d%s\n",
	           (int)g_sleep.req_ms, (int)g_sleep.release_ms, (unsigned)g_sleep.release_rc, why_name(g_sleep.release_why),
	           (int)g_sleep.suspending_ms, (int)g_sleep.resume_ms, (int)g_sleep.relock_ms, (unsigned)g_sleep.relock_rc,
	           (unsigned)g_sleep.gap_rtc_ms, (unsigned)g_sleep.gap_sys_ms, g_sleep.resume_count0, g_sleep.resume_count,
	           g_sleep.resume_ms < 0 ? "  (NO resume: the PSP did not sleep; the request ended or was cancelled)" : "");
	g_cycle_open = 0;
	g_quiet_frames = 0;
}

static void drain_trace(void)
{
	pspmem_trace tr[16];
	int n;
	while ((n = pspmem_trace_read(tr, 16)) > 0) {
		for (int i = 0; i < n; i++) {
			uint32_t t = ms_of(tr[i].t_us);
			switch (tr[i].what) {
			case PSPMEM_TR_CALLBACK: {
				uint32_t f = (uint32_t)tr[i].value;
				log_printf("t %u ms  power callback %08X%s\n", (unsigned)t, (unsigned)f, cb_bits(f));
				if (f & CB_SLEEP_SIGNS) open_cycle(t, (f & PSP_POWER_CB_POWER_SWITCH) ? 4u : 0u);
				if ((f & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) && g_sleep.suspending_ms < 0)
					g_sleep.suspending_ms = (int32_t)t;
				if (f & PSP_POWER_CB_RESUME_COMPLETE) g_sleep.resume_ms = (int32_t)t;
				break;
			}
			case PSPMEM_TR_REQUEST:
				log_printf("t %u ms  request bits now %d (IsRequest %d, IsSuspendRequired %d)\n", (unsigned)t,
				           (int)tr[i].value, (int)(tr[i].value & 1), (int)((tr[i].value >> 1) & 1));
				if (tr[i].value) open_cycle(t, (uint32_t)tr[i].value);
				break;
			case PSPMEM_TR_RELEASE:
				log_printf("t %u ms  volatile block given back (%s): Unlock rc 0x%08X\n", (unsigned)t,
				           why_name(tr[i].reason), (unsigned)tr[i].value);
				if ((tr[i].reason == PSPMEM_WHY_POLL || tr[i].reason == PSPMEM_WHY_CALLBACK) && g_sleep.release_ms < 0) {
					g_sleep.release_ms = (int32_t)t;
					g_sleep.release_rc = tr[i].value;
					g_sleep.release_why = tr[i].reason;
				}
				break;
			case PSPMEM_TR_RELOCK:
				log_printf("t %u ms  volatile TryLock rc 0x%08X %s (block was given back for: %s)\n", (unsigned)t,
				           (unsigned)tr[i].value, err_name(tr[i].value), why_name(tr[i].reason));
				if (g_cycle_open && (tr[i].reason == PSPMEM_WHY_POLL || tr[i].reason == PSPMEM_WHY_CALLBACK)) {
					g_sleep.relock_ms = (int32_t)t;
					g_sleep.relock_rc = tr[i].value;
					if (tr[i].value == 0) close_cycle();
				}
				break;
			case PSPMEM_TR_DIALOG_BEGIN:
				log_printf("t %u ms  pspmem_dialog_begin (depth %d)\n", (unsigned)t, (int)tr[i].value);
				break;
			case PSPMEM_TR_DIALOG_END:
				log_printf("t %u ms  pspmem_dialog_end (depth %d)\n", (unsigned)t, (int)tr[i].value);
				break;
			default:
				break;
			}
		}
	}
}

/* after a resume: what did the sleep keep? */
static void check_after_resume(void)
{
	g_sleep.sleeps++;
	g_sleep.scr_bad = check(g_sleep.scr, g_sleep.scr_size, g_sleep.seed ^ 0x5C000000u);
	g_sleep.vram_bad = check(g_sleep.vram, g_sleep.vram_size, g_sleep.seed ^ 0x0E000000u);
	g_sleep.checked = 1;
	g_sleep.vol_checked = 0;
	g_need_vol_check = 1;
	log_printf("sleep #%d after the resume: scratchpad %u B: %u bad words (%s); VRAM %u B at %08X: %u bad words (%s)\n",
	           g_sleep.sleeps, (unsigned)g_sleep.scr_size, (unsigned)g_sleep.scr_bad,
	           g_sleep.scr ? kept(g_sleep.scr_bad) : "not tested", (unsigned)g_sleep.vram_size,
	           (unsigned)(uintptr_t)g_sleep.vram, (unsigned)g_sleep.vram_bad, kept(g_sleep.vram_bad));
	/* fresh patterns for the next sleep (the volatile one when the block is back) */
	g_sleep.seed += 0x11u;
	fill(g_sleep.scr, g_sleep.scr_size, g_sleep.seed ^ 0x5C000000u);
	fill(g_sleep.vram, g_sleep.vram_size, g_sleep.seed ^ 0x0E000000u);
}

static void check_volatile_after_resume(void)
{
	if (!g_sleep.vol || pspmem_volatile_enter() != 0) return;
	/* the pattern of the PREVIOUS seed (written before the sleep) */
	g_sleep.vol_bad = check(g_sleep.vol, g_sleep.vol_size, (g_sleep.seed - 0x11u) ^ 0x0000F00Du);
	fill(g_sleep.vol, g_sleep.vol_size, g_sleep.seed ^ 0x0000F00Du);
	pspmem_volatile_leave();
	g_sleep.vol_checked = 1;
	g_need_vol_check = 0;
	log_printf("sleep #%d volatile after the relock: %u B at %08X: %u of %u words differ (%s; the kernel saves the "
	           "GE eDRAM there)\n", g_sleep.sleeps, (unsigned)g_sleep.vol_size, (unsigned)(uintptr_t)g_sleep.vol,
	           (unsigned)g_sleep.vol_bad, (unsigned)(g_sleep.vol_size / 4u), kept(g_sleep.vol_bad));
}

uint32_t systest_frame(void)
{
	uint32_t ev = pspmem_poll() | g_ev_kept;
	g_ev_kept = 0;
	uint64_t rtc;
	sceRtcGetCurrentTick(&rtc);
	uint32_t sys = now_us();
	if (g_cycle_open) {             /* the longest frame gap while a sleep is under way = the sleep */
		uint32_t gr = (uint32_t)((rtc - g_rtc_prev) / 1000u), gs = (sys - g_sys_prev) / 1000u;
		if (gr > g_sleep.gap_rtc_ms) { g_sleep.gap_rtc_ms = gr; g_sleep.gap_sys_ms = gs; }
	}
	g_rtc_prev = rtc;
	g_sys_prev = sys;

	drain_trace();
	if (ev & PSPMEM_EV_RESUMED) check_after_resume();
	if (ev & PSPMEM_EV_REGAINED) {
		if (g_need_vol_check) check_volatile_after_resume();
		else arm_vol();                                  /* regained after a dialog or a cancelled request */
	}
	/* a cycle normally ends with the TryLock after the resume; if the block was not ours (SQUARE) or
	 * the TryLock keeps failing, end the record 2 s (of running frames) after the request is gone */
	if (g_cycle_open) {
		g_quiet_frames = (ev & PSPMEM_EV_SUSPEND_REQ) ? 0 : g_quiet_frames + 1;
		if (g_quiet_frames > 120) close_cycle();
	}

	/* to the card: never while a sleep request is pending (nor in the first half second after one),
	 * at most once a second */
	if (!(ev & PSPMEM_EV_SUSPEND_REQ) && (!g_cycle_open || g_quiet_frames > 30) && sys - g_last_flush_us >= 1000000u) {
		log_flush();
		g_last_flush_us = sys;
	}
	return ev;
}

void systest_toggle_hold(void)
{
	if (!g_sleep.control_released) {
		int rc = pspmem_volatile_release();
		g_sleep.control_released = 1;
		log_printf("t %u ms  SQUARE: control run: block given back by hand (rc 0x%08X); sleep now has no volatile lock\n",
		           (unsigned)ms_of(now_us()), (unsigned)rc);
	} else {
		int rc = pspmem_volatile_reacquire();
		g_sleep.control_released = 0;
		log_printf("t %u ms  SQUARE: block taken back (TryLock rc 0x%08X %s)\n", (unsigned)ms_of(now_us()), (unsigned)rc,
		           err_name(rc));
		/* the next pspmem_poll() reports REGAINED: systest_frame checks or refills the block then */
	}
	drain_trace();
	log_flush();
}

/* ------------------------------------------------------------------ the dialog test */
static unsigned int __attribute__((aligned(16))) g_list[4096];
static void *g_depth;          /* the dialog test's depth buffer, from the library's VRAM arena */

static void gu_setup(void)
{
	/* depth buffer: 480x272 16-bit at stride 512 from the VRAM arena; fall back to the S4 area */
	g_depth = pspmem_alloc(PSPMEM_VRAM, BUF_W * SCR_H * 2u, 0x2000);
	uint32_t zofs = g_depth ? (uint32_t)(uintptr_t)g_depth - VRAM_CACHED : VTEST_OFS;
	sceGuInit();
	sceGuStart(GU_DIRECT, g_list);
	sceGuDrawBuffer(GU_PSM_8888, (void *)TEXT_FB_OFS, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)DLG_FB1_OFS, BUF_W);
	sceGuDepthBuffer((void *)zofs, BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuDepthRange(0xC350, 0x2710);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDepthFunc(GU_GEQUAL);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuFrontFace(GU_CW);
	sceGuShadeModel(GU_SMOOTH);
	sceGuEnable(GU_CULL_FACE);
	sceGuEnable(GU_CLIP_PLANES);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
}

static void gu_done(void)
{
	sceGuTerm();
	pspmem_free(g_depth);
	g_depth = NULL;
	/* the text screen again: 8888 at VRAM offset 0 */
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_FB_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
	                      PSP_DISPLAY_SETBUF_NEXTFRAME);
}

/* one frame of the GU loop the dialog draws into */
static void gu_frame(uint32_t color)
{
	sceGuStart(GU_DIRECT, g_list);
	sceGuClearColor(color);
	sceGuClearDepth(0);
	sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
}

static void step(DlgRun *r, uint32_t ms, int st)
{
	if (r->nsteps > 0 && r->step[r->nsteps - 1].status == st) return;
	if (r->nsteps < DLG_STEPS) {
		r->step[r->nsteps].ms = ms;
		r->step[r->nsteps].status = st;
		r->nsteps++;
	}
}

static void run_dialog(DlgRun *r, char mode)
{
	static pspUtilityMsgDialogParams prm;
	memset(r, 0, sizeof *r);
	r->ran = 1;
	r->mode = mode;
	r->begin_ms = r->visible_ms = r->none_ms = r->relock_ms = -1;

	memset(&prm, 0, sizeof prm);
	prm.base.size = sizeof prm;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &prm.base.language);
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, &prm.base.buttonSwap);   /* which button confirms */
	prm.base.graphicsThread = 0x11;
	prm.base.accessThread = 0x13;
	prm.base.fontThread = 0x12;
	prm.base.soundThread = 0x10;
	prm.mode = PSP_UTILITY_MSGDIALOG_MODE_TEXT;
	prm.options = PSP_UTILITY_MSGDIALOG_OPTION_TEXT;
	if (mode == 'a')
		snprintf(prm.message, sizeof prm.message, "MEMMAP dialog test (a): the program gave the volatile memory back "
		         "before opening this dialog. Close it with the confirm button.");
	else
		snprintf(prm.message, sizeof prm.message, "MEMMAP dialog test (b): this dialog was opened while the program "
		         "held the volatile memory; it was given back after 3 s. Close it with the confirm button.");

	int swap = -1;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
	uint32_t p2_tot0, p2_max0, p2_tot_min, p2_max_min, vram_bad0;
	dlg_p2(&p2_tot0, &p2_max0);
	p2_tot_min = p2_tot0;
	p2_max_min = p2_max0;
	vram_bad0 = check(g_sleep.vram, g_sleep.vram_size, g_sleep.seed ^ 0x0E000000u);
	dlg_probe_base();
	log_printf("dialog (%c) params: language %d, button swap %d, size %u; partition 2 free %u B (largest %u B)\n", mode,
	           prm.base.language, swap, (unsigned)sizeof prm, (unsigned)p2_tot0, (unsigned)p2_max0);

	if (mode == 'a') r->begin_rc = pspmem_dialog_begin();    /* the rule: give the block back BEFORE InitStart */
	r->held_at_init = pspmem_volatile_held();
	log_printf("--- dialog test (%c): %s; volatile %s at InitStart ---\n", mode,
	           mode == 'a' ? "pspmem_dialog_begin before InitStart" : "block held, given back after 3 s if not visible",
	           r->held_at_init ? "HELD" : "not held");

	uint32_t t0 = now_us();
	r->init_rc = sceUtilityMsgDialogInitStart(&prm);
	if (r->init_rc < 0) {
		log_printf("dialog (%c): sceUtilityMsgDialogInitStart rc 0x%08X - not run\n", mode, (unsigned)r->init_rc);
		if (mode == 'a') r->end_rc = pspmem_dialog_end();
		return;
	}
	int seen_active = 0, shut = 0, abort_tried = 0, early_dump = 0;
	uint32_t last_p2_ms = 0;
	for (;;) {
		uint32_t ms = (now_us() - t0) / 1000u;
		gu_frame(mode == 'a' ? 0xFF402010u : 0xFF104020u);
		int st = sceUtilityMsgDialogGetStatus();
		step(r, ms, st);
		if (st != 0) seen_active = 1;
		if (st == 2) {
			if (r->visible_ms < 0) r->visible_ms = (int)ms;
			sceUtilityMsgDialogUpdate(1);            /* pspsdk declares Update and ShutdownStart void */
		} else if (st == 3 && !shut) {
			sceUtilityMsgDialogShutdownStart();
			r->user_closed = !r->aborted;
			shut = 1;
		} else if (st == 0 && (seen_active || ms > 1000)) {
			r->none_ms = (int)ms;
			break;
		}
		/* build 3: partition 2 every 100 ms, and one dump if INIT lasts 3 s (PPSSPP needs 0.3 s) */
		if (ms - last_p2_ms >= 100u) {
			uint32_t tot, mx;
			dlg_p2(&tot, &mx);
			if (tot < p2_tot_min) p2_tot_min = tot;
			if (mx < p2_max_min) p2_max_min = mx;
			last_p2_ms = ms;
		}
		if (st == 1 && !early_dump && ms >= 3000u) {
			early_dump = 1;
			log_printf("dialog (%c) still INIT after %u ms:\n", mode, (unsigned)ms);
			dlg_dump("3 s");
		}
		/* (b): still not visible after 3 s with the block held: give it back */
		if (mode == 'b' && r->begin_ms < 0 && r->visible_ms < 0 && ms >= DLG_HELD_WAIT_MS) {
			r->begin_rc = pspmem_dialog_begin();
			r->begin_ms = (int)ms;
		}
		/* timeouts */
		uint32_t vis_from = r->begin_ms >= 0 ? (uint32_t)r->begin_ms : 0u;
		if (r->visible_ms < 0 && !abort_tried && ms > vis_from + DLG_VISIBLE_TIMEOUT_MS &&
		    (mode == 'a' || r->begin_ms >= 0)) {
			log_printf("dialog (%c) not VISIBLE after %u ms (status %d):\n", mode, (unsigned)ms, st);
			dlg_dump("before Abort");
			r->abort_rc = sceUtilityMsgDialogAbort();     /* stuck before VISIBLE: try once */
			r->aborted = 1;
			abort_tried = 1;
		}
		if (r->visible_ms >= 0 && !shut && !abort_tried && ms > (uint32_t)r->visible_ms + DLG_CLOSE_TIMEOUT_MS) {
			r->abort_rc = sceUtilityMsgDialogAbort();     /* nobody closed it */
			r->aborted = 1;
			abort_tried = 1;
		}
		if (ms > DLG_TOTAL_TIMEOUT_MS) break;
		poll_keep();
		sceDisplayWaitVblankStart();
		sceGuSwapBuffers();
	}
	r->button = prm.buttonPressed;
	if (r->begin_ms >= 0 || mode == 'a') {
		/* after NONE (or the give-up): take the block back; poll retries while the dialog still has it */
		r->end_rc = pspmem_dialog_end();
		uint32_t t1 = now_us();
		for (int i = 0; i < 180 && !pspmem_volatile_held(); i++) {   /* 3 s */
			poll_keep();
			sceDisplayWaitVblankStart();
		}
		if (pspmem_volatile_held()) r->relock_ms = (int)((now_us() - t1) / 1000u);
	} else {
		r->relock_ms = pspmem_volatile_held() ? 0 : -1;          /* never given back */
	}

	/* the log: the library's trace so far, the timeline, then the result */
	drain_trace();
	char tl[DLG_STEPS * 14 + 8];
	int o = 0;
	tl[0] = 0;
	for (int i = 0; i < r->nsteps && o < (int)sizeof tl - 14; i++)
		o += snprintf(tl + o, sizeof tl - o, " %u:%d", (unsigned)r->step[i].ms, r->step[i].status);
	log_printf("dialog (%c) InitStart rc 0x%08X; timeline ms:status%s\n", mode, (unsigned)r->init_rc, tl);
	log_printf("dialog (%c) block given back %s (pspmem_dialog_begin rc 0x%08X); VISIBLE at %d ms; NONE at %d ms; "
	           "%s; Abort rc 0x%08X; button %d\n", mode,
	           mode == 'a' ? "before InitStart" : r->begin_ms >= 0 ? "at the 3 s mark" : "never (it showed while held)",
	           (unsigned)r->begin_rc, r->visible_ms, r->none_ms,
	           r->user_closed ? "closed by the owner" : r->aborted ? "aborted by the test" : "not closed",
	           (unsigned)r->abort_rc, r->button);
	uint32_t vram_bad1 = check(g_sleep.vram, g_sleep.vram_size, g_sleep.seed ^ 0x0E000000u);
	log_printf("dialog (%c) partition 2 free before %u B (largest %u B), lowest during %u B (largest %u B); sleep test's "
	           "VRAM pattern at %08X (%u B): %u bad words before, %u after\n", mode, (unsigned)p2_tot0,
	           (unsigned)p2_max0, (unsigned)p2_tot_min, (unsigned)p2_max_min, (unsigned)(uintptr_t)g_sleep.vram,
	           (unsigned)g_sleep.vram_size, (unsigned)vram_bad0, (unsigned)vram_bad1);
	log_printf("dialog (%c) after it: pspmem_dialog_end TryLock rc 0x%08X %s; library holds the block again after "
	           "%d ms (-1 = not within 3 s); generation %u\n", mode, (unsigned)r->end_rc, err_name(r->end_rc),
	           r->relock_ms, (unsigned)pspmem_volatile_generation());
}

void systest_dialogs(void)
{
	if (g_sleep.control_released) systest_toggle_hold();     /* the dialog test wants the library holding it */
	drain_trace();
	log_flush();
	gu_setup();
	run_dialog(&g_dlg[0], 'a');
	drain_trace();
	log_flush();
	if (g_dlg[0].init_rc >= 0 && g_dlg[0].none_ms < 0) {
		log_printf("dialog (b) skipped: dialog (a) never went back to NONE\n");
	} else {
		/* (b) needs the block held at InitStart: wait up to 2 s for the library to have it */
		for (int i = 0; i < 120 && !pspmem_volatile_held(); i++) {
			poll_keep();
			sceDisplayWaitVblankStart();
		}
		run_dialog(&g_dlg[1], 'b');
	}
	gu_done();
	drain_trace();
	log_flush();             /* the REGAINED of pspmem_dialog_end reaches systest_frame, which refills the block */
}

/* ------------------------------------------------------------------ smoke build */
void systest_smoke(void)
{
	/* no sleep in an emulator: check the patterns without one (all must read back), then the dialogs */
	for (int i = 0; i < 10; i++) {
		systest_frame();
		sceDisplayWaitVblankStart();
	}
	uint32_t s = check(g_sleep.scr, g_sleep.scr_size, g_sleep.seed ^ 0x5C000000u);
	uint32_t v = check(g_sleep.vram, g_sleep.vram_size, g_sleep.seed ^ 0x0E000000u);
	uint32_t w = 0;
	if (g_sleep.vol && pspmem_volatile_enter() == 0) {
		w = check(g_sleep.vol, g_sleep.vol_size, g_sleep.seed ^ 0x0000F00Du);
		pspmem_volatile_leave();
	}
	log_printf("smoke: patterns without a sleep: scratchpad %u, VRAM %u, volatile %u bad words (all must be 0)\n",
	           (unsigned)s, (unsigned)v, (unsigned)w);
	systest_toggle_hold();
	for (int i = 0; i < 30; i++) { systest_frame(); sceDisplayWaitVblankStart(); }
	systest_toggle_hold();
	systest_dialogs();
	for (int i = 0; i < 30; i++) { systest_frame(); sceDisplayWaitVblankStart(); }
	log_flush();
}
