# Practical observations for PSP developers

**English** · [Русский](OBSERVATIONS.ru.md)

Short, practical notes collected while building and running these benchmarks on a PSP-3008 (TA-095v2, firmware 6.61 with ARK).
Each note is tagged:
- **[M]**: measured on the real console.
- **[S]**: taken from documentation or firmware sources.
- **[I]**: our inference from the measurements.

Follow the links for the numbers behind each note. The full story is in the [report](REPORT.md).

## Graphics (GE)

- **Vertices go in main RAM, textures in VRAM.** [M]
  - Visible 2-pixel triangles reach 32.7 M/s with vertices in RAM, against 22.7 with vertices in VRAM.
  - With a 256×256 texture, the best placement (texture in VRAM, vertices in RAM) beat the worst (both in RAM) by 58%.
  - The GE fetches vertices and texels over the same buses, so keep the two in *different* memories.
  - [GEBENCH T1–T4](REPORT.md#results-million-triangles-per-second-m)
- **Tiny triangles cost nothing extra.** [M] With vertices in RAM, culled, 2-pixel and 0.5-pixel triangles all run at exactly 32.72 M/s. The limit is vertex fetch, not drawing.
- **Never use indexed drawing.** [M] The GE reuses no vertices: a triangle list costs 3 vertices per triangle at the same 33 M vertices/s as strips.
  - Indexed vertices are fetched 4–6× slower: 5 M/s from RAM, 9–11 M/s from VRAM, u8 or u16 alike.
  - An indexed triangle list ran 19× slower than strips (1.7 vs 32.7 M triangles/s, vertices in RAM).
- **The gum matrix stack is expensive on the CPU:** translate + rotate costs 18 µs per object. Every other `sceGu*` call costs 0.1–0.2 µs, and a CALL of a prebuilt object packet 0.12 µs. [M]
- **`GU_SPRITES`** are 2–3× faster than triangles for 8×8 rects, equal at 16×16, and 20% slower at 64×64. [M]
- **The alpha test, blending and the stencil test are free;** fog is free without a texture. [M]
- **Primitives that leave the 4096-px guard band are discarded whole.** A quad 20× the screen drew nothing. Tessellate or clip big ground polygons. [M]
- **Skipping TFLUSH after a texture change is not safe:** every pixel was drawn from the old texture's cached texels. [M]
- **Vertex size is speed.** [M] 6 B → 22.7, 8 B + texture → 16.8, 10 B → 15.7, 36 B → 10.5 M triangles/s. Use `s16`/`s8` coordinates and `u8` UVs where you can.
- **Vertex formats, one component at a time** (GEBENCH b11, 333; [report](REPORT.md#vertex-formats-8-bit-16-bit-and-float-m)). [M]
  - s16 positions with the vertices in main RAM draw visible 2-px triangles at 33.0 M vertices/s, the same as culled ones. From VRAM: 22.9.
  - Free: u8 UV, 16-bit colour (5650/5551/4444). u16 UV and s8 normals cost 8.5%, 8888 colour and s16 normals 6.4%.
  - Expensive: f32 UV −19%, f32 normals −30%, one skinning weight −32%, four weights −77% (5.3 M vertices/s).
  - Full vertices (UV + normal + position): 8-bit 22.7, 16-bit 18.4, float 11.8 M triangles/s.
  - A bare s8 position (3-byte vertex) runs at only 20.0 from RAM, even all culled. Inside an 8-byte vertex s8 is free.
- **The vertex size rule is right on hardware.** [M] Each component is aligned to its own element size and the vertex is padded to the largest one: s8 position alone 3 B, f32 UV + s16 position 16 B, 8888 colour + s16 position 12 B. All 50 layouts drew the reference pixels exactly.
- **s8 positions crack chunk seams.** [M] The s8 step is 1/254 of the box (2 m prop: 7.9 mm step, 5.8 mm max error; 50 m chunk: 197 mm / 145 mm). Two 50 m terrain tiles in their own boxes showed 293 crack pixels with s8 and none with s16 (0.59 mm max error on 50 m). Use s8 only for small objects.
- **Draw calls cost ~0.2 µs each.** [M] 2 triangles per draw runs at 7 M/s, 32 per draw at 30 M/s, 240 per draw reaches the peak. Batch to ≥ 32 triangles.
- **Lights are not free.** [M] Per vertex:
  - a directional light costs 17 ns;
  - a point or spot light costs 87 ns, 5× as much;
  - each extra skinning weight costs about 40 ns;
  - a CLUT load costs ~1 µs, about 5 texture rebinds.
  - Prefer baked vertex colour or directional lights.
  - Keep skin weights ≤ 2.
  - Sort draws by CLUT.
- **A 32-bit frame buffer is cheap.** [M] With depth test it cost 2.5% on tiny triangles, and on a textured fill-bound surface it cost 2%.
- **Give vertex work to the GE, not the CPU** (GEBENCH b12, 333; [report](REPORT.md#offload-cpu-vs-vfpu-vs-ge-m)). [M] µs per 1000 vertices, scalar CPU / VFPU / CPU left when the GE does it + the GE's own time:
  - transform 428 / 229 / 1.9 + 32; 4-bone skinning 1143 / 569 / 2.3 + 188; 8 bones 1838 / 899 / 2.7 + 357;
  - a skinned, lit "character" (4 bones, position and normal, 1 directional light): 1978 / 844 / 2.6 + 261.
  - The VFPU halves the CPU cost; the GE removes nearly all of it, and its own time is 5–19× less than the scalar CPU's.
  - Rebuilding a mesh's GE data every frame costs 0.42 µs per vertex (434 µs for 1024 vertices); calling a prebuilt list costs under 1 µs per mesh.
  - The GE holds 8 bone matrices [S]: split skins with more bones into triangle groups of ≤ 8 bones. [I]
- **Build the frame's display list as `GU_SEND` and enqueue it once.** [M] In ASSETBENCH this halved the CPU time to
  build the list against `GU_DIRECT` (1.25 → 0.46 µs per draw), with an identical frame. [I] `GU_DIRECT` moves the GE
  stall address, a kernel call, on every CALL and PRIM.
- **Split big triangles for the guard band only where the camera can get close.** [M] Splitting only the ground, not
  every mesh, cut 84 k triangles and 31% of GE time in ASSETBENCH's city scene.
- **Bezier patches are fast.** [M] 16×16 tessellation gives 55.7 K patches/s (28.5 M triangles/s), 96% of Sony's 58 K.
- **Check every VRAM region's size yourself.** [M]+[I] A mesh written past the end of VRAM did not crash, because VRAM is mirrored. The extra bytes silently land at the start of VRAM, on top of whatever is there.

## Textures and fill (big scenes)

All numbers are Mpix/s at 333 on 87.8% of the screen, 128-pixel triangles, bilinear filtering, textures in RAM.
Details: [report, big scenes](REPORT.md#big-scenes-large-textures-and-a-gta-like-frame-m).

- **The 8 KB texture cache is not the problem; the format is.** [M]
  - A texture that fits the cache costs nothing: 510 against 514 without a texture.
  - A swizzled 256×256 texture: 4-bit CLUT 360, 8-bit CLUT 270, 16-bit 89, 32-bit 49, DXT1 43.
- **Always swizzle.** [M] A linear 8-bit texture runs at 152 (−44%), a linear 32-bit one at 17 (−65%).
- **Mipmaps decide distant surfaces.** [M]
  - Without mipmaps, 2 / 4 / 8 texels per pixel run at 179 / 23 / 6.
  - With mipmaps they run at 349 / 510 / 510, as fast as a flat colour.
- **At exactly 1 texel per pixel, mipmapping cost 24–47%** (206 nearest / 143 bilinear against 270). [M]
  - The cause: with more than one level bound, the texture cache is split between even and odd levels. [S]+[M]
    Filter and level choice don't matter, and a 32×32 texture that fits the cache loses nothing.
  - Fix: bind a single level for close objects that are fill-bound. A LOD bias of +0.5 measured 422 Mpix/s here, but do
    not use it as a general fix: in a 3D scene the default level is already too blurry (next note).
- **The GE picks the automatic mip level from depth and texel density, not from the screen:** level = log2(depth × texel density) − 5.68 + bias. [M]
  - Measured by ASSETBENCH (our asset-pipeline benchmark, not public yet) over 4 texture sizes × 3 UV densities
    (sd 0.015). TEXSCALE, the UV format and the view angle don't matter.
  - With bias 0 every texture is ~2.2 levels blurrier than 1 texel per pixel (fovy 60, 272 px).
  - One global bias fixes all textures: **bias = 5.68 − log2(f_px)**, f_px = (screen height / 2) / tan(fovy / 2):
    −2.2 at fovy 60. Other fovy: derived, not measured. [I]
  - A sharper per-texture bias cost +2…6% of GE time; level 0 everywhere cost +11…39%. Keep mipmaps, fix the bias.
  - PPSSPP picks the level from screen derivatives and hides all of this.
  - [report, mipmaps on hardware](REPORT.md#mipmaps-on-hardware-which-level-the-ge-picks-m)
- **Texels in VRAM: −54% GE time; swizzled: −35%; both, with a 16-bit palette: −58%.** [M] (ASSETBENCH, a city scene at 333.) The palette
  size barely matters (−1.6%).
- **Trilinear filtering is free** compared with LINEAR_MIPMAP_NEAREST. [M]
- **Pad non-power-of-two textures to a power of two and swizzle them:** a 480-wide linear texture ran at 63, padded to 512 and swizzled at 145. [M]
- **All texture functions are free:** MODULATE, DECAL, REPLACE, ADD, colour doubling and texture offset. [M]
- **Textures in VRAM help more the fatter the texel:** T8 +7%, 32-bit +50%. [M]
- **Every `sceGuTexImage` flushes the texture cache: ≈ 6.5–7 µs per rebind**, even of the same texture. [M]
  - The cost is the cache refill after the TFLUSH, not the commands. Hand-written commands and a prebuilt CALL packet cost the same, and a second TFLUSH adds nothing.
  - Switching between 8 or 64 textures costs exactly the same as rebinding one.
  - Sort by texture and skip redundant binds.
- **Palettes:** reloading a 256-colour palette costs 1.28 µs (32-bit) or 0.72 µs (16-bit) per draw. [M]
  - Switching between up to 32 sixteen-colour palettes already on chip (the CSA field, T4) is free (0.007 µs).
  - The palette format does not change the fill rate.
- **DXT is the slowest format** (DXT1 43, DXT3/5 40 Mpix/s), and slower still in VRAM (35). [M] It saves memory, not time.
- **Blending and the depth test were free; fog cost 41%** on a textured fill-bound surface. [M]
- **Peak flat fill is 548 Mpix/s** (512-pixel triangles), 83% of Sony's 664 M. [M]
  - It is 760 at 443.
  - 32-pixel and 2048-pixel triangles both fill slower (410, 416).
- **A GTA-like frame needs only 3.7 ms of GE time** (2.7 ms at 443). [M] The frame has 30 k triangles, 40 mipmapped 128×128 T8 textures, overdraw 2.5, depth test and fog.
  - Without mipmaps it takes 4.8 ms.
  - [I] On a real game the CPU side and the texture choices decide the frame rate, not the fill rate.

## Measuring the GE

- **There is no hardware GE-load counter.** [S] The SDK profiler, SN ProDG Tuner and uOFW all lack one.
- **Polling `sceGeDrawSync(1)` measures the command reader, not the pixel unit.** [M]
  - It is exact when the GE is the bottleneck.
  - It reads 0% when the CPU feeds the GE draw by draw, even if the GE is 15–47% busy.
  - Replaying the frame's own display lists once is accurate to within 1 point (+0.15…0.91 over two runs).
  - [GESAMPV](../gesampv/RESULTS.md)
- **pspsdk programs never see the "stalling" state** because of a firmware address-form mismatch. [M]+[S]
  - Fix it with three linker wraps ([gebench/stallfix.c](../gebench/stallfix.c)).
  - On hardware, `sceGeDrawSync(1)` returns 2 while drawing and 0 when done; PPSSPP returns 3 while busy.
- **`sceGuSignal` interrupts fire when the GE *reads* the command, not when the draws before it finish.** [M]
  - The gap was up to 1.3 ms.
  - Per-pass timings built on signals move fill work into the next pass. Only first-signal-to-FINISH is reliable.
- **The GE reads about 1.35 ms (18–21 large draws) ahead of what it draws.** [M] Attributing GE time to a mesh by its vertex address is wrong for fill-heavy work.
- **A sampling thread cannot wake faster than ~4.6 kHz**, even with a 50 µs delay. [M]
  - Each sample costs ≈ 23 µs of CPU, mostly two context switches.
  - That is ~11% of the CPU at 4.6 kHz and 2.2% at 1 kHz.
  - Sample at 1 kHz.
- **Time GE work with a baked list.** [M]
  - Build the display list once, call it, and measure until `sceGuSync` returns.
  - Rebuilding lists inside the timed region measures the CPU, not the GE.
- **Time render passes by replaying copies of the frame's display lists.** [M] PROFGE: every pass within 0.74 points
  of frame time on both models, against up to 56 points off from SIGNAL times. Never replay a list at the address
  where you just patched it: at one list position the replay ran nothing ([report §12.2](REPORT.md#122-profge-ge-time-per-pass)).
- **A VTimer sampler is pulled to thread wakes.** [M] A sample often fires at the wake of a thread sleeping in
  `sceKernelDelayThread`, before it runs; correct for it, or that thread reads 1.3–1.7 points low (PROFV2,
  [report §12.1](REPORT.md#121-profv2-the-profiler-on-a-frame-of-known-cost)).
- **The CPU's own counters at 0xBC400000 work, in pspsdk's order.** [M] They need kernel mode; one read through
  kubridge costs 128 µs, so read them per frame or per phase, not per zone (PROFK1,
  [report §12.3](REPORT.md#123-profk-cpu-counters-and-the-interrupted-pc-kernel-mode)).

## Memory

- **libc `memcpy` is the slowest real option** (~100 MB/s RAM→RAM). [M]
  - Up to 16 KB, a VFPU copy through the write buffer (`sv.q …,wb`) wins.
  - From 64 KB, `sceDmacMemcpy` wins (202 MB/s RAM→RAM, 469 VRAM→RAM).
  - [MEMBENCH](../membench/RESULTS.md)
- **A DMA call costs ~35–39 µs, and a GE block copy ~34–56 µs.** [M] Never use them for small copies.
- **Never read VRAM through the uncached pointer.** [M]
  - The uncached pointer reads 35–45 MB/s.
  - Read through the cached pointer after `sceKernelDcacheInvalidateRange`: 275–413 MB/s.
- **`sceKernelMemcpy` is fast only on cached memory.** [M]+[S] Between two uncached pointers it copies word by word at 17.4 MB/s, half of libc.
- **A cache miss to main RAM costs 218 ns (72 CPU cycles).** [M] One dependent pointer chain is capped at ~290 MB/s. Prefetch, or keep hot data compact.
- **CPU access to VRAM while the GE draws is the worst thing you can do.** [M]+[S]
  - It cuts the GE to 20–26% of its speed with vertices in VRAM, and pixel fill to 10%.
  - The CPU/DMA port has priority over the GE's drawing port.
  - The DMAC is the polite way into VRAM: the GE keeps ~75–79% of its speed.
- **With vertices in RAM, the GE wins the bus:** it keeps full speed, while CPU RAM work drops to 27–46% of its solo speed. [M]
  - Plan CPU-heavy memory work for when the GE is idle, or accept the cost.
- **The Media Engine does not snoop the main CPU's cache.** [M] ([MEBENCH](../mebench/RESULTS.md))
  - Reading without an invalidate: 1024 of 1024 words were stale.
  - Both cores writing different words of one 64-byte line: 64 of 64 main-CPU words were lost.
  - Following the rules gave 0 in all 9 runs: the consumer invalidates before reading, the producer writes back or stores uncached, one writer per 64-byte line.
- **The ME's memory is the main CPU's memory.** [M] At 333: L1 15.1 ns, DDR miss 213.6 ns (≈71 PLL cycles at every clock), uncached load 167 ns. Read cached 207 MiB/s, uncached 32; write uncached 202, cached + writeback 151; copy 92.
  - Stream ME output with uncached stores; read input through the cache after an invalidate.
- **Hand work to the ME by spinning, not sleeping.** [M] A ping-pong on uncached words is 0.35 µs round trip. A main CPU that polls with `sceKernelDelayThread` waits ~220 µs whatever the delay. Starting the ME costs ~0.5 ms (kernel call 146–148 µs + 362 µs to the first heartbeat); parking it 5 µs.

- **User mode gets ~5.2 MB beyond the heap without kernel code.** [M] ([MEMMAP](../memmap/README.md),
  [report §9](REPORT.md#9-memmap-the-memory-map-m))
  - Volatile memory: 4 MB at 0x08400000 through `sceKernelVolatileMemTryLock`, as fast as the heap, DMA works.
  - VRAM: ~1.2 MB free above a 16-bit double buffer + depth. DMA RAM→VRAM 344 MB/s; CPU uncached reads 43.5 MB/s.
  - Scratchpad: 16 KB at 0x00010000, usable from user mode; 46 ns uncached latency against 170 ns for DDR.
- **ARK's "Use Extra Memory" at MAX gives a 51 MB user partition** (heap 46 MB with a 4 MB reserve); off: 24 MB
  (heap 19 MB). [M] ARK's source: 56 MB above 0x08800000, minus 4 MB for partition 11 and 1 MB for partition 8. [S]
- **Volatile memory is a cache.** [M] Its contents are lost over every sleep; the scratchpad and VRAM survive.
  - Give the block back on the power callback's POWER switch bit (0x80000000); it comes before SUSPENDING. Waiting for
    SUSPENDING while holding it blocks the sleep.
  - Give it back before any `sceUtility*` dialog; with it held, the dialog waits in INIT.
- **Never allocate in partition 5 from user mode.** [M] Even an alloc + free leaves every system dialog in INIT until
  the program exits. Use the volatile lock.
- **Set `PSP_HEAP_THRESHOLD_SIZE_KB`, not just a negative heap size.** [S]+[M] Modern pspsdk reads any negative
  `PSP_HEAP_SIZE_KB` as "largest free block minus the threshold" (default 512 KB). `-4096` + threshold 4096 left
  exactly 4 MiB.

## Memory Stick

- **Opening a file costs 15–18 ms**, a hit or a miss, the first time or the 160th. [M]
  - Use one archive with a table of contents and one handle that stays open.
  - Never probe for optional files.
  - Each extra folder level costs 0.5–1.6 ms.
  - [MSBENCH](../msbench/RESULTS.md)
- **Read 64–256 KB per request into 64-byte-aligned buffers.** [M]
  - 64 KB already gives 96% of the maximum.
  - An odd-address buffer is 6× slower.
- **A random small read costs ~1.5–2.6 ms, whatever its size up to ~16 KB.** [M] Cluster small blobs in load order.
- **Don't `fseek` + `fread` through a large stdio buffer.** [M] With 256 KB it is 7–9× slower. Use `sceIoLseek` + `sceIoRead`.
- **Async reads overlap with work only if you raise their priority** with `sceIoChangeAsyncPriority` above the computing thread. [M]
  - The overlap was 0% at the default priority and 104% when raised.
  - A blocking read in its own thread leaves ~90% of the CPU to other threads.
- **The card is not the limit.** [M]
  - At 333 the PSP reads 16.2 MiB/s.
  - At 443 the same card reads 18.6 MiB/s, 99% of the Memory Stick PRO bus maximum.
  - A faster card buys nothing.
- **Writes** run ~13 MiB/s with big blocks and 1.8 MiB/s with 512 B blocks, with a pause of up to ~0.3 s about once per 20 MiB. [M]
  - Buffer logs in RAM and write them once.
  - Never write to the card while you measure or stream.

## Overclock (ARK "443")

- **Everything scales together, about ×1.37.** [M]
  - The CPU runs at ≈ 453–454 MHz real (453 by the CPU loop, 454.0 by MEBENCH's chains); stock is ≈ 331. ARK calls it "443".
  - The Media Engine runs at 454 MHz too: it follows the PLL. 454 / 331 = 1.37.
  - The GE runs at ≈ 228–230 MHz: ×1.37–1.39 in every test, with the same coverage.
  - Memory copies scale ×1.36–1.40.
  - Memory latency stays 72 CPU cycles.
  - Memory Stick reads gain +15%, opens 21%, writes 27–29%.
- **What is cheap and what is expensive does not change**, only the clock does. [M]
- **It is the player's setting.** [I]
  - An engine should run at 333 and treat 443 as a bonus.
  - On our console a full engine shut down at 443 while the benchmarks were stable. Test your whole app at 443, not just a benchmark.
- **The Media Engine clock is the PLL, not the main CPU clock.** [M] At 333/166/166 the main CPU ran at 163.6 MHz and the ME at 331.3: the divider 0xBC200000 = 0x00FE01FF divides only the main CPU.
- **Stable at 222, 333 and 454 MHz on our PSP-3008.** [M] POWERBENCH found 0 errors in every run, including 15 minutes of CPU, VFPU, GE and memory load together at "443" (8480 repeats of each CPU loop, 12 391 GE CRC frames, 4240 MB of memory verified), with the clock at 451–454 MHz throughout. ([report §8](REPORT.md#8-clocks-stability-at-each-clock-and-how-the-pll-sets-it))
- **Battery figures need an original battery.** [M] On our console's third-party battery, the reported capacity is not real, the temperature never changes and `scePowerGetBatteryElec` returned a constant. We publish no current or battery-life figures until a run on a Sony battery.
- **An experimental overclock plugin ran at 366 MHz.** [M] [febblin/PsPOverclock](https://github.com/febblin/PsPOverclock), build "DR01": 366.3–366.5 MHz measured, 0 errors. By disassembly it sets PLL index 4 and 0xBC1000FC = 0x01221300.
- **The PLL registers** (PSP-3008, Tachyon 0x82 only; other models may differ). [I]+[M]
  - 0xBC100068 is the PLL index: 5 at 333 and "443", 3 at 222, 2 in ARK's "133" (PLL 189 MHz).
  - 0xBC1000FC: multiplier = (bits[15:8] + 1) / (bits[7:0] + 1). 333 is 0x01221100 = 18/1. ARK "443" writes 0x01224902 = 74/3, ×1.3704; we measured ×1.3704 (454.07 vs 331.35 MHz). The plugin's 0x01221300 = 20/1 would be ≈368 MHz; we measured 366.4.
  - This formula is inferred from third-party overclock code; it matches our measurements.
  - The CPU divider 0xBC200000 (`numerator << 16 | 511`) slows only the main CPU; the ME stays at the PLL clock.

## ARK and firmware traps

- **ARK locks the CPU clock by default.** [M]
  - `always, cpuclock:333, on` turns every `scePowerSet*Clock*` call into a no-op that returns 0.
  - Under overclock, the clock getters still say 333.
  - Measure the real clock with a fixed CPU loop (see [gebench/clock.c](../gebench/clock.c)).
  - MEBENCH asked for 222/222/111 and 333/166/166 under a fixed 333: rc 0, and the clock did not change.
- **ARK's profile names are not the clocks.** [M] "443" is 454 MHz on both cores. The fixed "133" profile is a PLL of ≈189 MHz with the main CPU divided to 131.3 MHz; the ME runs at 189.4.
- **A kubridge `kuKernelCall` is not cheap:** 124 µs for an empty function at 333. [M]
- **A program started from the XMB has no kernel current directory under ARK.** [M]
  - Relative paths fail with `0x8002032C`.
  - Call `sceIoChdir` on the folder of `argv[0]` first.
- **Leave a few MB outside the heap.** [M] A heap of almost all memory broke stdio file reading in our engine (older pspsdk: `PSP_HEAP_SIZE_KB(-1)` = all but 1 KB). On modern pspsdk any negative size leaves only `PSP_HEAP_THRESHOLD_SIZE_KB` (default 512 KB): set it, e.g. `PSP_HEAP_THRESHOLD_SIZE_KB(4096)`.
- **newlib stdio was unreliable in one engine build** (`ftell` returned junk, `SEEK_CUR` misbehaved). [M] `sceIoOpen`/`sceIoRead`/`sceIoLseek` were reliable.
- **ARK settings:**
  - Settings with the `game` prefix apply only to games, while the XMB keeps its own (e.g. `vsh, cpuclock:333`).
  - The Memory Stick cache (`mscache`) takes effect only after a reboot.
  - Holding SELECT at boot skips the settings. [M]
- **Kernel-mode GE registers need care.** [S]
  - Read them with `sceGeGetReg` (kernel only), never with raw loads: the GE bus clock is gated while the queue is idle.
  - Only writes to flash, IdStorage, NAND, IPL or syscon can brick a console. Reading registers cannot.

## Emulator vs hardware

- **Never take timing from PPSSPP.** [M]
  - It reported a flat 16.48 M triangles/s for every GE test.
  - It does not model the Media Engine.
- **PPSSPP hides crashes.** [M]
  - It ignores bad memory accesses: an engine ran 600 frames there and crashed at once on the PSP.
  - Unaligned stores, which fault on the real CPU, also pass.
- Use the emulator only to check that a program starts and writes its log. Every number in this repository comes from the console.

## How to benchmark on a PSP

- **Repeat every test** and report the best and the median; one launch can differ by a few percent (test A: 34.3 / 33.9 / 32.7 M/s). [M]
- **Compare like with like.** [M] Comparing 443 with a different launch at 333 once made test A look like ×1.31; against the same day's launch it is ×1.37.
- **Print the measured clock** (a loop time) in every log block, and say whether the program touched the clocks.
- **Save screenshots from the program itself** (SELECT here), not with a camera. Write the BMP with one `sceIoWrite` after the timing is done.
- **Keep the logs exactly as the PSP wrote them** next to the screenshots, so anyone can check the numbers.
