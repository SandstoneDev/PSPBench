# PROFV2: the profiler v2 prototype against known truth

PROFV2 runs the SandstoneProfiler v2 prototype on a synthetic game frame whose costs are known. It checks
three things:
- **C6**: does the sampler agree with zones around the same functions?
- **C8**: does the per-frame verdict name the right wall, and is the vblank pacing right?
- **C12**: what does the whole profiler cost against the same code built without it?

The prototype is `sprof2/`, a copy of SandstonePSPTools `profiler/sprof2.c` and `sprof2.h`. The plan and
every earlier measurement are in SandstonePSPTools `docs/PROFILER_V2_RESEARCH.md`. **User mode only.**

## The frame

| Step | What | Profiler markup |
|---|---|---|
| physics | a spin of a known number of cycles | zone `physics`; the function is instrumented |
| ai | a spin, every other frame longer in PACING | zone `ai`; instrumented |
| build | N full-screen flat sprites into a `GU_DIRECT` list (≈0.24 ms of GE fill each at 333) | zone `build` |
| IO (scenario IO only) | every 30th frame, a 128 KB read of this EBOOT | IO wait |
| GE | `sceGuSync` | GE wait |
| vblank | `sceDisplayWaitVblankStart` | vblank wait |

`game.c` is compiled twice:
- `game_on.o`: profiler on, functions instrumented;
- `game_off.o`: `SPROF_ENABLE=0`, nothing instrumented.

## Scenarios, 300 frames each (the first 30 are warm-up)

| Scenario | CPU | GE | Expected |
|---|---|---|---|
| CPU | 12 + 8 ms | 20 sprites | 2 vblanks per frame, verdict CPU |
| GE | 1 + 1 ms | 110 sprites (GE wait 29.7 ms on a PSP-1000) | 2 vblanks, verdict GE |
| PRESENT | 1 + 1 ms | 10 sprites | 1 vblank, verdict present |
| PACING | 4 + 4 or 14 ms | 10 sprites | vblanks 1, 2, 1, 2… |
| IO | as PRESENT | 10 sprites | the 9 frames with a read judged IO |
| THREADS (b5) | 4 + 4 ms, plus a registered worker thread: 3 ms spin, 7 ms sleep | 10 sprites | on the PC: sampled thread shares against the run clocks |
| MEMIO (b5) | 1 + 1 ms, 20 mallocs / 19 frees per frame, a 128 KB read every 10th frame | 10 sprites | counters exact in every frame |

The loads are microseconds: `spin_us()` is calibrated against the timer at boot, so the scenarios hold at any
clock. Build 1 used cycle counts that assumed 11 cycles per spin iteration; the hardware takes about 13, so every
load ran ~20% long and PACING's light frame needed two vblanks (PSP-1000, build 1).

## Run it (build 8)

Build 6 adds the hardware counters: write-table item K3, owner-approved. It needs ARK, because sprof2_hw.c calls
the kernel through kubridge. Two runs per console, each from a fresh start:

