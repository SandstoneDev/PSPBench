/*
 * GEBENCH: shared declarations.
 *
 * GEBENCH measures the PSP Graphics Engine (GE) on real hardware. It has nine parts:
 *   1. the main throughput table (21 tests, how many triangles per second the GE draws);
 *   2. a GE-load sampler and the suite that validates it (V0-V5);
 *   3. a GE cost model (per-draw overhead, lights, skinning, morphing, state changes, Bezier);
 *   4. big scenes: fill rate with large textures, and a GTA-like frame;
 *   5. texture formats: palettes, binds, mipmap and LOD details, every texel format;
 *   6. port geometry: indices, sprites, alpha test, CPU cost per call, guard band;
 *   7. vertex formats: what s8 / s16 / f32 and each vertex component cost, and the s8/s16 precision;
 *   8. offload: transform, skinning, lighting and morphing done by the CPU, the VFPU or the GE, and
 *      rebuilding a mesh every frame against calling a prebuilt list;
 *   9. a BMP screenshot writer.
 *
 * Files:
 *   main.c        boot, buttons, menu loop
 *   throughput.c  the main test table and its run loop
 *   gestate.c     render state, baking a pass into a display list, the timed run
 *   probe.c       coverage probe and front-face calibration
 *   mesh.c        vertex formats and the triangle-strip "carpet" generators
 *   textures.c    the test textures and their palette
 *   clock.c       CPU/bus clock control and the CPU-loop clock check
 *   sampler.c     GE-load sampler and its validation suite
 *   costmodel.c   GE cost model
 *   bigscene.c    big scenes: large textures, mipmaps, texture switching, a GTA-like frame
 *   texformats.c  texture formats: palette switching, bind cost, mip cache, LOD, formats
 *   portgeom.c    port geometry: indexed vs plain, flush correctness, sprites, CPU cost per call
 *   vtxformats.c  vertex formats: position width, one component at a time, RAM, through mode, precision
 *   offload.c     offload: the same vertex work on the CPU (FPU), the VFPU and the GE; rebuild vs cache
 *   report.c      on-screen tables and the log file
 *   screen.c      showing frame buffers, the SQUARE view, screenshots
 *   stallfix.c    linker wraps for a firmware stall-address quirk
 *
 * Only numbers from a real PSP count. In PPSSPP the program runs, but its GE
 * timings come from the emulator's model.
 */
#ifndef GEBENCH_H
#define GEBENCH_H

#include <pspkernel.h>

#define BUILD_NUM 12                /* written into every log block; bump it when the source changes */
#define LOG_FILE  "gebench_log.txt" /* next to the EBOOT; every run appends a block */

/* ------------------------------------------------------------------ screen */
#define SCR_W 480
#define SCR_H 272
#define BUF_W 512                   /* frame buffer stride, in pixels */

/* ------------------------------------------------------------------ VRAM map
 * Offsets from the start of VRAM (2 MB). The GE takes the offsets of its draw and
 * depth buffers; the CPU and texture pointers use VRAM_UNCACHED + offset. */
#define VRAM_UNCACHED  0x44000000u
#define RENDER_FB_OFS  0x000000u    /* render target of the tests (5650 or 8888) */
#define TEXT_FB_OFS    0x088000u    /* text screen (8888), drawn by the CPU only */
#define DEPTH_OFS      0x110000u    /* 16-bit depth buffer */
#define SMALL_TEX_OFS  0x154000u    /* 32x32 T8 texture, 1 KB */
#define CLUT_OFS       0x154400u    /* 256-entry 8888 palette, 1 KB */
#define MESH_OFS       0x155000u    /* vertex (+ index) data, up to the big texture;
                                       the big-scene suite uses MESH_OFS..VRAM_END as its texture pool */
#define BIG_TEX_OFS    0x1F0000u    /* 256x256 T8 swizzled texture, 64 KB */
#define VRAM_END       0x200000u

/* ------------------------------------------------------------------ vertex formats */
enum {
	FMT_S16,        /* s16 x,y,z                                      6 bytes */
	FMT_UV8_S16,    /* u8 u,v + s16 x,y,z                             8 bytes */
	FMT_SPP10,      /* u8 u,v + 5551 colour + s16 x,y,z              10 bytes */
	FMT_FLOAT36     /* float u,v + 8888 colour + float normal + xyz  36 bytes */
};

