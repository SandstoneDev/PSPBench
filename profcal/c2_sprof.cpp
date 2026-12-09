// c2_sprof.cpp - C2's bridge to SandstoneProfiler (sprof/, a copy of SandstonePSPTools 615b9be).
//
// sp_rep() opens a frame, times `zones` empty prof::Scope objects from the outside, and closes the
// frame. With capture = 1 a capture is running, so every Scope also writes its 12-byte event; when
// sprof's 40000-event buffer is full the capture is restarted between frames (outside the timing).
// No capture is ever saved: nothing here writes to the Memory Stick.
#include "sprof/sprof.hpp"
#include <pspkernel.h>
#include <cstdio>

namespace prof = sandstone::prof;

static uint16_t g_zone = prof::kInvalidId;
static char g_capdir[300];

extern "C" int sp_init(const char *dir)
{
    std::snprintf(g_capdir, sizeof g_capdir, "%sprofiles", dir);   // required by requestCapture, never written
    prof::Config cfg;
    cfg.captureDirectory = g_capdir;
    cfg.build = 1;
    cfg.ge = false;
    if (!prof::init(cfg)) return -1;
    g_zone = prof::registerZone("c2_zone");
    return g_zone == prof::kInvalidId ? -1 : 0;
}

extern "C" uint32_t sp_rep(uint32_t zones, int capture)
{
    if (capture && !prof::capturing()) {
        // the buffer filled up: start over (sprof frees it only on save or shutdown)
        prof::shutdown();
        prof::Config cfg;
        cfg.captureDirectory = g_capdir;
        cfg.build = 1;
        prof::init(cfg);
        g_zone = prof::registerZone("c2_zone");
        prof::requestCapture(600);
    }
    prof::beginFrame();
    const uint32_t t0 = sceKernelGetSystemTimeLow();
    for (uint32_t i = 0; i < zones; i++) {
        const prof::Scope zone(g_zone);
        __asm__ volatile("");
    }
    const uint32_t t = sceKernelGetSystemTimeLow() - t0;
    prof::endFrame();
    return t;
}

extern "C" void sp_shutdown(void)
{
    prof::shutdown();
}
