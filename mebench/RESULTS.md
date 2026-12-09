# MEBENCH phase 1 - results on a PSP-3008 (builds 5 and 9, 2026-12-06)

Raw log: [../results/mebench/mebench_log_psp3008_b5_b9.txt](../results/mebench/mebench_log_psp3008_b5_b9.txt). It has 9 runs, all reached DONE, with no ME TIMEOUT, no fault and power-callback
parks 0. Screenshots of the build-9 result pages: [../screenshots/mebench/](../screenshots/mebench/). Console: PSP-3008 (model 8), fw 6.61 ARK
(`fw 06060110`), AC power. All numbers are real hardware, medians unless marked. Build 9 differs from build 5 only in the
T3 bandwidth formula; the kernel and ME code are the same.

## Which runs count

| Build | Button | Request | ARK clock | Main CPU measured | Valid? |
|---|---|---|---|---|---|
| 5 | none | 333/333/166 | fixed 333 | 330.24 | yes |
| 5 | SQUARE | 222/222/111 | fixed 333 | 330.20 | no: ARK overrode the request; it repeats the 333 row |
| 5 | TRIANGLE | 333/166/166 | fixed 333 | 330.19 | no: same |
| 5 | R | as booted | "443" | 454.00 | yes |
| 9 | none | 333/333/166 | auto | 330.31 | yes |
| 9 | SQUARE | 222/222/111 | auto | 220.07 | yes |
| 9 | TRIANGLE | 333/166/166 | auto | 163.63 | yes |
| 9 | none | 333/333/166 | fixed "133" | 131.25 | yes as a "133" row. The red WARNING fired, as designed. |
| 9 | R | as booted | "443" | 453.97 | yes. The WARNING fired (the getter says 333), as designed. |

The repeats agree to 3-4 digits: the 333 row from b5 and b9, the "443" row from b5 and b9, and the two invalid b5 runs.

## T1 - ME core clock: **the ME runs at the PLL; the CPU divider does not affect it**

| Profile | 0xBC100068 | 0xBC200000 (CPU) | 0xBC200004 (bus) | **ME core (addu)** | ME Count | Main CPU | ME / main CPU | getters |
|---|---|---|---|---|---|---|---|---|
| 333/333/166 | 5 | 0x01FF01FF | 0x01FF01FF | **331.35** | 331.36 | 330.31 | 1.003 | 333 / 166 |
| 222/222/111 | 3 | 0x01FF01FF | 0x01FF01FF | **220.89** | 220.91 | 220.07 | 1.004 | 222 / 111 |
| **333/166/166** | 5 | **0x00FE01FF** | 0x01FF01FF | **331.34** | 331.36 | 163.63 | **2.025** | 165 / 166 |
| ARK "133" | 2 | 0x016501FF | 0x016201FF | **189.35** | 189.35 | 131.25 | 1.443 | 132 / 65 |
| ARK "443" (b5) | 5 | 0x01FF01FF | 0x01FF01FF | **454.06** | 454.09 | 454.00 | 1.000 | 333 / 166 |
| ARK "443" (b9) | 5 | 0x01FF01FF | 0x01FF01FF | **454.07** | 454.09 | 453.97 | 1.000 | 333 / 166 |

- **The ME clock is the PLL.** With the main CPU divided to half (TRIANGLE: PLL 333, CPU 166), the ME still runs
  at 331.34 MHz. ARK's "133" profile is PLL 189 (index 2) with the CPU divided to 357/511, and the ME runs at the full
  189.35. crazyc's 2007 measurement on the ps2dev forums ("ME = PLL by default") holds on a PSP-3008 under fw 6.61.
- **The divider word is `numerator << 16 | 511`; the clock is PLL × numerator / 511.**
  - TRIANGLE: 331.36 × 254/511 = 164.7, measured 163.6.
  - "133": 189.35 × 357/511 = 132.3, measured 131.25.
  - The bus divider in "133": 189.35 × 354/511 / 2 = 65.6; the getter says 65.
- **0xBC200008 read 0x01FF01FF (1:1) in every run, and the ME always ran at 1:1.** That fits it being the ME's own
  ratio register (crazyc: the ME writes its own ratio), but this is inference: nothing here varied it.
- 0xBC1000FC holds the PLL multiplier: 0x01221100 normally, 0x01224902 under "443" (with the same index 5).
- The ME CP0 Count increments once per core cycle in every row (1.0000-1.0001).
- Latencies are the same on both cores: addu 1, add.s/mul.s 5, mult+mflo 4 cycles. On the ME this holds in every row.
- The main CPU measures 0.3-0.7 % below its nominal ratio while the ME does not. The cause is probably interrupt load
  on the main CPU; the ME number is the clean one. 331.36 vs nominal 333 (−0.5 %) is still unexplained: either the PLL
  or the 1 MHz timer is off.
- **Getters cannot be trusted under ARK:** "443" reports 333/166; "133" reports 132/65, which is right.

## T3 - ME memory

Pointer chase, one dependent load per 64 B line (ns per load):

| Profile (PLL) | L1 (4-16 KB) | DDR miss (32 KB-4 MB) | in PLL cycles | uncached | in PLL cycles |
|---|---|---|---|---|---|
| 333 (331.4) | 15.1 | 213.6 | 70.8 | 166.9 | 55.3 |
| 222 (220.9) | 22.6 | 322.4 | 71.2 | 254.0 | 56.1 |
| TRIANGLE (331.4, CPU 164) | 15.1 | 213.9 | 70.9 | 166.6 | 55.2 |
| ARK 133 (189.4, bus 354/511) | 26.4 | 373.8 | 70.8 | 286.1 | 54.2 |
| ARK 443 (454.1, b5 and b9) | 11.0 | 156.2 | 70.9 | 121.0-121.1 | 55.0 |

- **An ME DDR miss is 71 PLL cycles in every profile.** The main CPU's divider changes nothing (TRIANGLE). The bus divider
  354/511 in "133" changes nothing either: ME memory latency follows the PLL alone.
- The main CPU's own DDR miss is 218 ns (MEMBENCH, 333), the same as the ME's.

Bandwidth, 1 MB buffer, MiB/s (build 9; the log says "MB/s", but the program counts 2^20 bytes per MB):

| Profile (PLL) | read lw cached | read lw uncached | write cached + hit-WB | write uncached sw | copy (words, unrolled 16) |
|---|---|---|---|---|---|
| 333 (331.4) | **206.8** | 31.9 | 151.3 | **201.6** | 92.4 |
| 222 (220.9) | 136.2 | 20.7 | 99.3 | 128.4 | 61.5 |
| TRIANGLE (331.4) | 206.9 | 32.0 | 151.4 | 201.8 | 92.4 |
| ARK 133 (189.4) | 119.2 | 18.7 | 85.9 | 111.7 | 53.2 |
| ARK 443 (454.1) | 286.6 | 44.4 | 208.5 | 279.3 | 128.5 |

