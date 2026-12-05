# PSP hardware benchmarks: full report

**English** · [Русский](REPORT.ru.md)

Measured in December 2026 on one PSP-3008. Tags used in this report:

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
- With ARK's CPU overclock to 443 MHz the GE speeds up as well: 44.8 M/s *visible* triangles (vertices in RAM).

## 2. Test setup

| | |
|---|---|
| Console | PSP-3008, motherboard TA-095v2 (09g), firmware 6.61 (shipped with 6.35), region EU |
| Custom firmware | ARK. Its active settings file is `PSP/SAVEDATA/ARK_01234/SETTINGS.TXT`: `cpuclock:333`, `mscache:16k` |
| Memory card | KIOXIA microSDXC 64 GB, UHS-I U1, in an unbranded microSD → Memory Stick PRO Duo adapter (marking OS-0003MS). FAT32, 32 KiB clusters |
| Clocks | 333/166 MHz, confirmed with a fixed 5-cycle loop: 30 238 µs per 2M iterations ≈ 331 MHz. ARK "443": 22 066 µs ≈ 453 MHz |
| Toolchain | pspdev, user mode only. No kernel code |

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
- **Mipmaps on big textures are only free when they are actually minified.** Close-up surfaces lose 46%. Either bind a
  single level for near objects, or use a LOD bias of +0.5 when a slightly softer look is acceptable.
- **Trilinear filtering is free**, so use it whenever you use mipmaps.
- **Pad non-power-of-two textures and swizzle them.**
- **Avoid DXT for speed.**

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

## 7. Traps we hit (useful for anyone writing PSP homebrew)

1. **No current directory under ARK.** A program launched from the XMB has no kernel working directory, so relative paths
   fail with `0x8002032C` (SCE_KERNEL_ERROR_NOCWD). Call `sceIoChdir` on the folder from `argv[0]` [M].
2. **`PSP_HEAP_SIZE_KB(-1)`** gives the heap all memory but 1 KB. In our engine this broke file reading
   (`fgets` returned nothing, `fread` hung). Leave a few MB outside the heap [M].
3. **ARK locks the CPU clock.** The default `always, cpuclock:333, on` turns every clock-setting call into a no-op.
   Under overclock the getters keep reporting 333. Hold SELECT at boot to skip ARK's settings [M]+[S].
4. **PPSSPP hides crashes.** It ignores bad memory accesses: an engine ran 600 frames there and crashed at once on the PSP [M].
5. **The stall-address quirk:** see section 4 [M]+[S].

## 8. Open questions

- Why test A (vertices in VRAM, all culled) gives 34.3, 33.9 or 32.7 M/s on different launches.
- The `GEOMETRY_CLOCK` register bit (0xBD400200): its meaning is unknown everywhere, and testing it needs kernel code.

## 9. Sources

- Hot Chips 16 PSP presentation (Sony, 2004): https://old.hotchips.org/wp-content/uploads/hc_archives/hc16/3_Tue/8_HC16_Sess8_Pres1_bw.pdf
- PC Watch, PSP spec report (2003): https://pc.watch.impress.co.jp/docs/2003/0804/kaigai009.htm
- ps2dev wiki, PSP hardware specifications (2005, archived): https://web.archive.org/web/20050717235445/http://wiki.ps2dev.org/psp:hardware_specifications?do=export_raw
- chp, "Vertex Performance" (ps2dev forums, 2006, mirror): http://lukasz.dk/mirror/forums.ps2dev.org/viewtopic870c.html?t=4703
- uOFW (open-source PSP firmware): https://github.com/uofw/uofw
- PPSSPP GE documentation: https://www.ppsspp.org/docs/psp-hardware/gpu/
- pspautotests: https://github.com/hrydgard/pspautotests
- ARK custom firmware: https://github.com/PSP-Arkfive/ARK-5
