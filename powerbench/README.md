# POWERBENCH - battery drain and stability at each CPU clock

Status: **build 1 ran on a PSP-3008** (fw 6.61 ARK) at 222, 333 and ARK "443" (454 MHz), plus a 15-minute stress run
at 454 and a run under an experimental third-party overclock plugin (366 MHz). Every build shows its number in the
XMB title (`POWERBENCH b1 - battery and stability at each clock`) and in every log block.

## Results (PSP-3008)

**Stability: 0 errors in every run.** The measured CPU clock held at 330.3–330.5 MHz (333), 219.5–220.2 (222),
451.3–454.3 ("443", stress included) and 366.3–366.5 (the plugin). The 15-minute stress run at 454 MHz repeated each
CPU loop 8480 times, checked 12 391 GE CRC frames and verified 4240 MB of memory. Tables and screenshots:
[report §8](../docs/REPORT.md#8-clocks-stability-at-each-clock-and-how-the-pll-sets-it). Raw log:
[results/powerbench/](../results/powerbench/).

**Battery figures are withheld.** The test console's battery is a third-party pack. It reports a capacity of 1790 mAh
that is not real and a constant temperature, and `scePowerGetBatteryElec` returned the same value (−224, source `P`)
in every sample. So no current, mAh or battery-life figure from these runs is published; the log keeps the raw
readings. The battery part of this program still needs a run on an original Sony battery.

The question behind it: before ARK's "443" overclock is recommended to port developers, what does it cost and
is it safe? ARK "443" really runs the CPU at about 454 MHz (MEBENCH b5). POWERBENCH measures, at one clock per
launch (222, 333, or the clock ARK set):

1. **the battery cost**: current, voltage, temperature and capacity, as the power service reports them, while the
   PSP idles, loads the CPU, loads the GE, or loads everything;
2. **stability**: every workload produces a checksum. A checksum that differs from the reference is an error.
   It counts errors; it does not time anything.

**User mode only.** No kernel PRX, no kubridge, no hardware register access, no Media Engine. It uses only these
user-mode pspsdk libraries: psppower, pspdisplay, pspge/pspgu, pspctrl, pspwlan, pspiofilemgr and libpspdebug's
text screen. It needs no kernel review.

## What it measures

| Phase | Load | How |
|---|---|---|
| REF | the references | before the clock is changed: integer, FPU and VFPU loops twice and the GE test scene twice; then once more at the chosen clock |
| P0 | idle | display on, main thread asleep in `sceDisplayWaitVblankStart` |
| P1 | CPU | integer + FPU + VFPU checksum loops on the main thread, one after another, nonstop |
| P2 | GE | 16 full-screen textured, alpha-blended sprites per frame (about 2 Mpixels), drawn back to back into an off-screen buffer. The CPU sleeps in `sceGuSync`, except for reading one CRC test frame every 8 frames |
| P3 | full | P1's loops + P2's GE frames + the memory pattern test, together |
| STRESS | full, long | P3 for 15 minutes (hold TRIANGLE at launch) |

Each power phase lasts 180 s. The battery is sampled every 2 s into RAM. The first 20 s are logged but left out of
the means, because the reading lags behind a change of load. All three numbers are in `powerbench.h`.

Per phase:

- the mean, min and max current;
- the mean voltage;
- the temperature at the start and end;
- the RemainCapacity drop in mAh;
- the current derived independently from the RemainCapacity slope (least squares, mAh/h = mA);
- the projected hours on a full battery (FullCapacity / mean current).

When Elec gives no usable reading, the current comes from the slope, and the program says so.

### Battery readings

These are all the readings pspsdk's `psppower.h` declares. Every one is logged raw, and a negative value is the
power service's error code, logged as it is:

- `scePowerIsPowerOnline`, `scePowerIsBatteryCharging`, `scePowerIsLowBattery`;
- `scePowerGetBatteryLifePercent` (%);
- `scePowerGetBatteryLifeTime` (minutes);
- `scePowerGetBatteryRemainCapacity` and `scePowerGetBatteryFullCapacity` (mAh);
- `scePowerGetBatteryVolt` (mV);
- `scePowerGetBatteryTemp` (°C);
- `scePowerGetBatteryElec` (current).

Sony's runtime documentation (Power Reference 6.6.0) covers only the online, charging, low, percent and lifetime
calls. Volt, Temp, the capacities and Elec are undocumented, so this program has to confirm their units.

`scePowerGetBatteryElec` is declared `int f(void)` in pspsdk, with the note "crashes PSP in usermode". That is what
happens when a function that writes its result through a pointer is called without one. POWERBENCH calls it with a
valid pointer to a sentinel word:

- if it is the pointer form, the word changes (source `P` in the log);
- if it is the plain form, the pointer is ignored and the return value is the reading (source `R`).

The sign convention is unknown. The mean keeps the raw sign, and the projection uses the magnitude. On the summary
page, the Elec/slope ratio checks the units: near 1.00 means Elec is in mA.

The backlight level cannot be read in user mode, because `sceImposeGetParam` is a kernel export. Instead, the check
screen tells the owner to set a fixed brightness. The position of the Wi-Fi switch (`sceWlanGetSwitchState`) is
logged and shown. `scePowerTick(PSP_POWER_TICK_ALL)` runs every sample, so the backlight never dims and the PSP
never auto-sleeps.

### Stability checks

| Test | Workload | Reference |
|---|---|---|
| int | 200000 iterations of xorshift32 + multiply + two unsigned divisions + rotate (`kernels.h`) | **host constant** `REF_INT_CONST`, computed by `tools/refcalc.c` from the same source. Integer arithmetic is exact, so any mismatch is an error |
| fpu | 100000 iterations of a bounded chain of mul, add, sqrt, div and int->float, every value hashed bit for bit (`kernels.h`) | the first result of the run. Also compared with the host IEEE constant `REF_FPU_CONST`, for information: a mismatch in every repeat is a systematic rounding difference, not an error |
| vfpu | 60000 iterations of `vmmul.q` x2 + `vdot.q` + `vadd.s` on an orthogonal matrix: one inline-asm block, documented in `work_cpu.c`, on a main thread created with `THREAD_ATTR_VFPU` | the first result of the run (no host model of the VFPU) |
| ge | a 256x256 8888 scene: an opaque clear and 400 textured, Gouraud-coloured, alpha-blended triangles (bilinear, fixed seed), CRC-32 read through the uncached VRAM alias after `sceGuSync` | the first CRC of the run |
| mem | 16 MB from the user partition (less if `sceKernelMaxFreeMemSize` - 1 MB is smaller). A pseudo-random pattern that depends on the word index and the pass. Cached writes + writeback-invalidate; the verify reads through the uncached alias on even passes, and cached after invalidate on odd passes | the pattern; each wrong 32-bit word counts |

The references are computed at the boot clock, **before** the clock is changed. That is the safest point available.
When the PSP starts from the XMB, the boot clock is normally 222 MHz. With ARK's fixed `cpuclock` it is already the
ARK clock, which the log shows. The first failing repeat of each test is kept, with its value. The first 8 bad
memory words are kept, with their address, the value read and the value expected.

### Clock

The clock is chosen by a button **held** while the program starts, as in MEBENCH, and set once:

- nothing: `scePowerSetClockFrequency(333, 333, 166)`;
- SQUARE: `(222, 222, 111)`;
- R: the clocks are not touched. This is the ARK "443" run.

Add TRIANGLE to any of them (or hold TRIANGLE alone, for 333) to choose the long stress mode instead of the phases.

The real CPU clock is measured, never read from a getter. Two loops of 64 and 128 dependent `addu` per iteration
are timed against the 1 MHz system timer; the difference, divided by 64, is one cycle (as MEBENCH S1). It is
measured at boot, after the clock change, after every phase, and every 30 s in the stress run (with the GE paused
for those 0.2 s). If it differs from the request by more than 3%, a red WARNING appears: ARK's fixed `cpuclock`
silently overrides `scePowerSetClockFrequency`. In the R run, the measured clock against the getter (which says
333 under ARK "443") gets a yellow note.

### Log

`<EBOOT dir>/powerbench_log.txt`, appended; every run starts with `=== POWERBENCH build N normal|STRESS ===`.
The log is kept in RAM and written with one open/write/close:

- after the launch checks;
- at the end of each phase;
- in the stress run, once per minute.

The card is never written during a measured window, so a crash or a power-off loses only the phase in progress.
Per phase:

- one `;`-separated line per sample, with every raw reading;
- the summary lines (`P1 elec ...`, `P1 slope_mA=... current_mA=... hours_full=...`);
- the error counts (`P1 errors: int=0/412 ...`);
- any `FIRST FAIL` / `MEM BAD WORD` lines.

In the stress run there is one line every 30 s: time, current, voltage, temperature, percent, remaining
capacity, AC, the measured clock, and the cumulative errors per test.

### Pages

After the run (as MEBENCH b9):

1. summary: the real clock, the battery, the phase table (mA, hours, °C, mAh drop) and the total errors in large
   green or red digits;
2. phase details (the stress timeline in a stress run);
3. stability: checksums, the host constants, repeats, errors per test and per phase, the first failing repeat;
4. how to run it.

L/R turns pages. SELECT saves `shotNNN.bmp` next to the EBOOT, with one `sceIoWrite`. X or HOME exits.

## Build

```
bash powerbench/build.sh                     # Linux / WSL, pspdev in $HOME/pspdev
MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/powerbench/build.sh   # from Git Bash on Windows
```

The script:

- builds `tools/refcalc.c` with the host gcc and stops if the constants in `powerbench.h` are stale;
- builds `EBOOT.PBP`;
- writes `MD5SUMS.txt`.

`SMOKE=1` also builds `EBOOT_smoke.PBP` (`-DPOWERBENCH_SMOKE`), an emulator-only build. It:

- runs 6 s phases, ignores AC, and runs an 8 s stress after the phases;
- saves a screenshot of every page, then exits.

Never deploy it. The icon comes from `python make_icons.py` (PIL). The build number is `BUILD_NUM` in
`powerbench.h`; bump it by hand when the source changes.

## Run on the PSP (owner)

ARK's own CPU clock setting can override `scePowerSetClockFrequency`. Set it to default for the 222 and 333 runs,
and to "443" only for the R run.

1. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/POWERBENCH/`.
2. Charge the battery above 80%. Then **unplug the charger** and wait about 10 s before you start: right after AC
   changes, the power service answers "detecting" for a moment.
3. Set a **fixed brightness**, the same level for every run (the program cannot read it). Switch **Wi-Fi off**.
   No headphones, USB or UMD changes during a run.
4. Run 1, **plain**: start POWERBENCH from the XMB holding nothing (333 MHz). On the check screen, check that it says
   ON BATTERY and that there is no red line, then press START. Do not touch the PSP for about 13 minutes. The results
   pages appear; press SELECT on each page for screenshots, then X.
5. Run 2: start it again holding **SQUARE** (222 MHz). Same steps.
6. Run 3: set ARK's CPU clock to "443", start it holding **R**. Same steps. The yellow NOTE line saying the getter
   reports 333 is expected here.
7. Optional, the long stress at 454: ARK still at "443", start it holding **R + TRIANGLE**. START, then about
   16 minutes. It can run on AC, but then the current is not the battery's.
8. Bring back `ms0:/PSP/GAME/POWERBENCH/powerbench_log.txt` (every run appends to it) and the `shotNNN.bmp` files.

The three runs take about 40 minutes and 30-40% of the battery. Each run logs its start voltage and percentage,
because the current at the same load rises a little as the voltage falls. Run them back to back and in this order,
or recharge between runs.

Success by eye:

- the summary page shows a phase table with a current in every row;
- `ERRORS 0` in large green digits;
- no red WARNING line in the 222 and 333 runs.

If the PSP freezes, hold POWER for 10 s, then bring back the log: the finished phases are in it.

## What the console runs answered, and what is still open

Answered by the PSP-3008 runs:

- **Elec** is the pointer form (source `P` in every sample). On this console's third-party battery it returned −224
  in every sample of every run (`changes=0`), so its unit and sign stay unknown.
- **FPU and the host constant:** every repeat matched `REF_FPU_CONST` (`const misses: fpu=0`), so the Allegrex FPU
  gave the same bits as the host's IEEE arithmetic for this loop.
- **VFPU determinism:** every repeat gave 0x248CD36A, at every clock.
- **The GE CRC:** every checked frame gave 0xF08E3CF6, at every clock.
- **P2's GE duty:** `ge_short_frames` was 0 in every run.
- **The memory block size:** 16 MB (`mem_block=16777216`, 19 974 912 bytes free at launch).

Still open, and they need an original Sony battery:

- **Elec**: its sign while discharging, its unit (the Elec/slope ratio), how often it updates.
- **The units of Volt, Temp, Remain/FullCapacity and LifeTime** (undocumented by Sony), and whether RemainCapacity
  is fine enough for a 180 s slope.
- **The 20 s settle time**: how long the current takes to follow a change of load.
