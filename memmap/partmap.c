/*
 * partmap.c - S1: model, clock, the partition map and the newlib heap.
 *
 * Partition IDs (uOFW src/kd/sysmem/partition.c MpidToCB, sysmem.c SetMemoryPartitionTable):
 *    1 kernel            2 user (an alias of 6 in a normal game)   3, 4 other kernel
 *    5 vshell = the volatile block   6 SC user   7 ME user (size 0)   8 extended SC kernel
 *    9 extended SC2 kernel (the upper 24 MB of a 64 MB PSP)   10 extended ME kernel
 *   11 vshell kernel (ME eDRAM copy over a suspend on 64 MB models)   12 alias of 8 or 10
 * sceKernelAllocPartitionMemory from user mode works only for partitions whose attribute has the
 * user bit (attr & 2): 2, 5 and 6 on a normal boot; the others return 0x800200D6
 * (ILLEGAL_PARTITION_ID), a partition that does not exist returns the same.
 *
 * The probe: one 256-byte allocation (its rc is the answer for refused partitions), then a binary
 * search in 4 KB steps for the largest block that succeeds. Every successful block is freed at
 * once and is never touched: partition 5 can be ALLOCATED without the volatile lock, but its
 * memory is protected until the lock is held (PPSSPP pull request 16052, hardware notes there).
 * A refused or failed allocation only returns an error code (the kernel prints a line on its
 * debug console, which a retail PSP does not show).
 */
#include <pspkernel.h>
#include <pspsysmem.h>
#include <malloc.h>
#include <string.h>
#include "memmap.h"

S1Res g_s1;
int sceKernelTotalMemSize(void);       /* stubs.S: SysMemUserForUser 0xACBD88CA = size of partition 2 */

static int try_alloc(int pid, uint32_t size, uint32_t *addr)
{
	SceUID id = sceKernelAllocPartitionMemory(pid, "memmap_probe", PSP_SMEM_Low, size, NULL);
	if (id < 0) return id;
	if (addr) *addr = (uint32_t)(uintptr_t)sceKernelGetBlockHeadAddr(id);
	sceKernelFreePartitionMemory(id);
	return id;
}

static void probe_partition(int pid)
{
	PartRes *r = &g_s1.part[pid];
	uint32_t addr = 0;
	memset(r, 0, sizeof *r);
	r->probed = 1;
	r->rc_small = try_alloc(pid, 256, &addr);
	r->steps = 1;
	if (r->rc_small < 0) return;
	uint32_t lo = 256, hi = 64u * MB, lo_addr = addr;
	while (hi - lo > 4096u) {
		uint32_t mid = ((lo + hi) / 2u) & ~4095u;
		if (mid <= lo) mid = lo + 4096u;
		if (mid >= hi) break;
		r->steps++;
		if (try_alloc(pid, mid, &addr) >= 0) { lo = mid; lo_addr = addr; }
		else hi = mid;
	}
	r->max_bytes = lo;
	r->addr = lo_addr;
}

/* partition 2 in largest blocks until nothing is left: how fragmented is it? */
static void p2_greedy(void)
{
	SceUID ids[32];
	int n = 0;
	uint32_t total = 0;
	while (n < 32) {
		uint32_t m = (uint32_t)sceKernelMaxFreeMemSize();
		if (m < 4096u) break;
		SceUID id = sceKernelAllocPartitionMemory(2, "memmap_greedy", PSP_SMEM_Low, m, NULL);
		if (id < 0) break;
		ids[n++] = id;
		total += m;
	}
	for (int i = 0; i < n; i++) sceKernelFreePartitionMemory(ids[i]);
	g_s1.p2_total_blocks = total;
	g_s1.p2_nblocks = n;
}

/* is partition 6 the same memory as partition 2? Hold 2's largest block, then ask 6 for 4 KB. */
static void p6_alias(void)
{
	uint32_t m = (uint32_t)sceKernelMaxFreeMemSize();
	g_s1.p6_rc_after = 0;
	g_s1.p6_same_as_p2 = -1;
	if (m < 8192u) return;
	SceUID big = sceKernelAllocPartitionMemory(2, "memmap_p2big", PSP_SMEM_Low, m, NULL);
	if (big < 0) return;
	uint32_t m2 = (uint32_t)sceKernelMaxFreeMemSize();
	g_s1.p6_rc_after = try_alloc(6, m2 + 4096u, NULL);
	g_s1.p6_same_as_p2 = g_s1.p6_rc_after < 0;
	sceKernelFreePartitionMemory(big);
}

/* newlib's heap: malloc in 256 KB chunks until it fails, then 4 KB chunks, then free it all */
#define MAX_CHUNKS 600
static void *g_chunks[MAX_CHUNKS];

