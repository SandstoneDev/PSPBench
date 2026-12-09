/*
 * work.c - the timer, statistics and the fixed-cost spin loop. Not instrumented.
 */
#include <pspkernel.h>
#include <stdlib.h>
#include "profcal.h"

uint32_t now_us(void) { return sceKernelGetSystemTimeLow(); }

/* About n cycles of work: 8 dependent addu per iteration plus the loop (addiu, bnez, nop).
 * The exact cycle count does not matter: every truth in PROFCAL is timed, never computed. */
void __attribute__((noinline)) spin_cycles(uint32_t n)
{
	uint32_t reps = n / 11u + 1u;
	__asm__ volatile(".set push\n.set noreorder\n"
	                 "    li $8, 1\n    li $9, 3\n"
	                 "1:\n"
	                 ".rept 8\n    addu $8, $8, $9\n.endr\n"
	                 "    addiu %0, %0, -1\n"
	                 "    bnez  %0, 1b\n"
	                 "    nop\n"
	                 ".set pop\n" : "+r"(reps) : : "$8", "$9");
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

static int cmp_f(const void *a, const void *b)
{
	float x = *(const float *)a, y = *(const float *)b;
	return x < y ? -1 : x > y;
}

/* nearest rank: the value below which a share q of the sample lies */
static uint32_t rank(uint32_t n, double q)
{
	uint32_t i = (uint32_t)(q * (double)n);
	return i >= n ? n - 1 : i;
}

void stats_u32(const uint32_t *v_in, uint32_t n, Stats *o)
{
	uint32_t *v = (uint32_t *)v_in;
	o->n = n;
	if (!n) { o->min = o->p50 = o->p90 = o->p99 = o->max = o->mean = 0; return; }
	qsort(v, n, sizeof *v, cmp_u32);
	double s = 0;
	for (uint32_t i = 0; i < n; i++) s += v[i];
	o->min = v[0];
	o->max = v[n - 1];
	o->p50 = v[rank(n, 0.50)];
	o->p90 = v[rank(n, 0.90)];
	o->p99 = v[rank(n, 0.99)];
	o->mean = s / n;
}

void stats_f(float *v, uint32_t n, Stats *o)
{
	o->n = n;
	if (!n) { o->min = o->p50 = o->p90 = o->p99 = o->max = o->mean = 0; return; }
	qsort(v, n, sizeof *v, cmp_f);
	double s = 0;
	for (uint32_t i = 0; i < n; i++) s += v[i];
	o->min = v[0];
	o->max = v[n - 1];
	o->p50 = v[rank(n, 0.50)];
	o->p90 = v[rank(n, 0.90)];
	o->p99 = v[rank(n, 0.99)];
	o->mean = s / n;
}