typedef struct {
	int stride;             /* bytes per vertex */
	int vtype;              /* GU_* vertex type flags for sceGuDrawArray */
	const char *name;       /* written to the log "format" column */
} VertexFormat;

extern const VertexFormat g_formats[];

/* ------------------------------------------------------------------ main test table */
enum {
	TEX_NONE,
	TEX_SMALL_VRAM,         /* 32x32 T8 in VRAM: fits the GE's 8 KB texture cache */
	TEX_BIG_VRAM,           /* 256x256 T8 (64 KB) in VRAM: misses the cache */
	TEX_BIG_RAM             /* the same 256x256 texture, in main RAM */
};

typedef struct {
	const char *id;
	const char *desc;
	int format;             /* FMT_* */
	int cell;               /* cell size in px; a cell is 2 triangles of cell*cell/2 px each */
	int texture;            /* TEX_* */
	int light;              /* one GE directional light (needs normals: FMT_FLOAT36 only) */
	int fb_8888;            /* 8888 render target instead of 5650 */
	int depth;              /* depth test + depth write */
	int all_culled;         /* front face flipped: every triangle is back-facing and culled */
	int verts_in_ram;       /* vertices in main RAM instead of VRAM */
	int indexed;            /* drawn through a u16 index array */
	int slow_clock;         /* 222/222/111 MHz instead of 333/333/166 */
} Test;

#define RUNS 3                      /* timed runs per test */
#define TRI_TARGET_PASS 15360       /* triangles in one baked pass */
#define TRI_TARGET_RUN  12000000    /* triangles per timed run: ~0.35 s at 35M/s */

typedef struct {
	int strips, verts_per_strip, tris_per_pass, passes;
	unsigned int bytes;             /* vertex (+ index) bytes of one pass */
	double mtris[RUNS];             /* million triangles per second, per run */
	double ms[RUNS];                /* duration of each run */
	float coverage;                 /* % of the screen drawn, from the coverage probe */
	int cpu_mhz, bus_mhz;           /* what the firmware REPORTS (blind to a CFW PLL overclock) */
	unsigned int cpu_loop_us;       /* measured CPU-loop time: the real clock indicator */
} Result;

/* Indexes of tests that other suites reuse. They must match the order of g_tests. */
enum { TEST_A = 0, TEST_B = 1, TEST_C = 3, TEST_E = 6 };

extern const Test g_tests[];
extern const int g_num_tests;
extern Result g_results[];

/* throughput.c */
void prepare_test(const Test *t, Result *r);
void run_throughput(void);
double best_of(const Result *r);
double median_of(const Result *r);

/* ------------------------------------------------------------------ main.c */
extern volatile int g_exit;         /* set by the HOME-menu exit callback */

/* ------------------------------------------------------------------ gestate.c */
extern unsigned int g_setup_list[];     /* GU_DIRECT list for state changes */
extern unsigned int g_timed_list[];     /* GU_DIRECT list of the timed section */
extern unsigned int g_pass_list[];      /* GU_CALL list: one baked pass */
void apply_state(const Test *t, int front_face);
void bake_pass(int format, const unsigned char *verts, const unsigned short *indices, int strips, int verts_per_strip);
SceInt64 timed_run(int passes);
SceInt64 timed_run_list(const void *list, int passes);

/* ------------------------------------------------------------------ probe.c */
extern int g_visible_face;          /* GU_CCW or GU_CW: the winding that is drawn with culling on */
extern int g_probe_blind;           /* 1 = the probe sees no pixels for either winding (emulator) */
extern float g_cov_ccw, g_cov_cw;
float coverage(int fb_8888);
void calibrate_face(void);
int face_for(const Test *t);

/* ------------------------------------------------------------------ mesh.c */
extern unsigned char *g_ram_mesh;   /* main-RAM vertex area, allocated at boot */
typedef void (*VertexWriter)(unsigned char *v, float px, float py, int col, int strip, int bottom);
short screen_x_to_s16(float px);
short screen_y_to_s16(float py);
float screen_x_to_float(float px);
float screen_y_to_float(float py);
unsigned int build_carpet(unsigned char *dst, int format, int cell, int *out_strips, int *out_verts_per_strip);
void write_format_vertex(unsigned char *p, int format, float px, float py, int col, int strip, int bottom);
unsigned int build_custom_carpet(unsigned char *dst, int stride, VertexWriter write_vertex, int cell,
	int max_cols, int *out_strips, int *out_verts_per_strip);
