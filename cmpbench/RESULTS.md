# CMPBENCH results

[Русская версия](RESULTS.ru.md)

> **[M] Measured on hardware, 2026-12-08/09.** PSP-1000 (fw 6.61 ARK) with build 5, PSP-3008 (fw 6.61 ARK) with
> builds 2-4 and twice with build 5 (battery -- % and --%, AC; the two runs agree within 0.5 %); all at 333/333/166
> (measured 330.3-330.8 MHz). Raw logs: [../results/cmpbench/](../results/cmpbench/) (`cmpbench_log_psp1000_b5.txt`,
> `cmpbench_log_psp3008_b2..b5.txt`). Run condition of the PSP-3008 build 5 runs: ARK's extra memory was set to
> "always, highmem: forcemax"; the log shows the same free memory (22 005 760 bytes) and the same buffer addresses as
> build 4, so it did not change the layout.
> No PPSSPP number appears on this page. **[S]** = an outside source, **[I]** = our inference from the numbers.
> MB/s = 10^6 bytes per second of **output** (decompressed) data; the data is in the D-cache's cold state at the start
> of every timed call.

Both consoles give the same decompression speeds within 1.1 % (every T1 cell of the PSP-1000 b5 run against the
PSP-3008 b4 run), and T2-T4 and T6 agree as closely. Tables show the PSP-1000 build 5 run unless they say otherwise;
the Media Engine rows (T5) differ by build and are labelled.

## Screenshots taken by the PSP (PSP-1000, build 5)

The PSP saved these itself at the end of the run (originals: `results/cmpbench/shots_b5_psp1000/shot000-008.bmp`).

| | |
|---|---|
| ![T1 decode, LZ family](../screenshots/cmpbench/psp1000_cmpbench_b5_p1.png) | ![T1 decode, strong + firmware](../screenshots/cmpbench/psp1000_cmpbench_b5_p2.png) |
| ![T1 size](../screenshots/cmpbench/psp1000_cmpbench_b5_p3.png) | ![T1 compress speed](../screenshots/cmpbench/psp1000_cmpbench_b5_p4.png) |
| ![T2 pool](../screenshots/cmpbench/psp1000_cmpbench_b5_p5.png) | ![T2c dictionary](../screenshots/cmpbench/psp1000_cmpbench_b5_p6.png) |
| ![T3 cache, T4 memory](../screenshots/cmpbench/psp1000_cmpbench_b5_p7.png) | ![T5 Media Engine](../screenshots/cmpbench/psp1000_cmpbench_b5_p8.png) |
| ![T6 Memory Stick](../screenshots/cmpbench/psp1000_cmpbench_b5_p9.png) | |

## 1. Every codec on all ten data sets together (T1 "ALL": 2.5 MB) [M]

| codec | decode MB/s | size | compress MB/s (on the PSP) | of `memcpy` |
|---|---|---|---|---|
| `memcpy` (libc) | **101.6** | 100 % | - | 100 % |
| RLE (own) | 50.1 | 89.7 % | 14.7 | 49 % |
| **ARK `LZ4_decompress_fast`** (kernel, `sys_on.txt`) | **31.5** | 57.9 % | (LZ4HC 9) | 31 % |
| liblz4 1.9.4 `LZ4_decompress_safe`, LZ4HC 9 data | 29.0 | 57.9 % | 0.37 | 29 % |
| own LZ4 decoder (`lz4own.h`), LZ4HC 9 data | 28.8 | 57.9 % | - | 28 % |
| liblz4, LZ4 fast data | 26.5 | 67.1 % | 8.7 | 26 % |
| in-place-safe byte-exact LZ4 decoder ("SPA v0.1", ours) | 23.9 | 57.9 % | - | 24 % |
| own byte LZSS | 21.9 | 60.9 % | 1.4 | 22 % |
| delta + LZ4HC, own decoder + undelta | 19.2 | 50.4 % | 0.30 | 19 % |
| own bit LZSS (heatshrink-style) | 15.6 | 61.4 % | 1.7 | 15 % |
| zlib 1.3.1 inflate, deflate 9 | 12.8 | 49.4 % | 0.10 | 13 % |
| zlib inflate, deflate 1 | 11.5 | 52.4 % | 1.24 | 11 % |
| firmware `sceKernelDeflateDecompress` (ARK, `sys_on.txt`) | 10.3 | 49.4 % | - | 10 % |
| zstd 1.5.7 level 19, window 64 KB | 6.6 | 45.1 % | 0.14 | 6.5 % |
| zstd level 1 | 6.2 | 50.9 % | 3.0 | 6.1 % |
| delta + zstd 19 | 5.8 | 38.2 % | 0.12 | 5.7 % |
| LZMA2 preset 6, dictionary 256 KB | 2.05 | 39.5 % | 0.11 | 2.0 % |

