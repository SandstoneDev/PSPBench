/*
 * MEMMAP: shared declarations.
 *
 * MEMMAP answers one question: how much memory can a PSP homebrew (or a port) really use, beyond
 * the usual newlib heap, and how fast is each kind? Builds 1 and 2 are USER MODE ONLY: no kernel PRX, no
 * kubridge, no hardware register writes. Every call is a user-mode API (SysMemUserForUser,
 * sceSuspendForUser, sceGe_user, sceDmac, psppower, pspdisplay, pspctrl, pspiofilemgr, sceUtility,
 * sceRtc), plus plain
 * loads and stores to memory that user mode may touch.
 *
 * Sections (each one ends with ONE write of the RAM log to the card):
 *   S1  model, clock, partition map: every partition ID 1..12 probed with
 *       sceKernelAllocPartitionMemory (binary search for the largest block), the newlib heap
 *   S2  volatile memory: sceKernelVolatileMemTryLock / Lock, pattern test, speed against the heap,
 *       the power callback that gives it back before a suspend
 *   S3  scratchpad 0x00010000: is it reachable from user mode, pattern test, speed
 *       (last of the raw tests: a fault there leaves S1, S2 and S4 on the card)
 *   S4  VRAM: sceGeEdramGetSize / GetAddr, CPU and DMA speed, what a frame-buffer setup leaves
 *   S5  the library (lib/pspmem.c): allocate from every kind, verify patterns, free
 * Then the results pages; the library keeps the volatile memory locked there and pspmem_poll()
 * runs every frame, so the owner can test sleep, HOME and system dialogs with it (systest.c).
 *
 * Build 2 (after the PSP-3008 run of build 1, where sleep was blocked while the block was held and
 * a dialog opened over the held block never left INIT): pspmem_poll() / pspmem_dialog_begin/end in
 * the library, a sleep test that traces every step and checks what survives a sleep (scratchpad,
 * VRAM, volatile), a proper dialog test (GU frames + Update every frame, (a) block given back first,
 * (b) block held, given back after 3 s), and the measured clock in large type on the summary page.
 * S1-S5 and their log lines are unchanged, so the logs of builds 1 and 2 compare line by line.
 *
 * Build 3 (after build 2's PSP-3008 runs: sleep works, but the message dialog never leaves INIT on
 * hardware, with ARK's extra memory on and off, while PPSSPP shows it after 0.3 s): a dialog
 * diagnostics mode (dlgdiag.c), chosen by SQUARE held at launch: no S1-S5, the dialog alone in
 * variants D1-D6, with the system's threads, modules and partition 2 logged while it is stuck.
 * A second EBOOT, MEMMAPD (make DIAG_EBOOT=1: an 8 MB heap, so partition 2 keeps most of its
 * memory), runs D1 and D2 by itself. The normal run is build 2's, with the same probes added to
 * its dialog test.
 *
 * Files:
 *   main.c      boot, the exit + power callback thread, run order
 *   clock.c     the real CPU clock by a timed dependent addu chain (as GEBENCH / POWERBENCH)
 *   kernels.c   the timed inner loops: read, write, pointer chase, and the measurement helpers
 *   partmap.c   S1
 *   volmem.c    S2
 *   scratch.c   S3
 *   vram.c      S4
 *   libtest.c   S5
 *   systest.c   the hardware tests on the results pages: sleep (POWER switch) and system dialogs
 *   dlgdiag.c   build 3: the dialog diagnostics mode (SQUARE at launch; the whole MEMMAPD EBOOT)
 *   log.c       the RAM log, written to the card once per section
 *   ui.c        the run screen, the results pages and screenshots
 *   stubs.S     the import of sceKernelTotalMemSize (SysMemUserForUser, missing from pspsdk)
 *   lib/        pspmem: the small public library that hands this memory out
 *
 * Only numbers from a real PSP count. PPSSPP is a boot / no-crash smoke test: its memory map,
 * timings, volatile lock and scratchpad are the emulator's, not the console's.
 */
#ifndef MEMMAP_H
#define MEMMAP_H

#include <stdint.h>

#define BUILD_NUM 4                    /* XMB title and every log block; bump it when the source changes */
#define LOG_FILE  "memmap_log.txt"     /* next to the EBOOT; every run appends */

#define KB 1024u
#define MB (1024u * 1024u)

/* ------------------------------------------------------------------ memory map */
#define UNCACHED_BIT   0x40000000u
#define UNCACHED(p)    ((void *)((uintptr_t)(p) | UNCACHED_BIT))
#define CACHED(p)      ((void *)((uintptr_t)(p) & ~UNCACHED_BIT))
#define SCRATCH_ADDR   0x00010000u     /* SC scratchpad, 16 KB (uOFW include/common/memory.h) */
#define SCRATCH_SIZE   (16u * KB)
#define VRAM_CACHED    0x04000000u
#define VRAM_UNCACHED  0x44000000u

