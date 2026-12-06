/*
 * battery.c - battery readings and the statistics of one phase.
 *
 * Every reading pspsdk's psppower.h declares is taken, raw:
 *   scePowerIsPowerOnline, scePowerIsBatteryCharging, scePowerIsLowBattery,
 *   scePowerGetBatteryLifePercent (%), scePowerGetBatteryLifeTime (minutes),
 *   scePowerGetBatteryRemainCapacity / FullCapacity (mAh), scePowerGetBatteryVolt (mV),
 *   scePowerGetBatteryTemp (deg C), scePowerGetBatteryElec (current).
 * Only the first five are commonly documented; Volt,
 * Temp, the capacities and Elec are not, so their units are what this program has to
 * confirm on the console. A negative value is an error code from the power service (e.g.
 * "detecting" right after the AC state changes) and is logged as it is.
 *
 * scePowerGetBatteryElec: pspsdk declares it `int f(void)` with the note "crashes PSP in
 * usermode", which is what happens when a function that writes its result through a pointer
 * argument is called without one. We do not know which form the firmware has, so we call it
 * with a valid pointer to a sentinel word in a0: if it is the pointer form, the word changes and
 * the return value is a status; if it is the plain form, a0 is ignored and the return value is
 * the reading. Both raw values are logged; the chosen one is marked P or R. The sign convention
 * is unknown too: the mean keeps the raw sign, and the projection uses its magnitude.
 *
 * Cross-check: the current is also derived from the RemainCapacity slope over the phase (least
 * squares), independently of Elec. The ratio of the two tells whether Elec is in mA.
 */
#include <pspkernel.h>
#include <psppower.h>
#include <string.h>
#include "powerbench.h"

#define ELEC_SENTINEL 0x7EADBEEF

PhaseStats g_ps[PH_COUNT];
static int g_elec_word __attribute__((aligned(4)));

/* The stub, called as `int f(int *)`. Through a volatile pointer set at run time, so the compiler
 * does not see a call through a mismatched type (which GCC may replace with a trap). */
typedef int (*ElecPtrFn)(int *);
static ElecPtrFn volatile g_elec_fn;

static void elec_fn_init(void)
{
	if (!g_elec_fn) g_elec_fn = (ElecPtrFn)(uintptr_t)scePowerGetBatteryElec;
}

static int plausible_ma(int v) { return v > -20000 && v < 20000; }

void battery_read(Sample *s, uint32_t t_ms)
{
	memset(s, 0, sizeof *s);
	s->t_ms = t_ms;
	s->online = scePowerIsPowerOnline();
	s->charging = scePowerIsBatteryCharging();
	s->low = scePowerIsLowBattery();
	s->pct = scePowerGetBatteryLifePercent();
	s->life_min = scePowerGetBatteryLifeTime();
	s->remain = scePowerGetBatteryRemainCapacity();
	s->full = scePowerGetBatteryFullCapacity();
	s->volt = scePowerGetBatteryVolt();
	s->temp = scePowerGetBatteryTemp();
	elec_fn_init();
	g_elec_word = ELEC_SENTINEL;
	s->elec_rc = g_elec_fn(&g_elec_word);   /* see the note at the top */
	s->elec_ptr = g_elec_word;
	if (s->elec_ptr != ELEC_SENTINEL && plausible_ma(s->elec_ptr)) { s->elec = s->elec_ptr; s->elec_src = 'P'; }
	else if (s->elec_ptr == ELEC_SENTINEL && plausible_ma(s->elec_rc)) { s->elec = s->elec_rc; s->elec_src = 'R'; }
	else { s->elec = ELEC_NONE; s->elec_src = '-'; }
}

void battery_log_header(void)
{
	log_printf("t_ms;online;charging;low;pct;life_min;remain_mAh;full_mAh;volt_mV;temp_C;elec_rc;elec_ptr;elec;src;used\n");
}

void battery_log_sample(const Sample *s)
{
	log_printf("%u;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;0x%08X;%d;%c;%d\n", (unsigned)s->t_ms, s->online, s->charging, s->low,
	           s->pct, s->life_min, s->remain, s->full, s->volt, s->temp, s->elec_rc, (unsigned)s->elec_ptr,
	           s->elec == ELEC_NONE ? 0 : s->elec, s->elec_src, s->settled);
}

