/*
 * c10_io.c - C10: Memory Stick I/O counters by linker wrap. Reads only: this test never writes.
 *
 * The Makefile links with --wrap=sceIoOpen,sceIoRead,sceIoLseek,sceIoClose, so every call from this
 * program (and from libc's open/read) passes through __wrap_* below, which counts calls, bytes and time
 * and forwards to the real syscall. The log and the screenshots go through them too; the test takes the
 * difference of the counters around its own calls only.
 *
 * Tests on this program's own EBOOT.PBP (read only): 10 x open + close (MSBENCH measured 15-18 ms per
 * open on this kind of card); the whole file in 4 KB sequential reads, then again after a seek to 0
 * (the counted bytes must equal what the reads returned); the cost of the wrap on a cheap call,
 * sceIoLseek(fd, 0, SEEK_CUR), wrapped against __real_.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>
#include "profcal.h"

C10Res g_c10;

static volatile uint32_t g_opens, g_closes, g_reads, g_seeks, g_rbytes, g_io_us;

SceUID __real_sceIoOpen(const char *file, int flags, SceMode mode);
int __real_sceIoRead(SceUID fd, void *data, SceSize size);
SceOff __real_sceIoLseek(SceUID fd, SceOff offset, int whence);
int __real_sceIoClose(SceUID fd);
SceUID __wrap_sceIoOpen(const char *file, int flags, SceMode mode);
int __wrap_sceIoRead(SceUID fd, void *data, SceSize size);
SceOff __wrap_sceIoLseek(SceUID fd, SceOff offset, int whence);
int __wrap_sceIoClose(SceUID fd);

SceUID __wrap_sceIoOpen(const char *file, int flags, SceMode mode)
{
	uint32_t t0 = sceKernelGetSystemTimeLow();
	SceUID fd = __real_sceIoOpen(file, flags, mode);
	g_io_us += sceKernelGetSystemTimeLow() - t0;
	g_opens++;
	return fd;
}

int __wrap_sceIoRead(SceUID fd, void *data, SceSize size)
{
	uint32_t t0 = sceKernelGetSystemTimeLow();
	int n = __real_sceIoRead(fd, data, size);
	g_io_us += sceKernelGetSystemTimeLow() - t0;
	g_reads++;
	if (n > 0) g_rbytes += (uint32_t)n;
	return n;
}

SceOff __wrap_sceIoLseek(SceUID fd, SceOff offset, int whence)
{
	uint32_t t0 = sceKernelGetSystemTimeLow();
	SceOff r = __real_sceIoLseek(fd, offset, whence);
	g_io_us += sceKernelGetSystemTimeLow() - t0;
	g_seeks++;
	return r;
}

int __wrap_sceIoClose(SceUID fd)
{
	uint32_t t0 = sceKernelGetSystemTimeLow();
	int r = __real_sceIoClose(fd);
	g_io_us += sceKernelGetSystemTimeLow() - t0;
	g_closes++;
	return r;
}

void c10_run(void)
{
	static uint8_t buf[4096] __attribute__((aligned(64)));
	char path[300];
	memset(&g_c10, 0, sizeof g_c10);
	snprintf(path, sizeof path, "%sEBOOT.PBP", g_dir);
	progress("C10: Memory Stick I/O counters (reads only)...");

	uint32_t o0 = g_opens, c0 = g_closes, r0 = g_reads, s0 = g_seeks, b0 = g_rbytes;
	float ms[10];
	for (int i = 0; i < 10; i++) {
		uint32_t t0 = now_us();
		SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
		if (fd >= 0) sceIoClose(fd);
		ms[i] = (float)((now_us() - t0) / 1000.0);
		if (fd < 0) { g_c10.file_rc = fd; break; }
	}
	if (g_c10.file_rc < 0) {
		log_printf("--- C10 Memory Stick I/O ---\nC10 cannot open %s: 0x%08X\n", path, (unsigned)g_c10.file_rc);
		return;
	}
	Stats st;
	stats_f(ms, 10, &st);
	g_c10.open_ms_p50 = st.p50;
	g_c10.open_ms_max = st.max;

	SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	uint32_t got = 0;
	uint32_t t0 = now_us();
	for (;;) { int n = sceIoRead(fd, buf, sizeof buf); if (n <= 0) break; got += (uint32_t)n; }
	uint32_t t = now_us() - t0;
	g_c10.file_size = got;
	g_c10.read_mib_s = t ? got / 1.048576 / t : 0;
	sceIoLseek(fd, 0, PSP_SEEK_SET);
	for (;;) { int n = sceIoRead(fd, buf, sizeof buf); if (n <= 0) break; got += (uint32_t)n; }
	g_c10.bytes_expected = got;

	g_c10.opens = g_opens - o0;
	g_c10.closes = g_closes - c0;
	g_c10.reads = g_reads - r0;
	g_c10.seeks = g_seeks - s0;
	g_c10.bytes = g_rbytes - b0;

	/* the wrap's own cost on a cheap call, 1000 each, best of 5 */
	uint32_t bw = 0xFFFFFFFFu, br = 0xFFFFFFFFu;
	for (int r = 0; r < 5; r++) {
		uint32_t a = now_us();
		for (int i = 0; i < 1000; i++) g_sink += (uint32_t)sceIoLseek(fd, 0, PSP_SEEK_CUR);
		uint32_t x = now_us() - a;
		if (x < bw) bw = x;
		a = now_us();
		for (int i = 0; i < 1000; i++) g_sink += (uint32_t)__real_sceIoLseek(fd, 0, PSP_SEEK_CUR);
		x = now_us() - a;
		if (x < br) br = x;
	}
	g_c10.wrap_ns = bw;           /* us per 1000 calls = ns per call */
	g_c10.real_ns = br;
	sceIoClose(fd);
	g_c10.have = 1;

	log_printf("--- C10 Memory Stick I/O (reads of %s only) ---\n", path);
	log_printf("C10 open+close x10: p50 %.2f ms, max %.2f ms\n", g_c10.open_ms_p50, g_c10.open_ms_max);
	log_printf("C10 counted: opens %u (expected 11), closes %u (expected 10 before the read pass), reads %u, seeks %u, "
	           "bytes %u (the reads returned %u); file %u B, first pass %.2f MiB/s in 4 KB reads\n",
	           (unsigned)g_c10.opens, (unsigned)g_c10.closes, (unsigned)g_c10.reads, (unsigned)g_c10.seeks,
	           (unsigned)g_c10.bytes, (unsigned)g_c10.bytes_expected, (unsigned)g_c10.file_size, g_c10.read_mib_s);
	log_printf("C10 sceIoLseek(SEEK_CUR): wrapped %.0f ns, real %.0f ns, wrap cost %.0f ns\n", g_c10.wrap_ns,
	           g_c10.real_ns, g_c10.wrap_ns - g_c10.real_ns);
}
