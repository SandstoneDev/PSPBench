# PSP hardware benchmarks: full report

**English** · [Русский](REPORT.ru.md)

Measured in December 2026 on one PSP-3008. Section 10 repeats five of the benchmarks on a PSP-1000; section 11
(CMPBENCH, compression) and section 12 (profiling: PROFV2, PROFGE, PROFK) ran on both.
Tags used in this report:

| Tag | Meaning |
|---|---|
| **[M]** | Measured by us on the console |
| **[S]** | Taken from a cited source |
| **[I]** | Our inference |

Every [M] number comes from the console. The PPSSPP emulator was used only to check that a program
starts, because its timing is not real. For example, it reported 16.48 M triangles/s for every GE test.

## 1. The question

Sony advertised that the PSP draws "33 million polygons per second". We wanted to know two things.
Is that real? And how close can a homebrew program get?

Where the number comes from [S]:

- **29 July 2003, PlayStation Meeting, Tokyo.** The spec sheet said "T&L max 33M polygon/sec" and gave a
  664 Mpixel/s fill rate. The press reported it ([PC Watch, 4 Aug 2003](https://pc.watch.impress.co.jp/docs/2003/0804/kaigai009.htm)).
  We found no Sony press release that carries the number.
- **August 2004, Hot Chips 16** (a Sony Corp / Sony LSI Design / SCEI presentation, slide 7, "Performance(@166MHz)"):
  - Geometry: 35M polygons/sec
  - Rendering setup: 35M polygons/sec
  - Pixel fill rate: 664M pixels/sec
  - Surface tessellation (16×16): 58K patches/sec

  [PDF](https://old.hotchips.org/wp-content/uploads/hc_archives/hc16/3_Tue/8_HC16_Sess8_Pres1_bw.pdf).
- Sony never showed a demo that reaches these figures. They are peak rates per clock:
  166 MHz / 35M ≈ 4.7 GE clocks per polygon [I].
- The best homebrew measurement we found is from 2006, by chp on the ps2dev forums: 13.67 M vertices/s,
  described as "nowhere close to 35M" [S].

Answer: **yes, it is real.**
- Geometry: 34.3 M/s, 98% of Sony's 35M.
- Visible triangles: 32.7 M/s, the 33M figure.
- Bezier tessellation: 96% of 58K patches/s.
- With ARK's "443" overclock profile (measured: 453–454 MHz) the GE speeds up as well: 44.8 M/s *visible* triangles
  (vertices in RAM).

## 2. Test setup

| | |
|---|---|
| Console | PSP-3008, motherboard TA-095v2 (09g), firmware 6.61 (shipped with 6.35), region EU |
| Custom firmware | ARK. Its active settings file is `PSP/SAVEDATA/ARK_01234/SETTINGS.TXT`: `cpuclock:333`, `mscache:16k` |
| Memory card | KIOXIA microSDXC 64 GB, UHS-I U1, in an unbranded microSD → Memory Stick PRO Duo adapter (marking OS-0003MS). FAT32, 32 KiB clusters |
| Clocks | 333/166 MHz, confirmed with a fixed 5-cycle loop: 30 238 µs per 2M iterations ≈ 331 MHz. ARK "443": 22 066 µs ≈ 453 MHz; MEBENCH's instruction chains measured 454.0 MHz on both cores |
| Second console | PSP-1000, motherboard TA-081v2 (01g), firmware 6.61 with ARK-5, 32 MB of RAM (section 10) |
| Toolchain | pspdev. GEBENCH, MSBENCH, MEMBENCH, GESAMPV, POWERBENCH, MEMMAP, PROFV2 and PROFGE run in user mode only. MEBENCH and CMPBENCH call kernel mode through ARK's kubridge only with their flag files (sections 7, 11); PROFK1 and PROFK2A always do (section 12.3) |

## 3. GEBENCH: Graphics Engine throughput

### How it measures

1. A grid of triangle strips is generated once.
2. The draw commands are recorded once into a display list.
3. That list is run many times, and the time is measured until the GE reports it has finished (`sceGuSync`).
4. Triangles are counted as vertices − 2 per strip; there are no degenerate triangles.
5. After each test the CPU reads the frame back and counts drawn pixels ("coverage"). This proves the
   triangles really reached the screen. A test whose triangles are all culled must show 0 coverage.
6. Each test runs 3 times; the tables show the best.

### Test formats in plain words

| ID | Bytes per vertex | What a vertex holds | Notes |
|---|---|---|---|
| A, B, B1, J*, AR, BR, B1R | 6 | position only: x, y, z as 16-bit integers | no texture, no colour, no normal |
| C | 8 | texture coordinates (2 × 8-bit) + position | 32×32 8-bit texture with palette |
| D, D8, G, H, T1–T4 | 10 | texture coordinates + 16-bit colour (5551) + position | the SP-P engine's format |
| E, F | 36 | texture coordinates, colour, normal and position as 32-bit floats | F adds one directional light |

Tests by what they draw:

- **A:** every triangle faces away from the camera and is culled after transform. Nothing reaches the screen.
  This isolates the geometry stage Sony measured.
- **B:** visible triangles of 2 pixels. **B1:** visible triangles of 0.5 pixel, filling a 120×64 px area.
- **J4 / J8 / J16:** triangles of 8 / 32 / 128 pixels. These show where pixel fill becomes the limit.
- **G:** test D drawn through a 16-bit index array. **H:** test D with vertices in main RAM instead of VRAM.
- **D8:** test D with a 32-bit frame buffer and depth test.
- **…R** (AR, BR, B1R): vertices in main RAM.
- **T1–T4:** a 256×256 texture that does not fit the 8 KB texture cache, in VRAM or RAM, crossed with vertices in VRAM or RAM.

### Results, million triangles per second [M]

| Test | 333/166 | ARK 443 |
|---|---|---|
| A: geometry only, vertices in VRAM | 34.33 (other launches: 33.91, 32.72*) | 44.84 |
| **AR / BR / B1R: vertices in RAM, culled / 2 px / 0.5 px** | **32.72 / 32.72 / 32.72** | **44.84 / 44.84 / 44.84** |
| B: 2 px, vertices in VRAM | 22.67 | 31.43 |
| B1: 0.5 px, vertices in VRAM | 29.29 | 40.54 |
| C: 8-byte vertex + texture | 16.84 | 23.32 |
| D: 10-byte vertex + texture, vertices in VRAM | 15.72 | 21.77 |
| H: D with vertices in RAM | 20.45 | 28.03 |
| D8: D + 32-bit frame buffer + depth | 15.32 | 21.22 |
| E: 36-byte float vertex + texture | 10.46 | 14.51 |
| F: E + one directional light | 10.62 | 14.74 |
| G: D with 16-bit indices | 7.92 | 10.99 |
| J4 / J8 / J16: 8 / 32 / 128 px triangles | 16.0 / 6.75 / 2.73 | 22.2 / 9.40 / 3.78 |
| T1 / T2 / T3 / T4 (placement, below) | 10.50 / 14.57 / 10.19 / 9.23 | 14.53 / 20.10 / 14.15 / 12.75 |

\* 32.72 is the build 6 launch that the 443 column is compared with; both were run on the same console the same day.
Build 7 (the published source in [gebench/](../gebench/), split into modules) reproduced build 6 at 333 to within 0.19% on
every row of the main table and the cost model (A = 32.72, B = 22.67, Bezier 16×16 = 55.7 K patches/s) [M].
Screenshots: [333](../screenshots/gebench/psp3008_b7_main_table_333.png), [443](../screenshots/gebench/psp3008_b6_main_table_443.png).

Texture and vertex placement (10-byte vertex, 256×256 texture) [M]:

| texture \ vertices | in VRAM | in RAM |
|---|---|---|
| in VRAM | 10.50 | **14.57** |
| in RAM | 10.19 | 9.23 |

What this shows:

- **Sony's geometry figure is real:** 34.3 M/s is 98% of 35M.
- **Visible triangles reach 32.7 M/s with vertices in main RAM.** The culled, 2-pixel and 0.5-pixel tests all give
  exactly 32.72, so drawing tiny triangles costs nothing extra. The limit is fetching ~5 GE clocks' worth per
  vertex from RAM [I].
- **Placement matters more than anything else in this table.** Put vertices and textures in different memories:
  textures in VRAM with vertices in RAM was 58% faster than both in RAM. The GE fetches both over the same buses.
- **With ARK's "443" overclock the GE scales too.** The CPU timing loop went from 30 238 to 22 080 µs (×1.370).
  - Every test with vertices in VRAM scaled ×1.380–1.392, so the GE ran at about 230 MHz.
  - Every test with vertices in RAM (AR, BR, B1R, H) scaled exactly ×1.370, the same as the CPU loop.
  - Visible 2-pixel and 0.5-pixel triangles with vertices in RAM reached **44.84 M/s**, again identical to the culled test.
  - The coverage check matched the stock run to the hundredth, so the picture stayed correct.
  - An earlier version of this report said test A scaled only ×1.31. That compared 44.84 with the 34.33 launch.
    Against the build 6 launch (32.72) it is ×1.370, like the other RAM-limited tests.
- Indices halve the speed. A 32-bit frame buffer with depth cost only 2.5% on tiny triangles.

### GE cost model [M]

Measured on visible 2-pixel triangles. For the lighting, skinning and morphing rows, vertices are in VRAM, and the
cost is the difference against a base measured under the same conditions.

| Feature | Cost |
|---|---|
| One draw call | ≈ 0.2 µs. Strips of 2 / 8 / 32 / 240 triangles run at 7.1 / 18.4 / 30.3 / 32.7 M/s |
| Lighting: 1 / 2 / 4 directional lights | +17 / +20 / +29 ns per vertex |
| Lighting: 1 point light or 1 spot light | +87 ns per vertex |
| Skinning with 1 / 2 / 4 / 8 weights | +21 / +61 / +145 / +315 ns per vertex |
| Morphing with 2 / 4 / 8 targets | +13 / +38 / +94 ns per vertex |
| Uploading a model matrix before a draw | 0.10 µs |
| Rebinding a texture before a draw | 0.22 µs |
| Loading a 256-colour palette + rebinding | 1.03 µs |
| **Bezier patch, 16×16 tessellation** | **55.7 K patches/s = 28.5 M triangles/s** (Sony: 58K) |
| Bezier patch, 4×4 tessellation | 399 K patches/s = 12.8 M triangles/s |

At ARK "443" every row of the cost model got ×1.37–1.39 faster, and the per-item costs shrank by the same factor:
a draw call costs 0.16 µs, a point light +64 ns per vertex, a CLUT load 0.74 µs, and Bezier 16×16 reaches
**76.6 K patches/s**. So the overclock does not change *which* feature is expensive, only the clock.
Screenshots: [333](../screenshots/gebench/psp3008_b7_ge_cost_model_333.png), [443](../screenshots/gebench/psp3008_b6_ge_cost_model_443.png).
The sampler validation passed at 443 as well ([screenshot](../screenshots/gebench/psp3008_b6_sampler_validation_443.png)). [M]

### Big scenes: large textures and a GTA-like frame [M]

The tests above use tiny triangles without textures. A real open-world game draws big textured triangles with dozens of
textures, far larger than the GE's 8 KB texture cache. GEBENCH build 8 adds 46 such tests
([gebench/README.md](../gebench/README.md#big-scenes)).

Unless a row says otherwise, each test:
- fills 87.8% of the screen with whole layers of 128-pixel triangles;
- keeps textures and vertices in main RAM;
- uses bilinear filtering, swizzled textures and a 16-bit frame buffer.

The result is million pixels drawn per second (Mpix/s). In every test the frame read back had exactly the expected coverage.
Screenshots: [333](../screenshots/gebench/psp3008_b8_big_scenes_333.png), [443](../screenshots/gebench/psp3008_b8_big_scenes_443.png).

**Texture format** (256×256 unless noted), Mpix/s:

| Texture | 333 | 443 |
|---|---|---|
| none (flat colour) | 514 | 712 |
| 8-bit CLUT (T8) 32×32, 1 KB: fits the cache | 510 | 706 |
| 4-bit CLUT (T4), 32 KB | 360 | 499 |
| 8-bit CLUT (T8), 64 KB | 270 | 375 |
| T8 in VRAM | 289 | 400 |
| 16-bit (5650), 128 KB | 89 | 124 |
| 32-bit (8888), 256 KB | 49 | 68 |
| 8888 in VRAM | 73 | 101 |
| DXT1, 32 KB (cannot be swizzled) | 43 | 59 |
| T8, linear layout (not swizzled) | 152 | 211 |
| 8888, linear layout | 17 | 24 |

**Minification**, T8 256×256, Mpix/s at 333 (what a distant surface does):

| Texels per pixel | no mipmaps | with mipmaps |
|---|---|---|
| 1 | 270 | 143 (bilinear) / 206 (nearest) |
| 2 | 179 | 349 |
| 4 | 23 | 510 |
| 8 | 6 | 510 |

**Triangle size**, Mpix/s at 333, T8 256×256 / no texture:
- 32 px: 225 / 410;
- 128 px: 270 / 514;
- 512 px: 219 / 548;
- 2048 px: 184 / 416.

**Texture switching:** 128×128 T8 textures, 32 triangles per draw.
- One texture bound once: 285 Mpix/s.
- The same texture rebound before every draw: 191.
- 8 or 64 different textures in turn: 191.
- Each rebind costs ≈ 7 µs (5 µs at 443), whether or not the texture changed: libgu's `sceGuTexImage` flushes the
  texture cache, so the cost is the refill, not the number of textures.

**State** on the T8 256×256 test:
- 50% blending: 270 (free);
- depth test + write: 270 (free);
- fog: 158 (−41%);
- 32-bit render target: 265 (−2%).

**GTA-like frame:**
- 480×272, 30 144 triangles (40% of them facing away and culled), 944 draws, overdraw 2.5.
- Ground of 2000-pixel triangles plus bands of 128, 32, 8 and 2-pixel triangles.
- 40 swizzled 128×128 T8 textures with mipmaps, bilinear.
- Depth test, fog, ~14% blended draws, 10-byte vertices in RAM.
- The parameters are listed at the top of [gebench/bigscene.c](../gebench/bigscene.c).

| GTA-like frame | 333 | 443 |
|---|---|---|
| textures in RAM | **3.66 ms** (273 frames/s) | 2.65 ms (377) |
| 32 of 40 textures in VRAM | 3.46 ms | 2.51 ms |
| no mipmaps | 4.78 ms | 3.45 ms |

Every big-scene test scaled ×1.38–1.40 at 443.

What this shows:
- **The 8 KB cache itself is not the problem; texture format and layout are.**
  - A texture that fits the cache costs nothing.
  - A swizzled 256×256 4-bit or 8-bit CLUT texture costs 30–47% of the fill rate.
  - 16-bit costs 83%, 32-bit 90% and DXT1 92%.
  - Use 4/8-bit CLUT textures, swizzled.
- **Mipmaps are mandatory for anything seen from a distance.**
  - Without them, 4 texels per pixel is 22× slower than with them, and 8 texels per pixel 83× slower.
  - With mipmaps a distant surface fills as fast as a flat colour, because the small levels fit the cache.
- **At exactly 1 texel per pixel, mipmapping cost 24% (nearest) to 47% (bilinear)** in this test.
  The texture-format tests below show why: with more than one level bound, the cache is split between levels.
- **Always swizzle.** The linear layout is 44% (T8) to 65% (8888) slower.
- **Textures in VRAM help** 7% for T8 and 50% for 8888: the more bytes per texel, the more the bus matters.
- **Rebinding a texture costs ~7 µs per draw.** Sort draws by texture and don't rebind a texture that is already bound.
- **Blending and the depth test were free here; fog cost 41%** on a fill-bound textured surface.
- **Peak flat fill is 548 Mpix/s** (512-pixel triangles), 83% of Sony's 664 Mpixel/s; 760 at 443.
  Very large triangles (2048 px) were slower again, with and without texture.
- **The GE side of a GTA-like frame is small.** It takes 3.7 ms, 11% of a 30 fps frame. [I] At 333, what limits such a
  game is the CPU (culling, building the lists, animation, streaming) and the texture choices, not the GE's fill rate.
  Dropping mipmaps alone makes the frame 31% slower.
- Limits of this test: the frame is synthetic. Real games have bigger and more varied textures, alpha-tested foliage and
  extra passes. It shows the order of magnitude and which choices matter, not a real game's frame time.

### Texture formats, palettes and binding [M]

GEBENCH adds 56 more texture tests, triggered by RIGHT at boot ([gebench/README.md](../gebench/README.md#texture-formats)).
They answer the questions the big-scene results raised. The setup is the same as above (T8 256×256 at 1 texel per pixel,
87.8% of the screen) unless noted. The binding and palette rows use 128×128 T8 textures, 32 triangles per draw, and 448
draws per timed pass. Coverage matched in every row. Every row scaled ×1.38–1.39 at 443.
Screenshots: [333](../screenshots/gebench/psp3008_b9_texture_formats_333.png), [443](../screenshots/gebench/psp3008_b9_texture_formats_443.png).

**Binding a texture: the cost is the cache flush, not the commands.** Extra cost per draw at 333:

| How the texture is bound before every draw | µs per draw |
|---|---|
| `sceGuTexImage` (address, width, size + one TFLUSH) | 6.6 |
| the same commands written by hand | 6.6 |
| a prebuilt bind packet run with CALL | 6.6 |
| `sceGuTexMode` + `sceGuTexImage` (two TFLUSHes) | 6.1 |
| new address and size, **no** TFLUSH | 0.13 |

- Fewer commands and pre-built packets change nothing; a second TFLUSH costs nothing either. What costs ~6.5 µs is
  starting over with an empty texture cache.
- Without a TFLUSH the switch is almost free, but the GE may then draw texels of the previous texture that are still in
  the cache. We did not check the picture, so treat this as an open question, not a trick. [I]

**Palettes (CLUT):**

| Per draw | µs per draw |
|---|---|
| reload a 256-colour 32-bit palette | 1.28 |
| reload a 256-colour 16-bit palette | 0.72 |
| switch between 32 sixteen-colour palettes already on the chip (CSA field, T4) | **0.007** |

- The palette format does not change the fill rate: T8 with a 16-bit or a 32-bit palette both fill at 270 Mpix/s.
- A T4 texture can switch between up to 32 palettes for free.

**Why mipmaps cost 46% at exactly 1 texel per pixel**, T8 256×256, Mpix/s at 333:

| Setting | Mpix/s |
|---|---|
| one level (MXL 0) | 270 |
| two levels, automatic level choice | 145 |
| two levels, non-mipmap LINEAR filter | 145 |
| two levels, level fixed to 0 | 145 |
| 32×32 texture (fits the cache), one level / two levels | 510 / 510 |

- The filter and the level choice don't matter. As soon as more than one level is bound, a texture that does not fit
  the cache gets slower, and a texture that fits does not.
- That matches the GE documentation: with more than one level the texture cache is split between even and odd levels,
  so level 0 has half of it. The cause is now confirmed by measurement.
- At 2 texels per pixel, choosing the level on the CPU and binding it alone gave exactly the same speed as automatic
  mipmapping (350).

**LOD bias:**
- At 1 texel per pixel with mipmaps, a bias of +0.5 (or +1, a fixed level 1, or slope mode) gives **422 Mpix/s**.
  That is +56% over no mipmaps (270) and 2.9× the unbiased mipmaps (145).
- The price is sharpness: the GE samples the half-size level.
- A bias of +0.25 changes nothing.
- These rows measure the fill rate of a fixed setup (an orthographic view). They do not say which bias a 3D scene
  needs: in perspective, the GE's automatic level with bias 0 is already about 2.2 levels blurrier than 1 texel per
  pixel, so +0.5 on top would blur it further. Set the bias as in
  [Mipmaps on hardware](#mipmaps-on-hardware-which-level-the-ge-picks-m) below.

**Mip chain length:**
- Ending the chain at 16 px or continuing it to 2 px, with GIM-style padding of small levels, made no difference at
  8 texels per pixel: both ran at 510.

**More formats**, 256×256 in RAM, Mpix/s at 333:

| Format | Mpix/s |
|---|---|
| 4444 / 5551 / 5650 (16-bit) | 89 / 83 / 89 |
| T16 / T32 (16- and 32-bit indexed) | 89 / 49 |
| DXT1 / DXT3 / DXT5 | 43 / 40 / 40 |
| DXT1 in VRAM | 35 |
| DXT1 32×32 (fits the cache) | 510 |

- Speed follows bytes per texel. DXT is the slowest format here, and putting it in VRAM makes it slower still.
- DXT saves memory, not time.

**Other rows:**
- Texture in VRAM with blending and depth test on: T8 270 → 284 (+5%), 32-bit 52 → 72 (+39%).
- The CLUT in RAM changes nothing. Blending and depth test remained free.
- Trilinear filtering (LINEAR_MIPMAP_LINEAR) cost exactly the same as LINEAR_MIPMAP_NEAREST at 1, 2 and 4 texels per
  pixel: 145 / 350 / 510.
- A 480-pixel-wide texture can only be stored linearly: 63 Mpix/s. Padded to 512 and swizzled: 145 (+129%).
- MODULATE, DECAL, REPLACE, ADD, RGB or RGBA, colour doubling and a texture offset all cost nothing.

What this changes:
- **Bind each texture once and sort draws by texture.** Each bind costs a cache refill of ~6.5 µs, however you write it.
- **Put several palettes on chip and switch them by CSA** instead of reloading a palette per draw.
- **Mipmaps on big textures are only free when they are actually minified.** Close-up surfaces lose 46%. Bind a
  single level for near objects that are fill-bound, and set one global LOD bias from the projection (next section),
  not +0.5.
- **Trilinear filtering is free**, so use it whenever you use mipmaps.
- **Pad non-power-of-two textures and swizzle them.**
- **Avoid DXT for speed.**

### Mipmaps on hardware: which level the GE picks [M]

These numbers come from ASSETBENCH, the benchmark of our asset pipeline (SandstonePSPAssets, not public yet), builds 2
and 3 on the same PSP-3008 at 333 and at ARK "443". The probe is a plane textured with one solid colour per mip level
and LINEAR_MIPMAP_LINEAR, so every pixel shows the GE's fractional level. Controls: a constant level 0 read 0.00, a
constant level 2 read 2.02.

**The rule for the automatic level (`GU_TEXTURE_AUTO`):**

    level = log2(w · d) − 5.68 + bias

- w is the view-space depth; d is the triangle's texel density, texels per world unit (texture size × repeats per unit).
- 4 texture sizes (32 to 256) × 3 UV densities: the offset was −5.654 … −5.701, mean −5.680, standard deviation
  0.015, and the slope in log2(w) ≈ 1.0.
- **TEXSCALE and the UV format don't matter:** f32 UVs, f32 with TEXSCALE 4 and u16 with TEXSCALE 16 gave identical
  rows, and so did 2, 32 or 512 triangles and s16 positions through a scaled matrix.
- **The view angle doesn't matter:** the GE ignores foreshortening, so a grazing floor gets the same level as a wall at
  the same depth.
- The bias is a plain offset: bias −1 moved the level by exactly −1.00.
- Slope mode (`GU_TEXTURE_SLOPE`) follows a different rule, log2(w · slope) + 1.07 + bias, without the texel density.

**What it means:**
- One texel per pixel on a surface facing the camera is level log2(w · d / f_px), with f_px = (screen height / 2) /
  tan(fovy / 2), the focal length in pixels. **With bias 0 every texture is 5.68 − log2(f_px) levels blurrier than
  that: about 2.2 levels** at fovy 60 on the 272-pixel screen (f_px = 235.6).
- **One global bias fixes every texture:** bias = 5.68 − log2(f_px), which is −2.2 at fovy 60. Only fovy 60 was
  measured; the formula for other fovy is derived from the rule [I].
- If grazing ground shimmers, add up to +0.5 back for it, since the GE does not account for foreshortening [I].
- Cost, in a city scene at 333: a per-texture bias sharper than the rule (−1.8 … −4.25) cost +2…6% of GE time
  (39.2 → 39.9, 40.6 → 43.1, 44.2 → 45.0 ms in three camera poses). The rule is less sharp, so it should cost no
  more [I]. Level 0 everywhere cost +11…39% (+4.8 … +15.8 ms): keep the mipmaps and fix the bias.
- **PPSSPP picks the level from screen-space derivatives,** so on the emulator textures look sharp with bias 0 and
  none of this shows.
- GEBENCH's LOD-bias rows above stay valid as fill-rate measurements; only the advice to use +0.5 is replaced by this
  rule.

**More from ASSETBENCH**, GE time of the same city scene with naive assets (textures in RAM, linear, 256-colour 32-bit
palettes), street pose at 333:

| Change | GE time |
|---|---|
| texels in VRAM | −54% |
| texels swizzled | −35% |
| both, plus a 16-bit palette | −58% |
| the 16-bit palette alone | −1.6% |

- The palette size does not matter; where the texels live and how they are laid out does.
- **Build the frame's list as `GU_SEND` and enqueue it once:** the CPU time to build the list halved against
  `GU_DIRECT` (8.5 → 3.1 ms, 1.25 → 0.46 µs per draw, at "443"), with an identical frame. In `GU_DIRECT` libgu moves
  the GE stall address, a kernel call, on every CALL and PRIM; that is the likely cause [I].
- **Split only the ground into small triangles,** not every mesh. Big triangles that cross the GE's guard band near
  the camera are dropped, so they are split; but only geometry that can come near the camera needs it. Splitting the
  ground alone drew 84 k fewer triangles: GE time −31% (28.4 → 19.5 ms in the street pose at "443"), frame −29%.
  The other meshes must then stay away from the camera, or be clipped on the CPU.

### Port geometry: indices, sprites, CPU cost per call [M]

GEBENCH adds 97 tests aimed at people porting games ([gebench/README.md](../gebench/README.md#port-geometry)). To run
them, hold LEFT at boot. The results fill two pages: [333 p1](../screenshots/gebench/psp3008_b10_port_geometry_333_p1.png),
[333 p2](../screenshots/gebench/psp3008_b10_port_geometry_333_p2.png), [443 p1](../screenshots/gebench/psp3008_b10_port_geometry_443_p1.png),
[443 p2](../screenshots/gebench/psp3008_b10_port_geometry_443_p2.png). Every timed row scaled ×1.37–1.39 at 443.

**Indices: never use them.** The mesh is the same grid in every row, 2-px visible triangles, M triangles/s (M vertices/s)
at 333:

| Drawn as | 6-byte vertices in RAM | in VRAM | 10-byte SPP vertices in RAM | in VRAM |
|---|---|---|---|---|
| triangle strips | **32.7** (33.0) | 22.7 (22.9) | **20.5** (20.6) | 15.7 (15.9) |
| triangle list, no indices | 11.0 (33.1) | 9.8 (29.5) | 6.9 (20.7) | 6.5 (19.6) |
| u16 indexed strips | 5.1 (5.1) | 9.0 (9.1) | 4.9 (4.9) | 7.9 (7.9) |
| u16 indexed list | 1.7 (5.2) | 3.5 (10.4) | 1.6 (4.9) | 3.0 (9.1) |
| u8 indexed list | 1.8 (5.4) | 3.6 (10.8) | 1.7 (5.1) | 3.2 (9.5) |

- **The GE processes every vertex it is given and reuses none.** A triangle list costs exactly 3 vertices per
  triangle at the same vertex rate as strips (33 M vertices/s from RAM). A strip costs 1 vertex per triangle.
- **Indices make each vertex 4–6× slower:** 5 M vertices/s with vertices in RAM, 9–11 M from VRAM, whether the indices
  are u8 or u16. An indexed list was 19× slower than strips with the same vertices in RAM.
- [I] An indexed fetch is a random access instead of a stream. The RAM access cost dominates, which is why indexed
  rows are the only ones where VRAM beats RAM.
- With 32-px triangles the gap narrows (strips 12.8, list 10.7, indexed 1.7 M/s in RAM) because pixel fill starts to
  limit, but indices stay 6–7× slower.
- Practical rule: convert models to non-indexed strips offline. Even a list without indices beats any indexed form.

**Texture switch without TFLUSH is not a trick.** In all three checks the picture was wrong: every pixel was still
drawn from the old texture's cached texels (114 305 of 114 305 pixels differed from the reference). Those checks
covered a same-size texture, a different size, and new data at the cached address. The time saved (6.6 → 3.7 ms per
448 draws) is not usable. Flush after every texture change.

**Sprites (`GU_SPRITES`) for 2D, UI and particles**, M rects/s at 333, textured and blended:

| Rect size | GU_SPRITES | triangle list | one strip per rect |
|---|---|---|---|
| 8×8 | **6.67** | 3.41 | 2.15 |
| 16×16 | 1.99 | 2.00 | 1.55 |
| 64×64 | 0.081 | **0.101** | 0.100 |

- For small rects (particles, text glyphs) sprites are 2× a triangle list and 3× one draw per rect.
- At 16×16 all methods hit the fill limit (~510 Mpix/s).
- For large rects (64×64) sprites were 20% *slower* than triangles (332 vs 414 Mpix/s). [I] The rectangle rasteriser
  fills big areas less efficiently.
- Through mode (2D) and 3D transform gave identical results.

**Alpha test, blending, stencil and fog:**
- Alpha test, alpha blending, both together, and alpha test with depth all ran at exactly 278 Mpix/s, the same as
  neither. Use the alpha test for cutouts (foliage, fences) freely.
- Stencil test + write was free (458 = 458 on an 8888 target).
- **Fog is free without a texture** (514 vs 514). The −41% measured earlier only happens on textured surfaces.
- A 32-bit target costs 11% on untextured fill (458 vs 514).

**CPU cost of building the display list** (the list is built, never sent; µs per call at 333):

| Call | µs |
|---|---|
| `sceGuDrawArray` | 0.19 |
| `sceGuTexImage` / `sceGuTexMode` | 0.22 / 0.17 |
| `sceGuClutLoad` / `sceGuEnable` / `sceGuColor` | 0.09 / 0.12 / 0.18 |
| `sceGuCallList` (a prebuilt 32-draw packet) | 0.11 |
| `sceGumMatrixMode` + `LoadIdentity` + `Translate` + `RotateXYZ` | **18.2** (18.9 with `sceGumUpdateMatrix`) |
| one object the libgu way: matrix + bind + draw | **19.4** |
| one object as a CALL to a prebuilt packet | **0.12** |

- **The gum matrix stack is the CPU cost.** One translate + rotate per object costs 18 µs on the CPU. That is ~160× more
  than everything else for that object, and 1000 objects would take 18 ms of a frame.
  [I] `sceGumRotateXYZ` in the plain libpspgum uses software sine and cosine.
- The fix: build object matrices yourself (VFPU, or precomputed for static objects) and upload them with one
  `sceGuSetMatrix`. Or bake static objects into packets once and `sceGuCallList` them: 0.12 µs per object.
- Every other `sceGu*` call is cheap at 0.1–0.2 µs.

**Cost model with vertices in RAM** (closing an open question). Extra ns per vertex, RAM / VRAM (VRAM from the cost
model above):

| Feature | RAM | VRAM |
|---|---|---|
| 1 directional light | 21 | 17 |
| 1 point light | 100 | 87 |
| skin 1 / 2 / 4 weights | 31 / 74 / 159 | 21 / 61 / 145 |
| morph 2 / 4 targets | 14 / 42 | 13 / 38 |

The same features cost the same order of time. Vertices in RAM stay faster overall, because the base rate is higher:
29.6 vs 20.9 M/s with normals.

**Big triangles and the near plane:**
- A quad 20× the screen (corners past ±4096 px) drew **nothing**. The GE discards any primitive that leaves its 4096-px
  guard band; it does not clip it.
- A full-screen quad crossing the near plane covered 42.9% of the screen, where clipping would cover 57.1%. The GE does
  handle the near plane, but the visible part differs from a mathematically clipped one. [I]
- One full-screen quad filled at 470 Mpix/s; the same area as 128-px triangles filled at 515.
- Practical rule: tessellate big ground and wall polygons, or clip them on the CPU. Otherwise they vanish near the
  camera, as seen in a port's map: the sky shows through the road under the camera.

### Vertex formats: 8-bit, 16-bit and float [M]

GEBENCH build 11 adds 50 tests that change one vertex component at a time on one mesh. To run them, hold CROSS at boot
([gebench/README.md](../gebench/README.md#vertex-formats)). The mesh is the carpet of rows A and B: 15 360 triangles of
2 px in 64 strips, with the same pixels in every row. Measured on the PSP-3008 at 333 MHz (`cpu_loop_us` 30 290).
The results fill two pages: [table](../screenshots/gebench/psp3008_b11_vertex_formats_333.png),
[precision](../screenshots/gebench/psp3008_b11_vertex_precision_333.png); at ARK "443":
[table](../screenshots/gebench/psp3008_b11_vertex_formats_443.png), [precision](../screenshots/gebench/psp3008_b11_vertex_precision_443.png).

Rates are million **vertices** per second unless a row says otherwise (with these strips, M triangles/s ≈ M vertices/s × 0.99).

**Position only:**

| Position | Bytes | all culled, VRAM | visible 2 px, VRAM | all culled, RAM | visible 2 px, RAM |
|---|---|---|---|---|---|
| s8 | 3 | 33.0 | 20.2 | 20.0 | 20.0 |
| s16 | 6 | 33.0 | 22.9 | 33.0 | **33.0** |
| f32 | 12 | 31.1 | 21.4 | 29.4 | 29.2 |

- The geometry stage alone takes about 33.0 M vertices/s for s8 and s16 positions and 31.1 for float.
- **From main RAM, s16 vertices draw visible triangles as fast as culled ones (33.0)**, faster than from VRAM (22.9).
  [I] Vertex fetch from VRAM competes with the frame-buffer writes, which also go to VRAM. This repeats rows B and BR
  of the main table.
- **A bare s8 position (a 3-byte vertex) is slow from RAM:** 20.0 even when every triangle is culled. Inside an
  8-byte vertex, s8 costs nothing (row F8 below). [I] The 3-byte stride is the problem, not the s8 type.

**One component added to an s16 position**, vertices in VRAM. The change is measured against the s16 position alone:

| Added | Bytes | visible | change | all culled | change |
|---|---|---|---|---|---|
| nothing (s16 position) | 6 | 22.9 | | 33.0 | |
| u8 UV | 8 | 22.9 | 0 | 33.0 | 0 |
| u16 UV | 10 | 21.0 | −8.5% | 31.2 | −5.5% |
| f32 UV | 16 | 18.5 | −19% | 26.0 | −21% |
| 5650 / 5551 / 4444 colour | 8 | 22.9 | 0 | 33.0 | 0 |
| 8888 colour | 12 | 21.4 | −6.4% | 31.1 | −5.7% |
| s8 normal | 10 | 21.0 | −8.5% | 31.2 | −5.5% |
| s16 normal | 12 | 21.4 | −6.4% | 31.1 | −5.7% |
| f32 normal | 20 | 16.1 | −30% | 22.3 | −32% |
| 1 u8 skinning weight | 8 | 15.5 | −32% | 16.1 | −51% |
| 4 u8 skinning weights | 10 | 5.3 | −77% | 5.3 | −84% |

- The "all culled" columns show the vertex work alone (fetch and transform). The "visible" columns add triangle
  setup and pixels.
- Apart from the weights, the cost follows the vertex size, not the component type: every 8-byte layout ran at 22.9,
  12 bytes at 21.4, 10 bytes at 21.0, 16 at 18.5, 20 at 16.1. [I] 10 bytes is slower than 12, perhaps because it is not
  a multiple of 4.
- Skinning weights are transform work: one weight costs 51% even when every triangle is culled (identity bone
  matrices, lighting off).

**Full vertices** (UV + normal + position, all in one width), vertices in VRAM:

| Width | Bytes | visible, M triangles/s | all culled, M vertices/s |
|---|---|---|---|
| 8-bit: u8 UV, s8 normal, s8 position | 8 | **22.7** | 33.0 |
| 16-bit | 16 | 18.4 | 26.0 |
| float | 32 | 11.8 | 15.7 |

**With a texture** (T4 32×32, which stays in the texture cache), s16 position, visible, M triangles/s:
no UV 17.4, u8 UV 16.8, u16 UV 15.8, f32 UV 15.3.

**Through mode (2D)**, vertices in VRAM, the same pixels:
- triangle strips: s16 22.8, f32 21.6 M triangles/s;
- `GU_SPRITES` of 2×2 px: s16 26.6, f32 24.5 M vertices/s (13.3 and 12.2 M sprites/s).

**The vertex size rule holds on hardware.** Each component starts at a multiple of its own element size, and the
vertex size is rounded up to the largest element: an s8 position alone is 3 bytes, f32 UV + s16 position 16 bytes,
8888 colour + s16 position 12, s8 normal + s16 position 10. In all 50 rows the drawn pixels matched the reference
exactly (all-culled rows drew none), so every computed layout was right.

**Precision** (second page). Each object is quantized inside its own box, as a game chunk would be. Step and largest
3D error:

| Object | s8 step / max error | s16 step / max error | f32 max error |
|---|---|---|---|
| 2 m prop | 7.9 mm / 5.8 mm | 0.03 mm / 0.02 mm | 0.04 µm |
| 50 m chunk | 197 mm / 145 mm | 0.76 mm / 0.59 mm | 1.0 µm |
| 400 m area | 1575 mm / 1156 mm | 6.1 mm / 4.7 mm | 8.3 µm |
| terrain, two 50 m tiles | 339 mm / 193 mm | 1.3 mm / 0.73 mm | 0.12 µm |

- The s8 step is 1/254 of the box, the s16 step 1/65534.
- **Seams crack with s8.** Two terrain tiles, each in its own box, drawn next to each other: the s8 panel showed
  293 crack pixels along the seam (of 28 160 terrain pixels); s16 and f32 showed none.
- The GE also cuts float inputs to a 24-bit float before the transform [S]; this page does not measure that.

**At ARK "443"** (`cpu_loop_us` 22 064 against 30 290, ×1.373) every row scaled ×1.37–1.395, all 50 picture checks
matched again, and the precision page was identical. M vertices/s:

| Row | 333 | ARK "443" |
|---|---|---|
| s16 position, all culled, VRAM | 33.0 | 45.2 |
| s16 position, visible, VRAM | 22.9 | 31.8 |
| **s16 position, visible, RAM** | **33.0** | **45.2** |
| f32 position, visible, RAM | 29.2 | 40.7 |
| s8 position, visible, RAM | 20.0 | 27.8 |
| s16 + f32 normal, visible | 16.1 | 22.4 |
| s16 + 4 skinning weights, visible | 5.3 | 7.3 |
| full float vertex, visible (M triangles/s) | 11.8 | 16.4 |

The cost of each component stayed within one point of the 333 figures (for example u16 UV −8.4%, f32 normal −29%,
four weights −77%).

What this means:
- **Positions: s16, with the vertices in main RAM.** That reaches 33.0 M vertices/s for visible triangles.
- **UV: u8 (free) or u16 (−8.5%).** Avoid f32 UV.
- **Colour: 16-bit is free;** 8888 costs 6%.
- **Avoid float normals (−30%) and extra skinning weights** (one weight −32%, four −77%).
- **s8 positions only for small objects, inside a larger vertex.** Never as a bare 3-byte vertex from RAM, and never
  where two chunks must meet.

### Offload: CPU vs VFPU vs GE [M]

Ports are usually CPU-bound: the main CPU transforms, skins and lights vertices itself, or rebuilds the GE data of its
meshes every frame, while the GE waits. GEBENCH build 12 does the same vertex work three ways and times both chips
([gebench/README.md](../gebench/README.md#offload-cpu-vs-vfpu-vs-ge)). To run it, hold TRIANGLE at boot (R + TRIANGLE
keeps the clocks).

- **CPU (scalar):** plain C on the FPU. The CPU writes finished screen-space vertices, writes the cache back, and the
  GE draws them in through mode, the least GE work there is.
- **VFPU:** the same math in VFPU assembly, one vertex at a time (not software-pipelined), into the same buffer.
- **GE:** the CPU only writes the command list and the per-frame uploads (matrices, bone matrices, lights, morph
  weights); the GE reads the source vertices and does the work itself.

The mesh is a height field of 5200 vertices (5120 triangles of about 4.7 px), vertices and outputs in main RAM.
Numbers are **µs per 1000 vertices** at 333 (`cpu_loop_us` 30 236), the median of 3 runs. "GE" is the GE's time to
draw the frame; for the CPU and VFPU rows it is 36 µs (46 with a colour) of through-mode drawing.
Screenshots: [333 p1](../screenshots/gebench/psp3008_b12_offload_333_p1.png),
[333 p2](../screenshots/gebench/psp3008_b12_offload_333_p2.png), [443 p1](../screenshots/gebench/psp3008_b12_offload_443_p1.png),
[443 p2](../screenshots/gebench/psp3008_b12_offload_443_p2.png).

| Workload | CPU scalar | CPU VFPU | GE method: CPU | GE method: GE time |
|---|---|---|---|---|
| transform (model-view-projection) | 428 | 229 | 1.9 | 32 |
| skinning, 1 / 2 / 4 / 8 bones per vertex | 626 / 796 / 1143 / 1838 | 326 / 405 / 569 / 899 | 2.1 / 2.1 / 2.3 / 2.7 | 62 / 104 / 188 / 357 |
| lighting, 1 directional light | 1074 | 427 | 2.2 | 55 |
| lighting, 1 directional + 3 point lights | 2570 | 1018 | 2.5 | 272 |
| morphing, 2 / 4 targets | 633 / 880 | 357 / 505 | 2.0 / 2.0 | 46 / 73 |
| **"character": 4-bone skinning of position and normal + 1 directional light + transform** | **1978** | **844** | **2.6** | **261** |

**Rebuild or cache.** CPU µs per mesh, when a port converts each mesh from its float format to the GE format every
frame ("rebuild"), against converting it once and calling a prebuilt list with `sceGuCallList`:

| Mesh | rebuild every frame | prebuilt list | ratio |
|---|---|---|---|
| 64 vertices | 28.4 | 0.63 | ×45 |
| 256 vertices | 110 | 0.67 | ×165 |
| 1024 vertices | 434 | 0.81 | ×534 |

**Checks.** All 36 rows passed. The GE rows drew exactly the reference pixels; the CPU and VFPU rows (through mode)
differed on 24–36 edge pixels out of 23 600–27 000 (≤ 0.15%; the limit is 1%), with no colour differences, so the CPU
lighting matched the GE's. The VFPU output matched the scalar output within 0.0002 px. The rebuilt data matched the
prebuilt buffers byte for byte.

**At ARK "443"** (`cpu_loop_us` 22 064, both 454 MHz runs) every row was ×1.37–1.38 faster, CPU and GE alike: the
character costs 1442 / 614 / 1.9 + 190 µs, and rebuilding a 1024-vertex mesh 315 µs against 0.59.

What this means:
- **The VFPU halves the CPU cost** (×1.7–2.5), even with straightforward loops that are not hand-scheduled.
- **Giving the work to the GE removes nearly all of the CPU cost:** 1.9–2.7 µs per 1000 vertices remain, the command
  list and the uploads.
- **The GE itself is much faster at it:** its time is 5–19× less than the scalar CPU's and 2.5–8× less than the
  VFPU's. Its cost grows with the work (8 bones 357 µs, 3 point lights 272 µs), so the GE time matters once it is the
  longer side of the frame.
- [I] An example: 10 000 character vertices per frame cost 19.8 ms of scalar CPU, 8.4 ms of VFPU, or 0.03 ms of CPU
  plus 2.6 ms of GE. At 30 fps the scalar path alone takes 59% of the frame.
- **Cache meshes as prebuilt GE lists.** Rebuilding costs 0.42 µs per vertex every frame; a prebuilt list costs under
  1 µs per mesh, whatever its size.
- **Bone limit.** The GE holds 8 bone matrices (`sceGuBoneMatrix` 0–7) [S]. A RenderWare-style skin with more than
  8 bones has to be split into groups of triangles that use at most 8 bones each, with that group's matrices
  uploaded before its draw. [I]
- In a real frame the CPU and the GE run in parallel, so moving work to the GE frees the CPU at almost no cost to
  the frame as long as the GE stays the shorter side.

## 4. Measuring GE (GPU) load

No hardware counter for GE load exists [S]:
- the SDK's profiler only counts CPU events;
- SN ProDG Tuner shows GE waits only as kernel time;
- uOFW (the open-source firmware reimplementation) has no such register.

GEBENCH measures it instead [M]:

- A high-priority thread asks the GE driver for its state about 4,500 times a second with `sceGeDrawSync(1)`:
  drawing, waiting for the CPU, or idle.
- While the GE is drawing, `sceGeGetCmd(VADDR)` tells which mesh it is on. That gives GE time per mesh.

Checked against exact timing on the console:

| Case | True GE load | Sampler said |
|---|---|---|
| Idle | 0% | 0% |
| Fully busy | 100% | 100% |
| Half busy | 50.6–50.8% | 49.6–50.4% |
| Share of one mesh out of two | 58.0–58.1% | 57.2–58.5% |
| Cost of the sampler itself | — | 22.66 → 22.66 M/s (none) |

**Firmware quirk** [M]+[S]: `sceGeDrawSync(1)` never says "waiting for the CPU" for programs built with pspsdk.
- The firmware keeps the stall address exactly as the caller passed it. pspsdk passes the uncached form, `|0x40000000`.
- But it compares that value with the GE's 29-bit address register, so the two never match.
- The fix is three linker wraps that pass the 29-bit address (`gebench/stallfix.c`).
- Without the fix, a CPU-starved test read 100% "drawing"; with it, 99.8% "waiting".

Note: these states describe the GE's *command reader*, not the pixel unit. When the CPU starves the GE, the
reader waits almost all the time, even while the last triangles are still being drawn.

### 4.1 When polling is wrong, and what works instead (GESAMPV) [M]

GESAMPV is a separate validation program for the sampler (its source lives in
[SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools), next to the profiler module).
It compares three ways to get GE load in user mode with ground truth: the same draws baked into one list and
timed with the GE saturated. PSP-3008, 333/166.

| Case | Truth | Polling (`sceGeDrawSync(1)` = drawing) | Replay of the frame's lists |
|---|---|---|---|
| idle | 0% | 0% | — |
| saturated | 100% | 99.9% | — |
| 50% duty | 50.8% | 49.1% | — |
| CPU feeds small strips one by one | 14.8% | **0%** | 15.0% |
| same, fill-bound (big quads) | 46.5% | **0%** | 47.0% |
| mixed frame | 35.0% | 5.5% | 35.6% |

- **Polling is exact only when the GE is the bottleneck.** When the CPU feeds the GE draw by draw, it reads 0%
  although the GE is 15–47% busy: the command reader waits for the CPU while the pixel unit still works.
- **Replaying the frame's own display lists once** (context saved and restored, no CPU in the loop) is accurate to
  +0.15…0.91 points in all nine test cases over two runs (build 2: starved 15.51 vs 15.36%, fill-bound 47.07 vs 46.44%,
  mixed 36.00 vs 35.52%). Use it when you need the true GE share of a CPU-bound frame.
  Caveat: for frames made only of tiny draws the isolated cost per draw is noisy, so replay may read up to ~25% low.
- Heuristics on the command-shadow registers failed (93.6% against a truth of 14.8%; 88.0 against 15.4 in build 2).
- **Hardware facts found on the way:**
  - A SIGNAL interrupt fires when the command reader *fetches* it, up to 1.3 ms before the preceding primitives
    finish; FINISH fires at completion. Per-pass timings taken from SIGNALs are fetch times, not draw times.
  - The command reader runs about 1.35 ms (18–21 large draws) ahead of the rasterizer, in both runs, so GE time per mesh
    taken from the vertex address is wrong for fill-bound work.
  - For large fill-bound draws, sending them one at a time costs no extra (72.8 vs 74.9 µs).
  - One polling sample costs ≈23 µs of CPU, mostly two context switches: ~11% of the CPU at 4.6 kHz, 2.2% at 1 kHz.
    The GE's throughput does not change. Sample at 1 kHz.

## 5. MSBENCH: Memory Stick

Five runs: ARK's "Memory Stick speedup" cache at 16K, 8K, 4K and off. Each setting needs a reboot.
Full tables: [msbench/RESULTS.md](../msbench/RESULTS.md). [M]

| | 16K | 8K | 4K | off |
|---|---|---|---|---|
| open + close a file | 18.1 ms | 16.0 | 15.4 | 14.9 |
| open, 6 folders deeper | 27.5 ms | 22.6 | 20.3 | 17.8 |
| random 1 KB read | 2.47 ms | 1.81 | 1.49 | 1.47 |
| sequential 512-byte reads | 75 µs | 79 | 89 | 211 |
| sequential 1 MB reads | 16.2 MiB/s | 16.2 | 16.2 | 16.2 |

- **The card is not the limit.** The Memory Stick PRO bus maximum is 19.7 MB/s [S]. At 333 we get 17.0 MB/s (86%);
  at ARK "443" the same card gives 18.6 MiB/s = 19.5 MB/s, 99% of the bus. So the missing 14% at 333 is on the PSP side
  (clock-bound firmware/driver work), and a faster card cannot help.
- **Opening a file is the most expensive operation: 15–18 ms**, whether the file exists or not, the first time or the 160th.
- **Read 64–256 KB at a time into 64-byte-aligned buffers.** An unaligned buffer can be 6× slower.
- **Async reads only overlap with computation if you raise the read's priority** with `sceIoChangeAsyncPriority`.
- **ARK's cache is a trade-off:**
  - 16K makes small sequential reads 2.8× faster;
  - but it makes every open 3 ms slower and small random reads 69% slower;
  - for a game that streams big blocks, 4K or off is better.
- A blocking read leaves ~90% of the CPU to other threads.
- Writes run ~13 MiB/s, with pauses of up to 0.3 s.
- **Overclock (ARK "443", CPU ≈453 MHz real, ×1.37) speeds up every Memory Stick operation:** large reads +15%
  (16.2 → 18.6 MiB/s), opens −21% (18.1 → 14.4 ms), writes +27–29%. About three quarters of an open's ~15 ms is
  firmware work that follows the clock, not card latency. The async-priority rule is unchanged.
  It is the player's setting, so design for 333.
  Screenshots: [333](../screenshots/msbench/psp3008_msbench_b5_p1.png), [443](../screenshots/msbench/psp3008_msbench_b5_443_p1.png).

## 6. MEMBENCH: memory copies and bus contention

Full tables: [membench/RESULTS.md](../membench/RESULTS.md). Figures are from build 3, the published source;
build 2 on the same console reproduced within 0.35% except the VFPU loops, whose padding changed. [M]

| Job | Small (≤ 16 KB) | Large (≥ 64 KB) | Avoid |
|---|---|---|---|
| copy RAM → RAM | VFPU write-buffer copy (166–169 MB/s) | `sceDmacMemcpy` (175 → 202) | `memcpy` (~100) |
| copy RAM → VRAM | VFPU (238–251) | `sceDmacMemcpy` (280 → 341) | CPU writes to uncached VRAM (~105) |
| copy VRAM → RAM | VFPU through the cached pointer (231–272) | `sceDmacMemcpy` (353 → 469) | reading the uncached pointer (35–40) |
| fill memory | VFPU (up to 1211 in RAM, 1469 in VRAM) | VFPU | `memset` (~170) |

- One DMA call costs ~35–39 µs, so DMA is wrong for small copies.
- A cache miss to RAM costs 218 ns (72 CPU cycles). A cache hit costs 9.8 ns.
- **Contention:**
  - With vertices in VRAM, any CPU access to VRAM slows the GE to 20–26% of its speed, and pixel fill to 10%.
  - With vertices in RAM, the GE keeps its speed, but the CPU loses 55–73% of its RAM bandwidth.
- **Overclock (ARK "443", ×1.370):** memory speeds up with the CPU. Every copy/memset ≥ 16 KB is ×1.36–1.40, including DDR,
  VRAM, uncached reads, the DMAC and the VFPU write buffer (`sceDmacMemcpy` VRAM→RAM 469 → 650 MB/s, VFPU memset into
  VRAM 1469 → 2028). Latency stays the same in CPU cycles (a DDR miss is 72 cycles: 218 → 159 ns): memory runs off the
  same PLL. Contention ratios and the fastest method for every size do not change.
  Screenshots: [443](../screenshots/membench/psp3008_membench_b3_443_p1.png).

## 7. MEBENCH: the Media Engine [M]

The Media Engine (ME) is the PSP's second MIPS core. The firmware uses it for audio and video; games rarely get to use
it. MEBENCH takes it over and measures it. Full tables: [mebench/RESULTS.md](../mebench/RESULTS.md).
Builds 5 and 9 ran 9 times on the PSP-3008 (fw 6.61 ARK), and every run finished without a fault. The kernel and ME
code are the same in both builds; build 9 fixes the bandwidth rows, which build 5 printed as 0.0.

**MEBENCH uses kernel mode** through ARK's kubridge. Read its [safety notes](../mebench/README.md#safety-read-this-before-running-it)
before you run it.

How the ME clock is measured: the same chains of dependent instructions (addu, add.s, mul.s, mult+mflo; 64 and 128 ops)
run on both cores. The main CPU samples the ME's progress counter against its 1 MHz timer. The difference between the
128-op and the 64-op chain removes the loop overhead.

**The ME runs at the PLL clock**, MHz:

| Setting | 0xBC200000 (CPU divider) | main CPU measured | **ME core** | ME / main CPU | getter says |
|---|---|---|---|---|---|
| 333/333/166 | 0x01FF01FF | 330.3 | **331.35** | 1.003 | 333 |
| 222/222/111 | 0x01FF01FF | 220.1 | **220.89** | 1.004 | 222 |
| 333/166/166 | 0x00FE01FF | 163.6 | **331.34** | 2.025 | 165 |
| ARK fixed "133" | 0x016501FF | 131.3 | **189.35** | 1.443 | 132 |
| ARK "443" (builds 5 / 9) | 0x01FF01FF | 454.0 | **454.06 / 454.07** | 1.000 | 333 |

- With the main CPU divided to half (0xBC200000 = 0x00FE01FF, 254/511), the ME stayed at 331.3 MHz. That divider
  applies to the main CPU only.
- ARK's fixed "133" profile is not a 133 MHz PLL. The PLL is at its ≈189 MHz setting, the main CPU is divided to
  131.3 MHz, and the ME runs at the full 189.4.
- **ARK's "443" profile runs both cores at 454 MHz,** while `scePowerGetCpuClockFrequencyInt` still reports 333.
  454 / 331 = 1.37 is the factor every PSPBench test shows at "443".
- The ME's CP0 Count runs at the core clock (Count / core = 1.0000–1.0001 in every row). MEBENCH writes it to 0 at
  start: in our earlier ME work it did not count after a reset until it was written (not re-tested here).
- Latencies are the same on both cores: addu 1 cycle, add.s and mul.s 5, mult+mflo 4.
- Sony's Hot Chips 16 slides (2004) give the ME clock only as "1-333MHz" [S]. We found no published statement of how
  it relates to the PLL, and no ME eDRAM clock. crazyc reported "ME = PLL" on the ps2dev forums in 2007 [S].

**ME memory latency** (pointer chase, one load per 64-byte line), ns per load:

| Setting (PLL, MHz) | L1 | DDR miss | in PLL cycles | uncached load |
|---|---|---|---|---|
| 333 (331.4) | 15.1 | 213.6 | 70.8 | 166.9 |
| 222 (220.9) | 22.6 | 322.4 | 71.2 | 254.0 |
| 333/166/166 (331.4) | 15.1 | 213.9 | 70.9 | 166.6 |
| ARK "133" (189.4) | 26.4 | 373.8 | 70.8 | 286.1 |
| ARK "443" (454.1) | 11.0 | 156.2 | 70.9 | 121.0 |

- An ME DDR miss is ≈71 PLL cycles at every setting. The main CPU's divider changes nothing. The main CPU's own miss
  is 218 ns at 333 (MEMBENCH), the same as the ME's.

**ME bandwidth**, 1 MB buffer, MiB/s:

| Setting | read, cached | read, uncached | write, cached + writeback | write, uncached | copy |
|---|---|---|---|---|---|
| 333 | **206.8** | 31.9 | 151.3 | **201.6** | 92.4 |
| 222 | 136.2 | 20.7 | 99.3 | 128.4 | 61.5 |
| 333/166/166 | 206.9 | 32.0 | 151.4 | 201.8 | 92.4 |
| ARK "133" | 119.2 | 18.7 | 85.9 | 111.7 | 53.2 |
| ARK "443" | 286.6 | 44.4 | 208.5 | 279.3 | 128.5 |

- Bandwidth follows the PLL: ×1.38–1.39 at "443", against a PLL ratio of 1.37.
- Uncached stores (202) are faster than cached stores plus a writeback (151). Stream output with uncached stores.
- Never read uncached in bulk (32).

**Start, stop and handoff** at 333, µs:

| | µs |
|---|---|
| start: kernel call (stub copy, cache flush, release) | 146–148 |
| release → first heartbeat from the ME | 361–362 |
| stop: exit request → ME parked | 5 |
| an empty `kuKernelCall` | 124 |
| command issued → acknowledged | 3.1 |
| ping-pong round trip, both cores spinning on uncached words | **0.35** |
| main CPU polls with `sceKernelDelayThread(1)` or `(100)` between polls | 221 |
| ME publishes 4 KB, main CPU verifies it (cached + writeback / uncached stores) | 73 / 69 |

- Starting the ME costs about 0.5 ms. Do it once per session.
- A main CPU that sleeps with `sceKernelDelayThread` between polls sees ~220 µs whatever delay it asks for
  (215–243 µs median in every run). `sceKernelDelayThread(0)` is bimodal: 215–219 µs median in the 333 and "443"
  runs, but 7 µs median (p99 still ~240) in the three other build-9 runs. This bench does not show why.

**Coherency: the ME does not snoop the main CPU's cache.** Identical in all 9 runs:

| Probe | rule broken | rule followed |
|---|---|---|
| the ME reads a buffer the main CPU rewrote | 1024 of 1024 words stale (no invalidate) | 0 (hit-invalidate first) |
| the main CPU and the ME write different words of one 64-byte line | 64 of 64 main-CPU words lost | 0 (separate lines) |

The rules: the consumer invalidates before reading; the producer writes back or stores uncached; one writer per
64-byte line.

**Cache operations** at 333, µs, clean / dirty lines:

| Operation | main CPU (`sceKernelDcache*`) | ME (`cache` instruction) |
|---|---|---|
| write back 64 B | 0.47 / 0.56 | 0.056 / 0.092 |
| write back 16 KB | 4.49 / 13.97 | 5.44 / 14.07 |
| invalidate 16 KB | 4.61 / 4.59 | 5.44 / 5.45 |
| write back + invalidate the whole 16 KB D-cache | 3.95 / 31.48 | 3.53 / 31.78 |

- On both cores a whole-cache flush costs ~3.5–4 µs when the lines are clean and ~32 µs when they are dirty.
- With the main CPU at 164 MHz (333/166/166), its clean flush doubled (6.95 µs) but its dirty flush stayed at 32.1.
  [I] Writing lines back is memory time, which follows the PLL; the rest is CPU time.
- The ME's own cache ops cost the same number of PLL cycles at every setting.

**ARK's fixed CPU clock silently overrides `scePowerSetClockFrequency`.** Build 5 asked for 222/222/111 and for
333/166/166 while ARK's CPU clock was fixed at 333. The call returned 0, and both cores still ran at 330–331 MHz.
Build 9 measures the CPU and prints a red warning when it differs from the request by more than 3%. At "443" the
warning fires as well, because the getter says 333 while the CPU runs at 454.

What this means for ports [I]:
- The ME is a second core at the same clock as the main CPU (in games the CPU runs at the PLL), with the same latencies
  and the same DDR latency and bandwidth. The gain is a parallel core, not a faster one.
- Hand work over by spinning on uncached words (0.35 µs). A sleeping main CPU adds ~220 µs: plan one wait per frame,
  not one per job.
- Read input through the cache after an invalidate (207 MiB/s), write output with uncached stores (202 MiB/s), and
  never read uncached in bulk (32 MiB/s).
- Not measured yet: contention between the ME, the main CPU and the GE for the DDR, and GE lists built on the ME.

### Builds 10–21: the ME's eDRAM, and the build in the release [M]

Builds 10–21 add phase 2: T2e (how the main CPU should wait for the ME), T9 (eDRAM sizes) and T10 (the ME's own eDRAM
as memory). T9 and T10 run only with `t9_on.txt` / `t10_on.txt`. Every run, register and start is in
[mebench/RESULTS.md](../mebench/RESULTS.md); section 10 has the eDRAM sizes of the two models. What they settled:

- **Whether the ME's eDRAM reads back is fixed per binary and per ME start, and the placement of the ME's own code
  decides it.** The same steps read the eDRAM back ("live") in some starts and read zeros and lost every write
  ("inert") in others. The value stored to 0xBC100050 (6 or 7), the GE eDRAM size, the data placement, the boot state
  and a warm or cold start did not explain it (builds 11–18); moving the ME code did.
- **A 4 KB fill-and-check is a valid runtime test.** Until build 20 every live reading came from T9a's six-marker
  command, the 4 KB fill/check of T10 had read inert 30 times out of 30, and the two had never run in the same start.
  Build 21 runs both in one start. On the PSP-3008, in the live start, the fill/check read 0 wrong words with the ME's
  D-cache left alone and 0 with it written back and invalidated, and T9a's markers read back again, restored 6 of 6
  ([L123](../results/mebench/mebench_log_psp3008_b21.txt#L123)). The 30 earlier inert readings were inert starts.
- **On the PSP-1000 the start after T9a's fault, made with W5'' = 7, read inert:** 1024 of 1024 words wrong in each
  4 KB block at 0, 1 MB and 0x1FF000 ([L118](../results/mebench/mebench_log_psp1000_b21.txt#L118)). The next line, the same test with
  the D-cache kept, is cut off in the log, because the exit hook and the program append to the same file. Only build 12's
  code placement has been tried on this model.
- **One logged exit (builds 19–21).** HOME, X and every error path run one sequence, and each step is written and
  closed before the next: the request; the ME state and registers (reads only); the power callback unregistered; the
  buttons released; `sceKernelExitGame`. Build 19 also waited for HOME and the system bits and timed out after 2 s;
  builds 20–21 wait for the 12 game buttons only (released after 100–200 ms). Every logged exit reached step 5 on both
  models ([L146-L150](../results/mebench/mebench_log_psp3008_b21.txt#L146-L150), [L131-L135](../results/mebench/mebench_log_psp1000_b21.txt#L131-L135)). Builds 16 and 17 had
  powered the PSP-3008 off on the way to the XMB, two in about fifteen exits; a few clean exits do not show that the
  rate went down [I].
- **Build 21 is the MEBENCH of PSPBench 1.5.** It is build 12's code with the exit hooks linked last, so every
  build-12 function keeps its address; [mebench/](../mebench/) is its source and rebuilds the EBOOT bit for bit.
  Without `t9_on.txt` it runs only the phase-1 rows above, and they match builds 5–13: ME 331.3 MHz, round trip
  0.35 µs, DDR miss 214 ns ([PSP-3008](../screenshots/mebench/psp3008_mebench_b21_333_p1.png),
  [PSP-1000](../screenshots/mebench/psp1000_mebench_b21_333_p1.png)).

What this means for ports [I]: do not rely on the ME's eDRAM. If you use it, test it at start-up with a 4 KB fill and
check, and fall back to main RAM. Keep every ME buffer below 0x09000000 (section 11).

## 8. Clocks: stability at each clock, and how the PLL sets it

### POWERBENCH: stability at 222, 333 and 454 MHz [M]

POWERBENCH is a user-mode program that runs checksummed workloads at one clock per launch and counts every result that
differs from its reference ([powerbench/README.md](../powerbench/README.md)):

- **int, fpu:** integer and FPU loops; the references are constants computed on the host from the same source.
- **vfpu:** a VFPU loop; the reference is the run's first result.
- **ge:** a 256×256 scene of 400 blended, textured triangles; the CRC of every checked frame must match the first.
- **mem:** a 16 MB pattern, written and verified through the cache and through the uncached alias.

Each normal run has four phases of 180 s (idle, CPU, GE, all together); the stress run keeps everything busy for
15 minutes. The real CPU clock is measured with a timed `addu` chain, before and after every phase.

| Run | CPU measured, MHz | int / fpu / vfpu repeats | GE CRC frames | memory verified | errors |
|---|---|---|---|---|---|
| 333/333/166 | 330.3–330.5 | 3013–3015 each | 3579 | 612 MB | **0** |
| 222/222/111 | 219.5–220.2 | 1993–1994 each | 2316 | 400 MB | **0** |
| ARK "443" | 451.3–454.1 | 4145 each | 4977 | 848 MB | **0** |
| ARK "443", 15-minute STRESS (all loads at once) | 451.4–454.3 | 8480 each | 12 391 | 4240 MB | **0** |
| an experimental overclock plugin (below) | 366.3–366.5 during the phases | 3344–3346 each | 3994 | 684 MB | **0** |

The counts of the normal runs include the three reference repeats taken at launch; the stress counts are the stress
phase alone. In the stress run the clock stayed at 451.4–454.3 MHz in all 31 readings, 30 s apart.

**One more example of ARK overriding the request.** The first 333 run was started while ARK's CPU clock was still set
to "443". `scePowerSetClockFrequency(333, 333, 166)` returned 0 and the getters said 333/166, but the CPU measured
451.4 MHz, and POWERBENCH printed:

```
WARNING: CPU measured 451.4 MHz, but requested 333 MHz - ARK's clock setting overrides the request? Set ARK's CPU clock to default for this run.
```

That run also finished with 0 errors; it is not in the table, and the 333 row above is the repeat with ARK's clock at
its default.
Screenshots (the stability page of each run): [333](../screenshots/powerbench/psp3008_powerbench_b1_333_stability.png),
[222](../screenshots/powerbench/psp3008_powerbench_b1_222_stability.png),
[443](../screenshots/powerbench/psp3008_powerbench_b1_443_stability.png),
[443 stress](../screenshots/powerbench/psp3008_powerbench_b1_443_stress_stability.png),
[plugin](../screenshots/powerbench/psp3008_powerbench_b1_dr01_stability.png),
[the warning](../screenshots/powerbench/psp3008_powerbench_b1_ark_override_warning.png) (the battery values on that
page are blanked out, see below).

**Battery figures are withheld.** POWERBENCH also logs the battery current, voltage, capacity and temperature, but the
test console's battery is a third-party pack: it reports a capacity that is not real and a constant
temperature, and `scePowerGetBatteryElec` returned the same value in every sample of every run. No
current, mAh or hours figure from these runs is published. They will be, after a run on an original Sony battery.
The log in [results/powerbench/](../results/powerbench/) keeps the stability and clock lines; the battery columns are removed.

What this shows [I]:
- On this PSP-3008, every workload computed correctly at 222, 333 and 454 MHz, including 15 minutes of CPU, VFPU,
  GE and memory load together at 454. One console is not a guarantee for all consoles.
- A full engine on the same console once shut down at "443" while the benchmarks were stable
  ([observations](OBSERVATIONS.md#overclock-ark-443)). Test the whole program at the clock you ship for, not only a
  benchmark.

### An experimental third-party overclock plugin [M]

A community member's experimental overclock plugin, [febblin/PsPOverclock](https://github.com/febblin/PsPOverclock)
(the experimental build "DR01"), was run under POWERBENCH on the same PSP-3008 (Tachyon 0x82). It is not part of
PSPBench and is not redistributed here.

- **Measured clock:** 366.3–366.5 MHz from the end of the first phase on; 0 errors in all four phases. At launch the
  CPU still measured 454 MHz; the plugin's clock took effect within the first phase.
- **What it writes**, read from its code by disassembly: PLL index 4 (0xBC100068) and 0xBC1000FC = 0x01221300.
- Because the getters report 333, POWERBENCH printed its yellow note ("measured 451 MHz, getter says 333") from the
  launch measurement; the per-phase clock column shows the 366 MHz.

### The PLL registers [I]+[M]

What we can say about how the PSP sets its clocks. **The multiplier formula is our inference from third-party
overclock code; it matches our measurements.** The values depend on the Tachyon revision: everything below is for
the PSP-3008 / Tachyon 0x82 only, and other models may differ.

- **0xBC100068 is the PLL index.** MEBENCH read it as 5 at 333 and at ARK "443" (the 333 class), 3 at 222 and 2 in
  ARK's "133" profile (a PLL of 189 MHz). [M]
- **0xBC1000FC fine-tunes the PLL:** multiplier = (bits[15:8] + 1) / (bits[7:0] + 1). At 333 it reads 0x01221100,
  18/1. [M]+[I]
  - ARK "443" writes 0x01224902: 74/3 = 24.67, ×1.3704 against 333. MEBENCH measured the ME at 454.07 MHz against
    331.35 MHz, also ×1.3704.
  - The DR01 plugin writes 0x01221300: 20/1, ×1.111, which would give ≈368 MHz from 331.35. We measured 366.4 MHz
    (−0.5%). It also selects index 4, whose own base we have not measured, so the gap is not explained.
- **The Media Engine runs at the PLL clock** (section 7). The CPU divider 0xBC200000 (`numerator << 16 | 511`; the
  main CPU runs at PLL × numerator / 511) slows only the main CPU. [M]
- Only ARK's "443" and the plugin's 366 MHz were run here. Nothing in PSPBench writes these registers; MEBENCH only
  reads them.

## 9. MEMMAP: the memory map [M]

MEMMAP measures how much memory a user-mode program can get beyond the newlib heap, and how fast each kind is
([memmap/README.md](../memmap/README.md); the research and its sources: [memmap/RESEARCH.md](../memmap/RESEARCH.md)).
Build 4 ran at 330.3 MHz with ARK's "Use Extra Memory" at MAX; build 1 ran with it on and off. User mode only.
Screenshots: [summary](../screenshots/memmap/psp3008_memmap_b4_summary.png),
[sleep and dialogs](../screenshots/memmap/psp3008_memmap_b4_sleep_dialogs.png).

**The 64 MB of a PSP-3008 with ARK's extra memory at MAX.** [M] = measured by MEMMAP; [S] = from the partition table
in uOFW's `sysmem.c` and from ARK-5's `Compat/PSP/src/high_mem.c`.

| Address | Size | What | User mode | Source |
|---|---|---|---|---|
| 0x00010000 | 16 KB | scratchpad | read / write, cached at 0x00010000, uncached at 0x40010000 | [M] |
| 0x04000000 | 2 MB | VRAM (GE eDRAM); `sceGeEdramGetSize` = 2 MB | read / write, DMA | [M] |
| 0x08000000 | 4 MB | kernel partitions 1, 3, 4 | refused (0x800200D6) | [S] layout, [M] refusal |
| 0x08400000 | 4 MB | partition 5, the volatile area | `sceKernelVolatileMemTryLock` gave 4 MB here | [M] |
| 0x08800000 | 51 MB | partition 2 = partition 6, the program and its heap | 53,477,376 B; main stack at 0x0BABFD88 | [M] size, [S] end |
| 0x0BB00000 | 1 MB | partition 8 (shrunk by ARK from 4 MB) | refused (0x800200D6) | [S] |
| 0x0BC00000 | 4 MB | partition 11 (holds the Media Engine's eDRAM over a suspend) | refused (0x800200D6) | [S] |

- ARK's source gives partition 2 at most 56 − 4 − 1 = **51 MB**: the 56 MB above 0x08800000, minus partition 11
  (4 MB, at the top) and partition 8 (1 MB). Partition 9 shrinks to 0. MEMMAP measured exactly 51.0 MiB.
- With the setting off the stock layout stays [S]: partition 2 is 24 MB (measured: 25,165,824 B, main stack at
  0x09FBFDA8), and the upper 32 MB belong to kernel partitions 9 (24 MB at 0x0A000000), 8 (4 MB) and 11 (4 MB).
- ARK-5's source also has "+16MiB" (partition 2 = 40 MB). With the setting not Off, it reads the PARAM.SFO of a
  program started from the Memory Stick: `MEMSIZE=1` asks for MAX and `MEMSIZE=2` for +16 MiB. pspsdk's build.mak writes `MEMSIZE=2` by default. We measured
  only MAX and off [S].
- User mode may allocate from partitions 2, 5 and 6 only; 6 is the same memory as 2. 7 and 10 (size 0) return
  0x800200D2, the others 0x800200D6.

**What a program gets** [M]:

| | MAX | off |
|---|---|---|
| partition 2 | 51.0 MiB | 24.0 MiB |
| newlib heap (`malloc` until it fails) | 46.0 MiB | 19.1 MiB |
| left outside the heap (`PSP_HEAP_THRESHOLD_SIZE_KB(4096)`) | 4 MiB | 4 MiB |
| volatile memory | 4 MiB | 4 MiB |
| VRAM above a 16-bit double buffer + 16-bit depth | 1.2 MB | 1.2 MB |
| scratchpad | 16 KB | 16 KB |
| **beyond the heap** | **5.22 MB** | **5.22 MB** |

**Speeds at 330 MHz** [M]:
- **Volatile memory is the same DDR as the heap,** at the same speed (read 235 MB/s cached, latency 219 ns), and
  `sceDmacMemcpy` to and from it works (196 MB/s).
- **The scratchpad** reads as fast as the L1 through its cached view (563 MB/s), and its uncached latency is
  **46 ns against 170 ns** for uncached DDR. It is 16 KB.
- **VRAM:** DMA RAM→VRAM 344 MB/s, VRAM→RAM 474 MB/s; the CPU reads it uncached at only 43.5 MB/s.

**Sleep and system dialogs with the volatile block held** [M]:
- **Sleep works if the program gives the block back on the power callback's POWER switch bit** (0x80000000), which
  comes first. SUSPENDING followed 150 ms later; after the resume, TryLock took the block again (rc 0).
  Build 1, which waited for SUSPENDING, blocked the sleep.
- **The volatile contents are lost over a sleep** (262,144 of 262,144 words changed: the kernel saves the GE eDRAM there).
  The scratchpad and VRAM survived.
- **System dialogs work when the block is given back first:** visible after 496 ms. With the block held, the dialog
  waited in INIT and appeared 500 ms after the block was given back.

**The trap: never allocate in partition 5** [M]. A user-mode `sceKernelAllocPartitionMemory(5, ...)`, even one freed at
once and never touched, leaves every `sceUtility*` dialog in INIT until the program exits: `InitStart` returns 0, the
status stays 1, `Abort` returns 0x80110001, and the dialog keeps the volatile lock. Bisection on the console:
- the unchanged pspsdk `msgdialog` sample works; the same sample with a partition 5 alloc + free before the dialog hangs;
- MEMMAP's dialog-only variant with its partition 5 probe hangs; without the probe the dialog is visible at 491 ms.
- Not the cause: heap size, free memory (42 MB), frame buffer format, VRAM contents, MEMSIZE, a plugin.

Why the freed block breaks the dialog is not known. Use `sceKernelVolatileMemTryLock` for that memory, never
partition 5.

**The heap trap** [S]+[M]. In today's pspsdk every negative `PSP_HEAP_SIZE_KB` means "the largest free block minus
`PSP_HEAP_THRESHOLD_SIZE_KB`", and the threshold defaults to 512 KB. So `PSP_HEAP_SIZE_KB(-4096)` alone leaves the same
512 KB as `-1`. Declare the threshold: `PSP_HEAP_SIZE_KB(-4096)` + `PSP_HEAP_THRESHOLD_SIZE_KB(4096)` left exactly
4 MiB outside the heap.

**The library.** `memmap/lib/pspmem` hands out all four kinds (heap, volatile, scratchpad, VRAM), gives the volatile
block back for sleep and dialogs and takes it back afterwards, and never allocates in partition 5. It passed every
check on the console, and it is being published in [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools).

## 10. PSP-1000 vs PSP-3008 [M]

On 2026-12-08 we ran GEBENCH, MEMBENCH, MEMMAP, MSBENCH and MEBENCH on a PSP-1000, the first ("fat") model with
32 MB of RAM, to see what changes between the first and the last PSP generation. One console of each model.

Setup: firmware 6.61 with ARK-5, ARK's CPU clock at 333 (`cpuclock:333`, `mscache:16k`, Inferno cache off), all game
plugins off, on AC power. POWERBENCH was not run: this console also has a third-party battery (section 8).
Logs: `results/<bench>/*_psp1000_*.txt` in [results/](../results/). Screenshots: `screenshots/<bench>/psp1000_*.png`,
for example the [GEBENCH main table](../screenshots/gebench/psp1000_b12_main_table_333.png),
[MEMMAP](../screenshots/memmap/psp1000_memmap_b4_summary.png) and
[MEBENCH](../screenshots/mebench/psp1000_mebench_b11_333_p1.png).

**The two consoles.** The PSP-1000 values were read with pspIdent; the PSP-3008 values are from
[membench/RESULTS.md](../membench/RESULTS.md) and [msbench/RESULTS.md](../msbench/RESULTS.md). The RAM size is the
RAM bits of 0xBC100040, read by MEBENCH.

| | PSP-1000 | PSP-3008 |
|---|---|---|
| Motherboard | TA-081v2 (01g) | TA-095v2 (09g) |
| Tachyon | 0x00300000 (ROM 2004-04-20) | 0x00820000 |
| Baryon | 0x00040600 | 0x002E4000 |
| Pommel | 0x00000104 | 0x00000154 |
| Polestar | 0x0000800C | 0x00000124 |
| Kirk / Spock | 0x0010 / 0x0050 | not recorded |
| UMD drive firmware | 1.090 | not recorded |
| Main RAM | **32 MB** (0xBC100040 = 0x30000001, RAM bits 1) | **64 MB** (0x82000002, RAM bits 2) |
| Firmware | 6.61, ARK-5 | 6.61, ARK |

**At 333/166 the two models run at the same speed** [M]:

| Bench (build on PSP-1000 / PSP-3008) | PSP-1000 | PSP-3008 | Difference |
|---|---|---|---|
| GEBENCH main table, 21 tests (b12 / b7) | A 32.724, BR 32.726, B 22.655 M triangles/s | 32.721, 32.722, 22.670 | every test within ±0.34% |
| GEBENCH vertex formats, 50 rows (b12 / b11) | s16 positions in RAM: 33.00 M vertices/s | 32.99 | within ±0.3%, except float positions in main RAM: −0.8% culled, −0.9% visible (29.18 / 28.98 against 29.41 / 29.23) |
| GEBENCH vertex precision and terrain seam (b12 / b11) | s8: 293 crack pixels, s16: 0 | the same | identical tables |
| GEBENCH offload, skinned lit character per 1000 vertices (b12 / b12) | CPU 1978.1 µs, VFPU 844.4, GE 260.5 | 1978.5, 844.4, 260.6 | CPU and VFPU times within ±0.3%; the 0.6–3 µs CPU costs of GE work and list calls within 0.05 µs; GE time within +0.8% |
| MEMBENCH, 406 copy and fill rows (b3 / b3) | `sceDmacMemcpy` 1 MB VRAM→RAM: 468.1 MB/s | 468.7 | 377 rows within ±2% (exceptions below); the fastest method is the same for every route and size |
| MEMBENCH reads and latency (b3 / b3) | DDR miss 218.4 ns, L1 hit 9.84 ns | 218.5, 9.86 | every row within 1.7% |
| MEMBENCH contention (b3 / b3) | GE with vertices in RAM, while the CPU copies with DMA: 32.21 M/s | 32.27 | GE speeds within 1%, CPU bandwidth within 2% |
| MEMMAP speeds at 330 MHz (b4 / b4) | heap read 234.0 MB/s, latency 218.7 ns; scratchpad uncached 46.1 ns | 235.0, 218.6, 45.8 | within 3%, except DMA to and from the volatile area (below) |
| MEBENCH (b11 / b10) | ME 331.38 MHz; start 148 + 362 µs; round trip 0.50 µs; DDR miss 213.0 ns; read 208.7 MiB/s | 331.35; 148 + 361; 0.49; 213.6; 206.7 | clock, start, handoff and ME memory rows within 2.2%; whole-cache flush 3.53 / 31.2 µs against 3.53 / 31.4 (clean / dirty); both coherency hazards reproduce (1024 of 1024 stale words, 64 of 64 lost) |

The exceptions in MEMBENCH [M]:
- **1 KB DMA copies are 8–11% slower** on every route (4 KB: 2–4%; VRAM→VRAM 16 KB: 3%), so one `sceDmacMemcpy`
  call costs about 4 µs more on the PSP-1000 (42.7 against 39.0 µs for 1 KB RAM→RAM). From 64 KB on, DMA copies
  match within 2%.
- **Small GE transfers:** 1 KB block copies (`sceGuCopyImage`) are −7…+12%, 4 KB RAM→VRAM copies +2%, and GE fills
  of VRAM at 1 and 16 KB +2…+3%. [I] Per-call costs again; larger transfers match.
- **The VFPU write-buffer fill into RAM is 3–5% slower at every size** (1165 against 1211 MB/s at 4 MB). Into VRAM
  it matches. Not explained.

**What differs** [M]:

1. **Memory: 32 MB.** The user partition is 24 MB (25,165,824 B), the newlib heap 19,976,192 B with the 4 MiB reserve
   (section 9), the main stack at 0x09FBFD78. Beyond the heap the PSP-1000 gets the same **5.22 MB**: 4 MB of volatile
   memory (the lock works), 1.2 MB of VRAM, 16 KB of scratchpad. ARK's extra memory does not exist on this model, so the
   free memory differs: MEBENCH saw 7,638 KB free at start (24,022 KB on the PSP-3008), MEMBENCH 7,264 KB after its
   buffers (34,912 KB).
2. **Both eDRAMs are half the size** (MEBENCH build 11, details in [mebench/RESULTS.md](../mebench/RESULTS.md)):

   | | PSP-1000 | PSP-3008 |
   |---|---|---|
   | GE eDRAM (VRAM) | 2 MB: `sceGeEdramGetHwSize` = `GetSize` = 0x200000 | **4 MB**: after `sceGeEdramSetSize(4 MB)`, markers at +0 and +2 MB read back distinct |
   | Media Engine eDRAM window (ME, uncached) | 0…0x1FFFFF; data bus error at 0x200000 | 0…0x3FFFFF; data bus error at 0x400000 |

   - On the PSP-1000 the 4 MB GE test is skipped by design: `sceGeEdramSetSize(4 MB)` needs a Tachyon above 0x4FFFFF,
     that is a PSP-2000 or later [S] (uOFW, see [memmap/RESEARCH.md](../memmap/RESEARCH.md)).
   - The ME took the bus error on the first read past 2 MB, in the save loop, before any write: nothing was written to
     the ME eDRAM. The ME was parked and restarted, and the run finished.
   - So both eDRAMs are doubled on the PSP-2000 and later. The GE side is proven by writing; the ME side by where the
     ME's address decode ends (a bus error, not a wrap).
3. **ARK's "443" profile is 440 MHz on the PSP-1000** (454 on the PSP-3008). The first MEMMAP launch ran by mistake
   with ARK's CPU clock still at "443": the boot loop measured 438.8 MHz and the CPU 440.0 MHz, while the getters said
   333. Memory followed the clock: heap read 309.9 against 234.0 MB/s at 330 MHz (×1.32 for a ×1.33 clock), cached
   latency 164.0 against 218.7 ns (the same number of cycles). That is the only run at 440 on this console; its
   stability was not tested.
4. **The PLL fine-tune register differs.** 0xBC1000FC reads 0x01240901 at 333 on the PSP-1000 and 0x01221100 on the
   PSP-3008; the PLL index 0xBC100068 is 5 on both. As section 8 warns, its PLL values are for Tachyon 0x82 only. We
   have not decoded the PSP-1000's value.
5. **DMA between the heap and the volatile area is faster on the PSP-1000:** 280.6 / 280.9 MB/s (heap→volatile /
   volatile→heap) against 195.6 / 195.7 on the PSP-3008, while heap→heap is the same on both (194.6 / 195.9). Measured
   once on each console (and 377 / 377 MB/s at 440 MHz); not explained.

**MEBENCH: the first run powered the console off** [M]. Build 11 was run three times. The log of the first run, at a low
charge (third-party battery, AC plugged in), ends at the T0 header: the PSP-1000 switched off within about 0.2 s of
the first Media Engine takeover. It powered off rather than freezing. The second and third runs of the same build, at
higher charge, finished. [I, not proven] A power cut-off: a low charge on an old battery, plus the sudden current step
when the ME goes from the firmware's halt to our busy loop. **Run MEBENCH's Media Engine part with the battery above
50%.**

**MSBENCH: not comparable** [M]. The Memory Stick in this run was almost full (111 MiB free; 3.6 GiB on the PSP-3008
run), its file system is not the same (1,888,305 against 1,898,926 clusters of 32 KiB), and ARK's Inferno cache was off
(LRU on the PSP-3008). So the table shows what we measured, not a difference between the models:

| MSBENCH build 5, mscache 16K | PSP-1000 | PSP-3008 |
|---|---|---|
| sequential 1 MB reads | 16.2 MiB/s | 16.2 MiB/s |
| writes, 256 KB blocks | 13.8 MiB/s | 13.4 MiB/s |
| open + close a file | 14.5 ms | 18.1 ms |
| `sceIoGetstat`, create + close + remove | 14.1 ms, 30.7 ms | 17.9 ms, 37.6 ms |
| random 1 KB / 4 KB / 16 KB reads | 3.86 / 3.93 / 5.09 ms | 2.39 / 2.48 / 3.67 ms |

- Sequential reads and the async-priority rule are the same.
- Opens, getstat and create were 16–22% faster on the PSP-1000, random 1–16 KB reads 38–61% slower. [I] For the
  random reads, a nearly full, fragmented card is the likely cause, not the console. A run with the same card and the
  same free space is needed before any of this is called a model difference.

What this means for ports [I]:
- At the same clock a PSP-1000 is as fast as a PSP-3008: the GE, the CPU, the VFPU, the memory and the Media Engine
  figures in sections 3–9 hold for it.
- The difference is memory. Plan for a 24 MB user partition (a 19 MiB heap with a 4 MiB reserve), 2 MB of VRAM (no
  4 MB mode) and a 2 MB Media Engine eDRAM.
- Don't assume ARK's "443" is 454 MHz: on the PSP-1000 it is 440. Measure the clock.

## 11. CMPBENCH: compression [M]

CMPBENCH ([cmpbench/README.md](../cmpbench/README.md), full tables in [cmpbench/RESULTS.md](../cmpbench/RESULTS.md))
measures how fast the PSP decompresses, how much each codec saves, and whether keeping data compressed in RAM pays.
Ten synthetic 256 KB stand-ins for real asset types (swizzled T8/T4 and 16-bit textures, s16 strips with GE packets, float
vertices, animation keys, PCM, ADPCM, text, level records) are generated on the PSP with fixed seeds; 17 codecs; every
output is compared with the original, and a canary after the output buffer is checked after every call. Build 5 ran on a
PSP-1000 and twice on a PSP-3008 (battery -- % and --%, AC; the two runs agree within 0.5 %), builds 2-4 on the
PSP-3008; all at 333/333/166 (measured 330.3-330.8 MHz). The consoles agree within 1.1 % in every decode cell.
The synthetic data compresses like real PSP assets: on one port's own textures and models (not published) LZ4HC kept
44 % / 34 %, zstd 19 36 % / 25 %; the synthetic textures land at 47 % / 34 %, the synthetic geometry at 50 % / 30 %.

### Decompression speed and size

| codec (decoder) | decode MB/s | size of the mix | decoder RAM | evidence (PSP-1000 b5, PSP-3008 b5) |
|---|---|---|---|---|
| `memcpy` (libc), for scale | 101.6 | 100 % | 0 | [psp1000_b5 L190](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L190), [psp3008_b5 L190](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L190) |
| **LZ4HC 9, liblz4 `LZ4_decompress_safe`** | **29.0** | **57.9 %** | **0** | [psp1000_b5 L195](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L195), [psp3008_b5 L195](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L195) |
| LZ4HC 9, ARK `LZ4_decompress_fast` (kernel call) | 31.5 | 57.9 % | 0 | [psp1000_b5 L206](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L206), [psp3008_b5 L206](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L206) |
| LZ4 fast, liblz4 | 26.5 | 67.1 % | 0 | [psp1000_b5 L194](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L194), [psp3008_b5 L194](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L194) |
| delta filter + LZ4HC | 19.2 | 50.4 % | 0 | [psp1000_b5 L198](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L198), [psp3008_b5 L198](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L198) |
| deflate 9, zlib inflate | 12.8 | 49.4 % | 7 KB + 32 KB window | [psp1000_b5 L203](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L203), [psp3008_b5 L203](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L203) |
| deflate 9, firmware `sceKernelDeflateDecompress` | 10.3 | 49.4 % | - | [psp1000_b5 L205](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L205), [psp3008_b5 L205](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L205) |
| zstd 19, window 64 KB | 6.6 | 45.1 % | 94 KB | [psp1000_b5 L200](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L200), [psp3008_b5 L200](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L200) |
| LZMA2 6, dictionary 256 KB | 2.05 | 39.5 % | 320 KB | [psp1000_b5 L204](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L204), [psp3008_b5 L204](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L204) |

- LZ4 is the only codec near the bus, and still at 29 % of `memcpy`: every literal and match costs instructions on an
  in-order core without hit-under-miss [I]. On in-order ARM cores lz4 was 1.5-1.7x faster than inflate [S: Squash
  benchmark]; here it is 2.3x, and zstd (2.5x slower than LZ4 on x86 [S]) is 4.4x slower.
- A hand-tuned LZ4 decoder (8-byte unaligned wild copies) ran at liblz4's speed (28.8 vs 29.0
  [psp1000_b5 L196](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L196)); a byte-exact decoder that can decode in place is 17 % slower (23.9
  [psp1000_b5 L197](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L197)); one that stores only whole aligned words 26 % slower
  ([psp1000_b5 L296](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L296)). The firmware's inflate is slower than zlib's.
- By type (LZ4HC): incompressible audio 66 MB/s (long literal runs), textures 23-38, geometry 21-23, text 20. A 16-bit
  delta filter cuts geometry from 50 to 33 % and animation from 47 to 37 %, and costs 19-43 % of the decode speed.
  Audio does not compress with LZ: PCM and ADPCM stay at 91-100 %.
- Compression on the PSP: RLE 15, LZ4 fast 8.7, zstd 1 3.0 MB/s; LZ4HC, zstd 19, deflate 9 and LZMA 0.1-0.4 MB/s
  (offline only).

### Data in RAM: capacity, pools, dictionaries

| codec | size of the mix | raw data in **7.5 MiB** (PSP-1000) | raw data in **23.4 MiB** (PSP-3008) | decode MB/s |
|---|---|---|---|---|
| none | 100 % | 7.5 MiB | 23.4 MiB | (`memcpy` 102) |
| LZ4HC | 57.9 % | **12.9 MiB** | **40.5 MiB** | 29 |
| delta + LZ4HC | 50.4 % | 14.8 MiB | 46.5 MiB | 19 |
| zstd 19 | 45.1 % | 16.5 MiB | 51.9 MiB | 6.6 |
| LZMA2 | 39.5 % | 18.9 MiB | 59.3 MiB | 2.0 |

Free memory: what MEBENCH found free with its own 16 MiB heap in place: 7638 KB on the PSP-1000
([mebench_log_psp1000_b11 L6](../results/mebench/mebench_log_psp1000_b11.txt#L6)) and 24008 KB on the PSP-3008 ([mebench_log_psp3008_b13 L6](../results/mebench/mebench_log_psp3008_b13.txt#L6)); the whole user
partition is 24 MiB / 51 MiB with ARK's extra memory ([memmap_log_psp1000_b4 L3](../results/memmap/memmap_log_psp1000_b4.txt#L3), [memmap_log_psp3008_b1 L3](../results/memmap/memmap_log_psp3008_b1.txt#L3)).
Capacity = free / size [I]. The sizes are the average of the ten synthetic data types; per type it ranges from 25 %
(level records: x4) to 100 % (audio: x1). Subtract the decompressed-block cache (256 KB in T2) and the decode buffers.

A compressed pool fetched in 1 KB items (2.5 MB, blocks compressed separately; `memcpy` from a raw pool: 7.3 µs per item):
one miss decodes the whole block, **116 µs for a 4 KB LZ4 block, 490 µs for 16 KB, 2.2 ms for 64 KB**, 660 µs for a
4 KB zstd block ([psp1000_b5 L210](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L210), [psp1000_b5 L216](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L216), [psp1000_b5 L224](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L224)).
A 256 KB cache of decompressed blocks helps only when accesses cluster: 57-87 % hits for local access, at most 19 % for a
hot set spread over the pool ([psp1000_b5 L218](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L218), [psp1000_b5 L215](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L215)).
Records under 1 KB need a dictionary: 256-byte text lines take 88 % alone and **39 % with a 32 KB raw-content
dictionary** (LZ4 `usingDict`, about 2x the decode time: [psp1000_b5 L237](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L237), [psp1000_b5 L238](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L238)).
LZ4 decodes fastest in 4-16 KB blocks (28 MB/s; 23 at 256 KB: input and output no longer fit the 16 KB D-cache,
[psp1000_b5 L264](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L264), [psp1000_b5 L266](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L266)); a 64 KB decode slows an 8 KB hot working set by only
24 µs ([psp1000_b5 L273](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L273)). Decoder memory: LZ4 none, zlib 7 KB + a 32 KB window, zstd 94 KB, LZMA 320 KB
([psp1000_b5 L286](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L286), [psp1000_b5 L290](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L290)).

### The Media Engine, and loading from the Memory Stick

| LZ4 decode of 40 x 64 KB blocks | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| CPU alone | 30.2 MB/s | 30.2 MB/s | [psp1000_b5 L297](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L297), [psp3008_b5 L297](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L297) |
| Media Engine alone | 29.9 MB/s | 29.9 MB/s | [psp1000_b5 L321](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L321), [psp3008_b5 L321](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L321) |
| **CPU + Media Engine, half each** | **58.4 MB/s (1.94x)** | **58.4 MB/s** | [psp1000_b5 L323](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L323), [psp3008_b5 L323](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L323) |
| CPU's memory-bound work slowed meanwhile | +2.9 % | +2.5 % | [psp1000_b5 L327](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L327), [psp3008_b5 L327](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L327) |
| Media Engine's window into main RAM | 0x08000000-0x08FFFFFF | same | [psp1000_b5 L318](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L318), [psp3008_b5 L318](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L318) |

**The Media Engine reaches only 0x08000000-0x08FFFFFF.** Loads at rising addresses inside the program's own buffers
worked up to 0x08FFFF80 and faulted at 0x09000000 (data bus error, ExcCode 7) on both consoles
([psp1000_b5 L311](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L311), [psp3008_b5 L311](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L311)). The first 8 MB of
that window are kernel memory, so an ME job's buffers must lie in the first 8 MB of user memory. Builds 2-3 decoded into
0x0930xxxx and the ME stopped at the first store of its output ([psp3008_b3 L299](../results/cmpbench/cmpbench_log_psp3008_b3.txt#L299)):
a bus error on a store is reported late, at a later instruction, and BadVAddr is not set for it, so it looked like a
problem with unaligned stores until build 4's probes showed partial stores working low in RAM and plain stores and
loads failing at 0x092B1F40 ([psp3008_b4 L316](../results/cmpbench/cmpbench_log_psp3008_b4.txt#L316), [psp3008_b4 L301](../results/cmpbench/cmpbench_log_psp3008_b4.txt#L301)).
Inside the window the ME decodes LZ4 exactly as fast as the CPU, and both together nearly double the throughput: the bus
is not the limit at 58 MB/s.

| load 2.5 MB from the Memory Stick | PSP-1000 | PSP-3008 | evidence |
|---|---|---|---|
| raw file | 15.5 MB/s (169 ms) | 14.8 MB/s | [psp1000_b5 L334](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L334), [psp3008_b5 L331](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L331) |
| LZ4HC, read the file, then decode | 13.4 MB/s (196 ms): **slower than raw** | 13.1 | [psp1000_b5 L335](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L335), [psp3008_b5 L332](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L332) |
| **LZ4HC, async reads overlapped with decoding** | **19.5 MB/s (134 ms): +26 %** | **18.9** | [psp1000_b5 L336](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L336), [psp3008_b5 L333](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L333) |
| zstd 19, overlapped | 6.4 MB/s (409 ms) | 6.4 | [psp1000_b5 L338](../results/cmpbench/cmpbench_log_psp1000_b5.txt#L338), [psp3008_b5 L335](../results/cmpbench/cmpbench_log_psp3008_b5.txt#L335) |

- From the card, LZ4 pays only when decoding overlaps the reads (asynchronous reads at a priority above the main thread,
  as MSBENCH found). Read-then-decode is slower than the raw file: it only pays below about 1 - 15.5 / 29 = 47 % size [I].
- zstd decodes slower than the card reads (6.6 vs 15.5 MB/s): it never pays from the card on this CPU.
- With the Media Engine decoding too, an overlapped LZ4 load would become read-bound: about 27 MB/s useful [I].

### Build 6: the memory-protection registers (R5)

Build 6, the CMPBENCH of PSPBench 1.5, repeats build 5's tables (decode speeds within 1 %) and adds R5: reads of the 18
memory-protection words 0xBC000000–0xBC000044, by the main CPU (kernel mode, through kubridge) before the ME start,
after the window scan and after the stop, and by the ME as its last command. Nothing is written. [M]

| offset | main CPU, both models, all three points | ME, PSP-1000 | ME, PSP-3008 |
|---|---|---|---|
| 0x00, 0x04 | 0xCCCCCCCC | 0xFFFFFFFF | 0xFFFFFFFF |
| 0x08, 0x0C | 0 | 0xFFFFFFFF | 0xFFFFFFFF |
| 0x10 | 0 | 0xFFFFFFFC | 0xFFFFFFFC |
| 0x14–0x2C | 0 | 0xFFFFFFFF | 0xFFFFFFFF |
| 0x30 | 0 | 0x000F3FFF | 0x000F3FFF |
| 0x34 | 0 | **0x00000F03** | **0x00003F03** |
| 0x38 | 0 | 0x0000000F | 0x0000000F |
| 0x3C | 0 | 0 | 0 |
| 0x40 | 0xFFFFFFFF | 0x00000003 | 0x00000003 |
| 0x44 | 0xFFFFFFBF | **0x001F001F** | **0x003F003F** |

Evidence: main CPU [L298-L299](../results/cmpbench/cmpbench_log_psp1000_b6.txt#L298-L299), [L321-L322](../results/cmpbench/cmpbench_log_psp1000_b6.txt#L321-L322), [L336-L337](../results/cmpbench/cmpbench_log_psp1000_b6.txt#L336-L337) (PSP-1000) and the same lines in
[psp3008_b6](../results/cmpbench/cmpbench_log_psp3008_b6.txt#L298-L299); ME [L333-L334](../results/cmpbench/cmpbench_log_psp1000_b6.txt#L333-L334) (PSP-1000), [L333-L334](../results/cmpbench/cmpbench_log_psp3008_b6.txt#L333-L334) (PSP-3008).

- The main CPU's values did not change across the ME start, the window scan and the stop.
- The ME reads other values at the same addresses. Only two words differ between the models, and they differ as
  0x1F against 0x3F, that is 32 against 64 [I: perhaps the RAM size in MB, minus 1; not tested].
- None of these words marks a 16 MB boundary, so R5 does not explain why the ME stops at 0x09000000 [I].

## 12. Profiling: PROFV2, PROFGE, PROFK [M]

A profiler for a PSP game has to say which part of the frame is slow, what the GE spends on each render pass, and
what the profiler itself costs, and it cannot check any of that by itself. Three benches test SandstoneProfiler v2
([SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools): [profiler v2](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/profiler_v2.md),
[gesamp pass replay](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/gesamp.md#pass-replay)) against known truth, on the PSP-1000 and the PSP-3008 at
333 MHz (measured 332.0 and 331.3 MHz). PROFCAL, the bench that first measured the profiler's parts (timer reads,
zones, hooks, the sampler), is published as source only ([profcal/](../profcal/)); its results and every earlier
build are in the [research notes](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/PROFILER_V2_RESEARCH.md), section 11.

### 12.1 PROFV2: the profiler on a frame of known cost

[profv2/README.md](../profv2/README.md). A synthetic frame: two instrumented spins (physics, ai), full-screen sprites
for the GE, and in some scenarios a 128 KB read. Seven scenarios of 300 frames; the first 30 are warm-up. `game.c` is
built twice, with the profiler and without it, for an interleaved A/B. Build 5:

| check | PSP-1000 | PSP-3008 |
|---|---|---|
| C6 sampled self share against the zones, CPU scenario: physics / ai | 59.36 / 39.91 % against 59.8 / 40.2 | 59.45 / 39.88 % against 59.8 / 40.2 |
| C8 verdicts: CPU, GE and PRESENT scenarios, 270 frames each | all right | all right |
| C8 PACING: frames with the planned vblank count | 270 of 270 | 270 of 270 |
| C8 IO: read frames judged IO | 9 of 9 | 9 of 9 |
| C9 MEMIO: frames with exactly 20 allocs, 19 frees, 7,360 bytes | 270 of 270 | 270 of 270 |
| C10 reads counted exactly (3 calls, 131,072 bytes) | 27 of 27; IO scenario 9 of 9 | the same |
| C12 A/B of the CPU scenario's work, off / on | 20.125 / 20.414 ms: **+289 µs** | 20.116 / 20.402 ms: **+286 µs** |
| C12 the profiler's own estimate, low .. high | 237 .. 432 µs: PASS | 237 .. 470 µs: PASS |
| THREADS raw samples: main / worker / idle, against the run clocks | 41.58 / 28.63 / 29.79 % against 41.10 / 30.35 / 28.55 | 41.22 / 29.08 / 29.70 % against 40.78 / 30.40 / 28.81 |
| THREADS after the wake correction | 41.58 / 30.44 / 27.98 % | 41.22 / 30.46 / 28.32 % |

Logs: [L4-L18](../results/profv2/psp1000_b5/profv2_log.txt#L4-L18) (PSP-1000), [L4-L18](../results/profv2/psp3008_b5/profv2_log.txt#L4-L18) (PSP-3008). C6 and THREADS are read on the PC from the
captures in the same folders, with each build's `.sym` (research notes, sections 11k and 11m).

- **C12 is where builds 1–3 went wrong.** A frame of the CPU scenario has about 33 samples, but only about 20 interrupt
  a running thread; the other 13 land while the main thread waits for the GE or the vblank, and they cost idle time,
  not frame work. Builds 2–3 counted all of them, and also calibrated a sample with the handler frozen (7.8 µs
  against 11.2 µs with the real handler). Counting only on-CPU samples, at the real handler's cost, the estimate
  brackets the A/B on both models; the profiler costs about 1 % of the CPU scenario's 33 ms frame.
- **The sampler is pulled to thread wakes.** Of the worker's wakes from `sceKernelDelayThread`, 243 of 600
  (PSP-1000) and 204 of 610 (PSP-3008) had a sample 40–60 µs before the worker's own end-of-wait marker, where an even
  spread puts about 12. The VTimer and the sleep share the system timer, so the sample is taken at the wake, before
  the worker runs, and reads main or idle. The correction (an idle sample up to 100 µs before a registered thread's
  wake goes to that thread) was fitted on the PSP-1000 and held on the PSP-3008, where it was not fitted: all three
  shares within 0.5 points there; on the PSP-1000 main and worker within 0.5, idle 0.57.
- **A zone includes the time of a higher-priority thread that runs inside it.** In THREADS main's ai zone read 7.09 ms
  for 4 ms of work. Read zones together with the run clocks.

#### Builds 6–8: hardware counters per zone, capture version 3

Build 6 adds the CPU's hardware counters (cycles, memory stall, bus, loads, cache misses, writebacks) per frame and per
zone. They are read from user mode through a window that a small kernel call opens once at start (through ARK's
kubridge) and closes at exit. Build 8 adds the profiler's capture version 3. Results:
[psp1000_b7](../results/profv2/psp1000_b7/profv2_log.txt), [psp3008_b7](../results/profv2/psp3008_b7/profv2_log.txt),
[psp3008_b8](../results/profv2/psp3008_b8/profv2_log.txt).

| check | PSP-1000 (build 7) | PSP-3008 (build 7) | PSP-3008 (build 8) |
|---|---|---|---|
| H1 frame delta minus an empty frame, against the count: cached loads, pointer-chase D-miss, uncached loads, I-miss, writebacks | ×1.0004, 1.0016, 1.0003, 1.0086, 1.0024 | ×1.0004, 1.0016, 1.0003, 1.0087, 1.0024 | ×1.0003–1.0084 |
| H1 zone delta: D-miss, I-miss | ×1.0013, 1.0072 | ×1.0013, 1.0073 | the same |
| H2 memory-stall share of the cycles: ALU zone / pointer-chase zone | 1.04 / 91.36 % | 1.00 / 91.37 % | 0.70 / 91.35 % |
| H3 cost of the per-zone counters, 400 zones, interleaved A/B | +550 µs, estimate 568 | +551 µs, 568–572 | +547 µs, 562 |
| H4 enable cleared on purpose: re-enables, invalid frames | 1, 1 | 1, 1 | the same |
| H5 window closed at exit: bus register read back | 0 (X) | 0 (X and HOME) | 0 (X) |
| H7 main-zone stall with / without a memory-bound worker thread | 32.04 / 1.14 % | 32.1 / 1.2 % | the same |
| C12 the whole profiler, A/B against its estimate | PASS | +359 / +353 µs, 316–483: PASS | +307 µs, 261–479: PASS |

- **The counters are global.** A zone also counts what a higher-priority thread did inside it: H7's ALU zone shows
  32 % memory stall while a pointer-chasing worker runs. The PC tool flags such zones as "mixed".
- **Per-zone counters cost about 1.4 µs per zone, and one frame snapshot 0.6 µs.** The profiler counts both in its
  own estimate, and C12 passes with them.
- **Build 6 had a kernel-snapshot fallback that read nothing and powered a PSP-1000 off once.** It called the kernel
  once per frame, through `kuKernelCall`. The bench attached it without its flag, so the counters never started; the
  kernel side only made empty round trips. The cause of the power-off is unknown. Build 7 removed the fallback: no
  path calls the kernel once per frame.

**Capture version 3, build 8 (PSP-3008), against known answers:**

| test | result | pass |
|---|---|---|
| G1 GE cause breakdown in one run: half the sprites | GE 21.77 → 10.92 ms: 49.8 % saved | 50 ±5 % |
| G1 1-pixel scissor (fill share) | GE 21.77 → 0.25 ms: fill is 98.8 % of the GE time | ≥ 85 % |
| P1 a real CPU/GE pipeline, GE-bound: CPU 14.00, GE 19.87 ms | frame 19.80 ms, overlap 14.46 ms, 120 of 120 frames pipelined | frame ≈ the longer, overlap ≈ the shorter |
| P2 the same, CPU-bound: CPU 20.00, GE 13.89 ms | frame 20.42 ms, overlap 13.87 ms, 120 of 120 pipelined | the same |

- The GE costs 272 µs per full-screen flat sprite at 333 MHz, nearly all of it pixel fill.
- On the PC, the profiler's tool names P1 GE-bound (122 frames) and P2 CPU-bound (125 frames). A pipeline breaks the
  old "GE wait = frame − CPU − present" arithmetic, and the overlap formula is right with it:
  - CPU work = frame − GE wait − vblank wait;
  - overlap = CPU work + GE busy − frame.
- Each test was saved as its own scene. The crash-safe session log wrote 14 lines; the watchdog file named the last
  phase.
- **Not done yet:** pulling the power during a run to show the log keeps its tail.

### 12.2 PROFGE: GE time per pass

[profge/README.md](../profge/README.md). The usual way to mark passes, `sceGuSignal`, is early: the SIGNAL interrupt
fires when the GE's command reader fetches it, up to ~1.35 ms before the draws in front of it finish (section 4.1).
PROFGE tests gesamp's pass replay: after the frame, the frame's own display lists are replayed up to each pass marker
(pass k = prefix k − prefix k−1), and each prefix again under a 1×1 scissor for the vertex side. The truth is each
pass baked alone into a call list and timed saturated. Nine frames: three passes (fill-bound quads with the clear,
2-pixel strips, sprites) built fast, CPU-starved, as CALLs with and without an extra SIGNAL, and over two lists; a
vertex-bound frame (VB), a fill-bound frame (J16) and a frame without markers.

| build 6 | PSP-1000 | PSP-3008 |
|---|---|---|
| G1 largest error of a pass replay, points of frame time (23 passes) | 0.66 | 0.74 |
| G1 the same passes from SIGNAL times | −54 … +56 points | −55 … +56 points |
| G2 vertex side under a 1×1 scissor | 23 of 23 PASS | 23 of 23 PASS |
| G2 strip passes against GEBENCH's 30.56 ns per vertex | ×0.997 … 1.05 | ×0.997 … 1.04 |
| G3 1000 replays over all 9 frames: image, GE context, patched words | 1000 of 1000 | 1000 of 1000 |
| G5 in-place replay, frame list at +0 / +16 / +32 / +48 bytes of a 64-byte line | F3k at +0 fails (mean error 31 points); the other 35 cases pass | the same |

Logs: G1 [L31-L53](../results/profge/psp1000_b6/profge_log.txt#L31-L53), G2 [L54-L76](../results/profge/psp1000_b6/profge_log.txt#L54-L76), G3 [L77](../results/profge/psp1000_b6/profge_log.txt#L77), G5 [L80-L116](../results/profge/psp1000_b6/profge_log.txt#L80-L116) (PSP-1000); the same lines in
[psp3008_b6](../results/profge/psp3008_b6/profge_log.txt). Screenshots: [p. 1](../screenshots/profge/psp3008_profge_b6_p1.png),
[p. 2](../screenshots/profge/psp3008_profge_b6_p2.png), [p. 3](../screenshots/profge/psp3008_profge_b6_p3.png),
[p. 4](../screenshots/profge/psp3008_profge_b6_p4.png) (PSP-3008), [p. 1](../screenshots/profge/psp1000_profge_b6_p1.png) (PSP-1000).

- **SIGNAL times move GE time from one pass to the next.** On the fill-bound pass they were 44 points of the frame
  short and on the strip pass after it 46 points long; over CALL lists 55 and 56.
- **Replay copies of the lists, never the lists you just patched.** Builds 4 and 5 on the PSP-3008 showed that the
  frame list's own position decides: with the list on a 64-byte boundary every pass replay ran nothing, at 48 bytes
  in the cuts were ignored, while replays that patch nothing were right. The failing step was always a replay at the
  address where the list had just been patched. Build 6's gesamp patches and replays fresh copies (cuts and signal
  NOPs in the copy, jumps moved into it); G5 shows the old way still failing on both models and the copies right.
- Build 1 powered a PSP-1000 off during its run and left nothing behind; from build 2 a trail file is written before
  every step, and a watchdog writes the log if the program stops for 5 s.

### 12.3 PROFK: CPU counters and the interrupted PC (kernel mode)

[profk/README.md](../profk/README.md) lists every kernel access. Both programs run kernel code through ARK's kubridge;
read the [safety note](../README.md#profk-safety-kernel-mode) before you run them. Each step was approved on its own
from SandstonePSPTools' [kernel write table](https://github.com/SandstoneDev/SandstonePSPTools/blob/main/docs/PROFILER_V2_KERNEL_WRITE_TABLE.md).

**K1, PROFK1 build 2: the 20 registers at 0xBC400000.** `k1_start` reads the enable word (0 on both consoles), writes
1, and the end of the run writes the original back (rc 0); 0xBC400050 is never accessed. One snapshot of the 20 words
through `kuKernelCall` costs 128 µs (median of 21, 127–131). Each workload runs 3 times between two snapshots; the
table gives the median minus an empty window, against the expected count:

| workload | expected | register (pspsdk name) | PSP-1000 | PSP-3008 |
|---|---|---|---|---|
| l1load: cached loads | 2,000,000 | 11 cached_load | ×1.0000 | ×1.0004 |
| store: cached stores | 2,000,000 | 12 cached_store | ×1.0002 | ×1.0002 |
| chase: DDR pointer chase | 262,144 misses | 14 d_miss | ×1.0013 | ×1.0011 |
| uncload: uncached loads | 262,144 | 9 uncached_load | ×1.0003 | ×1.0003 |
| uncstore: uncached stores | 262,144 | 10 uncached_store | ×1.0000 | ×1.0000 |
| fpu: `add.s` | 2,000,000 | 17 fpu_inst | ×1.0000 | ×1.0000 |
| vfpu: `vadd.s` | 2,000,000 | 18 vfpu_inst | ×1.0000 | ×1.0000 |
| imiss: 64 passes over 64 KB of straight code | 65,536 | 13 i_miss | ×1.0085 | ×1.0083 |
| wb: dirty-line writebacks over 4 MB | ~196,352 | 15 d_writeback | ×1.0022 | ×1.0023 |

Logs: [L102-L134](../results/profk/psp1000_b2/profk1_log.txt#L102-L134) (PSP-1000), [L102-L134](../results/profk/psp3008_b2/profk1_log.txt#L102-L134) (PSP-3008); enable word [L32](../results/profk/psp1000_b2/profk1_log.txt#L32), [L137](../results/profk/psp1000_b2/profk1_log.txt#L137).

- Registers 1 (systemck) and 2 (cpuck) count cycles. Over a 200 ms sleep register 1 kept counting (331 per µs) while
  register 2 read 2.8 per µs: the CPU halts. Register 7 (sleep) +258 k.
- Registers 4 (memory) and 8 (bus_access) count stall and bus cycles under DDR, uncached, I-miss and writeback
  traffic; register 3 (internal) moves with cached stores (+3.5 M for 2 M). Registers 5, 6, 16 and 19 stayed within
  1,000 of empty.
- **pspsdk's order is right; PSPTEK's, shifted by one, is not.**
- **Build 1 powered the PSP-1000 off at its `fpu` workload.** K2a's dump of the thread context (below) showed why: the
  firmware starts each thread with its FPU registers set to the signalling NaN 0x7F800001 and FCR31 = 0x00000E00
  (traps on invalid, divide-by-zero and overflow), and build 1 added 0 to `$f0..$f7`, which it had never written.
  Build 2 clears the trap enables (FCR31 → 0x01000000), writes every FPU and VFPU register before use, makes a dry
  pass of every workload with the counters off and logs each step before it runs. Its kernel functions are the same
  instructions as build 1's. It ran clean on both models.
- A power cycle clears the enable bit: build 2 started after build 1's power-off and read 0.

**K2a, PROFK2A build 1: where a kernel sampler finds the interrupted PC.** Read-only. A VTimer handler in
`profk2a.prx` records CP0 EPC, Status and Cause, CP0 control register 14, its own `$sp`, 64 words at the
control-register-14 address and 256 words above `$sp`, while the main thread spins in two loops at known addresses
(phases A and B), sleeps (S) or loops on a syscall (Y); 64 samples per phase.

| | PSP-1000 | PSP-3008 |
|---|---|---|
| EPC (`mfc0 $14`) inside the spin loop, phase A / B | 63 / 64 of 64 | 64 / 64 of 64 |
| the spin-loop PC at word 14 of the control-register-14 area, A / B | 63 / 64 | 64 / 64 |
| the spin loop's return address at word 47, A / B | 63 / 64 | 64 / 64 |
| control register 14: main thread / idle thread (phase S) | 0x88097580 / 0x88049680 | 0x88097880 / 0x88049680 |
| the handler's `$sp` | 0x88028490 every time | 0x88028490 every time |

Logs: [L11-L29](../results/profk/psp1000_b1/profk2a_log.txt#L11-L29) (PSP-1000), [L11-L29](../results/profk/psp3008_b1/profk2a_log.txt#L11-L29) (PSP-3008; a second run in
[run2/](../results/profk/psp3008_b1/run2/profk2a_log.txt) gave the same offsets, with the main thread's area at 0x881F0300).
The PSP-1000's one miss was inside `sceKernelGetSystemTimeLow`, which that phase's loop calls.

- CP0 control register 14 points to the interrupted thread's saved context, one area per thread. Its words: 10 FCR31,
  13 Status, 14 EPC, 16 Cause (bit 31 = branch delay), 17–47 r1–r31 (sp = 45, ra = 47), 48–63 the FPU registers
  (research notes, section 11n).
- In the syscall phase the EPC lies in kernel text.
- So a kernel sampler can take the PC from EPC directly, or from word 14. That sampler (K2b) is not built; it needs its
  own approval.

What this means for ports [I]: time GE passes with a replay of copied lists, correct thread shares for the wake bias,
and count a profiler's own cost from the on-CPU samples only. Write every FPU register a thread reads.

## 13. Traps we hit (useful for anyone writing PSP homebrew)

1. **No current directory under ARK.** A program launched from the XMB has no kernel working directory, so relative paths
   fail with `0x8002032C` (SCE_KERNEL_ERROR_NOCWD). Call `sceIoChdir` on the folder from `argv[0]` [M].
2. **A heap that takes (almost) all memory breaks stdio.** In our engine (built with an older pspsdk, where
   `PSP_HEAP_SIZE_KB(-1)` meant "all but 1 KB") file reading broke (`fgets` returned nothing, `fread` hung) [M].
   Leave a few MB outside the heap. On modern pspsdk any negative size means "all but `PSP_HEAP_THRESHOLD_SIZE_KB`"
   (default 512 KB), so set the reserve with `PSP_HEAP_THRESHOLD_SIZE_KB(4096)`.
3. **ARK locks the CPU clock.** The default `always, cpuclock:333, on` turns every clock-setting call into a no-op
   that returns 0 (MEBENCH asked for 222 and for 333/166/166 and still measured 330 MHz).
   Under overclock the getters keep reporting 333. Hold SELECT at boot to skip ARK's settings [M]+[S].
   POWERBENCH hit it again: a 333 request with ARK still at "443" returned 0 and ran at 451 MHz (section 8).
4. **PPSSPP hides crashes.** It ignores bad memory accesses: an engine ran 600 frames there and crashed at once on the PSP [M].
5. **The stall-address quirk:** see section 4 [M]+[S].
6. **ARK's profile names are not the clocks.** "443" ran both cores at 454 MHz; the fixed "133" profile ran the PLL at
   ≈189 MHz and the main CPU at 131 MHz (section 7) [M].
7. **A partition 5 allocation hangs every system dialog.** Even an alloc + free from user mode leaves `sceUtility*`
   dialogs in INIT until the program exits. Use the volatile lock instead (section 9) [M].
8. **Give the volatile block back on the POWER switch bit, not on SUSPENDING.** A program that waits for SUSPENDING
   while it holds the block blocks the sleep (section 9) [M].
9. **A new thread's FPU registers hold signalling NaNs, and its FPU traps are on.** Reading one before writing it
   raises an invalid-operation trap; PROFK1 build 1 powered a PSP-1000 off that way (section 12.3) [M].
10. **Never replay a GE list at the address where you just patched it.** At one list position the replay ran nothing
    on both models; replay a copy (section 12.2) [M].

## 14. Open questions

- Why test A (vertices in VRAM, all culled) gives 34.3, 33.9 or 32.7 M/s on different launches.
- The `GEOMETRY_CLOCK` register bit (0xBD400200): its meaning is unknown everywhere, and testing it needs kernel code.
- The ME measures 331.35 MHz at "333" (−0.5%): is the PLL or the 1 MHz timer off?
- 0xBC200008 read 0x01FF01FF (1:1) in every MEBENCH run. It may be the ME's own clock ratio; nothing here varied it.
- Why `sceKernelDelayThread(0)` took 219 µs in some runs and 7 µs in others.
- How the ME, the main CPU and the GE slow each other down on the DDR (MEBENCH phase 2).
- The battery current at each clock and load: POWERBENCH logs it, but needs a run on an original Sony battery (section 8).
- The base clock of PLL index 4, and so why the DR01 plugin's 20/1 setting measured 366.4 MHz and not ≈368.
- Why a freed partition 5 block keeps system dialogs in INIT (section 9). The dialog loads its modules into partition 5,
  but how a freed block stops that is not known.
- ARK's "+16MiB" setting and `MEMSIZE=2` (partition 2 = 40 MB by ARK's source) were not measured.
- Why DMA between the heap and the volatile area runs at 281 MB/s on the PSP-1000 and 196 MB/s on the PSP-3008, while
  heap-to-heap DMA is 195 MB/s on both (section 10).
- Why the VFPU write-buffer fill into RAM is 3–5% slower on the PSP-1000 (section 10).
- Whether the PSP-1000's power-off in the first MEBENCH run was the battery (section 10). A run on an original
  battery, charged above 50%, would tell.
- MSBENCH on the PSP-1000 with the same card and free space as on the PSP-3008 (section 10).
- What makes the ME's eDRAM live or inert in a start, and whether the PSP-1000's can be live with another placement
  of the ME code (section 7).
- What the ME's values of 0xBC000030–0xBC000044 mean, and what limits the ME to 16 MB of main RAM (section 11).
- Why a GE list replayed at the address where it was just patched runs nothing when the list starts on a 64-byte
  boundary (section 12.2).
- K2b, a kernel PC sampler built on K2a's word 14, is not built (section 12.3).

## 15. Sources

- Hot Chips 16 PSP presentation (Sony, 2004): https://old.hotchips.org/wp-content/uploads/hc_archives/hc16/3_Tue/8_HC16_Sess8_Pres1_bw.pdf
- PC Watch, PSP spec report (2003): https://pc.watch.impress.co.jp/docs/2003/0804/kaigai009.htm
- ps2dev wiki, PSP hardware specifications (2005, archived): https://web.archive.org/web/20050717235445/http://wiki.ps2dev.org/psp:hardware_specifications?do=export_raw
- chp, "Vertex Performance" (ps2dev forums, 2006, mirror): http://lukasz.dk/mirror/forums.ps2dev.org/viewtopic870c.html?t=4703
- uOFW (open-source PSP firmware): https://github.com/uofw/uofw
- PPSSPP GE documentation: https://www.ppsspp.org/docs/psp-hardware/gpu/
- pspautotests: https://github.com/hrydgard/pspautotests
- ARK custom firmware: https://github.com/PSP-Arkfive/ARK-5 (the extra-memory layout: `Compat/PSP/src/high_mem.c`, `SystemControl/src/settings.c`)
- pspsdk (`PSP_HEAP_SIZE_KB`, `PSP_HEAP_THRESHOLD_SIZE_KB`, build.mak's `MEMSIZE`): https://github.com/pspdev/pspsdk
- febblin, PsPOverclock (experimental overclock plugin; build DR01 was run in section 8): https://github.com/febblin/PsPOverclock
- crazyc, "scePowerSetClockFrequency" (ps2dev forums, 2007, archived): https://web.archive.org/web/20090914080845/http://forums.ps2dev.org/viewtopic.php?t=7937
- SandstonePSPTools, profiler v2, gesamp and their research notes (section 12): https://github.com/SandstoneDev/SandstonePSPTools/tree/main/docs
