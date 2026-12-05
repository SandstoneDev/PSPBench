# MEMBENCH results: PSP-3008, stock 333/166 (build 3, 2026-12-05)

**English** · [Русский](RESULTS.ru.md)

Build 3 is the source in this folder.
Its raw hardware log is [`membench_log_hw_psp3008_b3.txt`](../results/membench/membench_log_hw_psp3008_b3.txt).
The earlier build 2 run, on the same console the same day, is [`membench_log_hw_psp3008_b2.txt`](../results/membench/membench_log_hw_psp3008_b2.txt).
The overclocked run (ARK 443, see "Overclock") is [`membench_log_hw_psp3008_b3_443.txt`](../results/membench/membench_log_hw_psp3008_b3_443.txt).
The three files together, in that order, are byte-for-byte the `membench_log.txt` taken from the Memory Stick.
Every table below the "Full tables" heading is generated from the build 3 log by [`tools/mktables.py`](tools/mktables.py).
Every figure in the text was checked against that log.
Screenshots saved by the PSP itself (SELECT, build 3), one per page: [`../screenshots/membench/`](../screenshots/membench/) (`psp3008_membench_b3_p1.png` … `p7.png`).
Tags: **[M]** measured here on hardware; **[S]** Sony documentation; **[I]** our inference.

| | |
|---|---|
| Console | PSP-3008, motherboard TA-095v2 (09g), region EU, FW 6.61 (shipped 6.35), ARK CFW. Tachyon 0x00820000, Baryon 0x002E4000, Pommel 0x154 (pspIdent) |
| Clocks | Reported 333/166. CPU timing loop 30238 µs → **330.7 MHz real**, the same at start, mid-run and end (30238 / 30235 / 30291 µs) |
| eDRAM | 2048 KB (stock, no 4 MB unlock) |
| Build | MEMBENCH build 3, `-O2`, pspdev gcc 14.1 |
| Validity | 406 cells, all **OK**: every copy and memset was verified word by word, with no BAD and no ERR. `sceKernelMemcpy`/`Memset` resolved through the hand-made Kernel_Library stubs on FW 6.61. All 90 contention runs were valid. |

Units: MB/s = 10^6 bytes/s; "cold" = each op misses the D-cache (≥ 1 MB walked per run); best of 5 runs.

## Which method to use [M]

| job | ≤ 16 KB | ≥ 64 KB | avoid |
|---|---|---|---|
| copy RAM→RAM | VFPU `sv.q,wb` (166–169 MB/s) | `sceDmacMemcpy` (175 → 202) | libc `memcpy` (≈100) |
| copy RAM→VRAM | VFPU `sv.q,wb` (238–251) | `sceDmacMemcpy` (280 → 341) | CPU word writes to uncached VRAM (101–108) |
| copy VRAM→RAM | VFPU `sv.q,wb` through a **cached** VRAM pointer + invalidate (231–272) | `sceDmacMemcpy` (353 → 469) | any CPU read through the uncached 0x44 pointer (35–40) |
| copy VRAM→VRAM | VFPU `sv.q,wb` (230–272) | `sceDmacMemcpy` (345) | `sceKernelMemcpy` on two uncached pointers (17.4) |
| memset RAM | VFPU `sv.q,wb` (1003–1192) | VFPU `sv.q,wb` (1207–1211) | libc `memset` (168–175) |
| memset VRAM | VFPU `sv.q,wb` (1119–1442) | VFPU `sv.q,wb` (1460–1469) | libc/kern through the uncached pointer (≈161) |
| small copy, data already in L1 | VFPU `sv.q,wb` (673 MB/s at 1 KB, 765 at 4 KB) | – | DMAC/GE (18–70: per-call cost) |

- `vfpwb` = load with `lv.q`, Hit-Invalidate the destination line (`CACHE 0x19`), store `sv.q …,wb` to the **uncached** alias, `vflush` at the end.
  It follows the errata rules of Sony's VFPU manuals: `vsync2` before each `lv.q`, and a `vnop` after the store group.
  This is the VFPU write-buffer path described in the VFPU Users Manual §2.5.
  MEMBENCH's loop (`kernels.c`) is written from the manuals' rules and cites them by page; it contains no Sony library code.
  The destination ends up in memory, not in the D-cache: correct for the GE and for DMA, but a CPU re-read misses.
- The DMAC/VFPU crossover lies **between 16 KB and 64 KB**, on every route.
- The DMAC costs about **35–39 µs per call** at 1 KB, cache maintenance included (RR 26.2, RV 28.0, VR 29.1 MB/s).
  Never use it for small copies.
- A GE block transfer (`sceGuCopyImage`) costs **≈ 34–56 µs per op** at 1 KB (list build, kick and sync; RV 35, VR 34, RR 56).
  That overhead depends on the build (see "Reproducibility").
  At 1 MB the GE transfer is 3–5% slower than the DMAC (RR 188 vs 195, VR 444 vs 469) and 22% slower on RAM→VRAM (267 vs 341).
  32-bit and 16-bit pixels give identical MB/s, so the transfer is byte-bound, not pixel-bound.

## Findings