- **Bandwidth scales with the PLL:** 222/333 = 0.66, 133-row/333 = 0.58, 443/333 = 1.38-1.39, against PLL ratios of
  0.667, 0.571 and 1.370.
- At 333, what each row costs:
  - Read cached: one 64 B line per 295 ns (98 cycles = miss 71 + 16 loads + loop). The ME does not overlap misses with work.
  - Read uncached: 120 ns per word (40 cycles). Avoid it for bulk input.
  - Write uncached: 19 ns per word (6.3 cycles) through the write buffer. **This is faster than cached + hit-writeback**
    (151): to stream output to RAM, uncached stores win.
  - Copy: 92 MiB/s. MEMBENCH measured libc RAM→RAM on the main CPU at ~100 MB/s.
- The ME numbers match the main CPU's (MEMBENCH, 333): uncached reads 28-32 MB/s there. The ME has no faster path to DDR.

## T0 - start / park (20 cycles, µs)

| | 333 | 222 | TRIANGLE (CPU 164) | "133" | "443" |
|---|---|---|---|---|---|
| kernel call: stub copy + caches + release | 148 | 224 | 232 | 333 | 109 |
| release → first heartbeat | 361 | 542 | 327 | 603 | 263 |
| exit request → parked | 5 | 7 | 5 | 9 | 4 |
| `kuKernelCall`, empty function | **124** | 189 | 192 | 278 | 91 |

An empty kubridge call is 31-42 k main-CPU cycles. Starting the ME costs ~0.5 ms at 333. Do it once per session.

## T2 - handoff (main CPU ↔ ME, µs)

| | 333 | 222 | TRIANGLE | "133" | "443" |
|---|---|---|---|---|---|
| command issue → ack (the ME flushes its D-cache around it) | 3.1 | 4.7 | 3.1 | 5.4 | 2.26 |
| ping-pong, both spinning on uncached words | **0.35** | 0.53 | 0.50 | 0.87 | 0.25 |
| ME back-off 1024 loops | 18.8 | 28.2 | 18.7 | 32.8 | 13.7 |
| main CPU `sceKernelDelayThread(0)` between polls | 219 (b5, b9) | **7** (p99 236) | **7** (p99 239) | **7** (p99 250) | 215 |
| main CPU `sceKernelDelayThread(1 / 100)` between polls | 221 | 232 | 228 | 243 | 216 |
| ME publishes 4 KB → main CPU verified (cached + WB / uncached) | 73 / 69 | 110 / 104 | 105 / 102 | 154 / 147 | 53 / 50 |

- **The ping-pong follows the slower side.** In TRIANGLE the main CPU at 164 MHz makes it 0.50 µs, even though the ME runs at 331.
- **`sceKernelDelayThread(0)` is bimodal.** Its median was 215-219 µs in all six 333/443 runs and 7 µs in the three
  other build-9 runs, with p99 still ~240. This bench does not show why. Do not build on DelayThread(0) as a cheap
  yield. DelayThread(≥ 1) is always about 220-245 µs.

## T4 - ME cache ops and coherency

Cost per call at 333, ns (not cached / clean / dirty). Other profiles scale with the PLL: the cost in PLL cycles is
the same.

| Op | 64 B | 1 KB | 16 KB |
|---|---|---|---|
| hit-writeback | 59 / 56 / 92 | 371 / 371 / 918 | 5441 / 5443 / 14065 |
| hit-invalidate | 57 / 59 / 57 | 374 / 374 / 376 | 5444 / 5444 / 5446 |
| hit-WB-invalidate | 66 / 66 / 103 | 383 / 383 / 924 | 5453 / 5453 / 14687 |
| index-WBINV all (16 KB) | | | 3533 / 3531 / **31782** |

- Hit ops: ~21 ns (7 cycles) per line. A dirty line's write-back: ~56 ns by hit-WB, ~123 ns per line in the index flush.
- **Whole-cache flush: 3.5 µs clean / 31.8 µs dirty.**
- Main CPU, S2: `sceKernelDcacheWritebackInvalidateAll` costs 3.95 / 31.5 µs at 333. In TRIANGLE the main CPU's dirty
  flush stays at 32.1 µs while its clean flush doubles (6.95). Dirty write-back cost follows the PLL (memory); the
  syscall part follows the CPU.

Coherency probes, identical in all 9 runs:
- **P1:** the ME reads a buffer the main CPU rewrote without invalidating first: 1024 of 1024 words are stale. With a hit-invalidate first: 0.
- **P2:** the main CPU and the ME write different words of one 64 B line: 64 of 64 main-CPU words are lost. In separate lines: 0.

Rules:
- the consumer invalidates before reading;
- the producer writes back, or stores uncached;
- one writer per 64 B line.

## What this means for ports

- **The ME is a second main CPU in all but the VFPU:** same clock (the PLL), same latencies, same DDR latency and
  bandwidth. A job runs on it at the same speed as on the main CPU, per cycle. The gain is the parallel core, not a
  faster one.
- Dividing the main CPU (e.g. 333/166/166) leaves the ME at the full PLL. That rarely matters for games, which run CPU = PLL.
- Handoff is cheap only when spinning: 0.35 µs. Sleeping costs ~220 µs. Plan one wait per frame, not per job.
- Stream output with uncached stores (202 MiB/s); read input through the cache after a range invalidate (207 MiB/s).
  Never read uncached in bulk (32 MiB/s).
- Still unknown: contention between ME, main CPU and GE when they share the DDR (phase 2, T5), and what that does to the
  GE-list-on-ME pattern (T6). They are planned for phase 2.

---

# Phase 2, build 10 - PSP-3008, 333/333/166, ARK clock on auto (2026-12-08)

Raw log: `../results/mebench/mebench_log_psp3008_b10.txt` (1 run, `me_on.txt` + `t9_on.txt`). Screenshots:
`../results/mebench/shots_b10/`. EBOOT md5 883bea3095d76e5d7cad9a2534b5993f (verified on the card). The phase-1 rows
repeat builds 5/9 to 3-4 digits (ME 331.35 MHz, Count/core 1.0000, DDR miss 213.6 ns, T3 bandwidth within 0.5 %).

## W4', registers (E3), ME Config

- **W4' wrote 2** (main CPU 0xBC100040 = 0x82000002, RAM bits 2 = 64 MB). It is the same value as builds 1-9, so the
  phase-1 rows are unchanged.
- ME CP0 Config 0x00000480: I-cache and D-cache index range 8192 bytes each (16 KB, 2-way), as the stub assumes.
- **Main CPU view of 0xBC100050 = 0x0000D41D before and while the ME runs.**
  - The ME's store of 6 (W5) did not change the main CPU's view.
  - The main CPU sees the ME bus clock bit 0 **on** and bit 1 (0x2) off.
  - The ME itself reads 0xFFFFFFFF there.
  - [I] Each core has its own view of this register, or the ME's store does not reach the one the main CPU reads.
