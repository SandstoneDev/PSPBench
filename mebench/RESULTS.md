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
