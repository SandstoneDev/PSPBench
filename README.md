# PSPBench

**English** · [Русский](README.ru.md)

Benchmarks for the Sony PSP, measured on a real console: how fast the graphics chip draws, how fast
the Memory Stick reads, how fast memory copies, how the second CPU, the Media Engine, behaves, whether the
console computes correctly at each clock, and how much memory a program can really get.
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
<td align="center"><a href="memmap/"><img src="docs/images/memmap_icon.png" width="144" alt="MEMMAP"></a><br><b>MEMMAP</b><br>Memory map:<br>every byte beyond the heap</td>
</tr>
</table>

**Download:** [latest release](https://github.com/SandstoneDev/PSPBench/releases/latest).
It is one archive. Unzip it to the root of the Memory Stick, and the seven programs appear in the XMB under *Game*.
MEBENCH uses kernel mode and needs one extra file to touch the Media Engine: read its [safety notes](mebench/README.md#safety-read-this-before-running-it) first.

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

## Screenshots from the PSP

Taken by the programs themselves on the PSP-3008 (SELECT button), not by a camera. Click a picture to open it full size.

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
- **ARK's "443" is 454 MHz.** Both CPUs ran at 454 MHz while `scePowerGetCpuClockFrequencyInt` said 333, which is
  why everything is ×1.37 (454/331) at "443". A fixed ARK clock also makes `scePowerSetClockFrequency` return 0 and
  change nothing. Our PSP-3008 computed without a single error at 222, 333 and 454 MHz (POWERBENCH), but one console
  is not every console: test your whole program at the clock you ship for.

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

## Running the benchmarks

1. Unzip the release archive to the Memory Stick root, then launch **GEBENCH**, **MSBENCH**, **MEMBENCH**, **GESAMPV**,
   **MEBENCH**, **POWERBENCH** or **MEMMAP** from the XMB. For MEBENCH, read its [safety notes](mebench/README.md#safety-read-this-before-running-it) first.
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
| MEBENCH | ~1 min per clock; the Media Engine part runs only with an empty `me_on.txt` next to the EBOOT; power the PSP off afterwards | [mebench/README.md](mebench/README.md) |
| POWERBENCH | ~13 min per clock (four 180 s phases); hold TRIANGLE at launch for the 15-min stress run | [powerbench/README.md](powerbench/README.md) |
| MEMMAP | ~15 s, then the results pages; the sleep and dialog tests on page 8 are by hand | [memmap/README.md](memmap/README.md) |

**Building from source:** install [pspdev](https://github.com/pspdev/pspdev), then run `make` in a benchmark folder.
`./build_release.sh 1.4` builds all seven and packs the release archive; `./build_release.sh 1.4 dist/PSPBench-1.3.zip`
takes the six programs of 1.3 unchanged from that archive and builds only MEMMAP.

## How we measured

- Only numbers from the real PSP count. The emulator is used only to check that a program starts.
- GPU tests bake their draw commands once and time them until the GE reports it has finished.
  A coverage check reads the frame back to confirm that the triangles really were drawn.
- Every test runs several times; the tables show the best and the median.
- The real CPU clock is checked with a fixed timing loop, because the firmware's clock getters lie under ARK overclocking.
- Six programs run in user mode only. MEBENCH takes over the Media Engine through ARK's kubridge. It writes only the
  registers listed in its README and never touches flash, NAND, IdStorage or syscon.
- Test console:
  - PSP-3008, TA-095v2, firmware 6.61 with ARK.
  - Memory Stick: KIOXIA 64 GB microSDXC (UHS-I U1) in a microSD → Memory Stick PRO Duo adapter.

## Related

- [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools): crash catcher and frame profiler for PSP homebrew.
  The GE-load sampler from GEBENCH is being added to its profiler, and MEMMAP's `pspmem` library to its memory tools.
- [psp-developer notes](https://github.com/SandstoneDev/psp-developer): practical notes for PSP homebrew development.

## License

MIT, see [LICENSE](LICENSE). Not affiliated with Sony Interactive Entertainment.
