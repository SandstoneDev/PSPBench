/*
 * GE-load sampler (user mode only) and the suite that validates it.
 *
 * There is no hardware counter for GE load, so the sampler estimates it. A thread with
 * a higher priority than the main thread wakes every g_sampler_period_us and asks the
 * GE driver for the state of the current list with sceGeDrawSync(1):
 *   0 done, 1 queued, 2 DRAWING (the GE is busy),
 *   3 STALLING (the GE waits for the CPU at the stall address), 4 paused.
 * While DRAWING it can also read sceGeGetCmd(VADDR): the vertex address of the last
 * VADDR command, which tells which mesh the GE is working on.
 * Both are user-mode sceGe_user calls, and the firmware enables the GE register clock
 * itself: no kernel code and no raw register reads. STALLING is reported only thanks
 * to the fix in stallfix.c.
 *
 * The validation compares the sampler with ground truth measured by timestamps:
 *   V0 idle for 300 ms                          truth 0% busy
 *   V1 test A, the GE saturated                 truth 100%
 *   V2 ~4 ms of GE work, then 4 ms of CPU spin  truth = timed GE time / elapsed time
 *   V3 one strip per draw, 60 us CPU spin       truth = draws x triangles / rate of B;
 *      between draws: the GE starves             run with raw and fixed stall addresses
 *   V4 two meshes in one list                   truth = timed share of each mesh alone
 *   V5 test B with the sampler off, then on     the throughput lost is the sampler's cost
 * V5 runs first, because it also measures the rate of test B that V2 and V3 need.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspge.h>
#include <pspgu.h>
#include <string.h>
#include "gebench.h"

#define GE_CMD_VADDR   0x01
#define NUM_GE_STATES  6        /* sceGeDrawSync(1) results 0..4, and 5 = error */
#define MESH_RANGES    2        /* V4 attributes samples to 2 meshes, plus "other" */

ValidationRow g_validation[NUM_VALIDATION_ROWS];
volatile unsigned g_sampler_period_us = 100;

/* Shared with the sampler thread. */
static volatile int s_active = 0, s_quit = 0, s_attribute = 0;
static volatile unsigned s_state_count[NUM_GE_STATES];
static volatile unsigned s_total;
static volatile unsigned s_mesh_count[MESH_RANGES + 1];   /* the last one = other */
static unsigned s_mesh_lo[MESH_RANGES], s_mesh_hi[MESH_RANGES];
static SceUID s_thread = -1;

static unsigned int __attribute__((aligned(16))) s_mix_list[16384];

/* ------------------------------------------------------------------ the sampler */

static int sampler_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	while (!s_quit) {
		if (s_active) {
			int st = sceGeDrawSync(1);
			unsigned state = (st >= 0 && st <= 4) ? (unsigned)st : 5u;
			s_state_count[state]++;
			if (s_attribute && st == 2) {
				unsigned v = sceGeGetCmd(GE_CMD_VADDR) & 0xFFFFFFu;   /* VADDR: low 24 bits */
				int m;
				for (m = 0; m < MESH_RANGES; ++m)
					if (v >= s_mesh_lo[m] && v < s_mesh_hi[m]) break;
				s_mesh_count[m]++;
			}
			s_total++;
		}
		sceKernelDelayThread(g_sampler_period_us);
	}
	return 0;
}

static int sampler_start_thread(void)
{
	if (s_thread >= 0) return 1;
	s_quit = 0;
	s_active = 0;
	/* Priority 0x11 is above the main thread (0x20), so it also samples while main spins. */
	s_thread = sceKernelCreateThread("gesampler", sampler_thread, 0x11, 0x1000, 0, 0);
	if (s_thread < 0) return 0;
	if (sceKernelStartThread(s_thread, 0, 0) < 0) {
		sceKernelDeleteThread(s_thread);
		s_thread = -1;
		return 0;
	}
	return 1;
}

static void sampler_stop_thread(void)
{
	if (s_thread < 0) return;
	s_active = 0;
	s_quit = 1;
	sceKernelWaitThreadEnd(s_thread, 0);
	sceKernelDeleteThread(s_thread);
	s_thread = -1;
}

