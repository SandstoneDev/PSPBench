/*
 * MSBENCH - shared definitions.
 *
 * Reading order for newcomers:
 *   rows.c        the list of every test (the "test plan"), one line each
 *   main.c        start-up, the run loop, buttons
 *   tests_*.c     the measurements themselves
 *   testdata.c    the files the tests read (created on first run, deleted on request)
 *   paths.c       where we are allowed to write (everything else is refused)
 *   report.c      the log file, written once per run
 *   screen.c      the on-screen table and the screenshot
 *   ark.c         reads (never writes) ARK's SETTINGS.TXT to record the mscache setting
 *   util.c        timing, statistics, the data pattern, the CPU clock check
 */
#ifndef MSBENCH_H
#define MSBENCH_H

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspiofilemgr_devctl.h>
#include <stdio.h>

#define BUILD_NUM 5

/* ------------------------------------------------------------------ sizes */
/* How many times each test repeats. The table shows best and median of these.
 * `make EXTRA_CFLAGS=-DRUNS=1` gives a quick build for emulator smoke runs. */
#ifndef RUNS
#define RUNS 5
#endif

#define BIG_FILE_SIZE    (32u << 20)   /* data/big.bin: the file all read tests use      */
#define SMALL_FILE_SIZE  4096u         /* data/small.bin and the deep files               */
#define MANY_FILES       384           /* data/many/: a big directory for the scan test   */
#define IO_BUFFER_SIZE   (1u << 20)    /* the main read/write buffer                      */
#define STDIO_BUFFER_MAX (256u << 10)  /* largest setvbuf buffer tested                   */
#define WRITE_RUN_SIZE   (4u << 20)    /* bytes written per run by the big-block writes   */
#define FREE_SPACE_NEEDED (48u << 20)  /* data + temporary write files + margin           */
#define DATA_VERSION     1             /* bump when the data set layout changes           */

/* ------------------------------------------------------------------ error codes */
#define ERR_NOT_FOUND     ((int)0x80010002)  /* firmware: file not found (ENOENT)                */
#define ERR_EXISTS        ((int)0x80010011)  /* firmware: already exists (EEXIST)                */
#define ERR_PATH_REFUSED  ((int)0x80DEAD00)  /* ours: the path guard refused a write              */
#define ERR_SHORT         ((int)0x80DEAD01)  /* ours: short read/write, or an unexpected success  */
#define ERR_NO_SPACE      ((int)0x80DEAD02)  /* ours: not enough free space for the data set      */
#define ERR_GE_IMPLAUSIBLE ((int)0x80DEAD03) /* ours: the GE finished impossibly fast (emulator)  */

/* ------------------------------------------------------------------ screen / VRAM */
#define SCREEN_W 480
#define SCREEN_H 272
#define FRAME_STRIDE 512                 /* pixels per framebuffer line                   */
#define VRAM_UNCACHED 0x44000000u        /* VRAM seen without the CPU data cache            */
#define GE_TARGET_OFS 0x000000u          /* where the GE load test draws (5650)             */
#define TEXT_SCREEN_OFS 0x088000u        /* the text screen we show (8888)                  */

/* ------------------------------------------------------------------ test rows */
typedef struct Row Row;
typedef void (*TestFn)(Row *row);

enum { API_SCEIO = 0, API_STDIO = 1 };

/* Row.variant values, per test family. */
enum { OPEN_SMALL, OPEN_MISSING, OPEN_DEPTH3, OPEN_DEPTH6 };   /* test_open            */
enum { DIR_FIRST_32, DIR_LAST_32 };                            /* test_open_in_big_dir */
enum { STAT_HIT, STAT_MISS };                                  /* test_getstat         */
enum { BUFFER_ALIGNED, BUFFER_ODD_ADDRESS };                   /* test_seq_read        */
enum { ASYNC_OFF_SERIAL, ASYNC_DEFAULT_PRIORITY, ASYNC_SET_PRIORITY }; /* test_async_read */
enum { WRITE_NEW_FILE, WRITE_OVERWRITE };                      /* test_write           */

struct Row {
	/* --- what to run (filled in rows.c) --- */
	const char *id;          /* short name used on screen and in the log            */
	const char *desc;        /* one-line description                                 */
	TestFn run;
	int page;                /* screen page 0 or 1                                   */
	int api;                 /* API_SCEIO or API_STDIO, where the test has a choice  */
	int variant;             /* test-specific switch, documented in each test        */
	unsigned int size;       /* block, blob or stdio-buffer size in bytes            */
	int priority;            /* async I/O thread priority (A rows), 0 = default      */

	/* --- results (filled in by the test) --- */
	int ops;                 /* operations per run (for "us per op")                 */
	unsigned int bytes;      /* payload bytes per run (0 = no MiB/s column)          */
	unsigned int us[RUNS];   /* total microseconds of each run                       */
	unsigned int first_us;   /* the very first operation of run 0 (the "cold" one)   */
	int runs_done;
	int err;                 /* first error code seen, 0 = none                      */
	int bad;                 /* reads whose bytes did not match the data pattern     */
	char extra[160];         /* test-specific detail for the log                     */
};

