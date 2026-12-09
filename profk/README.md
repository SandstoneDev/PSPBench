# PROFK — the kernel half of SandstoneProfiler v2, one EBOOT per approved step

PROFK1 and PROFK2A test what the profiler could get from kernel mode. Each implements one step of SandstonePSPTools
`docs/PROFILER_V2_KERNEL_WRITE_TABLE.md`, approved by the owner:

| EBOOT | step | what it finds out |
|---|---|---|
| `PROFK1/` | **K1** | which of the 20 ALLEGREX counter registers at 0xBC400000 counts what |
| `PROFK2A/` (+ `profk2a.prx`) | **K2a**, read-only | where a kernel timer handler finds the PC of the code it interrupted |

K2b, the kernel PC sampler that uses the K2a result, is **not built**. It needs its own approval.

**Safety in short.** Both programs run kernel code through ARK's kubridge, so they need ARK. PROFK1 writes one
hardware register, the enable bit of 0xBC400000: it reads the original first, writes 1, and writes the original back
at the end and on HOME → exit; it never accesses 0xBC400050. PROFK2A only reads. Both were tested on a PSP-1000 and a
PSP-3008, firmware 6.61 with ARK; start each one after a full reboot. The complete list is in "Safety" below.
Results on both models: [report §12.3](../docs/REPORT.md#123-profk-cpu-counters-and-the-interrupted-pc-kernel-mode).

**PROFK1 build 2.** PROFK1 b1 powered a PSP-1000 off at its "fpu" workload. The firmware starts a thread with its FPU registers set to the signalling NaN 0x7F800001 and its FPU traps on, and b1 read `$f0..$f7` before writing them.

Build 2 makes these changes; its kernel functions are unchanged:
- it clears the FPU trap enables;
- it writes every FPU/VFPU register before use;
- it runs every workload once with the counters off;
- it writes a flushed log line before each step, with the battery level.

It ran clean on the PSP-1000: every workload moved its pspsdk-order register by the expected count (×1.0000–×1.0085). Results are in `results/profk/psp1000_b2/`. `out/PROFK1` is this build (md5 88c5e16e…); `out_b1/` holds build 1.

PROFK2A stays at build 1.

## Safety: every kernel-mode access

**PROFK1.** Kernel mode only in `k1_start`, `k1_read` and `k1_stop` (`main_k1.c`), called through ARK's kubridge
`kuKernelCall`. MEBENCH and CMPBENCH used the same mechanism on a PSP-3008 and a PSP-1000.

| # | access | address | value | when |
|---|---|---|---|---|
| K1-R0 | read | 0xBC400000 | — | `k1_start`, once: keep the original |
| K1-W1 | **write** | 0xBC400000 | 1 | `k1_start`, once, after K1-R0 |
| K1-R1 | read | 0xBC400000 … 0xBC40004C (20 words) | — | `k1_read`, each snapshot, into the EBOOT's buffer (range-checked) |
| K1-W2 | **write** | 0xBC400000 | the K1-R0 value | `k1_stop`: end of the run, and HOME → exit |

- 0xBC400050 is never accessed. A compile-time assert checks this, and so does the disassembly: the loop stops at base + 0x50.
- No counter is ever written or cleared: a window is the difference of two snapshots.

**PROFK2A.** Kernel mode only in `prx/profk2a_prx.c`. The EBOOT calls its `k2a_start` / `k2a_stop` / `k2a_read`
through `kuKernelCall`, at the addresses `module_start` writes into the EBOOT's block. It cannot import them: a user
module cannot import from a PRX loaded after it (sdbg.prx history, errors 8002013A and 8002013C).

| # | access | target | when |
|---|---|---|---|
| K2-C1 | firmware call | `sceKernelCreateVTimer` / `SetVTimerHandler` / `StartVTimer` (ThreadManForKernel) | `k2a_start`, once per phase |
| K2-R1 | **read only** | CP0 EPC ($14), Status ($12), Cause ($13); CP0 control register 14; the handler's own `$sp`; 64 words at the control-register-14 address and 256 words above `$sp`, each only when the whole range lies in kernel RAM 0x88000000–0x88800000 | in the handler, per sample |
| K2-W1 | memory write | the module's own ring (64 samples × 328 words) | in the handler |
| K2-W2 | memory write | the EBOOT's block (`module_start`) and buffer (`k2a_read`), both user-range-checked | start, after each phase |
| K2-C2 | firmware call | `StopVTimer` / `CancelVTimerHandler` / `DeleteVTimer` | `k2a_stop`: after each phase, HOME → exit, `module_stop` |

- The handler stops itself when the ring is full: it returns 0, so no further call is scheduled.
- The disassembly has no `mtc0` and no `ctc0`, and no address in 0xBC… or 0xBFC… space.
- No hardware register is written.

**Neither build** touches flash, NAND, IdStorage, IPL, syscon, the PLL, the clock dividers or the GE.

**In an emulator** (PPSSPP, detected by its `kemulator:` device) no kernel step runs. PROFK1 runs only its workloads.
PROFK2A only loads the module and checks the block.

## Run (owner)

1. Copy each folder from `out/` to the card, as it is:
   - `out/PROFK1/EBOOT.PBP` → `ms0:/PSP/GAME/PROFK1/EBOOT.PBP`;
   - `out/PROFK2A/EBOOT.PBP` and `out/PROFK2A/profk2a.prx` → `ms0:/PSP/GAME/PROFK2A/`.
   The `.elf`, `.map` and `.sym` files stay on the PC.
2. ARK: CPU clock "Auto" or 333 (the program asks for 333). Fully reboot the PSP. Wi-Fi off.
3. **PROFK1** (~30 s): start it and do not touch anything until "Done". Press X to exit.
4. Reboot, then **PROFK2A** (~5 s): start it and do not touch anything until "Done". Press X to exit.
5. If the screen freezes or the PSP switches off: hold the power switch for 10 s, or pull the battery. Note
   where the screen stopped. The log on the card holds every step before that one.

## What to collect

- `ms0:/PSP/GAME/PROFK1/profk1_log.txt`
- `ms0:/PSP/GAME/PROFK2A/profk2a_log.txt` and `ms0:/PSP/GAME/PROFK2A/profk2a.bin`
- the PSP model (1000/2000/3000), and anything odd on screen.

## Reading the results

- **PROFK1**:
  - each workload gives 3 runs of all 20 deltas, and a table of the median minus "empty" per register;
  - each workload names the register (pspsdk order) whose delta is closest to the expected count;
  - pass: each register moves only under its own load, by the expected amount ±2%.
- **PROFK2A**:
  - phases A and B (spin loops at known addresses) give how often the CPU's EPC lies in the spin range;
  - they also give which word offsets of the two windows hold a spin-range value (the saved EPC) or the known
    return address (the saved `$ra`);
  - an offset that holds the range in both phases in nearly every sample is the input for K2b;
  - the raw records in `profk2a.bin` (per phase: 8-word header, then 328 words per sample) are for the PC.

## Build

`MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/profk/build.sh`. Icons: `python make_icons.py`.