1. **Uncached reads are the wall.** [M]
   - Through the uncached alias, the CPU reads 28–32 MB/s from RAM whatever the method: libc 28.0, kernel 29.8, VFPU 29.1, vfpwb 31.7.
   - From VRAM it reads 35–45 MB/s: lw 43.5, lv.q 44.8 in the read test.
   - The same VRAM read through the **cached** 0x04 pointer + `sceKernelDcacheInvalidateRange` gives 275 MB/s (lw) / 413 (lv.q).
   - A copy out of VRAM through the cached view is 3.3× libc (118 vs 35.8) and 8.5× with vfpwb (304).
   - Rule: read VRAM through the cached alias after an invalidate; never stream it uncached.
2. **libc `memcpy` is the slowest real option**: 98–102 MB/s RAM→RAM, 3.25 cycles/byte. [M]
   - `sceKernelMemcpy` is +16% (118).
   - The hand-written Create-Dirty-Exclusive loop gives exactly the same figure as `sceKernelMemcpy` (118.0 vs 118.0 at 1 MB). This matches Sony's documentation: the kernel copy uses Create Dirty Exclusive on cached memory (Sony *Cache Overview* p7, *Cache Reference* p17; PSP SDK documents, not publicly redistributed) [S]. It also shows that `CACHE 0x18` works from user mode [M].
   - The same *Cache Reference* page says that on non-cached memory `sceKernelMemcpy` copies word by word instead [S]. That explains its 17.4 MB/s for VRAM→VRAM through two uncached pointers, half of libc [M].
   - A plain VFPU copy to a cached destination gains nothing (116).
   - The win comes from **writing through the VFPU write buffer** (vfpwb 170, +67%) or the DMAC (195 at 1 MB, +91%).
3. **memset: vfpwb is in a class of its own.** [M]
   - 1208 MB/s into RAM (6.9× libc) and 1469 into VRAM (9.1× libc), at 0.27 / 0.23 cycles per byte.
   - `sceKernelMemset` = 376 into RAM (2.15× libc).
   - The GE sprite fill reaches 1172 MB/s at 1 MB but costs 40 µs per call at 1 KB (25.4 MB/s).
4. **Latency.** [M]
   - L1 hit: 9.8 ns ≈ 3.2 cycles, including ≈ 0.4 cycles of loop overhead.
   - Above 16 KB (random 32 KB already) every load misses: **218 ns ≈ 72 cycles** from DDR, which caps one dependent stream at 64 B / 218 ns ≈ 293 MB/s.
   - A sequential 64 B stride costs 172 ns (57 cycles): DDR page locality saves 47 ns.
   - A single uncached RAM word costs 165 ns (54.5 cycles).
   - A cached VRAM line fill costs 131 ns (43 cycles), and an uncached VRAM word 105 ns (35 cycles). eDRAM is about 40% lower latency than DDR.
5. **The GE fetches vertices from RAM much faster than from VRAM.** [M]
   - 2 px visible strips, s16, untextured, 5650: **32.72 Mtri/s with vertices in RAM vs 22.62 in VRAM (+44.7%)**.
   - The VRAM figure matches [GEBENCH](../gebench/) test B on another run (22.67, 0.2% apart), so the two benches agree.
   - With RAM vertices, visible 2 px triangles almost reach GEBENCH's back-face-culled peak (34.33).
   - The fill-bound load shows the same effect. 128 px triangles with vertices in RAM reach 4.02 Mtri/s ≈ **515 Mpx/s**. GEBENCH J16, the same mesh with vertices in VRAM, reached 2.73 Mtri/s ≈ 349 Mpx/s (×1.47).
   - [I] Vertex fetch from eDRAM competes with the GE's own pixel writes; vertices in RAM use a different bus.
6. **Contention: who blocks whom depends on where the GE's vertices are.** [M]
   - **Vertices in RAM (`geoR`)**: the GE is untouched by any CPU load (×0.986–1.000).
     The CPU loses heavily: RAM work runs at 0.27–0.46 of solo, VRAM work at 0.085–0.20 (an uncached VRAM write stream falls from 158 to 13.5 MB/s).
     [I] The GE vertex stream (≈ 200 MB/s at 6 B/vertex) wins bus arbitration over the CPU, including the CPU's path to eDRAM.
   - **Vertices in VRAM (`geoV`)**: CPU RAM work is nearly unaffected (×0.95–0.98), and the GE is unaffected by it.
     Any CPU access to VRAM cuts the GE to **×0.20–0.26** (uncached writes 0.204, reads 0.253, libc copy into VRAM 0.256), while the CPU itself runs at 0.21–0.39.
     This matches the eDRAM arbitration Sony documents: the AHB port, which carries CPU and DMA accesses, has priority over the GE's drawing port (Sony *Graphics Engine Users Manual* §22.5, p118) [S]. So CPU accesses to eDRAM stall the GE.
   - **Fill-bound GE (`fill`)**: CPU RAM work leaves the GE at ×0.994–1.000 (the CPU itself runs at 0.69–0.89).
     CPU VRAM access is catastrophic for fill: uncached writes **×0.099**, a libc copy into VRAM ×0.153, uncached reads ×0.300.
   - **The DMAC is the polite way into VRAM**: RAM→VRAM DMAC leaves the GE at ×0.755 (geoV) / ×0.787 (fill) while still moving 149 / 99 MB/s.
     The CPU's uncached path cuts the GE to ×0.204–0.256 (geoV) and ×0.099–0.153 (fill) while moving only 16–43 MB/s.
   - Practical rule [I]: keep vertices in RAM. Move data into VRAM with the DMAC, ideally while the GE is not filling, and never stream uncached CPU writes into VRAM during a draw.