- 0xBD400008 and 0xBD400400 read **0** from kernel mode, before and during. uofw says the firmware writes 4 to
  0xBD400400 at GE init, so either these registers read back as 0, or they need something we do not do. They give no
  size information; T9c below does.

## T9d - memory

Free memory at start, after our fixed 16 MB heap: **24 022 KB** total, largest block 23 770 KB. ARK gives a PSP-2000+
the extended user memory, so this number does differ by model. A PSP-1000 has 24 MB of user memory, so with the same
heap it should show about 7.6 MB free.

## T9c - GE eDRAM: **4 MB, proven by writing to it**

| Step | Result |
|---|---|
| `sceGeEdramGetHwSize` / `sceGeEdramGetSize` (driver) | 0x400000 / 0x200000 (HwSize is hard-coded by the slim firmware) |
| `sceGeEdramSetSize(0x400000)` | rc 0, then `sceGeEdramGetSize()` = 0x400000 |
| marker 0x6E3A0000 at VRAM +0, 0x6E3B0002 at +2 MB, read back | **6E3A0000 / 6E3B0002**: the upper 2 MB is separate, real memory, not the mirror of the lower 2 MB |
| restore + `sceGeEdramSetSize(0x200000)` | words restored; rc 0, GetSize 0x200000 |

## T9a - ME eDRAM: decoded up to 4 MB, bus error at 4 MB, values not logged (bug)

- **Probe:** one uncached read of ME eDRAM offset 0 returned **0x00000000**, with no fault and no stall, with W5 = 6
  (the ME bus clock bit 0 off on the ME side).
- **The test command then ran:**
  - save;
  - pass A (writes ascending);
  - pass B (writes descending);
  - all their read-backs: 18 accesses from offset 0 to 0x3FFFFC, writes included.

  **None of them faulted.**
- **The first access past 4 MB faulted:** EPC 0x8880A34C = `lw v0, 0(v0)` with v0 = 0xA0400000, the E2 read of offset
  0x400000. Cause 0x1C = ExcCode 7, **data bus error**. BadVAddr is not set for a bus error, so its value (F203390C) is
  stale.
  - Our `me_fault` handler halted the ME; the main CPU timed out after 100 ms, parked it (W10) and skipped the
    remaining ME rows. The run reached DONE.
- **What this proves:**
  - The ME's eDRAM address window is decoded from 0 to 0x3FFFFF.
  - An access at 0x400000 is a bus error, not a wrap.
  - Reads and writes in the window do not fault with the ME bus clock bit 0 off.
- **What it does not prove yet:** whether the 4 MB are 4 MB of real memory, or 2 MB mirrored into a 4 MB window, and
  whether writes landed at all. The probe reading exactly 0 at offset 0 is suspicious: the OS ME program's data should
  live there. The pass A/B values were in our result buffer, but on a timeout build 10 did not print it (a bug).
- **Side effect:** the restore step never ran. Six pass-B marker words stayed in ME eDRAM. That is harmless: the OS ME
  program was already gone, the eDRAM is volatile, and the reboot on exit restarts the OS ME program.

## T2e - how the main CPU should wait for the ME

Issue → seen, minus the job length, µs (median / p99, % of samples under 50 µs):

| Method | job 0 µs | job 50 µs | job 500 µs |
|---|---|---|---|
| spin on the uncached ack | 3 / 5, 100 % | 3 / 41, 100 % | 3 / 5, 100 % |
| spin + `sceKernelDelayThread(0)` | **220 / 227, 44 %** | **173 / 205, 0 %** | **165 / 223, 0 %** |
| spin + `sceKernelRotateThreadReadyQueue(0)` | **4 / 6, 100 %** | 3 / 5, 100 % | 4 / 6, 100 % |
| spin 100 µs, then `sceKernelDelayThread(1)` | 3 / 5, 100 % | 3 / 5, 100 % | 41 / 97, 98 % |
| one poll per `sceDisplayWaitVblankStart` | 16 682 | 16 632 | 16 182 |

- **`RotateThreadReadyQueue(0)` is the cheap yield:** 3-4 µs, and it lets other threads of the same priority run.
- **`DelayThread(0)` is not a yield:** in this run it slept about 200 µs per call. In T2c of the same run its median
  was 5 µs, so it stays bimodal. Never use it for a wait.
- **For long jobs**, spin for about 100 µs, then `DelayThread(1)`: about 40 µs late, without burning the CPU.

---

# Phase 2, build 11 - PSP-1000 (fat, 32 MB), 333/333/166 (2026-12-08)

Console: PSP-1000 (model 0), fw 6.61 ARK-5, cpuclock 333, highmem off, game plugins off, AC. Logs:
`../results/mebench/mebench_log_psp1000_b11.txt` (runs 1 and 2, `me_on.txt` only) and
`../results/mebench/mebench_log_psp1000_b11_t9.txt` (run 3, `me_on.txt` + `t9_on.txt`).

## Phase-1 rows on the fat: the same as on the PSP-3008

- **ME CORE CLOCK 331.38 MHz**, Count/core 1.0000, the same latencies.
- T0 148 + 362 µs. T2, T3 (DDR miss 213 ns, read 208.7 MiB/s) and T4 match the PSP-3008 within about 2 %. The
  largest gaps are T3 uncached read (32.6 vs 31.9 MiB/s, +2.2 %) and uncached write (205.2 vs 201.1, +2.0 %).
- Both coherency hazards reproduce, and the rules hold.
- **W4' wrote 1**: the main CPU's 0xBC100040 = 0x30000001, RAM bits 1 = 32 MB. The stub works on a fat with the
  model-correct value.
- ME Config 0x480: 16 KB 2-way I and D, the same as the PSP-3008.
- T9d: 7 638 KB free at start, against 24 022 KB on the PSP-3008 under ARK. Together with the RAM bits, this
  confirms the smaller memory.

## Run 1 powered off during T0 (battery -- %)

- The log ends at the T0 header, so the console went off within about 0.2 s of the first ME takeover.
- It powered off rather than freezing. Runs 2 and 3 of the same build, at a higher charge, completed.
- Most likely a power cut-off: a low charge on an old battery, plus the sudden current step when the ME goes from the
  OS program's halt to our busy loop [I, not proven].
- Run the ME part with the battery above 50 %.

## T9 - eDRAM sizes on the fat

**GE eDRAM: 2 MB.**
- `sceGeEdramGetHwSize` = `GetSize` = 0x200000 on the fat. Here the driver takes the size from the hardware size
  register at init; on slim it is hard-coded to 4 MB.
- T9c is skipped on model 0, by design (the firmware refuses 4 MB there).
- Our own kernel reads of 0xBD400008 / 0xBD400400 return 0 on both consoles. Those reads give no information, so the
  getter is the number to use.

