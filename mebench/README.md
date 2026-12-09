# MEBENCH - Media Engine benchmark (phase 1 + phase 2 part 1)

MEBENCH measures the PSP's second CPU, the Media Engine (ME), on a real console: its clock, its memory latency and
bandwidth, the cost of starting it and of handing work to it, and what its caches do to shared data.

Status: **builds 5 and 9 ran on a PSP-3008 (fw 6.61 ARK, 2026-12-06, 9 runs, no fault): results in
[RESULTS.md](RESULTS.md)**. The ME core runs at the PLL, not at the main CPU's divided clock (331.35 MHz at 333,
454.07 under ARK "443", 331.34 at 333/166/166). Build 9 fixes the T3 bandwidth rows (build 5 printed 0.0 MB/s: a time
in µs divided as if it were seconds); the kernel and ME code have not changed since build 5. Every build shows its
number in the XMB title (`PSP_EBOOT_TITLE = MEBENCH b$(BUILD_NUM)`).

**Build 10 (phase 2, part 1; ran on a PSP-3008, see RESULTS.md):** adds T2e (how the main CPU should wait for the ME), T9 (eDRAM sizes of
the GE and of the ME, so a PSP-1000 and a PSP-2000+ can be compared) and T9d (memory). It also makes W4 model-correct
(W4'), so it can run on a 32 MB PSP-1000. The new writes are listed below (W4', E1, E2, E3, G2, G3).