static void sampler_reset(void)
{
	int i;
	s_active = 0;
	for (i = 0; i < NUM_GE_STATES; ++i) s_state_count[i] = 0;
	for (i = 0; i <= MESH_RANGES; ++i) s_mesh_count[i] = 0;
	s_total = 0;
}

/* Converts the sample counts into percentages in o. */
static void sampler_fill(ValidationRow *o, SceInt64 elapsed_us)
{
	unsigned n = s_total ? s_total : 1;
	unsigned attributed;
	o->samples = s_total;
	o->drawing = 100.0f * s_state_count[2] / n;
	o->stalling = 100.0f * s_state_count[3] / n;
	o->done = 100.0f * s_state_count[0] / n;
	o->queued = 100.0f * s_state_count[1] / n;
	o->elapsed_ms = (float)elapsed_us / 1000.0f;
	o->rate_khz = elapsed_us > 0 ? (float)s_total * 1000.0f / (float)elapsed_us : 0.0f;
	attributed = s_mesh_count[0] + s_mesh_count[1] + s_mesh_count[2];
	o->attr_m1 = attributed ? 100.0f * s_mesh_count[0] / attributed : -1.0f;
}

/* ------------------------------------------------------------------ helpers */

static void spin_us(unsigned us)
{
	SceInt64 t0 = sceKernelGetSystemTimeWide();
	while ((unsigned)(sceKernelGetSystemTimeWide() - t0) < us) { }
}

/* Applies test t's state, builds and bakes its carpet into r, and warms up once. */
static void prepare_and_warm_up(const Test *t, Result *r)
{
	memset(r, 0, sizeof(*r));
	prepare_test(t, r);
	apply_state(t, face_for(t));
	timed_run(1);
}

/* Bakes `reps` copies of one mesh into a CALL list, each preceded by a texture on/off. */
static void bake_mesh_into(unsigned int *list, int format, const unsigned char *verts, int strips,
	int verts_per_strip, int reps, int textured)
{
	int k, s;
	int stride = g_formats[format].stride;
	sceGuStart(GU_CALL, list);
	for (k = 0; k < reps; ++k) {
		if (textured) sceGuEnable(GU_TEXTURE_2D); else sceGuDisable(GU_TEXTURE_2D);
		for (s = 0; s < strips; ++s)
			sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[format].vtype, verts_per_strip, 0,
				verts + (unsigned)s * verts_per_strip * stride);
	}
	sceGuFinish();
}

/* ------------------------------------------------------------------ the checks */

/* V5: test B with the sampler off, then on. extra1 / extra2 = Mtri/s off / on;
 * extra1 is also the rate of B that V2 and V3 need. */
static void check_v5_perturbation(void)
{
	const Test *tB = &g_tests[TEST_B];
	ValidationRow *o = &g_validation[V_PERTURB];
	Result r;
	SceInt64 off_us, on_us, t0, elapsed;

	prepare_and_warm_up(tB, &r);
	apply_state(tB, face_for(tB));
	off_us = timed_run(r.passes);
	sampler_reset();
	apply_state(tB, face_for(tB));
	s_active = 1;
	t0 = sceKernelGetSystemTimeWide();
	on_us = timed_run(r.passes);
	elapsed = sceKernelGetSystemTimeWide() - t0;
	s_active = 0;
	o->id = "V5 perturb B";
	o->extra1 = (float)((double)r.tris_per_pass * r.passes / (double)off_us);
	o->extra2 = (float)((double)r.tris_per_pass * r.passes / (double)on_us);
	o->truth_busy = 100.0f;
	sampler_fill(o, elapsed);
}

/* V0: no GE work for 300 ms. */
static void check_v0_idle(void)
{
	ValidationRow *o = &g_validation[V_IDLE];
	SceInt64 t0, elapsed;
	sampler_reset();
	s_active = 1;
	t0 = sceKernelGetSystemTimeWide();
	sceKernelDelayThread(300000);
	elapsed = sceKernelGetSystemTimeWide() - t0;
	s_active = 0;
	o->id = "V0 idle";
	o->truth_busy = 0.0f;
	sampler_fill(o, elapsed);
}