Every cell of every run decoded byte-exactly (`bad 0`), the 64-byte canary after the output was never touched, and
the kernel-mode rows made 20 calls per run.

- **LZ4 is the only codec close to the bus**, and even it reaches 29 % of `memcpy`. On a desktop LZ4 decodes at
  several GB/s, close to `memcpy`; on the Allegrex every literal byte and every match costs instructions on a core
  with no hit-under-miss [I]. Squash reported lz4 1.5-1.7x faster than inflate on in-order ARM cores [S]; here it is
  2.3x (29.0 vs 12.8), and zstd, 2.5x slower than LZ4 on x86 [S], is **4.4x slower** here.
- **Our decoder tricks bought nothing**: unaligned 8-byte wild copies (`lz4own_decode`) run at liblz4's speed
  (28.8 vs 29.0). ARK's 2014 `LZ4_decompress_fast` is 9 % faster (no input bounds checks). A decoder that only stores
  whole aligned words is **26 % slower** (T5: 22.4 vs 30.2 MB/s on the CPU).
- **The in-place-safe decoder ("SPA v0.1") is 17 % slower** than liblz4 (23.9). It copies byte by byte where regions
  may overlap, so it can decode in place.
- **The firmware's inflate is slower than zlib's** (10.3 vs 12.8 MB/s), and only reachable through CFW kernel calls:
  never worth it.
- **Compression on the PSP**: only RLE (15), LZ4 fast (8.7) and zstd 1 (3.0 MB/s) are usable at run time; LZ4HC, zstd 19,
  deflate 9 and LZMA run at 0.1-0.4 MB/s: offline only.

### Per data type: decode MB/s / size [M]

| data | LZ4HC + liblz4 | ARK LZ4 | zstd 19 | deflate 9 + zlib | delta + LZ4HC | RLE |
|---|---|---|---|---|---|---|
| t8 (256-colour textures, swizzled) | 38.3 / 50 % | 39.7 | 6.8 / 37 % | 14.5 / 39 % | = LZ4HC | 36.5 / 62 % |
| t4 (16-colour textures) | 24.8 / 45 % | 27.2 | 6.1 / 32 % | 14.6 / 34 % | = | 27.6 / 68 % |
| c16 (5650 textures) | 22.7 / 86 % | 24.7 | 4.2 / 66 % | 9.8 / 68 % | 11.5 / 63 % | 79.4 / 101 % |
| geo16 (s16 strips + GE packets) | 22.8 / 50 % | 25.2 | 5.2 / 30 % | 13.2 / 39 % | 18.5 / **33 %** | 63.5 / 100 % |
| geof (float vertices) | 21.2 / 40 % | 23.5 | 4.7 / 20 % | 14.3 / 34 % | = | 47.1 / 99 % |
| anim (s16 keys, 48 bones) | 39.0 / 47 % | 43.1 | 12.9 / 33 % | 15.4 / 41 % | 22.4 / 37 % | 45.8 / 100 % |
| pcm (16-bit stereo) | 66.1 / 100 % | 66.6 | 10.5 / 96 % | 9.7 / 96 % | 10.4 / 75 % | 81.0 / 101 % |
| adpcm (VAG) | 46.5 / 100 % | 47.1 | 7.0 / 91 % | 9.2 / 93 % | = | 79.0 / 101 % |
| text (dialogue, scripts) | 19.8 / 35 % | 21.6 | 7.1 / 27 % | 14.4 / 30 % | = | 80.2 / 101 % |
| level (records + grid) | 33.4 / 25 % | 36.4 | 10.0 / 18 % | 20.3 / 20 % | 19.7 / 26 % | 36.6 / 64 % |

