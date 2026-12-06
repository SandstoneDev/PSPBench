# MEBENCH - Media Engine benchmark, phase 1

MEBENCH measures the PSP's second CPU, the Media Engine (ME), on a real console: its clock, its memory latency and
bandwidth, the cost of starting it and of handing work to it, and what its caches do to shared data.

Status: **builds 5 and 9 ran on a PSP-3008 (fw 6.61 ARK, 2026-12-06, 9 runs, no fault): results in
[RESULTS.md](RESULTS.md)**. The ME core runs at the PLL, not at the main CPU's divided clock (331.35 MHz at 333,
454.07 under ARK "443", 331.34 at 333/166/166). Build 9 fixes the T3 bandwidth rows (build 5 printed 0.0 MB/s: a time
in µs divided as if it were seconds); the kernel and ME code have not changed since build 5. Every build shows its
number in the XMB title (`PSP_EBOOT_TITLE = MEBENCH b$(BUILD_NUM)`).

Only numbers from a real PSP count. PPSSPP does not emulate the Media Engine: there MEBENCH runs the main-CPU rows only.
Screenshots saved by the PSP itself: [../screenshots/mebench/](../screenshots/mebench/). Raw log:
[../results/mebench/](../results/mebench/).

## Safety (read this before running it)

MEBENCH is the only program in PSPBench that runs code in kernel mode. Know what it does first:

- **It takes over the Media Engine.** Through ARK's resident kubridge (`kuKernelCall`; no kernel module of its own) it
  writes the ME reset vector (0xBFC00000, 224 bytes) and holds or releases the ME with bit 2 of 0xBC10004C. From the
  ME it writes 0xBC100040 = 2, 0xBC100050 = 6 and 0xBC100004 = 0xFFFFFFFF, the same values as the ME bring-ups it is
  derived from. The complete list is in "Kernel / hardware writes" below.
- **It never touches flash, NAND, IdStorage, syscon or KIRK, and never writes the PLL or the clock dividers** (it
  only reads them). Two build-time checks
  (`tools/stub_check.py`, `tools/me_check.py`) fail the build if hardware addresses appear outside the reviewed
  functions, and `tools/mutate_checks.sh` shows that the checks catch planted violations.
- **Power the PSP fully off after a run** (hold the POWER switch, not sleep) before you play music or video or use
  sleep mode. The firmware's own ME program is replaced for the session; MEBENCH holds off sleep while it runs and
  leaves the ME parked in reset when it exits.
- **The ME part only runs if an empty file `me_on.txt` sits next to the EBOOT.** The release archive does not contain
  it: create it yourself once you have read this section. Without it, MEBENCH runs only the main-CPU rows.
- **Battery above 50 % or the AC adapter.**
- If the screen freezes: hold POWER for 10 s (or take the battery out), then delete `me_on.txt` with a card reader.

## What it measures

| Row | What | How |
|---|---|---|
| S1 | main CPU clock | dependent `addu` chains of 64 and 128 ops; the difference per op = 1 cycle; same for `add.s`, `mul.s`, `mult+mflo` |
| S2 | main CPU cache-op cost | `sceKernelDcache*Range` / `WritebackInvalidateAll`, clean and dirty lines |
| R | clock registers | 0xBC1000FC, 0xBC100068, 0xBC200000/04/08, 0xBC10004C - **read only**, before and after |
| T0 | ME start / park | 20 cycles: kernel call, release -> first heartbeat, exit request -> parked; `kuKernelCall` of an empty function |
| **T1** | **ME core clock** | the SAME chain code on the ME; the main CPU samples the ME's progress counter against its 1 MHz timer (200 ms windows, 3 per variant, edge-synchronised). Differential 128 vs 64 ops removes the loop overhead -> ME MHz. Also the ME CP0 Count rate and Count/core ratio |
| T2 | handoff | command issue -> ack; ping/pong with ME back-off 0/64/1024/8192; main CPU sleeping between polls (DelayThread 0/1/100); 4 KB publish cached+writeback vs uncached, verified |
| T3 | ME memory | pointer chase 4 K..4 MB cached, 16 K uncached (ns per load by the ME Count); 1 MB read cached/uncached, write cached+WB/uncached, copy |
| T4 | ME coherency | hit-WB / hit-INV / hit-WBINV / index-WBINV-all cost (not cached / clean / dirty); probes: stale read, lost update |

Not in this build (plan T5-T7: contention with the GE, ME-built GE lists, compute parity; T8 manual sleep test):
they need no new kernel writes and come after this run is reviewed.

## Kernel / hardware writes (complete)