#define UV_VERTEX_BYTES 16          /* float u,v + s16 x,y,z + 2 pad bytes (the GE pads to 4) */
unsigned int build_uv_grid(unsigned char *dst, int x0, int y0, int width, int height, int cell,
	float texels_per_px, int tex_size, int vertical, int *out_strips, int *out_verts_per_strip);

/* ------------------------------------------------------------------ textures.c */
extern unsigned char *g_ram_big_texture;   /* main-RAM copy of the 256x256 texture, allocated at boot */
void make_small_texture(void);
void make_big_texture(void);
unsigned int texture_bytes(int psm, int width, int height);
void fill_texture(unsigned char *dst, int psm, int width, int height, int swizzled, int seed);

/* ------------------------------------------------------------------ clock.c */
extern int g_keep_clocks;           /* 1 = R held at boot: never touch the clocks (overclock runs) */
extern unsigned int g_boot_loop_us; /* CPU-loop time measured at boot */
unsigned int cpu_loop_us(void);
void set_clock(int slow);

/* ------------------------------------------------------------------ sampler.c */
typedef struct {
	const char *id;
	float truth_busy;           /* ground-truth GE busy time, % */
	float drawing, stalling, done, queued;  /* sampler states, % of all samples */
	float attr_m1;              /* V4: % of DRAWING samples attributed to mesh 1 (-1 = none) */
	float truth_m1;             /* V4: ground-truth share of mesh 1, % */
	unsigned samples;
	float rate_khz;             /* samples per millisecond */
	float elapsed_ms;
	float extra1, extra2;       /* V4: ms of mesh 1 / mesh 2 alone; V5: Mtri/s sampler off / on */
} ValidationRow;

enum {
	V_IDLE, V_SATURATED, V_DUTY, V_STARVED_RAW, V_STARVED_FIX, V_ATTRIBUTION, V_PERTURB,
	NUM_VALIDATION_ROWS
};

extern ValidationRow g_validation[NUM_VALIDATION_ROWS];
extern volatile unsigned g_sampler_period_us;
void run_validation(void);

/* ------------------------------------------------------------------ costmodel.c */
typedef struct {
	const char *id;
	const char *desc;
	double mtris;               /* triangles per microsecond = million triangles per second */
	double cost;                /* derived cost, in `unit` */
	const char *unit;
	int tris_per_pass, draws_per_pass;
} CostRow;

#define MAX_COST_ROWS 32
extern CostRow g_cost[MAX_COST_ROWS];
extern int g_num_cost_rows;
void run_cost_model(void);

/* ------------------------------------------------------------------ bigscene.c */
enum { BIG_LAYERS, BIG_SWITCH, BIG_FRAME };

typedef struct {
	const char *id;
	const char *desc;
	int kind;               /* BIG_LAYERS: K full layers; BIG_SWITCH: texture switching; BIG_FRAME: GTA-like frame */
	int texture;            /* which test texture (BT_* in bigscene.c) */
	int cell;               /* cell size in px; triangles are cell*cell/2 px: 8 -> 32, 16 -> 128, 32 -> 512, 64 -> 2048 */
	int span;               /* texels per pixel along each axis: 1 = 1:1, 8 = 8x minified */
	int nearest;            /* 1 = nearest filtering, 0 = bilinear */
	int mipmaps;              /* 1 = full mip chain, automatic level selection */
	int in_vram;            /* texture(s) in VRAM instead of main RAM */
	int blend;              /* 50% blending (fixed factors) */
	int depth;              /* depth test + depth write, depth cleared once per run */
	int fog;
	int fb_8888;            /* 8888 render target instead of 5650 */
	int switch_textures;    /* BIG_SWITCH: 0 = bound once, 1 = the same one rebound every draw, N = N textures in turn */
} BigTest;

typedef struct {
	const char *skip_reason;    /* not NULL = the test did not run (no memory) */
	int passes, layers_per_pass, draws_per_pass, tris_per_pass;
	double px_per_pass;         /* pixels drawn per pass (bigscene.c explains how they are counted) */
	float coverage;             /* % of the screen drawn, from the coverage probe */
	float coverage_expected;    /* what it should be if every triangle was drawn */
	double ms[RUNS], mtris[RUNS], mpix[RUNS];
} BigResult;

