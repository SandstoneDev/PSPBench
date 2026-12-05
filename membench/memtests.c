/*
 * memtests.c - sections 3 and 4.
 *
 * Read bandwidth: one 1 MB sweep with lw (CPU, 4 bytes) or lv.q (VFPU,
 * 16 bytes), through the cached or the uncached view, from RAM and VRAM.
 *
 * Latency: a pointer chase. The region is cut into 64-byte lines (one
 * D-cache line each), and the lines are linked into ONE random cycle, so
 * every load depends on the previous one and lands on a line the hardware
 * could not predict. Time per load = memory latency (+ ~0.4 cycles of loop).
 */
#include "bench.h"
#include <psputils.h>

const char *const read_name[NREAD] = { "lw cached", "lw uncached", "lv.q cached", "lv.q uncached" };
float read_results[NREAD][2][RUNS];

const LatencyTest latency_tests[NLAT] = {
	{ "R4K",   "RAM cached 4KB random (in L1)",        MEM_RAM,  0, 4 * KB,   0 },
	{ "R16K",  "RAM cached 16KB random (= L1 size)",   MEM_RAM,  0, 16 * KB,  0 },
	{ "R32K",  "RAM cached 32KB random (2x L1)",       MEM_RAM,  0, 32 * KB,  0 },
	{ "R256K", "RAM cached 256KB random",              MEM_RAM,  0, 256 * KB, 0 },
	{ "R4M",   "RAM cached 4MB random",                MEM_RAM,  0, 4 * MB,   0 },
	{ "R4Ms",  "RAM cached 4MB sequential 64B stride", MEM_RAM,  0, 4 * MB,   1 },
	{ "Ru16K", "RAM uncached 16KB random",             MEM_RAM,  1, 16 * KB,  0 },
	{ "V256K", "VRAM cached 256KB random",             MEM_VRAM, 0, 256 * KB, 0 },
	{ "Vu16K", "VRAM uncached 16KB random",            MEM_VRAM, 1, 16 * KB,  0 },
};
float latency_results[NLAT][RUNS];

void run_read_tests(void)
{
	int rm, mem, k;
	for (rm = 0; rm < NREAD && !g_exit; ++rm)
		for (mem = MEM_RAM; mem <= MEM_VRAM; ++mem) {
			unsigned char *base = (mem == MEM_RAM) ? ram_a : vtest;
			int uncached = (rm == RD_LW_UNCACHED || rm == RD_LVQ_UNCACHED);
			int use_vfpu = (rm == RD_LVQ_CACHED || rm == RD_LVQ_UNCACHED);
			const void *p = uncached ? UNCACHED(base) : (const void *)base;

			report_status(4, "running read %s %s", read_name[rm], mem == MEM_VRAM ? "VRAM" : "RAM");
			for (k = 0; k < RUNS; ++k) {
				SceInt64 t0, t1;
				sceKernelDcacheWritebackInvalidateAll();   /* start every sweep cold */
				t0 = now_us();
				if (use_vfpu) vfpu_read(p, MB);
				else g_sink += sum_words((const volatile unsigned *)p, MB);
				t1 = now_us();
				read_results[rm][mem][k] = t1 > t0 ? (float)MB / (float)(t1 - t0) : 0.0f;
			}
		}
}

/* xorshift32: a small, deterministic random source for the chain order. */
static unsigned rng_state = 0x12345678u;
static unsigned next_random(void)
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 17;
	rng_state ^= rng_state << 5;
	return rng_state;
}

/*
 * Links the region's 64-byte lines into one cycle and returns its start.
 * Random order uses Sattolo's shuffle, which always yields a single cycle
 * (a plain shuffle could leave short loops that stay in the cache).
 * Each line stores the address of the next one in the view being measured
 * (cached or uncached), so the chase never leaves that view.
 */
static unsigned build_chain(const LatencyTest *t)
{
	unsigned char *base = (t->mem == MEM_RAM) ? ram_a : vtest;
	unsigned view = (unsigned)base | (t->uncached ? UNCACHED_BIT : 0);
	unsigned *line = (unsigned *)view;
	unsigned *next = (unsigned *)ram_b;          /* scratch: next[i] = line after i */
	unsigned n = t->bytes / 64, i;

	if (t->sequential) {
		for (i = 0; i < n; ++i) next[i] = (i + 1) % n;
	} else {
		for (i = 0; i < n; ++i) next[i] = i;
		for (i = n - 1; i > 0; --i) {
			unsigned j = next_random() % i, tmp = next[i];
			next[i] = next[j];
			next[j] = tmp;
		}
	}
	for (i = 0; i < n; ++i) line[i * 16] = view + next[i] * 64;
	sceKernelDcacheWritebackInvalidateAll();
	return view;
}

void run_latency_tests(void)
{
	int i, k;
	for (i = 0; i < NLAT && !g_exit; ++i) {
		const LatencyTest *t = &latency_tests[i];
		unsigned lines = t->bytes / 64;
		unsigned p;

		report_status(4, "running latency %s", t->id);
		p = build_chain(t);
		p = chase_pointers(p, (int)((lines + 7) & ~7u));   /* one lap: loads L1 if it fits */
		for (k = 0; k < RUNS; ++k) {
			SceInt64 t0 = now_us(), t1;
			p = chase_pointers(p, CHASE_LOADS);
			t1 = now_us();
			latency_results[i][k] = (float)(t1 - t0) * 1000.0f / (float)CHASE_LOADS;
		}
		g_sink += p;
	}
}
