TARGET = MSBENCH
OBJS = main.o rows.o util.o paths.o testdata.o tests_open.o tests_read.o tests_async.o tests_load.o tests_write.o ark.o report.o screen.o

INCDIR =
CFLAGS = -O2 -G0 -Wall -Wextra -Wno-unused-parameter $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LDFLAGS =
LIBS = -lpspgu -lpspdisplay -lpspge -lpsppower -lpspctrl -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from msbench.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' msbench.h)
PSP_EBOOT_TITLE = MSBENCH b$(BUILD_NUM_SRC) - Memory Stick I/O benchmark
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