1. Set ARK's CPU clock to 333. Do not hold R at start: R skips the clock request.
2. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/PROFV2/` and launch **PROFV2 b8 - profiler v2 prototype**.
3. The runs (about two minutes each; never sleep the PSP during a run):
   - **Run A**: nothing held. On the results page, SELECT saves `shotNNN.bmp`, then press **X**. This is H5 by X.
   - **Run B**: nothing held. On the results page, press **HOME → Yes**. This is H5 by HOME.
4. Send back:
   - `profv2_log.txt` (both runs append to it), `session.txt` and `WATCH.TXT` (build 8: the crash-safe log);
   - every `profNNN.spr`;
   - the screenshot.

   Keep `PROFV2.sym` and `PROFV2.map` of the same build for the analysis.

What the hardware tests check (`hwtests.c`, after the build 5 scenarios):

| test | what | pass |
|---|---|---|
| H1 | one workload per frame (cached loads, pointer chase, uncached loads, 64 KB of code, writebacks), sampler paused | frame (and zone) delta minus an empty frame within ±2% of the count |
| H2 | an ALU zone and a pointer-chase zone in each frame | stall share < 5% and > 80% |
| H3 | 400 empty zones per frame, interleaved blocks with the per-zone counters on / off | the difference within ±20% of the calibrated cost |
| H4 | the counter enable cleared on purpose between frames | 1 re-enable, 1–2 invalid frames, counting again |
| H5 | exit by X (run A) and by HOME (run B) | the bus register reads back 0 after the close |
| H7 | a memory-bound worker thread next to a main-thread ALU zone | the zone's stall share rises with the worker (global counters); on the PC the zone shows as "mixed" |

Build 7 removed the kernel-snapshot fallback and its test H6 (build 6's run C): see `profv2.h`.

Build 8 adds the capture-version-3 tests (`pipetests.c`), after the hardware tests:

| test | what | pass |
|---|---|---|
| G1 | GEDIAG with two toggles of known effect: half the sprites, a 1-pixel scissor; the GE time measured per frame | half saves 50% ±5 points; the scissor's fill share ≥ 85% |
| P1 | a real CPU/GE pipeline, GE-bound (CPU 14 ms, GE ~20 ms) | frame within 10% of the longer, overlap within 15% of the shorter, ≥ 90% of frames flagged pipelined |
| P2 | the same, CPU-bound (CPU 20 ms, GE ~14 ms) | as P1 |

Each test is saved as its own scene. On the PC, `python tools/sprof2.py summary profNNN.spr` must show the same:
- G1: the GEDIAG table;
- P1 and P2: "overlap formula" with the CPU work, GE busy and overlap medians, and "limited by" GE for P1 and
  CPU for P2.

## Analysis on the PC

```sh
python tools/sprof2.py summary prof000.spr --warmup 30          # CPU scenario: zones, waits, verdicts, overhead
python tools/sprof2.py funcs   prof000.spr profv2/PROFV2.sym    # C6: physics/ai sampled self % vs the zone table
python tools/sprof2.py trace   prof000.spr -o cpu.json          # Perfetto
```

## Pass criteria

- **C6**: physics and ai self shares from the samples within ±2 points of their zone self times (share of
  the main thread's CPU-active time).
- **C8**: at least 90% of frames carry the expected verdict. In PACING, at least 90% of frames have the
  planned vblank count. In IO, at least 8 of the 9–10 read frames are judged IO.
- **C12**: the A/B difference of the CPU scenario's work lies between 80% of the profiler's low estimate and
  120% of its high estimate, and the estimate is ≤ 2% of the frame at the default settings (sampler 1 kHz, 4 zones,
  waits marked, run clocks on). From build 3 the A/B is interleaved: 10 blocks of 30 frames, off / on alternating,
  the first 5 of each block dropped, the sampler paused in the off blocks. The low estimate counts each sample at
  the register-only interrupt path, the high one at the cost measured on a memory workload. Both are calibrated at
  init.

## Build

```sh
bash profv2/build.sh            # WSL with pspdev; writes EBOOT.PBP, PROFV2.elf, .map, .sym, MD5SUMS.txt,
                                # HWCHECK.txt (tools/hwcheck.py: the K3 access check; a violation stops the build)
SMOKE=1 bash profv2/build.sh    # also EBOOT_smoke.PBP: emulator boot check only
```

## Results

- Build 1, PSP-1000: `results/profv2/psp1000_b1/`. CPU, GE, PRESENT and IO verdicts right in every frame; C6 and
  C12 pass; PACING failed by the bench's loads (fixed in build 2). Tables: SandstonePSPTools
  `docs/PROFILER_V2_RESEARCH.md`, section 11e.
- Builds 2-4: `results/profv2/psp1000_b2/`, `psp1000_b4/`, `psp3008_b2/`, `psp3008_b3/`. C12 failed in builds 2-3 as they
  computed it (samples taken while the main thread waits were counted as frame work); build 4 counts only on-CPU
  samples and passes. Research notes, sections 11f-11h.
- **Build 5, the build in PSPBench 1.5, on both models** (`results/profv2/psp1000_b5/`, `psp3008_b5/`): C6, C8, C9,
  C10 and C12 pass; C12 +289 µs (PSP-1000) and +286 µs (PSP-3008) against estimates of 237-432 and 237-470 µs. THREADS,
  after the wake correction, within 0.5 points of the run clocks (idle 0.57 on the PSP-1000). Screenshots:
  [`../screenshots/profv2/`](../screenshots/profv2/). Report: [§12.1](../docs/REPORT.md#121-profv2-the-profiler-on-a-frame-of-known-cost);
  research notes, sections 11k and 11m.

**Only numbers from a real PSP count.** In PPSSPP the GE draws instantly, so its GE scenario reads
"present".
