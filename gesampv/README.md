# GESAMPV: how busy is the PSP's Graphics Engine?

**English** · [Русский](README.ru.md)

The PSP has no counter that says how busy its Graphics Engine (GE) is. Sony's developer profiler does not have one, the SN
ProDG Tuner does not, and uOFW does not. GE load has to be worked out from what a program can see. GESAMPV tests three ways
of doing that against known answers on a real PSP:

1. **Polling.** A thread asks the GE driver for its state about a thousand times a second (`sceGeDrawSync(1)`):
   2 = DRAWING (the GE is reading commands), 3 = STALLING (it waits for the CPU), 0 = done.
2. **Polling plus command registers.** When the GE waits, check its "last command" registers (`sceGeGetCmd`) to guess
   whether it is still drawing the last thing it was given.
3. **Frame replay.** Draw the frame's own display lists a second time, with no CPU work in between, and time it.

Each test case draws a known workload. Its "truth" comes from drawing the same work again as one pre-built list with the
GE at full speed and timing it.

PPSSPP only shows that the program runs. Its `sceGeDrawSync(1)` always answers 3, and its GE times are not real.
**Only numbers from a real PSP count.** Hardware results: [RESULTS.md](RESULTS.md).
Screenshots saved by the PSP: [../screenshots/gesampv/](../screenshots/gesampv/). Raw logs: [../results/gesampv/](../results/gesampv/).

The sampler itself lives in [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools) as part of its profiler.
A copy is in [gesamp/](gesamp/), so this folder builds on its own. GESAMPV reuses the triangle-strip "carpet" from
[GEBENCH](../gebench/) as its workload.

## Build

With the pspdev toolchain (Linux, macOS or WSL):

```sh
export PSPDEV=<your pspdev>; export PATH=$PSPDEV/bin:$PATH
cd gesampv && make
```

- It builds with `-Wall -Wextra -Werror`.
- The icons come from `python make_icons.py`.
- `make EXTRA_CFLAGS=-DGESAMPV_SMOKE` makes an emulator build that also saves a screenshot when the run ends.

## Reading the code

| File | What it holds |
|---|---|
| `main.c` | The whole test program: meshes, GE state, the test cases, the cost sweep, the three "microscope" tests, the screen, the log and the screenshot |
| `gesamp/` | The sampler, copied from SandstonePSPTools (see [gesamp/README.md](gesamp/README.md)) |
| `Makefile` | Builds the EBOOT and passes the three `--wrap` options for the stall-address fix |
| `make_icons.py` | Draws `ICON0.PNG` and `PIC1.PNG` |

**The stall-address fix.** The PSP's GE driver compares the stall pointer it was given with the GE's own 29-bit list
address. pspsdk's libgu passes uncached pointers (with bit 30 set), so the two never match. As a result the driver
never answers "STALLING", and a GE that waits for the CPU looks 100% busy. The linker wraps in `gesamp/gesamp_wrap.c`
pass the 29-bit form, which has the same effect on the hardware. Case C3raw shows what happens without them.

## Safety

- User mode only: no kernel code, and no direct reads of GE hardware registers.
- It writes only two kinds of file, both in the folder it was started from:
  - `gesamp_log.txt`, appended once per run;
  - `shotNNN.bmp` when you press SELECT. The number comes after the highest `shot` file already in the folder.
- The replay probe draws a test frame a second time, into the same off-screen buffer. Nothing extra appears on screen.

## Hardware run (about 15 seconds)

1. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/GESAMPV/EBOOT.PBP`.
2. Use the normal clock. If an ARK CPU overclock is on, turn it off.
3. Launch **GESAMPV - GE load sampler validation** from the XMB. Do not hold any button while it starts.
   Holding R makes it keep the current clocks instead of setting 333/166.
4. Do not press anything. The second line shows `running …` with each test in turn. The drawings are not shown.
5. Wait for the last two lines: `done. log: gesamp_log.txt` and `SELECT = screenshot  START = run again  HOME = quit`.
6. Press **SELECT** once. `saved shotNNN.bmp` appears.
7. Press HOME to exit.
8. Bring back `ms0:/PSP/GAME/GESAMPV/gesamp_log.txt` and the `shotNNN.bmp` file.

### What counts as success, by eye

- The second line reads `wraps=1 stall=1 fin=1`. `wraps=0` means the stall fix is missing and nothing below is valid.
- Row C0 (idle) reads about 0 in the `fe` column, and row C1 (fully busy) reads about 100.
- A row is green when the method this sampler recommends is within 5 points of `truth`, and yellow when it is not.
  That method is frame replay (`RP`) where the case ran it, and polling (`fe`) otherwise.
  - Build 1 coloured the rows by `shd` instead, which is why most of its rows are yellow.

## The cases

| ID | What the GE is given | Shows |
|---|---|---|
| C0 | nothing for 300 ms | no false "busy" |
| C1 | one long pre-built list | no false "idle" |
| C2 | 4 ms of drawing, then 4 ms of CPU work, 50 times | a 50% duty cycle |
| C3 | 120 strips of 240 small triangles per frame, with 60 µs of CPU work after each draw | a GE starved by the CPU |
| C3raw | C3 without the stall fix | the driver quirk |
| C4 | C3 with 15 µs of CPU work | a less starved GE |
| C5 | 40 quads of 240×136 pixels, 150 µs of CPU work after each | starved, limited by pixel fill |
| C5d | C5 with 40 µs | fill-limited, nearly saturated |
| C6 | 8 big quads, then 80 strips, 40 µs after each | a mixed frame |
| C6s | C6 with a SIGNAL after the quads | a signal inside the frame |
| C7 | C3, but the frame end is sent 600 µs late | a late FINISH |
| C8 | strips and quads alternating, 50 µs | per-mesh attribution while starved |
| A9 | 16 quads then 64 strips, one pre-built list | per-mesh attribution at full load |

Columns:
- `truth` = frames × the pre-built frame's time ÷ wall time, in %.
- `iso` = the same with each draw timed alone (one draw per list, from send to FINISH).
- `fe` = polling: % of samples in which the GE was DRAWING.
- `sh` and `shd` = polling plus command registers. These two are research columns; on hardware they were wrong.
- `ub` = % of samples in which any list was active.
- `RP` = frame replay, in % of the frame time.
- `drn` = the drain estimate behind `shd`, in µs.
- `m1 t/s` = the share of GE time spent on the strips, truth / sampled.

The cost sweep runs the sampler at 50–1000 µs periods, once with the command registers off, and once at a priority below
the main thread. For each setting it reports the samples per second, the slowdown of a CPU-bound loop, the change in GE
speed, and a 50% duty check.

The microscope tests:
- **X1:** a list of SIGNAL → 24 quads → SIGNAL → FINISH. When does each interrupt arrive?
- **X2:** how far the GE's command reader runs ahead of its drawing.
- **X3:** the cost of one draw on its own vs inside a long list.

## Log format

`gesamp_log.txt` gets one block per run, `=== GESAMPV build N ===`:
- a status line;
- the per-draw costs;
- the X1 and X2 lines;
- one `;`-separated row per case. The last field is the age histogram of STALLING samples since the last draw was sent:
  <8 µs, 8–15 µs, …, 4096–8191 µs, ≥ 8192 µs.
- one row per cost setting.
