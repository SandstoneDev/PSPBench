/*
 * POWERBENCH: shared declarations.
 *
 * POWERBENCH answers two questions about one CPU clock per launch (222, 333, or the clock ARK
 * set, e.g. its "443" profile, which really runs at about 454 MHz):
 *   1. what the battery pays: the current, voltage, temperature and capacity readings of the
 *      power service while the PSP idles (P0), loads the CPU (P1), the GE (P2) or everything (P3);
 *   2. whether it computes correctly: every workload produces a checksum, compared with the
 *      first result of the run (and, where the host can compute it, with a constant).
 *
 * USER MODE ONLY: no kernel PRX, no kubridge, no hardware registers, no Media Engine. Every call
 * is a user-mode pspsdk API (psppower, pspdisplay, pspge/pspgu, pspctrl, pspiofilemgr, pspwlan).
 *
 * Files:
 *   main.c      boot, clock choice, pre-run checks, the phase loops, stress mode
 *   clock.c     the real CPU clock by a timed dependent addu chain
 *   battery.c   battery sampling and the per-phase statistics
 *   work_cpu.c  integer / FPU / VFPU checksum workloads (kernels.h is shared with tools/refcalc.c)
 *   work_ge.c   the GE thread: fill-heavy scene, the CRC test scene and its check
 *   work_mem.c  the memory pattern test
 *   log.c       the RAM log, written to the card once per phase
 *   ui.c        the run screen, the results pages and screenshots
 *
 * Only numbers from a real PSP count. PPSSPP is a boot / no-crash smoke test: its battery
 * readings are fake and its timings are the emulator's.
 */
#ifndef POWERBENCH_H
#define POWERBENCH_H

#include <stdint.h>

#define BUILD_NUM 1                     /* XMB title and every log block; bump it when the source changes */
#define LOG_FILE  "powerbench_log.txt"  /* next to the EBOOT; every run appends */

/* ------------------------------------------------------------------ run lengths (seconds)
 * POWERBENCH_SMOKE (make EXTRA_CFLAGS=-DPOWERBENCH_SMOKE) shortens everything for the emulator
 * smoke test and runs the stress mode after the phases. Never deploy a smoke build. */
#ifdef POWERBENCH_SMOKE
#define PHASE_SECONDS    6
#define SETTLE_SECONDS   2
#define SAMPLE_MS        1000
#define STRESS_SECONDS   8
#define STRESS_LOG_S     2
#define STRESS_FLUSH_S   4
#else
#define PHASE_SECONDS    180            /* each power phase P0..P3 */
#define SETTLE_SECONDS   20             /* the first samples of a phase are logged but left out of the means */
#define SAMPLE_MS        2000           /* battery sample period */
#define STRESS_SECONDS   (15 * 60)      /* long stress (TRIANGLE held at launch) */
#define STRESS_LOG_S     30             /* stress: one log line (errors + battery) per 30 s */
#define STRESS_FLUSH_S   60             /* stress: one write to the card per minute */
#endif
#define MAX_SAMPLES      512            /* per phase (180 s / 2 s = 90) */
#define MAX_STRESS_ROWS  256            /* stress timeline rows kept for the screen */

/* ------------------------------------------------------------------ workloads */
#define INT_ITERS        200000u        /* one integer repeat, ~25 ms at 333 */
#define FPU_ITERS        100000u        /* one FPU repeat */
#define VFPU_ITERS       60000u         /* one VFPU repeat */
#define MEM_MAX_BYTES    (16u << 20)    /* memory test block (less if the partition is smaller) */
#define MEM_CHUNK_BYTES  (1u << 20)     /* one work unit writes or verifies 1 MB */
#define GE_FILL_SPRITES  16             /* full-screen textured blended sprites per GE frame */
#define GE_CRC_TRIS      400            /* triangles in the CRC test scene */
#define GE_CRC_EVERY     8              /* the CRC test scene is drawn every 8th GE frame */