**ME eDRAM window: 2 MB (0…0x1FFFFF).**
- The probe read of offset 0 returned 0, with no fault.
- In the test command, the save loop read offset 0 → 0x00000000 and offset 0x100000 → 0x00000000.
- Then it took a **data bus error on the read of offset 0x200000**: EPC 0x8880A0AC = `lw v0,0(v0)` in the save loop
  of `cmd_edram_test` (build 11), the third iteration, address 0xA0200000.
- Cause 0x801C = ExcCode 7 (data bus error) plus IP7 pending (the Count timer; interrupts are off, so it is harmless).
- BadVAddr 0x00880000 is stale: it is not set for a bus error.
- **The fault came before any write**, so nothing was written to the ME eDRAM and no restore was needed. The words
  marked CCCCCCCC were never written.
- The ME was parked, restarted with W5 = 6, and the run reached DONE.
- **W5'' did not trigger, by design:** it fires only on the "INACTIVE" verdict (all 12 marker read-backs 0). A fault
  gives the "FAULT" verdict and only the restart with W5 = 6.

| | PSP-1000 | PSP-3008 |
|---|---|---|
| GE eDRAM (VRAM) | 2 MB (getters; firmware refuses 4 MB) | **4 MB** (markers at +0 / +2 MB distinct after `sceGeEdramSetSize(4 MB)`) |
| ME eDRAM window (ME, uncached) | **0…0x1FFFFF**; data bus error at 0x200000 | **0…0x3FFFFF**; data bus error at 0x400000 |
| firmware's ME eDRAM save size | 0x200000 | 0x400000 |

So **both eDRAMs are doubled on the PSP-2000+**:
- the GE side is proven by writing;
- the ME side is proven by where the ME's address decode ends: an access past the end is a bus error, not a wrap.

Still open, only on the ME side: whether the window is backed by live memory when the ME bus clock bit 0 is off
(W5 = 6). Offset 0 (and 0x100000 on the fat) read exactly 0 on both consoles. The PSP-3008 run of build 11 answers it:
its marker test stays inside 0…0x3FFFFC.

---

# Phase 2, build 11 - PSP-3008, 333/333/166 (2026-12-08)

Log: `../results/mebench/mebench_log_psp3008_b11.txt`; screenshots `../results/mebench/shots_b11/`. Battery -- % AC,
`me_on.txt` + `t9_on.txt`, no fault, DONE. The phase-1 rows repeat earlier builds (ME 331.34 MHz).

## T9a: the slim's ME eDRAM is 4 MB of real memory, live only with 0xBC100050 bit 0 set

| T9a run | 0xBC100050 stored by the ME | saved | pass A | pass B | after restore | verdict |
|---|---|---|---|---|---|---|
| GE 2 MB mode | 6 (W5) | 0 ×6 | 0 ×6 | 0 ×6 | 0 ×6 | **INACTIVE**: reads 0, ignores writes |
| one start, owner-approved W5'' | **7** | 0 ×6 | **ED0A0000 … ED0A0005** | **ED0B0000 … ED0B0005** | 0 ×6 | **4 MB**: 6 distinct markers, drift 0/18, restored 6/6 |
| GE 4 MB mode | 6 (W5) | 0 ×6 | 0 ×6 | 0 ×6 | 0 ×6 | INACTIVE |

- **With bit 0 of the ME's 0xBC100050 set** (store 7, Sony's own boot value), all six words read back exactly what was
  written, in both write orders:
  - offsets 0, 0x100000, 0x200000, 0x300000, 0x1FFFFC, 0x3FFFFC;
  - 2 MB aliasing is ruled out;
  - together with build 10's bus error at 0x400000, **the ME eDRAM is 4 MB of real memory.**
- **With bit 0 clear** (our phase-1 W5 = 6), the eDRAM window still decodes (no fault), but every read returns 0 and
  every write is lost. So **bit 0 of the ME-side 0xBC100050 is the ME's eDRAM enable** (uofw names it
  `sceSysregMeBusClockEnable`).
  **Revised by build 13:** the same W5 = 7 step was inert there, and a W5 = 6 start was live. Bit 0 alone does not
  decide it (see "Phase 2, build 13").
- No background rewriting at these six words over 300 ms (drift 0/18). A longer or larger test was not done.
- The original words were 0 even in the live (W5 = 7) start [I]. Two possible reasons:
  - the eDRAM is DRAM, and while our earlier W5 = 6 starts had its clock off it may have lost its contents (no
    refresh);
  - or those words really are 0.

  Either way, the OS ME program's eDRAM state does not survive our takeover. That does not matter: the OS reloads it
  at boot.
- **The main CPU's view of 0xBC100050 stayed 0x0000D41D throughout.** The ME's store sets the ME's own view only.

## T9c again: GE 4 MB mode

`sceGeEdramSetSize(4 MB)` rc 0, VRAM +0 / +2 MB markers distinct, restored, SetSize(2 MB) rc 0. The same as build 10.

## Both eDRAMs, both consoles

| | PSP-1000 | PSP-3008 |
|---|---|---|
| GE eDRAM (VRAM) | 2 MB (driver getters) | **4 MB**, proven by writing |
| ME eDRAM window | 0…0x1FFFFF (bus error at 0x200000) | 0…0x3FFFFF (bus error at 0x400000) |
| ME eDRAM content | not tested (the fault came before any write) | **4 MB real memory** with 0xBC100050 bit 0 set; inert (reads 0) with it clear |

**Not yet shown:**
- **That the GE's upper 2 MB and the ME eDRAM are physically separate.** The GE 4 MB-mode T9a ran with W5 = 6, where
  the ME eDRAM is inert, so it could not show interference. The firmware keeps separate 4 MB save areas for each, which
  points to separate memory [I].
- **ME eDRAM latency and bandwidth.**

---

# Phase 2, build 12 - PSP-3008, 333/333/166 (2026-12-08)

Log: `../results/mebench/mebench_log_psp3008_b12.txt`; screenshots `../results/mebench/shots_b12/`. Battery -- % AC,
`me_on.txt` + `t9_on.txt` + `t10_on.txt`, DONE.

- **Phase-1 rows and T9: the same as build 11.**
  - T9a with W5 = 6: INACTIVE.
  - W5'' = 7: 4 MB, six distinct markers, restored 6/6.
  - T9c: GE 4 MB real.
  - T9a in GE 4 MB mode with W5 = 6: INACTIVE.
  - SetSize(2 MB) rc 0.
