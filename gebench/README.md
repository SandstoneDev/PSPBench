# GEBENCH: how fast the PSP Graphics Engine really is

GEBENCH is a standalone PSP program (an EBOOT) that measures the PSP's Graphics Engine (GE) on real hardware:

1. **Throughput table.** How many triangles per second the GE draws, in 21 tests that change one thing at a time:
   vertex size, triangle size, texture, lighting, depth buffer, indexed drawing, and where vertices and textures live.
   It checks Sony's figures: "T&L max 33M polygons/s" (PlayStation Meeting 2003) and
   "Geometry 35M / Rendering Setup 35M Polygons/sec @166MHz" (Hot Chips 16, 2004).
2. **GE-load sampler validation.** A way to measure how busy the GE is, from user mode, checked against exact timings.
3. **GE cost model.** What each GE feature costs: draw calls, lights, skinning, morphing, state changes, Bezier patches.
4. **Big scenes.** Fill rate with textures far bigger than the texture cache: texel formats, swizzling, mipmaps,
   minification, texture switching, blending, depth, fog, and a GTA-like frame.
5. **Screenshots.** SELECT saves the screen as a BMP file, so results can be shared without photos.

**Only numbers from a real PSP count.** In the PPSSPP emulator the program runs, but every GE time comes from the
emulator's model (it shows about 16.48 M triangles/s for every test). Hardware results are in
[../results/gebench/](../results/gebench/).

## Build

