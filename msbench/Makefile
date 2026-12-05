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
PSP_EBOOT_TITLE = MSBENCH - Memory Stick I/O benchmark
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
