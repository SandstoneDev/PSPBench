# MEMBENCH: PSP memory bandwidth, copy methods and bus contention

**English** · [Русский](README.ru.md)

A standalone homebrew benchmark. Questions it answers on a real PSP:

- Which copy or fill method is fastest for each size, and for each source and destination:
  RAM→RAM, RAM→VRAM, VRAM→RAM, VRAM→VRAM, uncached RAM source, and data already in L1.
- What streaming reads and a dependent load cost: L1, beyond 16 KB, DDR, eDRAM, cached or uncached.
- How much the CPU and the GE slow each other down when both use the buses. Both directions are measured.

Only numbers from a real PSP count. PPSSPP shows only that the program runs and that the copied data is correct.
Its times are not real.
Sister bench: [GEBENCH](../gebench/) measures GE triangle throughput, and MEMBENCH reuses its strip carpet as the GE load.

Hardware results: **[RESULTS.md](RESULTS.md)**. Screenshots saved by the PSP itself: [../screenshots/membench/](../screenshots/membench/).
Raw logs: [../results/membench/](../results/membench/).

## Build

With [pspdev](https://github.com/pspdev/pspdev) installed:

```sh
export PSPDEV=<your pspdev>; export PATH=$PSPDEV/bin:$PATH
cd membench && make
```

The build gives no warnings with `-Wall -Wextra`.

### Source layout

| file | what it holds |
|---|---|
| `bench.h` | memory map, method/route tables, result structures, all shared declarations |
| `main.c` | entry point, the bench thread (created with `PSP_THREAD_ATTR_VFPU`), run order, buttons |
| `kernels.c` | the measured inner loops: Create-Dirty-Exclusive copy, uncached stores, VFPU loads/stores, pointer chase, clock loop |
| `copytest.c` | sections 1–2: copy/memset cells, cache handling per method, poison-and-verify |
| `memtests.c` | sections 3–4: read bandwidth, latency chains |
| `contention.c` | section 5: CPU hammers vs GE loads, both directions |
| `gpu.c` | GE block transfer, sprite fill, the GEBENCH strip carpets |
| `report.c` | screen pages, the log file, BMP screenshots |
| `kstubs.S` | the `Kernel_Library` import |
| `tools/mktables.py` | turns a log into the tables in RESULTS.md |

The CPU cache operations and the VFPU loops in `kernels.c` follow the rules in Sony's ALLEGREX and VFPU hardware manuals.
Those rules are the write buffer, the two VFPU errata and the `vsync2` encoding, and each is cited by manual title and page in the code.
No Sony code is used.

`kstubs.S` owns the whole `Kernel_Library` import, because pspsdk does not stub `sceKernelMemcpy`/`sceKernelMemset`.
If a later change needs another Kernel_Library function, the link fails with a duplicate `__stub_module_Kernel_Library`.
In that case, add the function to `kstubs.S`.

### Test builds

- `make clean && make TEST_FLAGS=-DMEMBENCH_MUTATE` is the verifier self-test: `swunc` copies drop the last 32 bytes of every op.
  On PPSSPP exactly the 33 `swunc` copy cells go BAD.
  The bad count is 8 words × ops, the first bad word holds the poison `A5A5A5A5`, and every other cell stays OK.
- `make clean && make TEST_FLAGS=-DMEMBENCH_SMOKE` is for the emulator, which has no buttons: after the run it saves a screenshot of every page.
- Rebuild with a plain `make clean && make` before any real run.

### On the emulator (PPSSPP 1.20.4, Vulkan)

Only booleans count there:
- the program boots, all sections run, and the log is written;
- `sceKernelMemcpy`/`Memset` resolve, and 400 cells are OK.

Two checks are blind on the emulator: `gefil` shows BAD and the GE coverage shows 0.
PPSSPP's hardware renderers keep GE output on the host GPU, even though both checks read VRAM back through a GE transfer.
On a PSP both are OK.

## Hardware run (about 2–4 minutes)

1. Put `EBOOT.PBP` in `ms0:/PSP/GAME/MEMBENCH/`, from the release archive or from your own build.
2. If an ARK CPU overclock is on, turn it **off** for this first run, so the clocks are stock 333/166.
3. Launch **MEMBENCH - memory bandwidth and bus contention** from the XMB.
   Do not press anything while it runs.
   - The second line, in yellow, names the cell being measured, for example `running RV vfpwb 64K`.
   - The page changes by itself as the bench moves from section to section.
4. Wait until the second line turns **green** and says `done - log appended to membench_log.txt`.
   The bottom line then shows `L/R page  SELECT screenshot  START rerun  HOME quit`.
5. On every page press **SELECT** once: the PSP saves the screen as `shot000.bmp`, `shot001.bmp`, … next to the EBOOT.
   The last line then says `saved shotNNN.bmp`.
   Press **R** to go to the next page, 7 pages in total (`p1/7` … `p7/7` in the first line).
6. Exit with HOME.
   Keep `ms0:/PSP/GAME/MEMBENCH/membench_log.txt` and the `shot*.bmp` files, and note the PSP model and the firmware/CFW version.
   The log grows: each run adds its own `=== MEMBENCH build N ===` block.

The log is written only once, at the end.
If the screen freezes or the PSP turns off before `done`, take a photo of the yellow line: it names the cell that hung.

### What counts as success, by eye

- No `BAD` or `ERR` in the tables.
  - `BAD` means the method returned but the destination holds wrong data, such as a missing cache writeback or invalidate.
  - `ERR` means the call itself returned an error.
  - `-` is not a failure: the method does not apply to that route or size.
- Page 7 says `sceKernelMemcpy ok` and `Memset ok`. With `FAIL`, the `kern`/`kernv` rows are not meaningful.
- On pages 6–7, the `GE Mt/s` column is non-zero, and `cov` is about 23% for geoR/geoV.
  The cov value shows that the GE really drew.
  A `?` after a row means at least one of its 3 runs was invalid, for example because the GE finished before the CPU did 8 chunks.
- The first line shows `cpu 331MHz` or close to it. That figure comes from a timed loop, not from the power getters.

## Overclock run (optional, after the stock run)

- Under ARK's PLL overclock, `scePowerGet*` still reports 333/166. Read the real clock from `cpu NNNMHz(loop N us)`.
- ARK ignores a request to lower the clock, so do the stock run after a reboot with the overclock off.

Steps:
1. Set 443/444 in ARK.
2. Launch MEMBENCH while **holding R** until the table appears. `KEEP` in the first line means the bench does not touch the clocks.
3. Repeat steps 4–6.
   The run is valid only if `loop` is about 0.75× the stock value (≈22000 µs vs ≈30200 µs).

## What is measured, and how

- **MB/s means 10^6 bytes per second.** `cpb` in the log is real CPU cycles per byte, at the MHz derived from the loop.
- **Cold walk.** Each timed run moves ≥ 1 MB in ops of `size` bytes, walking a ≥ 1 MB span.
  Every op therefore misses the 16 KB D-cache, so per-call overhead shows up at small sizes.
  The D-cache is written back and invalidated before every run; that step is not timed.
  Any cache maintenance a method needs in order to be correct **is** timed.
  Up to 16 KB of dirty destination lines can stay in the cache at the end of a run, an optimism of at most 1.6%.
- **hot** route: the same 1 KB or 4 KB copy is repeated on L1-resident buffers, for 1 MB in total.
- **Verification.** Before the timed runs, every cell does one untimed run:
  1. The destination is poisoned. For RAM, the last 16 KB of poison stay valid in the cache.
  2. The cell runs once.
  3. The destination is compared word by word with the source pattern. RAM destinations are read through the cached view, VRAM destinations through the uncached view.
- 5 runs per cell. The screen shows the best, and the log has every run plus the median.

### Methods (row names)

| row | method |
|---|---|
| libc | newlib `memcpy`/`memset`; VRAM through the uncached `0x44……` pointer |
| libcv | newlib, VRAM through the cached `0x04……` pointer, plus invalidate src / writeback-invalidate dst |
| kern | `sceKernelMemcpy`/`sceKernelMemset` (Kernel_Library, user mode); VRAM uncached |
| kernv | the same with cached VRAM and cache maintenance |
| cde | word loop plus `CACHE 0x18` Create-Dirty-Exclusive per destination line. This is the method Sony documents for `sceKernelMemcpy`, written out by hand |
| vfpu | VFPU `lv.q`/`sv.q`, cached destination |
| vfpwb | VFPU `lv.q`, `CACHE 0x19` on the destination line, `sv.q …,wb` to the uncached alias, then `vflush`: the VFPU write-buffer path (VFPU Users Manual §2.5). Errata handling follows §2.4.1/§2.5.1: `vsync2` before `lv.q`, and a `vnop` after the `sv.q,wb` group |
| swunc | CPU `lw` from a cached source, `sw` to the uncached destination alias (the CPU write buffer) |
| dmac | `sceDmacMemcpy` + writeback of the src range + invalidate of the dst range |
| ge32 / ge16 | GE block transfer `sceGuCopyImage`, 32- or 16-bit pixels, 2 KB rows, list built + kicked + synced per op |
| gefil | GE sprite fill into an 8888 buffer (VRAM only) |

### Routes

| route | meaning |
|---|---|
| RR, RV, VR, VV | RAM→RAM, RAM→VRAM, VRAM→RAM, VRAM→VRAM. The VRAM test area is 1 MB at VRAM+1 MB, so VV goes up to 256 KB |
| uRR | RAM→RAM with the CPU reading the source through the uncached alias (`|0x40000000`) |
| hot | RAM→RAM, 1 KB/4 KB, repeated in L1 |
| setR, setV | memset into RAM / VRAM |

### Read and latency (page 5)

- **Read bandwidth**: a 1 MB sweep with `lw` (16 words per line, summed) or `lv.q` (4 per line), through the cached or uncached view.
- **Latency**: a pointer chase over a random single cycle of 64 B lines (Sattolo), 131072 dependent loads, after one warm-up lap.
  The reported ns and cycles include about 0.4 cycles of loop overhead per load.
  One extra test, `R4Ms`, chases a sequential chain for comparison with random order.

### Contention (pages 6–7)

GE loads, each a baked CALL list of strips as in GEBENCH, sized to run about 250 ms on its own:
- `geoR`: 2 px triangles, s16 verts in RAM. This is vertex-fetch- and setup-bound.
- `geoV`: the same with verts in VRAM. Its solo rate matches GEBENCH's test B.
- `fill`: 128 px triangles. This is fill-bound eDRAM traffic.

The CPU runs one "hammer" in 16 KB chunks over a 1 MB span, polling the GE between chunks until it is done.
One run therefore measures both directions:
- `+GE MB` = CPU MB/s while the GE draws, against `soloMB` (the same loop with no GE). Their ratio is `cpu x`.
- `GE Mt/s` = GE throughput while the CPU hammers, against the `none (block)` row (GE alone, blocking sync). Their ratio is `GE x`.

`spin in L1` shows the cost of polling alone.
The display scans the 8888 text screen out of eDRAM the whole time (≈31 MB/s), which is a constant background load in every row.

The end of a GE run is detected two independent ways:
- the peek `sceGeDrawSync(1) == 0`;
- a `GU_CALLBACK_FINISH` counter.

The log's `end_0..2` column says which one ended each run (`peek` / `fincb`; `timeout` after 5 s means invalid).
`busy_peek_0..2` is the last value the peek returned while the GE was still busy.
On a PSP that value is 2 (drawing); PPSSPP returns 3 instead.

## Results [M]

PSP-3008 (TA-095v2, FW 6.61, ARK), 333/166 stock, real CPU 330.7 MHz, eDRAM 2 MB, build 3 (this source).
All 406 cells were verified OK and all 90 contention runs were valid.
An earlier build on the same console agrees within 0.35% on read, latency and GE rates, and none of the 46 winners changed.
The full write-up and the per-size tables are in **[RESULTS.md](RESULTS.md)**.

| job | ≤ 16 KB winner | ≥ 64 KB winner | libc for comparison (1 MB) |
|---|---|---|---|
| copy RAM→RAM | vfpwb 166–169 MB/s | DMAC 175 → 202 | 101.8 |
| copy RAM→VRAM | vfpwb 238–251 | DMAC 280 → 341 | 108.2 (uncached dst) |
| copy VRAM→RAM | vfpwb 231–272 (cached src + invalidate) | DMAC 353 → 469 | 35.8 (uncached src) |
| copy VRAM→VRAM | vfpwb 230–272 | DMAC 345 | 35.2 (256 KB) |
| memset RAM | vfpwb 1003–1192 | vfpwb 1207–1211 | 174.7 |
| memset VRAM | vfpwb 1119–1442 | vfpwb 1460–1469 | 160.8 |

Key facts:
- **Uncached CPU reads**: 28–32 MB/s from RAM and 35–45 from VRAM, whatever the method.
  Read VRAM through the cached alias after an invalidate instead: lw 275 MB/s, lv.q 413.
- **Latency**: L1 9.8 ns (3.2 cycles); DDR miss 218 ns (72 cycles); sequential 172 ns; uncached RAM word 165 ns; VRAM line fill 131 ns; uncached VRAM word 105 ns.
- **GE vertex fetch**: 2 px strips draw at 32.72 Mtri/s with vertices in RAM vs 22.62 in VRAM (+44.7%).
- **Contention**:
  - With vertices in RAM, the GE ignores the CPU, but the CPU drops to 0.27–0.46 (RAM) / 0.085–0.20 (VRAM) of its solo speed.
  - With vertices in VRAM, CPU RAM work is free, but any CPU VRAM access cuts the GE to ×0.20–0.26.
  - Fill drops to ×0.099 under uncached CPU VRAM writes.
  - DMAC into VRAM costs the GE only ×0.75–0.79.
- **Overclock (ARK 443, CPU ×1.370)**: every rate ≥ 16 KB scales ×1.36–1.40, including DDR, eDRAM, uncached reads, DMAC and the VFPU write buffer.
  Latency in CPU cycles stays the same (DDR miss 218 → 159 ns), and the contention ratios do not change ([RESULTS.md](RESULTS.md), "Overclock").

![MEMBENCH page 1 on a PSP-3008](../screenshots/membench/psp3008_membench_b3_p1.png)