7. **`sceGeDrawSync(1)` on hardware returns 2 (DRAWING) while a list runs and 0 when it is done.** [M]
   - Build 3: 80 of the 81 polled contention runs ended through the peek.
     One (fill + spin, run 3) was caught first by the FINISH-callback fallback, a harmless race between the two detectors; that run is valid.
   - Build 2: 81 of 81 ended through the peek.
   - PPSSPP returns 3 while busy instead.

## Reproducibility: build 2 → build 3 on the same console [M]

Build 3 split the code into modules, added screenshots, and rewrote the two `vfpwb` loops from the VFPU manuals.
Build 2 padded the `sv.q,wb` store group with 5 `vnop`s and no `vsync2`, and its set loop did one `sync` before the loop.
Build 3 puts a `vsync2` before every `lv.q`, one `vnop` after the store group, and a `sync` on every line.
Both builds verified every cell OK.

- **Unchanged code is reproducible**:
  - read bandwidth agrees within 0.06% and latency within 0.35%;
  - in all 30 contention rows, the GE rate agrees within 0.07% and the CPU rate within 0.95%;
  - every non-`vfpwb` copy/set cell ≥ 16 KB agrees within 5%;
  - none of the 46 per-size winners changed.
- **`vfpwb`**, best MB/s, build 2 → build 3:

  | route | 1 KB | 16 KB | 1 MB | change |
  |---|---|---|---|---|
  | RAM→RAM | 165.0 → 165.8 | 168.6 → 168.4 | 169.9 → 170.3 | ±0.7% |
  | uncached RAM→RAM | 31.4 → 31.4 | 31.5 → 31.6 | 31.5 → 31.6 | ±0.3% |
  | memset RAM | 1003 → 1003 | 1192 → 1192 | 1208 → 1208 | ±0.2% |
  | RAM→VRAM | 246.6 → 238.1 | 255.9 → 250.7 | 259.9 → 254.3 | −2.1 … −3.5% |
  | VRAM→VRAM | 238.5 → 230.2 | 280.9 → 271.9 | (256 KB) 309.8 → 301.0 | −2.7 … −4.1% |
  | VRAM→RAM | 245.6 → 231.5 | 285.7 → 271.5 | 321.9 → 303.7 | −5.0 … −5.8% |
  | memset VRAM | 1269 → 1119 | 1670 → 1442 | 1702 → 1469 | −11.8 … −13.7% |
  | L1-hot RAM→RAM | 790.8 → 672.6 | – | – | −14.5 … −14.9% (1–4 KB) |

  [I] Where DDR writes are the limit (RAM destinations), the extra synchronisation is hidden.
  Where the loop itself is the limit (VRAM writes, data in L1), each `vsync2` (pitch 6, VFPU Instruction Manual p393) and per-line `sync` shows.
  Build 2's lighter padding also passed every verification on hardware.
  It relied on vnops where the manual asks for `vsync2` (§2.4.1), although the Instruction Manual p27 says Sony's assembler inserts a vnop for the same errata.
  Choosing lighter padding is a speed/safety trade; MEMBENCH ships the manual's rule.
- **Per-call overhead at small sizes depends on the build**: the GE transfer at 1–16 KB is +3 … +45% faster in build 3 (RAM→VRAM 1 KB: 20.0 → 29.1 MB/s, i.e. 51 → 35 µs per op).
  L1-hot loops move −10 … +17%.
  The cause is not isolated [I: code and list placement in the caches]; quote small-size GE/hot figures as ± that range.

## Overclock: ARK "443" vs stock 333/166 (build 3, same console) [M]

Run: ARK `cpuclock:443`, launched with R held (`KEEP`: the bench does not touch the clocks).
The CPU timing loop gives 22066 µs vs 30238 µs, i.e. ×1.370 and 453.2 MHz real; `scePowerGet*` still reports 333/166.
Log: [`membench_log_hw_psp3008_b3_443.txt`](../results/membench/membench_log_hw_psp3008_b3_443.txt).
Screenshots saved by the PSP: `psp3008_membench_b3_443_p1.png` … `p7.png` in [../screenshots/membench/](../screenshots/membench/).
Validity: 406/406 cells OK; 90/90 contention runs valid (80 ended by the peek, 1 by the FINISH callback); the median is within 1.8% of the best in every cell.

- **Everything scales; nothing stays flat.**
  - Every copy/set cell ≥ 16 KB runs ×1.358–1.400 faster (median ×1.382).
  - That holds for every method: libc, kernel, CDE, VFPU, the VFPU write buffer, uncached-alias stores, DMAC, GE transfer and GE fill.
  - It holds for every route, including VRAM and the uncached RAM source.
  - None of the 46 per-size winners changes.
