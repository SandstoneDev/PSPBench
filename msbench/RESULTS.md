# MSBENCH results

[Русская версия](RESULTS.ru.md)

> **[M] Measured on hardware, 2026-12-05. MSBENCH build 4, reproduced by build 5.**
> The raw log is [../results/msbench/msbench_log_hw_2026-12-05.txt](../results/msbench/msbench_log_hw_2026-12-05.txt), exactly as the PSP wrote it to `ms0:/PSP/GAME/MSBENCH/msbench_log.txt`.
> It holds seven blocks: build 4 run 0 (data creation) and runs A, B, C, D, then build 5 at 16K (333 MHz), then build 5 at ARK 443 (section 7).
> No PPSSPP number appears on this page.
> Cells are the median of 5 runs: **µs per operation**, or **MiB/s** where the header says so.
> **[S]** = an outside source, see the README. **[I]** = our inference from the numbers, not measured directly.

## Screenshots taken by the PSP (build 5, mscache 16K)

The PSP saved these itself (SELECT on the results screen). The original BMPs, byte for byte as written to the card, are in
[../screenshots/msbench/psp3008_msbench_b5_p1.bmp](../screenshots/msbench/psp3008_msbench_b5_p1.bmp) (written as `shot000.bmp`) and
[psp3008_msbench_b5_p2.bmp](../screenshots/msbench/psp3008_msbench_b5_p2.bmp) (`shot001.bmp`). The PNGs below are lossless conversions of them.

![MSBENCH build 5 on a PSP-3008, page 1](../screenshots/msbench/psp3008_msbench_b5_p1.png)
![MSBENCH build 5 on a PSP-3008, page 2](../screenshots/msbench/psp3008_msbench_b5_p2.png)

**Build 5 reproduces build 4.** Build 5 restructured the code but kept the measurements.
- Its run at 16K: all 50 rows `ok`, bad=0, probe window 16384, `boot_cpu_loop_us=30260`.
- Against build 4 run A (also 16K), **44 of 50 medians are within 1%** and 47 within 1.75%. Examples:
  O1 18.07 vs 18.12 ms, S1M 16.19 vs 16.20 MiB/s, AH overlap 104% vs 104%.
