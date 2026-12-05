/*
 * The log: <launch>/msbench_log.txt, one "=== MSBENCH build N ===" block appended per run.
 *
 * Written ONCE, at the end of the run, in one fopen/fclose. Writing to the card while
 * measuring it would disturb the measurement (and per-frame card writes are a known way
 * to stall a PSP). The format is semicolon-separated so a spreadsheet can open it; keep
 * the columns stable, results from different builds are compared by row ID.
 */
#include <pspkernel.h>
#include <psppower.h>
#include <pspsysmem.h>
#include <stdio.h>
#include "msbench.h"

unsigned int g_total_ms = 0;
int g_log_result = 0;

const char *row_status(const Row *row)
{
	if (row->err)
		return "ERR";
	if (row->bad)
		return "BAD";
	if (row->runs_done == 0)
		return "--";
	return "ok";
}

static void write_header(FILE *f)
{
	fprintf(f, "=== MSBENCH build %d ===\n", BUILD_NUM);
	fprintf(f, "argv0=%s\n", g_argv0);
	fprintf(f, "fw_devkit=0x%08X cpu_reported=%d bus_reported=%d keep_clocks=%d boot_cpu_loop_us=%u "
	           "(2M iterations x 5 cycles; ~30260us at 333MHz)\n",
	        (unsigned)sceKernelDevkitVersion(), scePowerGetCpuClockFrequencyInt(),
	        scePowerGetBusClockFrequencyInt(), g_keep_clocks, g_cpu_loop_us);
	fprintf(f, "devctl_rc=0x%08X cluster_bytes=%d sector_bytes=%d max_clusters=%u free_clusters=%u free_mib=%u\n",
	        (unsigned)g_card_query_rc, (int)(g_card.sectorSize * g_card.sectorCount), (int)g_card.sectorSize,
	        (unsigned)g_card.maxClusters, (unsigned)g_card.freeClusters, card_free_mib());
	fprintf(f, "data_created_this_session=%d create_err=0x%08X", g_data_created, (unsigned)g_data_create_err);
	if (g_data_created)
		fprintf(f, " create_big_us=%u (%.2f MiB/s) create_many_us_per_file=%u",
		        g_create_big_us, mib_per_s(BIG_FILE_SIZE, g_create_big_us), g_create_many_us / MANY_FILES);
	fprintf(f, "\n%s", g_ark_report);
	fprintf(f, "safety_trips=%d total_bench_ms=%u runs=%d\n", g_path_refusals, g_total_ms, RUNS);
}

static void write_row(FILE *f, const Row *row)
{
	int k;
	fprintf(f, "%s;%s;%d;%u", row->id, row->desc, row->ops, row->bytes);
	for (k = 0; k < RUNS; ++k)
		fprintf(f, ";%u", k < row->runs_done ? row->us[k] : 0);
	fprintf(f, ";%.1f;%.1f;%u;%.2f;%.2f;%s;0x%08X;%d;%s\n",
	        per_op(best_us(row), row->ops), per_op(median_us(row), row->ops), row->first_us,
	        row->bytes ? mib_per_s(row->bytes, best_us(row)) : 0.0,
	        row->bytes ? mib_per_s(row->bytes, median_us(row)) : 0.0,
	        row_status(row), (unsigned)row->err, row->bad, row->extra);
}

void write_log(void)
{
	FILE *f;
	int i, k;
	if (!g_paths_ok) {
		g_log_result = ERR_PATH_REFUSED;
		return;
	}
	f = fopen(g_log_path, "a");            /* the one file outside data/, at a path fixed in paths.c */
	if (!f) {
		g_log_result = -1;
		return;
	}
	write_header(f);
	fprintf(f, "id;desc;ops_per_run;bytes_per_run");
	for (k = 0; k < RUNS; ++k)
		fprintf(f, ";us_run%d", k);
	fprintf(f, ";best_us_op;median_us_op;first_us_op;mib_s_best;mib_s_median;status;err;bad;extra\n");
	for (i = 0; i < g_row_count; ++i)
		write_row(f, &g_rows[i]);
	fprintf(f, "\n");
	fclose(f);
	g_log_result = 1;
}