- **Memory latency runs off the same PLL.**
  - In nanoseconds it falls ×1.37–1.39: DDR miss 218.5 → 158.8 ns, VRAM line fill 130.7 → 94.4 ns, uncached RAM word 164.7 → 119.1 ns.
  - In CPU cycles it stays put (72.3 → 72.0; 43.2 → 42.8).
  - So no fixed-nanosecond part is left behind by the overclock.
- **Uncached reads, the DMAC and the VFPU write buffer scale too.**
  Uncached RAM read: 34.0 → 47.1 MB/s (×1.388). DMAC VRAM→RAM at 1 MB: 469 → 650. VFPU write-buffer memset into VRAM: 1469 → 2028 MB/s.
- **Memory-bound rates gain slightly more than the CPU**: median ×1.382 against ×1.370 for the CPU loop, and latency drops by up to 1 cycle.
  GEBENCH saw the same: GE work with vertices in VRAM scaled ×1.385 [I: the memory/bus clock steps up a little more than the CPU clock].
- **GE alone**:
  - geoR 32.72 → 44.84 Mtri/s (×1.370), the same 44.84 that GEBENCH measured independently;
  - geoV 22.62 → 31.37 (×1.387);
  - fill 4.02 → 5.57 (×1.386, ≈ 713 Mpx/s).
- **Contention ratios do not change** (within ±0.012): CPU and GE slow each other by the same fractions at 443 as at 333.
  For example, geoV + uncached VRAM writes: GE × 0.204 → 0.203; fill + uncached VRAM writes: 0.099 → 0.097.
  The overclock speeds up both sides together.
- **The open question does not move.** The uncached memcpy into VRAM gives 87.7 MB/s in the contention loop vs 149.4 in the table: the same 0.59 ratio as at 333 (63.3 vs 107.6).
- **Only fixed per-call costs at 1–4 KB scale differently.**
  DMAC 1 KB: ×1.33 (its per-call setup scales a little less). GE transfer 1–4 KB: ×1.35–1.52 (layout-sensitive, see "Reproducibility").
- Caution [M, GEBENCH]: a full engine died at this setting on the same console. A bench that passes does not prove an app.

| | stock | overclock | × |
|---|---:|---:|---:|
| CPU timing loop, µs | 30238 | 22066 | 1.370 |
| real CPU MHz | 330.7 | 453.2 | 1.370 |

**Copy/set rates by method, cells ≥ 16 KB** (overclock ÷ stock)

| method | cells | min × | median × | max × |
|---|---:|---:|---:|---:|
| libc | 30 | 1.381 | 1.383 | 1.389 |
| libcv | 15 | 1.374 | 1.380 | 1.387 |
| kern | 30 | 1.372 | 1.381 | 1.390 |
| kernv | 15 | 1.372 | 1.380 | 1.386 |
| cde | 30 | 1.368 | 1.374 | 1.386 |
| vfpu | 30 | 1.377 | 1.381 | 1.391 |
| vfpwb | 30 | 1.378 | 1.382 | 1.391 |
| swunc | 30 | 1.381 | 1.386 | 1.400 |
| dmac | 16 | 1.358 | 1.381 | 1.389 |
| ge32 | 16 | 1.372 | 1.383 | 1.388 |
| ge16 | 16 | 1.373 | 1.383 | 1.390 |
| gefil | 4 | 1.374 | 1.380 | 1.383 |

**Read bandwidth, MB/s**

| method | memory | stock | overclock | × |
|---|---|---:|---:|---:|
| lv.q cached | RAM | 327.4 | 451.6 | 1.379 |
| lv.q cached | VRAM | 413.3 | 570.8 | 1.381 |
| lv.q uncached | RAM | 34.8 | 48.3 | 1.387 |
| lv.q uncached | VRAM | 44.8 | 61.9 | 1.382 |
| lw cached | RAM | 235.1 | 323.1 | 1.374 |
| lw cached | VRAM | 275.2 | 378.3 | 1.374 |
| lw uncached | RAM | 34.0 | 47.1 | 1.388 |
| lw uncached | VRAM | 43.5 | 60.1 | 1.381 |

**Latency per dependent load**

| test | stock ns | overclock ns | stock ÷ overclock | stock cycles | overclock cycles |
|---|---:|---:|---:|---:|---:|
| R4K | 9.8 | 7.2 | 1.372 | 3.2 | 3.2 |
| R16K | 9.9 | 7.2 | 1.371 | 3.3 | 3.3 |
| R32K | 216.9 | 156.3 | 1.388 | 71.8 | 70.8 |
| R256K | 218.5 | 158.7 | 1.377 | 72.3 | 71.9 |
| R4M | 218.5 | 158.8 | 1.376 | 72.3 | 72.0 |
| R4Ms | 171.9 | 124.1 | 1.385 | 56.8 | 56.2 |
| Ru16K | 164.7 | 119.1 | 1.383 | 54.5 | 54.0 |
| V256K | 130.7 | 94.4 | 1.385 | 43.2 | 42.8 |
| Vu16K | 104.9 | 76.0 | 1.381 | 34.7 | 34.4 |