- The three outliers:
  - **K** (`sceIoLseek` alone) went from 6.3 to 7.4 µs (+1.1 µs).
    [I] Build 5 moved the random-offset generator into another source file, so each op adds a function call. A 6 µs operation shows that; the card is not involved.
  - **F0** (`fread` with newlib's default buffer) went from 595 to 500 µs.
    [I] newlib allocates that buffer itself. Build 5 allocates its other buffers later, so the default buffer lands at a different address.
    Alignment matters a lot (S64U), so quote F0 only as "500-600 µs". F4K, with our own 64-byte-aligned buffer, moved 1.75%.
  - **MC** moved +6.5%. That is within its own noise: build 4's two 16K runs already differed by 4.6%.

## Run identity

| Field | Value |
|---|---|
| Console | **PSP-3008**, motherboard **TA-095v2 (09g)**, EU, shipped with 6.35. Tachyon 0x00820000, Baryon 0x002E4000, Pommel 0x154, Polestar 0x124 (read with pspIdent) |
| Firmware | `fw_devkit=0x06060110` = 6.61, ARK CFW (`ms0:/PSP/SAVEDATA/ARK_01234/SETTINGS.TXT` active) |
| Card | **KIOXIA microSDXC 64 GB, UHS-I U1**, in a generic single-slot "Memory Stick PRO Duo compatible micro SD Adaptor" (back marking **OS-0003MS**, no brand). FAT32, 32 KiB clusters, 1 898 926 clusters ≈ 58 GiB, 4021 MiB free (6.8%) |
| Clock | `cpuclock:333`; reported 333/166; `boot_cpu_loop_us` = 30257-30259 in all 5 runs, which is 5 cycles × 2M iterations at 333 MHz = 30.0 ms. ⚠ The log's note "333MHz ~ 6000us" is wrong, see the README erratum |
| mscache | run 0 and run A: `mscache:16k`; B: `8k`; C: `4k`; D: `mscache, off`. Power cycle before each run |
| MC probe (window measured on the device) | A **16384** · B **8192** · C **4096** · D **0** (no pattern). It agrees with the setting in every run, in 5 of 5 repetitions each |
| Quality | All 50 rows `ok` in all 5 blocks, `bad=0`, `safety_trips=0`. Run 0 and run A (both 16k) agree within 0.5% on every row |
| Run 0 (data creation) | `create_big_us` = 3 356 021 → 32 MiB at **9.54 MiB/s** (1 MiB writes to a new file); 384 empty files at **23.8 ms per file** |

## 1. Open / close / probe — µs per operation

Path depth: `ms0:/PSP/GAME/MSBENCH/data/small.bin` is 5 directories deep. O5/O6 add 3 or 6 more.

| ID | Case | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|---|
| O1 | `sceIoOpen`+close, hit | 18 125 | 15 965 | 15 437 | **14 900** |
| O2 | `fopen`+fclose, hit | 18 195 | 16 040 | 15 530 | 14 990 |
| O3 | `sceIoOpen`, miss (`0x80010002`) | 18 104 | 15 942 | 15 427 | 14 892 |
| O4 | `fopen`, miss | 18 146 | 16 010 | 15 489 | 14 955 |
| O5 | `sceIoOpen`, depth +3 | 22 990 | 19 356 | 17 909 | 16 362 |
| O6 | `sceIoOpen`, depth +6 | 27 627 | 22 644 | 20 345 | 17 758 |
| O7 | open, first 32 files of a 384-entry dir | 19 732 | 17 070 | 16 366 | 15 564 |
| O8 | open, last 32 files of a 384-entry dir | 21 818 | 20 043 | 19 279 | 18 960 |
| O9 | `sceIoGetstat`, hit | 17 996 | 15 854 | 15 323 | 14 789 |
| O10 | `sceIoGetstat`, miss | 18 011 | 15 859 | 15 337 | 14 796 |
| O11 | Dopen + Dread of 386 entries (per listing) | 61 778 | 60 524 | 62 406 | 63 465 |
| O12 | `sceIoOpenAsync` + `WaitAsync` | 17 998 | 15 879 | 15 500 | 14 829 |
| O12 | … time until `sceIoOpenAsync` returns (avg / max) | 119 / 190 | 118 / 179 | 121 / 184 | 121 / 193 |
| WC | create + close + remove an empty file | 37 905 | 33 519 | 32 600 | 31 461 |
| WC | … split create / close / remove | 18 532 / 1 001 / 18 374 | 16 339 / 1 005 / 16 170 | 15 905 / 1 007 / 15 693 | 15 315 / 1 059 / 15 146 |

Derived:

| | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|
| Cost per extra directory level ((O6−O1)/6) | 1 584 | 1 113 | 818 | **476** |
| Scanning ~350 more entries of one directory (O8−O7) | 2 086 | 2 973 | 2 914 | 3 396 |
| `fopen` overhead over `sceIoOpen` (O2−O1) | 70 | 75 | 93 | 90 |
| Dread cost per entry (O11/386) | 160 | 157 | 162 | 164 |

- **The first open is not slower** than the 160th. `first_us_op` is within ±1.3% of the median on every O row, in every run, including run A right after a power cycle.
  - [I] So the firmware does not cache path lookups between opens. Every open costs the full ~15 ms again.
- [I] Path depth explains only part of the cost. With mscache off, 5 levels × 0.48 ms ≈ 2.4 ms of the 14.9 ms. The remaining ~12.5 ms per open is a fixed cost whose cause we have not measured.
- **Miss = hit** (±0.1%), **Getstat = open** (−0.7%), **`fopen` = `sceIoOpen` + 0.07-0.09 ms**.
- `sceIoOpenAsync` returns in **0.12 ms** and finishes in the same time as a synchronous open.
  - [I] Whether the remaining ~15 ms can overlap with CPU work depends on the async thread's priority, as section 4 shows for reads. This build did not measure it for opens.

## 2. mscache probe and sequential read — MiB/s (median)

| ID | Block | [S] BlackSPEED Kingston microSD, speedup off / on | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|---|---|
| MC | 512 B probe: one slow read every … | — | 32 reads (16 KiB) | 16 (8 KiB) | 8 (4 KiB) | none |
| MC | … slow read / fast read, µs | — | 1 124 / 40 | 674 / 39 | 413 / 39 | — / 208 |
| S512 | 512 B | 0.80 / 2.11 | **6.48** | 6.18 | 5.50 | 2.31 |
| S2K | 2 KB | 2.54 / 5.11 | 10.22 | 9.29 | 7.86 | 6.51 |
| S4K | 4 KB | — | 11.20 | 9.98 | 8.35 | 9.28 |
| S16K | 16 KB | — | 11.93 | 13.61 | 13.65 | 13.70 |
| S32K | 32 KB | 7.95 / 9.15 | 14.83 | 14.82 | 14.85 | 14.87 |
| S64K | 64 KB | — | 15.56 | 15.56 | 15.58 | 15.59 |
| S128 | 128 KB | — | 15.96 | 15.96 | 15.97 | 15.98 |
| S256 | 256 KB | — | 16.17 | 16.17 | 16.18 | 16.18 |
| S1M | 1 MB | 9.14 / 9.64 | **16.20** | 16.20 | 16.21 | 16.21 |
| S64U | 64 KB into a buffer at an odd address | — | 8.56 | 7.89 | 6.92 | **2.66** |
| F0 | fread 4K, newlib default buffer | — | 6.56 | 6.17 | 5.46 | **2.35** |
| F4K | fread 4K, vbuf 4K | — | 9.91 | 8.89 | 7.49 | 8.13 |
| F32K | fread 4K, vbuf 32K | — | 13.19 | 13.18 | 13.20 | 13.23 |
| F256 | fread 4K, vbuf 256K | — | 14.26 | 14.26 | 14.27 | 14.27 |

- **Plateau: 16.2 MiB/s** at blocks of ≥ 256 KB, the same with any mscache setting. 64 KB already reaches 96% of it.
- **The ceiling is the Memory Stick PRO bus, not the card.**
  - [S] Memory Stick PRO Specification Summary §4.1 (<https://uofw.github.io/upspd/docs/miscellaneous/MemoryStick_Pro_Specification_Summary_Non-Licensee_e.pdf>, PDF p13):
    "Maximum transfer rate: 19.7 MByte/s", described as "burst data transfer rate in consideration of overhead". The parallel interface is 4-bit at 40 MHz.
  - Our 16.2 MiB/s = 17.0 MB/s is **86%** of that.
  - The earlier [M] 18.6 MiB/s from the SandstoneDev psp-developer notes (an in-engine log on a PSP-3000 with a different card) = 19.5 MB/s = 99%.
  - [I] So the UHS-I speed of the KIOXIA card cannot matter above 19.7 MB/s.
  - [M] The missing 14% at 333 MHz is on the PSP's side, not in the adapter or card: overclocked to ≈ 453 MHz, the same card and adapter
    read 18.6 MiB/s = 99% of the specification (section 7).
- **Per sequential request** the overhead beyond the bytes is **0.15-0.18 ms** (S32K / S64K against S1M's byte rate).
  With the cache off, a 512 B read costs **0.21 ms**.
- **mscache makes small *sequential* reads faster:** S512 is 2.8× faster at 16K, and the default `fread` is 2.8× faster.
  - It does nothing at ≥ 32 KB.
  - It *slows* 16 KB reads at 16K (11.93 vs 13.70): [I] each read misses and pays a 16 KB `memcpy` (+0.17 ms).
- The MC probe gives the cost of one device read of the window size: 16 KiB ≈ 1.12 ms, 8 KiB ≈ 0.67 ms, 4 KiB ≈ 0.41 ms, 512 B ≈ 0.21 ms (cache off).
- **An odd destination address is a trap:** 2.66 MiB/s with the cache off (6× slower) and 8.56 with 16K.
  - [I] The driver seems to fall back to per-sector transfers: 64 KiB in 23.5 ms ≈ 128 × 0.18 ms.
  - Only +1 was tested. Whether 4- or 16-byte alignment is enough is not measured; use 64-byte aligned buffers.

## 3. Random read, seek, stdio fseek — µs per operation

| ID | Case | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|---|
| R1K | seek + read 1 KB | 2 488 | 1 811 | 1 490 | **1 468** |
| R4K | seek + read 4 KB | 2 585 | 1 873 | 1 899 | 1 977 |
| R16K | seek + read 16 KB | 3 716 | 3 676 | 3 315 | 2 824 |
| R64K | seek + read 64 KB | 8 885 | 8 083 | 7 402 | 6 363 |
| K | `sceIoLseek` alone | 6.3 | 6.3 | 7.0 | 6.3 |
| Q256 | fseek + fread 4K, vbuf 256K | **17 585** | 16 745 | 16 635 | 16 503 |
| Q32K | fseek + fread 4K, vbuf 32K | 4 281 | 3 472 | 3 313 | 3 188 |
| Q4K | fseek + fread 4K, vbuf 4K | 2 587 | 1 887 | 1 944 | 1 825 |
| QNB | fseek + fread 4K, unbuffered | 2 503 | 1 831 | 1 871 | 1 954 |

- **A random blob costs ≈ 1.6 ms + 74 µs/KB with the cache off** (fit to R16K/R64K), and ≈ 2.0 ms + 108 µs/KB at 16K.
  - The older [M] figure in the SandstoneDev psp-developer notes (a different console and card) was 1.23 ms for 5 KB; this card takes ~2.0 ms.
- **mscache makes small *random* reads slower:** R1K is +69% at 16K (2.49 vs 1.47 ms).
  - [I] Every random miss refills a whole window, and the FAT-chain lookups for the seek do too.
- `sceIoLseek` is free (6 µs). The cost arrives at the next read.
- **The fseek trap is confirmed:** a 4 KB random `fread` behind a 256 KB `setvbuf` costs 16.5-17.6 ms.
  - That is 6.8-8.9× a direct `sceIoRead` (R4K), and 64× the bytes (each fseek outside the window refills 256 KB: 256 KB / 16.2 MiB/s = 15.4 ms).
  - With a 32 KB vbuf it is 1.6-1.9×. With a 4 KB vbuf or unbuffered it costs the same as a direct read.

## 4. Async overlap — 16 × 256 KB reads + equal CPU work (MiB/s; overlap %)

Per block: read 15.44 ms, CPU work 15.48 ms.

| ID | Case | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|---|
| AS | serial: read, then work | 7.85 | 7.85 | 7.86 | 7.86 |
| AD | `sceIoReadAsync`, default priority | 7.84 (0%) | 7.84 (0%) | 7.84 (0%) | 7.84 (0%) |
| AH | async, `sceIoChangeAsyncPriority(fd, 0x10)` (above main 0x20) | **15.89 (104%)** | 15.88 (104%) | 15.90 (104%) | 15.90 (104%) |
| AL | async, priority 0x30 (below main) | 7.84 (0%) | 7.84 (0%) | 7.84 (0%) | 7.84 (0%) |

- **The default async priority gives zero overlap** against a main thread that computes without blocking.
  - The read only progresses when the async thread's priority is **above** the caller's. Then the I/O is fully hidden: 15.9 MiB/s ≈ the 16.17 of plain 256 KB reads.
  - Sony documents that level −1 means "inherits the caller's priority" (IO File Manager Reference p55). That fits the default behaving like 0x20 here.
  - `sceIoChangeAsyncPriority` returned 0 every time.

## 5. Contention — MiB/s (S64K for comparison: 15.56-15.59)

| ID | Case | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|---|
| LG | seq 64K while the GE draws (`ge_busy_whole_io=1`) | 15.25 | 15.23 | 15.26 | 15.28 |
| LC | seq 64K + memcpy thread at priority 0x30 | 15.44 | 15.45 | 15.46 | 15.47 |

- **The GE load costs the card −2%.** The read costs the GE +2.6% (1 527.6 ms total vs 1 488.1 ms alone).
  - The GE load: full-screen sprites, a 256×256 8888 texture in main RAM (linear layout, bilinear), 744 ms per pass of 32 sprites.
  - [I] That pass time is very slow (≈ 5.6 Mpx/s). It is a stress setting, not a fill-rate figure. Do not quote it as GE speed.
- **A blocking `sceIoRead` leaves ~90% of the CPU free:** the lower-priority memcpy thread ran at 65.2 MiB/s during reads, against 72.7 alone. The card lost 0.8%.

## 6. Write — MiB/s (median); mscache does not affect writes

| ID | Case | [S] BlackSPEED write, off / on | A: 16K | B: 8K | C: 4K | D: off |
|---|---|---|---|---|---|---|
| W512 | new file, 512 B blocks (256 KiB) | 0.36 / 0.37 | 1.75 | 1.78 | 1.79 | 1.82 |
| W2K | new file, 2 KB blocks (1 MiB) | 1.27 / 1.36 | 5.19 | 5.22 | 5.25 | 5.34 |
| W32K | new file, 32 KB blocks (4 MiB) | 6.69 / 6.98 | 11.94 | 11.65 | 12.03 | 12.24 |
| W256 | new file, 256 KB blocks | — | 13.04 | 13.12 | 13.28 | 13.13 |
| W1M | new file, 1 MB blocks | 6.66 / 6.95 | 13.09 | 13.11 | 13.32 | 13.38 |
| WO | overwrite, 256 KB blocks | — | 13.49 | 13.32 | 13.55 | 13.42 |
| WF | fwrite 4K, default buffer | — | 7.56 | 7.59 | 7.67 | 7.76 |

- Times include open and close. Removing a 4 MiB file takes 17-20 ms (more with a larger cache, like every metadata operation).
- **Writes have pauses.** In every block, and at every block size ≥ 32 KB (W32K/W256/W1M/WO), about 1 in 5 of the 4 MiB runs
  took 0.09-0.33 s longer than the others (for example W1M 611.8 ms vs ~300 ms).
  - The median hides this; the raw runs are in the log.
  - [I] These look like the card's own write pauses. Budget for a stall of ~0.3 s before writing during gameplay.
- **Overwriting is no faster than writing a new file** (13.4-13.5 vs 13.0-13.4).
- The 9.54 MiB/s for creating `big.bin` in run 0 is lower than W1M.
  - [I] That was cluster allocation on a nearly full 58 GiB FAT32 (6.8% free). It was not measured separately.

## 7. Overclock: ARK "443" against stock 333 (build 5, mscache 16K) [M]

Does an overclock change Memory Stick speed? **Yes: every operation gets faster, and no row stays flat.**

- Setup: ARK `game, cpuclock:443, on`; MSBENCH launched holding R (`KEEP-CLK`: the program leaves the clock alone).
  Same console, card, adapter, mscache 16K and build as the 333 run in the screenshots section.
- The firmware still reports 333/166. The timed CPU loop does not: 22 071 µs against 30 260 µs = ×1.371, so the CPU really ran at **≈ 453 MHz**.
- Two other clocks moved in the same run:
  - the GE load pass, 757 → 547 ms (×1.38, matching the ×1.385 GEBENCH measured at this setting);
  - the lower-priority memcpy thread, 72.7 → 100.4 MiB/s (×1.38: the memory bus is faster too).
- Quality: all 50 rows `ok`, bad=0, probe 16K, `safety_trips=0`.
  Between the two 333 runs (build 4 run A and build 5) the rows below differ by at most 1.7%, except F0, K and MC (see the screenshots section).
  So every speed-up below is far outside the noise, apart from those three, which are shown but not interpreted.

![MSBENCH build 5 at ARK 443 on a PSP-3008, page 1](../screenshots/msbench/psp3008_msbench_b5_443_p1.png)
![MSBENCH build 5 at ARK 443 on a PSP-3008, page 2](../screenshots/msbench/psp3008_msbench_b5_443_p2.png)

Original BMPs: [psp3008_msbench_b5_443_p1.bmp](../screenshots/msbench/psp3008_msbench_b5_443_p1.bmp) (written as `shot002.bmp`),
[psp3008_msbench_b5_443_p2.bmp](../screenshots/msbench/psp3008_msbench_b5_443_p2.bmp) (`shot003.bmp`).

| ID | Case | 333: µs/op | 443: µs/op | speed-up | MiB/s 333 → 443 | share that scales [I] |
|---|---|---|---|---|---|---|
| O1 | sceIoOpen+Close hit | 18 073 | 14 358 | ×1.26 | — | 76% |
| O2 | fopen+fclose hit | 18 141 | 14 427 | ×1.26 | — | 76% |
| O3 | sceIoOpen miss | 18 044 | 14 352 | ×1.26 | — | 76% |
| O6 | sceIoOpen depth+6 | 27 562 | 22 644 | ×1.22 | — | 66% |
| O8 | open 384dir, last32 | 21 762 | 17 821 | ×1.22 | — | 67% |
| O9 | sceIoGetstat hit | 17 954 | 14 298 | ×1.26 | — | 75% |
| O11 | Dopen+Dread 384 dir | 62 163 | 46 860 | ×1.33 | — | 91% |
| O12 | sceIoOpenAsync+Wait | 17 954 | 14 319 | ×1.25 | — | 75% |
| WC | create+close+remove | 37 655 | 30 156 | ×1.25 | — | 74% |
| MC | mscache window probe | 85.8 | 60.9 | ×1.41 | 5.69 → 8.02 | 107% |
| S512 | sceIoRead seq 512B | 76.2 | 58.5 | ×1.30 | 6.40 → 8.35 | 86% |
| S4K | sceIoRead seq 4K | 350.2 | 287.8 | ×1.22 | 11.15 → 13.57 | 66% |
| F0 | fread 4K, stdio dflt | 500.0 | 394.9 | ×1.27 | 7.81 → 9.89 | 78% |
| F4K | fread 4K, vbuf 4K | 401.1 | 324.5 | ×1.24 | 9.74 → 12.04 | 71% |
| K | sceIoLseek only | 7.4 | 5.8 | ×1.28 | — | 80% |
| S32K | sceIoRead seq 32K | 2 109 | 1 808 | ×1.17 | 14.82 → 17.29 | 53% |
| S64K | sceIoRead seq 64K | 4 019 | 3 470 | ×1.16 | 15.55 → 18.01 | 50% |
| S256 | sceIoRead seq 256K | 15 469 | 13 446 | ×1.15 | 16.16 → 18.59 | 48% |
| S1M | sceIoRead seq 1M | 61 773 | 53 675 | ×1.15 | 16.19 → 18.63 | 48% |
| F256 | fread 4K, vbuf 256K | 273.6 | 229.8 | ×1.19 | 14.28 → 17.00 | 59% |
| S64U | seq 64K, buf+1 unalgn | 7 300 | 5 869 | ×1.24 | 8.56 → 10.65 | 72% |
| R1K | rand seek+read 1K | 2 490 | 2 157 | ×1.15 | 0.39 → 0.45 | 49% |
| R4K | rand seek+read 4K | 2 592 | 2 223 | ×1.17 | 1.51 → 1.76 | 53% |
| R64K | rand seek+read 64K | 8 894 | 7 709 | ×1.15 | 7.03 → 8.11 | 49% |
| Q256 | fseek+fread4K vb256K | 17 593 | 15 254 | ×1.15 | 0.22 → 0.26 | 49% |
| QNB | fseek+fread4K nobuf | 2 498 | 2 148 | ×1.16 | 1.56 → 1.82 | 52% |
| AS | 256K read, then work | 31 852 | 27 768 | ×1.15 | 7.85 → 9.00 | 47% |
| AD | async, default pri | 31 921 | 27 816 | ×1.15 | 7.83 → 8.99 | 48% |
| AH | async, pri 0x10 (hi) | 15 748 | 13 632 | ×1.16 | 15.87 → 18.34 | 50% |
| LG | seq 64K + GE load | 4 103 | 3 526 | ×1.16 | 15.23 → 17.72 | 52% |
| LC | seq 64K + CPU hog | 4 052 | 3 488 | ×1.16 | 15.42 → 17.92 | 51% |
| W512 | write new, 512B blk | 277.1 | 216.6 | ×1.28 | 1.76 → 2.25 | 81% |
| W2K | write new, 2K blk | 376.6 | 293.5 | ×1.28 | 5.19 → 6.65 | 82% |
| W32K | write new, 32K blk | 2 588 | 2 011 | ×1.29 | 12.07 → 15.54 | 82% |
| W1M | write new, 1M blk | 75 726 | 59 638 | ×1.27 | 13.21 → 16.77 | 79% |
| WO | overwrite, 256K blk | 18 593 | 14 420 | ×1.29 | 13.45 → 17.34 | 83% |
| WF | fwrite 4K, new file | 514.0 | 399.2 | ×1.29 | 7.60 → 9.79 | 83% |

"Share that scales" [I] = (1 − 1/speed-up) / (1 − 1/1.371). It is the part of the time that follows the PSP's clocks,
if the rest is fixed time in the card and adapter. MC's 107% is within that row's ±6% noise.

- **Large sequential reads: +15%, 16.2 → 18.6 MiB/s.** 18.6 MiB/s = 19.5 MB/s, 99% of the Memory Stick PRO specification's 19.7 MB/s.
  About half of a large read's time follows the clock.
  - This corrects an inference in section 2. At 333 MHz the missing 14% is not lost in the adapter or the card but on the PSP's side,
    which runs faster with the PLL. [I] The earlier 18.6 MiB/s in the SandstoneDev psp-developer notes was probably measured on an overclocked console.
- **Opens: −21%, 18.1 → 14.4 ms.** About three quarters of an open follows the clock, so most of the ~15 ms is firmware work, not waiting for the card.
  Extra path levels and directory scans scale less (O6, O8: ×1.22).
- **Writes: +27-29%** (up to 16.8 MiB/s with 1 MB blocks). Writes gain more than reads.
- **Small reads: +22-41%. Random reads: +15-18%** (R4K 2.59 → 2.22 ms). The fseek trap keeps its shape (Q256 is still ~7× R4K).
- **Async:** still 0% overlap at the default priority and 105% at 0x10. The rule does not depend on the clock.
- [I] For a streaming engine: the overclock buys ~15% read bandwidth and ~20% shorter opens. Like mscache, it is the player's setting.
  Do not depend on it, and prove the whole game stable at 443 separately: this benchmark is light on heat and power.

## Conclusions for streaming design [M]

1. **Opens dominate.** One open, stat or create costs **15-18 ms**, a hit or a miss, cold or warm. It is about 100 sequential requests,
   or 250 KB of data. **Use one archive with a table of contents and one handle that stays open.** Never probe for optional files.
   Keep paths shallow: each level costs 0.5 ms (cache off) to 1.6 ms (16K).
2. **Read in 64-256 KB requests into 64-byte-aligned buffers.**
   - 64 KB already gives 96% of the 16.2 MiB/s plateau.
   - An unaligned destination can be 6× slower.
3. **Random blobs cost ~1.5-2.6 ms each, whatever their size up to ~16 KB.**
   - Cluster blobs in load order, so one request carries many of them.
   - Never `fseek` + `fread` through a large stdio buffer (6.8-8.9× slower with 256 KB). Use `sceIoLseek` + `sceIoRead`, or stdio with ≤ 4 KB / no buffering.
4. **Async I/O only helps with `sceIoChangeAsyncPriority(fd, prio above the computing thread)`.** With the default priority the overlap was 0%.
   - The alternative is a dedicated loader thread: a blocking read leaves ~90% of the CPU to other threads.
5. **ARK mscache is a trade-off, not a speedup:**
   - **16K** helps code that does many tiny sequential reads (unbuffered stdio, 512 B-4 KB `sceIoRead`): up to 2.8×.
   - It costs **+3.2 ms per open**, +1.1 ms per extra directory level, and +69% per small random read.
   - With large aligned reads it changes nothing.
   - **For an archive streamer with large reads and few opens, off or 4K is better.**
   - The setting is per console, and the player chooses it. An engine must not depend on it. Its own buffering (≥ 32 KB) makes the cache irrelevant.
6. **Writes:** 13 MiB/s with big blocks, 1.8 MiB/s with 512 B blocks, and a pause of up to ~0.3 s about once per 20 MiB written. Buffer in RAM and write rarely, as the SandstoneDev psp-developer notes already say.
7. **Overclock (ARK 443, ≈ 453 MHz real):** large reads +15% (18.6 MiB/s, the bus maximum), opens −21% (14.4 ms), writes +27-29%.
   It helps, but it is the player's setting: design for 333.
