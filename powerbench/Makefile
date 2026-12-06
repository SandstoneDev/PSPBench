# POWERBENCH - battery drain and stability at one CPU clock per launch. Build: ./build.sh (WSL / pspdev).
# Smoke build for PPSSPP (never deploy it): short phases, AC ignored, a short stress run after the
# phases, screenshots of every results page, then exit:
#   make EXTRA_CFLAGS=-DPOWERBENCH_SMOKE
TARGET = POWERBENCH
OBJS = main.o clock.o battery.o work_cpu.o work_ge.o work_mem.o log.o ui.o

INCDIR =
# -ffp-contract=off -fno-math-errno: the FPU loop must compile to plain add/mul/div/sqrt, as on
# the host (tools/refcalc.c), so its checksum can match the host constant
CFLAGS = -O2 -G0 -Wall -Wextra -ffp-contract=off -fno-math-errno $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LDFLAGS =
LIBS = -lpspgu -lpspge -lpspdisplay -lpsppower -lpspwlan -lpspctrl -lpspdebug -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from powerbench.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' powerbench.h)
PSP_EBOOT_TITLE = POWERBENCH b$(BUILD_NUM_SRC) - battery and stability at each clock
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
