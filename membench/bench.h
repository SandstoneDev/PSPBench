/*
 * bench.h - shared definitions for MEMBENCH.
 *
 * Module map (each .c file has its own header comment):
 *   main.c        entry point, bench thread, run order, buttons
 *   kernels.c     the copy / set / read / pointer-chase inner loops (C + VFPU asm)
 *   gpu.c         GE helpers: block transfer, sprite fill, the GE load carpets
 *   copytest.c    section 1+2: copy and memset methods x routes x sizes, verified
 *   memtests.c    section 3+4: streaming read bandwidth, dependent-load latency
 *   contention.c  section 5: CPU and GE running at the same time
 *   report.c      on-screen pages, the log file, BMP screenshots
 */
#ifndef MEMBENCH_BENCH_H
#define MEMBENCH_BENCH_H

#include <pspkernel.h>
#include <psptypes.h>

#define BUILD_NUM 3

/* ------------------------------------------------------------------ units */
#define KB 1024u
#define MB (1024u * 1024u)

/* ------------------------------------------------------------------ memory map
 * Every PSP address has a cached view and an uncached view; the uncached one
 * is the same address with bit 30 set. VRAM (2 MB of eDRAM) starts at 0x04000000.
 */
#define UNCACHED_BIT  0x40000000u
#define UNCACHED(p)   ((void *)((unsigned)(p) | UNCACHED_BIT))
#define VRAM_CACHED   0x04000000u
#define VRAM_UNCACHED 0x44000000u

/* Our use of the 2 MB of VRAM (offsets from the VRAM base). */
#define TEXT_FB_OFS   0x000000u   /* text screen we show: 8888, 512 x 272 = 0x88000 bytes */
#define GE_FB_OFS     0x088000u   /* GE load render target: 5650, 512 x 272 = 0x44000      */
#define GE_MESH_OFS   0x0CC000u   /* GE load vertices when they live in VRAM (< 208 KB)     */
#define VTEST_OFS     0x100000u   /* 1 MB area the copy/set/read tests may scribble on      */
#define VTEST_SIZE    0x100000u

#define SCR_W 480
#define SCR_H 272
#define BUF_W 512                 /* frame buffer stride in pixels */

#define RAM_BUF_SIZE (4 * MB)     /* each of the two main-RAM test buffers        */
#define RUN_BYTES    MB           /* a timed copy/set run moves at least this much */
#define RUNS  5                   /* timed runs per copy/set/read/latency cell     */
#define CRUNS 3                   /* runs per contention cell                      */

/* ------------------------------------------------------------------ copy / set methods */
enum Method {
	M_LIBC,    /* newlib memcpy/memset; VRAM through the uncached pointer            */
	M_LIBCV,   /* newlib; VRAM through the cached pointer + cache maintenance        */
	M_KERN,    /* sceKernelMemcpy/Memset; VRAM through the uncached pointer          */
	M_KERNV,   /* sceKernelMemcpy/Memset; VRAM cached + cache maintenance            */
	M_CDE,     /* word loop + CACHE Create-Dirty-Exclusive per destination line      */
	M_VFPU,    /* VFPU 16-byte loads/stores, cached destination                      */
	M_VFPWB,   /* VFPU stores through the VFPU write buffer to the uncached alias    */
	M_SWUNC,   /* CPU word stores to the uncached alias (CPU write buffer)           */
	M_DMAC,    /* sceDmacMemcpy                                                       */
	M_GE32,    /* GE block transfer, 32-bit pixels                                    */
	M_GE16,    /* GE block transfer, 16-bit pixels                                    */
	M_GEFIL,   /* GE sprite fill (memset into VRAM only)                              */
	NMETH
};
extern const char *const method_name[NMETH];   /* short names used on screen and in the log */
extern const char *const method_desc[NMETH];

enum MemKind { MEM_RAM = 0, MEM_VRAM = 1 };
enum TestKind { K_COPY, K_SET };

typedef struct {
	const char *id, *title;
	int kind;        /* K_COPY or K_SET                                        */
	int src_mem;     /* MEM_RAM / MEM_VRAM; -1 for memset                      */
	int dst_mem;
	int src_uncached;/* the CPU reads the RAM source through the uncached view */
	int hot;         /* repeat the op on the same L1-resident buffers          */
} Route;

#define NSIZES 7
extern const unsigned test_sizes[NSIZES];
extern const char *const size_name[NSIZES];
#define NROUTES 8
extern const Route routes[NROUTES];

enum CellStatus { ST_PENDING = 0, ST_OK, ST_BAD, ST_ERR, ST_NA };
typedef struct {
	unsigned char status;
	unsigned bad_words;                    /* wrong words after the verification run */
	unsigned bad_idx, bad_got, bad_expect; /* the first wrong word                   */
	float mbs[RUNS];
} CellResult;
extern CellResult copy_results[NROUTES][NMETH][NSIZES];

int  method_applies(const Route *r, int m);
int  best_method(int route, int size_idx);
void run_copy_tests(void);