"=" : the type has no delta stride, so the row is plain LZ4HC. The full 17 x 10 matrix (decode, size, compress) is on
the screenshots and in the log (`T1;` lines).

- **LZ4 speed depends on the data**: incompressible audio decodes at 66 MB/s (long literal runs), text at 20 MB/s
  (many short matches).
- **Delta filters** (16-bit lanes, the stride of the vertex / key / sample) cut geometry from 50 to 33 %, animation
  from 47 to 37 % and PCM from 100 to 75 %, but the extra pass costs 19-43 % of the decode speed (84 % on PCM, where
  plain LZ4 only copies long literal runs).
- **Audio does not compress with LZ**: PCM and ADPCM stay at 91-100 %. Use the PSP's audio codecs (ATRAC3/VAG) instead.

## 2. A compressed pool in RAM, 1 KB items (T2) [M]

The 2.5 MB pool cut into blocks compressed on their own; 2000 fetches of a 1 KB item; µs per fetch.
Baseline: `memcpy` from the raw pool, **7.3 µs**.

| codec, block | pool size | no cache, uniform | LRU 256 KB, uniform (hit) | LRU, "walk" (hit) | LRU, "hot" (hit) |
|---|---|---|---|---|---|
| LZ4HC 9, 4 KB | 66.7 % | 116 | 118 (10 %) | **60 (57 %)** | 108 (19 %) |
| LZ4HC 9, 16 KB | 62.2 % | 490 | 458 (10 %) | **105 (80 %)** | 451 (10 %) |
| LZ4HC 9, 64 KB | 59.4 % | 2184 | 1972 (10 %) | 281 (87 %) | 1969 (10 %) |
| zstd 19, 4 KB | 50.3 % | 660 | 599 (10 %) | 297 (57 %) | 542 (19 %) |
| zstd 19, 16 KB | 46.7 % | 2381 | 2153 (10 %) | 480 (80 %) | 2136 (10 %) |
| zstd 19, 64 KB | 45.7 % | 9552 | 8607 (10 %) | 1209 (87 %) | 8638 (10 %) |

"walk": 90 % of fetches within ±8 items of the last one; "hot": 80 % of fetches on a hot 10 % of the items, spread one
in ten over the pool.

- **One miss costs the whole block**: 116 µs for a 4 KB LZ4 block, 2.2 ms for 64 KB, 9.6 ms for a 64 KB zstd block.
  Smaller blocks give up ratio (4 KB: 66.7 %, 64 KB: 59.4 %).
- **An LRU cache only helps when accesses cluster** ("walk": 57-87 % hits). A hot set scattered over many blocks
  ("hot") wastes it: at most 19 % hits.
- **RAM**: LZ4 4 KB blocks plus a 256 KB cache hold the 2.5 MB pool in 2.0 MB (-23 %); zstd 4 KB in 1.6 MB (-40 %)
  at 5.7x the miss cost.

### Small records with a dictionary (T2c) [M]

Records compressed one by one; the dictionary is 32 KB of the same kind of data (raw content, not trained).

| set, record | LZ4HC alone | LZ4HC + dict | zstd 19 alone | zstd 19 + dict |
|---|---|---|---|---|
| text, 256 B | 87.8 % / 11.8 µs | **38.7 %** / 24.3 µs | 73.2 % / 170 µs | 44.4 % / 91 µs |
| text, 1 KB | 71.1 % / 40 µs | **36.9 %** / 85 µs | 53.2 % / 323 µs | 34.1 % / 308 µs |
| text, 4 KB | 55.8 % / 166 µs | 36.0 % / 308 µs | 39.6 % / 752 µs | 29.5 % / 759 µs |
| level, 256 B | 75.8 % / 15.5 µs | 52.0 % / 24.8 µs | 60.8 % / 205 µs | 48.0 % / 132 µs |
| level, 1 KB | 50.1 % / 42 µs | 39.9 % / 65 µs | 33.9 % / 276 µs | 29.5 % / 233 µs |
| level, 4 KB | 28.3 % / 117 µs | 25.5 % / 147 µs | 18.4 % / 537 µs | 17.4 % / 471 µs |

