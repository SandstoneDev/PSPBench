# PROFGE: GE time per pass, and its vertex and fill parts

**English** · [Русский](README.ru.md)

A profiler that wants to say "the opaque pass costs 6 ms of GE time, the HUD 1 ms" usually marks passes with
`sceGuSignal` and times the SIGNAL callbacks. On a PSP that is shifted: a SIGNAL fires when the GE's command reader
*fetches* it, and the reader runs up to ~1.35 ms ahead of the rasterizer ([GESAMPV](../gesampv/), X1/X2).

PROFGE tests the method that replaces it, the **pass replay** of the gesamp module
([SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools), `profiler/gesamp.h`):

- **Prefix replay.** After the frame, the frame's own display lists are replayed up to each pass marker: the
  marker's SIGNAL is turned into FINISH for that replay, then put back. Pass *k* = prefix *k* − prefix *k*−1.
- **Fill split.** Each prefix is replayed again with a 1×1 scissor. Transform, clipping and culling stay the same, but
  almost no pixel is drawn: that is the vertex side. The rest of the pass is fill.

**Only numbers from a real PSP count.** PPSSPP only shows that PROFGE runs; its GE times are not real.

## Tests

| Test | What it checks | Truth | Pass |
|---|---|---|---|
| **G1** per-pass GE time | A frame of 3 passes: fill-bound quads (with the clear), 2 px strips, sprites. Built fast, CPU-starved (20 µs per draw), as CALLs with an extra non-pass signal, and over two lists | each pass baked alone into a CALL list and timed saturated | replay within 1 point of frame time from the truth; the signal method is shown next to it |
| **G2** vertex / fill split | The same passes, plus VB (4 × 64 strips of 2 px triangles, GEBENCH B geometry) and J16 (4 × a carpet of 128 px triangles, GEBENCH J16 cells) | the baked pass timed under a 1×1 scissor; vertices × 30.56 ns (GEBENCH A at 333/166) for the strip passes | vertex side within 10% (or 20 µs) of the baked one; GEBENCH ratio reported |
| **G3** safety | 1000 pass replays over all 9 frames, CALL lists and signals included | the image (a sampled checksum) and the GE context (`sceGeSaveContext`) the same before and after; the patched words read back | 1000 of 1000 |

A watchdog thread writes the log if the program stops for 5 s, so a replay that hangs still leaves a trace.

## Running it

1. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/PROFGE/` and start **PROFGE b6 - GE pass timing** (hold R at start to keep the
   current clock; otherwise 333 MHz).
2. A 3-second prompt lets you run only some test groups: press TRIANGLE (G1), CIRCLE (G2), CROSS (G3), in any
   combination; press nothing to run all three. SQUARE adds a trail line before every GE replay (slow, for crash hunting).
   L adds G4, a research group that replays with the frame's signals left in (build 2's way; see below).
   SELECT adds G5, a research sweep of the list's position in a 64-byte cache line (see below).
3. Then do not press anything. All three groups take ~1.5–2 min (the trail writes ~1,500 lines to the Memory Stick).
   G3 shows its progress every 25 replays.
4. Page 1: G1 per pass. Page 2: G1 per frame, G3, G4. Page 3: G2. Page 4: G5. L / R switch pages. Green = pass, red = fail.
5. SELECT saves `shotNNN.bmp` next to the EBOOT. Take one of each page (four). START runs again; HOME quits.
6. Two files next to the EBOOT:
   - `profge_log.txt`: the results, appended once at the end of each run;
   - `profge_trail.txt`: one line per step (open, append, close each time), written *before* the step. If the console
     freezes or turns off, its last line names the step that was running.

Build 1 powered a PSP-1000 off during its run and left no file behind; build 2 adds the trail, the group selection,
a 16 KB watchdog stack (it was 4 KB, too small for the debug-screen printf it calls on a hang) and a `sceGeBreak` on a hang.

Build 2 ran to the end on the PSP-1000. Every case passed except F3c (passes as CALLs, plus a non-pass SIGNAL right
before the second marker): there the cuts at markers 1 and 2 were ignored, and one of its 143 G3 probes left a word
unrestored and the image changed. Build 3's gesamp turns every SIGNAL + END into NOP NOP for the replays (they run
without callbacks), checks that the GE is idle after each replay (`sceGeBreak` if it is still busy 100 ms later), and
restores every word with a read-back. Two new frames separate the suspects: **F3k** (passes as CALLs, no extra
signal) and **F3a** (passes drawn directly, a signal right before the second marker). **G4** replays F3, F3c, F3k
and F3a with the signals kept, to show on hardware which shape broke the cut.

Build 3 passed everything on the PSP-1000, G4 included: b2's failure did not come back with the signals kept. The one
layout difference found: in b2 the frame list and the CALLed pass lists started 48 bytes into a 64-byte cache line, in
b3 elsewhere. F3c's top-level list is a few dozen words, so all its markers sit in its first cache lines. **G5**
(build 4) draws F3, F3c, F3k and F3a with both the frame list and the pass lists at offsets 0, 16, 32 and 48 bytes,
each with the signals neutralized and kept. The log gives every list buffer's address.

Build 4 on the PSP-3008 and build 5's finer sweep showed that the frame list's own position decides: with the list on a
64-byte boundary every pass replay ran nothing, 48 bytes in the cuts were ignored, while replays of the same lists that
patch nothing were right. The failing step was always a replay at the address where the list had just been patched in
place. **Build 6**: gesamp replays fresh copies of the lists (cuts and signal NOPs in the copy, JUMPs moved into it) and
never the patched originals. G3 now also fails a probe whose whole-frame replay is under 90% of the frame's truth
(build 5 counted empty replays as ok). **G5** (SELECT) compares copies, copies always at one address, and the old in-place
way, for F3k, F3a and VB with the frame list at +0/+16/+32/+48.

**Build 6 is the build in PSPBench 1.5 and passed on both models** (`results/profge/psp1000_b6/`, `psp3008_b6/`): every
G1 pass within 0.66 (PSP-1000) and 0.74 (PSP-3008) points of frame time, where the SIGNAL method was off by up to 56;
G2 23 of 23; G3 1000 of 1000. In G5 the copies pass at every offset and the old in-place way still fails F3k at +0.
Screenshots: [`../screenshots/profge/`](../screenshots/profge/). Report:
[§12.2](../docs/REPORT.md#122-profge-ge-time-per-pass).

## Build

With the pspdev toolchain (Linux, macOS or WSL):

```sh
bash profge/build.sh          # EBOOT.PBP, PROFGE.elf, MD5SUMS.txt
SMOKE=1 bash profge/build.sh  # also EBOOT_smoke.PBP: a short emulator run that saves both pages (never deploy it)
```

It builds with `-Wall -Wextra -Werror`. `python make_icons.py` draws `ICON0.PNG`.

## Reading the code

| File | What it holds |
|---|---|
| `main.c` | The whole program: meshes, passes, truth, the seven frames, G1–G3, the screen, the log, the screenshot, the watchdog |
| `gesamp/` | The GE sampler and replay probes, copied from SandstonePSPTools (see [gesamp/README.md](gesamp/README.md)) |
| `Makefile`, `build.sh` | The build; the three `--wrap` options let gesamp capture the frame's lists |
| `make_icons.py` | Draws `ICON0.PNG` |

## Safety

- User mode only: no kernel code, no hardware register reads or writes.
- The replays draw into the same off-screen buffer as the test frame; nothing extra appears on screen.
- It writes `profge_log.txt` (append) and, on SELECT, `shotNNN.bmp`, both in the folder it was started from.