void battery_stats(const Sample *s, int n, PhaseStats *ps)
{
	double mhz_end = ps->mhz_end;
	int aborted = ps->aborted;
	memset(ps, 0, sizeof *ps);
	ps->mhz_end = mhz_end;
	ps->aborted = aborted;
	ps->n = n;
	ps->elec_src = '-';
	if (n <= 0) return;
	ps->temp_start = s[0].temp;
	ps->temp_end = s[n - 1].temp;
	ps->remain_start = s[0].remain;
	ps->remain_end = s[n - 1].remain;
	ps->pct_start = s[0].pct;
	ps->pct_end = s[n - 1].pct;
	ps->life_start = s[0].life_min;
	ps->life_end = s[n - 1].life_min;
	ps->full = s[n - 1].full;
	ps->seconds = s[n - 1].t_ms / 1000.0;

	double vsum = 0, esum = 0, st = 0, sr = 0, stt = 0, str = 0;
	int vn = 0, rn = 0, prev = ELEC_NONE, any_nonzero = 0;
	ps->elec_min = 1e9;
	ps->elec_max = -1e9;
	for (int i = 0; i < n; i++) {
		const Sample *x = &s[i];
		if (x->online > 0) ps->ac_seen = 1;
		if (x->charging > 0) ps->charging_seen = 1;
		if (x->low > 0) ps->low_seen = 1;
		if (!x->settled) continue;
		ps->n_used++;
		if (x->volt > 0) { vsum += x->volt; vn++; }
		if (x->elec != ELEC_NONE) {
			esum += x->elec;
			ps->elec_n++;
			if (x->elec < ps->elec_min) ps->elec_min = x->elec;
			if (x->elec > ps->elec_max) ps->elec_max = x->elec;
			if (x->elec < 0) ps->elec_neg++;
			if (x->elec > 0) ps->elec_pos++;
			if (x->elec != 0) any_nonzero = 1;
			if (prev != ELEC_NONE && x->elec != prev) ps->elec_changes++;
			prev = x->elec;
			ps->elec_src = x->elec_src;
		}
		if (x->remain > 0) {
			double t = x->t_ms / 3600000.0;   /* hours */
			st += t; sr += x->remain; stt += t * t; str += t * x->remain; rn++;
		}
	}
	if (vn) ps->volt_mean = vsum / vn;
	if (ps->elec_n && any_nonzero) ps->elec_mean = esum / ps->elec_n;
	else { ps->elec_n = 0; ps->elec_min = ps->elec_max = 0; }
	if (rn >= 2) {
		double den = rn * stt - st * st;
		if (den > 0) ps->slope_ma = -(rn * str - st * sr) / den;   /* mAh per hour = mA; drain > 0 */
	}
	if (ps->elec_n) {
		ps->cur_ma = ps->elec_mean < 0 ? -ps->elec_mean : ps->elec_mean;
	} else if (ps->slope_ma > 0) {
		ps->cur_ma = ps->slope_ma;
		ps->cur_from_slope = 1;
	}
	if (ps->cur_ma > 0 && ps->full > 0) ps->hours = ps->full / ps->cur_ma;
	if (ps->slope_ma > 0 && ps->full > 0) ps->hours_slope = ps->full / ps->slope_ma;
}

void battery_log_stats(int phase, const PhaseStats *ps)
{
	log_printf("%s battery: samples=%d used=%d (settle %d s) seconds=%.1f ac_seen=%d charging_seen=%d low_seen=%d aborted=%d\n",
	           g_phase_name[phase], ps->n, ps->n_used, SETTLE_SECONDS, ps->seconds, ps->ac_seen, ps->charging_seen,
	           ps->low_seen, ps->aborted);
	if (ps->elec_n)
		log_printf("%s elec (raw sign, source %c): mean=%.1f min=%.0f max=%.0f n=%d neg=%d pos=%d changes=%d\n",
		           g_phase_name[phase], ps->elec_src, ps->elec_mean, ps->elec_min, ps->elec_max, ps->elec_n, ps->elec_neg,
		           ps->elec_pos, ps->elec_changes);
	else
		log_printf("%s elec: UNAVAILABLE (no non-zero reading) - current from the RemainCapacity slope\n", g_phase_name[phase]);
	log_printf("%s volt_mean_mV=%.0f temp_C=%d->%d remain_mAh=%d->%d (drop %d) full_mAh=%d pct=%d->%d life_min=%d->%d\n",
	           g_phase_name[phase], ps->volt_mean, ps->temp_start, ps->temp_end, ps->remain_start, ps->remain_end,
	           ps->remain_start - ps->remain_end, ps->full, ps->pct_start, ps->pct_end, ps->life_start, ps->life_end);
	log_printf("%s slope_mA=%.1f current_mA=%.1f (%s) hours_full=%.2f hours_slope=%.2f elec/slope=%.2f clock_after_MHz=%.1f\n",
	           g_phase_name[phase], ps->slope_ma, ps->cur_ma, ps->cur_from_slope ? "slope" : "elec", ps->hours,
	           ps->hours_slope, (ps->elec_n && ps->slope_ma > 0) ? ps->cur_ma / ps->slope_ma : 0.0, ps->mhz_end);
}