extern const BigTest g_big_tests[];
extern const int g_num_big_tests;
extern BigResult g_big_results[];
extern unsigned g_big_vram_peak;        /* most bytes of the VRAM texture pool in use at once */
extern int g_big_vram_overflow;         /* 1 = a test needed more VRAM than the pool has */
extern unsigned g_big_list_peak;       /* biggest baked CALL list, bytes (the list holds 256 KB) */
extern int g_big_gta_vram_textures;     /* how many of the GTA-like frame's textures fitted in VRAM (GTAvram) */
void run_big_scenes(void);
const char *big_texture_label(const BigTest *t);
const char *big_texture_place(const BigTest *t);
double big_best(const double *v);
double big_median(const double *v);

/* Shared by bigscene.c and texformats.c: the layer rectangle, the measurement, the VRAM pool. */
#define BIG_AREA_X  16              /* the layer rectangle: 448x256 px, centred on the screen; */
#define BIG_AREA_Y  8               /* 448x256 divides evenly by every cell size used (8..64 px) */
#define BIG_AREA_W  448
#define BIG_AREA_H  256
#define BIG_AREA_COVERAGE (100.0f * BIG_AREA_W * BIG_AREA_H / (SCR_W * SCR_H))   /* 87.8% of the screen */
typedef void (*BigDrawHook)(int draw, const void *ctx);
typedef void (*BigStateFn)(const void *test, const unsigned char *tex);
void big_base_state(int fb_8888, int depth);
const char *big_bake_grid(int cell, int span, int tex_size, int vertical, int layers,
	BigDrawHook before_draw, const void *ctx, BigResult *r);
void big_measure(BigResult *r, BigStateFn apply, const void *test, const unsigned char *tex, int fb_8888,
	int count_covered);
void big_measure_ex(BigResult *r, BigStateFn apply, const void *test, const unsigned char *tex, int fb_8888,
	int count_covered, int show_frames);
void big_list_begin(void);
const char *big_list_end(void);
SceInt64 big_run_list(int passes);
void big_pool_reset(void);
const unsigned char *big_pool_copy(const unsigned char *src, unsigned bytes);

/* ------------------------------------------------------------------ texformats.c */
typedef struct {
	const char *id;
	const char *desc;
	const char *variant;    /* what this row changes, for the log */
	int layout;             /* TL_LAYER: the FT8 setup; TL_SWITCH: the X layout (32 triangles per draw) */
	int texture;            /* which test texture (TX_* in texformats.c) */
	int first_level;        /* bind the texture from this mip level on (D2cpu binds level 1 as level 0) */
	int levels;             /* mip levels bound, 0 = 1; MXL = levels - 1 */
	int span;               /* texels per pixel, 0 = 1 */
	int filter;             /* FILTER_* in texformats.c; 0 = bilinear (with mip-nearest if levels > 1) */
	int lod_mode;           /* GU_TEXTURE_AUTO (0), GU_TEXTURE_CONST or GU_TEXTURE_SLOPE */
	float lod_bias;         /* levels; auto and const modes */
	float lod_slope;        /* slope mode */
	int clut;               /* CLUT_* in texformats.c: which palette, where */
	int per_draw;           /* PER_DRAW_* in texformats.c: what the list does before every draw */
	int in_vram;            /* texture in VRAM instead of main RAM */
	int dxt_ext;            /* DXT: set the EXT bit (bit 8 of the texture format) */
	int blend, depth;
	int tex_func;           /* TEXFUNC_* in texformats.c; 0 = MODULATE, RGB */
	int may_be_stale;       /* the image may be wrong by design (no texture flush): logged as such */
} TexTest;

enum { TL_LAYER, TL_SWITCH };

extern const TexTest g_tex_tests[];
extern const int g_num_tex_tests;
extern BigResult g_tex_results[];
void run_tex_formats(void);
const char *tex_texture_label(const TexTest *t);
const char *tex_texture_place(const TexTest *t);
const char *tex_filter_label(const TexTest *t);