- **A dictionary is what makes small records compress**: 256-byte text lines go from 88 % to 39 % with LZ4. It costs
  about 2x the decode time per record (`LZ4_decompress_safe_usingDict`), and the dictionary must stay in RAM.
- With a dictionary, LZ4 on 1 KB records matches what zstd reaches on 4 KB records alone, at a tenth of the time.

## 3. Cache effects (T3) and working memory (T4) [M]

LZ4 (own decoder) and zstd 19 on the geometry set, cut into blocks; MB/s with the D-cache cold / hot.

| block | LZ4 cold | LZ4 hot | zstd 19 cold |
|---|---|---|---|
| 1 KB | 24.9 | 31.3 | 2.8 |
| 4 KB | 27.7 | 33.0 | 4.8 |
| 16 KB | **28.1** | 28.2 | 5.2 |
| 64 KB | 24.8 | 24.8 | 5.4 |
| 256 KB | 22.8 | 22.8 | (zstd 19 compression of one 256 KB block ran out of memory on the PSP) |

- **4-16 KB blocks are the fastest for LZ4**: input and output still fit the 16 KB D-cache; past it every match reads
  back from DDR. zstd needs at least 16 KB blocks to pay its per-frame tables.
- **A decode leaves part of its output cached**: reading a just-decoded 16 KB block takes 56 µs, a cold one 81 µs.
- **Cache pollution is small**: an 8 KB hot working set read 4x takes 75 µs; 82 µs after a 4 KB decode, 99 µs after
  a 64 KB decode.

Working memory (decoder / encoder), measured from the libraries:

| codec | decoder | encoder |
|---|---|---|
| LZ4 / LZ4HC / own / SPA | 0 | 16 KB (LZ4) / 256 KB (LZ4HC) |
| zlib inflate / deflate | 7 KB + 32 KB window | 262 KB |
| zstd (window 64 KB) | 94 KB (`ZSTD_DCtx`) | 326 KB (level 1) / 1.75 MB (level 19) |
| LZMA2, dictionary 256 KB | 320 KB | 4.07 MB |
| own LZSS / bit LZSS | 0 | 1.06 MB (hash chains) |

## 4. Decompression on the Media Engine (T5) [M]

40 blocks of 64 KB, LZ4HC 9, the same decoder code on both cores. The ME was taken over with MEBENCH's phase-1
writes (`me_on.txt`), owner-approved.

**The ME sees only the first 16 MB of main RAM: 0x08000000-0x08FFFFFF.** On the PSP-1000 (build 5) a load at
0x08FFFF80 worked and a load at 0x09000000 took a data bus error (Cause 0x8000801C). On the PSP-3008 (builds 2-4)
stores and loads at 0x0930xxxx and 0x092B1F40 faulted the same way, and everything below 0x08F2E67A worked. Partial
stores (`sb`, `swl/swr`) work inside the window. The kernel's own RAM is the first 8 MB of it, so **an ME job's buffers
must lie in user RAM below 0x09000000**, i.e. in the first 8 MB of user memory. A homebrew heap allocated early
lands there; a big heap, or a buffer allocated late, may not.

| row (PSP-1000, build 5, fast decoder) | MB/s |
|---|---|
| CPU alone, ME off | 30.2 |
| CPU alone, ME idle (spinning on uncached words) | 29.8 |
| **ME alone** | **29.9** |
| **CPU + ME, half each** | **58.4 (1.94x)** |
| CPU 2/3 + ME 1/3, and the other way | 43.4 / 43.4 |
| CPU, aligned-store decoder | 22.4 |
| ME, aligned-store decoder | 21.8 |

