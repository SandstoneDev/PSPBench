/*
 * volmem.c - S2: the volatile memory block.
 *
 * What the firmware does (uOFW src/kd/power/powerSwitch.c, sysmem/suspend.c):
 *   - sceKernelVolatileMemLock / TryLock / Unlock (sceSuspendForUser, user mode) guard ONE
 *     semaphore ("ScePowerVmem", max 1). The area is the VSHELL partition (ID 5): its start and
 *     size come from sceKernelQueryMemoryPartitionInfo(5). On a normal boot that is 4 MB at
 *     0x08400000, inside the kernel's half of RAM, so the lock also opens the DDR protection of
 *     the range for user mode (sceKernelSetDdrMemoryProtection(.., 0xF)) and the unlock closes it.
 *   - The first argument must be 0; TryLock returns 0x802B0200 when someone else holds it; Lock
 *     WAITS (forever) until it is free.
 *   - The kernel copies the GE eDRAM into this area when the PSP suspends, so a suspend cannot
 *     finish while a program holds the lock ("Volatile Memory Lock" in the power thread's loop).
 *     After a resume the contents are gone.
 *
 * What S2 does:
 *   1. TryLock -> rc, address, size; TryLock again while held (expect 0x802B0200).
 *   2. Partition 5 allocation while the lock is held (rc and largest block; never touched).
 *   3. A pattern over the whole block: cached writes + writeback, read back uncached, then cached.
 *   4. Speed on 1 MB of it against the heap: read / write, cached / uncached, latency, and
 *      sceDmacMemcpy heap <-> volatile.
 *   5. Unlock; then the BLOCKING Lock in a helper thread with a 2 s timeout (it would wait forever
 *      if a system component held the lock), and Unlock again.
 * While S2 holds the lock, main.c's power callback gives it back before a suspend: every access
 * here runs inside s2_guard_enter() / s2_guard_leave() and checks that the lock is still held.
 */
#include <pspkernel.h>
#include <pspsuspend.h>
#include <pspsysmem.h>
#include <psputils.h>
#include <string.h>
#include "memmap.h"

S2Res g_s2;
static uint32_t g_vol;            /* the block's address while we hold it */

/* 1 = we hold the lock and the guard: memory may be touched until s2_leave() */
static int s2_enter(void)
{
	s2_guard_enter();
	if (!g_s2_holding) { s2_guard_leave(); return 0; }
	return 1;
}
static void s2_leave(void) { s2_guard_leave(); }

/* the blocking Lock, in its own thread so a lock that never comes cannot hang the program */
static volatile int g_lock_done, g_lock_rc;
static void *g_lock_addr;
static int g_lock_size;

static int lock_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	g_lock_rc = sceKernelVolatileMemLock(0, &g_lock_addr, &g_lock_size);
	g_lock_done = 1;
	return 0;
}

static void blocking_lock_test(void)
{
	g_lock_done = 0;
	g_lock_rc = 0;
	SceUID th = sceKernelCreateThread("memmap_vlock", lock_thread, 0x20, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th < 0) { g_s2.lock_rc = th; return; }
	sceKernelStartThread(th, 0, NULL);
	for (int i = 0; i < 200 && !g_lock_done; i++) sceKernelDelayThread(10000);   /* 2 s */
	if (!g_lock_done) {
		g_s2.lock_timed_out = 1;
		sceKernelTerminateDeleteThread(th);      /* leaves the semaphore wait; nothing was taken */
		return;
	}
	sceKernelWaitThreadEnd(th, NULL);
	sceKernelDeleteThread(th);
	g_s2.lock_rc = g_lock_rc;
	g_s2.lock_addr = (uint32_t)(uintptr_t)g_lock_addr;
	g_s2.lock_size = (uint32_t)g_lock_size;
	if (g_lock_rc == 0) g_s2.unlock2_rc = sceKernelVolatileMemUnlock(0);   /* got it at once: give it back */
}

static uint32_t p5_largest(void)
{
	uint32_t lo = 0, hi = 16u * MB;
	while (hi - lo > 4096u) {
		uint32_t mid = ((lo + hi) / 2u) & ~4095u;
		if (mid <= lo) break;
		SceUID id = sceKernelAllocPartitionMemory(5, "memmap_p5", PSP_SMEM_Low, mid, NULL);
		if (id >= 0) { sceKernelFreePartitionMemory(id); lo = mid; }
		else hi = mid;
	}
	return lo;
}