static void heap_probe(void)
{
	int n = 0;
	uint32_t total = 0, lo = 0xFFFFFFFFu, hi = 0;
	static const uint32_t steps[2] = { 256u * KB, 4u * KB };
	for (int s = 0; s < 2; s++) {
		while (n < MAX_CHUNKS) {
			void *p = malloc(steps[s]);
			if (!p) break;
			g_chunks[n++] = p;
			total += steps[s];
			uint32_t a = (uint32_t)(uintptr_t)p;
			if (a < lo) lo = a;
			if (a + steps[s] > hi) hi = a + steps[s];
		}
	}
	g_s1.heap_max_free_after = (uint32_t)sceKernelMaxFreeMemSize();
	for (int i = n - 1; i >= 0; i--) free(g_chunks[i]);
	g_s1.heap_malloc_total = total;
	g_s1.heap_chunks = n;
	g_s1.heap_lo = lo;
	g_s1.heap_hi = hi;
}

void s1_run(void)
{
	progress("S1: partition map...");
	g_s1.fw = (unsigned)sceKernelDevkitVersion();
	/* the one import pspsdk does not have (stubs.S): the header is on the card before it is called */
	log_printf("about to call sceKernelTotalMemSize (SysMemUserForUser 0xACBD88CA)\n");
	log_flush();
	int tm = sceKernelTotalMemSize();
	g_s1.total_mem = tm > 0 ? (uint32_t)tm : 0;
	g_s1.ram64 = g_s1.total_mem > 24u * MB;
	{
		volatile uint32_t on_stack = 0;
		g_s1.stack_addr = (uint32_t)(uintptr_t)&on_stack;
	}
	g_s1.text_addr = (uint32_t)(uintptr_t)&s1_run;
	void *first = malloc(16);
	g_s1.heap_first = (uint32_t)(uintptr_t)first;
	free(first);

	log_printf("--- S1 model and partition map ---\n");
	log_printf("fw 0x%08X  CPU measured %.1f MHz\n", g_s1.fw, g_s1.mhz);
	log_printf("model: no user-mode API (sceKernelGetModel is SysMemForKernel only); RAM layout: %s\n",
	           g_s1.ram64 ? "64 MB (partition 2 above 24 MB: MEMSIZE=1 honoured, e.g. ARK highmem)"
	                      : "24 MB user partition (PSP-1000, or a 64 MB PSP without the big layout)");
	log_printf("at main() (newlib already holds its heap block): TotalFreeMemSize %u  MaxFreeMemSize %u  "
	           "TotalMemSize(p2) %u (rc 0x%08X)\n",
	           (unsigned)g_s1.total_free0, (unsigned)g_s1.max_free0, (unsigned)g_s1.total_mem, (unsigned)tm);
	log_printf("addresses: main() %08X  main stack %08X  first malloc %08X\n", (unsigned)g_s1.text_addr,
	           (unsigned)g_s1.stack_addr, (unsigned)g_s1.heap_first);
	log_printf("heap setting: PSP_HEAP_SIZE_KB(-4096) + PSP_HEAP_THRESHOLD_SIZE_KB(4096): heap = max free - 4 MB\n");
	log_printf("pid  rc(256 B)          largest block   at        steps\n");
	for (int pid = 1; pid <= 12; pid++) {
		if (pid == 5) {   /* never allocate in partition 5 from user mode: even an alloc+free there leaves the system dialogs (sceUtility*) stuck in INIT until the program exits (MEMMAP b3 bisection on a PSP-3008) */
			log_printf("  5  skipped: allocating in the volatile partition breaks system dialogs (use the volatile lock)\n");
			continue;
		}
		probe_partition(pid);
		const PartRes *r = &g_s1.part[pid];
		if (r->rc_small < 0)
			log_printf("%3d  %08X %-22s -\n", pid, (unsigned)r->rc_small, err_name(r->rc_small));
		else
			log_printf("%3d  ok (uid %08X)  %10u B   %08X  %d\n", pid, (unsigned)r->rc_small, (unsigned)r->max_bytes,
			           (unsigned)r->addr, r->steps);
	}
	p6_alias();
	log_printf("p6 vs p2: holding p2's largest block, p6 rc 0x%08X -> %s\n", (unsigned)g_s1.p6_rc_after,
	           g_s1.p6_same_as_p2 == 1 ? "p6 is the same memory as p2" :
	           g_s1.p6_same_as_p2 == 0 ? "p6 has memory of its own" : "not tested");
	p2_greedy();
	log_printf("p2 greedy: %d blocks, %u bytes in all (TotalFreeMemSize now %u)\n", g_s1.p2_nblocks,
	           (unsigned)g_s1.p2_total_blocks, (unsigned)sceKernelTotalFreeMemSize());
	progress("S1: newlib heap...");
	heap_probe();
	log_printf("newlib heap: malloc gave %u bytes in %d chunks (256 KB, then 4 KB), %08X..%08X\n",
	           (unsigned)g_s1.heap_malloc_total, g_s1.heap_chunks, (unsigned)g_s1.heap_lo, (unsigned)g_s1.heap_hi);
	log_printf("with the heap exhausted, partition 2 still has a %u-byte block (the gap outside the heap)\n",
	           (unsigned)g_s1.heap_max_free_after);
	struct mallinfo mi = mallinfo();
	log_printf("after free: mallinfo arena %u, in use %u, free %u\n", (unsigned)mi.arena, (unsigned)mi.uordblks,
	           (unsigned)mi.fordblks);
}
