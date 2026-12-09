/*
 * PROFCAL: calibration of a PSP profiler on real hardware.
 *
 * PROFCAL answers what a profiler's own parts cost on the console, and whether a sampler sees the
 * truth, before any profiler number is trusted (SandstonePSPTools docs/PROFILER_V2_RESEARCH.md,
 * section 11). USER MODE ONLY: no kernel PRX, no kubridge, no hardware register reads or writes.
 * Every call is a user-mode API (ThreadManForUser, UtilsForUser, sceRtc, scePower, sceDisplay,
 * sceCtrl, IoFileMgrForUser).
 *
 * Build 1 runs four tests, then shows the results pages:
 *   C1  time sources: cost per call (median, p99 of 256-call batches), resolution, monotonicity
 *       and the spread of back-to-back reads, for sceKernelGetSystemTimeLow, ...Wide,
 *       sceKernelGetSystemTime, sceRtcGetCurrentTick, sceKernelLibcClock, sceKernelLibcGettimeofday,
 *       with an empty function call and sceKernelGetThreadId as references. At 333 MHz, then at
 *       222 MHz, then back to 333.
 *       The CP0 Count register has no user-mode syscall: in uOFW the readers
 *       (sceKernelGetCpuClockCounter, ...Wide, _sceKernelGetCpuClockCounterLow) are exported only in
 *       InterruptManagerForKernel, and mfc0 is privileged (ALLEGREX manual 6.2.2). PROFCAL does not
 *       try it.
 *   C2  the cost of one profiler zone: a minimal C zone (two timer reads + a 12-byte or 8-byte
 *       record), nested zones, a cold D-cache, and SandstoneProfiler's own prof::Scope (sprof/, a
 *       copy of SandstonePSPTools 615b9be) with and without a capture running. Each long
 *       measurement is compared with the short calibration a profiler would run at init.
 *   C4  the cost of -finstrument-functions hooks per call pair: shadow-stack hooks, empty hooks
 *       and timestamp hooks, on tiny functions (hooked.c, compiled with -finstrument-functions,
 *       against the same source compiled without it).
 *   C5  a shadow-stack sampler driven by a VTimer (interrupt context): the shares it reports for
 *       functions of known cost against the truth, its cost per sample from the slowdown of a fixed
 *       workload, at 0.5 / 1 / 2 / 4 kHz; then with a second thread and a blocking wait, whether
 *       sceKernelGetThreadId() and sceKernelGetSystemTimeLow() answer inside the handler, and
 *       whether samples taken while the main thread waits can be told apart.
 *
 * Build 2 (after build 1 on a PSP-3008): sceKernelGetThreadId fails in a VTimer handler (0x80020064), so
 * C5 part 2 now finds the running thread from wait markers (track.c); C5 part 1 adds a randomized period
 * (build 1 showed aliasing), a register-only workload and the handler's own time, to explain the 12.7-25 us
 * per sample; C4 adds the per-thread shadow stack (variant m). New tests:
 *   C3  compensation: a call tree of known cost, raw vs compensated zone times, and the A/B overhead
 *   C7  per-thread run clocks (sceKernelReferThreadRunStatus) and the cost of the status calls (in C5 part 2)
 *   C9  memory: --wrap malloc/free/calloc/realloc/memalign counters, mallinfo, free-memory calls, their cost
 *   C10 Memory Stick I/O: --wrap sceIoOpen/Read/Lseek/Close counters on reads of this EBOOT (no writes)
 *   C11 environment: the clock probe alone and with a busy higher-priority thread
 *
 * Build 3 (after build 2 ran entirely at 220 MHz on a PSP-3008: ARK's "default" clock swallowed the
 * 333 request, rc 0): every clock change is checked against the measured clock and a request that was not
 * applied is logged and shown in red, and C1 at 222 is skipped when 222 cannot be set; C11 adds a windowed probe
 * (the fastest of 40 short windows) because the busy thread stretched the long probe 3x with a 0.09% spread;
 * the per-thread hooks (C4 m) check the tracked current thread before scanning stack ranges.
 *
 * The log is written ONCE, at the end of the run, to <EBOOT dir>/profcal_log.txt (append), and
 * again with the exit line. SELECT on the results pages saves shotNNN.bmp next to the EBOOT.
 *
 * Only numbers from a real PSP count. PPSSPP is a boot / no-crash check.
 */
#ifndef PROFCAL_H
#define PROFCAL_H

#include <stdint.h>

#define BUILD_NUM 3                    /* XMB title and every log block; bump it when the source changes */
#define LOG_FILE  "profcal_log.txt"    /* next to the EBOOT; every run appends */

/* ------------------------------------------------------------------ screen */
#define SCR_W          480
#define SCR_H          272
#define BUF_W          512
#define VRAM_UNCACHED  0x44000000u
#define TEXT_FB_OFS    0x000000u