Install [pspdev](https://github.com/pspdev/pspdev), put its `bin` folder on your `PATH`, then run `make` in this folder.
The result is `EBOOT.PBP`.

Three smoke-test builds run a suite at boot without any button press, for checking in an emulator:

```sh
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_VALIDATE   # sampler validation, then a screenshot
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_COST       # GE cost model
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_BIG        # big scenes, then a screenshot
```

## Run on a PSP

1. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/GEBENCH/` on the Memory Stick.
2. If your custom firmware has a CPU overclock turned on, turn it **off** for the first run (stock clocks are 333/166 MHz).
3. Launch **GEBENCH - GE triangle throughput** from the XMB and do not press anything.
   The main table fills one row at a time (about 2.5 minutes). After each test, the picture that test drew stays
   on screen for half a second.
4. When the fourth line says `done`, the button help appears at the bottom.
5. Results are appended to `gebench_log.txt` next to the EBOOT. Every run adds its own block, so the file keeps
   all your runs.

### Buttons

Hold one of these while the program starts, until the first screen appears:

| Hold at boot | What happens |
|---|---|
| nothing | Main throughput table (~2.5 min) |
| **R** | Keep clocks: the program never changes the CPU/bus clock. For overclock runs; the third line shows `KEEP-CLK` |
| **L** | Sampler validation only (~10 s) |
| **DOWN** | GE cost model only (~1 min) |
| **UP** | Big scenes only (~1 min) |

On a results screen:

| Button | What happens |
|---|---|
| **START** | Run the main table again |
| **SQUARE** | Show test B's picture; SQUARE again goes back (SELECT there saves the picture) |
| **TRIANGLE** | Run the sampler validation |
| **DOWN** | Run the GE cost model |
| **UP** | Run the big scenes |
| **CIRCLE** | Back to the main table |
| **SELECT** | Save a screenshot, `shotNNN.bmp` (480×272, 24-bit), next to the EBOOT |
| **HOME** | Quit |

Screenshots are numbered after the highest existing `shotNNN.bmp` in the folder. An existing file is never overwritten.

### What a good run looks like

- The third line shows `face=CCW` or `face=CW`, with a non-zero `cov` for one of the two windings.
  `PROBE BLIND` means the coverage check could not read the frame (see "Coverage" below); keep the log anyway.
- Row **A** has `cov` = 0.0, because every triangle was culled.
- Row **B** has `cov` ≈ 23.5, because its 240×128 px rectangle was really drawn.
- Row **B** is green when its best result reaches 33.00 M triangles/s, and yellow below that.

### Overclock run (optional, after a stock run)

Two traps with ARK and a CPU overclock (measured on a PSP-3008):

- Under an ARK PLL overclock, `scePowerGetCpuClockFrequencyInt` keeps reporting 333/166, so the `clk` column is wrong.
  The honest indicator is `cpu loop N us` on the fourth line (`cpu_loop_us` in the log): a fixed CPU loop whose
  time scales as 1 / real clock. 443 MHz gives about 0.75× the stock value.
- Once the clock has been raised, a request for a lower clock is silently ignored. Do the stock run after a reboot
  with the overclock off, never both in one session.

Steps: set the CPU clock to 443 or 444 in ARK, launch GEBENCH **holding R**, and check first that `cpu loop` is about
0.75× the stock value. Then compare row B with the stock run. Row I means nothing in this mode.

## The main table

### How every test works

Every test draws a **carpet**: a grid of square cells starting 8 px from the top-left corner of the 480×272 screen.
Each cell is two triangles. One row of cells is one **triangle strip** (one draw call). With 2 px cells a strip is
120 cells = 240 triangles, and 64 strips make one **pass** of 15,360 triangles. Rows that would leave the screen wrap
back to the top.

- **Timing.** All draw commands of one pass are recorded once into a display list before timing starts.
  The timed part only calls that list again and again (781 passes ≈ 12 M triangles for 2 px cells) and waits until
  the GE reports that it has finished (`sceGuSync`). So the time is GE time, not the CPU building commands.
- **Counting.** Triangles = sum over strips of (vertices − 2). There are no degenerate triangles.
- **Runs.** Each test runs 3 times after one warm-up. The table shows the **best** and the **median**, in million
  triangles per second (Mtri/s).
- **Coverage.** After each test the CPU reads the frame back (every second pixel of every second line).
  `cov` is the % of the screen that is not the clear colour. It proves that the triangles were really drawn.

Unless a test says otherwise:

- vertices are **in VRAM**, and positions go through the GE's transform (identity matrices, orthographic projection);
- the render target is **16-bit (5650)**; there is **no depth test**, no blending, no fog, no dithering;
- **back-face culling is on**, with the front face set so that the triangles are visible;
- there is **no texture** and **no lighting**;
- clocks are **333 MHz CPU / 166 MHz bus** (Sony quotes the GE at 166 MHz).

### Words used below

| Term | Meaning |
|---|---|
| s16, u8, s8 | signed 16-bit, unsigned 8-bit, signed 8-bit integers |
| xyz, uv | vertex position, texture coordinates |
| bytes per vertex | how much memory the GE reads for each vertex |
| back-facing, culled | The GE decides whether a triangle faces the viewer from the order of its corners on screen (clockwise or counter-clockwise). With culling on, triangles that face away are dropped after their vertices are transformed and before any pixel is drawn. Test A sets the "front" winding to the opposite one, so every triangle faces away: the GE does all the vertex work and draws no pixel. |
| T8 texture | 8 bits per texel: an index into a 256-colour palette (CLUT) of 32-bit colours |
| swizzled | the texture is stored in blocks of 16 bytes × 8 lines, the layout the GE reads fastest. All textures of the main table are swizzled |
| texture cache | the GE's 8 KB texture cache. A 32×32 T8 texture (1 KB) fits in it; a 256×256 T8 texture (64 KB) does not |
| VRAM / main RAM | the 2 MB of video memory next to the GE, or the PSP's main memory, which the GE reads over the bus |
| SPP 10B | the 10-byte vertex of a real game engine (SP-P): u8 uv + 16-bit 5551 colour + s16 xyz |
| float 36B | float uv (8 B) + 32-bit 8888 colour (4 B) + float normal (12 B) + float xyz (12 B) |
| triangle size | cell size² / 2. A 2 px cell gives triangles of 2 px² |

### The tests

| ID | Vertex format (bytes per vertex) | Triangle size | Texture | What else is on or off | Vertices in |
|---|---|---|---|---|---|
| **A** | s16 xyz (6 B) | 2 px | none | every triangle back-facing, so culled: no pixels, pure geometry rate | VRAM |
| **B** | s16 xyz (6 B) | 2 px | none | **the main test**: visible triangles | VRAM |
| **B1** | s16 xyz (6 B) | 0.5 px | none | 1 px cells; many triangles cover no pixel | VRAM |
| **C** | u8 uv + s16 xyz (8 B) | 2 px | 32×32 T8, in VRAM | — | VRAM |
| **D** | SPP: u8 uv + 5551 colour + s16 xyz (10 B) | 2 px | 32×32 T8, in VRAM | — | VRAM |
| **D8** | SPP (10 B) | 2 px | 32×32 T8, in VRAM | 32-bit (8888) render target + depth test and depth write, like a real game | VRAM |
| **E** | float uv + colour + normal + xyz (36 B) | 2 px | 32×32 T8, in VRAM | — | VRAM |
| **F** | float (36 B) | 2 px | 32×32 T8, in VRAM | one directional GE light (uses the normals) | VRAM |
| **G** | SPP (10 B) | 2 px | 32×32 T8, in VRAM | drawn through a u16 index array (indices also in VRAM) | VRAM |
| **H** | SPP (10 B) | 2 px | 32×32 T8, in VRAM | — | **main RAM** |
| **I** | s16 xyz (6 B) | 2 px | none | test B at **222 MHz CPU / 111 MHz bus**. If B drops 1.5×, the GE clock is the limit. ARK's default settings refuse the clock change; then the `clk` column still shows 333/166 and the row equals B | VRAM |
| **J4** | s16 xyz (6 B) | 8 px | none | 4 px cells | VRAM |
| **J8** | s16 xyz (6 B) | 32 px | none | 8 px cells | VRAM |
| **J16** | s16 xyz (6 B) | 128 px | none | 16 px cells. J4–J16 show where pixel fill, not geometry, becomes the limit | VRAM |
| **AR** | s16 xyz (6 B) | 2 px | none | test A: all culled | **main RAM** |
| **BR** | s16 xyz (6 B) | 2 px | none | test B | **main RAM** |
| **B1R** | s16 xyz (6 B) | 0.5 px | none | test B1 | **main RAM** |
| **T1** | SPP (10 B) | 2 px | 256×256 T8 (misses the cache), in **VRAM** | — | VRAM |
| **T2** | SPP (10 B) | 2 px | 256×256 T8, in **VRAM** | — | **main RAM** |
| **T3** | SPP (10 B) | 2 px | 256×256 T8, in **main RAM** | — | VRAM |
| **T4** | SPP (10 B) | 2 px | 256×256 T8, in **main RAM** | — | **main RAM** |

How to compare rows:

- **A vs B**: the same vertices, culled or drawn. The difference is the cost of setting up and drawing the triangles.
- **B, C, D, E**: bigger vertices, and a texture from C on. Shows how much each byte of a vertex costs.
- **D vs D8**: the cost of a 32-bit frame buffer plus a depth buffer.
- **E vs F**: the cost of one directional light.
- **D vs G**: plain strips vs indexed strips.
- **D vs H**, **A/B/B1 vs AR/BR/B1R**, **T1–T4**: where vertices and textures should live.
- **B vs I**: whether the GE speed follows the bus clock.

On screen, `clk` is the clock the firmware reports (CPU/bus MHz). It is wrong under an ARK overclock (see above).

## GE-load sampler validation

There is no hardware counter for GE load. GEBENCH estimates it with a sampler: a high-priority thread wakes up every
100 µs and asks the GE driver for its state with `sceGeDrawSync(1)`:

- 2 = DRAWING: the GE is busy;
- 3 = STALLING: the GE has caught up with the CPU and waits for more commands;
- 0 = done: the GE is idle.

While the GE is DRAWING, the sampler also reads `sceGeGetCmd(VADDR)`, the vertex address of the current draw, and so
knows which mesh the GE is working on. Both are user-mode `sceGe_user` calls: no kernel code, no raw register reads.

STALLING is never reported for programs built with pspsdk, because the firmware compares the stall address in two
different forms. [stallfix.c](stallfix.c) fixes this with three linker wraps; the comment there explains the details.

Run it by holding **L** at boot (~10 s), or press **TRIANGLE** on a results screen. The result is appended to the log
as a `SAMPLER VALIDATION` block.

| Check | What runs | Ground truth (from timestamps) | The sampler should show |
|---|---|---|---|
| V0 idle | no GE work for 300 ms | 0% busy | done ≈ 100% |
| V1 saturated | test A for a full run | 100% | drawing ≈ 100% |
| V2 duty ~50% | 50 × (~4 ms of test B, then a 4 ms CPU spin) | measured GE time / elapsed time | drawing ≈ truth, done ≈ the rest |
| V3 starved raw / fix | 2000 draws of one 240-triangle strip, with a 60 µs CPU spin after each; run without and with the stall fix | draws × triangles / rate of B | "fix": drawing ≈ truth, stalling ≈ the rest. "raw" shows the firmware quirk |
| V4 attribution | one list: mesh 1 (test B's carpet) ×3, then mesh 2 (test E's carpet) ×1 | share of mesh 1, from timing each mesh alone | `mesh1 share sampled` ≈ truth |
| V5 perturb B | test B with the sampler off, then on | — | the throughput lost is the sampler's own cost |

In PPSSPP, `sceGeDrawSync(1)` returns 3 (STALLING) the whole time the GE works, so drawing = 0 and attribution is
empty there.

## GE cost model

Hold **DOWN** at boot (~1 min) or press **DOWN** on a results screen. Each row draws about 15,360 triangles per pass
with one feature changed, and is timed like the main table (best of 3 runs of ~6 M triangles). The "cost" column
compares the row with a baseline row. A triangle strip has about one vertex per triangle, so "ns per vertex" comes
from the triangle rate.

| IDs | What is measured | Cost unit |
|---|---|---|
| P2, P8, P32, P240 | Draw-call overhead: culled s16 strips (as in test A) of 2, 8, 32 and 240 triangles per draw | µs per draw, beyond the per-triangle cost of P240 |
| L0 | Baseline for lighting: visible 2 px strips, s8 normal (+1 pad byte) + s16 xyz = 10 B, no light | — |
| L1d, L2d, L4d | 1, 2, 4 directional lights | extra ns per vertex vs L0 |
| L1p, L1s | 1 point light, 1 spot light | extra ns per vertex vs L0 |
| S1, S2, S4, S8 | Skinning: 1, 2, 4, 8 u8 weights + s16 xyz, identity bone matrices | extra ns per vertex vs plain s16 xyz (6 B) |
| M2, M4, M8 | Morphing: 2, 4, 8 copies of s16 xyz per vertex, equal weights | extra ns per vertex vs plain s16 xyz (6 B) |
| C0 | Baseline for state changes: 32-triangle textured draws, u8 uv + s16 xyz, 32×32 T8 in VRAM | — |
| Cmtx, Ctex, Cclut | Before every draw: a model-matrix upload / a texture rebind / a CLUT load + texture rebind | µs per change vs C0 |
| Z16, Z4 | Bezier patches (the GE's Surface Engine): flat 4×4 float control points, tessellated 16×16 (512 triangles) or 4×4 (32 triangles), ~2 px cells, culling off | thousand patches per second |

### Known issues

- **M8 writes past the end of VRAM.** Its mesh is 743,424 bytes (48 B per vertex × 242 vertices × 64 strips), but only
  700,416 bytes fit between the mesh area and the end of VRAM. The last 43,008 bytes land past VRAM's end, so the M8 row
  may be slightly off. It is kept unchanged so results stay comparable with earlier logs.

## Big scenes

The main table uses 2 px untextured triangles, or a 32×32 texture that fits the GE's 8 KB texture cache. That
measures geometry, but an open-world game draws big textured triangles with textures much larger than the cache.
The big-scene suite measures that case:

- what happens to fill rate and triangle rate when textures are far bigger than the texture cache;
- what mipmaps, swizzling, texel format, minification, texture switching, bilinear filtering, blending, depth and fog
  cost;
- what a GTA-like frame costs.

Run it by holding **UP** at boot, or press **UP** on a results screen. It takes about 1 minute at 333 MHz
(estimated from the test count; the hardware time is not measured yet). Do one run at stock 333 MHz, and one at
443 MHz in ARK, launched while holding **R** (see "Overclock run" above). The source is [bigscene.c](bigscene.c).

### How every big test works

- **Fixed area.** Every test except the GTA-like frame draws the same 448×256 px rectangle at (16, 8): 87.8% of the
  screen. One **layer** = the whole rectangle once. A timed run draws K layers in a row (overdraw K).
- **Timing.** As in the main table: the layer is recorded once into a display list, and a run calls it K times and
  waits for `sceGuSync`. K is picked per test from a short calibration run, so that each run lasts about 250 ms.
  Each test runs 3 times after one warm-up; the table shows the best (and the log also the median).
- **Triangles.** Screen-aligned right triangles, as in the main table: cells of 8, 16, 32 or 64 px give triangles of
  **32, 128, 512 or 2048 px**. One row of cells is one draw (triangle strip).
- **Vertices:** float u,v + s16 x,y,z + 2 pad bytes = **16 bytes per vertex**, in **main RAM**. Float UVs because the
  minified tests repeat the texture up to 14 times across the rectangle, more than 8- or 16-bit UVs can hold.
- **Textures** are in **main RAM** (64-byte aligned) unless the test says VRAM, **swizzled** unless it says linear,
  filtered **bilinear**, and mapped **1:1** (one texel per pixel) unless the test says otherwise. T4 and T8 textures
  use one shared 256-colour palette in VRAM. Texels are multiplied by a white colour, so they are drawn unchanged.
- **The rest:** 16-bit (5650) render target, no depth test, no blending, no fog, back-face culling on (the front face
  comes from the same calibration as the main table), clocks 333/166 MHz.
- **Mpix/s** = covered pixels × layers / time. The covered pixels come from the coverage probe (the frame read back
  after the runs), so a test that drew fewer pixels than it should gets a lower number, never a flattering one.
  `cov` should be 87.8 (100 for the GTA-like frame); the screen marks a row with `!` when `cov` is below 90% of that.
- **Mtri/s** = triangles / time.

### The tests

| ID | Texture: format, size, bytes | Texture in | Triangle size | Texels per pixel | Filter | What else |
|---|---|---|---|---|---|---|
| **Fnone** | none (flat white) | — | 128 px | — | — | baseline: fill with no texture |
| **FT8s** | T8 32×32, 1 KB, fits the cache | RAM | 128 px | 1 | bilinear | the cache-friendly case |
| **FT4** | T4 256×256, 32 KB | RAM | 128 px | 1 | bilinear | 4-bit palette texture |
| **FT8** | T8 256×256, 64 KB | RAM | 128 px | 1 | bilinear | **the reference row** of groups 3, 4 and 6 |
| **F5650** | 5650 256×256, 128 KB | RAM | 128 px | 1 | bilinear | 16-bit colour texture |
| **F8888** | 8888 256×256, 256 KB | RAM | 128 px | 1 | bilinear | 32-bit colour texture |
| **FDXT1** | DXT1 256×256, 32 KB, linear | RAM | 128 px | 1 | bilinear | compressed: 4 bits per texel, no palette; DXT is never swizzled |
| **FT8V** | T8 256×256, 64 KB | **VRAM** | 128 px | 1 | bilinear | FT8 with the texture in VRAM |
| **F8888V** | 8888 256×256, 256 KB | **VRAM** | 128 px | 1 | bilinear | F8888 with the texture in VRAM |
| **WT8L** | T8 256×256, 64 KB, **linear** | RAM | 128 px | 1 | bilinear | compare with FT8 (swizzled) |
| **W8888L** | 8888 256×256, 256 KB, **linear** | RAM | 128 px | 1 | bilinear | compare with F8888 (swizzled) |
| **M1n … M8bm** | T8 256×256 with a full mip chain (256, 128, 64, 32, 16 px; 85 KB) | RAM | 128 px | **1, 2, 4 or 8** | `n` = nearest, `b` = bilinear | `m` = mipmaps on (the GE picks the level), no `m` = only the 256×256 level. 16 rows: M1n, M1b, M1nm, M1bm, M2n, … M8bm |
| **S32, S128, S512, S2048** | T8 256×256, 64 KB | RAM | **32, 128, 512, 2048 px** | 1 | bilinear | triangle-size sweep |
| **S32f … S2048f** | none | — | **32, 128, 512, 2048 px** | — | — | the same sweep with no texture |
| **X1** | 64 different T8 128×128 textures, 16 KB each | RAM | 128 px | 1 | bilinear | draws of 32 triangles (columns of 16 cells, 28 per layer); one texture, bound once |
| **X1r** | as X1 | RAM | 128 px | 1 | bilinear | the same texture bound again before every draw (each bind flushes the texture cache) |
| **X8** | as X1 | RAM | 128 px | 1 | bilinear | 8 textures in turn, a different one for every draw |
| **X64** | as X1 | RAM | 128 px | 1 | bilinear | 64 textures in turn, a different one for every draw |
| **Cblend** | as FT8 | RAM | 128 px | 1 | bilinear | + blending, 50% fixed factors (reads the frame buffer back) |
| **Cdepth** | as FT8 | RAM | 128 px | 1 | bilinear | + depth test and depth write (depth cleared once per run) |
| **Cfog** | as FT8 | RAM | 128 px | 1 | bilinear | + fog |
| **C8888** | as FT8 | RAM | 128 px | 1 | bilinear | 32-bit (8888) render target instead of 16-bit |
| **GTA** | 40 different T8 128×128 textures with mip chains (128 to 16 px, 21 KB each) | RAM | mixed | mixed | bilinear, mipmaps | the GTA-like frame, see below |
| **GTAvram** | as GTA | as many as fit in VRAM (32 of 40), the rest in RAM | mixed | mixed | bilinear, mipmaps | the same frame |
| **GTAnomip** | as GTA, level 128×128 only | RAM | mixed | mixed | bilinear | the same frame without mipmaps |

How to compare rows:

- **Fnone → FT8s → FT8**: the cost of a texture, then of a texture that does not fit the cache.
- **FT4, FT8, F5650, F8888, FDXT1**: the cost of the texel format.
- **FT8 vs FT8V**, **F8888 vs F8888V**: texture in main RAM or in VRAM.
- **FT8 vs WT8L**, **F8888 vs W8888L**: swizzled or linear.
- **M rows**: minification (distant surfaces) with and without mipmaps, nearest and bilinear.
- **S rows**: where triangle setup stops being the limit and fill rate starts, with and without a texture.
- **X1 → X1r → X8 → X64**: the cost of binding a texture, and of cache-cold binds.
- **FT8 vs Cblend, Cdepth, Cfog, C8888**: the cost of each per-pixel feature.

### The GTA-like frame

One frame of a busy street view at 480×272. It is drawn K times per run and reported as **ms per frame** and
**frames per second**, plus Mtri/s and Mpix/s. Its Mpix/s counts the pixels of every visible triangle, overdraw
included (overlapping layers cannot be told apart in the frame read back).

- **Vertices:** SPP 10B (u8 uv + 5551 colour + s16 xyz) in main RAM. A texture scale of 4 lets the u8 UVs repeat a
  texture up to 8 times in one draw.
- **About 30,000 triangles in 944 draws**, **overdraw about 2.5**, **40 textures** (T8 128×128 with mip chains),
  bound when they change: one "object" = 4 draws with the same texture, about 240 binds per frame.
- **Depth test and write on**, **fog on**, about **14% of the visible draws blended** (50%, drawn last with depth writes
  off, as an engine draws glass and foliage).
- 30,000 triangles at overdraw 2.5 leave only about 11 px per submitted triangle, so most triangles must be small.
  As in a real scene, a large share are back faces of closed meshes, and most **pixels** come from big triangles:

| Band | Triangle size | Overdraw | Texels per pixel | Draws | Triangles | Stands for |
|---|---|---|---|---|---|---|
| ground | 2040 px (60×68 cells) | 1.00 | 1 | 4 | 64 | road and pavement: covers the screen once |
| near | 128 px | 0.50 | 1 | 16 | 512 | walls, cars, people close by |
| mid | 32 px | 0.50 | 2 | 64 | 2,048 | buildings across the street |
| far | 8 px | 0.35 | 4 | 179 | 5,728 | the next block |
| distant | 2 px | 0.15 | 8 | 306 | 9,792 | skyline and low-detail models |
| back faces | 32 px | 0 (culled) | — | 375 | 12,000 | the far sides of closed meshes: transformed, then culled |
| **total** | | **2.5** | | **944** | **30,144** | |

The bands are drawn in this order; nearer bands have a smaller depth, so farther ones partly fail the depth test where
they overlap, as in a real frame. All the numbers are constants at the top of [bigscene.c](bigscene.c).

### Memory

- **VRAM.** The suite uses the free VRAM after the fixed buffers as a texture pool: `0x155000`–`0x200000`
  (700,416 bytes). A test copies its VRAM textures there and checks every copy against the end of VRAM: a test that
  does not fit is skipped and marked `skip`, never written past the end. The log records the peak use. The largest
  user is GTAvram: 32 textures × 21,760 bytes = 696,320 bytes.
- **Main RAM.** The textures take about 2.3 MB, made once per boot, 64-byte aligned and written back from the CPU's
  data cache before the GE reads them. Vertices go into the main table's 700 KB vertex buffer (the GTA-like frame
  needs 320 KB). The baked display list has 256 KB; its peak use is in the log.

### Results screen

The layer tests are shown in two columns: ID, best Mpix/s, best Mtri/s and `cov`. The GTA-like frames follow, with
ms per frame, frames per second, Mtri/s, Mpix/s and `cov`. SELECT saves a screenshot; UP runs the suite again.

In PPSSPP the coverage probe cannot read the frame (`probe_blind=1`), so `cov` and Mpix/s are 0 there, and the GE
times are the emulator's model.

## The log file

`gebench_log.txt` is plain text. Each run appends one block, which starts with one of these lines
(`N` is the build number):

- `=== GEBENCH build N ===`: the main table. Then a line with the visible winding, the probe result and the
  reported clocks, a line with `boot_cpu_loop_us`, and a `;`-separated table:
  `id;desc;format;cell_px;tri_area_px;strips;verts_per_strip;tris_per_pass;passes;bytes;cpu_mhz_reported;bus_mhz_reported;cpu_loop_us;cov_pct;ms_0;mtris_0;ms_1;mtris_1;ms_2;mtris_2;best;median`
- `=== GEBENCH build N SAMPLER VALIDATION ===`: `period_us`, then
  `id;truth_busy_pct;drawing_pct;stalling_pct;done_pct;queued_pct;samples;rate_khz;elapsed_ms;attr_m1_pct;truth_m1_pct;extra1;extra2`.
  `extra1`/`extra2` are the times of mesh 1 / mesh 2 alone in ms for V4, and Mtri/s with the sampler off / on for V5.
- `=== GEBENCH build N GE COST MODEL ===`: then `id;desc;mtris_s;cost;unit;tris_per_pass;draws_per_pass`.
- `=== GEBENCH build N BIG SCENES ===` (build 8 and later): a line with `keep_clocks`, `cpu_loop_us`, the reported
  clocks, the visible winding and `probe_blind`; a line with the VRAM pool, its peak use, `vram_overflow`,
  `gta_textures_in_vram` and the largest display list; then
  `id;desc;texture;tex_in;filter;mips;texels_per_px;tri_px;blend;depth;fog;fb;layers_per_pass;draws_per_pass;tris_per_pass;px_per_pass;passes;cov_pct;cov_expected_pct;ms_0;mtris_0;mpix_0;ms_1;mtris_1;mpix_1;ms_2;mtris_2;mpix_2;best_mtris;median_mtris;best_mpix;median_mpix;best_ms_per_pass;skipped`.
  `tri_px` is 0 for the GTA-like frame (mixed sizes); `best_ms_per_pass` is ms per layer, or ms per frame for the
  GTA-like frame; `skipped` is `-` or the reason a test did not run.

`mtris` values are million triangles per second, `mpix` million pixels per second; `ms` values are the duration of
each timed run. The main table, sampler and cost model blocks have not changed since build 6, so their logs can be
compared across builds.

## Source files

| File | What it does |
|---|---|
| [gebench.h](gebench.h) | Shared types, the VRAM map, the vertex formats, declarations |
| [main.c](main.c) | Boot, boot-time buttons, the menu loop |
| [throughput.c](throughput.c) | The main test table and its run loop |
| [gestate.c](gestate.c) | Render state, baking a pass into a display list, the timed run |
| [probe.c](probe.c) | Coverage probe and front-face calibration |
| [mesh.c](mesh.c) | Vertex formats, the triangle-strip carpet generators, the big-scene grid |
| [textures.c](textures.c) | The test textures and their palette; texture helpers of the big scenes |
| [clock.c](clock.c) | Clock control and the CPU-loop clock check |
| [sampler.c](sampler.c) | GE-load sampler and its validation suite |
| [costmodel.c](costmodel.c) | GE cost model |
| [bigscene.c](bigscene.c) | Big scenes: large textures, mipmaps, texture switching, the GTA-like frame |
| [report.c](report.c) | On-screen tables and the log file |
| [screen.c](screen.c) | Frame-buffer display, the SQUARE view, screenshots |
| [stallfix.c](stallfix.c) | Linker wraps for the firmware's stall-address quirk |