/* Checksums of kernels.h computed on the host (tools/refcalc.c, IEEE single, round to nearest).
 * The integer constant must match on any correct CPU. The FPU constant matches if the Allegrex
 * FPU rounds add/mul/div/sqrt exactly as IEEE does; a mismatch in EVERY repeat is a systematic
 * difference, not an error. The VFPU has no host model: its reference is the first result. */
#define REF_INT_CONST    0x0A47056Cu    /* tools/refcalc.c output for the counts above */
#define REF_FPU_CONST    0x43BDA13Du

/* ------------------------------------------------------------------ VRAM map (offsets) */
#define VRAM_UNCACHED  0x44000000u
#define VRAM_GE        0x04000000u
#define SCR_W          480
#define SCR_H          272
#define BUF_W          512
#define TEXT_FB_OFS    0x000000u        /* the displayed text screen, 8888, drawn by the CPU only */
#define FILL_FB_OFS    0x088000u        /* the fill scene target, 8888 512x272, never displayed */
#define CRC_FB_OFS     0x110000u        /* the CRC test scene target, 8888 256x256 */
#define CRC_W          256
#define CRC_H          256
#define TEX_OFS        0x150000u        /* 64x64 8888 texture */
#define DEPTH_OFS      0x154000u        /* depth buffer (never written: depth writes are off) */

/* ------------------------------------------------------------------ phases */
enum { PH_REF = 0, PH_P0, PH_P1, PH_P2, PH_P3, PH_STRESS, PH_COUNT };
extern const char *const g_phase_name[PH_COUNT];

/* ------------------------------------------------------------------ checks */
enum { CK_INT = 0, CK_FPU, CK_VFPU, CK_GE, CK_MEM, CK_COUNT };
extern const char *const g_check_name[CK_COUNT];

typedef struct {
	uint32_t ref;               /* first result of the run (GE: first CRC frame) */
	int have_ref;
	uint32_t konst;             /* host constant, 0 = none */
	uint32_t last;
	uint32_t repeats[PH_COUNT]; /* repeats checked (GE: CRC frames; MEM: verified chunks) */
	uint32_t errors[PH_COUNT];  /* mismatches vs ref (MEM: bad words) */
	uint32_t const_miss[PH_COUNT];
	int first_fail_phase;       /* -1 = none */
	uint32_t first_fail_repeat; /* repeat number within that phase */
	uint32_t first_fail_value;
} Check;

extern Check g_ck[CK_COUNT];
void check_result(int ck, int phase, uint32_t value);   /* counts a repeat, compares, logs the first fails */
uint32_t check_total_errors(void);

/* ------------------------------------------------------------------ battery */
typedef struct {
	uint32_t t_ms;              /* since the phase start */
	int online, charging, low;
	int pct, life_min, remain, full, volt, temp;
	int elec_rc, elec_ptr;      /* raw: return value, and the word the call may write through a0 */
	int elec;                   /* the chosen reading, ELEC_NONE if none */
	char elec_src;              /* 'P' pointer, 'R' return value, '-' none */
	int settled;
} Sample;
#define ELEC_NONE (-999999)

typedef struct {
	int valid;                  /* the phase ran to its end */
	int aborted;                /* 1 = HOME / low battery / AC */
	int n, n_used;              /* samples, samples after the settle time */
	int ac_seen, charging_seen, low_seen;
	int elec_n;                 /* used samples with a current reading */
	double elec_mean, elec_min, elec_max;  /* raw sign */
	int elec_neg, elec_pos;     /* sign counts */
	int elec_changes;           /* sample-to-sample changes: how often the reading updates */
	char elec_src;
	double volt_mean;
	int temp_start, temp_end;
	int remain_start, remain_end, full;
	int pct_start, pct_end, life_start, life_end;
	double slope_ma;            /* current from the RemainCapacity slope (least squares, used samples), mA, > 0 = drain */
	double cur_ma;              /* |current| used for the projection, mA */
	int cur_from_slope;         /* 1 = Elec unavailable, cur_ma is the slope */
	double hours;               /* full / cur_ma */
	double hours_slope;         /* full / slope_ma */
	double seconds;
	double mhz_end;             /* clock measured right after the phase */
} PhaseStats;

