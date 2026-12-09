# CMPBENCH - decompression on the PSP. Build: ./build.sh (WSL / Linux, pspdev in $HOME/pspdev).
# Needs zstd built for the PSP first: ZSTD_SRC=/path/to/zstd-1.5.7 ./tools/build_zstd.sh  (-> zstd_psp/)
# Smoke build for PPSSPP (never deploy it): make EXTRA_CFLAGS=-DRUNS=1
TARGET = CMPBENCH
OBJS = main.o data.o codecs.o own_lz.o t_matrix.o t_access.o t_cache.o t_me.o t_stick.o me_boot.o me_work.o \
       report.o ui.o util.o paths.o ark_stubs.o

INCDIR = zstd_psp/include
CFLAGS = -O2 -G0 -Wall -Wextra $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)
LIBDIR = zstd_psp
LDFLAGS =
LIBS = -lzstd -llz4 -lz -llzma -lpspkubridge -lpspgu -lpspdisplay -lpspge -lpsppower -lpspctrl \
       -lpspdebug -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from cmpbench.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' cmpbench.h)
PSP_EBOOT_TITLE = CMPBENCH b$(BUILD_NUM_SRC) - decompression benchmark
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# ME-resident code: no libc calls GCC could synthesise, no jump tables (tools/me_check.py checks it)
me_work.o: me_work.c me_boot.h lz4own.h
	$(CC) $(CFLAGS) $(CFLAGS_ME) -I$(PSPSDK)/include -c -o $@ $<
CFLAGS_ME = -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-jump-tables -fno-stack-protector