/* ------------------------------------------------------------------ read bandwidth + latency */
enum ReadMethod { RD_LW_CACHED, RD_LW_UNCACHED, RD_LVQ_CACHED, RD_LVQ_UNCACHED, NREAD };
extern const char *const read_name[NREAD];
extern float read_results[NREAD][2][RUNS];    /* [method][MEM_RAM / MEM_VRAM][run], MB/s */

typedef struct {
	const char *id, *desc;
	int mem, uncached;
	unsigned bytes;
	int sequential;
} LatencyTest;
#define NLAT 9
#define CHASE_LOADS (1 << 17)
extern const LatencyTest latency_tests[NLAT];
extern float latency_results[NLAT][RUNS];     /* ns per dependent load */

void run_read_tests(void);
void run_latency_tests(void);

/* ------------------------------------------------------------------ GE loads + contention */
enum GeLoad { L_GEO_RAM, L_GEO_VRAM, L_FILL, NLOADS };
typedef struct {
	const char *id, *desc;
	int cell_px;      /* triangle-pair cell size: 2 = 2 px triangles, 16 = 128 px */
	int in_vram;      /* vertices in VRAM instead of RAM                          */
	unsigned char *verts;
	int strips, verts_per_strip, tris_per_pass, passes;
	unsigned bytes;
	float coverage;   /* % of the GE render target the load drew on               */
} GeLoadInfo;
extern GeLoadInfo ge_loads[NLOADS];

enum Hammer { H_BLOCK, H_SPIN, H_RAM_READ, H_RAM_COPY, H_RAM_SET, H_RAM_DMAC,
	H_R2V_LIBC, H_VRAM_READ, H_VRAM_WRITE, H_R2V_DMAC, NHAMMER };
extern const char *const hammer_name[NHAMMER];

enum GeEnd { END_NONE = 0, END_BLOCK, END_PEEK, END_FINISH_CB, END_TIMEOUT };
extern const char *const ge_end_name[];

typedef struct {
	unsigned char valid[CRUNS];
	unsigned char end[CRUNS];      /* which signal said "GE done" (GeEnd)          */
	int busy_peek[CRUNS];          /* last sceGeDrawSync(1) value while GE busy    */
	float cpu_mbs[CRUNS], ge_mtris[CRUNS];
	unsigned chunks[CRUNS];
} ContentionResult;
extern ContentionResult contention[NLOADS][NHAMMER];
extern float cpu_alone[NHAMMER][CRUNS];

void run_contention_tests(void);

/* ------------------------------------------------------------------ gpu.c */
extern volatile unsigned ge_finish_count;
void gpu_init(void);
void gpu_build_loads(void);
int  gpu_copy(void *dst, const void *src, unsigned n, int psm);
int  gpu_fill(unsigned vram_ofs, unsigned value, unsigned n);
void gpu_load_state(void);
void gpu_kick_load(int load, int passes);
float gpu_load_coverage(void);

/* ------------------------------------------------------------------ kernels.c */
void *sceKernelMemcpy(void *dst, const void *src, unsigned int n);  /* stubs: kstubs.S */
void *sceKernelMemset(void *dst, int c, unsigned int n);

void copy_cde(void *dst, const void *src, unsigned n);
void set_cde(void *dst, unsigned v, unsigned n);
void copy_to_uncached(volatile unsigned *dst, const unsigned *src, unsigned n);
void set_to_uncached(volatile unsigned *dst, unsigned v, unsigned n);
unsigned sum_words(const volatile unsigned *p, unsigned n);
void vfpu_copy(void *dst, const void *src, unsigned n);
void vfpu_copy_wb(void *dst, const void *src, unsigned n);
void vfpu_set(void *dst, unsigned v, unsigned n);
void vfpu_set_wb(void *dst, unsigned v, unsigned n);
void vfpu_read(const void *src, unsigned n);
unsigned chase_pointers(unsigned p, int loads);
unsigned cpu_loop_us(void);

/* ------------------------------------------------------------------ report.c */
#define NPAGES 7
void report_status(int page, const char *fmt, ...);
void report_show_page(int page);
void report_redraw(void);
int  report_page(void);
void report_write_log(void);
int  report_save_screenshot(void);

/* ------------------------------------------------------------------ shared state (main.c) */
extern unsigned char *ram_a, *ram_b;          /* 4 MB each, 64-byte aligned          */
extern unsigned char *mesh_geo, *mesh_fill;   /* GE load vertices in RAM             */
extern unsigned char *const vtest;            /* cached pointer to the VRAM test area */
extern volatile int g_exit;                   /* HOME pressed                        */
extern volatile unsigned g_sink;              /* keeps read loops from being removed */
extern int g_keep_clocks;                     /* R held at boot                      */
extern int g_done;                            /* all sections finished               */
extern unsigned g_loop_us[3];                 /* CPU loop: start / after copies / end */
extern float g_cpu_mhz;                       /* real CPU MHz, from g_loop_us[0]     */
extern int g_kern_copy_ok, g_kern_set_ok;
extern unsigned g_kern_copy_ret, g_kern_set_ret;
extern unsigned g_free_total, g_free_max;

static inline SceInt64 now_us(void) { return sceKernelGetSystemTimeWide(); }

/* Statistics over n runs. */
float max_f(const float *v, int n);
float min_f(const float *v, int n);
float median_f(const float *v, int n);

#endif
