/*
 * profk2a.prx - PROFK2A's kernel module: read-only discovery of where the interrupted PC lives (step K2a of
 * SandstonePSPTools docs/PROFILER_V2_KERNEL_WRITE_TABLE.md). K2b, which would use what this finds, is not
 * here.
 *
 * Interface (no exports: a user module cannot import from a PRX loaded after it - sdbg.prx history,
 * 8002013A / 8002013C). module_start gets the address of the EBOOT's block in its argument and writes into
 * it the addresses of k2a_start / k2a_stop / k2a_read; the EBOOT calls them through ARK's kuKernelCall.
 *
 * What runs in kernel mode, all of it:
 *   module_start  checks the block address is user RAM, writes the block (K2-W2 kind: the EBOOT's memory)
 *   k2a_start     sceKernelCreateVTimer / SetVTimerHandler / StartVTimer (K2-C1)
 *   handler       per sample, READS ONLY: CP0 EPC ($14), Status ($12), Cause ($13), CP0 control register 14,
 *                 its own $sp; 64 words at the control-register-14 address and 256 words above $sp, each only
 *                 when the whole range lies in kernel RAM 0x88000000..0x88800000 (K2-R1). Writes only this
 *                 module's ring (K2-W1). Stops itself when the ring is full (returns 0: no next call).
 *   k2a_stop      StopVTimer / CancelVTimerHandler / DeleteVTimer (K2-C2); also from module_stop
 *   k2a_read      copies the ring to the EBOOT's buffer after a user-range check (K2-W2)
 * No hardware register is written. Nothing touches flash, NAND, IdStorage, IPL, syscon, clocks or the GE.
 */
#include <pspkernel.h>
#include <pspthreadman.h>
#include <stdint.h>

PSP_MODULE_INFO("profk2a", PSP_MODULE_KERNEL, 1, 1);

#define KRAM_LO     0x88000000u
#define KRAM_HI     0x88800000u
#define USER_LO     0x08800000u
#define USER_HI     0x0C000000u

#define HDR_WORDS   8u
#define FRAME_WORDS 64u
#define STACK_WORDS 256u
#define REC_WORDS   (HDR_WORDS + FRAME_WORDS + STACK_WORDS)
#define CAP         64u
#define MAGIC_BLK   0x4B324131u      /* "K2A1" */
#define MAGIC_REC   0x4B320000u

/* the EBOOT's block, as module_start fills it */
typedef struct {
	uint32_t magic, version, fn_start, fn_stop, fn_read, rec_words, cap, ring_addr;
} K2aBlock;

static uint32_t g_ring[CAP * REC_WORDS];
static volatile uint32_t g_n, g_period, g_rng, g_phase;
static SceUID g_vt = -1;

static int in_kram(uint32_t a, uint32_t bytes)
{
	return (a & 3u) == 0 && a >= KRAM_LO && a <= KRAM_HI - bytes;
}

static int in_user(uint32_t a, uint32_t bytes)
{
	return (a & 3u) == 0 && a >= USER_LO && bytes <= USER_HI - USER_LO && a <= USER_HI - bytes;
}

