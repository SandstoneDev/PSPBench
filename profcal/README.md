# PROFCAL: what a PSP profiler costs

PROFCAL measures the parts a profiler is made of, on the console, before any profiler number is trusted:
- what a timestamp costs;
- what one zone costs;
- what `-finstrument-functions` hooks cost;
- whether a timer-driven sampler reports the right shares.

It is the first validation bench of the SandstoneProfiler v2 plan (`docs/PROFILER_V2_RESEARCH.md` in
[SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools), section 11). Build 1 ran tests C1, C2, C4 and C5. Build 2 adds C3, C7, C9, C10 and C11, and reworks C5 after build 1's
hardware run. Build 3 checks every clock change against the measured clock, adds a windowed clock probe to C11,
and speeds up the per-thread hooks.

**User mode only.** It uses no kernel PRX, no kubridge and no hardware register access.

## What it measures

| Test | Question | How |
|---|---|---|
| **C1** time sources, at 333 and at 222 MHz | What does a timestamp cost? How fine is it? Does it ever go back? | `sceKernelGetSystemTimeLow`, `…Wide`, `sceKernelGetSystemTime`, `sceRtcGetCurrentTick`, `sceKernelLibcClock`, `sceKernelLibcGettimeofday`, plus two references: an empty function call and `sceKernelGetThreadId`. Cost per call is measured over 1500 batches of ≥ 256 calls each and given as median and p99. A second pass makes 100,000 back-to-back reads of each source for resolution, repeats, backward steps and spread |
| **C2** zone cost | What does one profiler zone cost? | Variants: two timer reads; a minimal C zone with a 12-byte record; the same with an 8-byte record; 4 nested zones; a zone after a full D-cache flush; SandstoneProfiler's `prof::Scope` (copy in `sprof/`) with and without a capture. Each variant is also compared with a 1 ms calibration of the kind a profiler would run at init |
| **C4** hook cost | What does a `-finstrument-functions` hook pair cost? | The same tiny function built four ways: plain, empty hooks, shadow-stack hooks and timestamp hooks |
| **C3** compensation | Does subtracting the calibrated zone cost give back the true times? | A call tree of known cost (leaves of 1, 10 and 100 µs, 50 empty zones), zones on and off: raw and compensated times against the truth, and the A/B overhead against 65 × the calibrated zone cost |
| **C4** variant m | What do per-thread shadow stacks cost? | The hooks pick the thread's stack by the stack pointer's range |
| **C5** sampler | Does a shadow stack read by a VTimer interrupt give the right function shares, and what does a sample cost? | Functions of known cost against the sampled shares at 0.5 / 1 / 2 / 4 kHz, with a fixed period and with a randomized one (build 1 showed aliasing). A register-only workload and the handler's own time explain the cost per sample. Part 2: two threads and blocking waits. Build 1 showed that `sceKernelGetThreadId` fails inside the handler (0x80020064), so the running thread now comes from wait markers |
| **C7** thread run clocks | Do `sceKernelReferThreadRunStatus` run clocks match the truth? What do the status calls cost? | Measured over C5 part 2 against the threads' own timing |
| **C9** memory | Are allocation counters exact, and what do they cost? | `--wrap` of malloc, free, calloc, realloc and memalign: a known pattern, a deliberate leak, the wrap's cost, and the cost of `mallinfo` and the free-memory calls |
| **C10** Memory Stick I/O | Are I/O counters exact, and what does an open cost? | `--wrap` of `sceIoOpen/Read/Lseek/Close` on reads of PROFCAL's own EBOOT. It never writes |
| **C11** clock probe | Can a profiler trust its clock probe at init? | Three probes alone, then three with a busy higher-priority thread; a spread above 1% flags the result |

**The CP0 Count register is not tested.** No user-mode syscall reads it: uOFW exports
`sceKernelGetCpuClockCounter` only through `InterruptManagerForKernel`. `mfc0` is privileged.

## Run it

1. Set ARK's CPU clock to **333**. PROFCAL asks for 333, then 222, then 333 again, and measures each time.
   - ARK can swallow these requests: they return 0 and change nothing. Build 2 ran entirely at 220 MHz on a
     PSP-3008 with ARK's CPU clock on "default". From build 3 on, every request that was not applied is logged as
     `CLOCK NOT APPLIED` and shown in red on the summary page.
   - If the clock cannot change, C1 at 222 is skipped; the rest runs at the measured clock.
2. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/PROFCAL/`.
3. Launch **PROFCAL b3 - profiler calibration** and do not touch the PSP for about two minutes.
   - Do not press HOME and do not sleep the PSP until the results pages appear.
   - Optional buttons, held while the program starts:
     - **R**: keep the boot clock (no 222 run);
     - **L**: skip C5 part 2 (the syscalls inside the timer handler).
4. On the results pages, press L/R to change page and SELECT to save `shotNNN.bmp` next to the EBOOT.
   There are 11 pages; save each one.
5. Press X to exit.

**Results:** `profcal_log.txt` next to the EBOOT. It is written once after the tests and once more at
exit, and each run appends to it.

## Build

```sh
bash profcal/build.sh            # in WSL with pspdev in $HOME/pspdev
SMOKE=1 bash profcal/build.sh    # also EBOOT_smoke.PBP: the emulator boot check, never for the PSP
```

`build.sh` writes `EBOOT.PBP`, `PROFCAL.elf` and `MD5SUMS.txt`. Run `python make_icons.py` to regenerate
`ICON0.PNG`.

## Files

| File | What |
|---|---|
| `main.c` | Boot, clocks, run order, the single log write |
| `c1_timers.c` | C1 |
| `c2_zones.c` | C2 |
| `c2_sprof.cpp` | C2's bridge to `sprof/` |
| `c3_comp.c` | C3 |
| `c4_hooks.c` | C4 |
| `c5_sampler.c` | C5 (with C7) and the VTimer handler |
| `c9_mem.c`, `c10_io.c`, `c11_env.c` | C9, C10, C11 |
| `track.c` | The thread tracker (wait markers) and the per-thread shadow-stack hooks |
| `hooked.c` | Code built five times: plain, plus four instrumented builds whose hooks are renamed by `psp-objcopy` |
| `hooks.c` | The three hook implementations and the shadow stack |
| `work.c` | Timer, statistics, the spin loop |
| `clock.c` | The real CPU clock, from a timed `addu` chain |
| `log.c` | Log kept in RAM, written once |
| `ui.c` | Pages and screenshots |
| `sprof/` | SandstoneProfiler 615b9be: `sprof.cpp/.hpp`, the GE hook table |

## Results

- Build 1, PSP-3008 at 330.3 MHz: `results/profcal/profcal_log_psp3008_b1.txt`.
- Build 2, PSP-3008 at 220 MHz (the 333 request was not applied): `results/profcal/profcal_log_psp3008_b2.txt`.

The tables and the reading are in SandstonePSPTools `docs/PROFILER_V2_RESEARCH.md`, sections 11a and 11b.

**Only numbers from a real PSP count.** PPSSPP is used as a boot check only.
