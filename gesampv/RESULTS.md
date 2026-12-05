# GESAMPV results

**English** · [Русский](RESULTS.ru.md)

PSP-3008 (TA-095v2), firmware 6.61 with ARK, stock 333/166 MHz, 2026-12-05.
- **Build 2** (the release build) is the published result.
- Build 1, the first run, is kept below as earlier evidence.

Raw log, both runs in one file, exactly as the PSP wrote it: [../results/gesampv/gesampv_log_hw_psp3008_b1_b2.txt](../results/gesampv/gesampv_log_hw_psp3008_b1_b2.txt).
The build 1 block starts at line 1, the build 2 block at line 29.

Screenshots saved by the PSP:
- build 2: [psp3008_gesampv_b2_333.png](../screenshots/gesampv/psp3008_gesampv_b2_333.png). All rows are green.
- build 1: [psp3008_gesampv_b1_333.png](../screenshots/gesampv/psp3008_gesampv_b1_333.png).

## Build 2: % of time the GE was busy

`sh` and `shd` are research columns; do not use them as GE load (see "What did not work").

| Case | Workload | truth | iso | polling `fe` | any list active `ub` | **frame replay** | replay − truth | `sh` | `shd` |
|---|---|---|---|---|---|---|---|---|---|
| C0 | idle 300 ms | 0 | – | 0.00 | 0.00 | – | – | 0.00 | 0.00 |
| C1 | one long pre-built list | 100 | – | 99.92 | 99.92 | – | – | 99.92 | 99.92 |
| C2 | 4 ms drawing / 4 ms CPU | 50.87 | – | 48.94 | 49.27 | – | – | 48.94 | 48.94 |
| C3 | starved: 120 strips, 60 µs CPU after each | 15.36 | 19.14 | 0.00 | 98.65 | **15.51** | +0.15 | 2.88 | 88.02 |
| C3raw | C3 without the stall fix | 15.38 | 19.17 | 98.12 | 98.12 | **15.53** | +0.15 | 98.12 | 98.12 |
| C4 | starved, 15 µs | 49.52 | 61.72 | 0.00 | 95.40 | **50.35** | +0.83 | 0.00 | 0.00 |
| C5 | 40 quads of 32640 px, 150 µs | 46.44 | 45.25 | 0.00 | 98.26 | **47.07** | +0.63 | 0.93 | 0.93 |
| C5d | C5 with 40 µs | 96.64 | 94.22 | 0.00 | 96.35 | **97.55** | +0.91 | 91.97 | 91.97 |
| C6 | 8 quads + 80 strips, 40 µs | 35.52 | 40.34 | 5.47 | 97.08 | **36.00** | +0.48 | 5.47 | 5.47 |
| C6s | C6 + a SIGNAL | 35.04 | 39.78 | 4.87 | 97.29 | **35.71** | +0.67 | 4.87 | 4.87 |
| C7 | C3 with a late frame end | 14.34 | 17.90 | 0.00 | 99.08 | **14.56** | +0.22 | 2.77 | 2.77 |
| C8 | strips and quads alternating | 73.26 | 73.89 | 0.00 | 96.94 | **73.63** | +0.37 | 93.06 | 93.06 |

**Frame replay works in every case.** It is +0.15 to +0.91 points from truth.
- In GE time it reads 0.5–1.9% above the pre-built list; for example C3 1.289 vs 1.276 ms, C5 3.031 vs 2.990 ms.
- It works with and without the stall fix (C3raw).
- It worked with a SIGNAL inside the frame (C6s).
- The GE state was saved and restored in all 50 replays.
- Build 1 agreed (+0.20 / +0.49 / +0.59 in C3 / C5 / C6), so the result repeats across runs.

**Polling (`fe`) is exact when the GE is the bottleneck:** 0 / 99.9 / 48.9 against 0 / 100 / 50.9.
- It reads 0% whenever the CPU feeds the GE one draw at a time, even when the GE is busy most of the time (C8: 73%).
- Read it as "how busy the command reader is", not as "how busy the GE is".
- Without the stall fix it reads 98% for a GE that is 15% busy (C3raw): the driver quirk.

## What did not work

**Command registers (`sh`) and the drain model (`shd`).**
- Build 2 fixed build 1's timing bug: the frame-end interrupt now pairs with the right frame.
- The drain measurements now make physical sense:
  - In C3 the GE is already idle when the frame end arrives, so 28 of 30 are correctly marked as "GE was idle".
  - In C8 the last draw is a big quad, and the drain reads 84 µs (one quad takes ≈ 73 µs).
- The estimates are still far off: 88.0 vs 15.4 (C3), 0.9 vs 46.4 (C5), 93.1 vs 73.3 (C8).
- `sh` alone changed from 26.6 to 2.9 in C3 between builds. That tells how fragile it is.
- The cause is the hardware fact below: the command registers show what the GE has *read*, not what it is drawing.

**Per-mesh attribution by vertex address** works only when the meshes are limited by vertex work.

