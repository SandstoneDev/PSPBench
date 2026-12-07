# MEMMAP research: every byte of memory a PSP homebrew can get

This is the research behind MEMMAP builds 1 to 4.
Section 8 lists what the first hardware run (build 1, PSP-3008) answered and what it changed.
Section 9 is about the system dialog that build 2 could not open on hardware, and build 3's tests for it.
Section 10 is the cause build 3 found; section 11 is build 4 on hardware and the full 64 MB map.
It collects, in one place, every kind of memory a user-mode PSP program or port can use beyond the usual newlib heap.
For each claim it says where the claim comes from.
MEMMAP then measures the claims that a user-mode program can check on a real PSP.

Tags:

- **[D]** documented: read in source code that reconstructs or ships with the firmware or SDK (uOFW, pspsdk, ARK-4), or in an SDK document.
- **[M]** measured by someone on hardware (the source is named).
- **[A]** assumed or inferred: our reading, not checked on hardware yet.
- **[MM]** MEMMAP measures it (the answer comes from a hardware run; section 8 has build 1's answers).

PPSSPP is not a source for hardware behaviour.
It is only used for "does it boot, does it run to the end".

## Sources

- **uOFW**: github.com/uofw/uofw, a reconstruction of firmware 6.60 in C.
  Files used:
  - `src/kd/sysmem/partition.c`: partition IDs, allocation from user mode, size queries;
  - `src/kd/sysmem/sysmem.c`: the partition table per model, eDRAM save addresses;
  - `src/kd/sysmem/exports.exp`: which functions user mode may call;
  - `src/kd/sysmem/suspend.c`;
  - `src/kd/power/powerSwitch.c`: the volatile memory lock and the suspend sequence;
  - `src/kd/ge/ge.c` and `exports.exp`: eDRAM size and address functions;
  - `src/kd/init/init.c`, `src/kd/me_wrapper/me_wrapper.c`;
  - `include/common/memory.h`, `include/common/errors.h`, `include/power_error.h`.
- **pspsdk** (github.com/pspdev/pspsdk) and the installed pspdev toolchain:
  - `src/libcglue/glue.c` (`_sbrk`, the heap size rule);
  - `src/user/pspmoduleinfo.h` (`PSP_HEAP_SIZE_KB`, `PSP_HEAP_THRESHOLD_SIZE_KB`);
  - `src/user/SysMemUserForUser.S`;
  - `lib/build.mak` (`PSP_LARGE_MEMORY`, MEMSIZE);
  - the pspsdk documentation of `pspsuspend.h` (pspdev.github.io/pspsdk).
- **ARK-5** (github.com/PSP-Arkfive/ARK-5), section 11:
  - `Compat/PSP/src/high_mem.c`: the same partition patch as ARK-4's below;
  - `SystemControl/src/settings.c`, `SystemControl/src/syspatch.c`: the `highmem` modes and the MEMSIZE check;
  - `XMBControl/src/xmbpatch.c`: the "Use Extra Memory" choices (Off, Default, Auto, +16MiB, MAX).
- **ARK-4** (github.com/PSP-Archive/ARK-4):
  - `core/compat/psp/high_mem.c`: how highmem moves the partitions;
  - `core/systemctrl/src/plugin.c`: the `highmem` setting and the MEMSIZE check;
  - `core/systemctrl/src/syspatch.c`, `core/compat/psp/syspatch.c`: when it is applied, the ISO cache;
  - `common/include/ark.h`: `MAX_HIGH_MEMSIZE`.
- **PPSSPP** source (hrydgard/ppsspp):
  - `Core/HLE/sceKernelMemory.cpp`, `Core/HLE/scePower.cpp`, `Core/Dialog/PSPDialog.cpp`;
  - pull request 16052 (partition 5 allocation, with hardware notes by its author).
- **PSPTEK** hardware notes, as mirrored on uofw.github.io/upspd: memory map, MEMPROT registers.
- **psp-developer** (github.com/SandstoneDev/psp-developer, our notes from earlier hardware work):
  - `real-hw-gotchas.md` §8 (the 4 MB VRAM switch) and §11b/§12 (heap and partition starvation);
  - `build-toolchain.md` (MEMSIZE, ARK-5 highmem);
  - `media-engine.md` (ME eDRAM);
  - `recompiled-port-lessons.md`, `optimization-profiling.md`.
  
  A file `memory-map.md` does not exist there.
  Below, "[notes]" marks a claim taken from them.
- **Sony's PSP SDK 6.60 documentation** (build 3): the Utility Overview and Utility Reference (`sceUtilityMsgDialog*`, the thread priorities), and the Library history (Power Service, release 1.5.0 beta: the volatile memory and the utilities).
- **js-psp** (github.com/yne/js-psp), `reverse/utility.c`: a decompile of the firmware's utility module (build 3, §9.2). The firmware version is not stated; the code is partly garbled.
- **FasterARK_powerup** pull request 4 (github.com/KKaramaligkas/FasterARK_powerup): with `PSP_HEAP_SIZE_KB(-1024)` (= pspsdk's 512 KB reserve) about 508 KB stayed free, and `sceNetInit` failed with NO_MEMORY ("unable to allocate pool"). That log is from PPSSPP; on a real PSP (ARK 5.1.4) the program stayed offline. The fix, a 4 MB threshold, was not confirmed on hardware there.
- **MEMBENCH** in this repository: DDR and VRAM latency and bandwidth, measured on a PSP-3008 [M].

## Summary: what a user-mode program can get

| kind | size | how | user mode? | caveats |
|---|---|---|---|---|
| newlib heap | partition 2 minus the reserve | `malloc` | yes | the reserve is what `PSP_HEAP_THRESHOLD_SIZE_KB` says, not what `PSP_HEAP_SIZE_KB(-N)` says (see 1.5) |
| partition 2 reserve | what the heap leaves | `sceKernelAllocPartitionMemory(2, ...)` | yes | thread stacks and file buffers live on it |
| volatile block | 4 MB at 0x08400000 [D] | `sceKernelVolatileMemTryLock` | yes [D] | give it back for sleep and system dialogs; contents lost each time |
| scratchpad | 16 KB at 0x00010000 [D] | plain loads and stores | expected yes [A], [MM] | tiny |
| VRAM above the frame buffers | 2 MB minus frame buffers (about 1.2 MB with 16-bit double buffer + depth) | plain pointers, DMA | yes [D] | CPU access stalls a drawing GE [M] |
| upper 32 MB of a 64 MB PSP | up to 51 MB partition 2 in all [D] | MEMSIZE in PARAM.SFO + ARK highmem | yes, no kernel code [D] | a CFW decision at launch, not the program's |
| 4 MB VRAM mode | +2 MB of VRAM | `sceGeEdramSetSize(4 MB)` | **no**, kernel only [D] | phase 2 |
| ME eDRAM | 2 MB (PSP-1000) / 4 MB [D] | only through the Media Engine | **no** [D] | phase 2 |

"Beyond the heap" without any kernel code adds 4 MB of volatile memory, about 1.2 MB of VRAM and 16 KB of scratchpad, which is about **+5.2 MB**.
Tuning the partition reserve adds up to a few hundred KB to a few MB of heap.
That is short of the +6–10 MB goal on its own.
The rest of the goal comes from:

- 64 MB mode (+27 MB of partition 2 on a PSP-2000/3000/Go with ARK highmem);
- or, in phase 2 (kernel), the 4 MB VRAM mode (+2 MB) and ME eDRAM (+2/4 MB).

## 1. Main RAM partitions

### 1.1 Partition IDs [D]

From uOFW `partition.c` (`MpidToCB`, `CanoniMpid`) and `sysmem.c` (`SysMemPostInit`, `SetMemoryPartitionTable`).
The names are uOFW's and `sysmem_user.h`'s.

| ID | uOFW name | created with attribute | what it is |
|---|---|---|---|
| 1 | kernel | 0xC | the primary kernel partition (either "other1" or "other2", by a boot flag) |
| 2 | user | (alias) | **an alias** of 6 ("SC user") in a normal game; of 7 ("ME user") if the boot flag says so |
| 3 | other kernel 1 | 0xC | the part of the low 4 MB that is not partition 1 |
| 4 | other kernel 2 | 0xC | same |
| 5 | vshell | 0xF | **the volatile block**, 4 MB at 0x08400000 on a normal boot |
| 6 | SC user | 0xF | the game's user partition, 24 MB at 0x08800000 |
| 7 | ME user | 0xF | size 0 on every layout: does not exist |
| 8 | extended SC kernel | 0xC | 64 MB PSP: 4 MB at 0x0B800000 |
| 9 | extended SC2 kernel | 0xC | 64 MB PSP: 24 MB at 0x0A000000 (the upper half of RAM) |
| 10 | extended ME kernel | 0xC | size 0: does not exist |
| 11 | vshell kernel (ext vshell) | 0xC | 64 MB PSP: 4 MB at 0x0BC00000, holds the **ME eDRAM** copy over a suspend |
| 12 | extended kernel | (alias) | alias of 8 (or 10), or of 1 if neither exists |

A further ID is a partition created later by UID (not seen in a game).

### 1.2 Which partitions user mode may allocate from [D]

`sceKernelAllocPartitionMemoryForUser` (partition.c) asks the partition's attribute.
It refuses with **0x800200D6 ILLEGAL_PARTITION_ID** unless `attr & 2` (the user bit) is set.
An ID that does not exist gets the same code.
So from user mode only **2, 5, 6** work (7 has size 0).

- 2 and 6 are the same memory.
  MEMMAP checks it: it holds partition 2's largest block, then asks 6 for more than is left [MM].
- 5 can be **allocated** from user mode, but the range lies below 0x08800000, inside the kernel's half of RAM, where the DDR protection blocks user access.
  `scePowerVolatileMemLock` opens the protection for the range (`sceKernelSetDdrMemoryProtection(addr, size, 0xF)`) and the unlock closes it again [D].
  PPSSPP pull request 16052 (its author, on hardware) says that allocation works in user mode and that touching it needs the lock first.
  A follow-up comment there says that touching it unlocked faults [M by others, not by us].
  MEMMAP allocates in 5 (with and without the lock) but never touches such a block.
  **Use the volatile lock, not partition 5.**
- `sceKernelMaxFreeMemSize` and `sceKernelTotalFreeMemSize` are `sceKernelPartition…ForUser` and always measure partition 2 [D].
- `sceKernelTotalMemSize` (SysMemUserForUser, NID 0xACBD88CA) returns the size of partition 2 [D].
  pspsdk has no stub for it, so MEMMAP adds one (`stubs.S`).
  PPSSPP implements it.
- There is **no user-mode model query**: `sceKernelGetModel` is SysMemForKernel only (exports.exp) [D].
  MEMMAP infers 64 MB RAM from partition 2 > 24 MB.
  It cannot tell a PSP-1000 from a 64 MB PSP whose partition 2 stayed at 24 MB.

### 1.3 Layouts: 32 MB and 64 MB [D]

From `SetMemoryPartitionTable` (firmware 6.60, reconstructed).
The layout type comes from the model and a boot parameter.

| type | when | kernel (1, 3/4) | 5 vshell = volatile | 2 = 6 user | upper RAM |
|---|---|---|---|---|---|
| 0 | 32 MB PSP | 4 MB at 0x08000000 | 4 MB at 0x08400000 | 24 MB at 0x08800000 | none |
| 3 | 64 MB PSP, normal | 4 MB | 4 MB at 0x08400000 | 24 MB | 9: 24 MB at 0x0A000000, 8: 4 MB at 0x0B800000, 11: 4 MB at 0x0BC00000 |
| 2 | 64 MB PSP, a boot parameter = 2 | 8 MB at 0x08000000 | **8 MB at 0x0B800000** | **48 MB** at 0x08800000 | none |

- On a stock 64 MB PSP the upper 32 MB belongs to kernel partitions 8, 9 and 11.
  Partition 9 is where the firmware's UMD cache and the VSH live [A: from the partition's use by ARK's ISO cache below].
- Type 2 is a large-memory layout in the firmware itself.
  It gives a 48 MB user partition and an 8 MB vshell partition that holds both eDRAM copies (GE at +0, ME at +4 MB: `sceKernelGetAWeDramSaveAddr` / `GetMEeDramSaveAddr`).
  Which launch path selects it is not identified in uOFW [A: probably Sony's own large-memory mode for MEMSIZE titles].
  **If it is ever active, the volatile lock would hand out 8 MB** [A]: the lock gives the vshell partition's size.
  MEMMAP logs the lock's size [MM].

### 1.4 ARK highmem and MEMSIZE [D]

From ARK-4 (`high_mem.c`, `plugin.c`, `syspatch.c`):

- ARK sets `force_high_memory` when:
  - the `highmem` setting is on;
  - **or** the program is launched as a memory-stick game or homebrew (apitype 0x141 / 0x152) and its PARAM.SFO has a **non-zero** `MEMSIZE`.
  
  The partitions are patched when `sceImpose_Driver` starts, before the program runs.
  The program cannot change it later: `sctrlHENApplyMemory` returns -3 once the system is booted.
- `prevent_highmem()`: never on a PSP-1000, and never for apitypes 0x144, 0x155 or above 0x200 (VSH).
- The patch (`prepatch_partitions` / `patch_partitions`):
  - partition 8 shrinks to 1 MB;
  - partition 11 stays 4 MB at the top (it holds the ME eDRAM copy over a suspend);
  - partition 9 shrinks to 0;
  - partition 2 grows to `min(MAX_HIGH_MEMSIZE = 55, 56 − 4 − 1)` = **51 MB** at 0x08800000.
  
  "Use Extra Memory" therefore gives 51 MB, not 52 or 55 [D]. MEMMAP measures it [MM].
- `forcemax` in ARK-5's settings file is the forced MAX setting (section 11).
  ARK-4's source has only `highmem` on/off, plus the MEMSIZE path.
- Our earlier notes record an ARK-5 hardware finding: MEMSIZE was not honoured when ARK's settings file said `highmem, off` [M, PSP-3000, ARK 5.1, notes].
  In ARK-4's `plugin.c` the MEMSIZE check sets highmem whatever the setting says.
  ARK-5's `settings.c` reads MEMSIZE only when the setting is not forced off [D]; that may explain the finding [A] (section 11).
  MEMMAP logs the partition 2 size, so one run with the setting on and one with it off answers it for our ARK [MM].
- With highmem on, ARK puts its Inferno **ISO cache** (64 KB × 128 = 8 MB on 64 MB models) in partition 2 instead of 9.
  That happens only for ISO games, not for an EBOOT [D].
  ARK also disables the PSP Go "pause game" feature with highmem [D].
- **pspsdk's build.mak writes `MEMSIZE=2` into every PARAM.SFO by default** (firmware target above 3.90).
  It writes `MEMSIZE=1` with `PSP_LARGE_MEMORY = 1`, and 0 only with `PSP_LARGE_MEMORY = 0`.
  It also warns that the flag "is not necessary".
  So every modern pspsdk EBOOT already asks ARK for highmem [D].
  MEMMAP sets `PSP_LARGE_MEMORY = 1` so the request is explicit.
- build.mak's PARAM.SFO rule has no prerequisites, so a stale SFO keeps an old MEMSIZE: always `make clean` (build.sh does) [D, notes].

### 1.5 The heap: `PSP_HEAP_SIZE_KB(-1)` and `(-4096)` [D]

pspsdk `libcglue/glue.c`, `_sbrk`, checked against the installed `libcglue.a` (disassembly, pspdev with gcc 15.2):

```
heap_size = sce_newlib_heap_kb_size * 1024;
if ((int)heap_size < 0) {
    heap_size = sceKernelMaxFreeMemSize();
    heap_size -= sce_newlib_heap_threshold_kb_size * 1024   (if declared)
              or DEFAULT_HEAP_THRESHOLD_SIZE_KB (512) * 1024;
}
one block: sceKernelAllocPartitionMemory(2, "heap_block", PSP_SMEM_Low, heap_size)
```

So in today's pspsdk **every negative value means the same thing**: "the largest free block minus the threshold".
`PSP_HEAP_SIZE_KB(-1)` and `PSP_HEAP_SIZE_KB(-4096)` both leave **512 KB** outside the heap.

- The heap is one partition block taken at the first `malloc`.
  Everything outside newlib comes from what is left:
  - thread stacks (`sceKernelCreateThread`);
  - kernel-side buffers of `sceIoOpen` / stdio;
  - every `sceKernelAllocPartitionMemory`.
  
  With 512 KB left, a later thread or file open fails.
  That is the `fgets` returns nothing / `fread` hangs failure in our notes [M, a port on a PSP-3008] and the 0x80020190 thread failures [M, other ports].
- The notes say `-4096` fixed that port.
  With the current glue.c, `-4096` gives the same 512 KB reserve as `-1` [D].
  So either that build used an older pspsdk, in which the negative number itself was the reserve, or something else changed at the same time [A].
- **To keep a real reserve, declare the threshold**: `PSP_HEAP_THRESHOLD_SIZE_KB(4096)` (with any negative `PSP_HEAP_SIZE_KB`).
  MEMMAP does exactly that and documents it.
  It reports:
  - what `malloc` really gives (256 KB chunks until failure, then 4 KB chunks);
  - what partition 2 still has with the heap full (the "gap") [MM].
- How much reserve a port needs depends on its threads and open files.
  Measure the partition free size after boot, not the heap free size.

### 1.6 Other main-RAM notes

- **Kernel partition slack** (free space in 1, 3, 4, 8, 9, 11) is not reachable from user mode at all (attribute without the user bit) [D].
  Phase 2 could look at it with kernel code; it is the firmware's working memory, so the gain is uncertain [A].
- **The Memory Stick** is storage, not memory: 1–2 MB/s class reads (DISCBENCH / MSBENCH territory).
  It is useful only for streaming [A].
- **PSPLink**: a PRX loaded over PSPLink gets about 4 MB more user memory than the same code from the card [M, recompiled-port-lessons.md].
  Take final numbers from the card.

## 2. Volatile memory

### 2.1 What it is [D]

uOFW `power/powerSwitch.c` (the comment block at the top, `_scePowerSwitchInit`, `scePowerVolatileMemLock` / `TryLock` / `Unlock`) and `sysmem/suspend.c`:

- The three calls are in **sceSuspendForUser**: user mode.
  NIDs 0x3E0271D3 Lock, 0xA14F40B2 TryLock, 0xA569E425 Unlock; pspsdk has them in `pspsuspend.h`.
- The area is **partition 5 (vshell)**: its start and size, read with `sceKernelQueryMemoryPartitionInfo(5)` when the power service starts.
  Normal boot: **4 MB at 0x08400000** on every model.
- One semaphore "ScePowerVmem" (count 1, max 1) guards it:
  - `Lock` waits on it, with no timeout;
  - `TryLock` polls and returns **0x802B0200** (`SCE_POWER_ERROR_CANNOT_LOCK_VMEM`) when someone holds it;
  - `Unlock` signals it.
- The first argument must be **0** (`SCE_KERNEL_VOLATILE_MEM_DEFAULT`), else 0x80000107.
  The pspsdk documentation says "set to anything" for Lock/TryLock; uOFW says 0.
- The pointers must be user pointers, else 0x80000023.
- Because the area lies in kernel RAM, the lock opens its DDR protection for user mode and the unlock closes it.
  The unlock also writes back and invalidates the D-cache over the whole range.

### 2.2 What it is used for [D]

- **Suspend**: the kernel copies the GE eDRAM into this area when the PSP suspends (`sceKernelGetAWeDramSaveAddr`).
  - On a 64 MB PSP: the whole 4 MB (the hardware eDRAM size is saved even in 2 MB mode).
  - On a 32 MB PSP: GE eDRAM at +2 MB, and the ME eDRAM (2 MB) at +0.
  - On 64 MB PSPs the ME eDRAM copy goes to partition 11 instead.
  
  The power thread's suspend loop **waits while the lock is held**.
  It prints "Volatile Memory Lock" on the debug console, and goes on only after the unlock [D].
  So a program that holds the lock and does nothing **blocks sleep**: the power switch does nothing, or waits.
  The program must unlock when its power callback reports `PSP_POWER_CB_SUSPENDING` / `STANDBY`.
  The suspend also waits for busy power callbacks, so the callback may wait briefly for the program to leave its critical section.
  **After the resume the contents are gone.**

  The whole sequence, step by step (uOFW `powerSwitch.c`: `_scePowerOffThread`, `_scePowerSuspendOperation`) [D]:
  1. POWER pressed: the callback argument has bit 0x80000000 (`PSP_POWER_CB_POWER_SWITCH`) while the switch is held.
     Let go within 2 s = suspend; held 2 s = standby.
  2. The power thread records a hardware request.
     `scePowerIsRequest()` (scePower, user, NID 0x7FA406DD) returns 1 from here until the operation is over; the request is cleared only after the resume.
     With the callback mode on, the callbacks also get a one-off 0x20000000 (suspend requested) or 0x10000000 (standby requested).
  3. It waits until no `scePowerLock` is held. No callback has been sent yet.
  4. It asks every system component (the "query" sysevent); one refusal cancels the request, again without any callback.
  5. Callbacks with SUSPENDING (0x00010000) or STANDBY (0x00080000).
  6. Every 10 ms it checks, in order: a busy sysevent handler, a kernel power lock, **the volatile lock**, a SUSPENDING callback still running. Then it locks the volatile area itself, saves the GE eDRAM there and suspends.
  7. After the resume: RESUMING, then a one-off RESUME_COMPLETE (0x00040000).
  
  **So a sleep that stops at the volatile lock shows SUSPENDING first.** A sleep that never shows SUSPENDING stopped at step 3 or 4.
  `scePowerIsSuspendRequired()` (0x78A1A796) is a different thing: it is 1 when the battery is so low that the system will force a suspend (uOFW `include/power_user.h`).
  Build 2's `pspmem_poll()` watches `scePowerIsRequest`, `scePowerIsSuspendRequired` and the switch bit, and gives the block back at the first sign.
- **Game exit**: `init.c ClearFreeBlock` unlocks it when the next program starts, so a program that exits while it holds the lock does not leave it locked [D].
- **System dialogs (savedata, OSK, message, …)**: PPSSPP's model is that a dialog takes the volatile lock when it goes from INIT to RUNNING.
  - If a game holds the lock, the dialog stays in INIT until the game unlocks.
  - The dialog unlocks at shutdown and clears the area (`Core/Dialog/PSPDialog.cpp`).
  
  uOFW does not contain the utility modules, so this is **[A] for hardware**.
  Sony's SDK change log confirms that the utilities use the volatile area (§9.2) [D].
  MEMMAP's dialog test (TRIANGLE on the results pages) answers it [MM].
  Build 1 opened the dialog over the held block: it stayed in INIT, and stayed there after the block was given back (section 8).
  Build 2 runs it twice, with a GU frame, `Update` and a buffer swap every frame:
  (a) the block given back before `InitStart`; (b) the block held, given back after 3 s.
- **The HOME menu** while a program holds the lock: unknown [A].
  It is a manual test on MEMMAP's page 8.

### 2.3 Who uses it

- **Homebrew**: the PPSSPP pull request 16052 thread names DaedalusX64, Adventure Game Studio (its malloc) and Xash3D-FWGS.
- **Commercial games**: no source found that lists games which lock it.
  PPSSPP has no game-specific volatile-memory hack.
  The pspsdk documentation calls it "the extra 4megs of RAM", so it was known to official-SDK-era developers.
  There are no claims here beyond that.

### 2.4 How fast [A], [MM]

It is the same DDR as the heap, so it should be exactly as fast: latency about 218 ns per cold random line, as MEMBENCH measured on DDR [M].
MEMMAP measures it against a heap buffer: read, write, cached, uncached, latency, DMA.

- Sony's DMAC overview says only user RAM, GE eDRAM and the scratchpad are valid `sceDmacMemcpy` regions (notes, optimization-profiling.md).
  The volatile block is in kernel RAM, so **DMA to and from it may be refused** [A], [MM: rc logged].

### 2.5 The rules (what `lib/pspmem` implements)

1. **TryLock** at init, never the blocking Lock: Lock would wait forever if a dialog or another module holds it.
2. `pspmem_poll()`, once per frame (build 2): at the first sign of a sleep (`scePowerIsRequest`, `scePowerIsSuspendRequired`, the switch bit) wait for the program to leave its volatile section, unlock, bump a generation counter.
   Take it back with TryLock only when no request is pending any more (after the resume, or after a cancelled request), 250 ms later.
3. A power callback in its own thread does the same unlock on the switch bit, the request bits, SUSPENDING or STANDBY (second line of defence). It never takes the block back.
4. Every access sits between `pspmem_volatile_enter()` / `leave()`, which fails when the block is not held.
5. Before a system dialog: `pspmem_dialog_begin()`; after it is back to NONE: `pspmem_dialog_end()`.
6. Data in it can always disappear: keep only what can be reloaded (a cache, decoded audio, scratch buffers), and compare the generation.

## 3. Scratchpad

- 16 KB at physical 0x00010000.
  The KU0 view is 0x00010000 and the KU1 (uncached) view 0x40010000; K0/K1 are kernel views [D: uOFW `include/common/memory.h`; PSPTEK memory map].
- **User mode**: KU0/KU1 are the segments user mode may use [D: PSPTEK segment table].
  The MEMPROT registers that guard DDR start at 0x08000000 and do not cover the scratchpad [D: PSPTEK].
  PPSSPP maps it for user code.
  So a user-mode access is **expected to work** [A]. MEMMAP S3 is the check [MM].
  Our notes record that Sony left the scratchpad out of its CPU documents and point to the D-cache lock as Sony's substitute [D, notes].
- **Firmware use** (uOFW):
  - `init.c` clears it when a game starts;
  - the power service copies it out before a suspend and back after the resume (`powerSwitch.c`), so **its contents survive sleep**.
  
  No other user was found [D].
  But uOFW does not cover every module (no VSH, no utility modules), so "no other user" is [A].
- **Speed**: Wikipedia calls it faster than main RAM but slower than the cache [A, unsourced there].
  MEMMAP measures it against RAM in the L1 and uncached RAM [MM].
  - Is it cached through 0x00010000? MEMMAP writes through the cached view and reads through the uncached view at once [MM].
  - DMA to and from it should work (Sony's DMAC note above) [MM].
- **Use**: 16 KB is a small, fixed, suspend-safe buffer for hot tables and stacks of small hot structures.
  It is not a source of megabytes.

## 4. VRAM (the GE's eDRAM)

- `sceGeEdramGetSize` (0x1F6752AD), `sceGeEdramGetAddr` (0xE47E40E4) and `sceGeEdramSetAddrTranslation` (0xB77905EA) are in **sceGe_user** [D: uOFW ge exports.exp].
  GetAddr is always 0x04000000.
  GetSize is 2 MB unless the size was changed.
- **`sceGeEdramSetSize` and `sceGeEdramGetHwSize` are sceGe_driver only (kernel)** [D].
  uOFW 6.60 lists `sceGeEdramSetSize` as 0xD8633888.
  The legacy NID 0x5BAA5439 resolves only where the CFW keeps the old NID table [notes, real-hw-gotchas §8].
- 4 MB mode, from `sceGeEdramSetSize` and `_sceGeEdramResume` [D]:
  - it requires Tachyon > 0x4FFFFF (PSP-2000 and later), else `SCE_ERROR_INVALID_SIZE`;
  - only exactly 2 MB or 4 MB are accepted;
  - over a suspend the kernel saves the whole hardware eDRAM (4 MB on 2000+) into the volatile area anyway, so 4 MB mode costs no extra save memory;
  - after a resume the GE driver restores the size the program had set.
- What 4 MB mode needs and costs:
  - **kernel mode**: a kernel PRX or kubridge's `kuKernelCall` [D].
    Loading a kernel PRX from user mode has hard-frozen a PSP-3000 in our earlier work [M, notes].
  - **probe, do not trust**: PPSSPP accepts a kernel PRX, always reports 2 MB, and mirrors 0x04200000+ onto the lower 2 MB [M, notes, real-hw-gotchas §8].
    Gate every upper-half use on `sceGeEdramGetSize() == 0x400000`.
  - **frame buffers**: the community sample `psp-undocumented-sorcery/edram-0x400000` puts its draw buffers at +0x200000 after the switch [A: a sample, not measured by us].
    The notes advise keeping frame buffers in the lower 2 MB and putting only textures and vertex data up top.
  - the GE's depth-buffer views at 0x04200000 / 0x04600000 are mirrors in 2 MB mode.
    What they alias in 4 MB mode is not documented here [A].
  - **Phase 2 only**: MEMMAP does not call it.
- Speed [M, MEMBENCH, PSP-3008, 333 MHz]:
  - cached VRAM line fill: 131 ns; uncached VRAM word: 105 ns;
  - uncached VRAM reads: 35–45 MB/s; cached view + invalidate: 275–413 MB/s;
  - `sceDmacMemcpy` RAM→VRAM 341 MB/s, VRAM→RAM 469 MB/s at 1 MB;
  - CPU access to VRAM cuts a drawing GE to ×0.10–0.26.
  
  MEMMAP repeats the CPU and DMA numbers on its 960 KB test area [MM].
- Free VRAM, 480×272 at stride 512 [arithmetic]:

  | setup | uses | free of 2 MB | free of 4 MB |
  |---|---|---|---|
  | 16-bit colour ×2, no depth | 0x88000 | 1.47 MB | 3.47 MB |
  | 16-bit colour ×2 + 16-bit depth | 0xCC000 | **1.20 MB** | 3.20 MB |
  | 32-bit colour ×2 + 16-bit depth | 0x154000 | 0.67 MB | 2.67 MB |

  Textures in VRAM compete with the GE's pixel writes.
  Vertices are faster from RAM (MEMBENCH finding 5).
  So VRAM is best for textures that the GE samples, and for staging.

## 5. ME eDRAM (phase 2 notes only)

- The Media Engine has its own eDRAM at **ME physical 0**: 2 MB on a PSP-1000, 4 MB on 2000+ [D: notes, media-engine.md; uOFW `sceKernelGetMEeDramSaveSize`].
  It is not the GE's VRAM.
- The main CPU cannot address it.
  The firmware saves it over a suspend by asking the ME to **copy it out** (me_wrapper: "copy … ME eDRAM … to main memory then halt"), into partition 11 on 64 MB PSPs or the volatile area on 32 MB PSPs [D].
  DMACplus, programmed from the main CPU, can copy ME eDRAM to VRAM [notes].
- The firmware uses the ME and its eDRAM for sceAtrac / sceAudiocodec / sceMpeg / sceSas [notes].
  Taking the ME over (kernel code: kubridge `kuKernelCall(meInit)`) gives up those codecs for the session.
  MIST-style injection keeps them, but then the eDRAM is shared with the firmware's ME program [notes].
- How the main CPU could use it:
  - as a 2–4 MB **second-level store**: ME code copies blocks between its eDRAM and main RAM on request (an ME-side memcpy service, the main CPU polling a flag in uncached RAM);
  - or DMACplus copies eDRAM → VRAM for textures.
  
  Bandwidth and latency are unknown; the ME eDRAM clock is not documented [notes].
- Phase 2, possibly: an ME copy service + MEBENCH-style measurement.

## 6. What PPSSPP fakes (from the MEMMAP b1 smoke run, PPSSPP with model 2000)

- **Partition 2 size**: 56 MB with MEMSIZE (0x08800000–0x0BFFFFFF), more than ARK's 51 MB.
  The main stack sits at 0x0BFBFxxx.
- **Error codes**: partitions 7–12 return 0x800200D2 ILLEGAL_ARGUMENT.
  On a PSP-3008 (6.61 ARK) only 7 and 10, the partitions of size 0, return 0x800200D2; 8, 9, 11 and 12 return 0x800200D6 [M, build 1].
- **Speeds**: every kind reads and writes at the same host speed.
  Latency is a few ns.
  Cached and uncached are the same.
  None of the numbers mean anything.
- **CPU clock**: the emulator reports exactly the requested clock.
- **Volatile lock**: PPSSPP gives 4 MB at 0x08400000 and models the dialog interaction.
  A held lock keeps a dialog in INIT; it reaches RUNNING about 300 ms after the unlock.
  There is no DDR protection: touching partition 5 without the lock does not fault.
- **Scratchpad**: mapped, zero at start, not cached (a cached store is visible through the uncached view at once).
- **DMA**: `sceDmacMemcpy` accepts every region, the volatile block and the scratchpad included.
- **Suspend**: PPSSPP has no sleep; the power callback never fires.
- **Power NIDs**: `scePowerIsRequest`, `scePowerGetPowerSwMode` and `scePowerGetResumeCount` return 0x8002013A (not implemented) in PPSSPP 1.20.4 [MEMMAP b2 smoke]. The firmware exports all three to user mode (uOFW `exports.exp`). `pspmem_poll()` treats a negative value as "no request".

## 7. Steps that could crash or misbehave on hardware, and the guards

| step | risk | guard |
|---|---|---|
| S1 partition probes | none expected: refused allocations return codes; the kernel prints to its debug console | every block is freed at once; partition 5 is skipped since build 4 (section 10) |
| S1 largest-block probes of partition 2 | for a moment nothing is left for threads | no thread is created during S1; the callback thread exists before |
| `sceKernelTotalMemSize` | an import that pspsdk does not have | the NID is in uOFW's 6.60 export list; the call comes after the log flush that ends the previous step |
| S2 blocking Lock | waits forever if someone else holds the lock | it runs in a helper thread with a 2 s timeout; the thread is deleted if it is still waiting |
| S2 while holding the lock | a suspend would wait for us; a suspend during a measurement would remove the memory under it | the power callback takes S2's guard semaphore, unlocks and marks it lost; every measurement checks the flag inside the guard |
| S2 DMA to the volatile block | the DMAC may refuse kernel RAM | rc logged, no assumption |
| S3 scratchpad | a user-mode access might raise an exception | runs after S1, S2, S4; the log goes to the card before every step; holding L at launch skips S3; the original 16 KB are saved and restored |
| S4 VRAM | CPU access while the GE draws stalls it | the GE is idle; only the area above 0x110000 is written, never the displayed text screen |
| results pages | the library holds the volatile block: sleep or HOME could hang | the library's power callback gives it back and takes it again after the resume; HOME / sleep are manual tests |
| dialog test | the dialog might never start, or never close | opt-in (TRIANGLE); every wait has a timeout (3 s, 5 s, 5 s, 2 s); the result is logged |
| dialog diagnostics (build 3) | a dialog stuck in INIT keeps the utility busy until the program exits | the run stops at the first stuck variant; every wait has a timeout (20 s, then 5 s); the TryLock probe gives the block back at once; D3 and D6 free what they took right after the dialog |
| exit while holding | the next program would find it locked | `pspmem_shutdown` unlocks; the firmware also unlocks at the next program start (init.c) |

## 8. Build 1 on hardware (PSP-3008, 6.61 ARK) [M]

Log: `results/memmap/memmap_log_psp3008_b1.txt` (three runs). Runs 1 and 2: highmem on, 452 MHz (ARK's fixed clock; `scePowerSetClockFrequency` returned 0 and changed nothing). Run 3: highmem off, 330 MHz.

| claim | answer |
|---|---|
| user mode allocates only from 2, 5, 6 (§1.2) | yes; 7 and 10 return 0x800200D2, the others 0x800200D6 |
| 6 is the same memory as 2 | yes |
| highmem gives partition 2 51 MB (§1.4) | yes: 53,477,376 B; off: 25,165,824 B |
| `-4096` + threshold 4096 leaves 4 MB outside the heap (§1.5) | yes: heap 48,357,376 B (on) / 20,045,824 B (off), 4 MiB left in both |
| volatile block: 4 MB at 0x08400000 (§2.1) | yes; second TryLock 0x802B0200; partition 5 full while locked (0x800200D9) |
| DMA to / from the volatile block may be refused (§2.4) | **no, it works** (rc 0, same speed as heap DMA) |
| the volatile block is as fast as the heap (§2.4) | yes, to the decimal |
| user mode can use the scratchpad (§3) | **yes**, both views; zero at start |
| the 0x00010000 view is cached | **yes**: a store is not visible through 0x40010000 until a writeback |
| the scratchpad is faster than DDR | cached reads as fast as the L1 (563 vs 551 MB/s at 330 MHz); uncached latency 46 ns vs 170 ns for DDR |
| `sceGeEdramGetSize` | 2 MB |
| sleep with the block held | **blocked**: the PSP did not sleep, the library never saw SUSPENDING (build 1 reacted only to SUSPENDING; with step 5 above before the volatile wait, the stop was earlier: step 3 or 4). Not yet explained: build 2 traces it |
| a dialog over the held block | stayed in INIT for 3 s, and still for 5 s after the block was given back; Abort 0x80110001; re-locking 0x802B0200 (someone else, presumably the dialog, held it). Build 1's loop never swapped buffers. Build 2 repeats it properly |

## 9. The dialog that never leaves INIT (build 2 on hardware, build 3's tests)

### 9.1 What build 2 measured [M]

On a PSP-3008 (6.61 ARK), with ARK's extra memory on (partition 2 = 51 MB) and, in a second run whose log is not in `results/`, off (24 MB):

- `sceUtilityMsgDialogInitStart` returns 0, and `GetStatus` stays 1 (INIT) for 60 s.
- `sceUtilityMsgDialogAbort` returns 0x80110001. The decompile below returns that code from a function called in the wrong status, and Sony's reference allows Abort only while the dialog is RUNNING (visible).
- A TryLock of the volatile block afterwards returns 0x802B0200: someone holds it, and the only candidate is the dialog.
- The loop is the pspsdk sample's: a GU frame, `GetStatus`, `Update(1)` only while VISIBLE, `ShutdownStart` at QUIT, vblank, swap.
  The frame buffers are the sample's too: 8888 at 0 and 0x88000, stride 512.
- PPSSPP shows the same dialog after 0.3 s. Its dialogs are written in C++ inside the emulator (HLE): no firmware module is loaded and no thread is started, so it cannot show this failure.

### 9.2 What INIT is [D]

- Sony's Utility Reference (`sceUtilityMsgDialogInitStart`): the status becomes INITIALIZE, "and then it transitions to" RUNNING.
  `Update` is to be called in RUNNING only; the dialog "uses a memory area that is shared with other utility services".
- Sony's Library history (Power Service, release 1.5.0 beta, where `sceKernelVolatileMemLock` / `TryLock` / `Unlock` were added): "The volatile memory area cannot be used when the utility is in process or in sleep state."
  That shared memory area is therefore the volatile block.
- A decompile of the firmware's utility module (github.com/yne/js-psp, `reverse/utility.c`; its firmware version is not stated) shows the steps:
  1. `InitStart` sets the status to 1 and starts a thread "SceUtilityInit" (priority from the param, 2 KB stack).
  2. That thread calls the **blocking** `sceKernelVolatileMemLock`.
  3. It loads `flash0:/vsh/module/pafmini.prx` (if PAF is not loaded yet), `common_gui.prx`, `common_util.prx` and `dialogmain.prx` with partition 5 for text and data.
  4. Status 2 is not set in that file: the dialog module sets it later.
  
  The HTML viewer path of the same file takes 3.5 or 4.5 MB from partition 2 ("SceUtilityAppletPartition"); no partition 2 allocation is visible for the message dialog.
- So **a dialog that holds the lock and is still in INIT stopped after step 2**: while loading or starting those modules, or in a thread they started.
  Build 2's "INIT after the block was given back" is not an ordering problem of MEMMAP's lock.
- uOFW `power/powerSwitch.c`: Lock / TryLock / Unlock only take and give a semaphore and switch the DDR protection of the area; they allocate nothing.
  Yet S2 measured that partition 5 has no free byte while MEMMAP holds the lock (§8). Either 6.61 differs from uOFW's reconstruction here, or something else fills partition 5 during the lock [A].
  The dialog loads its modules into partition 5 while it holds the lock, so how it gets room there is not known [A].

### 9.3 The hypotheses, ranked, and the test of each

| # | hypothesis | for | against | build 3 test |
|---|---|---|---|---|
| 1 | Something MEMMAP did before the dialog breaks it: S1's partition 5 probes, S2's lock history, S3, S4, the library, the sleep | every hardware dialog so far ran after all of S1–S5 | each step frees and gives back what it took; S1 found partition 5 whole (4 MB) | **D1**: the dialog at boot, before any test, the block never taken |
| 2 | The dialog needs more user memory (partition 2) than MEMMAP leaves: about 4 MB, one 4 MB block | INIT is the loading phase; the utility allocates in partition 2 for other services (decompile: 3.5–4.5 MB for the HTML viewer); firmware libraries do take user memory: with pspsdk's 512 KB reserve `sceNetInit` cannot allocate its pool (FasterARK_powerup PR #4, seen in PPSSPP) | Sony documents no user-memory need for the message dialog, only the shared area; 4 MB is a lot for one dialog | **MEMMAPD** (8 MB heap: partition 2 keeps 15 / 42 MB), **D6** (512 KB left); every run logs partition 2's lowest free value during the dialog |
| 3 | The dialog's font: the system language needs a font the dialog loads in INIT | MEMMAP passes the system language; a game passes its own | no source; fonts are flash0 files the firmware always has | **D5**: English forced |
| 4 | VRAM above the frame buffers: the dialog uses it and MEMMAP's patterns or arena are in the way | MEMMAP writes 0x110000+ (S4, the sleep test, the arena) | there is no VRAM allocator to refuse, and contents cannot stop a load; it would garble a picture, not block INIT | **D4** (S4's pattern there); every variant logs whether the dialog wrote 0x110000..0x1FFFFF |
| 5 | The frame buffer format or stride | system dialogs draw into the program's buffer | MEMMAP already uses 8888 at stride 512, as the pspsdk sample; drawing starts only in RUNNING (Sony: `Update` in RUNNING) | **D2**: 16-bit 5650 as a control |
| 6 | The scratchpad | MEMMAP writes all 16 KB | init.c clears it at every game start; no firmware user found in uOFW | D1 (no scratchpad access at all) |
| 7 | The CFW environment: an ARK-5 plugin, a flash0 redirect or theme that replaces a VSH module the dialog loads | nothing in MEMMAP explains a load that never ends | no evidence | not in build 3; try any game's save dialog, or the unchanged pspsdk `msgdialog` sample |

The thread dump at 3 s and 20 s (`dlg_dump`) names what each new thread waits on (a semaphore or event flag by name, a memory pool, a delay).
The module list shows how far the load got (pafmini / common_gui / common_util / dialogmain).
Together they show where INIT stops, whichever hypothesis holds.
Threads and modules that user mode may not read are logged with their rc.

### 9.4 Rules for the dialog test itself

- A dialog that never leaves INIT cannot be closed: Abort needs RUNNING, and ShutdownStart needs QUIT (decompile: `if (Status != 3) return 0x80110001`).
  Every later `InitStart` of the same launch then fails. So the diagnostics stop at the first stuck variant; the others need a fresh launch.
- The param block must stay in memory while the dialog runs (Sony: no automatic variables). MEMMAP keeps it static.
- Sony's recommended priorities are user-highest (16) + 1 / +3 / +2 / +0 for graphics / access / font / sound: 0x11 / 0x13 / 0x12 / 0x10, the pspsdk sample's values.
- The probes only read, except two:
  - the TryLock probe at the give-up, which gives the block back at once if it got it;
  - the partition 5 probe, which runs only while no dialog is active and never touches its blocks.

## 10. Cause of the dialog hang found (build 3 bisection, PSP-3008, 2026-12-07) [M]

The message dialog hung in INIT because MEMMAP had allocated (and immediately freed) blocks in **partition 5** before it:
the S1 partition probes, S2's "partition 5 while locked" probe, and the diagnostics' `p5_largest()`.
- pspsdk msgdialog sample, unchanged: dialog visible. The same sample plus the partition-5 alloc/free probe: never visible.
- MEMMAPD without the probe: visible after 491 ms, both dialogs closed normally. MEMMAPD with the sample's dialog code
  but with the probe: never visible.
- Not the cause: heap size, free memory (42 MB), framebuffer format, VRAM contents, MEMSIZE, the steam_xmb plugin.

Rule: user mode may allocate in partition 5, but must not. Use only `sceKernelVolatileMemLock/TryLock`. Build 4 removes
every partition-5 allocation from MEMMAP; `pspmem` never had one. The mechanism (the dialog loads its modules into
partition 5) is not established.

## 11. Build 4 on hardware, and the full 64 MB map (PSP-3008, 6.61 ARK, 2026-12-07) [M]

Log: `results/memmap/memmap_log_psp3008_b4.txt`, one run at 330.3 MHz with ARK's "Use Extra Memory" at MAX.
S1–S5 repeated builds 1 and 2 (partition 2 51.0 MiB, heap 48,283,648 B, the speeds within 1 MB/s).

- **Sleep with the block held: works.** The power callback saw the POWER switch bit (0x800010E1) at t 54812 ms and gave
  the block back at once (Unlock rc 0). SUSPENDING at 54962, RESUMING at 56848, RESUME_COMPLETE at 57283, TryLock rc 0
  at 57548. The scratchpad (16 KB) and the VRAM pattern (256 KB) survived with 0 bad words; the volatile pattern (1 MB)
  lost 262,144 of 262,144 words.
- **Dialog (a), block given back before InitStart:** INIT → VISIBLE at 496 ms, closed by hand, NONE at 2231 ms.
- **Dialog (b), block held at InitStart:** still INIT at 3004 ms with no new thread or module; the block was given back
  then, and the dialog was VISIBLE at 3505 ms. So the dialog does take the volatile lock in INIT and waits for it, as
  PPSSPP models it (§2.2) [M].
- After each dialog the library's TryLock got the block back at once (rc 0). No partition 5 allocation ran.

**The 64 MB map with ARK's extra memory at MAX.** Addresses are physical, as user mode sees them.
[M] measured by MEMMAP; [D] from uOFW's `SetMemoryPartitionTable` (type 3, §1.3) and ARK-5's `high_mem.c`.

| Range | Size | What | Tag |
|---|---|---|---|
| 0x00010000–0x00013FFF | 16 KB | scratchpad (uncached view 0x40010000) | [M] |
| 0x04000000–0x041FFFFF | 2 MB | VRAM, `sceGeEdramGetSize` = 2 MB (4 MB of hardware on a PSP-2000/3000; the switch is kernel only, §4) | [M] / [D] |
| 0x08000000–0x083FFFFF | 4 MB | kernel partitions 1, 3, 4 (user mode: 0x800200D6) | [D], refusal [M] |
| 0x08400000–0x087FFFFF | 4 MB | partition 5, the volatile area | [M] (TryLock address and size) |
| 0x08800000–0x0BAFFFFF | 51 MB | partition 2 = 6 | [M] size 53,477,376 B, main stack 0x0BABFD88; [D] start |
| 0x0BB00000–0x0BBFFFFF | 1 MB | partition 8, shrunk from 4 MB (`p8.offset = 56 − 4 − 1`) | [D], refusal [M] |
| 0x0BC00000–0x0BFFFFFF | 4 MB | partition 11, the ME eDRAM copy over a suspend (`p11.offset = 56 − 4`) | [D], refusal [M] |
| — | 0 | partition 9 (24 MB at 0x0A000000 on a stock 64 MB PSP) | [D] |

- `patch_partitions`: partition 2 = min(requested, 56 − 4 − p8 size) = 51 MB. "MAX" requests `MAX_HIGH_MEMSIZE`
  (55 in ARK-4's `ark.h`; the ARK-5 tree we read takes it from a header outside it), and the cap gives 51 [D].
- With the setting off the stock type-3 layout stays: partition 2 is 24 MB (measured 25,165,824 B, main stack
  0x09FBFDA8), 9 is 24 MB at 0x0A000000, 8 is 4 MB at 0x0B800000, 11 is 4 MB at 0x0BC00000 [D], [M] for partition 2.
- ARK-5's other modes [D, not measured]: "+16MiB" calls `sctrlHENApplyMemory(40)`, a 40 MB partition 2. When the setting
  is not forced off and a Memory Stick program (apitype 0x141 / 0x152) has `MEMSIZE=1` in its PARAM.SFO, ARK-5 uses MAX;
  `MEMSIZE=2`, pspsdk's default (§1.4), gives +16MiB. "Auto" moves only plugin allocations to partition 9.
- User mode reaches none of the kernel partitions; what it can add beyond the heap is the volatile area, VRAM and the
  scratchpad: 5,472,256 B = 5.22 MB, plus the 4 MiB partition 2 reserve that the heap setting leaves.
