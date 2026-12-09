/*
 * game.c - the synthetic game frame, built twice (Makefile): GV=on with SPROF_ENABLE=1 and
 * -finstrument-functions, GV=off with SPROF_ENABLE=0 and no instrumentation.
 *
 * game_frame_X(): physics(), ai() (both instrumented spins, each inside a zone), build() (the GE list,
 * inside a zone), then the GE wait and the vblank wait (marked as waits), the swap, and every io_every-th
 * frame a 128 KB read inside an IO wait. *work_us = the frame minus the two blocking waits, by our own
 * timer: the A/B figure of C12.
 */
#include <pspkernel.h>
#include <stdlib.h>
#include "profv2.h"
#include "sprof2/sprof2.h"

#define CAT_(a, b) a##_##b
#define CAT(a, b) CAT_(a, b)
#define GV(name) CAT(name, GVV)

uint32_t GV(game_frame)(const Scenario *s, uint32_t frame, uint32_t *work_us);
void *GV(game_fn)(int which);
void GV(physics)(uint32_t us);
void GV(ai)(uint32_t us);
void GV(build)(uint32_t sprites);
void GV(mem_pattern)(void);
void GV(game_worker_busy)(uint32_t us);
void GV(game_mem_release)(void);

/* MEMIO: 20 allocations of 64, 96, ... 672 bytes, 19 freed, the 20th kept (released by game_mem_release) */
static void *GV(leaks)[512];
static unsigned GV(nleaks);
void __attribute__((noinline)) GV(mem_pattern)(void)
{
	void *p[MEM_ALLOCS];
	for (int i = 0; i < MEM_ALLOCS; i++) { p[i] = malloc(64u + 32u * (unsigned)i); if (p[i]) ((volatile char *)p[i])[0] = 1; }
	for (int i = 0; i < MEM_FREES; i++) free(p[i]);
	if (GV(nleaks) < 512) GV(leaks)[GV(nleaks)++] = p[MEM_ALLOCS - 1]; else free(p[MEM_ALLOCS - 1]);
}
void GV(game_mem_release)(void)
{
	for (unsigned i = 0; i < GV(nleaks); i++) free(GV(leaks)[i]);
	GV(nleaks) = 0;
}
void __attribute__((noinline)) GV(game_worker_busy)(uint32_t us) { spin_us(us); }

SPROF_ZONE_DEF(z_frame_work, "game");
SPROF_ZONE_DEF(z_physics, "physics");
SPROF_ZONE_DEF(z_ai, "ai");
SPROF_ZONE_DEF(z_build, "build");
SPROF_COUNTER_DEF(c_sprites, "sprites", SPROF_LAST);

void __attribute__((noinline)) GV(physics)(uint32_t us) { spin_us(us); }
void __attribute__((noinline)) GV(ai)(uint32_t us) { spin_us(us); }
void __attribute__((noinline)) GV(build)(uint32_t sprites) { gfx_build(sprites); }



void *GV(game_fn)(int which)
{
	return which == 0 ? (void *)GV(physics) : which == 1 ? (void *)GV(ai) : (void *)GV(build);
}

uint32_t GV(game_frame)(const Scenario *s, uint32_t frame, uint32_t *work_us)
{
	uint32_t t0 = now_us(), waits = 0, w;
	SPROF_FRAME_BEGIN();
	SPROF_BEGIN(z_frame_work);
	SPROF_BEGIN(z_physics);
	GV(physics)(s->physics_us);
	SPROF_END();
	SPROF_BEGIN(z_ai);
	GV(ai)((frame & 1) && s->ai_us_odd ? s->ai_us_odd : s->ai_us);
	SPROF_END();
	SPROF_BEGIN(z_build);
	GV(build)(s->sprites);
	SPROF_END();
	SPROF_COUNT(c_sprites, s->sprites);
	if (s->mem) GV(mem_pattern)();
	if (s->io_every && frame % s->io_every == s->io_every - 1) {
		/* build 5: not marked here; sprof2_wrap marks every I/O call of a registered thread */
		w = now_us();
		g_sink += (uint32_t)gfx_io_read();
		waits += now_us() - w;
	}
	SPROF_END();
	SPROF_LIST_BUILT();
	SPROF_WAIT_BEGIN(SPROF_WAIT_GE);
	w = now_us();
	gfx_ge_wait();
	waits += now_us() - w;
	SPROF_WAIT_END();
	SPROF_GE_DONE();
	SPROF_WAIT_BEGIN(SPROF_WAIT_VBLANK);
	w = now_us();
	gfx_vblank_wait();
	waits += now_us() - w;
	SPROF_WAIT_END();
	gfx_swap();
	SPROF_FRAME_END();
	uint32_t total = now_us() - t0;
	*work_us = total - waits;
	return total;
}
