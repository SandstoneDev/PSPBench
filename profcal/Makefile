# PROFCAL - calibration of a PSP profiler on real hardware. Build: ./build.sh (WSL / pspdev).
# Emulator boot check (never deploy it): make EXTRA_CFLAGS=-DPROFCAL_SMOKE
#
# hooked.c is compiled four times (HKV = p, e, s, t). The three instrumented builds get
# -finstrument-functions, and psp-objcopy renames GCC's hook symbols to hook_enter_<v> / hook_exit_<v>
# so each build calls its own hooks (hooks.c) directly.
HOOKED = hooked_p.o hooked_e.o hooked_s.o hooked_t.o hooked_m.o
OBJS = main.o clock.o work.o log.o ui.o c1_timers.o c2_zones.o c2_sprof.o c3_comp.o c4_hooks.o c5_sampler.o c9_mem.o c10_io.o c11_env.o track.o hooks.o \
       sprof/sprof.o sprof/gesamp_hooks.o $(HOOKED)
TARGET = PROFCAL

INCDIR =
CFLAGS = -O2 -G0 -Wall -Wextra $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -std=gnu++17 -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
# C9 and C10: counters around the allocator and the Memory Stick calls (linker wraps)
LDFLAGS = -Wl,--wrap=malloc -Wl,--wrap=free -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=memalign           -Wl,--wrap=sceIoOpen -Wl,--wrap=sceIoRead -Wl,--wrap=sceIoLseek -Wl,--wrap=sceIoClose
LIBS = -lpspgu -lpspdebug -lpspdisplay -lpspge -lpsppower -lpspctrl -lpsprtc

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from profcal.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' profcal.h)
PSP_EBOOT_TITLE = PROFCAL b$(BUILD_NUM_SRC) - profiler calibration
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

hooked_p.o: hooked.c profcal.h
	$(CC) $(CFLAGS) $(addprefix -I,$(INCDIR)) -I$(PSPSDK)/include -DHKV=p -c -o $@ $<

hooked_%.o: hooked.c profcal.h
	$(CC) $(CFLAGS) $(addprefix -I,$(INCDIR)) -I$(PSPSDK)/include -DHKV=$* $(if $(filter m,$*),-DHK_MULTI) 	      -finstrument-functions -c -o $@.tmp $<
	psp-objcopy --redefine-sym __cyg_profile_func_enter=hook_enter_$* \
	            --redefine-sym __cyg_profile_func_exit=hook_exit_$* $@.tmp $@
	rm -f $@.tmp

clean: clean-hooked
clean-hooked:
	rm -f $(HOOKED) *.tmp