**CPU hammers alone (contention section), MB/s**

| hammer | stock | overclock | × |
|---|---:|---:|---:|
| RAM rd lw | 218.9 | 300.9 | 1.375 |
| RAM cpy kern | 115.0 | 159.1 | 1.384 |
| RAM set kern | 332.8 | 458.0 | 1.376 |
| RAM cpy dmac | 130.5 | 179.1 | 1.373 |
| R->V libc unc | 63.3 | 87.7 | 1.385 |
| VRAM rd unc | 43.3 | 59.8 | 1.382 |
| VRAM wr unc | 158.3 | 218.8 | 1.382 |
| R->V dmac | 180.8 | 249.1 | 1.378 |

**Contention ratios** (CPU × = CPU with GE ÷ CPU alone; GE × = GE with CPU ÷ GE alone)

| GE load | CPU hammer | GE Mtri/s stock → overclock | CPU × stock → overclock | GE × stock → overclock |
|---|---|---|---|---|
| geoR | RAM rd lw | 32.70 → 44.82 | 0.366 → 0.376 | 0.999 → 1.000 |
| geoR | RAM cpy kern | 32.72 → 44.83 | 0.420 → 0.428 | 1.000 → 1.000 |
| geoR | RAM set kern | 32.72 → 44.84 | 0.459 → 0.471 | 1.000 → 1.000 |
| geoR | RAM cpy dmac | 32.27 → 44.35 | 0.271 → 0.282 | 0.986 → 0.989 |
| geoR | R->V libc unc | 32.67 → 44.80 | 0.099 → 0.100 | 0.999 → 0.999 |
| geoR | VRAM rd unc | 32.67 → 44.81 | 0.184 → 0.188 | 0.999 → 0.999 |
| geoR | VRAM wr unc | 32.67 → 44.79 | 0.085 → 0.087 | 0.998 → 0.999 |
| geoR | R->V dmac | 32.51 → 44.53 | 0.201 → 0.209 | 0.994 → 0.993 |
| geoV | RAM rd lw | 22.61 → 31.34 | 0.963 → 0.966 | 1.000 → 0.999 |
| geoV | RAM cpy kern | 22.62 → 31.37 | 0.979 → 0.981 | 1.000 → 1.000 |
| geoV | RAM set kern | 22.61 → 31.35 | 0.948 → 0.951 | 1.000 → 1.000 |
| geoV | RAM cpy dmac | 22.60 → 31.33 | 0.971 → 0.976 | 0.999 → 0.999 |
| geoV | R->V libc unc | 5.79 → 7.96 | 0.258 → 0.258 | 0.256 → 0.254 |
| geoV | VRAM rd unc | 5.71 → 7.88 | 0.386 → 0.386 | 0.253 → 0.251 |
| geoV | VRAM wr unc | 4.62 → 6.36 | 0.214 → 0.214 | 0.204 → 0.203 |
| geoV | R->V dmac | 17.07 → 23.76 | 0.823 → 0.817 | 0.755 → 0.758 |
| fill | RAM rd lw | 4.02 → 5.57 | 0.739 → 0.745 | 1.000 → 1.000 |
| fill | RAM cpy kern | 4.02 → 5.57 | 0.844 → 0.844 | 0.999 → 1.000 |
| fill | RAM set kern | 4.02 → 5.57 | 0.892 → 0.896 | 1.000 → 1.000 |
| fill | RAM cpy dmac | 4.00 → 5.55 | 0.693 → 0.700 | 0.994 → 0.996 |
| fill | R->V libc unc | 0.61 → 0.83 | 0.317 → 0.317 | 0.153 → 0.149 |
| fill | VRAM rd unc | 1.21 → 1.66 | 0.481 → 0.483 | 0.300 → 0.298 |
| fill | VRAM wr unc | 0.40 → 0.54 | 0.271 → 0.271 | 0.099 → 0.097 |
| fill | R->V dmac | 3.17 → 4.38 | 0.550 → 0.553 | 0.787 → 0.787 |
| geoR | none (block) | 32.72 → 44.84 (×1.370) | – | 1.000 → 1.000 |
| geoV | none (block) | 22.62 → 31.37 (×1.387) | – | 1.000 → 1.000 |
| fill | none (block) | 4.02 → 5.57 (×1.386) | – | 1.000 → 1.000 |

## Open questions

- In the contention section, the `R->V libc unc` loop alone gives **63.3 MB/s** in both builds. The copy table measures 107–108 MB/s for the same `memcpy(uncached VRAM, RAM, n)` at every size, including 16 KB (107.6).
  The other seven hammers agree with their table twins within 0.5–9.2% (worst: `RAM set kern`, 332.8 vs 366.6 at 16 KB).
  The two loops differ only in a `sceGeDrawSync(1)` + timer call between 16 KB chunks.
  The gap is deterministic: it reproduced to 0.1%, and at 443 MHz the ratio is the same 0.59. The cause is not known. Do not quote 63 MB/s as "uncached VRAM write speed"; the table value is the measured copy rate.