static SceUInt handler(SceUID uid, SceKernelSysClock *sched, SceKernelSysClock *actual, void *common)
{
	(void)uid; (void)sched; (void)actual; (void)common;
	uint32_t i = g_n;
	if (i >= CAP) return 0;                          /* ring full: no next call */
	uint32_t *o = &g_ring[i * REC_WORDS];
	uint32_t epc, status, cause, c14, sp;
	__asm__ volatile("mfc0 %0, $14" : "=r"(epc));
	__asm__ volatile("mfc0 %0, $12" : "=r"(status));
	__asm__ volatile("mfc0 %0, $13" : "=r"(cause));
	__asm__ volatile("cfc0 %0, $14" : "=r"(c14));
	__asm__ volatile("move %0, $sp" : "=r"(sp));
	uint32_t flags = 0;
	if (in_kram(c14, FRAME_WORDS * 4u)) {
		const volatile uint32_t *f = (const volatile uint32_t *)c14;
		for (uint32_t k = 0; k < FRAME_WORDS; k++) o[HDR_WORDS + k] = f[k];
		flags |= 1u;
	} else {
		for (uint32_t k = 0; k < FRAME_WORDS; k++) o[HDR_WORDS + k] = 0;
	}
	if (in_kram(sp, STACK_WORDS * 4u)) {
		const volatile uint32_t *s = (const volatile uint32_t *)sp;
		for (uint32_t k = 0; k < STACK_WORDS; k++) o[HDR_WORDS + FRAME_WORDS + k] = s[k];
		flags |= 2u;
	} else {
		for (uint32_t k = 0; k < STACK_WORDS; k++) o[HDR_WORDS + FRAME_WORDS + k] = 0;
	}
	o[0] = MAGIC_REC | (g_phase << 8) | (i & 0xFFu);
	o[1] = epc;
	o[2] = status;
	o[3] = cause;
	o[4] = c14;
	o[5] = sp;
	o[6] = sceKernelGetSystemTimeLow();
	o[7] = flags;
	g_n = i + 1;
	/* next call in 0.75 .. 1.25 x the period (a fixed period aliases with the program's loops) */
	g_rng = g_rng * 1664525u + 1013904223u;
	uint32_t p = g_period;
	return (SceUInt)(p - p / 4u + (g_rng >> 8) % (p / 2u + 1u));
}

/* kuKernelCall: a1 = mean period in us (500..5000), a2 = phase number written into each record */
static int k2a_start(uint32_t a1, uint32_t a2)
{
	if (g_vt >= 0) return -2;
	uint32_t p = a1 < 500u ? 500u : a1 > 5000u ? 5000u : a1;
	g_period = p;
	g_phase = a2 & 0xFFu;
	g_rng = 0x9E3779B9u ^ a2;
	g_n = 0;
	SceUID vt = sceKernelCreateVTimer("profk2a", NULL);
	if (vt < 0) return vt;
	SceKernelSysClock first = { p, 0 };
	int r = sceKernelSetVTimerHandler(vt, &first, handler, NULL);
	if (r >= 0) r = sceKernelStartVTimer(vt);
	if (r < 0) {
		sceKernelCancelVTimerHandler(vt);
		sceKernelDeleteVTimer(vt);
		return r;
	}
	g_vt = vt;
	return 0;
}

/* returns the number of records */
static int k2a_stop(uint32_t a1, uint32_t a2)
{
	(void)a1; (void)a2;
	if (g_vt >= 0) {
		sceKernelStopVTimer(g_vt);
		sceKernelCancelVTimerHandler(g_vt);
		sceKernelDeleteVTimer(g_vt);
		g_vt = -1;
	}
	return (int)g_n;
}

/* a1 = the EBOOT's buffer, a2 = its size in words; returns the words copied */
static int k2a_read(uint32_t a1, uint32_t a2)
{
	if (g_vt >= 0) return -2;                        /* only after k2a_stop */
	uint32_t words = g_n * REC_WORDS;
	if (words > a2) words = a2;
	if (!in_user(a1, words * 4u)) return -1;
	uint32_t *d = (uint32_t *)a1;
	for (uint32_t k = 0; k < words; k++) d[k] = g_ring[k];
	return (int)words;
}

int module_start(SceSize args, void *argp)
{
	if (args >= 4 && argp) {
		uint32_t blk = *(const uint32_t *)argp;
		if (in_user(blk, sizeof(K2aBlock))) {
			K2aBlock *b = (K2aBlock *)blk;
			b->version = 1;
			b->fn_start = (uint32_t)&k2a_start;
			b->fn_stop = (uint32_t)&k2a_stop;
			b->fn_read = (uint32_t)&k2a_read;
			b->rec_words = REC_WORDS;
			b->cap = CAP;
			b->ring_addr = (uint32_t)g_ring;
			b->magic = MAGIC_BLK;
		}
	}
	return 0;
}

int module_stop(SceSize args, void *argp)
{
	(void)args; (void)argp;
	k2a_stop(0, 0);
	return 0;
}