| Case | strips' share, truth | build 2 | build 1 |
|---|---|---|---|
| A9 (full load, 16 quads then 64 strips) | 36.3% | 99.6% | 99.2% |
| C8 (starved, alternating) | 12.5% | 68.3% | 50.8% |
| GEBENCH V4 (full load, two vertex-limited meshes) | 58.0% | – | 57.2–58.5% |

## Hardware facts (both runs)

1. **SIGNAL fires when the GE reads it; FINISH fires when the drawing is done (X1).**
   - The list was SIGNAL → 24 quads → SIGNAL → FINISH, sent all at once.
   - Build 2: the block took 1.800 ms, and the interrupts came at 0.038, **0.543** and 1.883 ms.
   - Build 1: 1.575 ms, with 0.033, **0.313** and 1.654 ms.
   - Timing render passes with `sceGuSignal` markers therefore moves pixel-heavy work into the next pass, by up to ~1.3 ms.
     Only the time from the first signal to FINISH is right.
2. **The GE reads commands about 1.35 ms ahead of what it draws (X2).**
   - After the 24 quads were sent with one CALL, the command reader reached the end at 0.456 ms (build 2) / 0.223 ms (build 1).
   - The block took 1.800 / 1.575 ms.
   - The lead was 1.34 / 1.35 ms in both runs: about 18–21 of these quads waiting inside the GE.
   - Every `sceGeGetCmd` register reports what was read, not what is being drawn.
3. **The cost of a draw sent on its own (X3) is close to its cost inside a long list, but the method is noisy for small draws.**
   - 240×136 quad: 72.8 / 73.2 µs alone vs 74.9 µs in a list (builds 2 / 1).
   - 240-triangle strip: 13.25 / 9.88 µs alone vs 10.63 / 10.66 µs in a list.
   - The fixed cost of an empty list's FINISH also moved, from 8.4 to 12.9 µs.
   - So the `iso` column can sit up to ~25% above `truth` for the tiny-strip cases.
   - Replay and `truth` measure the same pipelined cost. If tiny draws really cost more when sent one at a time, both would read low by that much.

## Cost of the sampler (build 2)

| Period | Samples/s | CPU-bound loop slower by | GE speed change | 50% duty: truth / `fe` |
|---|---|---|---|---|
| 50 µs | 4620 | 10.7% | +0.00% | 51.3 / 48.1 |
| 100 µs | 4630 | 10.7% | +0.01% | 51.2 / 48.2 |
| 200 µs | 4620 | 10.7% | +0.03% | 51.3 / 48.3 |
| 500 µs | 1940 | 4.3% | +0.01% | 51.2 / 49.1 |
| 1000 µs | 980 | 2.2% | −0.00% | 51.1 / 50.0 |
| 100 µs, command registers off | 4630 | 10.7% | +0.05% | 51.2 / 49.2 |
| 100 µs, priority below the main thread | 0 while the CPU works | 0% | 0.00% | 51.2 / **100** |

- Each sample costs about **23 µs of CPU**: two thread switches and a timer. The calls themselves take 1.3–1.7 µs.
- Build 1 measured 24 µs, with 11.2 / 4.6 / 2.4% for the rows above.
- The rate cannot go above ~4.6 kHz.
- The module's default is 1000 µs with the command registers off: polling only, about 2.2% CPU. That exact combination
  was not run as one row. Its parts were: the 1000 µs row, and the "registers off" row, which costs the same as the row with them on.
- A sampler with a lower priority than the main thread only wakes while the main thread waits for the GE, so it reports 100%.

## Build 1 (earlier evidence)

| Case | truth | iso | `fe` | `sh` | `shd` | `ub` | frame replay |
|---|---|---|---|---|---|---|---|
| C0 | 0 | – | 0.00 | 0.00 | 0.00 | 0.00 | – |
| C1 | 100 | – | 99.92 | 99.92 | 99.92 | 99.92 | – |
| C2 | 50.83 | – | 49.05 | 49.05 | 49.10 | 49.10 | – |
| C3 | 14.75 | 13.70 | 0.00 | 26.60 | 93.61 | 98.34 | 14.95 |
| C3raw | 14.88 | 13.82 | 100.00 | 100.00 | 100.00 | 100.00 | – |
| C4 | 49.21 | 45.71 | 0.00 | 1.76 | 91.50 | 97.65 | – |
| C5 | 46.47 | 45.52 | 0.00 | 2.36 | 92.44 | 99.06 | 46.96 |
| C5d | 97.07 | 95.05 | 0.00 | 0.99 | 91.32 | 97.77 | – |
| C6 | 35.04 | 33.32 | 5.47 | 5.66 | 90.88 | 97.08 | 35.63 |
| C6s | 34.72 | 32.96 | 4.01 | 4.01 | 95.62 | 98.91 | – |
| C7 | 13.82 | 12.85 | 0.00 | 25.58 | 94.65 | 99.26 | – |
| C8 | 72.67 | 70.72 | 0.00 | 0.16 | 91.25 | 97.73 | – |

Build 1 ran the replay in C3, C5 and C6 only. It recorded the frame end *after* sending it, and the interrupt could arrive
before that; build 2 records it before sending. Build 1's screen coloured the rows by `shd`, which is why most of them are yellow.
