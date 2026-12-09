# gesamp: vendored copy

These five files are the GE-load sampler ("gesamp") from the SandstoneProfiler in
[SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools) (`profiler/gesamp*`). They are copied here so
PROFGE builds without that repository. Do not edit them here: change them upstream, then copy them again.

| File | What it holds |
|---|---|
| `gesamp.h` | The public C API: start/stop, frame hooks, statistics, ranges, the frame and pass replay probes |
| `gesamp.c` | The sampler thread, the estimators, the exposure tracker and the replay probes |
| `gesamp_wrap.c` | The stall-address fix: wrappers for `sceGeListUpdateStallAddr`, `sceGeListEnQueue` and `sceGeListEnQueueHead` |
| `gesamp_hooks.c` | The hook table shared by the sampler, the wrappers and the profiler |
| `gesamp_internal.h` | The private interface between those files |

Upstream, the module is built into `libsprof.a` and linked with a `gesamp.mk` snippet. Here, the PROFGE `Makefile` compiles
the files directly and passes the three `--wrap` options itself. The comments' references to `docs/gesamp.md` and `gesamp.mk`
point to the upstream repository.

These files were written for SandstonePSPTools, GESAMPV and PROFGE by SandstoneDev. In this repository they are covered by its
[LICENSE](../../LICENSE).
