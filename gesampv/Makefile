TARGET = GESAMPV
OBJS = main.o gesamp/gesamp.o gesamp/gesamp_wrap.o gesamp/gesamp_hooks.o

INCDIR = gesamp
# make EXTRA_CFLAGS=-DGESAMPV_SMOKE -> emulator smoke build (also saves a screenshot at the end)
CFLAGS = -O2 -G0 -Wall -Wextra -Werror $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
# The stall-address fix (see gesamp/gesamp_wrap.c): libgu's calls go through our wrappers.
LDFLAGS = -Wl,--wrap=sceGeListUpdateStallAddr -Wl,--wrap=sceGeListEnQueue -Wl,--wrap=sceGeListEnQueueHead
LIBS = -lpspgum -lpspgu -lpspdisplay -lpspge -lpsppower -lpspctrl -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from main.c), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' main.c)
PSP_EBOOT_TITLE = GESAMPV b$(BUILD_NUM_SRC) - GE load sampler validation
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