/* V1: test A for a full run: the GE is busy the whole time. */
static void check_v1_saturated(void)
{
	const Test *tA = &g_tests[TEST_A];
	ValidationRow *o = &g_validation[V_SATURATED];
	Result r;
	SceInt64 t0, elapsed;

	prepare_and_warm_up(tA, &r);
	apply_state(tA, face_for(tA));
	sampler_reset();
	s_active = 1;
	t0 = sceKernelGetSystemTimeWide();
	timed_run(r.passes);
	elapsed = sceKernelGetSystemTimeWide() - t0;
	s_active = 0;
	o->id = "V1 saturated";
	o->truth_busy = 100.0f;
	sampler_fill(o, elapsed);
}

/*
 * V2: 50 times ~4 ms of test B, then a 4 ms CPU spin. b_rate (Mtri/s) sizes the GE part.
 * Leaves test B's carpet in VRAM and its geometry in rB, for V3.
 */
static void check_v2_duty(double b_rate, Result *rB)
{
	const Test *tB = &g_tests[TEST_B];
	ValidationRow *o = &g_validation[V_DUTY];
	SceInt64 t0, elapsed, ge_us = 0;
	int passes, k;

	memset(rB, 0, sizeof(*rB));
	prepare_test(tB, rB);
	apply_state(tB, face_for(tB));
	passes = (int)(4000.0 * b_rate / rB->tris_per_pass + 0.5);   /* ~4 ms */
	sampler_reset();
	s_active = 1;
	t0 = sceKernelGetSystemTimeWide();
	for (k = 0; k < 50; ++k) {
		ge_us += timed_run(passes > 0 ? passes : 1);
		spin_us(4000);
	}
	elapsed = sceKernelGetSystemTimeWide() - t0;
	s_active = 0;
	o->id = "V2 duty ~50%";
	o->truth_busy = 100.0f * (float)ge_us / (float)elapsed;
	sampler_fill(o, elapsed);
}

/*
 * V3: the GE starves. 2000 draws of one 240-triangle strip of test B's carpet (already
 * in VRAM, see V2), written straight into a GU_DIRECT list with a 60 us CPU spin after
 * each, so the GE keeps catching up with the CPU and waits at the stall address.
 * stall_fix = 0 uses libgu's raw stall addresses, 1 the 29-bit ones (stallfix.c).
 */
static void check_v3_starved(const Result *rB, double b_rate, int stall_fix)
{
	const Test *tB = &g_tests[TEST_B];
	const int draws = 2000;
	const int stride = g_formats[tB->format].stride;
	const unsigned char *verts = (const unsigned char *)(VRAM_UNCACHED + MESH_OFS);
	ValidationRow *o = &g_validation[stall_fix ? V_STARVED_FIX : V_STARVED_RAW];
	SceInt64 t0, elapsed;
	int k;

	g_stall_fix = stall_fix;
	apply_state(tB, face_for(tB));
	sampler_reset();
	s_active = 1;
	t0 = sceKernelGetSystemTimeWide();
	sceGuStart(GU_DIRECT, g_timed_list);
	for (k = 0; k < draws; ++k) {
		sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[tB->format].vtype, rB->verts_per_strip, 0,
			verts + (unsigned)(k % rB->strips) * rB->verts_per_strip * stride);
		spin_us(60);
	}
	sceGuFinish();
	sceGuSync(0, 0);
	elapsed = sceKernelGetSystemTimeWide() - t0;
	s_active = 0;
	o->id = stall_fix ? "V3 starved fix" : "V3 starved raw";
	/* truth: GE work = draws x triangles / rate of B */
	o->truth_busy = 100.0f * (float)((double)draws * (rB->verts_per_strip - 2) / b_rate) / (float)elapsed;
	sampler_fill(o, elapsed);
}

/*
 * V4: attribution. Mesh 1 = test B's s16 carpet, mesh 2 = test E's float36 textured
 * carpet, side by side in VRAM. One CALL list draws M1 three times, then M2 once, and is
 * run 20 times. The sampler sorts DRAWING samples by VADDR into the two address ranges.
 * Truth = the share of M1 in (time of M1 alone + time of M2 alone).
 */