/* ------------------------------------------------------------------ portgeom.c */
typedef struct {
	const char *id;
	const char *desc;
	const char *variant;    /* what this row changes, for the log */
	int group;              /* PG_* below */
	int kind;               /* the group's variant: IX_*, SP_*, CPU_*, GD_*, FL_* in portgeom.c */
	int format;             /* index rows: FMT_S16 or FMT_SPP10 */
	int cell;               /* triangle cell / rect size in px */
	int in_vram;            /* index rows: vertices and indices in VRAM */
	int through;            /* sprite rows: GU_TRANSFORM_2D (screen coordinates) instead of 3D */
	int alpha_test, blend, depth, fog, fb_8888, stencil;
	int light_count, light_type, weights, morphs;   /* cost rows with vertices in RAM */
	int flush;              /* flush rows: TFLUSH after the texture switch */
	int may_be_stale;
} PortTest;

enum { PG_INDEX, PG_FLUSH, PG_SPRITE, PG_ALPHA, PG_CPU, PG_COST, PG_GUARD, PG_FILL };

typedef struct {
	BigResult r;                /* the timed rows, as the big scenes */
	int verts_per_pass;         /* vertices the GE processes per pass: indices for indexed draws */
	int unique_verts_per_pass;  /* distinct vertices in memory */
	int rects_per_pass;         /* sprite rows */
	int calls;                  /* CPU rows: calls timed per run */
	double cpu_us[RUNS];        /* CPU rows: microseconds per call */
	double derived;             /* the row's own figure, in derived_unit */
	const char *derived_unit;
	int mismatch_px;            /* flush rows: pixels that differ from the reference drawn with TFLUSH */
	int ab_diff_px;             /* flush rows: pixels where texture A and B images differ (test sensitivity) */
	const char *verdict;        /* flush rows: "correct", "stale" or "inconclusive" */
} PortResult;

#define PORT_ROWS_PER_PAGE 56
extern const PortTest g_port_tests[];
extern const int g_num_port_tests;
extern PortResult g_port_results[];
void run_port_geometry(void);
const char *port_texture_label(const PortTest *t);
const char *port_texture_place(const PortTest *t);

/* ------------------------------------------------------------------ vtxformats.c */
typedef struct {
	const char *id;
	const char *desc;
	const char *variant;    /* what this row changes, for the log */
	int group;              /* VG_* below */
	int vtype;              /* GU_* vertex type, GU_TRANSFORM_3D or GU_TRANSFORM_2D included */
	int all_culled;         /* front face flipped: every triangle back-facing (geometry only, as row A) */
	int in_ram;             /* vertices in main RAM instead of VRAM */
	int textured;           /* the T4 32x32 texture (512 bytes, resident in the texture cache) */
	int sprites;            /* through-mode rows: GU_SPRITES 2x2 px instead of 2 px triangle strips */
} VtxTest;

enum { VG_POS, VG_COMPONENT, VG_TEXTURED, VG_2D };

typedef struct {
	int stride;             /* bytes per vertex, as the GE steps through the array */
	int weights;            /* skinning weights per vertex (0 = none) */
	int weight_ofs, uv_ofs, color_ofs, normal_ofs, pos_ofs;   /* byte offsets; -1 = absent */
} VtxLayout;

typedef struct {
	BigResult r;                /* the timed rows, as the big scenes */
	int stride;                 /* bytes per vertex (vtx_layout) */
	int verts_per_pass;         /* vertices the GE reads per pass */
	double mverts, mbytes;      /* best run: million vertices/s, MB/s of vertex data read */
	int drawn_px;               /* pixels drawn in the last frame (full count, not sampled) */
	int reference_px;           /* pixels of the reference carpet (s16, 3D or through mode) */
	int mask_mismatch_px;       /* pixels drawn here but not in the reference, or the other way round */
	const char *verdict;        /* "ok", "mask differs", "pixels drawn", "probe blind", "skipped" */
} VtxResult;

typedef struct {
	const char *object;
	double size_m;              /* object size: sphere diameter, or the width of the two terrain tiles */
	int verts;
	double step_mm[2];          /* s8, s16: quantization step along the largest axis of the box */
	double max_mm[3], mean_mm[3];   /* s8, s16, f32: position error |exact - stored| */
} PrecisionRow;

#define NUM_PRECISION_ROWS 4
typedef struct {
	PrecisionRow rows[NUM_PRECISION_ROWS];
	int crack_px[3];            /* s8, s16, f32: clear-colour pixels where the f32 panel shows terrain */
	int panel_px;               /* terrain pixels of the f32 panel */
	int valid;
} PrecisionResult;