| # | Where | Value | When |
|---|---|---|---|
| W1 | 0xBFC00000..0xBFC000DF (224 B, limit 0x200 checked at build and run time) | the reset stub `me_stub` | each start (21 times) |
| W2 | 0xBC10004C bit 2 | set (hold), clear (release); other bits rewritten as read | each start |
| W3 | main CPU caches | `sceKernelDcacheWritebackInvalidateAll`, `sceKernelIcacheInvalidateAll` | each start |
| W4 | 0xBC100040 (from the ME) | `= 2` | each start |
| W5 | 0xBC100050 (from the ME) | `= 6` | each start |
| W6 | 0xBC100004 (from the ME) | `= 0xFFFFFFFF` | each start |
| W7 | ME CP0 Status / $25 / Count, ME caches | 0x30000000 / me_fault / 0; I-cache index-invalidate, D-cache discard + index WB-inv | each start |
| W8 | main RAM: me_bootblk, MeCtl, 6 MB test buffers | data | always (our own memory) |
| W9 | `scePowerLock(0)` | sleep held off for the session | first start |
| W10 | 0xBC10004C bit 2 | set (park) | after each test start, at the end, on exit / HOME, power callback, failed start, ME timeout |
| F1 | `<EBOOT dir>/mebench_log.txt` | append, one open/close per line | always |
| clock | `scePowerSetClockFrequency` (user API) | 333/333/166, 222/222/111 or 333/166/166 | once at launch, **before** any ME work; never after |

Kernel-mode reads: 0xBC1000FC, 0xBC100068, 0xBC200000, 0xBC200004, 0xBC200008, 0xBC10004C.

Never touched: 0xBC2000xx (written), PLL registers (written), 0xBC000000-44, 0xBCC000xx, 0xBC100044, 0xBFC00200-0xFFF,
0x88300000, the ME syscall table, sysevent handlers, flash / NAND / IdStorage / syscon / KIRK, AV-codec modules.
`tools/stub_check.py` fails the build if a hardware-range address appears outside the reviewed functions, if the stub
reaches 0x200, or if a forbidden library is imported. `tools/me_check.py` fails it if the ME code calls out of its
object, jumps indirectly, issues a syscall, or uses global data. `tools/mutate_checks.sh` proves both checks fail
on planted violations.

**Why the clock is never changed after the takeover:** the OS ME driver (uofw `me_wrapper.c`, sysevent 0x1000002)
answers a power/PLL event by posting an RPC to the OS ME program and waiting with no timeout; our takeover replaced
that program. One launch = one clock.

## Build

With [pspdev](https://github.com/pspdev/pspdev) installed at `$HOME/pspdev` (Linux or WSL), and python3:

```sh
./build.sh
```
`build.sh` increases `BUILD_NUM` by one, builds, runs both code checks (they must print PASS) and writes
`MD5SUMS.txt`. To rebuild the measured build without a new number, run `make BUILD_NUM=$(cat BUILD_NUM)` and then
`tools/check_only.sh`; `../build_release.sh` does the same. `MUTATE=1 ./build.sh` makes the mutation build (every
"rule followed" probe must read BAD); never deploy it.

Build 9, the one measured, has `EBOOT.PBP` MD5 `318d976beb1340c6c2f37e99e6a2d813`.

## Run

**ARK's own CPU clock setting can override `scePowerSetClockFrequency`.** Set ARK's CPU clock to default/off for the
plain, SQUARE and TRIANGLE runs; use ARK "443" only with R held. MEBENCH measures the main CPU clock with its own loop
and prints `WARNING: CPU measured ... MHz, but requested ...` (log, and in red on every results page) when it differs
from the request by more than 3 %.

After the run the results pages appear (build 8+): L/R page, SELECT = `shotNNN.bmp` next to the EBOOT, X = exit.
Page 1 shows the ME core clock in large digits. `make` with `TEST_FLAGS=-DMEBENCH_SMOKE` (or `tools/smoke_build.sh`)
makes an emulator-only build that fills the ME tables with FAKE numbers and saves every page - never deploy it.

1. Read "Safety" above. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/MEBENCH/`. Create an empty file `me_on.txt` in the same
   folder (without it, only the main-CPU rows run). AC adapter, or battery above 50 %.
2. Launch from the XMB **holding nothing** (333/333/166). Do not touch anything; about 1 minute. When the screen says
   the results pages appear (`==== DONE ====` in the log); press X.
3. Launch again **holding SQUARE** (222/222/111). Same.
4. Launch again **holding TRIANGLE** (333/166/166: PLL 333, CPU 166). Same.
5. Optional, for the overclock row: set ARK to its "443" profile, launch **holding R**. On our PSP-3008 that profile
   ran both cores at 454 MHz.
6. The results are in `ms0:/PSP/GAME/MEBENCH/mebench_log.txt` (all runs append to it; each starts with its build
   number).
7. Power the PSP fully off before you use music, video or sleep again.

Success by eye: page 1 shows "ME ... MHz" in large green digits, no red WARNING line, no `ME TIMEOUT` in the log.
If the screen freezes: hold POWER 10 s (or take the battery out), delete `me_on.txt` with a card reader, keep the log.