**Build 11 (ran on a PSP-3008 and a PSP-1000, see RESULTS.md):** T9a no longer touches anything past ME eDRAM offset 0x3FFFFC (build 10's read at
0x400000 was a data bus error), restores the six words inside the same ME command, always prints its result
words, restarts the ME once after a T9 fault, and - owner-approved - if the eDRAM reads only zeros it repeats
T9a once with W5'' (0xBC100050 = 7, the value Sony's ME boot code stores).

**Build 12 (ran on a PSP-3008; T10 found the eDRAM dead after T9c's GE size round trip, see RESULTS.md):** T10 uses the ME's own eDRAM as memory (latency, bandwidth, copies to/from main RAM,
a 5-second check of the whole window, and on a PSP-2000+ a test that the GE's 4 MB mode and the ME eDRAM do not
interfere). It runs only with `t10_on.txt`, from one ME start with W5''' (0xBC100050 = 7). It also logs each step
of the first two ME starts and asks before the ME part when the battery is below 40 % even on AC.

**Builds 13-18 (experiments on the ME eDRAM, see RESULTS.md):** build 13 reordered T9/T10 and added a second W5'''
start; build 14 added R1, a read-only snapshot of 17 sysreg words at every ME start; builds 15-18 moved the ME code.
They showed that the eDRAM's liveness depends on where the ME's own code sits. Their source is in the git history
(commit `fd35ccd` holds build 14); this folder no longer contains it.

**Build 21 (the build in PSPBench 1.5; this folder is its source):** build 12's code, unchanged, plus `exitseq.c`.
`make BUILD_NUM=21` rebuilds the released EBOOT bit for bit (MD5 `f25690a0b2df7e3e82d45f412f6f7b6a`, see
`MD5SUMS.txt`). `exitseq.c` is linked last and hooks five calls with the linker's `--wrap`, so every build-12 function
keeps its address (the eDRAM result depends on it):
- **Build 19: one ordered, logged exit.** HOME, X and every error path go through one sequence of five steps, each
  written to the log and closed before the next: the request, the ME state and registers (approved reads), the power
  callback unregistered, all game buttons released (at most 2 s), then `sceKernelExitGame`. If a console switches off
  on the way out, the last line names the step. Ran on both consoles; the exit reached the XMB each time.
- **Build 20: the 12 game buttons only.** Build 19 also waited for HOME and the system bits and timed out after a
  HOME-menu exit.
- **Build 21: a 4 KB fill/check liveness test in the same ME start as build 12's T9a check** (only with `t9_on.txt`).
  On the PSP-3008 both kinds of check read the live eDRAM in the live start, so a 4 KB fill/check is a valid runtime
  test. On the PSP-1000 the start after T9a's fault is made with W5'' = 7 and its fill/check reads inert. Details in
  RESULTS.md, "Build 21 on the PSP-3008".

Without `t9_on.txt` build 21 runs exactly build 12's phase-1 rows plus the logged exit.

Only numbers from a real PSP count. PPSSPP does not emulate the Media Engine: there MEBENCH runs the main-CPU rows only.
Screenshots saved by the PSP itself: [../screenshots/mebench/](../screenshots/mebench/). Raw log:
[../results/mebench/](../results/mebench/).

## Safety (read this before running it)

MEBENCH is the only program in PSPBench that runs code in kernel mode. Know what it does first:

- **It takes over the Media Engine.** Through ARK's resident kubridge (`kuKernelCall`; no kernel module of its own) it
  writes the ME reset vector (0xBFC00000, 224 bytes) and holds or releases the ME with bit 2 of 0xBC10004C. From the
  ME it writes 0xBC100040 = the main CPU's own RAM-size bits (2 on 64 MB models, 1 on a PSP-1000), 0xBC100050 = 6 and
  0xBC100004 = 0xFFFFFFFF. The complete list is in "Kernel / hardware writes" below.
- **The T9 eDRAM tests (build 10) run only if `t9_on.txt` sits next to the EBOOT as well.** They write six marker
  words into the ME's own eDRAM and restore them, switch the GE eDRAM to 4 MB and back with the firmware's own
  `sceGeEdramSetSize` (not on a PSP-1000), and write two VRAM words that they restore. All of it is volatile.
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
| T2e | waiting for the ME (build 10) | ME job of 0 / 50 / 500 us; the main CPU waits by spin, spin + DelayThread(0), RotateThreadReadyQueue, spin 100 us then DelayThread(1), vblank-paced; issue -> seen minus job: median, p99, % under 50 us |
| T9a | ME eDRAM size (build 10+, `t9_on.txt`) | from the ME, uncached: one probe read, then markers at 0 / 1 / 2 / 3 MB / 0x1FFFFC / 0x3FFFFC written ascending (pass A) and descending (pass B), read back; 2 MB part: 0x200000 aliases 0. Three re-reads 100 ms apart, originals restored - build 11: all in one ME command, nothing past 0x3FFFFC; all zeros = eDRAM inactive, then one rerun with W5'' |
| T9b | GE eDRAM size (build 10) | reads of 0xBD400008 / 0xBD400400, user `sceGeEdramGetSize`, kernel `sceGeEdramGetHwSize` / `GetSize` (on slim the firmware hard-codes HwSize 4 MB; on a PSP-1000 it reads 0xBD400008) |
| T9c | GE 4 MB mode (build 10, not on PSP-1000) | `sceGeEdramSetSize(4 MB)`, markers at VRAM +0 / +2 MB (real or alias?), T9a again in that mode, then `sceGeEdramSetSize(2 MB)` |
| T10 | ME eDRAM as memory (build 12, `t10_on.txt`) | one ME start with W5''' = 7; ME pointer chase in its eDRAM 4 K / 16 K / 64 K / 1 M / whole window cached, 16 K uncached (ns per load); 1 MB read / write cached and uncached, copy main RAM <-> eDRAM (MiB/s); the whole window filled, re-checked after 5 s; PSP-2000+: GE 4 MB mode + 4 VRAM marker words while the ME fills its eDRAM, both checked, restored |
| T9d | memory (build 10, always) | model, free memory at start; RAM-size bits of 0xBC100040 (1 = 32 MB, 2 = 64 MB) in the R row |

Not in this build (plan T5-T7: contention with the GE, ME-built GE lists, compute parity; T8 manual sleep test):
they need no new kernel writes and come in later builds.

## Kernel / hardware writes (complete)

| # | Where | Value | When |
|---|---|---|---|
| W1 | 0xBFC00000..0xBFC000DF (224 B, limit 0x200 checked at build and run time) | the reset stub `me_stub` | each start (21 times) |
| W2 | 0xBC10004C bit 2 | set (hold), clear (release); other bits rewritten as read | each start |
| W3 | main CPU caches | `sceKernelDcacheWritebackInvalidateAll`, `sceKernelIcacheInvalidateAll` | each start |
| W4' | 0xBC100040 (from the ME) | the main CPU's own `0xBC100040 & 3`, read by `k_start` and passed in boot-block word [12]: **2 on a PSP-2000+, 1 on a PSP-1000**; `k_start` refuses to start the ME on 0 or 3. Sony's ME boot code does the same (uofw `me_wrapper.c` `sub_00001C30`, `init.S`). Builds 1-9 wrote a fixed 2 | each start |
| W5 | 0xBC100050 (from the ME) | `= 6` | each start |
| **W5''** (build 11) | 0xBC100050 (from the ME) | `= 7` (Sony's own ME boot value), for **one** start, **only** if T9a read nothing but zeros with W5 = 6; the stub holds both immediates and picks by boot-block word [13]; `stub_check.py` fails the build if the stub can store anything but 6 or 7 | at most once per run, then the ME is parked and restarted with W5 = 6 |
| W6 | 0xBC100004 (from the ME) | `= 0xFFFFFFFF` | each start |
| W7 | ME CP0 Status / $25 / Count, ME caches | 0x30000000 / me_fault / 0; I-cache index-invalidate, D-cache discard + index WB-inv | each start |
| W8 | main RAM: me_bootblk, MeCtl, 6 MB test buffers | data | always (our own memory) |
| W9 | `scePowerLock(0)` | sleep held off for the session | first start |
| W10 | 0xBC10004C bit 2 | set (park) | after each test start, at the end, on exit / HOME, power callback, failed start, ME timeout |
| F1 | `<EBOOT dir>/mebench_log.txt` | append, one open/close per line | always |
| clock | `scePowerSetClockFrequency` (user API) | 333/333/166, 222/222/111 or 333/166/166 | once at launch, **before** any ME work; never after |
| **W5'''** (build 12, so 21) | 0xBC100050 (from the ME) | `= 7` for the T10 start (the same 6-or-7 selector as W5''); phase-1 rows and T9 keep 6. Builds 13-14 only: at most one more 7-start after the GE 4 MB -> 2 MB round trip, guarded by `me_boot_arm_w5` and `stub_check.py` rule 8 | once per run, only with `t10_on.txt` |
| **W5''** on the PSP-1000 (build 20-21) | 0xBC100050 (from the ME) | `= 7` for the one restart that follows T9a's fault on a PSP-1000 (the same selector, armed by `exitseq.c` through build 12's `me_boot_next_start_w5pp`) | at most once per run, only with `t9_on.txt`, only on model 0 |
| **E5'** (build 20-21) | the ME's own eDRAM, from the ME, uncached, through build 12's `cmd_edram_ops`: 4 KB blocks. PSP-1000: 0x000000, 0x100000, 0x1FF000, then 0x040000, 0x140000, 0x1BF000 (nothing past 0x1FFFFF). PSP-3008: 0x080000 and 0x0C0000, then build 12's T9a command again (E1, restored) | fill patterns 0x0F0A000n / 0x0F0B000n (PSP-1000), 0x0E0A0000 / 0x0E0B0000 (PSP-3008), then checked; not restored | PSP-1000: after the W5'' restart above; PSP-3008: before the park of the W5 = 7 start. Only with `t9_on.txt` |
| **E5** (build 12) | the ME's own eDRAM, the whole window: 0x000000-0x3FFFFF on a PSP-2000+, 0x000000-0x1FFFFF on a PSP-1000 (size from the model); cached (kseg0 0x80000000 + offset) and uncached (kseg1 0xA0000000 + offset); `cmd_edram_ops` clamps every access to 0x3FFFFF | pointer-chase lists, test patterns, copies; not restored (the contents are undefined anyway; a reboot reloads the OS ME program) | T10 |
| **G2 / G3'** (build 12) | as G2/G3, PSP-2000+ only: `sceGeEdramSetSize(4 MB)`, four VRAM words 0x44200000, 0x44280000, 0x44300000, 0x443FFFFC (user, uncached) while the ME fills its eDRAM, restored, then `sceGeEdramSetSize(2 MB)` | markers 0x6E3C000n / 0x6E3D000n, then the originals | T10 |
| **E1** | ME eDRAM, from the ME, uncached (kseg1 0xA0000000 + offset): offsets **0x000000, 0x100000, 0x200000, 0x300000, 0x1FFFFC, 0x3FFFFC** (6 words) | pass A `0xED0A0000 \| n`, pass B `0xED0B0000 \| n` (n = 0..5), then the six saved originals (build 11: inside the same ME command) | T9a, after the takeover (the OS ME program is already gone; a reboot restarts it) |
| E2 (build 10 only) | ME eDRAM offsets 0x400000, 0x600000, 0x7FFFFC | read only; the first one was a data bus error on a PSP-3008. **Removed in build 11** | - |
| **E3** | 0xBD400008, 0xBD400400, 0xBC100050, 0xBC100040 (main CPU, kernel) | **read only** | R row, and once while the ME runs |
| R1 (builds 14-18 only, not in build 21) | 0xBC100000, 04, 10, 40, 4C, 50, 54, 58, 60, 64, 68, 70, 78, 7C, 80, 90, FC (main CPU, kernel, `k_regs`): the sysreg words the firmware's own code reads. 0x70 bit 2 is `me_wrapper`'s record of the AVC power rail | **read only**. `stub_check.py` rule 9 follows the base registers in `k_regs`: any store through them, or any read outside this list and E3/R, fails the build | before and after every ME start, at every liveness check, at the start and end |
| E5 at new points (builds 14-18 only) | the same 4 KB fill + check at ME eDRAM offset 0 as P0-P4 | patterns 0x12121212 / 0x13131313 / 0x14141414 (T10 re-checks), 0x60606060 / 0x61616161 (T9c-0 / T9c-1) | only with `t10_on.txt` |
| **G2** | `sceGeEdramSetSize(0x400000)`, then `sceGeEdramSetSize(0x200000)` (kernel, firmware function found by NID 0xD8633888 in sceGE_Manager's export table, reads only) | the firmware sets the GE eDRAM size | T9c, not on a PSP-1000 |
| **G3** | VRAM 0x44000000 and 0x44200000 (user, uncached), 2 words | markers `0x6E3A0000` / `0x6E3B0002`, then the originals | T9c, only after GetSize reads 4 MB |

Kernel-mode reads: 0xBC1000FC, 0xBC100068, 0xBC200000, 0xBC200004, 0xBC200008, 0xBC10004C; build 10 adds
0xBD400008, 0xBD400400, 0xBC100050, 0xBC100040 (E3) and sceGE_Manager's export table (G2 lookup).
The logged exit of builds 19-21 (`exitseq.c`) writes no register: it reads the E3/R words through the same `k_regs`,
unregisters the power callback (`scePowerUnregisterCallback`, user mode) and appends to `mebench_log.txt`.

Never touched: 0xBC2000xx (written), PLL registers (written), 0xBC000000-44, 0xBCC000xx, 0xBC100044, 0xBFC00200-0xFFF,
0x88300000, the ME syscall table, sysevent handlers, flash / NAND / IdStorage / syscon / KIRK, AV-codec modules.
`tools/stub_check.py` fails the build if a hardware-range address appears outside the reviewed functions, if the stub
reaches 0x200, if a ME eDRAM address (`lui 0xA000..0xA0FF`) appears outside `cmd_edram_*`, if 0xBD40 appears outside
`k_regs`, or if a forbidden library is imported. `tools/me_check.py` fails it if the ME code calls out of its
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

Build 9 has `EBOOT.PBP` MD5 `318d976beb1340c6c2f37e99e6a2d813`; build 10 `883bea3095d76e5d7cad9a2534b5993f`; build 21
(PSPBench 1.5) `f25690a0b2df7e3e82d45f412f6f7b6a`, as in `MD5SUMS.txt`.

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

### Build 10 / 11 / 12 runs (phase 2)

ARK's CPU clock on default/auto, AC adapter, holding nothing (333/333/166) unless noted.

**PSP-2000/3000 (e.g. PSP-3008): everything at once.**
1. `EBOOT.PBP` to `ms0:/PSP/GAME/MEBENCH/`, empty `me_on.txt` **and** empty `t9_on.txt` next to it.
2. Launch holding nothing. About 2 minutes. Results pages 6-7 show T2e and T9; page 1 has a T9 summary line.
3. Expected (build 11): `ME: W4' wrote 2`; T9a prints its words (`saved`, `pass A`, `pass B`, `after restore`) and
   one verdict: "4 MB", "2 MB", or "INACTIVE: reads 0, ignores writes". On INACTIVE, MEBENCH by itself does one
   `W5'' = 7` start, repeats T9a, parks the ME and goes on with W5 = 6. T9c "upper 2 MB is real memory" (build 10
   already showed this).

**PSP-1000 (32 MB): two runs.**
1. Run 1, phase-1 rows only: `EBOOT.PBP` + `me_on.txt`, **no** `t9_on.txt`. Launch holding nothing. This is the first
   time this stub runs on a PSP-1000: check `ME: W4' wrote 1` and that T0-T4 and T2e complete without `ME TIMEOUT`.
2. Run 2, T9: add `t9_on.txt`, launch again. Expected: R row `BC100040 ... RAM bits 1`, T9a "2 MB" (or INACTIVE and
   then the W5'' rerun), T9c skipped ("PSP-1000"). T9d free memory about 7.6 MB (24 MB on a PSP-3008 under ARK).

If T9a prints `FAULTED` or `STALLED`, MEBENCH parked the ME, printed whatever words the ME had written, restarted the
ME once and carried on: that is a result, not a failure of the console.

**Build 12:** the same as above, plus an empty `t10_on.txt` for T10 (it can run with or without `t9_on.txt`).
Battery at least 40 % even on AC, or MEBENCH asks first (X = run, O = skip the ME part). The first two ME starts
write one log line per step (`[T0 trace] before scePowerLock(0)`, `before k_start`, `k_start returned`, `ME alive`):
if a console dies there, the last line shows the step. Expected on a PSP-3008: `eDRAM live`, a chase much faster
than main RAM's 213 ns, `whole 4096 KB after 5 s: 0 words changed`, `INDEPENDENT memories`. On a PSP-1000: the
same with a 2048 KB window and the independence test skipped.

**Build 13:** the same files as build 12 (`me_on.txt`, `t9_on.txt`, `t10_on.txt`). Look for the four lines
`P0 before SetSize(4 MB)`, `P1 after SetSize(4 MB)`, `P2 after the VRAM marker phase`, `P3 after SetSize(2 MB)`, each
LIVE or DEAD with the first word read and the register values, and, if P3 is DEAD, `P4 after a fresh W5''' start`.
On a PSP-1000 the independence test and T9c are skipped; T10's measurements run with a 2048 KB window.

**Build 14:** the same files and the same writes as build 13 (W5'' once, W5''' at most twice).
- Every start and every check writes an `[R1 ...]` line to the log: 17 words, with the time in ms since the start.
- The results pages show an R1 line only when a word differs from the snapshot taken before the takeover.
- New lines:
  - `eDRAM not live ...; again after N ms` (T10, up to three re-checks);
  - `T9c-0 after the restart, before SetSize(4 MB)` and `T9c-1 after SetSize(4 MB), before the VRAM markers`.
- The log's second line gives the kernel timer at the start, a cold/warm hint only.
- Record on the run sheet whether the console was cold-booted and what the XMB played before the launch.

**Builds 19-21 (build 21 is the released one):** the same files as build 12. Without `t9_on.txt` only the phase-1
rows run. The log ends with five `exit N/5` lines; with `t9_on.txt` it also has one `b21 same-start check` line
(PSP-2000+) or two `b21 fat W5''` lines (PSP-1000).