#define VTX_ROWS_PER_PAGE 56
extern const VtxTest g_vtx_tests[];
extern const int g_num_vtx_tests;
extern VtxResult g_vtx_results[];
extern PrecisionResult g_vtx_precision;
void vtx_layout(int vtype, VtxLayout *l);
void run_vtx_formats(void);
int vtx_pages(void);                /* table pages + the precision page */
void show_vtx_page(int page);
const char *vtx_texture_label(const VtxTest *t);

/* ------------------------------------------------------------------ offload.c */
enum { OW_TRANSFORM, OW_SKIN, OW_LIGHT, OW_MORPH, OW_CHARACTER, OW_REBUILD };   /* workloads */
enum { OM_CPU, OM_VFPU, OM_GE, OM_REBUILD, OM_CACHED };                         /* methods */

typedef struct {
	const char *id;
	const char *desc;       /* workload and method, as on screen */
	const char *variant;    /* the workload, for the log */
	int workload;           /* OW_* */
	int method;             /* OM_* */
	int count;              /* bones (skin, character), point lights (light), targets (morph), vertices per mesh (rebuild) */
} OffTest;

typedef struct {
	BigResult r;                /* the GE timing, as the big scenes (vertex rows) */
	int verts;                  /* vertices per frame (vertex rows), per mesh (rebuild rows) */
	int meshes;                 /* rebuild rows: meshes per frame */
	int draws;                  /* draws per frame */
	int vtype_in, stride_in;    /* the source vertices */
	int vtype_out, stride_out;  /* what the GE draws: the source (GE rows) or the CPU's through-mode output */
	int frames;                 /* frames per timed CPU run */
	double cpu_us[RUNS];        /* CPU us per 1000 vertices (rebuild rows: per mesh), per run */
	double vertex_us[RUNS], wb_us[RUNS], list_us[RUNS];   /* its parts: vertex math, cache writeback, command list */
	double ge_us[RUNS];         /* GE us per 1000 vertices, per run */
	double cpu, ge, total;      /* medians; total = cpu + ge */
	double freed;               /* CPU of the scalar row - CPU of this row (rebuild rows: rebuild - call list, per mesh) */
	double ratio;               /* rebuild rows: rebuild CPU / call-list CPU */
	double vfpu_err_px;         /* VFPU rows: largest |VFPU - scalar| of x, y, pixels */
	int vfpu_err_colour;        /* VFPU rows: largest colour byte difference */
	int drawn_px, reference_px, mask_mismatch_px, colour_diff_px;
	const char *verdict;        /* "ok", "mask differs", "vfpu differs", "data differs", "probe blind", "skipped" */
} OffResult;

extern const OffTest g_off_tests[];
extern const int g_num_off_tests;
extern OffResult g_off_results[];
void run_offload(void);
int off_page_of(int i);             /* 0 or 1 */
const char *off_method_name(int method);

/* costmodel.c: vertex writers shared with portgeom.c */
void cost_set_vertex_count(int n);
void write_pos_s16(unsigned char *v, float px, float py, int col, int strip, int bottom);
void write_normal8_pos(unsigned char *v, float px, float py, int col, int strip, int bottom);
void write_skinned(unsigned char *v, float px, float py, int col, int strip, int bottom);
void write_morphed(unsigned char *v, float px, float py, int col, int strip, int bottom);
int skin_pos_offset(int weights);

/* ------------------------------------------------------------------ report.c */
void print_main_table(int rows_done, const char *status);
void write_main_log(void);
void print_validation(void);
void write_validation_log(void);
void print_cost_model(void);
void write_cost_log(void);
void print_big_scenes(int rows_done, const char *status);
void write_big_log(void);
void print_tex_formats(int rows_done, const char *status);
void write_tex_log(void);
void print_port_geometry(int rows_done, const char *status, int page);
void write_port_log(void);
void print_vtx_formats(int rows_done, const char *status, int page);
void print_vtx_precision(int page);
void write_vtx_log(void);
void print_offload(int rows_done, const char *status, int page);
void write_off_log(void);

/* ------------------------------------------------------------------ screen.c */
void show_text_screen(void);
void show_render_target(int fb_8888, int frames);
void view_test_b(void);
void screenshot_text_screen(void);

/* ------------------------------------------------------------------ stallfix.c */
extern volatile int g_stall_fix;    /* 1 = pass 29-bit stall addresses to the firmware */

#endif