/* Our use of the 2 MB of VRAM (offsets from the VRAM base). */
#define SCR_W          480
#define SCR_H          272
#define BUF_W          512
#define TEXT_FB_OFS    0x000000u       /* the displayed text screen, 8888, 512 x 272 = 0x88000 bytes */
#define DLG_FB1_OFS    0x088000u       /* the dialog test's second 8888 draw buffer (GU double buffering) */
#define VRAM_RESERVED  0x110000u       /* everything below is the program's own; the library's VRAM arena starts here */
#define VTEST_OFS      0x110000u       /* 0x110000..0x1FFFFF: the S4 test area (960 KB) */
#define VTEST_SIZE     0x0F0000u
/* On the results pages the library's VRAM arena (0x110000..) holds the sleep test's 256 KB pattern
 * block and, while a dialog runs, the dialog test's depth buffer (both from pspmem_alloc). */

/* ------------------------------------------------------------------ sizes of the timed runs */
#define BW_BYTES       (1u * MB)       /* one bandwidth sweep over DDR / VRAM */
#define LAT_BYTES      (1u * MB)       /* pointer-chase region for DDR (64x the 16 KB L1) */
#define CHASE_LOADS    100000          /* dependent loads per timed chase */
#define RUNS           3               /* best of 3 for every timed cell */

/* ------------------------------------------------------------------ one speed row */
typedef struct {
	int have;
	double rd_c, rd_u;          /* read MB/s: cached (cold: every line misses), uncached alias */
	double wr_c, wr_u;          /* write MB/s: cached + writeback of the range, uncached alias */
	double lat_c, lat_u;        /* ns per dependent load: cached view (cold, random lines), uncached */
	double dma_in, dma_out;     /* sceDmacMemcpy MB/s: heap -> this kind, this kind -> heap; < 0 = rc error */
	int dma_in_rc, dma_out_rc;
} Speed;

/* the rows of the summary page */
enum { K_HEAP = 0, K_PART2, K_VOL, K_SCR, K_VRAM, K_L1, K_COUNT };
extern Speed g_speed[K_COUNT];

/* ------------------------------------------------------------------ S1 results */
#define NPART 13                       /* partition IDs 1..12 (index 0 unused) */
typedef struct {
	int probed;
	int rc_small;               /* rc of a 256-byte allocation: UID (> 0) or the error code */
	uint32_t max_bytes;         /* largest block that succeeded (binary search, 4 KB steps) */
	uint32_t addr;              /* head address of that block */
	int steps;                  /* allocations tried */
} PartRes;

typedef struct {
	double mhz;                 /* measured at boot */
	unsigned fw;                /* sceKernelDevkitVersion */
	uint32_t total_free0, max_free0;   /* sceKernelTotalFreeMemSize / MaxFreeMemSize, first thing in main */
	uint32_t total_mem;         /* sceKernelTotalMemSize = size of partition 2 */
	uint32_t stack_addr;        /* an address on the main thread's stack */
	uint32_t heap_first;        /* address of the first malloc block */
	uint32_t text_addr;         /* address of main() */
	int ram64;                  /* 1 = partition 2 above 24 MB: the console has 64 MB and the big layout is on */
	PartRes part[NPART];
	int p6_same_as_p2;          /* 1 = after taking partition 2's largest block, partition 6 had no room either */
	int p6_rc_after;
	uint32_t p2_total_blocks;   /* partition 2: sum of greedy largest blocks until nothing is left */
	int p2_nblocks;
	uint32_t heap_malloc_total; /* newlib: malloc in 256 KB, then 4 KB chunks until it fails */
	int heap_chunks;
	uint32_t heap_lo, heap_hi;  /* lowest / highest address malloc returned */
	uint32_t heap_max_free_after;  /* partition 2 max free with the heap exhausted */
} S1Res;
extern S1Res g_s1;

/* ------------------------------------------------------------------ S2 results */
typedef struct {
	int try_rc;                 /* first sceKernelVolatileMemTryLock */
	uint32_t addr, size;
	int try2_rc;                /* TryLock while we already hold it (expect 0x802B0200) */
	int unlock_rc;
	int lock_rc;                /* blocking sceKernelVolatileMemLock (run in a helper thread, 2 s timeout) */
	int lock_timed_out;
	uint32_t lock_addr, lock_size;
	int p5_rc_locked;           /* partition 5 allocation while the lock is held (rc of 256 bytes) */
	uint32_t p5_max_locked;
	uint32_t bad_words;         /* full-size pattern test */
	int unlock2_rc;
} S2Res;
extern S2Res g_s2;

