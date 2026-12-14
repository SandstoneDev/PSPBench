# PSPBench

**English** · [Русский](README.ru.md)

Benchmarks for the Sony PSP, measured on a real console: how fast the graphics chip draws, how fast
the Memory Stick reads, how fast memory copies, how the second CPU, the Media Engine, behaves, whether the
console computes correctly at each clock, how much memory a program can really get, how fast it decompresses, and
whether a profiler's numbers can be trusted.
Every number in this repository comes from hardware, and screenshots taken on the PSP back it up.
None comes from an emulator.

<table>
<tr>
<td align="center"><a href="gebench/"><img src="docs/images/gebench_icon.png" width="144" alt="GEBENCH"></a><br><b>GEBENCH</b><br>Graphics Engine:<br>triangles per second, feature costs</td>
<td align="center"><a href="msbench/"><img src="docs/images/msbench_icon.png" width="144" alt="MSBENCH"></a><br><b>MSBENCH</b><br>Memory Stick:<br>open, read, seek, write</td>
<td align="center"><a href="membench/"><img src="docs/images/membench_icon.png" width="144" alt="MEMBENCH"></a><br><b>MEMBENCH</b><br>Memory:<br>copy methods, bus contention</td>
<td align="center"><a href="gesampv/"><img src="docs/images/gesampv_icon.png" width="144" alt="GESAMPV"></a><br><b>GESAMPV</b><br>GE load meter check:<br>how busy is the GPU, really</td>
<td align="center"><a href="mebench/"><img src="docs/images/mebench_icon.png" width="144" alt="MEBENCH"></a><br><b>MEBENCH</b><br>Media Engine:<br>clock, memory, handoff, coherency</td>
<td align="center"><a href="powerbench/"><img src="docs/images/powerbench_icon.png" width="144" alt="POWERBENCH"></a><br><b>POWERBENCH</b><br>Stability at each clock:<br>CPU, VFPU, GE, memory checks</td>
</tr>
<tr>
<td align="center"><a href="memmap/"><img src="docs/images/memmap_icon.png" width="144" alt="MEMMAP"></a><br><b>MEMMAP</b><br>Memory map:<br>every byte beyond the heap</td>
<td align="center"><a href="cmpbench/"><img src="docs/images/cmpbench_icon.png" width="144" alt="CMPBENCH"></a><br><b>CMPBENCH</b><br>Compression:<br>decode speed, RAM pools, ME</td>
<td align="center"><a href="profv2/"><img src="docs/images/profv2_icon.png" width="144" alt="PROFV2"></a><br><b>PROFV2</b><br>Profiler check:<br>frame verdicts, own cost</td>
<td align="center"><a href="profge/"><img src="docs/images/profge_icon.png" width="144" alt="PROFGE"></a><br><b>PROFGE</b><br>GE time per pass:<br>list replay, vertex / fill</td>
<td align="center"><a href="profk/"><img src="docs/images/profk1_icon.png" width="144" alt="PROFK1"></a><br><b>PROFK1</b><br>CPU counters (kernel):<br>what each register counts</td>
<td align="center"><a href="profk/"><img src="docs/images/profk2a_icon.png" width="144" alt="PROFK2A"></a><br><b>PROFK2A</b><br>Interrupted PC (kernel):<br>where a sampler finds it</td>
</tr>
</table>