- **Breadcrumbs** for T0 cycles 0 and 1: every step logged, all fine.
- **T10 stopped at its first check.**
  - The start with W5''' = 7 came up normally ("ME alive", "W5 stored 7").
  - But a 4 KB uncached fill + check at eDRAM offset 0 found **1024 of 1024 words wrong**.
  - The fill and check code is correct (checked in the disassembly: the same uncached base and the same pattern), so
    the ME eDRAM was inert at that start, although the stub stored 7.
- **What differs from build 11's working W5'' start in the same run:** between the two 7-starts came
  `sceGeEdramSetSize(4 MB)` and then `sceGeEdramSetSize(2 MB)` (T9c), plus one W5 = 6 start.
  - Those GE calls also call `sceSysregSetAwEdramSize(1)` / `(0)` (uofw `ge.c`), and uofw does not identify the
    register that function writes.
  - **Most likely [I]:** the GE eDRAM size switch also switches something the ME eDRAM needs, and switching back to
    2 MB does not restore it.
  - Build 13 is planned to test this directly.
  - **Refuted by build 13:** there the eDRAM was inert from the first 7-start, before any GE size switch.

---

# Phase 2, build 13 - PSP-3008, 333/333/166 (2026-12-08)

Log: `../results/mebench/mebench_log_psp3008_b13.txt`; screenshots `../results/mebench/shots_b13/`. Battery -- % AC,
model 8, fw 6.61, `me_on.txt` + `t9_on.txt` + `t10_on.txt`, DONE. Per the owner, builds 12 and 13 each started after a full
power-off (not sleep).

- **Phase-1 rows and T2e:** the same as builds 11 and 12 (ME 331.34 MHz).
- **The register rows are identical to builds 10-12:**
  - before the takeover: BC1000FC, BC100068, BC2000xx, BC10004C = 0x40, BC100040 = 0x82000002,
    BC100050 = 0x0000D41D, BD400008 = BD400400 = 0;
  - at the end: BC10004C = 0x44 (ME held in reset).

  So whatever decides the ME eDRAM is not in these registers.

## ME eDRAM liveness: the same steps gave the opposite results

One row per ME start, in run order. "Live" means the fill-and-check read back what was written; "inert" means reads
return 0 and writes are lost.

| ME start | W5 stored by the ME | GE mode at the check | b11 | b12 | **b13** |
|---|---|---|---|---|---|
| phase-1 start (T9a) | 6 | 2 MB, no switch yet | inert | inert | inert |
| W5'' (T9a) | 7 | 2 MB, no switch yet | **live** | **live** | **inert** |
| T10 first W5''' | 7 | 2 MB (b12: after the T9c round trip; b13: no switch yet) | - | inert | inert |
| ↳ P0 / P1 / P2 / P3 (same start) | 7 | 2 → 4 → 4 → 2 MB | - | - | inert ×4 |
| revive, second W5''' (P4) | 7 | 2 MB, after the round trip | - | - | inert |
| T9c restart, T9a after `SetSize(4 MB)` | 6 | 4 MB | inert | inert | **live** (4 MB, 6 distinct markers, restored 6/6) |

What build 13 shows:
- **Liveness never changed within one ME start.** P0-P3 were four checks of 1024 words in one start, around
  `SetSize(4 MB)`, the VRAM marker phase and `SetSize(2 MB)`: all inert.
  - Every change seen so far came across a park and restart.
  - The one inert → live change (the T9c restart) was checked only after that run's **second** `SetSize(4 MB)`, so
    it may come from the start or from that call. The first `SetSize(4 MB)` changed nothing.
- **Neither the W5 value nor the GE mode decides it.** The W5 = 7 start that was live in b11 and b12 was inert in b13.
  The W5 = 6 start in GE 4 MB mode, inert in b11 and b12, was live in b13.
- **The GE size switch is not what disables it:** it was inert before any switch.
- **The register written by `sceSysregSetAwEdramSize` is identified:** `SetSize(4 MB)` changed the main CPU's
  **0xBC100040 from 0x82000002 to 0x82000102** (bit 8), and `SetSize(2 MB)` restored it.
- **The ME's store to 0xBC100050 does not reach the main CPU's register.** The main CPU read 0x0000D41D at every point,
  whether the ME stored 6 or 7. The ME itself reads 0xBC100040 and 0xBC100050 as 0xFFFFFFFF. Whether the ME store
  reaches any register is therefore unknown.
  - The "bit 0 = enable" model fits all 3 probed starts of b11, 3 of 4 in b12 and 1 of 5 in b13.
  - Its matches all came in the same run order (6, then 7, then 6), so they may reflect the order, not W5.
- **In every live check the six words read 0 before being written.**
- **The VRAM markers were unaffected (4/4).** The ME was inert during that phase, so this still says nothing about
  whether the GE's upper 2 MB and the ME eDRAM are physically separate.

## Run 2 of build 13: identical, and builds 12 and 13 do the same thing up to W5''

- **Run 2** (`mebench_log_psp3008_b13_run2.txt`): cold boot, nothing launched or played in the XMB, AC, 100 %.
  - Every eDRAM line is identical to run 1: inert at the phase-1 start, at W5'' = 7, at T10, at P0-P4, and live at
    the T9c restart (4 MB, restored 6/6).
  - So **build 13 is deterministic from a cold boot.** XMB activity before the launch is unlikely to be the cause:
    run 1 and run 2 match.
- **The original build-12 binary was rebuilt byte for byte** from the saved sources (EBOOT md5 5242e511…, ELF
  161f1d8d…). Build 13 also rebuilds to its own md5, so the builds are reproducible.
- Comparing them:
  - `me_work.o` (the ME program) and `mebench.h` have identical sources;
  - the reset stub and `k_start` differ only in addresses;
  - code in the linked program is 0x3F0 bytes later in build 13, data 0x7C0 later;
  - `main.c` up to the W5'' T9a differs only in three places, none of which touches hardware: `noinline` on the
    W5'' function, an extra `g_me_ok = 0`, and arming through `me_boot_arm_w5` instead of a direct flag set.
- **So up to W5'' the two builds do the same thing at different addresses.**
- Either:
  - the eDRAM depends on where our code or data sits, which would be very unusual; or
  - something outside the program changed between the morning runs (b11 and b12, live at W5'') and the afternoon
    runs (b13 ×2, inert).

  No ARK setting or plugin file on the card changed in between.
- **The decisive test needs no new code:** run the exact build-12 EBOOT again from a cold boot.

## Candidates for the hidden state (1 and 2 ruled out: see "The result follows the binary" below)

1. **Set before the launch, by the XMB or the boot.** Not carried from the previous MEBENCH run: b12 and b13 both
   started after a full power-off.
   - The XMB's own ME use (video previews, music) and the reboot into the app both run Sony's ME code and
     `me_wrapper`.
   - `me_wrapper` switches the AVC power rail through syscon (`sceSysconCtrlTachyonAvcPower`). It records the rail's
     state in the main CPU's **0xBC100070 bit 2**, a register our reads did not include.
   - At boot it turns the rail off only if that bit is set (uofw `me_wrapper.c:226, 280-300`).
   - A rail left on or off by XMB activity before the launch would not show in any register we read.
   - This explains a difference between runs, not the change inside b13 (inert, then live at the last start).
2. **A race at ME start.** Something in the takeover itself (reset release, the stub's first stores, the time since
   the previous park) lands either way, so each start is a coin flip.
   - b11-b13 have 12 probed starts, 3 of them live. That does not rule this out.
3. **The ME store does reach an ME-local register, but another input interacts with it.** For example the history of
   ME-side stores, or the time since the previous start.

The next step is read-only observation plus repeated starts (build 14, once its table is approved).

## The result follows the binary: exact build 12 again, cold, and build 13 warm

- **Exact build 12, cold** (`mebench_log_psp3008_b12_exact_cold.txt`; full power-off, MEBENCH12 launched first;
  EBOOT md5 5242e511…):
  - T9a with W5 = 6 (GE 2 MB): inert.
  - **W5'' = 7 T9a: live, 4 MB** (pass A ed0a000x, pass B ed0b000x; restored 6/6).
  - T9c `SetSize(4 MB)`, then T9a with W5 = 6: inert. T10 with W5''' = 7: not live (1024/1024 wrong).
  - From T9b on, the log matches the morning build-12 run line for line.