extern Row g_rows[];
extern const int g_row_count;
Row *row_by_id(const char *id);

/* Records the first error of a row; later ones are ignored so the cause stays visible. */
void row_fail(Row *row, int code);
/* Marks run `k` of a row finished, with its total time. */
void row_run_done(Row *row, int k, unsigned int us);

/* ------------------------------------------------------------------ shared state */
extern volatile int g_exit_requested;    /* HOME was pressed: stop as soon as possible  */
extern unsigned char *g_io_buf;          /* IO_BUFFER_SIZE + 64 bytes, 64-byte aligned  */
extern unsigned char *g_stdio_buf;       /* STDIO_BUFFER_MAX, 64-byte aligned           */
extern unsigned int g_cpu_loop_us;       /* timed CPU loop at the start of the run      */
extern int g_keep_clocks;                /* R held at boot: never change the CPU clock  */

/* ------------------------------------------------------------------ util.c */
unsigned int now_us(void);
unsigned int best_us(const Row *row);
unsigned int median_us(const Row *row);
void sort_values(unsigned int *values, int n);
unsigned int median_of(unsigned int *values, int n);   /* sorts `values` in place */
double per_op(unsigned int us, int ops);
double mib_per_s(unsigned int bytes, unsigned int us);
void str_append(char *dst, size_t cap, const char *fmt, ...);

unsigned int pattern_word(unsigned int file_offset);
void fill_pattern(unsigned char *buf, unsigned int file_offset, unsigned int n);
int pattern_matches(const unsigned char *buf, unsigned int file_offset, unsigned int n);
unsigned int next_random(unsigned int *seed);

void cpu_spin(unsigned int iterations);
unsigned int measure_cpu_loop_us(void);

/* ------------------------------------------------------------------ paths.c */
extern char g_launch_dir[192];           /* e.g. ms0:/PSP/GAME/MSBENCH                 */
extern char g_data_dir[224];             /* g_launch_dir + "/data"                      */
extern char g_log_path[224];
extern char g_device[8];                 /* "ms0:" or "ef0:"                            */
extern char g_argv0[192];
extern int g_paths_ok;
extern int g_path_refusals;

void paths_init(const char *argv0);
void data_path(char *out, const char *relative);       /* out: 256 bytes */
SceUID guarded_open_write(const char *path, int flags);
int guarded_remove(const char *path);
int guarded_mkdir(const char *path);
int guarded_rmdir(const char *path);
FILE *guarded_fopen_write(const char *path);
SceUID guarded_open_screenshot(int index);             /* <launch dir>/shotNNN.bmp */

/* ------------------------------------------------------------------ testdata.c */
extern int g_data_created;
extern int g_data_create_err;
extern unsigned int g_create_big_us, g_create_many_us;
extern int g_deleted_files, g_deleted_dirs, g_delete_errors;
extern SceDevInf g_card;                 /* cluster size and free space                  */
extern int g_card_query_rc;

void many_file_path(char *out, int index);
int test_data_ready(void);
int create_test_data(void);
void delete_test_data(void);
void query_card(void);
unsigned int card_free_mib(void);
int write_pattern_file(const char *path, unsigned int size);

/* ------------------------------------------------------------------ tests_*.c */
void test_open(Row *row);
void test_open_in_big_dir(Row *row);
void test_getstat(Row *row);
void test_list_dir(Row *row);
void test_open_async(Row *row);
void test_mscache_probe(Row *row);
void test_seq_read(Row *row);
void test_seq_fread(Row *row);
void test_random_read(Row *row);
void test_seek_only(Row *row);
void test_random_fread(Row *row);
void test_async_read(Row *row);
void test_read_under_ge_load(Row *row);
void test_read_under_cpu_load(Row *row);
void test_write(Row *row);
void test_fwrite(Row *row);
void test_create_remove(Row *row);

extern int g_probe_window;               /* MC result in bytes, 0 = none, -1 = not run   */
unsigned int seq_run_bytes(unsigned int block);
unsigned int timed_seq_read(Row *row, SceUID fd, unsigned int start, unsigned int bytes,
                            unsigned int block, unsigned char *dst);

/* ------------------------------------------------------------------ ark.c */
extern char g_ark_report[1024];
extern char g_ark_mscache[48];
void read_ark_settings(void);

/* ------------------------------------------------------------------ report.c */
extern unsigned int g_total_ms;
extern int g_log_result;                 /* 1 = written, <0 = failed                     */
const char *row_status(const Row *row);
void write_log(void);

/* ------------------------------------------------------------------ screen.c */
extern int g_page;
void screen_init(void);
void screen_line(unsigned int color, const char *fmt, ...);
void screen_draw(const char *status);
void screen_status(int page, const char *fmt, ...);
const char *screen_last_status(void);
int save_screenshot(void);               /* returns the shot number, or <0 on error */

#define PAGE_COUNT 2
#define COLOR_WHITE  0xFFFFFFFFu
#define COLOR_GREY   0xFF808080u
#define COLOR_LIGHT  0xFFC0C0C0u
#define COLOR_YELLOW 0xFF00FFFFu
#define COLOR_RED    0xFF4040FFu

#endif
