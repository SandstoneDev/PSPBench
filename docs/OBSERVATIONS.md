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
  - Fix: bind a single level for close objects, or use a LOD bias of +0.5 (422 Mpix/s, slightly softer).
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
  - The CPU runs at ≈ 453 MHz real; stock is ≈ 331.
  - The GE runs at ≈ 228–230 MHz: ×1.37–1.39 in every test, with the same coverage.
  - Memory copies scale ×1.36–1.40.
  - Memory latency stays 72 CPU cycles.
  - Memory Stick reads gain +15%, opens 21%, writes 27–29%.
- **What is cheap and what is expensive does not change**, only the clock does. [M]
- **It is the player's setting.** [I]
  - An engine should run at 333 and treat 443 as a bonus.
  - On our console a full engine shut down at 443 while all four benchmarks were stable. Test your whole app at 443, not just a benchmark.

## ARK and firmware traps

- **ARK locks the CPU clock by default.** [M]
  - `always, cpuclock:333, on` turns every `scePowerSet*Clock*` call into a no-op that returns 0.
  - Under overclock, the clock getters still say 333.
  - Measure the real clock with a fixed CPU loop (see [gebench/clock.c](../gebench/clock.c)).
- **A program started from the XMB has no kernel current directory under ARK.** [M]
  - Relative paths fail with `0x8002032C`.
  - Call `sceIoChdir` on the folder of `argv[0]` first.
- **`PSP_HEAP_SIZE_KB(-1)` leaves only 1 KB outside the heap.** [M] In our engine this broke stdio file reading. Leave a few MB free.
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
