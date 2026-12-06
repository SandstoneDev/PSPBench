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
5. **Texture formats.** Palette switching, the cost of a texture bind, why mipmaps cost speed at 1:1, LOD modes,
   and every texel format.
6. **Port geometry.** Indexed or plain drawing, whether a texture switch without a flush is safe, sprites for 2D,
   alpha test, the CPU cost of each libgu call, the guard band and the near plane.
7. **Vertex formats.** What 8-bit, 16-bit and float positions cost, then each vertex component one at a time (UV,
   colour, normal, weights), vertices in VRAM or main RAM, through mode, and a precision page that shows what s8
   and s16 positions do to a mesh.
8. **Offload: CPU vs VFPU vs GE.** The same vertex work (transform, skinning, lighting, morphing, a skinned and lit
   "character") done by the CPU's FPU, by the VFPU and by the GE, timed on both sides: what moving it to the GE
   frees on the CPU, in µs per 1000 vertices. Plus what rebuilding a mesh's GE data every frame costs against
   calling a prebuilt list.
9. **Screenshots.** SELECT saves the screen as a BMP file, so results can be shared without photos.

**Only numbers from a real PSP count.** In the PPSSPP emulator the program runs, but every GE time comes from the
emulator's model (it shows about 16.48 M triangles/s for every test). Hardware results are in
[../results/gebench/](../results/gebench/).

## Build