extern PhaseStats g_ps[PH_COUNT];
void battery_read(Sample *s, uint32_t t_ms);
void battery_log_header(void);
void battery_log_sample(const Sample *s);
void battery_stats(const Sample *s, int n, PhaseStats *ps);
void battery_log_stats(int phase, const PhaseStats *ps);

/* ------------------------------------------------------------------ clock.c */
double cpu_mhz_measure(void);         /* real CPU clock, MHz (differential addu chain) */

/* ------------------------------------------------------------------ work_cpu.c */
uint32_t work_int(void);
uint32_t work_fpu(void);
uint32_t work_vfpu(void);

/* ------------------------------------------------------------------ work_ge.c */
int  ge_init(void);                   /* GE state, texture, vertex data, the GE thread */
uint32_t ge_crc_once(void);           /* one CRC test frame, synchronously (reference) */
void ge_start(int phase);             /* the GE thread draws continuously, counting into `phase` */
void ge_stop(void);                   /* waits until the GE thread is idle */
void ge_quit(void);
extern volatile uint32_t g_ge_frames, g_ge_yields;   /* frames drawn; frames that took < 2 ms (emulator) */

/* ------------------------------------------------------------------ work_mem.c */
int  mem_init(void);                  /* allocates the block; 0 = no memory */
void mem_unit(int phase);             /* one 1 MB step: write or verify */
uint32_t mem_bytes(void);
uint32_t mem_passes(void);
uint64_t mem_words_checked(void);
void mem_log_first_bad(void);

/* ------------------------------------------------------------------ log.c */
void log_init(const char *dir);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int  log_flush(void);                 /* one open / write / close; returns bytes written or < 0 */
extern uint32_t g_log_flushes, g_log_flush_us_max;

/* ------------------------------------------------------------------ ui.c */
typedef struct {
	char clk_req[40];
	int req_mhz;                /* 0 = not set (R held) */
	int set_rc, getter_cpu, getter_bus;
	double boot_mhz, real_mhz, end_mhz;
	int clock_warn;            /* 1 = measured != requested (> 3%); 2 = R held, measured != getter (ARK clock) */
	unsigned fw;
	int stress;                 /* 1 = long stress mode */
	int wlan_switch;            /* sceWlanGetSwitchState, < 0 = error */
	Sample bat_start, bat_end;
	int no_power;               /* power phases refused or invalid (AC) */
	char stop_reason[64];
	uint32_t mem_bytes;
	/* stress timeline */
	int st_rows;
	struct { uint16_t t_s; int16_t elec; int16_t volt; int8_t temp; uint8_t pct; uint32_t errors; float mhz; } st[MAX_STRESS_ROWS];
} RunInfo;

extern RunInfo g_run;
extern char g_dir[256];
extern volatile int g_exit;

void ui_init(void);
void ui_run_screen(const char *phase, uint32_t t_s, uint32_t total_s, const Sample *s);
void ui_message(int y, uint32_t color, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void ui_big(int px, int py, int scale, uint32_t color, const char *s);
void ui_clear(void);
void ui_clock_warning(int y);
const char *ui_iv(int v);
void ui_results_loop(void);
int  ui_screenshot(void);

#define C_WHITE  0xFFFFFFFFu
#define C_GREEN  0xFF00FF00u
#define C_YELLOW 0xFF00FFFFu
#define C_RED    0xFF4040FFu
#define C_GREY   0xFFA0A0A0u
#define C_CYAN   0xFFFFFF00u

#ifndef POWERBENCH_HOST
#include <pspthreadman.h>
static inline uint32_t now_us(void) { return sceKernelGetSystemTimeLow(); }   /* 1 MHz system timer */
#endif

#endif