- **Build 13, warm** (`mebench_log_psp3008_b13_warm.txt`; launched right after build 12, no power-off): every eDRAM
  line matches the two cold build-13 runs. Inert at W5'', at T10 and at P0-P4; live after the T9c restart.
- **So the boot state, warm versus cold, and the time of day are ruled out.** Six runs: each binary gives the same
  answer every time (build 11 x1 and build 12 x2: live at the W5'' start; build 13 x3: live only at the last start).
- **The operations of a start do not decide it either.** Counting ME starts (T0's 20, then the phase-1 start = #21):
  - **#22:** build 12 and build 13 both run start with W5 = 7, then T9a. The history before it is the same. Build 12
    is live, build 13 inert.
  - **Build 12 #23 vs build 13 #26:** both run start with W5 = 6, then `SetSize(4 MB)`, then T9a. Build 12 is inert,
    build 13 live.
  - A toggle driven by our own writes cannot explain #22: both builds made the same writes in the same order before
    it.
- **What is left is the layout** (code 0x3F0 later, data 0x7C0 later in build 13) or the few strings that changed
  (header, title).

## Builds 15 and 16: build 12's code in build 13's layout (run: see the next section)

They are a layout bisect. Each is the exact build-12 sources plus padding:
- a code pad (`padtext.S`, never executed) linked after `main.o`;
- a read-only data pad (`padro.S`, never read) linked last.

`me_boot.o` and `me_work.o` are byte-identical to build 12's. `main.o` and `ui.o` differ in one instruction each, the
build number (`li 12` → `li 15` / `li 16`).

| build | code (me_stub / me_main) | data (g_edram_out, g_ctl_mem, me_bootblk, me_region, _gp) |
|---|---|---|
| 12 | 0880b080 / 0880c2b8 | 08832900, 08833480, 08833600, 08833a80, 0883a660 |
| 13 | 0880b470 / 0880c6a8 | 088330c0, 08833c40, 08833dc0, 08834240, 0883ae20 |
| 15 = 12 + pads 0x3F0 / 0x3D0 | as build 13 | as build 13 |
| 16 = 12 + pad 0 / 0x7C0 | as build 12 | as build 13 |

- **Write table:** build 12's. No new write and no new read.
- **What each outcome means:**

  | build 15 | build 16 | then |
  |---|---|---|
  | live at #22, like build 12 | — | not the layout: test the changed strings next |
  | inert at #22 | live at #22 | ME code addresses matter |
  | inert at #22 | inert at #22 | data addresses matter: split them per buffer |

## Builds 15 and 16 on the PSP-3008: the ME code's placement decides W5''

Run on the PSP-3008 (`mebench_log_psp3008_b15.txt`, `mebench_log_psp3008_b16.txt`,
`mebench_log_psp3008_b12_control_1209.txt`; AC). Order: build 15, build 16 warm, then build 12 as a control
after a forced power-off.

| build | layout | T9a W5 = 6 | W5'' = 7 T9a (#22) | T9a after T9c (#23) | T10 (#24) |
|---|---|---|---|---|---|
| 15 | code and data at build 13's addresses | inert | **inert** | inert | not live |
| 16 | code at build 12's, data at build 13's | inert | **live, 4 MB** | inert | not live |
| 12 control | build 12 | inert | **live, 4 MB** | inert | not live |

- **Data placement is ruled out:** build 16 has build 13's data addresses and behaves exactly like build 12. From
  T9b on, its log matches the control line for line.
- **Code placement flips W5'':** the same code at build 13's code addresses (build 15) is inert at #22, as build 13
  is.
- **Build 15 does not contradict build 13.** Build 15 runs build 12's sequence, which ends at start #24. Build 13's
  live start was #26, after the P0-P4 phase and a second W5''' start, which build 15 never runs. At every start both
  builds share (#21, #22) they agree.
- **Exit hang:** leaving build 16 for the XMB hung, after `==== DONE ====`, and the console switched itself off. See
  "Exit hang after build 16" below.

## Builds 17 and 18: which code's placement (run: see "Builds 17 and 18 on the PSP-3008")

Same method: exact build-12 sources, one 0x3F0 code pad at a different link position.
- `me_boot.o` and `me_work.o` are byte-identical to build 12's.
- `main.o` and `ui.o` differ in one instruction each, the build number.

| build | pad after | moves to build 13's offset (+0x3F0) | stays at build 12's |
|---|---|---|---|
| 15 (run) | `main.o` | `me_boot.o` (stub, `k_start`, `me_fault`), `me_work.o` (`me_main`, `cmd_edram_*`), `ui.o`, libs | `main.o` |
| 17 | `me_boot.o` | `me_work.o` (`me_main` 0880c6a8 = build 13), `ui.o`, libs | `main.o`, `me_boot.o` |
| 18 | `me_work.o` | `ui.o`, libs | `main.o`, `me_boot.o`, `me_work.o` |

Data moves +0x3F0 in both, already shown not to matter. The write table is build 12's: no new write and no new read.

| build 17 | build 18 | the placement that decides W5'' |
|---|---|---|
| inert | live | the ME's own code (`me_work.o`: `me_main`, `cmd_edram_test`) |
| live | live | `me_boot.o`: the reset stub, `k_start`, `me_fault` (the stub stores it into ME CP0 $25) |
| inert | inert | `ui.o` or the libraries (main-CPU timing) |

## Exit hang after build 16

- **The exit path.**
  - After `DONE` the results screen runs.
  - A button calls `leave()`; HOME calls the exit callback. Both reach `sceKernelExitGame`.
  - The ME was already stopped and acknowledged, held in reset: `0xBC10004C` = 0x44 in "R after".
  - The GE eDRAM was back at 2 MB (logged).
  - `scePowerLock(0)` is still held; the reboot into the XMB releases it.
- **Build 16 runs build 12's exit code.** The instructions are the same, at the same addresses; only data addresses
  differ. Build 12 and build 15 left for the XMB normally.
- **So it is not the exit code.** The difference is the history: build 16 was the second ME takeover in one boot.
- **Hypothesis (untested):** after a takeover, the next ME user is Sony's own ME boot when the XMB needs the ME.
  - That boot may hit the same hidden eDRAM condition as our starts.
  - Sony's ME firmware runs from the ME eDRAM, so an inert eDRAM would leave the main CPU waiting for an ME that
    never answers.
- **Until this is understood:**
  - power the console off between MEBENCH runs (warm and cold give the same results, so nothing is lost);
  - after each run, note whether the exit to the XMB worked and whether XMB music plays (Sony's ME).

## Builds 17 and 18 on the PSP-3008: the ME's own code placement decides W5''

Logs: `mebench_log_psp3008_b17.txt` and `mebench_log_psp3008_b18.txt` (AC, each from a full power-off).

| build | moved +0x3F0 | W5'' = 7 T9a (#22) | other starts |
|---|---|---|---|
| 17 | `me_work.o` (the ME's code), `ui.o`, libraries | **inert** | as build 12 (inert, inert, T10 not live) |
| 18 | `ui.o`, libraries | **live, 4 MB** | as build 12 |

- From T9b on, the two logs differ only in that line and the ack time.
- **What decides it:** where the ME's own program (`me_main`, `cmd_edram_test`, ...) sits in main RAM.
  - The reset stub, `k_start` and `me_fault` are excluded (they stay at build 12's addresses in build 17).
  - The UI and the libraries are excluded (build 18).
  - Data placement was already excluded by build 16.
- **The mechanism is not known.** Every instruction the ME runs is the same. Candidates:
  - the ME's instruction-fetch addresses in main RAM;
  - cache-index alignment of its loops;
  - an alignment-dependent timing of the first eDRAM access after reset.
- **The b18 log holds two launches.** The first stops right after the T9b line. The next step there is the
  `sceGe_driver` lookup and two kernel calls (`GetHwSize`, `GetSize`), before T9a. What happened to that launch is
  not recorded.

## Exit hangs: two in about fifteen exits, about the rate our other ME port has

- **Hangs:**
  - build 16 (warm, after build 15);
  - build 17 (cold, one takeover).

  Both logs are complete to `DONE`, with the ME stopped (acknowledged) and held in reset. The power-off came during
  the exit to the XMB.
- **Clean exits:** builds 5-13, 15 and 18, and the build-12 control.
- **No common factor:**
  - build 16 has build 12's code addresses, while build 17's ME code is moved;
  - build 15 also moves the ME code, and exited normally.
- **Our other ME-using port is no better.** Its exit reboots into the XMB and powers off on about 10-12 % of exits (5 in roughly 40-50
  since build 46).
  - An exit fix that orders the shutdown and keeps the power lock until the reboot did not remove it.
  - A plain test EBOOT with no ME also powered off once after `sceKernelExitGame`.
  - Its last write-up rates a console-intrinsic cause (power path or board, reboot into the XMB) as likely, with "the
    ME left with our stub, held in reset, across the reboot" as the open alternative.
  - A "power-off" here is a kernel hang: SYSCON cuts the power when the watchdog is no longer fed.
- **What that port does at exit and MEBENCH does not:**
  - unregisters its ME power callback;
  - waits for the buttons to be released;
  - runs one exit path for every caller;
  - logs a line before each step.

  Both leave the ME held in reset with the stub at 0xBFC00000, keep `scePowerLock` until the reboot, and reload
  nothing of Sony's ME.

## Build 19: build 12 with an ordered, logged exit (prepared, not run)

- **What it is:**
  - build 12's objects, unchanged, in the same order;
  - plus `exitseq.c` linked last, hooked in with the linker's `--wrap` for `sceKernelExitGame`,
    `scePowerRegisterCallback` and `sceIoOpen`.
- **So every build-12 function keeps its address:** `k_start` 0880a188, `me_stub` 0880b080, `me_main` 0880c2b8.
- **Checks:**
  - `me_boot.o` and `me_work.o` are byte-identical; `main.o` and `ui.o` differ only in the build number;
  - all three exit call sites go through the wrapper;
  - me_check and stub_check pass.
- **The exit:** five steps, each logged (written and closed) before the next. The last line before a power-off shows
  where it hung.
  1. The request, and which thread made it. Only the first caller runs the sequence.
  2. ME state and 0xBC10004C / 40 / 50 and 0xBD400400 through the approved read-only `k_regs`.
  3. The power callback unregistered.
  4. All buttons released (at most 2 s), then 100 ms.
  5. `sceKernelExitGame`.
- **No new kernel write or read.**
- **What it does not do:** stop the power-offs if they are console-intrinsic. It says whether they happen inside
  our code or during the reboot.

## The ME cannot reach main RAM from 0x09000000 on

CMPBENCH build 4: the ME's `sw` and `lw` at 0x092b1f40 take a data bus error (Cause 0x1c). 0x08a75d00 works, and so
does 0x08db2000..0x08f2e67a.
- **The boundary fits a 16 MB window, 0x08000000-0x08FFFFFF.** mcidclan's ME samples say the same: their reset
  handler stores 0xBC100040 = 2, commented "allow 64MB ram (default is 16MB)".
- **Our stubs make that same store from the ME** (W4', 2 on 64 MB models; CMPBENCH logged "W4' wrote 2"), and the
  window is still 16 MB. Either:
  - the ME-side store to 0xBC100040 does not land (the ME also reads 0xBC100040/50 as ffffffff); or
  - the limit is elsewhere, e.g. the memory-protection registers 0xBC000000-0x2C / 0x30-0x44. mcidclan's custom-core
    writes -1 there; we never write them.
- **Rule for now:** every buffer the ME touches must lie below 0x09000000. Allocate the ME's buffers early or low,
  and check the address at start-up.
- **Read-only next step** (needs a table entry for the owner): main-CPU kernel reads of 0xBC000000-0x2C and
  0x30-0x44, and ME `lw` probes at 0x08FFFFFC and 0x09000000 inside one of our own buffers.

## PSP-1000: exact build 12, and the ME's 16 MB main-RAM window on both models

**`mebench_log_psp1000_b12.txt`** (model 0, AC):
- **T9a with W5 = 6:** offsets 0 and 0x100000 read 0.
  - The third read (0x200000, outside the fat's 2 MB window) takes a data bus error. Cause 0x1c, EPC 8880b1fc, inside
    `cmd_edram_test`'s save loop; BadVAddr is not meaningful for a bus error.
  - The ME restarts and the fault path skips W5'', so **the fat's W5'' start (#22) never ran**.
- **T10, W5''' = 7 (#23, 2 MB window):** not live (1024/1024 wrong). On the PSP-3008 the same start number is not live
  either.
- **The exit to the XMB was normal.** So were three more programs that day, one with an ME takeover.

**CMPBENCH build 5 on the PSP-1000:** ME window scan, 9 addresses, last good 0x08ffff80, first fault 0x09000000
(Cause 0x801c, a bus error in a branch delay slot). The same boundary as on the PSP-3008, with W4' storing 1 there and 2
on the slim.
- **The ME reaches exactly 16 MB of main RAM, 0x08000000-0x08FFFFFF, on both models,** whatever our stub stores into
  0xBC100040.
- The fat has 32 MB, so this is not the RAM size. Next: read the memory-protection registers (below).

## Build 20: the PSP-1000's W5'' start (prepared, not run)

Build 19 (exact build 12 plus the logged exit) plus one more `--wrap`, on `me_boot_start`:
- **When:** only on model 0, only once, only when the previous start recorded an ME exception (build 12's T9a fault).
- **What:** the restart after that fault becomes a W5'' = 7 start. That is start #22, the slim's live position.
- **The check:** build 12's own ME code (`cmd_edram_ops`, as T10 uses) fills three 4 KB blocks, at 0x000000, 0x100000
  and 0x1FF000, then checks all three. A 1 MB mirror would show as a mismatch.
- **On the slim nothing changes against build 19.**
- **Build 12's code addresses are kept:**
  - `k_start`, `me_stub`, `me_fault`, `cmd_edram_test`, `cmd_edram_ops`, `me_main` all at build 12's addresses;
  - `me_boot.o` and `me_work.o` byte-identical; `main.o` and `ui.o` differ only in the build number.
- **New against build 12's table:**
  - W5'' on the fat's after-fault restart;
  - E5' (3 x 4 KB fill/check inside 2 MB on that start).

  Both need the owner's OK.

## Next read-only step: the memory-protection registers

| # | who | what | when |
|---|---|---|---|
| R5 | main CPU, kernel (the existing kuKernelCall read helper) | READ 0xBC000000-0xBC00002C (12 words) and 0xBC000030-0xBC000044 (6 words) | before the first ME takeover and right after the ME window scan |

- **Nothing is written.** mcidclan's custom-core and tinyme write -1 to the same ranges to unlock memory for the ME.
  We only read them.
- **What to look for:** 0xBC000000-0x0C are four words = 32 nibbles. If each nibble covers 1 MB of 0x08000000-0x09FFFFFF,
  a 16 MB boundary would show as a change between the first two words and the next two.

## Build 19 on the PSP-3008: same eDRAM answers as build 12, and the exit log works

`mebench_log_psp3008_b19.txt` (AC):
- **eDRAM:** W5'' live (4 MB), the other T9a inert, T10 not live - the same as build 12, as expected with build 12's
  code addresses.
- **The exit (HOME menu) reached the XMB.** The five exit lines were written:
  - ME held in reset (0xBC10004C = 0x44);
  - power callback unregistered;
  - `sceKernelExitGame` 2146 ms after the request.
- **The wait for released buttons timed out (2 s)** because its mask also counted HOME and the system bits. Build 20
  waits for the 12 game buttons only and logs the raw word.
- One clean exit says nothing about a 10-20 % power-off rate. The log shows the last step reached when the next one
  happens.

## Build 20 on the PSP-1000: inert at the W5'' start, but only one kind of check has ever been tried there

`mebench_log_psp1000_b20.txt` (on battery):
- **#22, after T9a's fault, started with W5'' = 7:** three 4 KB fill/check blocks at 0, 1 MB and 0x1FF000 are all
  wrong (1024/1024 each): **inert**. T10 (#23, W5''' = 7) is not live.
- **Exit:** buttons released after 100 ms; `sceKernelExitGame` 166 ms after the request; back at the XMB.
- **This does not show that the fat's eDRAM cannot be live.** Over every log, the two checks split cleanly:
  - every live reading (10, all PSP-3008) came from the T9a command (`cmd_edram_test`, ME D-cache left alone);
  - the fill/check command (`cmd_edram_ops`; T10, P0-P4, build 20; the ME D-cache written back and invalidated by
    index around it) is 0 live in 30;
  - the two never ran in the same start.

  On the fat only the second kind can run, because the T9a command faults at 0x200000.
- **Build 21 (prepared) runs both kinds in one start, with build 12's ME code unchanged:**
  - on the PSP-3008, at the live W5'' start: fill/check with and without the D-cache flush, then the T9a command
    again;
  - on the PSP-1000: fill/check with and without the flush.

## Build 21 on the PSP-3008: the fill/check test sees a live eDRAM too

`mebench_log_psp3008_b21.txt` (AC). In the live W5'' start (#22), after build 12's T9a:
- fill/check 4 KB with the ME D-cache left alone: 0 wrong;
- fill/check 4 KB with the D-cache written back and invalidated around it: 0 wrong;
- the T9a command again: live, restored 6/6.

**So both kinds of check read a live eDRAM, and the 30 earlier fill/check "dead" readings were dead starts.**
- The PSP-1000's inert result at #22 and #23 is real, but only for build 12's code placement. On the PSP-3008 that
  placement decides liveness, and only one placement has been tried on the PSP-1000.
- **Settled:**
  - ME eDRAM liveness is deterministic per binary and per start;
  - the placement of the ME's own code and the start sequence decide it;
  - data placement, the boot state, warm vs cold, the GE eDRAM size and the W5 value alone do not;
  - a 4 KB fill/check is a valid runtime liveness test.
- **Open:**
  - the hardware mechanism;
  - whether the PSP-1000's eDRAM can be live at another placement;
  - why the ME reaches only 16 MB of main RAM;
  - the exit power-offs.
- **For ports:**
  - do not rely on ME eDRAM; if it is used, test it at start-up and fall back;
  - keep every ME buffer below 0x09000000.

## Builds 19 and 21 on the PSP-1000: the exit log, and the fat's W5'' start is inert to both checks so far

`mebench_log_psp1000_b19.txt` and `mebench_log_psp1000_b21.txt`:
- **Build 19:** the same eDRAM answers as build 12 on this model (T9a faults at 0x200000; T10, #23, not live). The exit
  wrote all five lines; the button wait timed out after 2.1 s, as on the PSP-3008 (fixed in build 20).
- **Build 21:** T9a faulted at 0x200000 again, and the restart after it stored W5 = 7 (#22).
  - fill/check 4 KB with the D-cache written back and invalidated around it, at 0, 1 MB and 0x1FF000: 1024 / 1024 /
    1024 wrong, **inert** (log line 118).
  - The second line, the same check with the D-cache kept (0x40000 / 0x140000 / 0x1BF000), is cut off in the middle:
    the exit hook (`exitseq.c`) and build 12's code append to the same log through two handles, and build 12's next
    line overwrote it. Its result is not known.
  - T10 (#23, W5''' = 7): not live (1024 of 1024 wrong).
  - Exit: buttons released after 100 ms, `sceKernelExitGame` 165 ms after the request.
- So on the PSP-1000 the eDRAM was inert at #22 and #23 with build 12's code placement, by the fill/check. Whether a
  T9a-style check in the same start would see it live, and whether another placement makes it live, is open.

Build 21 is the MEBENCH of PSPBench 1.5. This folder is its source: `make BUILD_NUM=21` rebuilds `EBOOT.PBP` with the
MD5 in `MD5SUMS.txt`.