#define C_WHITE  0xFFFFFFFFu
#define C_GREEN  0xFF00FF00u
#define C_YELLOW 0xFF00FFFFu
#define C_RED    0xFF4040FFu
#define C_GREY   0xFFA0A0A0u
#define C_CYAN   0xFFFFFF00u

/* ------------------------------------------------------------------ shared state */
extern char g_dir[256];                /* EBOOT folder, ends with '/' */
extern volatile int g_exit;            /* HOME -> Yes */
extern volatile uint32_t g_sink;       /* keeps results alive */

uint32_t now_us(void);                 /* sceKernelGetSystemTimeLow */
double cpu_mhz_measure(void);          /* clock.c: timed dependent addu chain */
void spin_cycles(uint32_t n);          /* work.c: about n cycles of dependent addu (n >= 8) */

/* ------------------------------------------------------------------ statistics */
typedef struct {
	uint32_t n;
	double min, p50, p90, p99, max, mean;
} Stats;
void stats_u32(const uint32_t *v, uint32_t n, Stats *out);     /* sorts v in place */
void stats_f(float *v, uint32_t n, Stats *out);               /* sorts v in place */

/* ------------------------------------------------------------------ C1 */
enum {
	SRC_FUNC = 0,      /* reference: an empty noinline function call */
	SRC_THID,          /* reference: sceKernelGetThreadId, a short syscall */
	SRC_LOW,           /* sceKernelGetSystemTimeLow */
	SRC_WIDE,          /* sceKernelGetSystemTimeWide */
	SRC_SYSTIME,       /* sceKernelGetSystemTime(&SceKernelSysClock) */
	SRC_RTC,           /* sceRtcGetCurrentTick(&u64) */
	SRC_CLOCK,         /* sceKernelLibcClock */
	SRC_GTOD,          /* sceKernelLibcGettimeofday */
	SRC_COUNT
};

typedef struct {
	int have;
	Stats ns;              /* ns per call, from 256-call batches (loop and bracket overhead included) */
	double cycles_p50;     /* p50 ns x measured MHz / 1000 */
	/* back-to-back reads (time sources only) */
	uint32_t reads;
	uint32_t zero_deltas;  /* two reads gave the same value */
	uint32_t min_step;     /* smallest non-zero difference, in the source's unit */
	uint32_t backwards;    /* a read lower than the one before */
	uint32_t d_p50, d_p99, d_p999, d_max;   /* difference of consecutive reads, in the source's unit */
	const char *unit;
} SrcRes;

typedef struct {
	int have;
	double mhz;            /* measured before the test */
	int set_rc;            /* scePowerSetClockFrequency rc (0 when not called) */
	int want;              /* 333 or 222 */
	int getter_cpu, getter_bus;
	int applied;           /* 1 = the measured clock is within 3% of the request (or no request was made) */
	SrcRes src[SRC_COUNT];
	int64_t low_vs_wide_max;    /* |(u32)Wide - Low| over 10000 pairs read back to back */
} C1Res;

extern C1Res g_c1[2];             /* [0] at 333, [1] at 222 */
extern const char *const g_src_name[SRC_COUNT];
void c1_run(C1Res *r);

/* ------------------------------------------------------------------ C2 */
enum {
	Z_EMPTY_LOOP = 0,      /* reference: the loop alone */
	Z_TIMER_PAIR,          /* two sceKernelGetSystemTimeLow, nothing else */
	Z_MIN12,               /* minimal C zone, 12-byte record */
	Z_MIN8,                /* minimal C zone, 8-byte packed record */
	Z_NEST4,               /* 4 nested minimal zones, cost per zone */
	Z_COLD,                /* minimal zone after a whole D-cache writeback+invalidate, cost of the zone alone */
	Z_SPROF_OFF,           /* prof::Scope, frame open, no capture */
	Z_SPROF_CAP,           /* prof::Scope with a capture running */
	Z_COUNT
};


typedef struct {
	int have;
	Stats ns;              /* ns per zone over repeats (median of the repeats is the figure) */
	double cycles_p50;
	double quick_ns;       /* the short init-style calibration */
	double quick_err_pct;  /* (quick - p50) / p50 */
} ZoneRes;

typedef struct {
	int have;
	double mhz;
	ZoneRes z[Z_COUNT];
	uint32_t zones_per_rep, reps;
} C2Res;
extern C2Res g_c2;
extern const char *const g_zone_name[Z_COUNT];
void c2_run(void);

