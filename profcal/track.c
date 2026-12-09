/*
 * track.c - which registered thread is running, told by the threads themselves (PROFCAL build 2).
 *
 * Build 1 showed that sceKernelGetThreadId() fails inside a VTimer handler (0x80020064, illegal
 * context), so a sampler cannot ask who it interrupted. Here every registered thread reports its own
 * blocking waits:
 *   trk_wait_end(slot)   - the thread just returned from a wait, so it is running now: if another
 *                          registered thread was current and not waiting, it was preempted; push it,
 *                          then make this thread current.
 *   trk_wait_begin(slot) - the thread is about to block: the thread it preempted (top of the stack)
 *                          runs again, or nobody registered (TRK_NONE: idle or an unregistered thread).
 * The PSP scheduler is strictly by priority, so preemptions nest and a stack follows it, as long as
 * every registered thread blocks only through marked waits. Each update is one or two word stores; an
 * interrupt between them sees the thread that is still running, which is correct.
 *
 * Each slot has its own shadow stack; the hooks of the "m" build pick the slot whose stack range holds
 * the current stack pointer (a few compares, measured in C4).
 */
#include <pspkernel.h>
#include <string.h>
#include "profcal.h"

TrkSlot g_trk_slot[TRK_SLOTS];
volatile uint32_t g_trk_nslots;
volatile uint32_t g_trk_cur = TRK_NONE;
static volatile uint32_t g_trk_stack[8], g_trk_sp;
volatile uint32_t g_trk_stack_errors;

int trk_register(uint32_t slot)
{
	SceKernelThreadInfo info;
	memset(&info, 0, sizeof info);
	info.size = sizeof info;
	int rc = sceKernelReferThreadStatus(sceKernelGetThreadId(), &info);
	if (rc < 0 || slot >= TRK_SLOTS) return rc < 0 ? rc : -1;
	TrkSlot *s = &g_trk_slot[slot];
	memset((void *)s, 0, sizeof *s);
	s->lo = (uint32_t)info.stack;
	s->hi = (uint32_t)info.stack + (uint32_t)info.stackSize;
	s->thid = (uint32_t)sceKernelGetThreadId();
	if (slot + 1 > g_trk_nslots) g_trk_nslots = slot + 1;
	return 0;
}

void trk_reset(void)
{
	g_trk_sp = 0;
	g_trk_stack_errors = 0;
	g_trk_cur = TRK_NONE;
}

void trk_wait_begin(uint32_t slot)
{
	g_trk_slot[slot].wait = 1;
	if (g_trk_cur == slot) g_trk_cur = g_trk_sp ? g_trk_stack[--g_trk_sp] : TRK_NONE;
}

void trk_wait_end(uint32_t slot)
{
	g_trk_slot[slot].wait = 0;
	uint32_t cur = g_trk_cur;
	if (cur == slot) return;
	if (cur != TRK_NONE && !g_trk_slot[cur].wait) {
		if (g_trk_sp < 8) g_trk_stack[g_trk_sp++] = cur;
		else g_trk_stack_errors++;
	}
	g_trk_cur = slot;
}

/* the "m" hooks: the shadow stack of the slot whose stack range holds sp (slot 0 if none) */
void hook_enter_m(void *fn, void *site);
void hook_exit_m(void *fn, void *site);

static inline __attribute__((always_inline)) Shadow *my_shadow(void)
{
	uint32_t sp;
	__asm__ volatile("move %0, $sp" : "=r"(sp));
	/* build 3: the tracked current thread is right whenever it runs instrumented code; one range check */
	uint32_t c = g_trk_cur;
	if (c < TRK_SLOTS && sp - g_trk_slot[c].lo < g_trk_slot[c].hi - g_trk_slot[c].lo) return &g_trk_slot[c].sh;
	uint32_t n = g_trk_nslots;
	for (uint32_t i = 1; i < n; i++)
		if (sp - g_trk_slot[i].lo < g_trk_slot[i].hi - g_trk_slot[i].lo) return &g_trk_slot[i].sh;
	return &g_trk_slot[0].sh;
}

void hook_enter_m(void *fn, void *site)
{
	(void)site;
	Shadow *s = my_shadow();
	uint32_t d = s->depth;
	if (d < SHADOW_MAX) s->fn[d] = (uint32_t)fn;
	else s->overflows++;
	s->depth = d + 1;
}

void hook_exit_m(void *fn, void *site)
{
	(void)fn; (void)site;
	my_shadow()->depth--;
}