| CPU work while the ME decodes 2.5 MB | alone | with the ME | ME time alone / with |
|---|---|---|---|
| memory-bound (sum of 1 MB, 4 passes) | 20.2 ms | 20.8 ms (+2.9 %) | 87.8 / 87.7 ms |
| compute-bound (dependent adds) | 84.8 ms | 84.8 ms (0 %) | 87.8 / 87.1 ms |

- **The ME decodes LZ4 exactly as fast as the CPU** (same clock, same DDR latency, MEBENCH), and the two together
  nearly double the throughput: the bus is not the limit at 58 MB/s.
- **Offloading costs the CPU almost nothing**: 2.9 % on a memory-heavy loop, 0 % on a compute loop.
- **The PSP-3008 (build 5, two runs) gives the same numbers**: CPU alone 30.2, ME alone 29.9, CPU + ME 58.4 MB/s,
  2/3 splits 43.4, memory-bound CPU work +2.5 %; the window scan stopped at the same place (last ok 0x08FFFF80, first
  fault 0x09000000). Build 4 on the PSP-3008 (aligned decoder on both cores) gave ME alone 22.2, CPU + ME 43.3 MB/s
  (1.93x), the same ratio.

## 5. Loading from the Memory Stick (T6) [M]

The 2.5 MB pool as one raw file and as 64 KB-block files; one open, 256 KB reads into a 64-byte aligned buffer;
"overlap" = asynchronous reads at priority 0x10 (above the main thread) while the previous blocks decode.

| load | PSP-1000 MB/s useful | PSP-3008 | total ms (PSP-1000) |
|---|---|---|---|
| raw file | 15.5 | 14.8 | 169 |
| LZ4HC, read then decode | 13.4 | 13.1 | 196 |
| **LZ4HC, overlapped** | **19.5** | **18.9** | **134** |
| zstd 19, read then decode | 5.7 | 5.6 | 464 |
| zstd 19, overlapped | 6.4 | 6.4 | 409 |

- **From the card, LZ4 pays only with overlap**: +26 % against the raw file. Read-then-decode is slower than reading
  raw, because the 29 MB/s decode costs more than the 40 % of bytes it saves at 15.5 MB/s.
  Serial break-even [I]: size < 1 - 15.5 / 29 = 47 % of raw.
- **zstd never pays from the card on this CPU**: its decode (6.6 MB/s) is slower than the card.
- With the ME decoding alongside, an overlapped LZ4 load becomes read-bound [I]: 58 % of the bytes at 15.5 MB/s ≈
  27 MB/s useful, 1.7x the raw file.

## 6. What to do in a port [M]+[I]

- **Default codec: LZ4 (LZ4HC 9 offline), decoded by liblz4 or a plain own decoder** - 29 MB/s, zero working memory,
  BSD-2. Not zstd, deflate or LZMA for anything decoded at run time: 2.3-14x slower for 15-32 % fewer bytes.
- **When a compressed resident pool pays**: on a 32 MB PSP-1000 a port often has only a few MB free (about 7.6 MB
  under ARK in our ports); keeping cold data (text, scripts, level records, animation) LZ4-compressed in RAM saves
  50-75 % of it. Decode it in 4-16 KB
  blocks (116-490 µs per miss) into a small LRU cache, and only for data with locality (or decode a whole level's worth
  at load). On a 64 MB PSP-2000+ there is usually no need.
- **Small records**: compress them with a shared 32 KB dictionary (LZ4 `usingDict`), or group them into 4 KB blocks.
- **Geometry, animation, PCM**: a delta filter before LZ4 saves another 10-25 points; worth it for load-time decoding,
  not for per-frame.
- **Do not compress**: swizzled texels the GE reads directly (they must sit decompressed in VRAM/RAM anyway; compress
  only the cold copy), audio (PCM/ADPCM do not compress with LZ: use ATRAC3/VAG), and anything you decode every frame.
- **Loading from the card**: LZ4 + asynchronous reads with the async priority raised above the loader thread; never
  read-then-decode.
- **Media Engine**: an LZ4 decode job on the ME doubles decode throughput at ~3 % CPU cost - but every buffer it
  touches must be below 0x09000000. An in-place decoder needs the byte-exact copy rules (no wild copies) on the ME
  too.