/* ------------------------------------------------------------------ C3 */
enum { C3_ROOT = 0, C3_L1, C3_L10, C3_L100, C3_M, C3_T, C3_NZ };
typedef struct {
	int have;
	double mhz;
	double truth[C3_NZ], raw[C3_NZ], comp[C3_NZ], raw_err_pct[C3_NZ], comp_err_pct[C3_NZ];
	double c_zone_us, c_inner_us;
	double tree_on_us, tree_off_us, ab_actual_us, ab_predicted_us;
	uint32_t events;
} C3Res;
extern C3Res g_c3;
extern const char *const g_c3_name[C3_NZ];
void c3_run(void);

/* ------------------------------------------------------------------ C4 */
enum {
	H_PLAIN = 0,           /* reference: the tiny functions without instrumentation */
	H_EMPTY,               /* hooks that return at once */
	H_SHADOW,              /* shadow-stack push / pop (the design) */
	H_TIMED,               /* hooks that read sceKernelGetSystemTimeLow on enter and exit (rejected design) */
	H_MULTI,               /* per-thread shadow stacks picked by the stack pointer (build 2) */
	H_COUNT
};

typedef struct {
	int have;
	double mhz;
	uint32_t calls;              /* instrumented calls per repeat */
	Stats ns_per_call[H_COUNT];  /* per call of the tiny function, including the call itself */
	double pair_ns[H_COUNT];     /* p50 minus the plain p50: the hook pair alone */
	double pair_cycles[H_COUNT];
	double quick_pair_ns;        /* init-style calibration of the shadow pair */
	double quick_err_pct;
	uint32_t max_depth_seen;     /* shadow stack check */
	uint32_t overflows;
} C4Res;
extern C4Res g_c4;
void c4_run(void);

/* ------------------------------------------------------------------ C5 */
#define C5_NFUNC 6         /* fn ids of the workload, see hooked.c */
enum { F_A = 0, F_AINNER, F_B, F_C, F_D, F_WAIT };
extern const char *const g_fn_name[C5_NFUNC];

enum { C5W_MIX = 0, C5W_REG };          /* workload: the instrumented rounds / a register-only spin */
typedef struct {
	int have;
	uint32_t period_us;          /* VTimer period asked (mean when jittered) */
	int jitter;                  /* 1 = each period drawn from 0.75..1.25 x period_us */
	int workload;                /* C5W_MIX or C5W_REG */
	uint32_t samples;            /* taken */
	uint32_t samples_main_work;  /* top of stack is one of the workload's functions */
	uint32_t self[C5_NFUNC];     /* samples with this function on top */
	uint32_t incl[C5_NFUNC];     /* samples with this function anywhere on the stack */
	double truth_self[C5_NFUNC]; /* share of the workload's time, from its own timing */
	double truth_incl[C5_NFUNC];
	double max_err_pts;          /* largest |self share - truth| in points */
	double work_off_us, work_on_us;   /* the fixed workload, sampler off / on (median of 3) */
	double cost_us_per_sample;
	double cpu_pct;              /* sampler share of the CPU at this rate */
	uint32_t late_p50, late_p99, late_max;   /* handler time minus schedule, us */
	uint32_t ring_drops;
} C5Rate;

typedef struct {
	int have;
	uint32_t samples;
	uint32_t cur_main, cur_worker, cur_none, cur_bad;   /* samples by the tracked current thread */
	uint32_t cur_waiting;        /* samples whose current thread had its wait flag set (tracking error) */
	uint32_t main_wait_flag;     /* samples taken while the main thread was in its wait */
	uint32_t main_top_work, worker_top_busy;   /* top of the current thread's shadow stack is its work */
	uint32_t stack_errors;
	double wall_us;
	double truth_worker_us;      /* the worker's busy time, by its own timer */
	double truth_wait_us;        /* the main thread's time inside fWait, by its timer */
	double idle_us;              /* idle thread time from sceKernelReferSystemStatus */
	double truth_main_us;        /* wall - worker - idle */
	uint32_t rounds;
	/* C7: run clocks over the same window */
	double run_main_us, run_worker_us;          /* sceKernelReferThreadRunStatus runClocks deltas */
	uint32_t main_preempt_thread, main_preempt_intr, worker_releases;
	uint32_t switches;                          /* sceKernelReferSystemStatus threadSwitchCount delta */
	double cost_runstatus_us, cost_sysstatus_us;   /* per call, mean of 1000 */
} C5Threads;

typedef struct {
	int have;
	double mhz;
	C5Rate fixed[4], jit[4], reg[4];
	double body_us;              /* mean time inside the handler (two extra timer reads included) */
	uint32_t body_samples;
	C5Threads th;
} C5Res;
extern C5Res g_c5;
void c5_run(int skip_threads);

