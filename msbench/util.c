/*
 * Small helpers: time, statistics, the data pattern every read is checked against,
 * and the CPU loop that tells us the real clock.
 */
#include <pspkernel.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "msbench.h"

/* ------------------------------------------------------------------ time and statistics */

/* Microseconds since boot. 32 bits wrap after 71 minutes; every interval we time is far shorter. */
unsigned int now_us(void)
{
	return (unsigned int)sceKernelGetSystemTimeWide();
}

static int compare_uint(const void *a, const void *b)
{
	unsigned int x = *(const unsigned int *)a, y = *(const unsigned int *)b;
	return (x > y) - (x < y);
}

void sort_values(unsigned int *values, int n)
{
	if (n > 1)
		qsort(values, n, sizeof(unsigned int), compare_uint);
}

unsigned int median_of(unsigned int *values, int n)
{
	if (n <= 0)
		return 0;
	sort_values(values, n);
	return values[n / 2];
}

unsigned int best_us(const Row *row)
{
	unsigned int best = 0xFFFFFFFFu;
	int i;
	if (row->runs_done == 0)
		return 0;
	for (i = 0; i < row->runs_done; ++i)
		if (row->us[i] < best)
			best = row->us[i];
	return best;
}

unsigned int median_us(const Row *row)
{
	unsigned int copy[RUNS];
	memcpy(copy, row->us, sizeof(unsigned int) * row->runs_done);
	return median_of(copy, row->runs_done);
}

double per_op(unsigned int us, int ops)
{
	return ops > 0 ? (double)us / ops : 0.0;
}

double mib_per_s(unsigned int bytes, unsigned int us)
{
	return us ? ((double)bytes / 1048576.0) / ((double)us / 1e6) : 0.0;
}

/* snprintf onto the end of a string that already holds text. */
void str_append(char *dst, size_t cap, const char *fmt, ...)
{
	size_t used = strlen(dst);
	va_list ap;
	if (used >= cap - 1)
		return;
	va_start(ap, fmt);
	vsnprintf(dst + used, cap - used, fmt, ap);
	va_end(ap);
}

/* ------------------------------------------------------------------ data pattern */
/*
 * Every 32-bit word of the test data depends on its position in the file. A read that
 * returned stale bytes, bytes from the wrong offset, or nothing at all cannot pass the
 * check, so "fast because it did not really read" shows up as BAD instead of a good time.
 */
unsigned int pattern_word(unsigned int file_offset)
{
	return ((file_offset >> 2) * 0x9E3779B1u) ^ 0xA5A5A5A5u;
}

void fill_pattern(unsigned char *buf, unsigned int file_offset, unsigned int n)
{
	unsigned int *words = (unsigned int *)buf;
	unsigned int i;
	for (i = 0; i < n / 4; ++i)
		words[i] = pattern_word(file_offset + i * 4);
}

static unsigned int read_word(const unsigned char *p)
{
	unsigned int v;
	memcpy(&v, p, 4);           /* memcpy: `p` may be unaligned (the S64U test) */
	return v;
}

/* Checks the first, middle and last word of a read; checking all of it would add CPU time to the I/O time. */
int pattern_matches(const unsigned char *buf, unsigned int file_offset, unsigned int n)
{
	unsigned int middle = (n / 2) & ~3u;
	if (n < 4)
		return 1;
	return read_word(buf) == pattern_word(file_offset) &&
	       read_word(buf + middle) == pattern_word(file_offset + middle) &&
	       read_word(buf + n - 4) == pattern_word(file_offset + n - 4);
}

/* A small fixed-seed generator, so every build and every console reads the same "random" offsets. */
unsigned int next_random(unsigned int *seed)
{
	*seed = *seed * 1664525u + 1013904223u;
	return *seed >> 4;
}

/* ------------------------------------------------------------------ CPU clock check */
/*
 * Busy loop: addiu + bnez + the branch delay slot nop. On Allegrex that costs 5 cycles
 * per iteration (the branch takes 3), so 2,000,000 iterations take 30.0 ms at 333 MHz
 * (measured on a PSP-3008: 30,257-30,259 us). We time it because under an ARK PLL
 * overclock the firmware's clock getters keep reporting 333, while this loop speeds up.
 * Also used as "pure CPU work" in the async tests: it touches no memory at all.
 */
void cpu_spin(unsigned int iterations)
{
	if (iterations == 0)
		return;
	__asm__ volatile(".set push\n\t.set noreorder\n"
	                 "1:\taddiu %0, %0, -1\n\tbnez %0, 1b\n\tnop\n"
	                 ".set pop\n" : "+r"(iterations));
}

unsigned int measure_cpu_loop_us(void)
{
	unsigned int best = 0xFFFFFFFFu;
	int k;
	for (k = 0; k < 3; ++k) {   /* best of 3: an interrupt can only make one slower */
		unsigned int t0 = now_us();
		unsigned int dt;
		cpu_spin(2000000);
		dt = now_us() - t0;
		if (dt < best)
			best = dt;
	}
	return best;
}
