/*
 * contention.c - section 5: the CPU and the GE using memory at the same time.
 *
 * One run measures both directions at once:
 *  1. Start a GE load (about 250 ms of drawing) and return immediately.
 *  2. The CPU runs a "hammer" (a memory loop) in 16 KB chunks, checking
 *     between chunks whether the GE is done.
 *  3. CPU MB/s during the overlap vs the same hammer alone -> how much the
 *     GE slows the CPU. GE triangles/s vs the load alone -> how much the
 *     CPU slows the GE.
 *
 * "GE done" has two independent detectors, because PPSSPP's
 * sceGeDrawSync(1) never reports 0 in some setups: the peek returning 0
 * (on hardware: 2 while drawing, 0 when done), or the FINISH callback
 * counter moving. The log records which one fired in every run.
 */
#include "bench.h"
#include <string.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspdmac.h>
#include <psputils.h>

#define CHUNK (16 * KB)
#define GE_TARGET_US 250000      /* aim for a quarter second of GE work per run */
#define GE_TIMEOUT_US 5000000

const char *const hammer_name[NHAMMER] = {
	"none (block)", "spin in L1", "RAM rd lw", "RAM cpy kern", "RAM set kern",
	"RAM cpy dmac", "R->V libc unc", "VRAM rd unc", "VRAM wr unc", "R->V dmac" };
const char *const ge_end_name[] = { "none", "block", "peek", "fincb", "timeout" };

ContentionResult contention[NLOADS][NHAMMER];
float cpu_alone[NHAMMER][CRUNS];

static unsigned chunk_offset;    /* hammers walk a 1 MB span, 16 KB at a time */

/* One chunk of CPU memory work. Returns the bytes it moved (0 for spin).
 * VRAM hammers use only the VRAM test area: never the GE's buffers. */
static unsigned hammer_chunk(int h)
{
	unsigned off = chunk_offset;
	unsigned char *ram_src = ram_a + off, *ram_dst = ram_b + off, *vram = vtest + off;
	chunk_offset = (chunk_offset + CHUNK) % MB;

	switch (h) {
	case H_SPIN: {               /* no memory traffic: the cost of polling alone */
		int n = 256;
		__asm__ volatile(".set push\n\t.set noreorder\n"
			"1:\taddiu %0, %0, -1\n\tbnez %0, 1b\n\tnop\n\t.set pop\n" : "+r"(n));
		return 0; }
	case H_RAM_READ:
		g_sink += sum_words((const volatile unsigned *)ram_src, CHUNK);
		return CHUNK;
	case H_RAM_COPY:
		if (g_kern_copy_ok) sceKernelMemcpy(ram_dst, ram_src, CHUNK);
		else memcpy(ram_dst, ram_src, CHUNK);
		return CHUNK;
	case H_RAM_SET:
		if (g_kern_set_ok) sceKernelMemset(ram_dst, 0, CHUNK);
		else memset(ram_dst, 0, CHUNK);
		return CHUNK;
	case H_RAM_DMAC:
		sceKernelDcacheWritebackRange(ram_src, CHUNK);
		sceKernelDcacheInvalidateRange(ram_dst, CHUNK);
		sceDmacMemcpy(ram_dst, ram_src, CHUNK);
		return CHUNK;
	case H_R2V_LIBC:
		memcpy(UNCACHED(vram), ram_src, CHUNK);
		return CHUNK;
	case H_VRAM_READ:
		g_sink += sum_words((const volatile unsigned *)UNCACHED(vram), CHUNK);
		return CHUNK;
	case H_VRAM_WRITE:
		set_to_uncached((volatile unsigned *)UNCACHED(vram), 0x12345678u, CHUNK);
		return CHUNK;
	case H_R2V_DMAC:
		sceKernelDcacheWritebackRange(ram_src, CHUNK);
		sceKernelDcacheInvalidateRange(vram, CHUNK);
		sceDmacMemcpy(vram, ram_src, CHUNK);
		return CHUNK;
	}
	return 0;
}

/* The hammer alone for 150 ms. It makes the same sceGeDrawSync(1) call per
 * chunk as under GE load, so both sides carry the same overhead. */