/* ------------------------------------------------------------------ hooked.c, four variants */
/* p = plain (no instrumentation), e = empty hooks, s = shadow-stack hooks, t = timestamp hooks */
uint32_t hk_tiny_loop_p(uint32_t calls);
uint32_t hk_tiny_loop_e(uint32_t calls);
uint32_t hk_tiny_loop_s(uint32_t calls);
uint32_t hk_tiny_loop_t(uint32_t calls);
void hk_round_s(void);                          /* one round of the C5 workload: fA, fB, fC, fD */
void hk_round_wait_s(uint32_t wait_us);         /* the round, then fWait (a blocking wait) */
void hk_measure_truth_s(double self_us[C5_NFUNC], double incl_us[C5_NFUNC]);
extern void *const hk_fn_addr_s[C5_NFUNC];      /* the workload's functions, for the sampler's lookup */
extern volatile uint32_t hk_wait_us_s;          /* time spent inside fWait's sceKernelDelayThread */
/* m = per-thread shadow stacks + wait markers (track.c), build 2 */
uint32_t hk_tiny_loop_m(uint32_t calls);
void hk_round_wait_m(uint32_t wait_us);
void hk_worker_busy_m(uint32_t cycles);         /* the worker's instrumented busy part */
extern void *const hk_fn_addr_m[C5_NFUNC];
extern volatile uint32_t hk_wait_us_m;
void *hk_worker_busy_addr_m(void);

/* hooks.c: the hooks each variant calls, and the shadow stack */
#define SHADOW_MAX 32
typedef struct {
	volatile uint32_t depth;
	volatile uint32_t wait;              /* 1 while the main thread is in a known blocking wait */
	volatile uint32_t fn[SHADOW_MAX];
	uint32_t overflows;
	uint32_t max_depth;
} Shadow;
extern Shadow g_shadow;
extern volatile uint32_t g_timed_sink;

/* track.c: the running registered thread, from wait markers */
#define TRK_SLOTS 4
#define TRK_NONE  0xFFu
typedef struct {
	uint32_t lo, hi;                     /* stack range */
	uint32_t thid;
	volatile uint32_t wait;              /* 1 inside a marked wait */
	Shadow sh;
} TrkSlot;
extern TrkSlot g_trk_slot[TRK_SLOTS];
extern volatile uint32_t g_trk_nslots, g_trk_cur, g_trk_stack_errors;
int trk_register(uint32_t slot);         /* the calling thread becomes this slot */
void trk_reset(void);
void trk_wait_begin(uint32_t slot);
void trk_wait_end(uint32_t slot);

/* ------------------------------------------------------------------ C9, C10, C11 */
typedef struct {
	int have;
	uint32_t pattern_allocs, pattern_frees, pattern_bytes_expected;
	uint32_t counted_allocs, counted_frees, counted_bytes;
	uint32_t leak_blocks, leak_live_delta;
	int32_t leak_uord_delta;               /* mallinfo().uordblks change over the leak */
	double wrap_pair_ns, real_pair_ns;     /* malloc(64)+free, wrapped vs __real_ */
	double mallinfo_us, maxfree_us, totalfree_us;   /* cost per call */
	uint32_t arena, uordblks, fordblks;    /* mallinfo at the end */
	uint32_t maxfree, totalfree;
} C9Res;
extern C9Res g_c9;
void c9_run(void);

typedef struct {
	int have;
	int file_rc;                           /* open of the test file */
	uint32_t opens, closes, reads, seeks, bytes, bytes_expected;   /* counted by the wraps in the test */
	double open_ms_p50, open_ms_max;       /* sceIoOpen + sceIoClose, 10 times */
	double read_mib_s;                     /* 4 KB sequential reads of the file */
	double wrap_ns, real_ns;               /* sceIoLseek(fd, 0, SEEK_CUR): wrapped vs __real_ */
	uint32_t file_size;
} C10Res;
extern C10Res g_c10;
void c10_run(void);

typedef struct {
	int have;
	double quiet[3], busy[3];              /* long clock probe, MHz, three times each */
	double quiet_spread_pct, busy_spread_pct;
	int busy_flagged;                      /* build 2's rule: spread > 1% */
	double wq[3], wb[3];                   /* windowed probe, alone / with the busy thread */
	int quiet_disturbed, busy_disturbed;   /* build 3's rule: long vs windowed differ by more than 2% */
	double getter;                         /* scePowerGetCpuClockFrequencyInt */
} C11Res;
extern C11Res g_c11;
void c11_run(void);
double cpu_mhz_measure_once(void);         /* clock.c: one probe, no best-of-3 */
double cpu_mhz_windowed(void);             /* clock.c: fastest of 40 short windows (build 3) */
extern int g_clock_ok;                     /* main.c: 0 when a clock request was not applied */

/* ------------------------------------------------------------------ log, ui */
void log_init(const char *dir);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int log_flush(void);

void ui_init(void);
void ui_clear(void);
void ui_message(int y, uint32_t color, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void progress(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int ui_screenshot(void);
void ui_results_loop(void);

#endif
