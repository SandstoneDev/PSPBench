# PROFV2 - the SandstoneProfiler v2 prototype against known truth. Build: ./build.sh (WSL / pspdev).
# Emulator boot check (never deploy it): make EXTRA_CFLAGS=-DPROFV2_SMOKE
#
# game.c is compiled twice: game_on.o (SPROF_ENABLE=1, -finstrument-functions) and game_off.o
# (SPROF_ENABLE=0, no instrumentation). PROFV2.map is written for tools/sprof2.py funcs.
OBJS = main.o gfx.o clock.o log.o game_on.o game_off.o hwtests.o pipetests.o sprof2/sprof2.o sprof2/sprof2_wrap.o sprof2/sprof2_hw.o sprof2/sprof2_log.o
TARGET = PROFV2

INCDIR =
CFLAGS = -O2 -G0 -Wall -Wextra $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LDFLAGS = -Wl,-Map,PROFV2.map
# build 5: the memory and Memory Stick counters of sprof2 (sprof2_wrap.c)
SPROF2_WRAPS = malloc free calloc realloc memalign sceIoOpen sceIoRead sceIoWrite sceIoLseek sceIoLseek32 sceIoClose
LDFLAGS += $(foreach f,$(SPROF2_WRAPS),-Wl,--wrap=$(f))
# build 6: sprof2_hw.c needs ARK's kubridge (kuKernelCall)
LIBS = -lpspkubridge -lpspgu -lpspdebug -lpspdisplay -lpspge -lpsppower -lpspctrl

EXTRA_TARGETS = EBOOT.PBP
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' profv2.h)
PSP_EBOOT_TITLE = PROFV2 b$(BUILD_NUM_SRC) - profiler v2 prototype
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

game_on.o: game.c profv2.h sprof2/sprof2.h
	$(CC) $(CFLAGS) -I$(PSPSDK)/include -DGVV=on -DSPROF_ENABLE=1 -finstrument-functions -c -o $@ $<

game_off.o: game.c profv2.h sprof2/sprof2.h
	$(CC) $(CFLAGS) -I$(PSPSDK)/include -DGVV=off -DSPROF_ENABLE=0 -c -o $@ $<

clean: clean-map
clean-map:
	rm -f PROFV2.map
