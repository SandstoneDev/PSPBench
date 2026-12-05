/*
 * The test plan: every row of the results table, in the order it runs.
 *
 * Each row names the function that measures it and the parameters that make it
 * different from its neighbours. IDs and descriptions are also the log's keys, so
 * keep them stable: results from different builds are compared by ID.
 *
 * The order matters a little: the open tests run first, before anything else has
 * touched the card since the PSP was switched on, and the writes run last.
 */
#include <string.h>
#include "msbench.h"

#define KiB 1024u
#define MiB (1024u * 1024u)

Row g_rows[] = {
	/* ---------------- page 1: what an open costs ---------------- */
	{ .id = "O1",  .desc = "sceIoOpen+Close hit",   .run = test_open, .api = API_SCEIO, .variant = OPEN_SMALL },
	{ .id = "O2",  .desc = "fopen+fclose hit",      .run = test_open, .api = API_STDIO, .variant = OPEN_SMALL },
	{ .id = "O3",  .desc = "sceIoOpen miss",        .run = test_open, .api = API_SCEIO, .variant = OPEN_MISSING },
	{ .id = "O4",  .desc = "fopen miss",            .run = test_open, .api = API_STDIO, .variant = OPEN_MISSING },
	{ .id = "O5",  .desc = "sceIoOpen depth+3",     .run = test_open, .api = API_SCEIO, .variant = OPEN_DEPTH3 },
	{ .id = "O6",  .desc = "sceIoOpen depth+6",     .run = test_open, .api = API_SCEIO, .variant = OPEN_DEPTH6 },
	{ .id = "O7",  .desc = "open 384dir, first32",  .run = test_open_in_big_dir, .variant = DIR_FIRST_32 },
	{ .id = "O8",  .desc = "open 384dir, last32",   .run = test_open_in_big_dir, .variant = DIR_LAST_32 },
	{ .id = "O9",  .desc = "sceIoGetstat hit",      .run = test_getstat, .variant = STAT_HIT },
	{ .id = "O10", .desc = "sceIoGetstat miss",     .run = test_getstat, .variant = STAT_MISS },
	{ .id = "O11", .desc = "Dopen+Dread 384 dir",   .run = test_list_dir },
	{ .id = "O12", .desc = "sceIoOpenAsync+Wait",   .run = test_open_async },

	/* ---------------- page 1: sequential reads ---------------- */
	{ .id = "MC",   .desc = "mscache window probe",  .run = test_mscache_probe },
	{ .id = "S512", .desc = "sceIoRead seq 512B",    .run = test_seq_read, .size = 512 },
	{ .id = "S2K",  .desc = "sceIoRead seq 2K",      .run = test_seq_read, .size = 2 * KiB },
	{ .id = "S4K",  .desc = "sceIoRead seq 4K",      .run = test_seq_read, .size = 4 * KiB },
	{ .id = "S16K", .desc = "sceIoRead seq 16K",     .run = test_seq_read, .size = 16 * KiB },
	{ .id = "S32K", .desc = "sceIoRead seq 32K",     .run = test_seq_read, .size = 32 * KiB },
	{ .id = "S64K", .desc = "sceIoRead seq 64K",     .run = test_seq_read, .size = 64 * KiB },
	{ .id = "S128", .desc = "sceIoRead seq 128K",    .run = test_seq_read, .size = 128 * KiB },
	{ .id = "S256", .desc = "sceIoRead seq 256K",    .run = test_seq_read, .size = 256 * KiB },
	{ .id = "S1M",  .desc = "sceIoRead seq 1M",      .run = test_seq_read, .size = 1 * MiB },
	{ .id = "S64U", .desc = "seq 64K, buf+1 unalgn", .run = test_seq_read, .size = 64 * KiB, .variant = BUFFER_ODD_ADDRESS },
	/* stdio: 4 KB freads, with newlib's default buffer (size 0) or a setvbuf buffer */
	{ .id = "F0",   .desc = "fread 4K, stdio dflt",  .run = test_seq_fread, .size = 0 },
	{ .id = "F4K",  .desc = "fread 4K, vbuf 4K",     .run = test_seq_fread, .size = 4 * KiB },
	{ .id = "F32K", .desc = "fread 4K, vbuf 32K",    .run = test_seq_fread, .size = 32 * KiB },
	{ .id = "F256", .desc = "fread 4K, vbuf 256K",   .run = test_seq_fread, .size = 256 * KiB },

	/* ---------------- page 2: random access ---------------- */
	{ .id = "R1K",  .desc = "rand seek+read 1K",     .run = test_random_read, .size = 1 * KiB,  .page = 1 },
	{ .id = "R4K",  .desc = "rand seek+read 4K",     .run = test_random_read, .size = 4 * KiB,  .page = 1 },
	{ .id = "R16K", .desc = "rand seek+read 16K",    .run = test_random_read, .size = 16 * KiB, .page = 1 },
	{ .id = "R64K", .desc = "rand seek+read 64K",    .run = test_random_read, .size = 64 * KiB, .page = 1 },
	{ .id = "K",    .desc = "sceIoLseek only",       .run = test_seek_only, .page = 1 },
	/* stdio random 4 KB reads with a stdio buffer of `size` (0 = unbuffered) */
	{ .id = "Q256", .desc = "fseek+fread4K vb256K",  .run = test_random_fread, .size = 256 * KiB, .page = 1 },
	{ .id = "Q32K", .desc = "fseek+fread4K vb32K",   .run = test_random_fread, .size = 32 * KiB,  .page = 1 },
	{ .id = "Q4K",  .desc = "fseek+fread4K vb4K",    .run = test_random_fread, .size = 4 * KiB,   .page = 1 },
	{ .id = "QNB",  .desc = "fseek+fread4K nobuf",   .run = test_random_fread, .size = 0,         .page = 1 },

	/* ---------------- page 2: async reads (main thread priority is 0x20) ---------------- */
	{ .id = "AS", .desc = "256K read, then work",  .run = test_async_read, .variant = ASYNC_OFF_SERIAL,       .page = 1 },
	{ .id = "AD", .desc = "async, default pri",    .run = test_async_read, .variant = ASYNC_DEFAULT_PRIORITY, .page = 1 },
	{ .id = "AH", .desc = "async, pri 0x10 (hi)",  .run = test_async_read, .variant = ASYNC_SET_PRIORITY, .priority = 0x10, .page = 1 },
	{ .id = "AL", .desc = "async, pri 0x30 (lo)",  .run = test_async_read, .variant = ASYNC_SET_PRIORITY, .priority = 0x30, .page = 1 },

	/* ---------------- page 2: reads while something else is busy ---------------- */
	{ .id = "LG", .desc = "seq 64K + GE load",     .run = test_read_under_ge_load,  .page = 1 },
	{ .id = "LC", .desc = "seq 64K + CPU hog",     .run = test_read_under_cpu_load, .page = 1 },

	/* ---------------- page 2: writes (only inside data/) ---------------- */
	{ .id = "W512", .desc = "write new, 512B blk",   .run = test_write, .size = 512,      .page = 1 },
	{ .id = "W2K",  .desc = "write new, 2K blk",     .run = test_write, .size = 2 * KiB,  .page = 1 },
	{ .id = "W32K", .desc = "write new, 32K blk",    .run = test_write, .size = 32 * KiB, .page = 1 },
	{ .id = "W256", .desc = "write new, 256K blk",   .run = test_write, .size = 256 * KiB, .page = 1 },
	{ .id = "W1M",  .desc = "write new, 1M blk",     .run = test_write, .size = 1 * MiB,  .page = 1 },
	{ .id = "WO",   .desc = "overwrite, 256K blk",   .run = test_write, .size = 256 * KiB, .variant = WRITE_OVERWRITE, .page = 1 },
	{ .id = "WF",   .desc = "fwrite 4K, new file",   .run = test_fwrite,        .page = 1 },
	{ .id = "WC",   .desc = "create+close+remove",   .run = test_create_remove, .page = 1 },
};

const int g_row_count = (int)(sizeof(g_rows) / sizeof(g_rows[0]));

Row *row_by_id(const char *id)
{
	int i;
	for (i = 0; i < g_row_count; ++i)
		if (strcmp(g_rows[i].id, id) == 0)
			return &g_rows[i];
	return NULL;
}

void row_fail(Row *row, int code)
{
	if (row->err == 0)
		row->err = code ? code : ERR_SHORT;
}

void row_run_done(Row *row, int k, unsigned int us)
{
	row->us[k] = us;
	row->runs_done = k + 1;
}