- vfpwb gives 1469 MB/s into VRAM but 1208 into RAM. Where its write-buffer drain saturates on each target is not measured.
- Not covered: the 4 MB eDRAM unlock (PSP-2000/3000), misaligned copies, the scratchpad, and other consoles (PSP-1000/2000/Go).

## Method notes

- Cold walk: each timed run moves ≥ 1 MB in ops of `size`, walking a ≥ 1 MB span; the D-cache is written back and invalidated before every run (untimed).
  The cache maintenance each method needs (invalidate the source, writeback/invalidate the destination, DMAC writeback of src / invalidate of dst) is timed.
- Verification: the destination is poisoned (for RAM, the last 16 KB of poison stay valid in the D-cache), one untimed run is made, and the destination is compared word for word with the source.
  `gefil` is read back through a GE transfer.
- A deliberately broken build turned every broken cell BAD ([README](README.md), "Test builds").
- Contention: the CPU hammers 16 KB chunks over 1 MB and polls the GE between chunks until a ≈ 250 ms GE list finishes. One run gives both directions. The display scans the 8888 text screen out of eDRAM all the time (≈ 31 MB/s).

## Full tables (build 3 log)

### Full copy/set tables, MB/s (10^6 B/s), best of 5 [M]

Bold = fastest method for that size. The median is within 1.4% of the best in every cell; every run is in the raw log.


**Copy RAM→RAM (cold)** (`RR`)

| method | 1K | 4K | 16K | 64K | 256K | 1M | 4M |
|---|---:|---:|---:|---:|---:|---:|---:|
| libc | 98.4 | 99.6 | 100.8 | 101.6 | 101.7 | 101.8 | 102.3 |
| kern | 114.9 | 116.9 | 117.6 | 117.9 | 118.0 | 118.0 | 119.6 |
| cde | 114.1 | 116.1 | 117.3 | 117.8 | 118.0 | 118.0 | 119.5 |
| vfpu | 112.0 | 113.3 | 115.0 | 115.9 | 116.1 | 116.2 | 116.9 |
| vfpwb | **165.8** | **168.9** | **168.4** | 169.8 | 170.2 | 170.3 | 174.7 |
| swunc | 108.7 | 113.4 | 112.6 | 115.9 | 117.6 | 118.0 | 119.0 |
| dmac | 26.2 | 70.0 | 132.4 | **174.5** | **189.0** | **194.7** | **202.3** |
| ge32 | 18.2 | 52.8 | 111.2 | 157.8 | 181.4 | 188.4 | 195.7 |
| ge16 | 18.2 | 52.8 | 111.3 | 157.7 | 181.3 | 188.4 | 195.6 |

**Copy RAM→VRAM (cold)** (`RV`)

| method | 1K | 4K | 16K | 64K | 256K | 1M |
|---|---:|---:|---:|---:|---:|---:|
| libc | 108.2 | 108.1 | 107.6 | 108.1 | 108.2 | 108.2 |
| libcv | 108.1 | 115.9 | 119.8 | 126.5 | 128.9 | 129.6 |
| kern | 107.8 | 110.2 | 110.2 | 110.8 | 111.0 | 111.0 |
| kernv | 136.0 | 147.9 | 146.3 | 150.6 | 152.5 | 153.1 |
| cde | 136.0 | 146.6 | 144.9 | 149.5 | 151.4 | 151.9 |
| vfpu | 132.3 | 142.6 | 148.4 | 159.1 | 163.0 | 164.0 |
| vfpwb | **238.1** | **250.1** | **250.7** | 253.3 | 254.0 | 254.3 |
| swunc | 101.0 | 105.3 | 103.7 | 106.2 | 107.7 | 108.0 |
| dmac | 28.0 | 81.2 | 183.3 | **280.4** | **323.2** | **340.8** |
| ge32 | 29.1 | 57.6 | 134.5 | 209.3 | 252.9 | 266.7 |
| ge16 | 29.0 | 57.6 | 134.5 | 209.5 | 252.8 | 266.7 |

**Copy VRAM→RAM (cold)** (`VR`)

| method | 1K | 4K | 16K | 64K | 256K | 1M |
|---|---:|---:|---:|---:|---:|---:|
| libc | 35.5 | 35.7 | 35.7 | 35.8 | 35.8 | 35.8 |
| libcv | 105.3 | 112.0 | 112.5 | 115.7 | 117.5 | 117.9 |
| kern | 39.3 | 39.6 | 39.6 | 39.7 | 39.7 | 39.7 |
| kernv | 146.6 | 162.1 | 162.1 | 168.6 | 172.2 | 173.1 |
| cde | 146.6 | 160.5 | 159.8 | 166.4 | 170.0 | 170.9 |
| vfpu | 126.8 | 136.8 | 137.8 | 143.0 | 145.8 | 146.4 |
| vfpwb | **231.5** | **269.0** | **271.5** | 290.1 | 301.1 | 303.7 |
| swunc | 35.8 | 36.4 | 36.5 | 36.7 | 36.8 | 36.9 |
| dmac | 29.1 | 88.7 | 214.8 | **352.9** | **436.4** | **468.7** |
| ge32 | 30.2 | 69.4 | 172.8 | 307.9 | 408.3 | 444.1 |
| ge16 | 30.4 | 69.2 | 172.6 | 307.9 | 408.0 | 444.3 |

