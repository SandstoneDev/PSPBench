# MEMMAP - every byte of memory a PSP homebrew can get. Build: ./build.sh (WSL / pspdev).
# Smoke build for PPSSPP (never deploy it): the hardware tests run by themselves (no sleep in an
# emulator: the patterns are checked without one; the dialogs are aborted after 1.5 s), a screenshot
# of every results page, then exit:
#   make EXTRA_CFLAGS=-DMEMMAP_SMOKE
# Build 3: the second EBOOT, MEMMAPD (the dialog diagnostics alone, an 8 MB heap, its own XMB title
# and icon; build.sh puts it in memmapd/):
#   make DIAG_EBOOT=1
OBJS = main.o clock.o kernels.o partmap.o volmem.o scratch.o vram.o libtest.o systest.o dlgdiag.o log.o ui.o stubs.o lib/pspmem.o

ifeq ($(DIAG_EBOOT),1)
TARGET = MEMMAPD
DIAG_CFLAGS = -DMEMMAP_DIAG_EBOOT
else
TARGET = MEMMAP
DIAG_CFLAGS =
endif

INCDIR = lib
CFLAGS = -O2 -G0 -Wall -Wextra $(DIAG_CFLAGS) $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LDFLAGS =
LIBS = -lpspgu -lpspge -lpspdisplay -lpsppower -lpspctrl -lpspdmac -lpsputility -lpsprtc -lpspdebug

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from memmap.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' memmap.h)
ifeq ($(DIAG_EBOOT),1)
PSP_EBOOT_TITLE = MEMMAPD b$(BUILD_NUM_SRC) - dialog test, small heap
PSP_EBOOT_ICON = ICON0D.PNG
else
PSP_EBOOT_TITLE = MEMMAP b$(BUILD_NUM_SRC) - every byte of memory
PSP_EBOOT_ICON = ICON0.PNG
endif
# MEMSIZE=1 in PARAM.SFO: ask the CFW for the big user partition on a 64 MB PSP (ARK: highmem).
# Today's build.mak already writes MEMSIZE=2 when this line is missing (and warns that the flag
# "is not necessary"); ARK treats any non-zero MEMSIZE the same. Set here so it is never implicit.
PSP_LARGE_MEMORY = 1

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
