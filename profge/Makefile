# PROFGE - hardware validation of gesamp's pass replay. Build: ./build.sh (pspdev, Linux / WSL).
# Emulator boot check (never deploy it): make EXTRA_CFLAGS=-DPROFGE_SMOKE
TARGET = PROFGE
OBJS = main.o gesamp/gesamp.o gesamp/gesamp_wrap.o gesamp/gesamp_hooks.o

INCDIR = gesamp
CFLAGS = -O2 -G0 -Wall -Wextra -Werror $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
# The stall-address fix and the list capture (see gesamp/gesamp_wrap.c): libgu's calls go through the wraps.
LDFLAGS = -Wl,--wrap=sceGeListUpdateStallAddr -Wl,--wrap=sceGeListEnQueue -Wl,--wrap=sceGeListEnQueueHead
LIBS = -lpspgum -lpspgu -lpspdisplay -lpspge -lpsppower -lpspctrl -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from main.c), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' main.c)
PSP_EBOOT_TITLE = PROFGE b$(BUILD_NUM_SRC) - GE pass timing
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