Install [pspdev](https://github.com/pspdev/pspdev), put its `bin` folder on your `PATH`, then run `make` in this folder.
The result is `EBOOT.PBP`.

Seven smoke-test builds run a suite at boot without any button press, for checking in an emulator:

```sh
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_VALIDATE   # sampler validation, then a screenshot
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_COST       # GE cost model
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_BIG        # big scenes, then a screenshot
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_TEX        # texture formats, then a screenshot
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_GEOM       # port geometry, then a screenshot
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_VTX        # vertex formats, then a screenshot of each page
make clean; make EXTRA_CFLAGS=-DGEBENCH_AUTO_OFFLOAD    # offload, then a screenshot of each page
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
| **RIGHT** | Texture formats only (~1 min). R + RIGHT together: texture formats with the clocks kept |
| **LEFT** | Port geometry only (~1.5 min). R + LEFT together: port geometry with the clocks kept |
| **CROSS** | Vertex formats only (~1 min). R + CROSS together: vertex formats with the clocks kept |
| **TRIANGLE** | Offload: CPU vs VFPU vs GE only (~1 min). R + TRIANGLE together: offload with the clocks kept. TRIANGLE is checked first, so L + TRIANGLE also starts the offload suite |

On a results screen:

| Button | What happens |
|---|---|
| **START** | Run the main table again |
| **SQUARE** | Show test B's picture; SQUARE again goes back (SELECT there saves the picture) |
| **TRIANGLE** | Run the sampler validation |
| **L + TRIANGLE** | Hold L, press TRIANGLE: run the offload suite (every button already has a job on this screen) |
| **DOWN** | Run the GE cost model |
| **UP** | Run the big scenes |
| **RIGHT** | Run the texture formats |
| **LEFT** | Run the port geometry |
| **CROSS** | Run the vertex formats |
| **L** / **R** | Turn the page of the port-geometry, vertex-format or offload results |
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

## Texture formats

Build 8's big scenes, on a PSP-3008 at 333 MHz, left open questions:

- mipmaps cost 24–47% even at exactly 1:1, where only the full-size level is ever used;
- a texture bind costs about 7 µs, and 8 or 64 different textures cost the same as rebinding one;
- only five texel formats were measured.

This suite checks leads from the GE documentation, one row per hypothesis. Run it by holding **RIGHT** at boot, or
press **RIGHT** on a results screen. Hold **R + RIGHT** for the 443 MHz run (keeps the clocks). It takes about
1 minute at 333 MHz (estimated from the row count). The source is [texformats.c](texformats.c).

### How the rows work

Every row uses the big-scene method: the 448×256 rectangle, a baked pass, passes per run chosen for about 250 ms,
best and median of 3, Mpix/s from the coverage probe, the VRAM pool with overflow checks. Two layouts:

- **FT8 layout** (most rows): one layer of 128 px triangles, 1:1, bilinear, swizzled texture in main RAM, 16-bit
  (5650) render target, no depth, no blending. The reference row is TFmod / D0 (= big scenes' FT8).
- **X layout** (P and B rows, as in big scenes' X tests): 128×128 textures, columns of 16 cells = 32 triangles per
  draw, 28 draws per layer, 16 layers per pass (448 draws), so the display list can change the palette or the texture
  before every draw.

T4/T8 rows use the shared 256-colour 8888 palette in VRAM unless the row says otherwise. Raw GE commands are sent
with `sceGuSendCommandi` (open pspsdk only). Rows whose image may be wrong by design (no texture flush after a
change) still get a coverage check; the log marks them `image may be stale`.

### The rows

**1. Palette switching.** Hypothesis: the on-chip CLUT holds 256 32-bit or 512 16-bit entries; a 16-bit CLUT loads
in half the bytes; a T4 texture can switch between 16-entry palettes by CSA (the palette-offset field of
`sceGuClutMode`) without any reload.

| ID | What it does |
|---|---|
| P32r | X layout, T8 128×128; a different 256-entry 8888 palette (1 KB, in RAM) loaded before every draw |
| P16r | the same with 5650 palettes (512 bytes each) |
| P4csa | T4 128×128; 32 palettes of 16 5650 entries (1 KB, the whole CLUT) loaded once; CSA changes before every draw |
| P4one | the same T4 texture with one palette and no changes: the baseline of P4csa |
| Pshare | T8 128×128 with one 8888 palette, never reloaded: the baseline of P32r/P16r |
| PF16 | FT8 layout, T8 256×256 with a 5650 palette: fill rate with a 16-bit CLUT |
| PF32 | the same with an 8888 palette |

P32r, P16r and P4csa change the palette without a texture flush, so they are marked `image may be stale`.

**2. Bind cost.** Hypothesis: libgu's `sceGuTexMode` and `sceGuTexImage` each end with a texture flush (TFLUSH),
so a typical bind flushes twice; the flush, not the address change, is the cost.
X layout, a different T8 128×128 texture (of 8) before every draw:

| ID | Commands before every draw |
|---|---|
| Bonce | none: one texture, bound once (baseline) |
| Bimg | `sceGuTexImage`: TBP0, TBW0, TSIZE0, TFLUSH (the same as big scenes' X8) |
| Blibgu | `sceGuTexMode` + `sceGuTexImage`: TMODE, TPF, TFLUSH, TBP0, TBW0, TSIZE0, TFLUSH |
| Braw | raw TBP0, TBW0, TSIZE0 + one TFLUSH, format and mode untouched |
| Bcall | a CALL to a prebuilt 5-word bind packet per texture (TBP0, TBW0, TSIZE0, TFLUSH, RET) |
| Bnofl | raw TBP0, TBW0 only, no TFLUSH: marked `image may be stale` |

**3. Mipmaps at 1:1.** Hypothesis: with MXL ≥ 1 (more than one level bound) the 8 KB texture cache is split between
even and odd levels, so level 0 gets only 4 KB. T8 256×256 in RAM unless noted:

| ID | What it does | If the hypothesis holds |
|---|---|---|
| D0 | one level (MXL 0) | fast (the reference) |
| D1auto | two levels (MXL 1), automatic LOD, LINEAR_MIPMAP_NEAREST | slow |
| D1lin | MXL 1, but the non-mip LINEAR filter | still slow: the split comes from MXL, not the filter |
| D1fix0 | MXL 1, LOD fixed at level 0 | still slow: the split comes from MXL, not the LOD |
| D0s32 | T8 32×32 (1 KB), MXL 0 | fast |
| D1s32 | T8 32×32 + its 16×16 level, MXL 1 | as fast as D0s32: 1 KB still fits in half the cache |
| D2auto | 2 texels per pixel, full chain (MXL 4), automatic LOD (as big scenes' M2bm, 349 Mpix/s) | — |
| D2cpu | 2 texels per pixel done by the CPU: the 128×128 level bound as level 0, MXL 0, at 1:1 | faster than D2auto |

**4. LOD bias and modes.** T8 256×256 with the full chain (256 to 16 px, MXL 4), 1:1, LINEAR_MIPMAP_NEAREST.
The bias is in levels (4 fraction bits); it is kept below 8 because libgu clamps it at +128/16, which wraps.

| ID | LOD |
|---|---|
| Lb0 | automatic, bias 0 (as big scenes' M1bm) |
| Lb025, Lb05, Lb1 | automatic, bias +0.25, +0.5, +1 |
| Lfix1 | fixed at level 1 (`GU_TEXTURE_CONST`, bias 1) |
| Lslope | slope mode (`GU_TEXTURE_SLOPE`), slope 1.0: with this orthographic view (w = 1) it should pick level 0 |
| L8cut | 8 texels per pixel, our chain: 256 down to 16 px (5 levels; it stops where a row would be under 16 bytes) |
| L8full | 8 texels per pixel, the chain as the GIM format stores it: 256 down to 2 px (8 levels, the most the GE has), each level under 16 px padded to one 128-byte swizzle tile (16 bytes × 8 rows, TBW 16). Checks whether the chain length matters for very distant surfaces |

**5. Formats.** 256×256 in RAM, 1:1, bilinear, swizzled where allowed (DXT never is). The DXT data is a repeated
block that decodes to the same non-black colours whatever the block's byte order.

| ID | Texture |
|---|---|
| FD1 | DXT1, 32 KB (as big scenes' FDXT1) |
| FD1x32 | DXT1 32×32, 512 bytes: fits the cache |
| FD1V | DXT1 256×256 in VRAM |
| FD1ext | DXT1 with the EXT bit (bit 8 of the texture format), which changes how the 565 colours expand |
| FD3, FD5 | DXT3, DXT5: 64 KB each |
| F4444, F5551 | 16-bit colour, 128 KB each |
| FT16, FT32 | 16-bit and 32-bit palette indices (128 / 256 KB), 8888 palette |

**6. Texture in VRAM or RAM while the frame buffer is busy.** Blending and depth test + write on, so the GE also
reads and writes the frame buffer and the depth buffer in VRAM:

| ID | Texture |
|---|---|
| VT8r, VT8v | T8 256×256 in RAM / in VRAM |
| V88r, V88v | 8888 256×256 in RAM / in VRAM |
| Vclut | T8 256×256 in RAM with its palette loaded from RAM instead of VRAM |

**7. Trilinear.** T8 256×256, full chain, LINEAR_MIPMAP_LINEAR at 1, 2 and 4 texels per pixel: **Tri1, Tri2, Tri4**.

**8. Width not a power of two.** Hypothesis: swizzling needs the texture width to equal the buffer width (TBW), so a
480-wide image must be linear or padded.

| ID | Texture |
|---|---|
| N480 | T8 480×256, linear, TBW 480, declared 512×256 (TSIZE); UVs scaled to the declared size |
| N512 | the same image padded to 512×256 and swizzled |

**9. Texture function.** T8 256×256, 1:1. One row each: **TFmod** (MODULATE, RGB: the reference), **TFdec** (DECAL),
**TFrep** (REPLACE), **TFadd** (ADD), **TFrgba** (MODULATE with texture alpha), **TFx2** (MODULATE with colour
doubling, bit 16 of the texture-function command), **TFso** (MODULATE with a texture offset of 0.125, 0.25).

### Memory

- Textures and palettes take about 1.8 MB of main RAM, made once per boot, 64-byte aligned and written back from
  the CPU's data cache.
- VRAM: the rows marked VRAM copy their texture into the big-scene pool (`0x155000`–`0x200000`); the largest is
  V88v, 256 KB. Every copy is checked against the end of VRAM.
- The bind packets of Bcall are a second level of CALL (the timed list calls the pass, the pass calls the packet);
  the GE has two return-address registers, so two levels are supported.

### Results screen and log

The rows are shown in two columns: ID, best Mpix/s, best Mtri/s, `cov` (with `!` when it is below 90% of the
expected 87.8%). SELECT saves a screenshot; RIGHT runs the suite again.

The log block starts with `=== GEBENCH build N TEXTURE FORMATS ===`, then a line with `keep_clocks`, `cpu_loop_us`,
the reported clocks, the visible winding and `probe_blind`, and a line with the VRAM pool, its peak use,
`vram_overflow` and the largest display list. The table has the BIG SCENES columns plus two at the end:
`variant` (what the row changes) and `correctness` (`ok` or `image may be stale`). In this block `mips` is MXL (the
number of extra levels bound), and `filter` is `linear`, `linear_mip_nearest` or `linear_mip_linear`.

## Port geometry

Questions from people porting games to the PSP: how to draw models, UI and particles, and what the CPU pays to build a
frame. In a port the CPU is usually the limit; the GTA-like frame of the big scenes costs only 3.7 ms of GE time.

Run it by holding **LEFT** at boot, or press **LEFT** on a results screen. Hold **R + LEFT** for the 443 MHz run (keeps
the clocks). It takes about 1.5 minutes at 333 MHz (estimated from the row count). The results fill two screen pages:
**L** or **R** turns the page; SELECT saves the page on show. The source is [portgeom.c](portgeom.c).

GE rows use the big-scene method (a baked pass, passes per run chosen for about 250 ms, best and median of 3, Mpix/s
from the coverage probe, the VRAM pool with overflow checks); the picture of each row is shown for 1/12 s only. Culling
is on with the calibrated front face unless a group says otherwise.

### 1. Indexed or not

Hypothesis: the GE has no cache of transformed vertices, so every index costs a full vertex fetch and transform, and
plain strips are the fastest way to draw a mesh. Main-table test G (u16-indexed strips, 10-byte vertices in VRAM)
already ran at half the speed of test D (7.9 against 15.7 M triangles/s).

The same visible mesh, a grid of quads (2 triangles each), one draw per row of quads, is drawn five ways:

| Letter | How each row is drawn | Vertices the GE processes per quad |
|---|---|---|
| S | a triangle strip | 2 |
| L | a triangle list, 3 vertices per triangle (no indices) | 6 |
| I | a triangle list through a u16 index array | 6 indices (2 distinct vertices) |
| B | a triangle list through a u8 index array (242 vertices per draw, so u8 is enough) | 6 indices |
| J | a triangle strip through a u16 index array (as test G) | 2 indices |

Each in 8 combinations, ID = letter + format + size + place, for example `ID-32V`:

- **format** `6`: s16 position only (6 bytes per vertex), no texture (as test B); `D`: the SPP 10-byte vertex
  (u8 uv + 5551 colour + s16 position) with the 32×32 T8 texture (as tests D and G);
- **size** `2`: 2 px triangles, 120 × 64 quads (240×128 px, 15,360 triangles per pass, as test B); `32`: 32 px
  triangles, 56 × 32 quads (448×256 px, 3,584 triangles);
- **place** `R`: vertices and indices in main RAM; `V`: in VRAM.

The log gives the vertices (or indices) the GE processes per pass, the distinct vertices, and Mvert/s. If indexed
lists run at a third of the strip rate, the GE transforms every index anew.

### 2. Texture switch without TFLUSH: right or stale?

Build 9 found that switching textures without a texture flush costs 0.13 µs instead of 6.6 µs. Is the picture right?
Each check draws the 448×256 rectangle with texture A (T8 64×64, 4 KB, so all of it ends up in the 8 KB texture cache),
switches to texture B with raw commands and draws the rectangle again. It does this twice, with and without a TFLUSH
after the switch, reads the frame back each time, and counts the pixels that differ.

| ID | The switch |
|---|---|
| FLsame | B is another 64×64 texture at another address: new TBP0/TBW0 |
| FLsize | B is a 32×32 texture at another address: new TBP0/TBW0 and TSIZE0 |
| FLreus | the CPU writes B's data at A's address, and the same address is bound again |
| FTfl | timing: X layout, 8 textures of 64×64 in turn, raw bind + TFLUSH before every draw |
| FTnof | the same without TFLUSH: marked `image may be stale` |

The screen and the log say `correct` (0 pixels differ), `stale` (some differ: the GE used cached texels of A), or
`inconclusive` (A and B gave the same picture, so the check could not tell). The log also gives how many pixels differ
between the A and B pictures, so the size of the check is known.

### 3. Sprites for 2D, UI and particles

The 448×256 rectangle tiled with rects of 8×8, 16×16 or 64×64 px, each showing the whole T8 32×32 texture (VRAM),
bilinear, blended 50%, no culling, vertices (u16 uv + s16 position, 10 bytes) in main RAM:

| Letter | Primitive | Draws |
|---|---|---|
| P | `GU_SPRITES`: 2 vertices per rect | one draw for all rects |
| Q | a 2-triangle strip per rect: 4 vertices | one draw per rect |
| L | a triangle list: 6 vertices per rect | one draw for all rects |

Second letter: `t` = through mode (`GU_TRANSFORM_2D`: screen coordinates, no transform), `d` = 3D transform. Then the
rect size: `Pt8`, `Qd64`, ... The log gives Mrect/s (million rects per second) as well as Mpix/s; on screen, Mrect/s =
Mtri/2.

### 4. Alpha test for foliage and cut-outs

The FT8 setup with a T8 256×256 texture whose 4×4-texel blocks alternate between opaque and fully transparent
palette entries (half the texels transparent), texture function MODULATE with texture alpha:

| ID | |
|---|---|
| A0 | no alpha test, no blending: every pixel drawn |
| AT | alpha test (alpha > 127 passes) |
| AB | alpha blending (SRC_ALPHA, 1-SRC_ALPHA) |
| ATB | both |
| ATZ | alpha test + depth test and write |

Mpix/s counts every pixel the triangles cover, including the rejected ones; `cov` should be about half (43.9%) for
AT, AB, ATB and ATZ.

### 5. What the CPU pays per call

These rows never touch the GE: they build a list with `sceGuStart` / `sceGuFinish`, time only the CPU, and throw
the list away. µs per call, best of 3:

| ID | Calls timed |
|---|---|
| Udraw | `sceGuDrawArray` (4096 calls) |
| Umat | `sceGumMatrixMode` + `sceGumLoadIdentity` + `sceGumTranslate` + `sceGumRotateXYZ` (512 groups) |
| Umatu | the same + `sceGumUpdateMatrix`, which writes the matrix into the list |
| Utex | `sceGuTexImage` |
| Utmode | `sceGuTexMode` |
| Uclut | `sceGuClutLoad` |
| Uenab | `sceGuEnable` / `sceGuDisable`, alternating |
| Ucolor | `sceGuColor` |
| Ucall | `sceGuCallList` of a prebuilt packet of 32 draws |
| Uobj | one object the libgu way: matrix (Umatu) + `sceGuTexImage` + `sceGuDrawArray` |
| Uobjp | one object as a CALL of a prebuilt packet (matrix + bind + draw): only for objects that do not move |

### 6. Cost model with vertices in RAM

The b6 cost-model rows L0, L1d, L1p, S1, S2, S4, M2 and M4 had their vertices in VRAM. Here the same 2 px strips with
vertices in main RAM: **RL0, RL1d, RL1p** (s8 normal + s16 position, no light / 1 directional / 1 point light),
**RS0** (plain s16 position: the baseline of skinning and morphing), **RS1, RS2, RS4** (u8 weights), **RM2, RM4**
(morph targets). The log gives the extra ns per vertex against RL0 or RS0, as the cost model does.

### 7. Huge triangles and the near plane

Float positions, no texture, no culling. Hypothesis: triangles whose corners lie outside the GE's 4096-pixel drawing
space are thrown away whole, and triangles crossing the near plane are clipped.

| ID | |
|---|---|
| GB0 | one quad (2 triangles) exactly covering the screen |
| GBfar | a quad 20× the screen around it: corners near ±4800 px, past the 4096 guard band |
| GBsm | the screen as 128 px triangles (30 × 17 cells) |
| NP | a full-screen quad whose left edge is behind the near plane (z from -3 to +0.5 in clip space) |
| NPin | the same quad with all of it in front of the near plane |

`cov` tells what was drawn: 100% for GB0, GBsm and NPin; GBfar 0% if huge triangles are discarded; NP about 57% if
the GE clips at the near plane, 0% if it discards crossing triangles, 100% if it ignores the plane.

### 8. Stencil and untextured fog

One untextured layer of 128 px triangles: **Y0** (5650), **Yfog** (+ fog), **Y8888** (8888 target), **Ystenc**
(8888 + stencil test and stencil write; the stencil lives in the alpha bits of the 8888 target).

### Results screen and log

Two pages of rows, two columns each: ID, best Mpix/s, best Mtri/s, `cov`. CPU rows show µs per call; flush checks
show their verdict and the pixels that differ.

The log block starts with `=== GEBENCH build N PORT GEOMETRY ===`, then a line with `keep_clocks`, `cpu_loop_us`,
the reported clocks, the visible winding and `probe_blind`, and a line with the VRAM pool, its peak use,
`vram_overflow` and the largest display list. The table has the BIG SCENES columns, then:
`variant;verts_per_pass;unique_verts_per_pass;rects_per_pass;cpu_us_best;cpu_us_median;cpu_calls;derived;derived_unit;mismatch_px;ab_diff_px;verdict;correctness`.
`derived` is the row's own figure: Mvert/s (index rows), Mrect/s (sprites), µs per call (CPU), ns per vertex
(cost rows) or the pixels that differ (flush checks).

## Vertex formats

The main table compares whole vertex layouts: s16 position only (6 bytes: 34.3 M triangles/s all culled, 22.7
visible on a PSP-3008 at 333 MHz), u8 uv + s16 position with a texture (16.8), the SPP 10-byte vertex (15.7) and the
float 36-byte vertex with a texture (10.5). Position width, UVs, colour, normals and the texture all change at once.
This suite changes one thing at a time on one mesh, to show what 8-bit, 16-bit and float geometry costs.

Run it by holding **CROSS** at boot, or press **CROSS** on a results screen. Hold **R + CROSS** for an ARK "443" run
(keeps the clocks; on a PSP-3008 that profile measured 454 MHz). It takes about 1 minute at 333 MHz (estimated from the row count). The results fill two pages:
the table, then the precision picture; **L** or **R** turns the page, SELECT saves the page on show. The source is
[vtxformats.c](vtxformats.c).

### How the rows work

- **The mesh** is the carpet of main-table rows A and B: 64 strips of 120 cells of 2 px, 15,360 triangles in a
  240×128 px rectangle. Every format draws exactly the same triangles: positions are stored as whole pixels from the
  carpet centre, and the model matrix scales them back ("scale in the matrix"). In transform mode the GE reads an s8
  position as value/128 and an s16 position as value/32768, so the matrix scales by 128, 32768 or 1 (float).
  The carpet is shifted by a quarter pixel so that no edge lies on a pixel sample point.
- **Vertex size.** The GE stores the components in the order weights, UV, colour, normal, position. Each component
  starts at a multiple of its own element size (1, 2 or 4 bytes; 4 for an 8888 colour), and the vertex size is
  rounded up to the largest element size. So an s8 position alone is 3 bytes, but f32 UV + s16 position is 16 bytes
  (8 + 6, rounded up to 4), and an 8888 colour + s16 position is 12. The program computes the size from the vertex
  type (`vtx_layout`), writes every component at the computed offset, and logs the size in `stride`. Each strip
  starts on a 16-byte boundary.
- **The check that the layout is right** is the picture. Before the rows, an s16 carpet is drawn once in 3D and once
  in through mode, and the drawn pixels are kept. Every visible row must cover the same pixels (`mask_mismatch_px`;
  the verdict is `ok` up to 1% of the reference), and every all-culled row must draw no pixel. A wrong stride or
  offset draws garbage and fails. On screen a failed row has a `!`.
- **State**, the same for every row, as row B: no texture (except the Ut rows), no lighting, no blending, no depth
  test, 5650 target, culling on with the calibrated front face. Normals are read but not used (lighting is off; the
  cost model measures lights). The W rows skin with identity bone matrices and the first weight at 1.0 (u8 128).
- **Texture.** Off, so that only the vertex fetch and transform change. Without a texture the GE may read the UVs
  and never use them, so the Ut rows repeat the UV rows with a T4 32×32 texture on (512 bytes, swizzled, in VRAM,
  nearest): it stays in the 8 KB texture cache, so they add the cost of texturing each pixel and no memory traffic.
- **Timing**: the big-scene method (a baked pass, passes per run chosen for about 250 ms, one warm-up, best and
  median of 3, up to `sceGuSync`). Mvert/s = Mtri/s × vertices / triangles of a pass; MB/s = Mvert/s × the vertex
  size (the bytes the GE steps through; it may read whole bus words).

### The rows

| ID | Vertex | Bytes | What it shows |
|---|---|---|---|
| **P8c, P16c, Pfc** | s8 / s16 / f32 position | 3 / 6 / 12 | all culled: vertex fetch + transform only (P16c = row A) |
| **P8, P16, Pf** | the same | 3 / 6 / 12 | visible 2 px triangles (P16 = row B) |
| **P8cR … PfR** | the same six rows | 3 / 6 / 12 | vertices in main RAM (P16cR = row AR, P16R = row BR) |
| **U8, U16, Uf** | u8 / u16 / f32 UV + s16 position | 8 / 10 / 16 | one component: UV |
| **C565, C551, C444, C888** | 5650 / 5551 / 4444 / 8888 colour + s16 position | 8 / 8 / 8 / 12 | one component: colour |
| **N8, N16, Nf** | s8 / s16 / f32 normal + s16 position | 10 / 12 / 20 | one component: normal |
| **W1, W4** | 1 / 4 u8 weights + s16 position | 8 / 10 | skinning (identity bones) |
| **F8, F16, Ff** | UV + normal + position, all 8-bit / 16-bit / float | 8 / 16 / 32 | a "full" vertex in each width (colour has no 8/16/float choice and is measured alone) |
| **U8c … Ffc** | the 15 rows above | | all culled |
| **Ut0, Ut8, Ut16, Utf** | s16 position, no UV / u8 / u16 / f32 UV | 6 / 8 / 10 / 16 | the T4 texture on |
| **Dt16, Dtf** | s16 / f32 position, through mode | 6 / 12 | 2 px triangle strips in screen coordinates (no transform, no culling) |
| **Ds16, Dsf** | s16 / f32 position, through mode | 6 / 12 | `GU_SPRITES` of 2×2 px, the same pixels |

The cost of a component is the difference to P16 (visible) or P16c (all culled). Comparing the culled and the visible
row of the same vertex separates the vertex work from the triangle setup and pixels.

### The precision page

Small formats are faster only if their precision is enough. The second page draws one terrain three times, side by
side: s8, s16 and f32 positions (with an 8888 colour, so 8, 12 and 16 bytes per vertex). The terrain is two tiles of
50×50 m (32×32 cells each, gentle hills), seen from 20 m above, with the seam between the tiles down the middle.

- **Quantization**: each tile is quantized inside its own box, as a game chunk would be. The box holds the tile plus
  a margin (other objects of the chunk), so the boxes of the two tiles do not line up at the seam. Per axis:
  `q = round((v - centre) / half × 127)` for s8 (`× 32767` for s16), so the box maps to -127…+127 and nothing is
  clamped; the GE reads q as q/128 (q/32768), so the model matrix scales by `half × 128/127` (`× 32768/32767`) and
  translates by the centre. f32 keeps the world position with an identity matrix, so the seam vertices of the two
  tiles are the same floats.
- **Cracks**: a crack pixel is a background pixel in the s8 or s16 panel where the f32 panel shows terrain. The
  tiles quantize the seam vertices to different values, so the edges of the two tiles no longer meet.
- **Error table**: max and mean 3D distance between the exact position and the stored one, for spheres of 2 m (a
  prop), 50 m (a building chunk) and 400 m (an area), each in its own box, and for the terrain as drawn. s8 and s16
  in mm, f32 in µm. The s8 step is 1/254 of the box size, s16 1/65534.
- The GE also cuts every float vertex input and every matrix entry to a 24-bit float (15-bit mantissa) before the
  transform, so f32 positions are not exact on the GE either; this page does not measure that beyond the picture.

### Results screen and log

Page 1: two columns of rows: ID, bytes per vertex, best Mtri/s, MB/s, `cov`, and `!` when the picture check failed.
Page 2: the three panels, the error table and the crack count.

The log gets two blocks. `=== GEBENCH build N VERTEX FORMATS ===` has the same header lines and BIG SCENES columns as
the port geometry, then
`variant;vtype;stride;verts_per_pass;best_mverts;median_mverts;best_mbytes;median_mbytes;all_culled;verts_in;transform;drawn_px;reference_px;mask_mismatch_px;verdict`.
`vtype` is the GE vertex type in hex; `drawn_px` counts every pixel of the last frame; for an all-culled row
`reference_px` is 0 and `mask_mismatch_px` = `drawn_px`. `=== GEBENCH build N VERTEX
PRECISION ===` has two lines on the method and the boxes, then
`object;size_m;verts;s8_step_mm;s8_max_mm;s8_mean_mm;s16_step_mm;s16_max_mm;s16_mean_mm;f32_max_mm;f32_mean_mm`
for each object, and `seam_test;panel_px;s8_crack_px;s16_crack_px;f32_crack_px;valid`.

## Offload: CPU vs VFPU vs GE

Real PSP ports are CPU-bound: in the ports measured so far the GE is busy for only 7–18% of the frame, while the main
CPU transforms, skins and lights vertices itself, or converts meshes into the GE's format every frame. This suite
answers the port developer's question: **how much CPU time does moving that vertex work to the GE (or to the VFPU)
free, per 1000 vertices, and what does the GE pay for it?** It also measures what rebuilding a mesh's GE data every
frame costs against calling a prebuilt list.

Run it by holding **TRIANGLE** at boot, or on a results screen hold **L** and press **TRIANGLE** (TRIANGLE alone
still runs the sampler validation). Hold **R + TRIANGLE** at boot for an ARK "443" run (keeps the clocks). It takes
about 1 minute (estimated from the row count). The results fill two pages; **L** or **R** turns the page, SELECT
saves the page on show. The source is [offload.c](offload.c).

### How the rows work

- **Three methods** for each workload, rows `<id>c`, `<id>v`, `<id>g`:
  - **c, CPU (scalar FPU):** plain C. The CPU reads the source vertices, does all the math (the transform includes
    the perspective divide and the viewport), writes finished vertices to a buffer in RAM (float screen x, y,
    depth; plus an 8888 colour when lit), writes the data cache back (`sceKernelDcacheWritebackRange`), and the GE
    draws them in **through mode** (`GU_TRANSFORM_2D`): no transform, no lighting, the least GE work there is.
  - **v, VFPU:** the same math in VFPU inline assembly, one asm block per batch that loops over the vertices
    (`vtfm4`, `vtfm3`, `vdot`, `vrcp`, `vrsq`), the same output buffer. Before it is timed its output is compared
    with the scalar output (x, y within 0.05 px, colours within 2 of 255); `vfpu_err_px` is logged.
  - **g, GE:** the CPU only writes the command list; the GE reads the source vertices and does the work:
    `GU_TRANSFORM_3D` with the projection, view and world matrices, `GU_WEIGHTS(n)` + `sceGuBoneMatrix`,
    `sceGuLight*`, `GU_VERTICES(n)` + `sceGuMorphWeight`.
- **The mesh**: a height field of 40 strips × 64 cells (5200 vertices, 5120 triangles of about 4.7 px), seen in
  perspective (~25,000 pixels). Each workload's vertex holds what that workload needs, so the GE rows can be compared
  with the cost model's L, S and M rows (1 µs per 1000 vertices = 1 ns per vertex): s16 position; + s8 normal when
  lit; + u8 weights when skinned; n s16 positions when morphed. Vertices and outputs are in main RAM. Culling is off
  (through mode has none), no depth test, no texture, 5650 target.
- **CPU µs per 1000 vertices**: the main CPU's time to produce what the GE needs for one frame: the vertex math, the
  output writes, the cache writeback, and the command list (40 draws). For the GE rows it is only the command list,
  **including the per-frame uploads** (3 `sceGuSetMatrix`, n `sceGuBoneMatrix`, the lights, the morph weights).
  Computing the bone matrices themselves is left out of every method (a port does that on the CPU in any case). One
  warm-up frame, then 3 runs of 8 frames; the median is shown, the parts are logged (`vertex_us`, `writeback_us`,
  `list_us`). The timer is `sceKernelGetSystemTimeWide`, as in every suite.
- **GE µs per 1000 vertices**: the GE's time to draw the frame, timed as the vertex formats: the frame's list baked
  once, passes per run chosen for about 250 ms, one warm-up, 3 runs up to `sceGuSync`, median.
- **total** = CPU + GE (here they run one after the other); **freed** = CPU of the scalar row − CPU of this row.
  In a real frame the CPU and the GE overlap, so the GE time only matters once it is the longer of the two.
- **The picture check**: each workload is first drawn once by the GE, and its pixels are kept. Every row must cover
  the same pixels (`mask_mismatch_px` up to 1% of the reference; the through-mode rows differ on a few dozen edge
  pixels). Colours are compared too: `colour_diff_px` counts pixels whose 5650 colour differs by more than ~6%; for
  the lit rows this checks the CPU lighting against the GE's. On screen `!` = mask or VFPU check failed, `c` =
  colours differ on more than 5% of the pixels.
- **What the CPU rows do not do**: they transform every submitted vertex, as the GE does; strips repeat each inner
  row of the mesh (5200 submitted, 2665 distinct). A port that transforms the distinct vertices once and draws
  indexed does about half the vertex work, but then pays the GE's indexed-draw cost (port geometry, I rows).
- **The VFPU loops are not software-pipelined**: one vertex at a time, so each vertex waits for its own latencies
  (vtfm4 10 cycles, vdot 7, vrcp 7). They show what a straightforward VFPU port of the scalar code gives, not the
  best a hand-scheduled loop could do. The s16/s8/u8 inputs are 1- or 2-byte aligned, which `lv.s` cannot load, so
  they go through GPRs (`lh`/`lb`/`lbu` + `mtv`) and `vi2f` scales them as the GE does (s16 / 32768, s8 and u8 /
  128). Outputs leave with `sv.s` into the cached buffer.

### The rows

| ID | Workload | Source vertex (bytes) | CPU / VFPU output (bytes) |
|---|---|---|---|
| **Tc, Tv, Tg** | transform: model-view-projection | s16 position (6) | float x, y, z (12) |
| **S1, S2, S4, S8** + c/v/g | skinning, 1 / 2 / 4 / 8 u8 weights per vertex (the GE has one bone matrix per weight; every vertex uses all n) | u8 weights + s16 position (8 / 8 / 10 / 14) | float x, y, z (12) |
| **L1** + c/v/g | lighting: 1 directional light + ambient, per-vertex colour | s8 normal + s16 position (10) | 8888 colour + float x, y, z (16) |
| **L4** + c/v/g | lighting: 1 directional + 3 point lights (attenuation 1 / (1 + 3 d²)) | s8 normal + s16 position (10) | 8888 colour + float x, y, z (16) |
| **M2, M4** + c/v/g | morphing, 2 / 4 targets (weights 0.6/0.4 and 0.4/0.3/0.2/0.1) | 2 / 4 s16 positions (12 / 24) | float x, y, z (12) |
| **Xc, Xv, Xg** | "the character": 4-weight skinning of position and normal + 1 directional light + transform | u8 weights + s8 normal + s16 position (14) | 8888 colour + float x, y, z (16) |

### Rebuild or cache

The rows **R64r / R64p, R256r / R256p, R1024r / R1024p** time the CPU only, per mesh of K = 64, 256 or 1024 vertices.
A frame is 8192 vertices: 128, 32 or 8 different meshes, each drawn as strips of 64 vertices (one draw each), each
with one of 8 model matrices.

- **r, rebuild:** every frame the CPU converts each mesh from a float source (position, normal, UV: 32 bytes per
  vertex, as a port keeps it) to the GE format (s16 position, s8 normal, u16 UV: 14 bytes), writes the cache back,
  and writes `sceGuSetMatrix` + the draws into the list: a port's per-frame "instance" step.
- **p, call list:** the same meshes converted once into vertex buffers and a command sub-list each; every frame the
  CPU writes `sceGuSetMatrix` + one `sceGuCallList`.

The screen shows µs per mesh and, on the p row, the ratio r / p. The log has `freed_us` = r − p per mesh. The check:
the data the rebuild rows convert must equal the prebuilt buffers byte for byte (`data differs` otherwise). The
source meshes (256 KB) do not fit the 16 KB data cache, so every frame reads them from RAM, as a port with many
meshes would.

### Results screen and log

Page 1: transform, skinning, lighting. Page 2: morphing, the character, rebuild or cache. Each row: ID, workload and
method, CPU, GE, total, freed (µs per 1000 vertices), and the check flag.

The log block `=== GEBENCH build N OFFLOAD ===` has the keep-clocks line of the other blocks, a line with the units
and the mesh, then the BIG SCENES columns (the GE timing of the vertex rows; zero for the rebuild rows), then
`variant;method;count;vtype_in;stride_in;vtype_out;stride_out;verts;meshes;draws;frames;cpu_us_0;cpu_us_1;cpu_us_2;cpu_us;vertex_us;writeback_us;list_us;ge_us_0;ge_us_1;ge_us_2;ge_us;total_us;freed_us;ratio;vfpu_err_px;vfpu_err_colour;drawn_px;reference_px;mask_mismatch_px;colour_diff_px;verdict`.
`count` is the bones, point lights, morph targets or vertices per mesh; `vtype_out` is what the GE draws (the
through-mode output for the c and v rows); `verts` is per frame (rebuild rows: per mesh); `cpu_us` and the GE
columns are µs per 1000 vertices (rebuild rows: µs per mesh). In PPSSPP's software renderer every check passes (VFPU
within 0.0002 px of the scalar path, masks within 0.15%, lit colours equal to the GE's); its timings are not results.

Results from a PSP-3008 at 333 and ARK "443" (all 36 rows passed on the console too):
[report, offload](../docs/REPORT.md#offload-cpu-vs-vfpu-vs-ge-m).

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
- `=== GEBENCH build N TEXTURE FORMATS ===` (build 9 and later): the same header lines and columns as BIG SCENES,
  plus `variant` and `correctness` at the end (see "Texture formats").
- `=== GEBENCH build N PORT GEOMETRY ===` (build 10 and later): the same header lines and BIG SCENES columns, plus
  the columns listed under "Port geometry".
- `=== GEBENCH build N VERTEX FORMATS ===` and `=== GEBENCH build N VERTEX PRECISION ===` (build 11 and later): see
  "Vertex formats".
- `=== GEBENCH build N OFFLOAD ===` (build 12 and later): see "Offload: CPU vs VFPU vs GE".

`mtris` values are million triangles per second, `mpix` million pixels per second; `ms` values are the duration of
each timed run. The main table, sampler and cost model blocks have not changed since build 6, and the BIG SCENES
block since build 8, the TEXTURE FORMATS block since build 9, the PORT GEOMETRY block since build 10 and the VERTEX FORMATS
and VERTEX PRECISION blocks since build 11, so their logs can be compared across builds.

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
| [bigscene.c](bigscene.c) | Big scenes: large textures, mipmaps, texture switching, the GTA-like frame; the shared measurement |
| [texformats.c](texformats.c) | Texture formats: palettes, bind cost, the mipmap cache, LOD modes, every texel format |
| [portgeom.c](portgeom.c) | Port geometry: indexed vs plain, flush correctness, sprites, alpha test, CPU cost per call, guard band |
| [vtxformats.c](vtxformats.c) | Vertex formats: s8/s16/f32 positions, one component at a time, RAM, through mode, the precision page |
| [offload.c](offload.c) | Offload: the same vertex work on the CPU's FPU, the VFPU (inline assembly) and the GE; rebuild vs cached list |
| [report.c](report.c) | On-screen tables and the log file |
| [screen.c](screen.c) | Frame-buffer display, the SQUARE view, screenshots |
| [stallfix.c](stallfix.c) | Linker wraps for the firmware's stall-address quirk |
