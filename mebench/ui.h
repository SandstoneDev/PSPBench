/* ui.h - MEBENCH results pages (after the run): L/R page, SELECT screenshot, X / HOME exit. */
#ifndef MEBENCH_UI_H
#define MEBENCH_UI_H

#include <stdint.h>
#include "mebench.h"
#include "me_boot.h"

#define NOVAL (-1.0)

enum { MES_EMULATOR = 0, MES_NO_GATE, MES_SKIPPED, MES_RAN, MES_FAILED };

typedef struct Results {
	/* header */
	char clk_req[32];            /* "333/333/166", "as booted (R held)", ... */
	int clk_req_cpu;             /* requested CPU MHz, 0 = not touched */
	int clk_rc, model, getter_cpu, getter_bus;
	unsigned fw;
	int clock_warn;              /* 1 = measured CPU clock differs from the request / getter by > 3% */
	/* S1 / S2 */
	double sc_us[CH_COUNT], sc_mhz;
	double scop[3][3][2];        /* size x (WB, INV, WBINV) x (clean, dirty), us */
	double sc_all[2];
	/* R */
	int have_regs;
	MeRegs regs0, regs1;
	/* ME state */
	int me_state;
	char me_why[96];
	/* T0 */
	int t0_ok;
	uint32_t t0_kc[3], t0_al[3], t0_pk[3];   /* best, median, max (us) */
	double t0_kcall_us;
	/* T1 */
	int t1_ok;
	double me_us[CH_COUNT], me_mhz, count_mhz, count_min, count_max;
	/* T2 */
	int t2_ok;
	double t2_nop_us;
	double t2_echo[4][3];        /* back-off 0/64/1024/8192: median, p99, max (us) */
	uint32_t t2_delay[3][3];     /* DelayThread 0/1/100: median, p99, max (us) */
	uint32_t t2_pub[2][2];       /* [0] uncached, [1] cached+WB: median, max (us) */
	int t2_pub_bad[2];
	/* T3 */
	int t3_ok;
	double t3_chase[6][2];       /* 4K 16K 32K 256K 4M cached, 16K uncached: median, best (ns) */
	double t3_rd_c, t3_rd_u, t3_wr_c, t3_wr_u, t3_cp;   /* MB/s, median */
	int t3_cp_ok;
	/* T4 */
	int t4_ok;
	double t4_op[3][3][3];       /* (WB, INV, WBINV) x size x (not cached, clean, dirty), ns */
	double t4_all[3];
	int t4_probe_ok;
	uint32_t t4_p1[2], t4_p2[2];  /* [0] rule broken, [1] rule followed */
	int t4_p2_me_lost[2];
	/* build 10: T9d / ME Config */
	unsigned free_total_kb, free_max_kb;
	uint32_t me_config;
	int me_cache_ok;             /* Config says 16 KB 2-way I and D, as the stub assumes */
	/* T2e: method x job (0/50/500 us) x (median us, p99 us, % under 50 us) */
	int t2e_ok;
	uint32_t t2e[5][3][3];
	/* T9a verdict: [0] GE 2 MB mode, [1] GE 4 MB mode, [2] the W5'' = 7 rerun. 0 not run, 2 = 2 MB, 3 stalled /
	   faulted, 4 = 4 MB, 6 unclear, 7 inactive (reads 0, ignores writes) */
	int t9_verdict[3];
	int t9_ge_hw;                /* sceGeEdramGetHwSize, or < 0 */
	int t9_vram4;                /* T9c: 0 not run, 1 upper 2 MB real, 2 aliases */
	/* T10 (build 12): ME eDRAM chase ns (4K 16K 64K 1M window), uncached 16K; MiB/s read c/u, write c/u,
	   copy RAM->eDRAM, eDRAM->RAM; words changed after 5 s; independence 0 not run / 1 OK / 2 interference */
	int t10_ok, t10_indep;
	double t10_lat[5], t10_lat_u, t10_bw[6];
	uint32_t t10_drift;
	/* build 13: ME eDRAM liveness at P0 before SetSize(4 MB), P1 after it, P2 after the VRAM phase, P3 after
	   SetSize(2 MB): 0 not run, 1 live, 2 dead; revive: 0 not needed, 1 a fresh 7-start brought it back, 2 still dead */
	int t10_pt[4], t10_revive;
	/* pages 6-8: the T9d / E3 / T2e / T9 / T10 lines as logged */
#define P6_LINES 64
	char p6[P6_LINES][128];
	int p6_n;
} Results;

extern Results g_res;
extern char g_dir[256];

void results_init(void);
/* blocks: pages until X; returns when the user wants to exit */
void ui_results_loop(void);

#endif