static void check_v4_attribution(void)
{
	const Test *tE = &g_tests[TEST_E];
	ValidationRow *o = &g_validation[V_ATTRIBUTION];
	const int reps = 20;
	int strips1, vps1, strips2, vps2, k;
	unsigned char *m1 = (unsigned char *)(VRAM_UNCACHED + MESH_OFS);
	unsigned bytes1 = build_carpet(m1, FMT_S16, 2, &strips1, &vps1);
	unsigned ofs2 = (MESH_OFS + bytes1 + 15) & ~15u;
	unsigned char *m2 = (unsigned char *)(VRAM_UNCACHED + ofs2);
	unsigned bytes2 = build_carpet(m2, FMT_FLOAT36, 2, &strips2, &vps2);
	SceInt64 t_m1, t_m2, t_mix, t0;

	if (ofs2 + bytes2 > VRAM_END) {
		o->id = "V4 attrib (no VRAM)";
		return;
	}
	apply_state(tE, face_for(tE));      /* texture state for M2; M1 turns the texture off */

	bake_mesh_into(g_pass_list, FMT_S16, m1, strips1, vps1, 3, 0);   /* M1 alone */
	timed_run(1);
	t_m1 = timed_run(reps);
	bake_mesh_into(g_pass_list, FMT_FLOAT36, m2, strips2, vps2, 1, 1);   /* M2 alone */
	timed_run(1);
	t_m2 = timed_run(reps);

	/* The mixed list: M1 x3, then M2 x1. */
	sceGuStart(GU_CALL, s_mix_list);
	{
		int q, s;
		for (q = 0; q < 3; ++q) {
			sceGuDisable(GU_TEXTURE_2D);
			for (s = 0; s < strips1; ++s)
				sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_S16].vtype, vps1, 0,
					m1 + (unsigned)s * vps1 * g_formats[FMT_S16].stride);
		}
		sceGuEnable(GU_TEXTURE_2D);
		for (s = 0; s < strips2; ++s)
			sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_FLOAT36].vtype, vps2, 0,
				m2 + (unsigned)s * vps2 * g_formats[FMT_FLOAT36].stride);
	}
	sceGuFinish();

	s_mesh_lo[0] = MESH_OFS & 0xFFFFFF;  s_mesh_hi[0] = (MESH_OFS + bytes1) & 0xFFFFFF;
	s_mesh_lo[1] = ofs2 & 0xFFFFFF;      s_mesh_hi[1] = (ofs2 + bytes2) & 0xFFFFFF;
	s_attribute = 1;
	sampler_reset();
	s_active = 1;
	t0 = sceKernelGetSystemTimeWide();
	sceGuStart(GU_DIRECT, g_timed_list);
	for (k = 0; k < reps; ++k) sceGuCallList(s_mix_list);
	sceGuFinish();
	sceGuSync(0, 0);
	t_mix = sceKernelGetSystemTimeWide() - t0;
	s_active = 0;
	s_attribute = 0;
	o->id = "V4 attribution";
	o->truth_busy = 100.0f;
	o->truth_m1 = 100.0f * (float)t_m1 / (float)(t_m1 + t_m2);
	o->extra1 = (float)t_m1 / 1000.0f;
	o->extra2 = (float)t_m2 / 1000.0f;
	sampler_fill(o, t_mix);
}

/* ------------------------------------------------------------------ the suite */

void run_validation(void)
{
	Result rB;
	double b_rate;

	memset(g_validation, 0, sizeof(g_validation));
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenPrintf("GEBENCH build %d - GE SAMPLER VALIDATION\nrunning...\n", BUILD_NUM);

	set_clock(0);
	if (!sampler_start_thread()) {
		pspDebugScreenPrintf("sampler thread FAILED\n");
		return;
	}
	g_sampler_period_us = 100;
	s_attribute = 0;

	check_v5_perturbation();
	/* Rate of test B in Mtri/s; if V5 failed, the value measured on hardware (22.67). */
	b_rate = g_validation[V_PERTURB].extra1 > 0 ? g_validation[V_PERTURB].extra1 : 22.67;

	check_v0_idle();
	check_v1_saturated();
	check_v2_duty(b_rate, &rB);
	check_v3_starved(&rB, b_rate, 0);
	check_v3_starved(&rB, b_rate, 1);
	g_stall_fix = 1;
	check_v4_attribution();

	sampler_stop_thread();
}