**Copy VRAM→VRAM (cold)** (`VV`)

| method | 1K | 4K | 16K | 64K | 256K |
|---|---:|---:|---:|---:|---:|
| libc | 35.0 | 35.1 | 35.1 | 35.2 | 35.1 |
| libcv | 104.2 | 116.9 | 125.6 | 136.1 | 140.9 |
| kern | 17.3 | 17.4 | 17.4 | 17.4 | 17.4 |
| kernv | 129.0 | 148.6 | 163.8 | 181.5 | 190.0 |
| cde | 129.1 | 147.0 | 161.4 | 178.7 | 186.8 |
| vfpu | 126.3 | 143.4 | 157.2 | 173.8 | 181.5 |
| vfpwb | **230.2** | **268.9** | **271.9** | 290.3 | 301.0 |
| swunc | 33.7 | 34.2 | 34.4 | 34.5 | 34.6 |
| dmac | 29.5 | 89.5 | 213.8 | **345.5** | **345.0** |
| ge32 | 29.9 | 72.5 | 168.7 | 269.6 | 334.5 |
| ge16 | 30.0 | 72.8 | 168.8 | 269.9 | 334.1 |

**Copy RAM→RAM, CPU reads the source uncached** (`uRR`)

| method | 1K | 4K | 16K | 64K | 256K | 1M | 4M |
|---|---:|---:|---:|---:|---:|---:|---:|
| libc | 27.7 | 27.9 | 27.9 | 27.9 | 27.9 | 27.9 | 28.0 |
| kern | 29.4 | 29.6 | 29.6 | 29.7 | 29.7 | 29.7 | 29.8 |
| cde | 29.4 | 29.6 | 29.6 | 29.6 | 29.6 | 29.6 | 29.7 |
| vfpu | 28.9 | 28.9 | 28.9 | 29.0 | 29.0 | 29.0 | 29.1 |
| vfpwb | **31.4** | **31.5** | **31.6** | **31.6** | **31.6** | **31.6** | **31.7** |
| swunc | 27.8 | 28.1 | 28.2 | 28.3 | 28.4 | 28.4 | 28.6 |

**Copy RAM→RAM, buffers already in L1 (hot)** (`hot`)

| method | 1K | 4K |
|---|---:|---:|
| libc | 219.4 | 261.3 |
| kern | 236.9 | 271.9 |
| cde | 211.3 | 257.5 |
| vfpu | 329.0 | 421.1 |
| vfpwb | **672.6** | **765.4** |
| swunc | 184.9 | 197.2 |
| dmac | 26.3 | 70.0 |
| ge32 | 18.2 | 52.9 |
| ge16 | 18.2 | 52.9 |

**Set RAM (cold)** (`setR`)

| method | 1K | 4K | 16K | 64K | 256K | 1M | 4M |
|---|---:|---:|---:|---:|---:|---:|---:|
| libc | 167.7 | 172.7 | 172.7 | 174.1 | 174.5 | 174.7 | 174.0 |
| kern | 345.1 | 367.5 | 366.6 | 373.7 | 375.6 | 376.1 | 376.2 |
| cde | 341.6 | 353.3 | 349.3 | 355.4 | 357.1 | 357.5 | 357.6 |
| vfpu | 192.7 | 195.7 | 194.7 | 196.7 | 197.2 | 197.4 | 196.5 |
| vfpwb | **1003.4** | **1143.5** | **1191.6** | **1206.7** | **1209.4** | **1208.0** | **1210.8** |
| swunc | 187.1 | 197.8 | 200.6 | 206.2 | 210.4 | 211.5 | 211.3 |

**Set VRAM (cold)** (`setV`)

| method | 1K | 4K | 16K | 64K | 256K | 1M |
|---|---:|---:|---:|---:|---:|---:|
| libc | 160.8 | 160.7 | 160.7 | 160.8 | 160.7 | 160.8 |
| libcv | 172.3 | 190.6 | 192.2 | 218.8 | 227.3 | 229.6 |
| kern | 160.7 | 160.8 | 160.8 | 160.8 | 160.7 | 160.8 |
| kernv | 245.8 | 290.5 | 295.0 | 350.2 | 368.7 | 373.8 |
| cde | 245.7 | 280.9 | 283.1 | 334.1 | 350.8 | 355.3 |
| vfpu | 218.5 | 243.9 | 244.8 | 291.3 | 306.9 | 311.1 |
| vfpwb | **1119.1** | **1361.8** | **1442.3** | **1460.4** | **1468.6** | **1468.6** |
| swunc | 147.6 | 153.0 | 154.4 | 157.5 | 159.9 | 160.5 |
| gefil | 25.4 | 97.6 | 237.4 | 618.3 | 995.8 | 1171.6 |

### Read bandwidth, 1 MB sweep, MB/s [M]

| method | RAM | VRAM |
|---|---:|---:|
| lw cached | 235.1 | 275.2 |
| lw uncached | 34.0 | 43.5 |
| lv.q cached | 327.4 | 413.3 |
| lv.q uncached | 34.8 | 44.8 |

