# MEMMAP - every byte of memory a PSP homebrew can get

MEMMAP finds out how much memory a PSP homebrew or port can really use, beyond the usual newlib heap, and how fast each kind is.
It also contains a small library, `lib/pspmem`, that hands this memory out safely.
The library is being published as part of [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools).

Status: **build 4 ran on a PSP-3008** (fw 6.61 ARK) at 333 MHz, with ARK's "Use Extra Memory" at MAX.
Builds 1 and 2 ran with it on and off. The XMB title shows the build number (`MEMMAP b4 - every byte of memory`), and so
does every log block.

**User mode only**: no kernel PRX, no kubridge, no hardware register writes.
The research behind it, with a source for every claim, is in [RESEARCH.md](RESEARCH.md).
Only numbers from a real PSP count. PPSSPP is used only to check that the program boots and runs to the end
(RESEARCH.md §6 lists what it fakes).

## Results (PSP-3008)

Raw logs: [results/memmap/](../results/memmap/). Build 4 ran at 330.3 MHz measured; build 1's runs 1 and 2 ran at
452 MHz (ARK's fixed clock overrode the 333 request), so only build 1's run 3 and builds 2 and 4 compare with other
333 MHz numbers. The [report](../docs/REPORT.md#9-memmap-the-memory-map-m) has the full 64 MB map.

**What user mode can get, without kernel code:**

| kind | size | how |
|---|---|---|
| partition 2 (user), ARK extra memory MAX | 53,477,376 B = **51.0 MiB** | `sceKernelTotalMemSize` |
| partition 2, ARK extra memory off | 25,165,824 B = 24.0 MiB | (build 1, run 3) |
| newlib heap, MAX / off | 48,283,648 B = **46.0 MiB** / 20,045,824 B = 19.1 MiB | `malloc` until it fails |
| partition 2 left outside the heap | 4 MiB (the heap setting below) | thread stacks, file buffers |
| volatile memory | **4 MiB at 0x08400000** | `sceKernelVolatileMemTryLock` |
| VRAM above a 16-bit double buffer + 16-bit depth | 1,261,568 B = **1.2 MB** | plain pointers, DMA |
| scratchpad | **16 KB** at 0x00010000 | plain pointers |
| **total beyond the heap** | 5,472,256 B = **5.22 MB** (+ the 4 MiB partition reserve) | |

- User mode may allocate from partitions **2, 5 and 6** only. 6 is the same memory as 2: with 2's largest block held,
  6 has no room (0x800200D9).
  Partitions 1, 3, 4, 8, 9, 11 and 12 return 0x800200D6 ILLEGAL_PARTITION_ID; 7 and 10 (size 0) return 0x800200D2.
- **Never allocate in partition 5** (the volatile area), even to free it at once: see the trap below. Use the volatile lock.
- ARK's extra memory gives exactly the 51 MB its source predicts (RESEARCH.md §1.4, §11).
- The heap setting `PSP_HEAP_SIZE_KB(-4096)` + `PSP_HEAP_THRESHOLD_SIZE_KB(4096)` leaves exactly 4 MiB outside the heap.
  The threshold is what matters: in today's pspsdk every negative heap size means "largest free block minus
  `PSP_HEAP_THRESHOLD_SIZE_KB`", and the threshold defaults to 512 KB. `-4096` alone, like `-1`, leaves 512 KB.

**Speeds at 330 MHz (build 4)**, MB/s and ns:

| kind | read cached | read uncached | write cached | write uncached | latency cached / uncached | DMA in / out |
|---|---|---|---|---|---|---|
| heap (1 MB) | 235.0 | 34.0 | 169.8 | 212.0 | 218.6 / 169.9 | 195.9 |
| volatile (1 MB) | 235.0 | 33.9 | 169.8 | 212.0 | 218.6 / 169.9 | 195.6 / 195.7 |
| VRAM (960 KB) | 275.2 | 43.5 | 220.4 | 160.8 | 130.8 / 106.3 | 344.0 / 474.2 |
| scratchpad (16 KB ×64) | 563.1 | 97.4 | 386.2 | 161.5 | 111.0 (cold) / 45.8 | 170.7 / 227.6 |
| heap 16 KB in the L1 | 552.8 | 33.9 | 384.0 | 212.0 | 14.4 (hot) / 167.3 | 131.1 |

- **The volatile block is the same DDR as the heap**, at the same speed, and `sceDmacMemcpy` to and from it works (rc 0).
  A pattern over all 4 MiB: 0 bad words. A second TryLock while it is held: 0x802B0200.
- **The scratchpad is usable from user mode**, through 0x00010000 (cached) and 0x40010000 (uncached), and is zero at start.
  It reads as fast as the L1 through the cached view, and its uncached latency (46 ns) is a quarter of uncached DDR
  (170 ns). A store through the cached view is not visible through the uncached view until a writeback.
  It is 16 KB: a place for hot tables, not for megabytes.
- **VRAM**: `sceGeEdramGetSize` = 2 MiB. DMA RAM→VRAM 344 MB/s; the CPU reads it uncached at only 43.5 MB/s.

**Sleep works while the program holds the volatile block, if it gives the block back in time.**

- The power callback's POWER switch bit (0x80000000) is the first sign. The library gave the block back at that
  moment (Unlock rc 0). SUSPENDING followed 150 ms later, then RESUMING and RESUME_COMPLETE.
- TryLock 265 ms after RESUME_COMPLETE (the library waits 250 ms): rc 0.
- **The volatile contents are lost over a sleep**: 262,144 of 262,144 words of a 1 MB pattern differed (the kernel saves
  the GE eDRAM there). The scratchpad (16 KB) and a VRAM pattern (256 KB) survived with 0 bad words.
- Build 1 reacted only to SUSPENDING and never saw it: the PSP did not sleep while the block was held.

**System dialogs work when the block is given back first.**

- (a) Block given back before `sceUtilityMsgDialogInitStart`: visible after 496 ms, closed normally.
- (b) Block held at InitStart: the dialog stayed in INIT; the test gave the block back at 3004 ms, and the dialog was
  visible at 3505 ms. The dialog takes the volatile lock itself.
- After each dialog the library took the block back with TryLock at once (rc 0).

**The trap: allocating in partition 5 hangs every system dialog.**
A user-mode `sceKernelAllocPartitionMemory(5, ...)`, even one that is freed at once and never touched, leaves every
`sceUtility*` dialog in INIT until the program exits. `InitStart` returns 0, `Abort` returns 0x80110001 (Abort needs a
visible dialog), and a TryLock afterwards returns 0x802B0200: the dialog holds the volatile lock and never gets further.
Builds 1 to 3 probed partition 5 in their first test, so every dialog they opened hung.
Found by bisection (logs in [results/memmap/dialog_bisect/](../results/memmap/dialog_bisect/)):

- the unchanged pspsdk `msgdialog` sample: the dialog appears;
- the same sample with a partition 5 alloc + free before it: the dialog never appears;
- MEMMAPD (below) with its partition 5 probe: stuck in INIT for 20 s;
- MEMMAPD without the probe: visible after 491 ms, both dialogs closed normally (`MEMMAPDN_log.txt`).

Not the cause: the heap size, the free memory (42 MB free in partition 2), the frame buffer format, VRAM contents,
MEMSIZE, a plugin. Why a freed partition 5 block breaks the dialog is not known: the dialog loads its modules into
partition 5 (RESEARCH.md §9.2), which is a guess at the mechanism, not a proof.
Build 4 removes every partition 5 allocation; `pspmem` never had one.

## What it measures

| section | what |
|---|---|
| S1 | the real CPU clock, firmware, the user partition size (`sceKernelTotalMemSize`), free memory at start; every partition ID 1–12 probed with `sceKernelAllocPartitionMemory` (the largest block by binary search, or the error code; partition 5 skipped since build 4); is partition 6 the same memory as 2; what `malloc` really gives with this EBOOT's heap setting, and what partition 2 still has then |
| RAM | heap speed: read and write (cached / uncached), latency of a cold random 64-byte line, `sceDmacMemcpy`; and 16 KB in the L1 for comparison |
| S2 | the volatile block: `sceKernelVolatileMemTryLock` (address, size, rc), TryLock while held, the blocking Lock (2 s timeout), a pattern over the whole block, the same speed tests against the heap |
| S4 | VRAM: `sceGeEdramGetSize` / `GetAddr`, CPU and DMA speed both ways, free VRAM of typical frame-buffer setups |
| S3 | the scratchpad at 0x00010000: can user mode read and write it, is the 0x00010000 view cached, a pattern, speed, DMA (it runs last) |
| S5 | the library: allocate from every kind, verify a pattern, free, check the arenas are whole again |
| tests | on the results pages: sleep (what the library does, what survives) and system dialogs (`systest.c`) |

The log goes to `memmap_log.txt` next to the EBOOT, once per section.
S3 writes the log to the card before every step, so a fault there still leaves everything before it on the card, plus the name of the step.
On the results pages the log goes to the card at most once a second, and never while a sleep request is pending.

## Running it

- Copy `EBOOT.PBP` to `ms0:/PSP/GAME/MEMMAP/` (the release archive does that) and start it from the XMB.
  About 15 s of tests, then the results pages.
- The clock is set to 333/333/166 (as MEMBENCH).
  Hold **R** while starting to keep the clock the PSP booted with.
  ARK's fixed clock overrides the setting either way: the summary page shows the measured clock and warns.
- Hold **L** while starting to skip the scratchpad test.
- Hold **SQUARE** while starting for the dialog diagnostics instead of the memory tests (see MEMMAPD below).
- The EBOOT asks for the big user partition (PARAM.SFO `MEMSIZE=1`).
  For both answers, run it once with ARK's "Use Extra Memory" at MAX and once with it off.

Results pages: **L/R** page, **SELECT** screenshot (`shotNNN.bmp`), **TRIANGLE** the dialog test, **SQUARE** give the volatile block back / take it back, **X** or HOME exit.

1. summary, with the measured clock;
2. partition map;
3. heap and partition 2;
4. volatile memory;
5. scratchpad;
6. VRAM;
7. the library, live state;
8. the sleep and dialog tests, live;
9. how to run it.

### Hardware tests on page 8

Do them in this order, on one run:

1. **Sleep with the block held.**
   Slide the POWER/HOLD switch UP (towards POWER, not down to HOLD) briefly and let go: under 2 s, because holding it 2 s means standby, which turns the PSP off.
   The PSP should go to sleep.
   Wait about 5 s, then slide POWER up again to wake it.
   Page 8 then shows when the sleep sign was seen, the release rc, SUSPENDING and RESUME times, the TryLock rc, and whether the scratchpad, VRAM and volatile patterns survived.
   Take a screenshot (SELECT).
2. **If the PSP did not sleep:** press SQUARE (the block is given back by hand) and try the sleep again.
   This is the control run: if sleep works now, the held block was the blocker.
   Press SQUARE again to let the library take the block back.
3. **Dialogs:** press TRIANGLE.
   Dialog (a) should appear: close it with the confirm button (X on most PSPs).
   Dialog (b) opens next: it waits about 3 s before it appears; close it the same way.
   If a dialog never appears, the test tries an Abort after 10 s and gives up by itself after 60 s; (b) is skipped if (a) never closed.
   Page 8 shows both timelines; take a screenshot.
4. **HOME** (optional): does the exit menu appear while the block is held? Choose "No" to stay.
5. Exit with **X**, so the last log line is written.

Then copy `memmap_log.txt` and the `shotNNN.bmp` files from `ms0:/PSP/GAME/MEMMAP/`.

## The library: `lib/pspmem.h`

```c
#include "pspmem.h"

static void on_mem(uint32_t ev, void *arg)
{
	if (ev & PSPMEM_EV_REGAINED) { /* the volatile block is back, empty: rebuild your cache */ }
}

pspmem_config cfg = { 0 };
cfg.flags = PSPMEM_USE_SCRATCH;
cfg.vram_reserved = 0xCC000;             /* my frame buffers */
cfg.notify = on_mem;
pspmem_init(&cfg);                       /* TryLock of the volatile block, arenas, power callback */

void *tex = pspmem_alloc(PSPMEM_VRAM, 256 * 1024, 16);
void *cache = pspmem_alloc(PSPMEM_VOLATILE, 3 << 20, 64);   /* a CACHE: data you can rebuild */

for (;;) {                               /* the game loop */
	pspmem_poll();                       /* every frame: gives the block back for sleep, takes it back after */
	if (pspmem_volatile_enter() == 0) {  /* the block is held: touch it, briefly */
		/* ... use cache ... */
		pspmem_volatile_leave();
	}
	/* ... */
}

pspmem_dialog_begin();                   /* before sceUtility*InitStart */
/* ... run the dialog until its status is NONE ... */
pspmem_dialog_end();                     /* TryLock; pspmem_poll() retries if the dialog still holds it */

pspmem_free(cache); pspmem_free(tex);
pspmem_shutdown();
```

- Kinds:
  - `PSPMEM_HEAP`: memalign / free.
  - `PSPMEM_VOLATILE`: the 4 MB block. **A cache only**: everything in it is gone after every sleep and every system dialog.
  - `PSPMEM_SCRATCH`: 16 KB. Opt-in.
  - `PSPMEM_VRAM`: everything above `vram_reserved`.
- `pspmem_poll()`, once per frame, gives the volatile block back at the first sign of a sleep:
  - `scePowerIsRequest()` (the POWER switch or a software request);
  - `scePowerIsSuspendRequired()` (a forced low-battery suspend);
  - the POWER switch bit 0x80000000 in the power callback.

  It takes the block back with TryLock (never the blocking Lock) only when no request is pending and 250 ms have
  passed. It returns `PSPMEM_EV_LOST / REGAINED / SUSPEND_REQ / RESUMED` and calls the optional notify function in the
  program's thread. A power callback does the same unlock as a second line of defence.
- `pspmem_dialog_begin()` / `pspmem_dialog_end()`: give the block back before any `sceUtility*InitStart`; take it back
  after the dialog is back to NONE.
- `pspmem_report()` prints one line per kind; `pspmem_volatile_state()` and `pspmem_trace_read()` say what the volatile logic did.
- The arenas keep their tables in RAM, never inside the arena.
  A lost volatile block therefore loses data, never the bookkeeping.
- The library never allocates in partition 5.

## MEMMAPD: the dialog diagnostics (source only)

`make DIAG_EBOOT=1` builds MEMMAPD, the same program with `PSP_HEAP_SIZE_KB(8192)` (so partition 2 keeps most of its
memory free) that runs only the dialog diagnostics (`dlgdiag.c`) at launch. MEMMAP runs the same diagnostics when
SQUARE is held at launch. They open the message dialog once per variant:

| variant | what is different from D1 |
|---|---|
| D1 | nothing: the state at boot, 8888 frame buffers at stride 512, the system language |
| D2 | a 16-bit 5650 draw buffer |
| D3 | the whole newlib heap malloc'ed and held |
| D4 | S4's test pattern over VRAM 0x110000..0x1FFFFF |
| D5 | the dialog's language forced to English |
| D6 | partition 2 taken down to 512 KB free (what pspsdk's default heap threshold leaves) |

Each variant logs the status timeline, partition 2's free memory before and during the dialog, and whether the dialog
wrote VRAM above the frame buffers. A dialog still in INIT after 3 s and after 20 s gets a dump of the threads and
modules it added. This is how the partition 5 trap was found.
MEMMAPD is a diagnostic: it is not in the release archive.

## Building

```
bash memmap/build.sh      # in Linux / WSL with pspdev in $HOME/pspdev
SMOKE=1 bash memmap/build.sh   # also builds EBOOT_smoke.PBP for PPSSPP (never deploy it)
```

`build.sh` always builds from clean, because build.mak's PARAM.SFO rule would otherwise keep a stale MEMSIZE.
It builds MEMMAP (`EBOOT.PBP`) and MEMMAPD (`memmapd/EBOOT.PBP`) and writes `MD5SUMS.txt`.
The build number is `BUILD_NUM` in `memmap.h`; it is in the XMB title and in every log block.
`make_icons.py` makes `ICON0.PNG` and MEMMAPD's `ICON0D.PNG`.
The release script (`../build_release.sh`) builds MEMMAP alone; build 4's EBOOT md5 is in `MD5SUMS.txt`.

The smoke build runs the hardware tests by itself:

- it checks the patterns without a sleep (an emulator has none);
- it gives the block back and takes it back;
- it runs both dialogs and aborts each after 1.5 s;
- it saves a screenshot of every page and exits.

## Builds

| build | what changed | on the PSP |
|---|---|---|
| 1 | S1–S5, the library | 3 runs (extra memory on twice at 452 MHz, off once at 330). The numbers above; sleep blocked (the library waited for SUSPENDING, which never came); the dialog stuck in INIT |
| 2 | `pspmem_poll()`, the dialog begin/end calls, the sleep test, a proper dialog loop | sleep works; the dialog still stuck in INIT |
| 3 | the dialog diagnostics (SQUARE at launch) and MEMMAPD | bisection: the partition 5 probe is the cause |
| 4 | no partition 5 allocation anywhere | sleep and both dialogs pass |

## Files

| file | what |
|---|---|
| `memmap.h` | shared declarations, the VRAM map, result structures |
| `main.c` | boot, clock, the exit + power callback thread, run order |
| `clock.c` | the real CPU clock by a timed dependent `addu` chain |
| `kernels.c` | read / write / pointer-chase loops and the measurement helpers |
| `partmap.c` | S1 |
| `volmem.c` | S2 |
| `vram.c` | S4 |
| `scratch.c` | S3 |
| `libtest.c` | S5 |
| `systest.c` | the hardware tests on the results pages: sleep and system dialogs |
| `dlgdiag.c` | the dialog diagnostics mode (SQUARE at launch) and the whole of MEMMAPD |
| `log.c` | the RAM log |
| `ui.c` | the pages, large digits, screenshots, the results loop |
| `stubs.S` | the SysMemUserForUser imports, with `sceKernelTotalMemSize` |
| `lib/pspmem.c`, `lib/pspmem.h` | the library |
| `RESEARCH.md` | the research, with sources and what is documented, measured or assumed |
| `MD5SUMS.txt` | md5 of build 4's EBOOTs and ELFs |