/* ------------------------------------------------------------------ S3 results */
typedef struct {
	int reached;                /* 1 = every step ran (no fault) */
	uint32_t first_word;        /* the word at 0x00010000 as found */
	uint32_t nonzero_words;     /* of the original 16 KB */
	uint32_t bad_words;         /* pattern test, cached and uncached views */
	int restored;               /* the original 16 KB written back */
	int cached_alias_coherent;  /* 1 = a write through 0x00010000 was visible through 0x40010000 at once (no cache) */
} S3Res;
extern S3Res g_s3;

/* ------------------------------------------------------------------ S4 results */
typedef struct {
	uint32_t edram_size;        /* sceGeEdramGetSize */
	uint32_t edram_addr;        /* sceGeEdramGetAddr */
} S4Res;
extern S4Res g_s4;

/* ------------------------------------------------------------------ S5 / suspend */
typedef struct {
	int init_rc;
	uint32_t got[4];            /* bytes allocated per kind (HEAP, VOLATILE, SCRATCH, VRAM) */
	uint32_t bad[4];            /* bad words per kind */
	int alloc_fail[4];
	char report[640];           /* pspmem_report() text */
} S5Res;
extern S5Res g_s5;

/* ------------------------------------------------------------------ hardware tests (systest.c) */
#define DLG_STEPS 24
typedef struct {
	uint32_t ms;                /* after InitStart */
	int status;                 /* 0 none 1 init 2 visible 3 quit 4 finished */
} DlgStep;

typedef struct {
	int ran;
	char mode;                  /* 'a': block given back before InitStart; 'b': block held, given back at 3 s */
	int held_at_init;           /* the library held the volatile block when InitStart was called */
	int init_rc;
	int begin_rc;               /* pspmem_dialog_begin rc */
	int begin_ms;               /* ms after InitStart it was called (a: -1 = before InitStart; b: 3000 or -1 = never) */
	int nsteps;
	DlgStep step[DLG_STEPS];    /* the status timeline: one entry per change */
	int visible_ms;             /* first VISIBLE, -1 = never */
	int none_ms;                /* back to NONE, -1 = never */
	int user_closed;            /* QUIT came from the user's button, not from our Abort */
	int abort_rc;               /* sceUtilityMsgDialogAbort rc, 0 if not called */
	int aborted;
	int button;                 /* pspUtilityMsgDialogParams.buttonPressed */
	int end_rc;                 /* pspmem_dialog_end rc (TryLock right after NONE) */
	int relock_ms;              /* ms after NONE until the library held the block again, -1 = not in 3 s */
} DlgRun;
extern DlgRun g_dlg[2];

typedef struct {
	int armed;                  /* the patterns are in place */
	int arms;
	void *vol, *scr, *vram;     /* the test blocks (pspmem_alloc) */
	uint32_t vol_size, scr_size, vram_size;
	uint32_t seed;
	int swmode;                 /* scePowerGetPowerSwMode at start */
	int resume_count0;          /* scePowerGetResumeCount at start */
	int control_released;       /* SQUARE: the owner gave the block back by hand */
	/* the last sleep (ms = system time / 1000) */
	int sleeps;                 /* resumes seen */
	int32_t req_ms, release_ms, suspending_ms, resume_ms, relock_ms;   /* -1 = not seen */
	int release_rc, release_why, relock_rc;
	uint32_t req_bits;          /* the request bits when seen (1 IsRequest, 2 IsSuspendRequired, 4 switch held) */
	uint32_t gap_rtc_ms, gap_sys_ms;   /* the longest frame gap around the sleep: RTC and system timer */
	int resume_count;
	int checked;
	uint32_t scr_bad, vram_bad, vol_bad;   /* words that differ after the resume */
	int vol_checked;
} SleepRes;
extern SleepRes g_sleep;

/* ------------------------------------------------------------------ dialog diagnostics (dlgdiag.c) */
/* MEMMAPD (make DIAG_EBOOT=1) has its own heap setting; the log names the one this EBOOT has */
#ifdef MEMMAP_DIAG_EBOOT
#define MEMMAP_HEAP_TEXT "PSP_HEAP_SIZE_KB(8192) (MEMMAPD: an 8 MB heap, the rest of partition 2 stays free)"
#else
#define MEMMAP_HEAP_TEXT "PSP_HEAP_SIZE_KB(-4096) + PSP_HEAP_THRESHOLD_SIZE_KB(4096) (partition 2 keeps 4 MB)"
#endif
void diag_main(uint32_t autorun_mask, const char *mode_name);   /* bit n = run variant D(n+1) at once */
void dlg_probe_base(void);        /* remember the threads and modules that exist before an InitStart */
void dlg_dump(const char *tag);   /* log partition 2 and the threads / modules added since dlg_probe_base */
void dlg_p2(uint32_t *total, uint32_t *maxb);   /* partition 2: total free, largest free block */

