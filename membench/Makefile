TARGET = MEMBENCH
OBJS = main.o copytest.o memtests.o contention.o gpu.o kernels.o report.o kstubs.o

# Test builds (never ship them):
#   make TEST_FLAGS=-DMEMBENCH_MUTATE   verifier self-test: every swunc copy cell must be BAD
#   make TEST_FLAGS=-DMEMBENCH_SMOKE    emulator smoke: saves a screenshot of every page
INCDIR =
CFLAGS = -O2 -G0 -Wall -Wextra $(TEST_FLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LDFLAGS =
LIBS = -lpspgum -lpspgu -lpspdisplay -lpspge -lpsppower -lpspctrl -lpspdmac -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from bench.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' bench.h)
PSP_EBOOT_TITLE = MEMBENCH b$(BUILD_NUM_SRC) - memory bandwidth and bus contention
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
