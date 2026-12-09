# PROFK - the kernel half of SandstoneProfiler v2, one EBOOT per owner-approved step. Build: ./build.sh (WSL).
#   make VARIANT=k1   -> PROFK1  (K1: counter block 0xBC400000, through kuKernelCall)
#   make VARIANT=k2a  -> PROFK2A (K2a: read-only interrupt-frame discovery; needs prx/profk2a.prx beside it)
VARIANT ?= k1
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' profk.h)
K1_BUILD_SRC := $(shell sed -n 's/^\#define K1_BUILD_NUM \([0-9]*\).*/\1/p' profk.h)
ifeq ($(VARIANT),k1)
TARGET = PROFK1
OBJS = main_k1.o common.o
PSP_EBOOT_TITLE = PROFK1 b$(K1_BUILD_SRC) - kernel counters K1
PSP_EBOOT_ICON = ICON0_K1.PNG
else
TARGET = PROFK2A
OBJS = main_k2a.o common.o
PSP_EBOOT_TITLE = PROFK2A b$(BUILD_NUM_SRC) - kernel frame read K2a
PSP_EBOOT_ICON = ICON0_K2A.PNG
endif

INCDIR =
CFLAGS = -O2 -G0 -Wall -Wextra -Werror $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)
LIBDIR =
LDFLAGS = -Wl,-Map,$(TARGET).map
LIBS = -lpspkubridge -lpspdebug -lpspdisplay -lpsppower -lpspctrl

EXTRA_TARGETS = EBOOT.PBP
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
