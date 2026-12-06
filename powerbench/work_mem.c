/*
 * work_mem.c - the memory pattern test.
 *
 * One big block (16 MB, or less if the user partition is smaller: sceKernelMaxFreeMemSize - 1 MB)
 * from the user partition. A pass writes the whole block with a pseudo-random pattern that depends
 * on the word index and on the pass number, then verifies it; the data sits in RAM for the
 * seconds the rest of the block takes. Work is split into 1 MB units so it can be interleaved
 * with the other workloads (main.c calls mem_unit() between CPU repeats).
 *   write:  cached stores, then sceKernelDcacheWritebackInvalidateRange (the data is in RAM, not
 *           in the cache);
 *   verify: even passes read through the UNCACHED alias (address | 0x40000000), odd passes read
 *           cached (the lines were invalidated after the write, so every read is a refill from RAM).
 * Each word that differs is a bad word; the first 8 are kept with their address and values.
 */
#include <pspkernel.h>
#include <pspsysmem.h>
#include <string.h>
#include "powerbench.h"

#define UNCACHED_PTR(p) ((volatile uint32_t *)((uintptr_t)(p) | 0x40000000u))
#define MAX_BAD_KEPT 8

static uint32_t *g_mem;              /* cached view, 64-byte aligned */
static uint32_t g_bytes, g_chunks, g_pass, g_chunk;
static int g_writing = 1;
static uint64_t g_words_checked;

typedef struct { uint32_t offset, got, want, pass; int phase, uncached; } BadWord;
static BadWord g_bad[MAX_BAD_KEPT];
static int g_bad_n, g_bad_logged;

static inline uint32_t pattern(uint32_t i, uint32_t seed)
{
	uint32_t x = i * 0x9E3779B1u + seed;
	x ^= x >> 15;
	x *= 0x85EBCA6Bu;
	x ^= x >> 13;
	return x;
}

static inline uint32_t pass_seed(uint32_t pass) { return pass * 0x9E3779B9u ^ 0xA5A5A5A5u; }

uint32_t mem_bytes(void) { return g_bytes; }
uint32_t mem_passes(void) { return g_pass; }
uint64_t mem_words_checked(void) { return g_words_checked; }

int mem_init(void)
{
	uint32_t free_b = (uint32_t)sceKernelMaxFreeMemSize();
	uint32_t size = MEM_MAX_BYTES;
	if (free_b < size + (1u << 20)) size = free_b > (2u << 20) ? (free_b - (1u << 20)) & ~(MEM_CHUNK_BYTES - 1) : 0;
	if (size < MEM_CHUNK_BYTES) return 0;
	SceUID uid = sceKernelAllocPartitionMemory(2, "pb_memtest", PSP_SMEM_Low, size + 64, NULL);
	if (uid < 0) return 0;
	uintptr_t p = (uintptr_t)sceKernelGetBlockHeadAddr(uid);
	g_mem = (uint32_t *)((p + 63u) & ~(uintptr_t)63u);
	g_bytes = size;
	g_chunks = size / MEM_CHUNK_BYTES;
	return 1;
}

static void note_bad(uint32_t word_index, uint32_t got, uint32_t want, int phase, int uncached)
{
	if (g_bad_n >= MAX_BAD_KEPT) return;
	BadWord *b = &g_bad[g_bad_n++];
	b->offset = word_index * 4u;
	b->got = got;
	b->want = want;
	b->pass = g_pass;
	b->phase = phase;
	b->uncached = uncached;
}

void mem_unit(int phase)
{
	if (!g_mem) return;
	const uint32_t words = MEM_CHUNK_BYTES / 4u, first = g_chunk * words, seed = pass_seed(g_pass);
	uint32_t *p = g_mem + first;
	if (g_writing) {
		for (uint32_t i = 0; i < words; i++) p[i] = pattern(first + i, seed);
		sceKernelDcacheWritebackInvalidateRange(p, MEM_CHUNK_BYTES);
		if (++g_chunk == g_chunks) { g_chunk = 0; g_writing = 0; }
		return;
	}
	int uncached = (g_pass & 1u) == 0;
	uint32_t bad = 0;
	if (uncached) {
		volatile uint32_t *u = UNCACHED_PTR(p);
		for (uint32_t i = 0; i < words; i++) {
			uint32_t v = u[i], w = pattern(first + i, seed);
			if (v != w) { bad++; note_bad(first + i, v, w, phase, 1); }
		}
	} else {
		volatile uint32_t *c = p;
		for (uint32_t i = 0; i < words; i++) {
			uint32_t v = c[i], w = pattern(first + i, seed);
			if (v != w) { bad++; note_bad(first + i, v, w, phase, 0); }
		}
		sceKernelDcacheInvalidateRange(p, MEM_CHUNK_BYTES);   /* clean lines: drop them, nothing to write back */
	}
	g_words_checked += words;
	Check *ck = &g_ck[CK_MEM];
	ck->repeats[phase]++;
	ck->errors[phase] += bad;
	ck->last = bad;
	if (bad && ck->first_fail_phase < 0) {
		ck->first_fail_phase = phase;
		ck->first_fail_repeat = ck->repeats[phase];
		ck->first_fail_value = bad;
	}
	if (++g_chunk == g_chunks) { g_chunk = 0; g_writing = 1; g_pass++; }
}

void mem_log_first_bad(void)
{
	for (; g_bad_logged < g_bad_n; g_bad_logged++) {
		const BadWord *b = &g_bad[g_bad_logged];
		log_printf("MEM BAD WORD %d: %s offset 0x%08X got 0x%08X want 0x%08X (xor 0x%08X) pass %u %s read\n",
		           g_bad_logged + 1, g_phase_name[b->phase], (unsigned)b->offset, (unsigned)b->got, (unsigned)b->want,
		           (unsigned)(b->got ^ b->want), (unsigned)b->pass, b->uncached ? "uncached" : "cached");
	}
}