static float hammer_alone(int h)
{
	unsigned bytes = 0;
	SceInt64 t0, t;
	chunk_offset = 0;
	sceKernelDcacheWritebackInvalidateAll();
	t0 = now_us();
	do {
		bytes += hammer_chunk(h);
		(void)sceGeDrawSync(1);
		t = now_us();
	} while (t - t0 < 150000 && !g_exit);
	return (float)bytes / (float)(t - t0);
}

/* One overlapped run of GE load `load` and hammer `h`. Returns 1 if valid. */
static int overlapped_run(int load, int h, int passes, ContentionResult *res, int k)
{
	SceInt64 t_start, t_cpu0, t_cpu_last, t_end;
	unsigned bytes = 0, chunks = 0, finish0;
	int timed_out = 0;

	gpu_load_state();
	sceKernelDcacheWritebackInvalidateAll();
	sceKernelDelayThread(2000);        /* let the state list's FINISH callback land first */
	finish0 = ge_finish_count;
	chunk_offset = 0;
	res->end[k] = END_NONE;
	res->busy_peek[k] = 0;

	t_start = now_us();
	gpu_kick_load(load, passes);
	t_cpu0 = t_cpu_last = now_us();
	if (h == H_BLOCK) {
		sceGuSync(0, 0);
		res->end[k] = END_BLOCK;
	} else {
		for (;;) {
			int state = sceGeDrawSync(1);
			if (state == 0) { res->end[k] = END_PEEK; break; }
			if (ge_finish_count != finish0) { res->end[k] = END_FINISH_CB; break; }
			res->busy_peek[k] = state;
			if (g_exit || now_us() - t_start > GE_TIMEOUT_US) { res->end[k] = END_TIMEOUT; timed_out = 1; break; }
			bytes += hammer_chunk(h);
			++chunks;
			t_cpu_last = now_us();
		}
	}
	t_end = now_us();
	sceGuSync(0, 0);

	res->ge_mtris[k] = t_end > t_start
		? (float)ge_loads[load].tris_per_pass * (float)passes / (float)(t_end - t_start) : 0.0f;
	res->cpu_mbs[k] = (chunks && t_cpu_last > t_cpu0) ? (float)bytes / (float)(t_cpu_last - t_cpu0) : 0.0f;
	res->chunks[k] = chunks;

	if (timed_out || t_end - t_start < 10000) return 0;   /* too short to mean anything */
	if (h != H_BLOCK && chunks < 8) return 0;              /* GE ended before the CPU got going */
	return 1;
}

/* Runs a few passes alone to size the load for GE_TARGET_US, and records
 * the coverage probe that proves the GE really drew. */
static void calibrate_load(int load)
{
	GeLoadInfo *g = &ge_loads[load];
	int probe_passes = (load == L_FILL) ? 8 : 64;
	SceInt64 t0, dt;

	gpu_load_state();
	t0 = now_us();
	gpu_kick_load(load, probe_passes);
	sceGuSync(0, 0);
	dt = now_us() - t0;
	g->coverage = gpu_load_coverage();
	g->passes = dt > 0 ? (int)((SceInt64)probe_passes * GE_TARGET_US / dt) : probe_passes;
	if (g->passes < 1) g->passes = 1;
	if (g->passes > 6000) g->passes = 6000;      /* load_list capacity */
}

void run_contention_tests(void)
{
	int load, h, k;
	for (h = H_RAM_READ; h < NHAMMER && !g_exit; ++h) {
		report_status(5, "running cpu alone %s", hammer_name[h]);
		for (k = 0; k < CRUNS; ++k) cpu_alone[h][k] = hammer_alone(h);
	}
	for (load = 0; load < NLOADS && !g_exit; ++load) {
		int page = (load == L_FILL) ? 6 : 5;
		report_status(page, "calibrating GE load %s", ge_loads[load].id);
		calibrate_load(load);
		for (h = 0; h < NHAMMER && !g_exit; ++h) {
			ContentionResult *res = &contention[load][h];
			report_status(page, "running GE %s + cpu %s", ge_loads[load].id, hammer_name[h]);
			for (k = 0; k < CRUNS && !g_exit; ++k)
				res->valid[k] = (unsigned char)overlapped_run(load, h, ge_loads[load].passes, res, k);
		}
	}
}