**Download:** [latest release](https://github.com/SandstoneDev/PSPBench/releases/latest).
It is one archive. Unzip it to the root of the Memory Stick, and the twelve programs appear in the XMB under *Game*.
MEBENCH uses kernel mode and needs one extra file to touch the Media Engine: read its [safety notes](mebench/README.md#safety-read-this-before-running-it) first.
CMPBENCH runs in user mode unless you add its flag files (Media Engine, firmware decompressors): see its [safety notes](cmpbench/README.md#safety-read-this-before-creating-me_ontxt-or-sys_ontxt).
**PROFK1 and PROFK2A always run kernel code** (ARK needed): read the [PROFK safety note](#profk-safety-kernel-mode) first.
**PROFV2 (build 8) also calls the kernel** through ARK to open the CPU counter window: see the same note.

## Headline results

All measured on a **PSP-3008** (TA-095v2, firmware 6.61 with ARK), stock 333/166 MHz unless noted.

| What | Result | Sony's figure |
|---|---|---|
| Triangles per second, geometry stage only (all triangles culled) | **34.3 M/s** | "Geometry 35M polygons/sec" (Hot Chips 2004) |
| **Visible** triangles per second (2-pixel triangles, vertices in main RAM) | **32.7 M/s** | "T&L max 33M polygons/sec" (2003) |
| Same, with ARK's "443" overclock profile (measured 454 MHz; the GE speeds up ×1.37) | **44.8 M/s** | — |
| Bezier surface tessellation, 16×16 per patch | **55.7 K patches/s** (= 28.5 M triangles/s) | "58K patches/sec" (Hot Chips 2004) |
| Pixel fill, flat colour (512-pixel triangles) | **548 M pixels/s** (760 at 443) | "664M pixels/sec" (2003) |
| GE time of a GTA-like frame (30 k triangles, 40 mipmapped textures, overdraw 2.5) | **3.7 ms** (2.7 ms at 443) | — |
| Memory Stick sequential read | **16.2 MiB/s** (18.6 at 443 = 99% of the Memory Stick PRO bus maximum, 19.7 MB/s) | — |
| Opening any file on the Memory Stick | **15–18 ms** | — |
| Fastest large memory copy | `sceDmacMemcpy`, 202–469 MB/s depending on route | — |
| Vertices per second by format (visible 2-pixel triangles) | s16 positions in main RAM: **33.0 M/s**; float normals −30%, 4 skinning weights −77% | — |
| Media Engine (second CPU) clock | **the PLL clock:** 331.4 MHz at 333, still 331.3 when the main CPU is divided to 164 MHz; 454 MHz at ARK "443" | "1-333MHz" (Hot Chips 2004, a range only) |
| CPU cost of a skinned, lit character, per 1000 vertices (4 bones, 1 light) | scalar CPU **1978 µs**, VFPU 844 µs, done by the GE: **2.6 µs** of CPU + 261 µs of GE time | — |
| Stability (int, FPU, VFPU, GE and memory checks) | **0 errors** at 222, 333 and 454 MHz, including 15 minutes of full load at ARK "443" | — |
| User memory with ARK's "Use Extra Memory" at MAX / off | partition 2: **51 MiB** / 24 MiB; newlib heap 46 / 19 MiB with a 4 MiB reserve | — |
| Memory a user-mode program gets beyond the heap | **+5.22 MB**: 4 MB volatile memory, 1.2 MB of VRAM, 16 KB scratchpad | — |
| GE's automatic mip level (perspective, fovy 60) | log2(depth × texel density) − 5.68 + bias: **2.2 levels blurrier** than 1 texel per pixel at bias 0 | — |
| Fastest decompression (LZ4, 2.5 MB of ten asset types) | **29 MB/s** = 29% of `memcpy`; zlib inflate 12.8, zstd 6.6 | — |
| CPU + Media Engine decompressing LZ4 together | **58.4 MB/s** (1.94×) | — |
| Main RAM the Media Engine can reach | **16 MB: 0x08000000–0x08FFFFFF**, on both models | — |
| A profiler's own cost, against an A/B of the same frame (PROFV2, SandstoneProfiler v2) | **+286 µs** per 33 ms frame (+289 on the PSP-1000), inside its own estimate of 237–470 µs | — |
| GE time per render pass, by replaying the frame's own display lists (PROFGE) | every pass within **0.74 points** of frame time (both models); `sceGuSignal` timestamps were off by up to 57 points | — |
| CPU performance counters at 0xBC400000 (PROFK1, kernel mode) | 20 registers in **pspsdk's order**: 9 workloads moved their own counter by ×1.0000–1.0085 (both models); one read costs 128 µs | — |

### PSP-1000 vs PSP-3008

GEBENCH, MEMBENCH, MEMMAP, MSBENCH, MEBENCH, CMPBENCH, PROFV2, PROFGE and PROFK also ran on a **PSP-1000** (TA-081v2,
firmware 6.61 with ARK-5).
At 333 MHz it runs at the same speed as the PSP-3008: the GEBENCH main table within 0.34%, the other GEBENCH tables,
memory and the Media Engine almost everywhere within 2% (the few exceptions are in the report). What differs is memory:

| | PSP-1000 | PSP-3008 |
|---|---|---|
| Visible triangles per second (vertices in RAM) | 32.7 M | 32.7 M |
| Skinned, lit character per 1000 vertices: CPU / VFPU / GE time | 1978 / 844 / 261 µs | 1978 / 844 / 261 µs |
| Cache miss to main RAM | 218 ns | 218 ns |
| Media Engine clock | 331.4 MHz | 331.4 MHz |
| Main RAM / user partition | **32 MB** / 24 MB | 64 MB / 24 MB, 51 MB with ARK's extra memory |
| VRAM (GE eDRAM) | **2 MB** | 2 MB, 4 MB from kernel mode |
| Media Engine eDRAM window | **2 MB** | 4 MB |
| ARK's "443" profile, measured | **440 MHz** | 454 MHz |
| LZ4 decompression on the CPU (CMPBENCH) | 29.0 MB/s | 29.1 MB/s |
| CPU + Media Engine, LZ4 | 58.4 MB/s | 58.4 MB/s |
| Main RAM the Media Engine reaches | 0x08000000–0x08FFFFFF | 0x08000000–0x08FFFFFF |
| Profiler A/B self-cost, CPU scenario (PROFV2) | +289 µs | +286 µs |
| GE pass replay: worst pass error / safety probes passed (PROFGE) | 0.66 points / 1000 of 1000 | 0.74 points / 1000 of 1000 |
| Counter read through kubridge / worst counter against its expected count (PROFK1) | 128 µs / ×1.0085 | 128 µs / ×1.0083 |

MSBENCH was not comparable (a nearly full card). Details, exceptions and the PSP-1000's hardware revisions:
[report §10](docs/REPORT.md#10-psp-1000-vs-psp-3008-m).

## Screenshots from the PSP

Taken by the programs themselves on the PSP-3008 (SELECT button), not by a camera; the PSP-1000 set is at the end. Click a picture to open it full size.

<table>
<tr><th></th><th>333 MHz (stock)</th><th>ARK "443"</th></tr>
<tr><td><b>GEBENCH: main table</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_main_table_333.png"><img src="screenshots/gebench/psp3008_b7_main_table_333.png" width="400" alt="GEBENCH: main table 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_main_table_443.png"><img src="screenshots/gebench/psp3008_b6_main_table_443.png" width="400" alt="GEBENCH: main table 443"></a></td></tr>
<tr><td><b>GEBENCH: big scenes</b></td><td align="center"><a href="screenshots/gebench/psp3008_b8_big_scenes_333.png"><img src="screenshots/gebench/psp3008_b8_big_scenes_333.png" width="400" alt="GEBENCH: big scenes 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b8_big_scenes_443.png"><img src="screenshots/gebench/psp3008_b8_big_scenes_443.png" width="400" alt="GEBENCH: big scenes 443"></a></td></tr>
<tr><td><b>GEBENCH: port geometry, p. 1</b></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_333_p1.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_333_p1.png" width="400" alt="port geometry p1 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_443_p1.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_443_p1.png" width="400" alt="port geometry p1 443"></a></td></tr>
<tr><td><b>GEBENCH: port geometry, p. 2</b></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_333_p2.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_333_p2.png" width="400" alt="port geometry p2 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_443_p2.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_443_p2.png" width="400" alt="port geometry p2 443"></a></td></tr>
<tr><td><b>GEBENCH: texture formats</b></td><td align="center"><a href="screenshots/gebench/psp3008_b9_texture_formats_333.png"><img src="screenshots/gebench/psp3008_b9_texture_formats_333.png" width="400" alt="GEBENCH: texture formats 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b9_texture_formats_443.png"><img src="screenshots/gebench/psp3008_b9_texture_formats_443.png" width="400" alt="GEBENCH: texture formats 443"></a></td></tr>
<tr><td><b>GEBENCH: vertex formats</b></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_formats_333.png"><img src="screenshots/gebench/psp3008_b11_vertex_formats_333.png" width="400" alt="GEBENCH: vertex formats 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_formats_443.png"><img src="screenshots/gebench/psp3008_b11_vertex_formats_443.png" width="400" alt="GEBENCH: vertex formats 443"></a></td></tr>
<tr><td><b>GEBENCH: offload, p. 1</b></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_333_p1.png"><img src="screenshots/gebench/psp3008_b12_offload_333_p1.png" width="400" alt="GEBENCH: offload p1 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_443_p1.png"><img src="screenshots/gebench/psp3008_b12_offload_443_p1.png" width="400" alt="GEBENCH: offload p1 443"></a></td></tr>
<tr><td><b>GEBENCH: offload, p. 2</b></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_333_p2.png"><img src="screenshots/gebench/psp3008_b12_offload_333_p2.png" width="400" alt="GEBENCH: offload p2 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_443_p2.png"><img src="screenshots/gebench/psp3008_b12_offload_443_p2.png" width="400" alt="GEBENCH: offload p2 443"></a></td></tr>
<tr><td><b>GEBENCH: vertex precision</b></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_precision_333.png"><img src="screenshots/gebench/psp3008_b11_vertex_precision_333.png" width="400" alt="GEBENCH: vertex precision 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_precision_443.png"><img src="screenshots/gebench/psp3008_b11_vertex_precision_443.png" width="400" alt="GEBENCH: vertex precision 443"></a></td></tr>
<tr><td><b>GEBENCH: GE cost model</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_ge_cost_model_333.png"><img src="screenshots/gebench/psp3008_b7_ge_cost_model_333.png" width="400" alt="GEBENCH: GE cost model 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_ge_cost_model_443.png"><img src="screenshots/gebench/psp3008_b6_ge_cost_model_443.png" width="400" alt="GEBENCH: GE cost model 443"></a></td></tr>
<tr><td><b>GEBENCH: load meter check</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_sampler_validation_333.png"><img src="screenshots/gebench/psp3008_b7_sampler_validation_333.png" width="400" alt="GEBENCH: load meter check 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_sampler_validation_443.png"><img src="screenshots/gebench/psp3008_b6_sampler_validation_443.png" width="400" alt="GEBENCH: load meter check 443"></a></td></tr>
<tr><td><b>GESAMPV</b></td><td align="center"><a href="screenshots/gesampv/psp3008_gesampv_b2_333.png"><img src="screenshots/gesampv/psp3008_gesampv_b2_333.png" width="400" alt="GESAMPV 333"></a></td><td align="center">—</td></tr>
<tr><td><b>MSBENCH page 1</b></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_p1.png"><img src="screenshots/msbench/psp3008_msbench_b5_p1.png" width="400" alt="MSBENCH page 1 333"></a></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_443_p1.png"><img src="screenshots/msbench/psp3008_msbench_b5_443_p1.png" width="400" alt="MSBENCH page 1 443"></a></td></tr>
<tr><td><b>MSBENCH page 2</b></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_p2.png"><img src="screenshots/msbench/psp3008_msbench_b5_p2.png" width="400" alt="MSBENCH page 2 333"></a></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_443_p2.png"><img src="screenshots/msbench/psp3008_msbench_b5_443_p2.png" width="400" alt="MSBENCH page 2 443"></a></td></tr>
<tr><td><b>POWERBENCH: stability</b></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_333_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_333_stability.png" width="400" alt="POWERBENCH: stability 333"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_443_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_443_stability.png" width="400" alt="POWERBENCH: stability 443"></a></td></tr>
<tr><td><b>MEBENCH: summary</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_333_p1.png" width="400" alt="MEBENCH: summary 333"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p1.png" width="400" alt="MEBENCH: summary 443"></a></td></tr>
<tr><td><b>MEMMAP: summary</b></td><td align="center"><a href="screenshots/memmap/psp3008_memmap_b4_summary.png"><img src="screenshots/memmap/psp3008_memmap_b4_summary.png" width="400" alt="MEMMAP: summary 333"></a></td><td align="center">—</td></tr>
<tr><td><b>MEMMAP: sleep and dialogs</b></td><td align="center"><a href="screenshots/memmap/psp3008_memmap_b4_sleep_dialogs.png"><img src="screenshots/memmap/psp3008_memmap_b4_sleep_dialogs.png" width="400" alt="MEMMAP: sleep and dialogs 333"></a></td><td align="center">—</td></tr>
</table>

MEBENCH at other clocks (the Media Engine follows the PLL; the main CPU follows its divider):

<table>
<tr><th></th><th>222/222/111</th><th>333/166/166</th><th>ARK "133"</th></tr>
<tr><td><b>MEBENCH: summary</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p1.png" width="300" alt="MEBENCH: summary 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p1.png" width="300" alt="MEBENCH: summary 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p1.png" width="300" alt="MEBENCH: summary ARK 133"></a></td></tr>
</table>

<details>
<summary><b>MEBENCH, pages 2–5 (four clock settings)</b></summary>

<table>
<tr><th></th><th>222/222/111</th><th>333/166/166</th><th>ARK "133"</th><th>ARK "443"</th></tr>
<tr><td><b>T1: ME clock</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p2.png" width="300" alt="MEBENCH p2 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p2.png" width="300" alt="MEBENCH p2 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p2.png" width="300" alt="MEBENCH p2 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p2.png" width="300" alt="MEBENCH p2 443"></a></td></tr>
<tr><td><b>T0/T2: start, handoff</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p3.png" width="300" alt="MEBENCH p3 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p3.png" width="300" alt="MEBENCH p3 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p3.png" width="300" alt="MEBENCH p3 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p3.png" width="300" alt="MEBENCH p3 443"></a></td></tr>
<tr><td><b>T3: ME memory</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p4.png" width="300" alt="MEBENCH p4 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p4.png" width="300" alt="MEBENCH p4 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p4.png" width="300" alt="MEBENCH p4 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p4.png" width="300" alt="MEBENCH p4 443"></a></td></tr>
<tr><td><b>T4/S2: caches</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p5.png" width="300" alt="MEBENCH p5 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p5.png" width="300" alt="MEBENCH p5 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p5.png" width="300" alt="MEBENCH p5 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p5.png" width="300" alt="MEBENCH p5 443"></a></td></tr>
</table>

</details>

POWERBENCH, more runs (stability pages; the battery values POWERBENCH also shows are not valid on our console, see the
[report](docs/REPORT.md#8-clocks-stability-at-each-clock-and-how-the-pll-sets-it)):

<table>
<tr><th>222/222/111</th><th>ARK "443", 15-min stress</th><th>experimental plugin, 366 MHz</th><th>ARK overriding a 333 request</th></tr>
<tr><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_222_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_222_stability.png" width="300" alt="POWERBENCH: stability 222"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_443_stress_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_443_stress_stability.png" width="300" alt="POWERBENCH: stress at 443"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_dr01_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_dr01_stability.png" width="300" alt="POWERBENCH: plugin at 366 MHz"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_ark_override_warning.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_ark_override_warning.png" width="300" alt="POWERBENCH: ARK override warning (battery values blanked)"></a></td></tr>
</table>

<details>
<summary><b>MEMBENCH, all 7 pages</b></summary>

<table>
<tr><th></th><th>333 MHz (stock)</th><th>ARK "443"</th></tr>
<tr><td><b>MEMBENCH page 1</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p1.png"><img src="screenshots/membench/psp3008_membench_b3_p1.png" width="400" alt="MEMBENCH page 1 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p1.png"><img src="screenshots/membench/psp3008_membench_b3_443_p1.png" width="400" alt="MEMBENCH page 1 443"></a></td></tr>
<tr><td><b>MEMBENCH page 2</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p2.png"><img src="screenshots/membench/psp3008_membench_b3_p2.png" width="400" alt="MEMBENCH page 2 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p2.png"><img src="screenshots/membench/psp3008_membench_b3_443_p2.png" width="400" alt="MEMBENCH page 2 443"></a></td></tr>
<tr><td><b>MEMBENCH page 3</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p3.png"><img src="screenshots/membench/psp3008_membench_b3_p3.png" width="400" alt="MEMBENCH page 3 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p3.png"><img src="screenshots/membench/psp3008_membench_b3_443_p3.png" width="400" alt="MEMBENCH page 3 443"></a></td></tr>
<tr><td><b>MEMBENCH page 4</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p4.png"><img src="screenshots/membench/psp3008_membench_b3_p4.png" width="400" alt="MEMBENCH page 4 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p4.png"><img src="screenshots/membench/psp3008_membench_b3_443_p4.png" width="400" alt="MEMBENCH page 4 443"></a></td></tr>
<tr><td><b>MEMBENCH page 5</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p5.png"><img src="screenshots/membench/psp3008_membench_b3_p5.png" width="400" alt="MEMBENCH page 5 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p5.png"><img src="screenshots/membench/psp3008_membench_b3_443_p5.png" width="400" alt="MEMBENCH page 5 443"></a></td></tr>
<tr><td><b>MEMBENCH page 6</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p6.png"><img src="screenshots/membench/psp3008_membench_b3_p6.png" width="400" alt="MEMBENCH page 6 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p6.png"><img src="screenshots/membench/psp3008_membench_b3_443_p6.png" width="400" alt="MEMBENCH page 6 443"></a></td></tr>
<tr><td><b>MEMBENCH page 7</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p7.png"><img src="screenshots/membench/psp3008_membench_b3_p7.png" width="400" alt="MEMBENCH page 7 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p7.png"><img src="screenshots/membench/psp3008_membench_b3_443_p7.png" width="400" alt="MEMBENCH page 7 443"></a></td></tr>
</table>

</details>

<details>
<summary><b>PSP-1000, 333 MHz</b></summary>

<table>
<tr><td align="center"><a href="screenshots/gebench/psp1000_b12_main_table_333.png"><img src="screenshots/gebench/psp1000_b12_main_table_333.png" width="400" alt="GEBENCH: main table"></a><br>GEBENCH: main table</td><td align="center"><a href="screenshots/gebench/psp1000_b12_vertex_formats_333.png"><img src="screenshots/gebench/psp1000_b12_vertex_formats_333.png" width="400" alt="GEBENCH: vertex formats"></a><br>GEBENCH: vertex formats</td></tr>
<tr><td align="center"><a href="screenshots/gebench/psp1000_b12_offload_333_p1.png"><img src="screenshots/gebench/psp1000_b12_offload_333_p1.png" width="400" alt="GEBENCH: offload, p. 1"></a><br>GEBENCH: offload, p. 1</td><td align="center"><a href="screenshots/gebench/psp1000_b12_offload_333_p2.png"><img src="screenshots/gebench/psp1000_b12_offload_333_p2.png" width="400" alt="GEBENCH: offload, p. 2"></a><br>GEBENCH: offload, p. 2</td></tr>
<tr><td align="center"><a href="screenshots/gebench/psp1000_b12_vertex_precision_333.png"><img src="screenshots/gebench/psp1000_b12_vertex_precision_333.png" width="400" alt="GEBENCH: vertex precision"></a><br>GEBENCH: vertex precision</td><td align="center"><a href="screenshots/membench/psp1000_membench_b3_p1.png"><img src="screenshots/membench/psp1000_membench_b3_p1.png" width="400" alt="MEMBENCH page 1"></a><br>MEMBENCH page 1</td></tr>
<tr><td align="center"><a href="screenshots/membench/psp1000_membench_b3_p5.png"><img src="screenshots/membench/psp1000_membench_b3_p5.png" width="400" alt="MEMBENCH page 5: reads, latency"></a><br>MEMBENCH page 5: reads, latency</td><td align="center"><a href="screenshots/membench/psp1000_membench_b3_p7.png"><img src="screenshots/membench/psp1000_membench_b3_p7.png" width="400" alt="MEMBENCH page 7: free memory"></a><br>MEMBENCH page 7: free memory</td></tr>
<tr><td align="center"><a href="screenshots/memmap/psp1000_memmap_b4_summary.png"><img src="screenshots/memmap/psp1000_memmap_b4_summary.png" width="400" alt="MEMMAP: summary"></a><br>MEMMAP: summary</td><td align="center"><a href="screenshots/memmap/psp1000_memmap_b4_heap_partition2.png"><img src="screenshots/memmap/psp1000_memmap_b4_heap_partition2.png" width="400" alt="MEMMAP: heap and partition 2"></a><br>MEMMAP: heap and partition 2</td></tr>
<tr><td align="center"><a href="screenshots/mebench/psp1000_mebench_b11_333_p1.png"><img src="screenshots/mebench/psp1000_mebench_b11_333_p1.png" width="400" alt="MEBENCH: summary"></a><br>MEBENCH: summary</td><td align="center"><a href="screenshots/mebench/psp1000_mebench_b11_333_p6.png"><img src="screenshots/mebench/psp1000_mebench_b11_333_p6.png" width="400" alt="MEBENCH: T9 eDRAM"></a><br>MEBENCH: T9 eDRAM</td></tr>
<tr><td align="center"><a href="screenshots/msbench/psp1000_msbench_b5_p1.png"><img src="screenshots/msbench/psp1000_msbench_b5_p1.png" width="400" alt="MSBENCH page 1 (not comparable, see the report)"></a><br>MSBENCH page 1 (not comparable, see the report)</td><td align="center"><a href="screenshots/msbench/psp1000_msbench_b5_p2.png"><img src="screenshots/msbench/psp1000_msbench_b5_p2.png" width="400" alt="MSBENCH page 2"></a><br>MSBENCH page 2</td></tr>
</table>

</details>

Profiling benches and MEBENCH build 21, at 333 MHz on both models (PROFK prints to its log only):

<table>
<tr><th></th><th>PSP-1000</th><th>PSP-3008</th></tr>
<tr><td><b>PROFV2: results</b></td><td align="center"><a href="screenshots/profv2/psp1000_profv2_b5.png"><img src="screenshots/profv2/psp1000_profv2_b5.png" width="400" alt="PROFV2: results PSP-1000"></a></td><td align="center"><a href="screenshots/profv2/psp3008_profv2_b5.png"><img src="screenshots/profv2/psp3008_profv2_b5.png" width="400" alt="PROFV2: results PSP-3008"></a></td></tr>
<tr><td><b>PROFV2 b8: hardware counters, capture v3</b></td><td align="center">—</td><td align="center"><a href="screenshots/profv2/psp3008_profv2_b8.png"><img src="screenshots/profv2/psp3008_profv2_b8.png" width="400" alt="PROFV2 b8: results PSP-3008"></a></td></tr>
<tr><td><b>PROFGE p. 1: GE time per pass</b></td><td align="center"><a href="screenshots/profge/psp1000_profge_b6_p1.png"><img src="screenshots/profge/psp1000_profge_b6_p1.png" width="400" alt="PROFGE p. 1: GE time per pass PSP-1000"></a></td><td align="center"><a href="screenshots/profge/psp3008_profge_b6_p1.png"><img src="screenshots/profge/psp3008_profge_b6_p1.png" width="400" alt="PROFGE p. 1: GE time per pass PSP-3008"></a></td></tr>
<tr><td><b>PROFGE p. 2: per frame, safety (G3)</b></td><td align="center"><a href="screenshots/profge/psp1000_profge_b6_p2.png"><img src="screenshots/profge/psp1000_profge_b6_p2.png" width="400" alt="PROFGE p. 2: per frame, safety (G3) PSP-1000"></a></td><td align="center"><a href="screenshots/profge/psp3008_profge_b6_p2.png"><img src="screenshots/profge/psp3008_profge_b6_p2.png" width="400" alt="PROFGE p. 2: per frame, safety (G3) PSP-3008"></a></td></tr>
<tr><td><b>PROFGE p. 3: vertex / fill split</b></td><td align="center"><a href="screenshots/profge/psp1000_profge_b6_p3.png"><img src="screenshots/profge/psp1000_profge_b6_p3.png" width="400" alt="PROFGE p. 3: vertex / fill split PSP-1000"></a></td><td align="center"><a href="screenshots/profge/psp3008_profge_b6_p3.png"><img src="screenshots/profge/psp3008_profge_b6_p3.png" width="400" alt="PROFGE p. 3: vertex / fill split PSP-3008"></a></td></tr>
<tr><td><b>PROFGE p. 4: copies vs in place</b></td><td align="center"><a href="screenshots/profge/psp1000_profge_b6_p4.png"><img src="screenshots/profge/psp1000_profge_b6_p4.png" width="400" alt="PROFGE p. 4: copies vs in place PSP-1000"></a></td><td align="center"><a href="screenshots/profge/psp3008_profge_b6_p4.png"><img src="screenshots/profge/psp3008_profge_b6_p4.png" width="400" alt="PROFGE p. 4: copies vs in place PSP-3008"></a></td></tr>
<tr><td><b>MEBENCH b21: summary</b></td><td align="center"><a href="screenshots/mebench/psp1000_mebench_b21_333_p1.png"><img src="screenshots/mebench/psp1000_mebench_b21_333_p1.png" width="400" alt="MEBENCH b21: summary PSP-1000"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b21_333_p1.png"><img src="screenshots/mebench/psp3008_mebench_b21_333_p1.png" width="400" alt="MEBENCH b21: summary PSP-3008"></a></td></tr>
</table>

The raw logs, exactly as the PSP wrote them, are in [results/](results/).

## What developers can take from this

- **Keep vertices in main RAM and textures in VRAM.** Keeping the two in *different* memories was 58% faster than the worst placement.
  Vertices in VRAM only win if your textures sit in RAM.
- **Never use indexed drawing.** The GE reuses no vertices and fetches indexed vertices 4–6× slower: an indexed triangle list ran 19× slower than strips (1.7 vs 32.7 M triangles/s, vertices in RAM). Convert models to non-indexed strips offline.
- **Move vertex work from the CPU to the GE.** Per 1000 vertices, a skinned, lit character costs 1978 µs on the scalar CPU
  and 844 µs with the VFPU; done by the GE it costs 2.6 µs of CPU, and the GE needs 261 µs for it. Ports are usually
  CPU-bound, so put skinning (≤ 8 bones per draw: the GE holds 8 bone matrices), lighting and transform on the GE.
  Cache meshes as prebuilt GE lists: rebuilding a 1024-vertex mesh every frame costs 434 µs of CPU, calling its prebuilt
  list 0.8 µs.
- **Don't build matrices with gum per object.** `sceGumTranslate` + `sceGumRotateXYZ` cost 18 µs of CPU per object; every other `sceGu*` call costs 0.1–0.2 µs. Upload your own matrices, or bake static objects into packets and `sceGuCallList` them (0.12 µs per object).
- **Use `GU_SPRITES` for small 2D rects** (particles, glyphs): 2–3× faster than triangles at 8×8, but 20% slower at 64×64.
- **Every byte of a vertex costs speed.** On the same scene, the vertex sizes below drew:

  | vertex size | M triangles/s |
  |---|---|
  | 6 bytes | 22.7 |
  | 8 bytes + texture | 16.8 |
  | 10 bytes | 15.7 |
  | 36 bytes | 10.5 |

- **Pick vertex formats by size: s16 positions, u8/u16 UVs, 16-bit colour.** One component at a time on one mesh
  (visible 2-pixel triangles, M vertices/s):

  | vertex | M vertices/s |
  |---|---|
  | s16 position, in main RAM / in VRAM | **33.0** / 22.9 |
  | + u8 UV, or + 16-bit colour | 22.9 (free) |
  | + u16 UV / + f32 UV | 21.0 / 18.5 |
  | + 8888 colour | 21.4 |
  | + s8 / s16 / f32 normal | 21.0 / 21.4 / 16.1 |
  | + 1 / 4 skinning weights | 15.5 / 5.3 |
  | s8 position alone (3 bytes), in main RAM | 20.0 |

  Use s8 positions only for small objects and inside a bigger vertex: the s8 step is 1/254 of the object's box, and
  two 50 m terrain chunks showed 293 crack pixels along their seam with s8, none with s16.
- **Make draw calls large.** Each costs about 0.2 µs, so 2 triangles per draw runs at 7 M/s and 32 per draw at 30 M/s.
- **GE features are not free.** Costs per vertex:

  | feature | cost |
  |---|---|
  | point or spot light | +87 ns, 5× a directional light |
  | each extra skinning weight | ≈ +40 ns |
  | CLUT palette load | 1 µs per load |

- **Textures: 4- or 8-bit CLUT, swizzled, with mipmaps.** The 8 KB texture cache only hurts when the format or layout is wrong:

  | 256×256 texture, 1 texel per pixel | M pixels/s |
  |---|---|
  | none / small enough for the cache | 514 / 510 |
  | 4-bit CLUT / 8-bit CLUT | 360 / 270 |
  | 16-bit / 32-bit / DXT1 | 89 / 49 / 43 |
  | 8-bit CLUT, not swizzled | 152 |
  | 8-bit CLUT seen from far (4 texels per pixel), no mipmaps / with mipmaps | 23 / 510 |

- **Don't rebind textures needlessly.** Every bind flushes the texture cache and costs ≈ 6.5–7 µs, however you write it. Sort draws by texture.
- **Switch palettes for free:** keep up to 32 sixteen-colour palettes on chip and pick one with the CLUT CSA field (0.007 µs), instead of reloading a palette (0.7–1.3 µs).
- **Mipmaps cost 46% on close-up big textures,** because binding more than one level halves the texture cache for each level. Bind one level for near objects that are fill-bound. Trilinear filtering is free.
- **Set one global LOD bias from the projection: bias = 5.68 − log2(f_px),** with f_px = (screen height / 2) /
  tan(fovy / 2), which is −2.2 at fovy 60. The GE picks the automatic level as log2(depth × texel density) − 5.68 + bias,
  whatever the screen shows, so with bias 0 every texture is ~2.2 levels blurrier than 1 texel per pixel. An even sharper
  bias cost 2–6% of GE time; level 0 everywhere cost 11–39%. PPSSPP picks the level differently and hides the blur.
  Measured with ASSETBENCH, our asset-pipeline benchmark (not public yet); see the
  [report](docs/REPORT.md#mipmaps-on-hardware-which-level-the-ge-picks-m).
- **Fog costs ~40% on textured fill-heavy surfaces** (free without a texture); blending, the depth test, the alpha test and the stencil test were free.
- **Always flush after changing a texture.** Skipping TFLUSH draws the previous texture's cached texels (every pixel was wrong in our check).
- **Open as few files as possible.** One archive and one open handle beat many small files.
  Read in 64–256 KB blocks into 64-byte-aligned buffers.
- **Async reads only overlap with your work if the I/O priority is raised** above the working thread.
- **Use the memory beyond the heap.** Without kernel code a program gets 4 MB of volatile memory
  (`sceKernelVolatileMemTryLock`, at 0x08400000, as fast as the heap), ~1.2 MB of VRAM above a 16-bit double buffer
  and 16 KB of scratchpad (46 ns uncached latency against 170 ns for RAM). Treat the volatile block as a cache: give it
  back on the power callback's POWER switch bit and before every system dialog, and expect it empty afterwards.
  The `pspmem` library in [memmap/lib](memmap/lib/) does all of that; it is being published in
  [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools).
- **Never allocate in partition 5.** Even a user-mode alloc + free there leaves every `sceUtility*` dialog in INIT until
  the program exits. Use the volatile lock.
- **Set the heap reserve with `PSP_HEAP_THRESHOLD_SIZE_KB`.** In modern pspsdk any negative `PSP_HEAP_SIZE_KB` means
  "all but the threshold", and the threshold defaults to 512 KB. `PSP_HEAP_SIZE_KB(-4096)` +
  `PSP_HEAP_THRESHOLD_SIZE_KB(4096)` left exactly 4 MiB for thread stacks and file buffers.
- **ARK's extra memory gives a 51 MiB user partition** ("Use Extra Memory" at MAX, `MEMSIZE=1` in PARAM.SFO; 24 MiB
  without it). It is the player's setting: check `sceKernelTotalMemSize` and run with 24 MiB too.
- **Copies:** VFPU copies win below 16 KB and `sceDmacMemcpy` wins from 64 KB.
  Never read VRAM through the uncached pointer (35–45 MB/s).
- **CPU access to VRAM while the GE draws slows the GE 4–10×.**
- **The Media Engine does not snoop caches.** Invalidate before reading what the other core wrote (otherwise 1024 of
  1024 words were stale), write back or store uncached, and never let both cores write the same 64-byte line (64 of 64
  words lost). Hand work over by spinning on uncached words: 0.35 µs round trip. A main CPU that sleeps with
  `sceKernelDelayThread` between polls waits ~220 µs, whatever delay it asks for.
- **Don't rely on the Media Engine's eDRAM.** With the same steps it read back in some ME starts and not in others;
  where the ME's own code sits decides it (MEBENCH builds 11–21). If you use it, test it at start-up with a 4 KB fill
  and check, and fall back to main RAM below 0x09000000 ([report §7](docs/REPORT.md#7-mebench-the-media-engine-m)).
- **ARK's "443" is 454 MHz.** Both CPUs ran at 454 MHz while `scePowerGetCpuClockFrequencyInt` said 333, which is
  why everything is ×1.37 (454/331) at "443". A fixed ARK clock also makes `scePowerSetClockFrequency` return 0 and
  change nothing. Our PSP-3008 computed without a single error at 222, 333 and 454 MHz (POWERBENCH), but one console
  is not every console: test your whole program at the clock you ship for.

### Compression: what to keep compressed, and how (CMPBENCH)

Measured on a PSP-1000 and a PSP-3008 (they agree within 1%); every number links to the line of the log the PSP wrote.
All ten data types together, 2.5 MB; MB/s of decompressed output, cold cache:

| codec (decoder) | decode MB/s | size of the mix | decoder RAM | evidence (PSP-1000 b5, PSP-3008 b5) |
|---|---|---|---|---|
| `memcpy` (libc), for scale | 101.6 | 100 % | 0 | [psp1000_b5 L190](results/cmpbench/cmpbench_log_psp1000_b5.txt#L190), [psp3008_b5 L190](results/cmpbench/cmpbench_log_psp3008_b5.txt#L190) |
| **LZ4HC 9, liblz4 `LZ4_decompress_safe`** | **29.0** | **57.9 %** | **0** | [psp1000_b5 L195](results/cmpbench/cmpbench_log_psp1000_b5.txt#L195), [psp3008_b5 L195](results/cmpbench/cmpbench_log_psp3008_b5.txt#L195) |
| LZ4HC 9, ARK `LZ4_decompress_fast` (kernel call) | 31.5 | 57.9 % | 0 | [psp1000_b5 L206](results/cmpbench/cmpbench_log_psp1000_b5.txt#L206), [psp3008_b5 L206](results/cmpbench/cmpbench_log_psp3008_b5.txt#L206) |
| LZ4 fast, liblz4 | 26.5 | 67.1 % | 0 | [psp1000_b5 L194](results/cmpbench/cmpbench_log_psp1000_b5.txt#L194), [psp3008_b5 L194](results/cmpbench/cmpbench_log_psp3008_b5.txt#L194) |
| delta filter + LZ4HC | 19.2 | 50.4 % | 0 | [psp1000_b5 L198](results/cmpbench/cmpbench_log_psp1000_b5.txt#L198), [psp3008_b5 L198](results/cmpbench/cmpbench_log_psp3008_b5.txt#L198) |
| deflate 9, zlib inflate | 12.8 | 49.4 % | 7 KB + 32 KB window | [psp1000_b5 L203](results/cmpbench/cmpbench_log_psp1000_b5.txt#L203), [psp3008_b5 L203](results/cmpbench/cmpbench_log_psp3008_b5.txt#L203) |
| deflate 9, firmware `sceKernelDeflateDecompress` | 10.3 | 49.4 % | - | [psp1000_b5 L205](results/cmpbench/cmpbench_log_psp1000_b5.txt#L205), [psp3008_b5 L205](results/cmpbench/cmpbench_log_psp3008_b5.txt#L205) |
| zstd 19, window 64 KB | 6.6 | 45.1 % | 94 KB | [psp1000_b5 L200](results/cmpbench/cmpbench_log_psp1000_b5.txt#L200), [psp3008_b5 L200](results/cmpbench/cmpbench_log_psp3008_b5.txt#L200) |
| LZMA2 6, dictionary 256 KB | 2.05 | 39.5 % | 320 KB | [psp1000_b5 L204](results/cmpbench/cmpbench_log_psp1000_b5.txt#L204), [psp3008_b5 L204](results/cmpbench/cmpbench_log_psp3008_b5.txt#L204) |

How much raw data fits in the memory a program typically has left, kept compressed:

| codec | size of the mix | raw data in **7.5 MiB** (PSP-1000) | raw data in **23.4 MiB** (PSP-3008) | decode MB/s |
|---|---|---|---|---|
| none | 100 % | 7.5 MiB | 23.4 MiB | (`memcpy` 102) |
| LZ4HC | 57.9 % | **12.9 MiB** | **40.5 MiB** | 29 |
| delta + LZ4HC | 50.4 % | 14.8 MiB | 46.5 MiB | 19 |
| zstd 19 | 45.1 % | 16.5 MiB | 51.9 MiB | 6.6 |
| LZMA2 | 39.5 % | 18.9 MiB | 59.3 MiB | 2.0 |

Free memory: what MEBENCH found free with its own 16 MiB heap in place: 7638 KB on the PSP-1000
([mebench_log_psp1000_b11 L6](results/mebench/mebench_log_psp1000_b11.txt#L6)) and 24008 KB on the PSP-3008 ([mebench_log_psp3008_b13 L6](results/mebench/mebench_log_psp3008_b13.txt#L6)); the whole user
partition is 24 MiB / 51 MiB with ARK's extra memory ([memmap_log_psp1000_b4 L3](results/memmap/memmap_log_psp1000_b4.txt#L3), [memmap_log_psp3008_b1 L3](results/memmap/memmap_log_psp3008_b1.txt#L3)).
Capacity = free / size [I]. The sizes are the average of the ten synthetic data types; per type it ranges from 25 %
(level records: x4) to 100 % (audio: x1). Subtract the decompressed-block cache (256 KB in T2) and the decode buffers.

Loading from the Memory Stick, and splitting the work with the Media Engine:

| load 2.5 MB from the Memory Stick | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| raw file | 15.5 MB/s (169 ms) | 14.8 MB/s | [psp1000_b5 L334](results/cmpbench/cmpbench_log_psp1000_b5.txt#L334), [psp3008_b5 L331](results/cmpbench/cmpbench_log_psp3008_b5.txt#L331) |
| LZ4HC, read the file, then decode | 13.4 MB/s (196 ms): **slower than raw** | 13.1 | [psp1000_b5 L335](results/cmpbench/cmpbench_log_psp1000_b5.txt#L335), [psp3008_b5 L332](results/cmpbench/cmpbench_log_psp3008_b5.txt#L332) |
| **LZ4HC, async reads overlapped with decoding** | **19.5 MB/s (134 ms): +26 %** | **18.9** | [psp1000_b5 L336](results/cmpbench/cmpbench_log_psp1000_b5.txt#L336), [psp3008_b5 L333](results/cmpbench/cmpbench_log_psp3008_b5.txt#L333) |
| zstd 19, overlapped | 6.4 MB/s (409 ms) | 6.4 | [psp1000_b5 L338](results/cmpbench/cmpbench_log_psp1000_b5.txt#L338), [psp3008_b5 L335](results/cmpbench/cmpbench_log_psp3008_b5.txt#L335) |

| LZ4 decode of 40 x 64 KB blocks | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| CPU alone | 30.2 MB/s | 30.2 MB/s | [psp1000_b5 L297](results/cmpbench/cmpbench_log_psp1000_b5.txt#L297), [psp3008_b5 L297](results/cmpbench/cmpbench_log_psp3008_b5.txt#L297) |
| Media Engine alone | 29.9 MB/s | 29.9 MB/s | [psp1000_b5 L321](results/cmpbench/cmpbench_log_psp1000_b5.txt#L321), [psp3008_b5 L321](results/cmpbench/cmpbench_log_psp3008_b5.txt#L321) |
| **CPU + Media Engine, half each** | **58.4 MB/s (1.94x)** | **58.4 MB/s** | [psp1000_b5 L323](results/cmpbench/cmpbench_log_psp1000_b5.txt#L323), [psp3008_b5 L323](results/cmpbench/cmpbench_log_psp3008_b5.txt#L323) |
| CPU's memory-bound work slowed meanwhile | +2.9 % | +2.5 % | [psp1000_b5 L327](results/cmpbench/cmpbench_log_psp1000_b5.txt#L327), [psp3008_b5 L327](results/cmpbench/cmpbench_log_psp3008_b5.txt#L327) |
| Media Engine's window into main RAM | 0x08000000-0x08FFFFFF | same | [psp1000_b5 L318](results/cmpbench/cmpbench_log_psp1000_b5.txt#L318), [psp3008_b5 L318](results/cmpbench/cmpbench_log_psp3008_b5.txt#L318) |

- **Use LZ4 (LZ4HC 9 offline), decoded with liblz4.** zstd, deflate and LZMA save 15–32% more bytes but decode 2.3–14×
  slower; on this CPU zstd is even slower than the Memory Stick.
- **From the card, decode while the next blocks load** (asynchronous reads with the async priority raised above the
  loader). Reading first and decoding after is slower than reading the raw file.
- **In RAM, compress cold data in 4–16 KB blocks** (one miss costs 116–490 µs), keep a small cache of decompressed
  blocks for data used together, and give records under 1 KB a shared 32 KB dictionary (256-byte text: 88% → 39%).
- **Do not compress** audio (PCM and ADPCM stay at 91–100%), swizzled textures the GE reads directly, or anything you
  would decompress every frame.
- **The Media Engine decodes as fast as the CPU**, so it doubles the throughput at ~3% CPU cost, but only for buffers
  below 0x09000000: allocate them first. Everything above makes the Media Engine stop with a bus error.

Full tables, block sizes, dictionaries and cache effects: [cmpbench/RESULTS.md](cmpbench/RESULTS.md) and
[report §11](docs/REPORT.md#11-cmpbench-compression-m).

### Profiling: what a profiler can trust (PROFV2, PROFGE, PROFK)

Three benches test the parts of a PSP profiler against a known truth, on a PSP-1000 and a PSP-3008 at 333 MHz. The
profiler is SandstoneProfiler v2 in [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools)
([profiler v2](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/profiler_v2.md), [GE pass replay](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/gesamp.md#pass-replay)); the
[research notes](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/PROFILER_V2_RESEARCH.md) have every earlier run. PROFCAL, which calibrated the parts first,
is published as source only ([profcal/](profcal/)).

**PROFV2** runs the profiler on a synthetic game frame whose costs are known (build 5):

| check | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| C8 frame verdicts: CPU, GE, PRESENT; PACING vblank counts; IO frames | 270 / 270 / 270 of 270; 270 of 270; 9 of 9 | the same | psp1000 [L5-L13](results/profv2/psp1000_b5/profv2_log.txt#L5-L13), psp3008 [L5-L13](results/profv2/psp3008_b5/profv2_log.txt#L5-L13) |
| C9 allocation counters (20 allocs, 19 frees, 7,360 B per frame) | exact in 270 of 270 frames | the same | psp1000 [L14](results/profv2/psp1000_b5/profv2_log.txt#L14), psp3008 [L14](results/profv2/psp3008_b5/profv2_log.txt#L14) |
| C10 Memory Stick counters (3 calls, 131,072 B) | exact in 27 of 27 read frames | the same | psp1000 [L15](results/profv2/psp1000_b5/profv2_log.txt#L15), psp3008 [L15](results/profv2/psp3008_b5/profv2_log.txt#L15) |
| **C12 the profiler's own cost**, interleaved A/B of the CPU scenario | **+289 µs**, its estimate 237–432: PASS | **+286 µs**, 237–470: PASS | psp1000 [L17](results/profv2/psp1000_b5/profv2_log.txt#L17), psp3008 [L17](results/profv2/psp3008_b5/profv2_log.txt#L17) |
| THREADS: sampled shares against the threads' run clocks, after the wake correction | main, worker within 0.5 points (idle 0.57) | all within 0.5 points | research notes, sections 11k and 11m |

**PROFV2 builds 6–8** add the hardware counters per frame and per zone (the CPU counter block read from user mode
through a window opened in kernel mode) and the profiler's capture version 3 (CPU/GE overlap, GE cause breakdown,
scene captures, a crash-safe log):

| check | PSP-1000 (build 7) | PSP-3008 (builds 7, 8) | evidence |
|---|---|---|---|
| H1 counter identity per frame and per zone (loads, D-miss, uncached, I-miss, writebacks) | ×1.0003–1.0086 | ×1.0003–1.0087 | [psp1000_b7](results/profv2/psp1000_b7/profv2_log.txt), [psp3008_b7](results/profv2/psp3008_b7/profv2_log.txt) |
| H2 memory-stall share: ALU zone / pointer-chase zone | 1.04 / 91.36 % | 1.00 / 91.37 %; 0.70 / 91.35 % | the same |
| H3 cost of the per-zone counters, 400 zones | +550 µs, estimate 568 | +551, 568–572; +547, 562 | the same |
| H4 counter enable cleared on purpose; H5 window closed at exit | 1 re-enable; read-back 0 | the same, X and HOME | the same |
| G1 GE cause breakdown: half the sprites; 1-pixel scissor | — | 49.8 % saved; fill share 98.8 % | [psp3008_b8](results/profv2/psp3008_b8/profv2_log.txt) |
| P1 / P2 real CPU/GE pipeline: frame, overlap | — | GE-bound 19.80 / 14.46 ms; CPU-bound 20.42 / 13.87 ms | the same |

**PROFGE** times each render pass by replaying the frame's own display lists up to each pass marker, and the vertex
side again under a 1×1 scissor (build 6, 9 test frames, 23 passes):

| check | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| G1 GE time per pass, replay against the pass baked and timed alone | every pass within 0.66 points of frame time | within 0.74 | psp1000 [L31-L53](results/profge/psp1000_b6/profge_log.txt#L31-L53), psp3008 [L31-L53](results/profge/psp3008_b6/profge_log.txt#L31-L53) |
| the same passes timed with `sceGuSignal` callbacks | off by up to 57 points | up to 57 | the same lines |
| G2 vertex side under a 1×1 scissor, against the baked pass and GEBENCH's vertex rate | 23 of 23 PASS (×0.997–1.05 of GEBENCH) | 23 of 23 PASS | psp1000 [L54-L76](results/profge/psp1000_b6/profge_log.txt#L54-L76), psp3008 [L54-L76](results/profge/psp3008_b6/profge_log.txt#L54-L76) |
| G3 safety: 1000 replays; image, GE context and patched words unchanged | 1000 of 1000 | 1000 of 1000 | psp1000 [L77](results/profge/psp1000_b6/profge_log.txt#L77), psp3008 [L77](results/profge/psp3008_b6/profge_log.txt#L77) |
| G5 the old way: replaying a list where it was just patched | one layout fails (frame list on a 64-byte boundary: the replays drew nothing, 31 points off) | the same | psp1000 [L83](results/profge/psp1000_b6/profge_log.txt#L83), psp3008 [L83](results/profge/psp3008_b6/profge_log.txt#L83) |

**PROFK** reads what the profiler could get from kernel mode (PROFK1 build 2, PROFK2A build 1):

| check | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| enable register 0xBC400000: found / written back at the end | 0 / 0 (rc 0) | 0 / 0 (rc 0) | psp1000 [L32](results/profk/psp1000_b2/profk1_log.txt#L32), psp3008 [L32](results/profk/psp3008_b2/profk1_log.txt#L32), psp1000 [L137](results/profk/psp1000_b2/profk1_log.txt#L137), psp3008 [L137](results/profk/psp3008_b2/profk1_log.txt#L137) |
| one read of the 20 counters through `kuKernelCall` | 128 µs (median of 21) | 128 µs | psp1000 [L34](results/profk/psp1000_b2/profk1_log.txt#L34), psp3008 [L34](results/profk/psp3008_b2/profk1_log.txt#L34) |
| 9 workloads: their own counter, pspsdk order, against the expected count | ×1.0000–1.0085 | ×1.0000–1.0083 | psp1000 [L125-L134](results/profk/psp1000_b2/profk1_log.txt#L125-L134), psp3008 [L125-L134](results/profk/psp3008_b2/profk1_log.txt#L125-L134) |
| PROFK2A: the interrupted spin loop's PC in word 14 of the saved thread context | 63 and 64 of 64 samples | 64 and 64 of 64 | psp1000 [L11-L21](results/profk/psp1000_b1/profk2a_log.txt#L11-L21), psp3008 [L11-L21](results/profk/psp3008_b1/profk2a_log.txt#L11-L21) |

- **Time render passes by replaying the frame's display lists, not with `sceGuSignal`.** A SIGNAL fires when the GE's
  command reader fetches it, ahead of the drawing: on a fill-bound pass the signal times were 44 points of the frame
  short and on the next pass 46 points long. A replay up to each marker matched every pass within 1 point. Replay
  **copies** of the lists: replaying a list at the address where it was just patched ran nothing at one list position
  on both models.
- **Correct the sampler for thread wakes.** A VTimer sample tends to fire at the wake of a thread sleeping in
  `sceKernelDelayThread`, before that thread runs, so raw samples under-count it by 1.3–1.7 points. Giving an idle
  sample up to 100 µs before a registered thread's wake to that thread brought every share within 0.6 points.
- **Count only on-CPU samples in a profiler's self-cost.** About 13 of the 33 samples per frame land while the main
  thread waits for the GE or the vblank; they cost idle time, not frame time. Counted that way, the estimate held
  on both models (C12).
- **pspsdk's names for the 0xBC400000 counters are right** (PSPTEK's order, shifted by one, is not): 11 cached loads,
  12 cached stores, 14 D-cache misses, 13 I-cache misses, 15 writebacks, 9/10 uncached loads/stores, 17/18 FPU/VFPU
  instructions; 1 and 2 count cycles, and 2 stops while the CPU sleeps. A power cycle clears the enable bit.
- **Write every FPU register before a new thread uses it** (or clear the trap enables in FCR31). A thread starts
  with its FPU registers set to the signalling NaN 0x7F800001 and the invalid, divide-by-zero and overflow traps on;
  PROFK1 build 1 added 0 to registers it had never written and powered a PSP-1000 off.
- **A kernel timer handler finds the interrupted PC** in word 14 of the context that CP0 control register 14 points
  to (one context per thread; `mfc0 $14` gives the same value). The kernel PC sampler built on it (K2b) is not built.

#### PROFK safety (kernel mode)

PROFK1 and PROFK2A are the only programs in the archive that always run kernel code. Read this before you start them:

- **Kernel mode, through ARK.** Both call their kernel functions through ARK's kubridge (`kuKernelCall`), so they need
  ARK (custom firmware). PROFK2A also loads its own kernel module, `profk2a.prx`, which must stay next to its EBOOT.
- **PROFK1 writes one hardware register: the enable bit of 0xBC400000.** It reads the original value first, writes 1,
  and writes the original back at the end and on HOME → exit. It reads the 20 counter words 0xBC400000–0xBC40004C and
  **never accesses 0xBC400050**. No counter is written or cleared.
- **PROFK2A is read-only.** Its timer handler reads CP0 EPC, Status and Cause, CP0 control register 14 and two bounded
  windows of kernel RAM, and writes only into its own buffers. It writes no hardware register.
- Neither touches flash, NAND, IdStorage, the IPL, syscon, the PLL, the clock dividers or the GE.
- **PROFV2 (build 8) calls the kernel through kubridge too, but only to open and close the CPU counter window.**
  - At start it reads the bus register 0xBC000030. Only if that reads 0 does it set bits 8–9, with interrupts off.
    It also sets the counter enable bit.
  - The counters are then read in user mode at 0x5C400000–0x5C40004C. It never writes through the window and never
    accesses 0x…50.
  - At exit and on HOME → exit it writes both registers back. It closes the window before a suspend.
  - The firmware also clears the window at the next boot.
  - Every build checks the program's machine code for exactly these accesses (`profv2/tools/hwcheck.py`).
- **Tested on a PSP-1000 and a PSP-3008, both on firmware 6.61 with ARK.** Other models and firmwares are not tested.
- **Start each one after a full reboot** (power off and on, not sleep), with ARK's CPU clock on Auto or 333 and Wi-Fi
  off, and touch nothing until "Done". If the screen freezes, hold the POWER switch for 10 s.
- Every kernel access is listed in [profk/README.md](profk/README.md#safety-every-kernel-mode-access).

Full tables: [report §12](docs/REPORT.md#12-profiling-profv2-profge-profk-m).

The full explanation, with every table, is in the **[report](docs/REPORT.md)**.
More practical notes (GE timing, memory, Memory Stick, overclock, ARK traps, emulator pitfalls, how to benchmark) are in
**[docs/OBSERVATIONS.md](docs/OBSERVATIONS.md)**.

## Things we found along the way

1. **`sceGeDrawSync(1)` never reports "stalling" for programs built with pspsdk.**
   The firmware compares the stall address in two different address forms.
   Fixed with three linker wraps; see [gebench/stallfix.c](gebench/stallfix.c).
2. **There is no hardware counter for GPU (GE) load.** We checked the SDK profiler, SN ProDG Tuner and uOFW.
   Polling the GE driver state (`sceGeDrawSync(1)`) is exact when the GE is the bottleneck, but reads 0%
   when the CPU feeds it draw by draw. Replaying the frame's own display lists once is accurate to within 1 point
   in every case ([report §4.1](docs/REPORT.md#41-when-polling-is-wrong-and-what-works-instead-gesampv-m)).
   A SIGNAL interrupt fires when the GE *fetches* it, up to 1.3 ms before the draws before it finish.
3. **Under ARK, a game cannot change the CPU clock.** The default setting locks it at 333 MHz,
   and the clock getters keep reporting 333 even when overclocked. Measure the real clock with a timed loop:
   ARK's "443" profile really runs at 454 MHz, and its fixed "133" at a PLL of 189 MHz with the CPU at 131.
4. **Under ARK, a program launched from the XMB has no current directory for the kernel.**
   Relative paths fail with `0x8002032C`. Call `sceIoChdir` on your EBOOT folder first.
5. **The PPSSPP emulator cannot be used for timing.** It gave a flat 16.48 M/s for every GE test,
   and it silently ignores bad memory accesses that crash a real PSP.
6. **The Media Engine runs at the PLL clock, not at the main CPU's clock.** With the CPU divided to 164 MHz
   (333/166/166) it stayed at 331 MHz. Sony's slides only say "1-333MHz"
   ([report §7](docs/REPORT.md#7-mebench-the-media-engine-m)).
7. **A user-mode allocation in partition 5 hangs every system dialog**, even when the block is freed at once: the dialog
   stays in INIT until the program exits. Found by bisection against the unchanged pspsdk sample
   ([report §9](docs/REPORT.md#9-memmap-the-memory-map-m)).
8. **The GE's automatic mip level ignores the screen.** It follows depth and the triangle's texel density, so with bias 0
   every texture is ~2.2 levels blurrier than 1:1 in a usual perspective; PPSSPP picks the level differently and shows
   it sharp.
9. **The Media Engine sees only the first 16 MB of main RAM** (0x08000000–0x08FFFFFF, on the PSP-1000 and the
   PSP-3008). A buffer above it stops the Media Engine with a data bus error that is reported late, at a later
   instruction, so it first looked like a problem with unaligned stores
   ([report §11](docs/REPORT.md#11-cmpbench-compression-m)).
10. **A new thread's FPU registers hold signalling NaNs, with FPU traps on.** Reading one before writing it raises an
    invalid-operation trap: PROFK1 build 1 powered a PSP-1000 off that way. Build 2 writes every register first and
    ran clean on both models ([report §12](docs/REPORT.md#12-profiling-profv2-profge-profk-m)).
11. **Replaying a GE list where it was just patched can draw nothing.** With the frame list on a 64-byte boundary
    every pass replay came back empty; replays of copies were right at every position (PROFGE).
12. **A timer sample lands on the wake of a sleeping thread** more often than chance (243 of 600 wakes on the PSP-1000,
    204 of 610 on the PSP-3008), before that thread runs. Profilers must correct for it (PROFV2).

## Running the benchmarks

1. Unzip the release archive to the Memory Stick root, then launch **GEBENCH**, **MSBENCH**, **MEMBENCH**, **GESAMPV**,
   **MEBENCH**, **POWERBENCH**, **MEMMAP**, **CMPBENCH**, **PROFV2**, **PROFGE**, **PROFK1** or **PROFK2A** from the XMB.
   For MEBENCH, read its [safety notes](mebench/README.md#safety-read-this-before-running-it) first; for PROFK1 and
   PROFK2A, the [PROFK safety note](#profk-safety-kernel-mode).
2. Wait until the results appear, without pressing anything. Each benchmark explains its own buttons on screen
   and in its README.
3. Press **SELECT** on a results screen to save a screenshot (`shotNNN.bmp`) next to the program.
   Results are also appended to a text log in the same folder.

| Program | Takes | Details |
|---|---|---|
| GEBENCH | ~2.5 min (main table), ~1 min (cost model), ~10 s (load meter check) | [gebench/README.md](gebench/README.md) |
| MSBENCH | ~2 min per run (the first run also creates a 32 MiB file and 384 small ones; TRIANGLE twice deletes them) | [msbench/README.md](msbench/README.md) |
| MEMBENCH | 2–4 min | [membench/README.md](membench/README.md) |
| GESAMPV | ~15 s | [gesampv/README.md](gesampv/README.md) |
| MEBENCH | ~1 min per clock; the Media Engine part runs only with an empty `me_on.txt` next to the EBOOT; power the PSP off afterwards; keep the battery above 50% | [mebench/README.md](mebench/README.md) |
| POWERBENCH | ~13 min per clock (four 180 s phases); hold TRIANGLE at launch for the 15-min stress run | [powerbench/README.md](powerbench/README.md) |
| MEMMAP | ~15 s, then the results pages; the sleep and dialog tests on page 8 are by hand | [memmap/README.md](memmap/README.md) |
| CMPBENCH | ~6 min (the first run also writes 5 MB to `data/`; TRIANGLE twice deletes it); the Media Engine and firmware rows run only with an empty `me_on.txt` / `sys_on.txt` next to the EBOOT; battery above 40% or AC | [cmpbench/README.md](cmpbench/README.md) |
| PROFV2 | ~2.5 min; ARK needed (kernel calls to open the counter window, [safety](#profk-safety-kernel-mode)); do not sleep the PSP; the captures `profNNN.spr` are read on the PC with SandstonePSPTools' `tools/sprof2.py` | [profv2/README.md](profv2/README.md) |
| PROFGE | ~1.5–2 min (all three test groups); L / R switch the four pages | [profge/README.md](profge/README.md) |
| PROFK1 / PROFK2A | ~30 s / ~5 s; **kernel mode**: each after a full reboot, then touch nothing until "Done" ([safety](#profk-safety-kernel-mode)) | [profk/README.md](profk/README.md) |

**Building from source:** install [pspdev](https://github.com/pspdev/pspdev), then run `make` in a benchmark folder.
CMPBENCH also needs the zstd 1.5.7 sources (`ZSTD_SRC=... cmpbench/tools/build_zstd.sh`).
PROFK1 and PROFK2A come from [profk/](profk/) (`profk/build.sh`; PROFK2A ships with its `profk2a.prx`).
`./build_release.sh 1.6` builds all twelve and packs the release archive. `./build_release.sh 1.6 dist/PSPBench-1.5.zip dist/prebuilt_1.6`
takes the eleven unchanged programs of 1.5 from that archive and PROFV2 build 8 from a folder holding the binary
that ran on the PSP-3008, after checking its MD5. Every 1.6 program also rebuilds from this source bit for bit.

## How we measured

- Only numbers from the real PSP count. The emulator is used only to check that a program starts.
- GPU tests bake their draw commands once and time them until the GE reports it has finished.
  A coverage check reads the frame back to confirm that the triangles really were drawn.
- Every test runs several times; the tables show the best and the median.
- The real CPU clock is checked with a fixed timing loop, because the firmware's clock getters lie under ARK overclocking.
- Eight programs run in user mode only. MEBENCH takes over the Media Engine through ARK's kubridge; CMPBENCH does the
  same with MEBENCH's first-phase writes, and calls two firmware decompressors through ARK, only when its flag files are
  present. PROFK1 and PROFK2A always run kernel code through ARK: PROFK1 writes only the enable bit of 0xBC400000 and
  restores it, PROFK2A only reads. All four write only the registers listed in their READMEs and never touch flash,
  NAND, IdStorage or syscon.
- Test console:
  - PSP-3008, TA-095v2, firmware 6.61 with ARK.
  - PSP-1000, TA-081v2, firmware 6.61 with ARK-5 (GEBENCH, MEMBENCH, MEMMAP, MSBENCH, MEBENCH, CMPBENCH, PROFV2, PROFGE,
    PROFK; [report §10](docs/REPORT.md#10-psp-1000-vs-psp-3008-m)).
  - Memory Stick: KIOXIA 64 GB microSDXC (UHS-I U1) in a microSD → Memory Stick PRO Duo adapter.

## Related

- [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools): crash catcher and frame profiler for PSP homebrew.
  The GE-load sampler from GEBENCH is being added to its profiler, and MEMMAP's `pspmem` library to its memory tools.
  Its profiler v2 (`sprof2`) and gesamp's pass replay are the code PROFV2 and PROFGE validate.
- [psp-developer notes](https://github.com/SandstoneDev/psp-developer): practical notes for PSP homebrew development.

## License

MIT, see [LICENSE](LICENSE). Not affiliated with Sony Interactive Entertainment.