void s2_run(void *heap_buf)
{
	void *p = NULL;
	int size = 0;
	Speed *v = &g_speed[K_VOL];
	memset(&g_s2, 0, sizeof g_s2);

	progress("S2: volatile memory: TryLock...");
	log_printf("--- S2 volatile memory ---\n");
	log_printf("about to call sceKernelVolatileMemTryLock(0, ...)\n");
	log_flush();
	g_s2.try_rc = sceKernelVolatileMemTryLock(0, &p, &size);
	g_s2.addr = (uint32_t)(uintptr_t)p;
	g_s2.size = (uint32_t)size;
	log_printf("TryLock rc 0x%08X %s  addr %08X  size %u\n", (unsigned)g_s2.try_rc, err_name(g_s2.try_rc),
	           (unsigned)g_s2.addr, (unsigned)g_s2.size);
	if (g_s2.try_rc == 0) {
		g_vol = g_s2.addr;
		s2_guard_enter();
		g_s2_holding = 1;
		s2_guard_leave();
		void *p2 = NULL;
		int s2 = 0;
		g_s2.try2_rc = sceKernelVolatileMemTryLock(0, &p2, &s2);
		log_printf("TryLock again while held: rc 0x%08X %s\n", (unsigned)g_s2.try2_rc, err_name(g_s2.try2_rc));
		if (g_s2.try2_rc == 0) {
			/* a second success would mean it is not exclusive: give the extra one back */
			sceKernelVolatileMemUnlock(0);
		}
		SceUID id = -1;   /* never allocate in partition 5 from user mode: even an alloc+free there leaves the system dialogs (sceUtility*) stuck in INIT until the program exits (MEMMAP b3 bisection on a PSP-3008) */
		g_s2.p5_rc_locked = id;
		if (id >= 0) {
			sceKernelFreePartitionMemory(id);
			g_s2.p5_max_locked = p5_largest();
		}
		log_printf("partition 5 while locked: rc(256 B) 0x%08X %s, largest block %u (not touched)\n",
		           (unsigned)g_s2.p5_rc_locked, err_name(g_s2.p5_rc_locked), (unsigned)g_s2.p5_max_locked);
		log_flush();

		/* the pattern over the whole block */
		progress("S2: pattern test over %u KB...", (unsigned)(g_s2.size / KB));
		if (s2_enter()) {
			k_pattern_fill((volatile uint32_t *)g_vol, g_s2.size, 0xC0FFEE11u);
			sceKernelDcacheWritebackInvalidateRange((void *)g_vol, g_s2.size);
			g_s2.bad_words = k_pattern_check((const volatile uint32_t *)UNCACHED(g_vol), g_s2.size, 0xC0FFEE11u);
			g_s2.bad_words += k_pattern_check((const volatile uint32_t *)g_vol, g_s2.size, 0xC0FFEE11u);
			s2_leave();
		}
		log_printf("pattern over %u bytes: %u bad words (uncached + cached read)\n", (unsigned)g_s2.size,
		           (unsigned)g_s2.bad_words);

		/* speed on 1 MB of it */
		uint32_t n = g_s2.size >= BW_BYTES ? BW_BYTES : g_s2.size & ~63u;
		progress("S2: volatile speed...");
		if (s2_enter()) { v->rd_c = m_read((void *)g_vol, n, 1); v->rd_u = m_read(UNCACHED(g_vol), n, 1); s2_leave(); }
		if (s2_enter()) { v->wr_c = m_write((void *)g_vol, n, 1); v->wr_u = m_write(UNCACHED(g_vol), n, 1); s2_leave(); }
		if (s2_enter()) { v->lat_c = m_latency((void *)g_vol, n, 1); s2_leave(); }
		if (s2_enter()) { v->lat_u = m_latency(UNCACHED(g_vol), n, 1); s2_leave(); }
		if (s2_enter()) {
			v->dma_in = m_dma((void *)g_vol, heap_buf, n, &v->dma_in_rc);
			v->dma_out = m_dma(heap_buf, (void *)g_vol, n, &v->dma_out_rc);
			s2_leave();
		}
		v->have = 1;
		log_printf("volatile %u KB: read cached %.1f uncached %.1f MB/s; write cached %.1f uncached %.1f MB/s; "
		           "latency cached %.1f uncached %.1f ns; DMA heap->vol %.1f (rc 0x%08X) vol->heap %.1f (rc 0x%08X)\n",
		           (unsigned)(n / KB), v->rd_c, v->rd_u, v->wr_c, v->wr_u, v->lat_c, v->lat_u, v->dma_in,
		           (unsigned)v->dma_in_rc, v->dma_out, (unsigned)v->dma_out_rc);

		s2_guard_enter();
		if (g_s2_holding) {
			g_s2.unlock_rc = sceKernelVolatileMemUnlock(0);
			g_s2_holding = 0;
		} else {
			g_s2.unlock_rc = 1;               /* the power callback had already given it back */
		}
		s2_guard_leave();
		log_printf("Unlock rc 0x%08X%s\n", (unsigned)g_s2.unlock_rc,
		           g_s2.unlock_rc == 1 ? " (already given back by the power callback: a suspend happened)" : "");
	} else {
		log_printf("volatile memory NOT available to us (held by someone else?) - no speed test\n");
	}

	progress("S2: blocking Lock (2 s timeout)...");
	log_flush();
	blocking_lock_test();
	if (g_s2.lock_timed_out)
		log_printf("blocking Lock: still waiting after 2 s (someone holds the lock) - thread deleted\n");
	else
		log_printf("blocking Lock: rc 0x%08X %s addr %08X size %u; Unlock rc 0x%08X\n", (unsigned)g_s2.lock_rc,
		           err_name(g_s2.lock_rc), (unsigned)g_s2.lock_addr, (unsigned)g_s2.lock_size, (unsigned)g_s2.unlock2_rc);
	log_printf("power callback so far: suspends %u resumes %u volatile given back %u\n", (unsigned)g_pw_suspends,
	           (unsigned)g_pw_resumes, (unsigned)g_pw_vol_unlocks);
}