/* ------------------------------------------------------------------ the summary's sums */
#define VRAM_TYPICAL_USE 0xCC000u      /* 16-bit colour x2 + 16-bit depth, 480x272 at stride 512 */
static inline uint32_t vol_bytes(void) { return g_s2.try_rc == 0 ? g_s2.size : 0; }
static inline uint32_t scr_bytes(void) { return g_s3.reached ? SCRATCH_SIZE : 0; }
static inline uint32_t vram_free_typical(void)
{
	return g_s4.edram_size > VRAM_TYPICAL_USE ? g_s4.edram_size - VRAM_TYPICAL_USE : 0;
}
/* volatile + scratchpad + VRAM left by a typical frame-buffer setup (the partition reserve apart) */
static inline uint32_t beyond_heap(void) { return vol_bytes() + scr_bytes() + vram_free_typical(); }

/* ------------------------------------------------------------------ main.c */
extern char g_dir[256];
extern volatile int g_exit;
extern volatile uint32_t g_sink;
/* written by the power callback (main.c), read by the main loop */
extern volatile uint32_t g_pw_suspends, g_pw_resumes, g_pw_vol_unlocks, g_pw_last_flags;
extern volatile int g_s2_holding;   /* S2 holds the volatile lock: the power callback must give it back */
void s2_guard_enter(void);          /* S2's critical section: the callback waits until we leave */
void s2_guard_leave(void);
void progress(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* status line on screen */

/* ------------------------------------------------------------------ clock.c */
double cpu_mhz_measure(void);

/* ------------------------------------------------------------------ kernels.c */
uint32_t k_read(const volatile uint32_t *p, uint32_t bytes);
void k_write(volatile uint32_t *p, uint32_t bytes, uint32_t v);
uint32_t k_chase(uint32_t p, int loads);
void k_pattern_fill(volatile uint32_t *p, uint32_t bytes, uint32_t seed);
uint32_t k_pattern_check(const volatile uint32_t *p, uint32_t bytes, uint32_t seed);
uint32_t k_pattern_word(uint32_t i, uint32_t seed);   /* word i of the pattern */
/* measurements: best of RUNS. `p` is the view to use (cached address or UNCACHED(address)). */
double m_read(void *p, uint32_t bytes, int reps);                /* MB/s; cold start (writeback-invalidate all first) */
double m_write(void *p, uint32_t bytes, int reps);               /* MB/s; cached view: includes the writeback */
double m_latency(void *view, uint32_t bytes, int cold);          /* ns per load, random 64-byte lines in [view, view+bytes);
                                                                   cold: the D-cache is emptied before each lap */
double m_dma(void *dst, void *src, uint32_t bytes, int *rc);     /* MB/s, or -1 with *rc = the error */
uint32_t now_us(void);

/* ------------------------------------------------------------------ sections */
void s1_run(void);
void s2_run(void *heap_buf);
void s3_run(void *heap_buf);
void s4_run(void *heap_buf);
void s5_run(void);
void systest_init(void);          /* results pages start: test blocks, patterns, power state in the log */
uint32_t systest_frame(void);     /* every frame: pspmem_poll, trace -> log, sleep checks; != 0 = redraw */
void systest_toggle_hold(void);   /* SQUARE: give the block back / take it back (control run) */
void systest_dialogs(void);       /* TRIANGLE: dialog runs (a) and (b) */
void systest_smoke(void);         /* emulator smoke build: everything once, by itself */
const char *why_name(int why);
void ram_speed(void *heap_buf);    /* the heap and L1 rows of g_speed */

/* ------------------------------------------------------------------ log.c */
void log_init(const char *dir);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int  log_flush(void);              /* one open / write / close; returns bytes written or < 0 */

/* ------------------------------------------------------------------ ui.c */
void ui_init(void);
void ui_clear(void);
void ui_message(int y, uint32_t color, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void ui_big(int px, int py, int scale, uint32_t color, const char *s);
void ui_results_loop(void);
int  ui_screenshot(void);
const char *ui_size(uint32_t bytes);   /* "23.41 MB" / "16 KB"; 8 rotating buffers */
const char *ui_rc(int rc);             /* "ok" or the error code in hex; 8 rotating buffers */
const char *err_name(int rc);          /* short name of the error codes this program meets, "" if unknown */

#define C_WHITE  0xFFFFFFFFu
#define C_GREEN  0xFF00FF00u
#define C_YELLOW 0xFF00FFFFu
#define C_RED    0xFF4040FFu
#define C_GREY   0xFFA0A0A0u
#define C_CYAN   0xFFFFFF00u

#endif
