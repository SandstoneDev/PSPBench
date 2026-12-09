# CMPBENCH - decompression on the PSP

CMPBENCH measures how fast a real PSP decompresses data, how much each codec saves, and whether keeping game data
compressed in RAM pays: random access into a compressed pool, a decompressed-block cache, small records with a
dictionary, cache effects, working memory, decompression on the Media Engine in parallel with the CPU, and loading
from the Memory Stick raw against compressed.

Status: **build 6, the build in PSPBench 1.5, ran on a PSP-1000 and a PSP-3008: build 5's tables (within 1 %) plus the
R5 protection-register reads ([report §11](../docs/REPORT.md#11-cmpbench-compression-m)). Build 5 ran on both models,
builds 2-4 before it on the PSP-3008. Results: [RESULTS.md](RESULTS.md).** In short: LZ4 decodes at 29 MB/s (29 % of `memcpy`; zstd 6.6, inflate 12.8, LZMA 2.0); from
the Memory Stick LZ4 pays only with overlapped asynchronous reads (+26 % against the raw file); the Media Engine reaches
only the first 16 MB of main RAM (0x08000000-0x08FFFFFF) and, inside it, decodes as fast as the CPU (CPU + ME 1.94x).
Builds 2-4 found the ME window the hard way (a data bus error that looked like an `swl` problem); build 5 scans for it.

## What it measures

| Test | What | How |
|---|---|---|
| T1 | every codec x every data type | ten 256 KB data sets; compress once on the PSP (timed), decompress 3 times from a cold D-cache, best time; every output compared with the original |
| T2 | 1 KB items from a 2.5 MB compressed pool | blocks of 4 / 16 / 64 KB, LZ4HC or zstd; no cache (decode the block per item) and a 256 KB LRU cache of decompressed blocks; uniform, "walk" (90 % near the last item) and "hot" (80 % of fetches on 10 % of items) patterns; against memcpy from a raw pool |
| T2c | small records | 256 B / 1 KB / 4 KB records compressed alone, without and with a 32 KB dictionary (LZ4 `usingDict`, zstd DDict) |
| T3 | cache effects | block size 1-256 KB cold vs hot; does a decode leave its output cached for the reader; how much a 4 KB / 64 KB decode slows an 8 KB hot working set afterwards |
| T4 | working memory | decoder and encoder state per codec (context sizes, malloc deltas) |
| T5 | Media Engine | 40 blocks of 64 KB LZ4: CPU alone (ME off / ME idle), ME alone, both splitting the work; CPU "game work" (memory-bound and compute-bound) while the ME decodes. Only with `me_on.txt` |
| T6 | Memory Stick | the 2.5 MB pool as a raw file and as LZ4 / zstd 64 KB block files: one open + 256 KB reads; decode after the read, or overlapped with asynchronous reads (async priority 0x10) |

### Codecs

| ID | Codec | Licence |
|---|---|---|
| copy | `memcpy`, the ceiling | - |
| rle | own PackBits-style RLE | MIT (ours) |
| lzss | own byte-aligned LZSS: flag byte per 8 items, 12-bit offset, 4-bit length | MIT (ours) |
| lzsb | own bit-packed LZSS in the style of heatshrink (2 KB window, 1-bit tags) | MIT (ours) |
| lz4 / lz4hc | liblz4 1.9.4, `LZ4_compress_default` / `LZ4_compress_HC` level 9, `LZ4_decompress_safe` | BSD-2-Clause |
| l4own | the LZ4HC bytes, our own decoder [`lz4own.h`](lz4own.h) (8-byte wild copies, unaligned word loads) | MIT (ours) |
| l4spa | the LZ4HC bytes, a byte-exact decoder that can decode in place (from our asset-format draft "SPA v0.1") | MIT (ours) |
| dl4 / dzs | a delta filter on 16-bit lanes (stride per data type) before LZ4HC / zstd 19 | MIT (ours) + the codec's |
| zs1 / zs19 | zstd 1.5.7, level 1 / 19, window 64 KB | BSD-3-Clause |
| zl1 / zl9 | raw deflate level 1 / 9, zlib 1.3.1 inflate | Zlib |
| lzma | liblzma, raw LZMA2 preset 6, dictionary 256 KB: the ratio ceiling | 0BSD |
| kdfl | the deflate-9 bytes through the firmware's `sceKernelDeflateDecompress` (ARK `sctrlDeflateDecompress`) | firmware |
| klz4 | the LZ4HC bytes through ARK's `LZ4_decompress_fast` | ARK (BSD-2) |

**Not included:** LZO / miniLZO is GPL-2.0, which this MIT repository cannot ship. The Oodle-compatible decoder "ooz"
is GPL-3.0. Both are discussed in the report.

### Data

All ten sets are generated on the PSP with fixed seeds and integer maths, so every console tests the same bytes (the
CRC of each set is in the log). They are synthetic stand-ins, because real game assets cannot be published:

| ID | Stand-in for |
|---|---|
| t8 | 256-colour textures, swizzled, with their CLUTs: photo-like, cartoon, foliage cut-out, smooth |
| t4 | 16-colour textures, swizzled |
| c16 | 16-bit 5650 textures, swizzled |
| geo16 | s16 strip models as a PSP-native format stores them: a small GE packet per submesh + 12-byte vertices (u16 UV, 5650 colour, s16 xyz) |
| geof | the same geometry as float vertices (24 bytes) |
| anim | animation keys, 48 bones, s16 quaternion + position |
| pcm | 16-bit stereo music |
| adpcm | the same music as PSP ADPCM (VAG frames), encoded on the PSP |
| text | dialogue, subtitles and script lines |
| level | 32-byte entity records + a u16 collision grid |

Calibration: on a private set of real PSP-native assets (swizzled GIM textures and s16 strip models of one port)
LZ4HC kept 44 % of the textures and 34 % of the models; zstd 19 kept 36 % and 25 %. The synthetic textures land close
(t8 + t4: 47 % / 34 %), the synthetic models compress worse than the real ones (geo16: 50 % / 30 %), so the geometry
results are on the safe side.

## Safety (read this before creating me_on.txt or sys_on.txt)

Without any extra file CMPBENCH runs in user mode only. It writes only inside its own folder: `data/pool_*.bin`
(T6, about 5 MB, created once; TRIANGLE twice on the results screen deletes them), `cmpbench_log.txt` and `shotNNN.bmp`.

**`me_on.txt` (T5, Media Engine):** CMPBENCH takes over the Media Engine through ARK's kubridge exactly as MEBENCH
phase 1 does, which ran on a PSP-3008 and a PSP-1000. The complete list of hardware writes:

| # | Where | Value |
|---|---|---|
| W1 | 0xBFC00000.. (224 bytes; < 0x200 checked at build and run time) | the reset stub |
| W2 / W10 | 0xBC10004C bit 2 | hold / release / park the ME (other bits rewritten as read) |
| W3 | main CPU caches | `sceKernelDcacheWritebackInvalidateAll`, `sceKernelIcacheInvalidateAll` |
| W4' | 0xBC100040 (from the ME) | the main CPU's own `0xBC100040 & 3` (2 on a PSP-2000+, 1 on a PSP-1000; 0 or 3 = refuse) |
| W5 | 0xBC100050 (from the ME) | 6, the only value (no 7: none of MEBENCH's eDRAM tests) |
| W6 | 0xBC100004 (from the ME) | 0xFFFFFFFF |
| W7 | ME CP0 Status / $25 / Count, ME caches | 0x30000000 / the fault handler / 0; cache invalidate |
| W8 | main RAM | our own buffers only |
| W9 | `scePowerLock(0)` | sleep held off while CMPBENCH runs |

Kernel-mode reads: 0xBC1000FC, 0xBC100068, 0xBC200000/04/08, 0xBC10004C (the clock registers, for the log).
Build 6 adds R5, reads only: the memory-protection words 0xBC000000-0xBC000044 (18 words), read by the main CPU
before the ME start, after the window scan and after the stop, and once by the ME as its last command. They
are never written (`tools/stub_check.py` fails the build if `k_prot` or `cmd_protread` stores to or reads outside
that range). Never touched: PLL and clock dividers (written), ME and GE eDRAM, flash, NAND, IdStorage, syscon, KIRK. Two build-time
checks enforce this: `tools/stub_check.py` (hardware addresses used as addresses only in the reviewed functions,
0xBC100050 only 6, no eDRAM, no forbidden import) and `tools/me_check.py` (the ME code calls nothing outside its
object, no global data). `tools/mutate_checks.sh` shows both fail on planted violations.
T5 refuses to start the ME when the battery is below 40 % and the AC adapter is not connected (the battery level is in
the log header). Power the PSP fully off (hold POWER) after a run with `me_on.txt` before using music, video or sleep.

**`sys_on.txt` (T1 rows kdfl and klz4):** two calls into kernel-mode code through ARK's `SystemCtrlForUser`:
`sctrlDeflateDecompress` (which calls the firmware's `sceKernelDeflateDecompress` with pointer checks off) and ARK's
`LZ4_decompress_fast`. Both write only into our own 256 KB output buffer, with the size we pass, from data we
compressed ourselves; neither touches a register. Conditions (owner-approved table B): the output is a heap buffer of
256 KB followed by 64 bytes of canary words, checked after every call (a broken canary disables both rows for the rest
of the run); the returned length is checked (`sctrlDeflateDecompress` must return 256 KB, `LZ4_decompress_fast` must
have read exactly the compressed size); the input of kdfl is raw deflate (zlib `windowBits -15`); one call per codec
per data set, 20 kernel-mode calls per run in all (the log counts them). Without ARK the stubs stay unlinked and the
rows show ERR.

## Run

1. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/CMPBENCH/`. Optional: empty `me_on.txt` and/or `sys_on.txt` next to it (read
   "Safety"). ARK's CPU clock on default/auto. AC adapter or battery above 50 %.
2. Launch from the XMB holding nothing (333/333/166). Do not touch anything for about 3 minutes (the first run also
   writes the T6 files). Screenshots of all pages are saved by themselves at the end.
3. Optional runs: holding TRIANGLE (CPU 166, bus 166: CPU-bound vs memory-bound decoders), holding SQUARE
   (222/222/111), holding R with ARK's "443" profile.
4. Bring back `cmpbench_log.txt` and `shot*.bmp` from `ms0:/PSP/GAME/CMPBENCH/`.

On the results pages: L/R page, SELECT screenshot, START run again, TRIANGLE twice delete `data/pool_*.bin`.

## Build

pspdev at `$HOME/pspdev` (Linux or WSL), python3, and the zstd 1.5.7 release sources (not part of this repository):

```sh
ZSTD_SRC=/path/to/zstd-1.5.7 ./tools/build_zstd.sh    # once: zstd_psp/libzstd.a
./build.sh                                            # EBOOT.PBP + both code checks + MD5SUMS.txt
./tools/mutate_checks.sh                              # optional: the checks catch planted violations
```

Host tests of the generators and our own codecs (`tools/host_test.c`, `tools/mk_lz4_vectors.py`, needs python-lz4):
the own decoder must decode the reference LZ4 library's blocks byte-exactly at block sizes 1 KB-256 KB and must not
write past its output on truncated or corrupted input.
