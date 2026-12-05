# MSBENCH: what Memory Stick I/O really costs on a PSP

[Русская версия](README.ru.md)

A standalone user-mode benchmark. It measures what a streaming design pays for each kind of Memory Stick access:
opens, requests, bytes, seeks, stdio buffering, async overlap, writes, contention with the GE or the CPU,
and ARK's "Memory Stick speedup" (`mscache`) at 16K / 8K / 4K / off.

PPSSPP only shows that the program runs. Its I/O times come from the emulator's model and the host disk
(for example, every open takes exactly ~10.1 ms there). **Only numbers from a real PSP count.**
Hardware results go in [RESULTS.md](RESULTS.md).

Marks: **[M]** = our own measurement on a device. **[S]** = a source we read but did not measure ourselves.
**[C]** = read from source code.

## What is already known, and what this bench adds

| Source | Method | Numbers | What it does not answer |
|---|---|---|---|
| **[S]** "BlackSPEED 2.0 - бенчмарк карт памяти", PSPFAQS.ru, 2008, <http://pspfaqs.ru/category/soft-homebrew/blackSPEED.html> (site offline; archived copies in the Internet Archive Wayback Machine) | Writes, then reads, files with 4 block sizes: 1M / 32K / 2K / 0.5K. MiB/s and a "Performance Index" | — (the page has no log) | latency, opens, random access, seek, stdio |
| **[S]** "Переходник (адаптер) с microSD на MS Pro Duo" (microSD→MS Pro Duo adapter review), PSPFAQS.ru, 2008, <http://pspfaqs.ru/acc/125-microSD_MS_Duo.html> (site offline; archived copies in the Internet Archive Wayback Machine) | BlackSPEED log: Kingston microSD 4 GB + Kingston adapter, PSP Slim, cluster 32 KiB | read 9.14 / 7.95 / 2.54 / 0.80 MiB/s; write 6.66 / 6.69 / 1.27 / 0.36 MiB/s (1M / 32K / 2K / 0.5K) | — |
| **[S]** "PhotoFast CR-5400 - антикризисный адаптер" (adapter review), PSPFAQS.ru, 2009, <http://pspfaqs.ru/acc/453-photofast-cr-5400.html> (site offline; archived copies in the Internet Archive Wayback Machine) | The same card in a CR-5400 adapter, PSP Slim 5.00 M33-6, **MS speedup ALWAYS** | read 9.64 / 9.15 / 5.11 / 2.11; write 6.95 / 6.98 / 1.36 / 0.37 MiB/s | The speedup and the adapter changed at the same time, so the two effects are confounded |
| **[S]** "ISOREADLOG - с точностью до миллисекунды", PSPFAQS.ru, 2009, <http://pspfaqs.ru/soft/408-isoreadlog.html> (site offline; archived copies in the Internet Archive Wayback Machine) | Dark_Alex's plugin logs the ISO driver's reads in ms during a game load | M33 MS speedup: the game load was **2.3×** faster. A Sony MS Duo 256 MB was 18% slower than the microSD. Its 5-15 ms figures are the **UMD** read path, not the Memory Stick | requests vs bytes |
| **[S]** Sony "IO File Manager Reference", PSP SDK 6.60 documentation (not publicly redistributed; cited by page) | API documentation | p40: `sceIoOpenAsync` "returns immediately once it can allocate a file descriptor; the existence of the file is checked asynchronously". p55: `sceIoChangeAsyncPriority(fd, level)`, where level −1 = inherit from the calling thread. **No timings anywhere** | all the numbers |
| **[M]** SandstoneDev psp-developer notes (<https://github.com/SandstoneDev/psp-developer>): in-engine logs of an earlier streaming port, PSP-3000, another card | In-engine timers | open ~17 ms (`sceIoOpen`) / ~34 ms (`fopen`) in a ~1700-entry directory; per-request floor ~0.6-1.2 ms; 18.6 MiB/s sequential; ~1.23 ms per random 5 KB blob; `fseek` amplification up to 50× | It was one engine's access pattern, not a controlled grid |
| **[S]** Sony "Memory Stick PRO Specification Summary" (non-licensee version), mirrored by uOFW upspd: <https://uofw.github.io/upspd/docs/miscellaneous/MemoryStick_Pro_Specification_Summary_Non-Licensee_e.pdf> | Specification | §4.1 (PDF p13): maximum transfer rate **19.7 MByte/s**, "burst data transfer rate in consideration of overhead"; 4-bit parallel at 40 MHz. [M] Our 16.2 MiB/s at 333 MHz = 86% of it; at ARK 443 (≈ 453 MHz) the same card reaches 18.6 MiB/s = 99%. A faster card cannot go beyond this | per-request and open costs |
| **[C]** ARK-5 source, <https://github.com/PSP-Arkfive/ARK-5> | Reading the code | See "ARK mscache" below | how much it actually helps |
| **[M] MSBENCH build 4, 2026-12-05** (this bench: PSP-3008 TA-095v2, fw 6.61 ARK; KIOXIA microSDXC 64 GB U1 in a generic OS-0003MS adapter; FAT32, 32 KiB clusters) | Five runs: run 0 + mscache 16K / 8K / 4K / off, each after a power cycle | open **14.9 ms** (off) - **18.1 ms** (16K); `fopen` = `sceIoOpen` + 0.08 ms; miss = hit; sequential **16.2 MiB/s**; random 4 KB **2.0 ms** (off) / 2.6 ms (16K); fseek through a 256 KB vbuf **16.5-17.6 ms**; async overlaps **only** with the I/O thread's priority above the caller's; writes **13.1-13.4 MiB/s**. Full tables: [RESULTS.md](RESULTS.md). Build 5 reproduced build 4 at 16K (44/50 medians within 1%), with screenshots taken by the PSP. At ARK 443 every row gets faster: reads +15%, opens −21%, writes +27-29% | one console and one card/adapter only |

What MSBENCH adds:
- the BlackSPEED grid itself: rows S512 / S2K / S32K / S1M and W512 / W2K / W32K / W1M, so cards can be compared directly;
- plus what BlackSPEED cannot see: open/miss/stat costs, depth and directory position,
  `sceIoOpenAsync`, random reads, seek alone, stdio buffers and the fseek trap, async overlap, and GE/CPU contention;
- and the same grid with mscache at 16K / 8K / 4K / off, on one card and one console. That separates the cache effect from the adapter effect.

## ARK "Memory Stick speedup" (`mscache`) — what the source says [C]

- **Config line.** `always, mscache:16k, on` (also `mscache:8k`, `mscache:4k`, `mscache` = 4k).
  The parser is in `SystemControl/src/settings.c` (~l.97-105). It sets `se_config.msspeed` to 3 / 2 / 1, or 0 when off.
- **Which `SETTINGS.TXT` ARK reads.** `checkArkPath()` in `SystemControl/src/init.c` keeps `arkpath` = the ARK install folder,
  `ms0:/PSP/SAVEDATA/ARK_01234/` (ef0: on a PSP Go booted from internal storage).
  `ms0:/SEPLUGINS/` is used **only if that folder does not exist**. `loadSettings()` reads `<arkpath>SETTINGS.TXT`.
  On this stick both files exist, so the **ARK_01234 one is active** (it has `cpuclock:333, mscache:16k`).
  The `SEPLUGINS` copy (`cpuclock:443`) is not read.
  The log marks the active file `(ACTIVE)` and its lines with `ark:*`.
- **When a change takes effect.** Only at boot: `ARKPSPOnSystemBootedHandler()` in `Compat/PSP/src/syspatch.c` (~l.331-346)
  calls `sctrlMsCacheInit("msstor0p", …MIN/MED/MAX)`. **A changed setting needs a reboot.**
- **What it is.** `SystemControl/src/msstor_cache.c` is **one** read buffer hooked under the FAT layer, on the `msstor0p` block driver.
  - On a read miss of `len ≤ cacheSize`, it reads `cacheSize` bytes starting at the requested position and copies out what was asked for.
  - The next reads that fall inside that window are `memcpy` hits.
  - Reads larger than the cache bypass it.
  - Writes invalidate the overlapping window.
- **What that predicts.**
  - Small sequential reads (S512 / S2K, `fread` with small buffers) get faster.
  - Random reads of blobs smaller than the window *pay* for the whole window. That should be cheap, because bytes are nearly free.
  - Reads of ≥ 32 KiB do not change.
  - FAT metadata reads (directory scans during `open`) also go through it, so opens may change too.
- **[M] What it actually does** (RESULTS.md, measured with all four settings):
  - 16K makes tiny sequential reads up to 2.8× faster (S512, default `fread`).
  - It costs +3.2 ms on every open, stat, create and remove (18.1 vs 14.9 ms), +1.1 ms per extra directory level,
    and +69% on a small random read (R1K 2.49 vs 1.47 ms).
  - It changes nothing at ≥ 32 KB.
  - 8K and 4K fall in between.
  - **For a streamer that reads large blocks from one archive, off or 4K is better. For code full of small unbuffered reads, 16K is better.**
  - The player sets it, so do not depend on it. Your own ≥ 32 KB buffering makes it irrelevant.
- **How we check which cache was active (row MC).**
  - 512 sequential 512-byte reads, each timed.
  - With a 4K / 8K / 16K window, a slow read should come every 8 / 16 / 32 reads.
  - MC reports the median period as `probe 16K` (or `8K`, `4K`, `none`) on screen, in line 3, next to the setting it read.
  - If the setting says 8k but the probe says 16K, the PSP was not rebooted after the change.
  - The FAT layer may add a pattern of its own; the mscache-off run shows that baseline.

## Build

With the pspdev toolchain (Linux, macOS or WSL):

```sh
export PSPDEV=<your pspdev>; export PATH=$PSPDEV/bin:$PATH
cd msbench && make
```

- It builds with `-Wall -Wextra` and no warnings. The icons come from `python make_icons.py`.
- `make EXTRA_CFLAGS=-DRUNS=1` makes a quicker build for emulator smoke runs.
- `make EXTRA_CFLAGS=-DMSBENCH_SELFTEST` builds an emulator-only check of the button paths.
  - After the run it screenshots both pages, deletes the test data, and appends one `selftest …` line to the log.
  - Never copy that build to the PSP.

## Reading the code

The program is split by job, so each file can be read on its own. Start with the first two.

| File | What it holds |
|---|---|
| `msbench.h` | A map of the files, the shared sizes and error codes, and the `Row` structure (one row = one test) |
| `rows.c` | **The test plan:** every row of the table, in run order, with its parameters. Add a test here |
| `main.c` | Start-up, one full run (`run_all`), and the buttons on the results screen |
| `tests_open.c` | O1-O12: open, stat, directory scan, async open |
| `tests_read.c` | MC, S*, F*, R*, K, Q*: the mscache probe, sequential and random reads, stdio |
| `tests_async.c` | AS/AD/AH/AL: does an async read overlap with CPU work, and at which priority |
| `tests_load.c` | LG/LC: reads while the GE or another thread is busy |
| `tests_write.c` | W*, WO, WF, WC: writes, all inside `data/` |
| `testdata.c` | Creates, checks and deletes the test files |
| `paths.c` | The write guard: the only places the program may write |
| `report.c` | The log, written once per run |
| `screen.c` | The on-screen table and the screenshot |
| `ark.c` | Reads (never writes) ARK's settings to record the mscache setting |
| `util.c` | Timing, statistics, the data pattern, and the CPU clock check |

Build 5 is a restructuring of build 4. The measurements, row IDs and log columns are unchanged, so its numbers can be compared with the
build-4 results. We checked this on the emulator: all 50 rows had the same IDs, ops, bytes, status and extra fields, and the medians differed by less than 1%.

## Safety

- User mode only. No kernel PRX, and nothing touches flash0/flash1.
- It writes **only** under `<launch folder>/data/` (for example `ms0:/PSP/GAME/MSBENCH/data/`), plus `<launch folder>/msbench_log.txt`,
  plus `<launch folder>/shotNNN.bmp` when you press SELECT.
  - Screenshot names are built from a number and opened with "create only": an existing file is never overwritten.
  - Every write, remove, mkdir and rmdir goes through a path guard.
  - A refused path is counted in `safety_trips` and gives `0x80DEAD00`.
- The launch path is taken from argv[0]. If it is not `ms0:/PSP/GAME*/<folder>/` or `ef0:/PSP/GAME*/<folder>/`, the program writes nothing.
- ARK's `SETTINGS.TXT` files are only **read**, after all the tests are done. MSBENCH never changes an ARK setting:
  you change `mscache` yourself, in the ARK menu.
- Delete only removes the names it created: no wildcards and no recursion.

## Hardware run — 4 mscache settings, each after a reboot (about 20-25 minutes in total)

**Before you start**
- At least **48 MiB** must be free on the Memory Stick.
- Use the normal clock: ARK `cpuclock:333`. Do **not** hold R at launch.
- Do not press anything during a run. Do not remove the stick. Do not put the PSP to sleep.
- Write down the console model (PSP-1000/2000/3000/Go/E1000) and the card:
  brand, capacity, real MS Pro Duo or microSD in an adapter (adapter brand, microSD brand/class), and whether it was formatted on the PSP.
  Results depend on the card and adapter (see the [S] rows above: the same microSD gave PI 403 in one adapter
  and 445 in another, although the speedup setting also differed).

**Steps**

1. Copy `EBOOT.PBP` to `ms0:/PSP/GAME/MSBENCH/EBOOT.PBP`. Eject safely and leave USB mode.
2. **Run 0, which creates the data. Its numbers do not count.** mscache stays at your current 16K.
   - Launch **MSBENCH - Memory Stick I/O benchmark**.
   - The second line shows `creating test data ...`, then `big.bin N/32 MiB`, then `many/ N/384 files`, then the table.
   - Wait for `done in N s, log written: msbench_log.txt`. Press HOME and exit.
3. **Run A, 16K.** Switch the PSP **off** (hold the power switch about 3 s, until the light is off), then switch it on. Make sure ARK is active.
   - Launch MSBENCH. Wait for `done ... log written`.
   - Check line 3: it should say `mscache:16k on`. Write down what follows `probe`.
   - Press **SELECT** to save page 2 as a screenshot. Press L or R to switch to page 1, then press **SELECT** again.
     - The second line says `saved shotNNN.bmp (page N)`.
     - The files are `ms0:/PSP/GAME/MSBENCH/shot000.bmp`, `shot001.bmp`, … (480×272, 24-bit BMP).
     - The number keeps counting up over all runs.
   - A photo of the screen is still welcome as a second proof. HOME to exit.
4. **Run B, 8K.** In the ARK menu, set Memory Stick speedup to **8 KiB**. Power off and on (the setting applies only at boot). Repeat step 3. Line 3 should say `mscache:8k on`.
5. **Run C, 4K.** Set **4 KiB**, power off and on, repeat step 3. Line 3 should say `mscache:4k on`.
6. **Run D, off.** Turn the speedup **off**, power off and on, repeat step 3. Line 3 should say `mscache:… off` or `mscache ?`.
7. **Restore your setting:** set the speedup back to **16 KiB** and power off and on.
8. Connect USB and bring back **`ms0:/PSP/GAME/MSBENCH/msbench_log.txt`**.
   - It holds one `=== MSBENCH build N ===` block per run (0, A, B, C, D), in order.
   - Also bring the `shotNNN.bmp` files (two per run, in the same order), any photos, and the card/console details.
9. To delete the test data: launch MSBENCH, wait for `done`, then press **TRIANGLE**, then **TRIANGLE** again.
   - Expected result: `deleted 388 files 8 dirs, errors 0`.
   - Any other button before the second TRIANGLE cancels. You can also simply keep the data for later runs.

### What counts as success, by eye

- The second line says `done in N s, log written: msbench_log.txt`.
- Every row on both pages has `ok` in the `st` column, and none are red.
  - `BAD` = a read returned the wrong bytes. That row is invalid.
  - `ERR` = an operation failed. The code is in the log.
- Line 3:
  - `loop ~30260us` means the stock 333 MHz ([M] 30257-30259 in all five hardware runs). About 22750 would mean 443 MHz.
  - Then the mscache setting that was read, then `probe …`, then the cluster size (`clu 32K`).
- On a PSP, the **LG** row must be `ok`. On an emulator it is `ERR 0x80DEAD03`.
- In each of runs A-D, the `mscache:` text matches what you set. If `probe` disagrees with it between runs, say so; that is a finding, not your mistake.

## The table

Columns: `best_us` and `med_us` are µs per operation (the best and the median of 5 runs). `MiB/s` is computed from the median.
The log also has every run's time, `first_us_op` (the first operation of the first run) and an `extra` field for each row.

| ID | What it measures |
|---|---|
| O1 / O2 | `sceIoOpen`+`sceIoClose` vs `fopen`+`fclose` of an existing 4 KB file (32 per run) |
| O3 / O4 | The same for a **missing** file (`miss_rc` is in the log) |
| O5 / O6 | Opening a file 3 or 6 directories deeper than `data/` |
| O7 / O8 | Opening 32 files at the **start** vs the **end** of a 384-entry directory: the linear FAT directory scan |
| O9 / O10 | `sceIoGetstat` hit / miss, as an existence probe |
| O11 | `sceIoDopen` + `Dread` of all 384 entries |
| O12 | `sceIoOpenAsync` + `sceIoWaitAsync`. The log has `call_return_avg_us`, the time until the call returns. If it is far smaller than µs/op, an open can be hidden behind other work |
| MC | mscache window probe: 512 sequential 512 B reads, each timed. The median period between slow reads = the cache window |
| S512 … S1M | Sequential `sceIoRead` with blocks of 512 B … 1 MB. S512 / S2K / S32K / S1M are BlackSPEED's grid |
| S64U | S64K into a buffer at an odd address |
| F0 … F256 | `fread` 4 KB with newlib's default buffer, then `setvbuf` 4K / 32K / 256K |
| R1K … R64K | Random seek+read of 1-64 KB blobs in the 32 MiB file (64 per run) |
| K | `sceIoLseek` alone (256 per run) |
| Q256 … QNB | Random `fseek`+`fread` 4 KB with stdio buffers of 256K / 32K / 4K / none. Comparing with R4K gives the **fseek amplification** |
| AS | Serial: read a 256 KB block, then the same amount of CPU work (16 blocks) |
| AD / AH / AL | `sceIoReadAsync` + work + `sceIoWaitAsync`: default priority, 0x10 (above main 0x20), 0x30 (below). `overlap=` in the log, 100% = I/O fully hidden |
| LG | S64K while the GE draws full-screen sprites textured from main RAM |
| LC | S64K while a lower-priority thread runs memcpy (`cpu_free_while_reading=`) |
| W512 / W2K / W32K / W256 / W1M | Writing a new file with blocks of 512 B / 2 KB / 32 KB / 256 KB / 1 MB, including open+close. 256 KiB / 1 MiB / 4 MiB per run. W512 / W2K / W32K / W1M are BlackSPEED's grid |
| WO | Overwriting an existing 4 MiB file, which needs no cluster allocation |
| WF | `fwrite` 4 KB with stdio's default buffer |
| WC | Create + close + remove an empty file. The split between the three is in the log |

Every read is checked against a position-dependent pattern: the first, middle and last word of each request.

### Error codes in the log (`err` column)

| Code | Meaning |
|---|---|
| `0x80010002` | file not found (expected for O3/O10, recorded in `miss_rc`) |
| `0x80010011` | already exists |
| `0x80020320` | too many open files (the IO table is small: about 9 on a PSP-3000, [M] SandstoneDev psp-developer notes) |
| `0x80DEAD00` | path guard refused a write outside `data/` (must never happen) |
| `0x80DEAD01` | short read/write, or a "missing" file that opened |
| `0x80DEAD02` | less than 48 MiB free, so no data was created |
| `0x80DEAD03` | LG: GE pass time below 2 ms, implausible for 4.2 Mpx (emulator) |

## Erratum (build 4, fixed in build 5)

- The log line `boot_cpu_loop_us=… (2M-iteration loop; 333MHz ~ 6000us on PSP)` has the wrong number.
- It came from a careless estimate: 2M iterations × 3 instructions ÷ 1 per cycle.
- The loop is `addiu` + `bnez` + delay-slot `nop`. On Allegrex that is 1 + 3 (branch) + 1 = 5 cycles,
  so 2M iterations at 333 MHz = 30.0 ms.
- The hardware measured 30 257-30 259 µs, which confirms stock 333 MHz.
- The measurements are not affected. Only the text in the log is wrong.
- Build 5 prints `(2M iterations x 5 cycles; ~30260us at 333MHz)`.

## Design notes

- The log is written **once**, at the end of each run (append + close). Nothing is written per row or per frame.
- `scePowerTick` is called for every row, so auto-sleep and backlight-off cannot break a run.
- The clock is set to 333/333/166 unless R is held. ARK may lock it, so the log has the reported clocks **and** a timed CPU loop.
- The data uses 8.3 file names, so FAT needs no long-filename entries. Run 0 also logs `create_big_us` (32 MiB) and `create_many_us_per_file`.
- The ARK settings files are read after the tests, so that their opens do not warm the FAT cache before O1.

## Smoke runs (PPSSPP v1.20.4, 2026-12-05) — booleans only

These are emulator checks only, never a result. Emulator screenshots must never be published as proof.

- **Build 5 (restructured, + SELECT screenshot):**
  - Data was created, then 49 rows `ok` and LG `ERR 0x80DEAD03`.
  - Row by row it matched the build-4 emulator block.
  - The self-test build saved `shot000.bmp` and `shot001.bmp`, 480×272, upright, correct colours.
  - It then deleted `files=388 dirs=8 errs=0`, with `safety_trips=0`.

- **Build 4:**
  - Data was created, then all 50 rows ran: 49 `ok`, and LG `ERR 0x80DEAD03` as expected.
  - The log block was written once, with `safety_trips=0`.
  - MC printed `window_med=0`: the emulator has no mscache, so there is no pattern.
- **Build 2:** a run with the data already present worked. A self-test delete gave `files=388 dirs=8 errs=0`, and `data/` was gone afterwards.
- **Build 1:** the emulator stopped at 187.8 s with "Critical Assert … Device lost in vkWaitForFences" (Vulkan).
  - The screen showed row S512 (12/46). Several PPSSPP instances were running at the time.
  - It is the host GPU or driver, not MSBENCH.
  - Since then, the GE load has also been limited when the GE is implausibly fast. Before, PPSSPP measured about 6 µs per pass, which would have queued up to 6000 passes.
  - Smoke runs now use one instance at a time.