### Dependent-load latency (pointer chase, 131072 loads, best of 5) [M]

| test | region | ns | CPU cycles |
|---|---|---:|---:|
| R4K | RAM cached 4KB random (in L1) | 9.8 | 3.2 |
| R16K | RAM cached 16KB random (= L1 size) | 9.9 | 3.3 |
| R32K | RAM cached 32KB random (2x L1) | 216.9 | 71.8 |
| R256K | RAM cached 256KB random | 218.5 | 72.3 |
| R4M | RAM cached 4MB random | 218.5 | 72.3 |
| R4Ms | RAM cached 4MB sequential 64B stride | 171.9 | 56.8 |
| Ru16K | RAM uncached 16KB random | 164.7 | 54.5 |
| V256K | VRAM cached 256KB random | 130.7 | 43.2 |
| Vu16K | VRAM uncached 16KB random | 104.9 | 34.7 |

### GE loads alone [M]

| load | what | Mtri/s alone | passes | cov % |
|---|---|---:|---:|---:|
| geoR | 2px tris, s16 verts in RAM | 32.72 | 531 | 23.53 |
| geoV | 2px tris, s16 verts in VRAM | 22.62 | 367 | 23.53 |
| fill | 128px tris (fill), verts RAM | 4.02 | 65 | 90.98 |

### Contention, both directions (median of 3 runs) [M]

`CPU solo` = the same 16 KB-chunk loop with the GE idle. `CPU ×` = CPU MB/s with the GE drawing ÷ CPU solo. `GE ×` = GE Mtri/s with the CPU hammering ÷ GE alone.


**GE load `geoR`** (alone: 32.72 Mtri/s)

| CPU hammer | CPU solo MB/s | CPU MB/s with GE | CPU × | GE Mtri/s | GE × |
|---|---:|---:|---:|---:|---:|
| spin in L1 | – | – | – | 32.72 | 1.000 |
| RAM rd lw | 218.9 | 80.2 | 0.37 | 32.70 | 0.999 |
| RAM cpy kern | 115.0 | 48.3 | 0.42 | 32.72 | 1.000 |
| RAM set kern | 332.8 | 152.8 | 0.46 | 32.72 | 1.000 |
| RAM cpy dmac | 130.5 | 35.4 | 0.27 | 32.27 | 0.986 |
| R->V libc unc | 63.3 | 6.2 | 0.10 | 32.67 | 0.999 |
| VRAM rd unc | 43.3 | 8.0 | 0.18 | 32.67 | 0.999 |
| VRAM wr unc | 158.3 | 13.5 | 0.09 | 32.67 | 0.998 |
| R->V dmac | 180.8 | 36.4 | 0.20 | 32.51 | 0.994 |

**GE load `geoV`** (alone: 22.62 Mtri/s)

| CPU hammer | CPU solo MB/s | CPU MB/s with GE | CPU × | GE Mtri/s | GE × |
|---|---:|---:|---:|---:|---:|
| spin in L1 | – | – | – | 22.62 | 1.000 |
| RAM rd lw | 218.9 | 210.8 | 0.96 | 22.61 | 1.000 |
| RAM cpy kern | 115.0 | 112.5 | 0.98 | 22.62 | 1.000 |
| RAM set kern | 332.8 | 315.6 | 0.95 | 22.61 | 1.000 |
| RAM cpy dmac | 130.5 | 126.7 | 0.97 | 22.60 | 0.999 |
| R->V libc unc | 63.3 | 16.3 | 0.26 | 5.79 | 0.256 |
| VRAM rd unc | 43.3 | 16.7 | 0.39 | 5.71 | 0.253 |
| VRAM wr unc | 158.3 | 33.8 | 0.21 | 4.62 | 0.204 |
| R->V dmac | 180.8 | 148.8 | 0.82 | 17.07 | 0.755 |

**GE load `fill`** (alone: 4.02 Mtri/s)

| CPU hammer | CPU solo MB/s | CPU MB/s with GE | CPU × | GE Mtri/s | GE × |
|---|---:|---:|---:|---:|---:|
| spin in L1 | – | – | – | 4.02 | 1.000 |
| RAM rd lw | 218.9 | 161.7 | 0.74 | 4.02 | 1.000 |
| RAM cpy kern | 115.0 | 97.0 | 0.84 | 4.02 | 0.999 |
| RAM set kern | 332.8 | 296.7 | 0.89 | 4.02 | 1.000 |
| RAM cpy dmac | 130.5 | 90.4 | 0.69 | 4.00 | 0.994 |
| R->V libc unc | 63.3 | 20.1 | 0.32 | 0.61 | 0.153 |
| VRAM rd unc | 43.3 | 20.8 | 0.48 | 1.21 | 0.300 |
| VRAM wr unc | 158.3 | 42.9 | 0.27 | 0.40 | 0.099 |
| R->V dmac | 180.8 | 99.4 | 0.55 | 3.17 | 0.787 |

Runs valid: 90 of 90. The 81 polled runs were ended by: fincb 1, peek 80; busy peek values seen: ['2']. The 9 "none (block)" runs used a blocking sceGuSync.
