# MEBENCH - Media Engine benchmark, phase 1. Build: ./build.sh (WSL / pspdev).
# Test builds (never ship them):
#   make TEST_FLAGS=-DMEBENCH_MUTATE   every "rule followed" coherency probe must read BAD
TARGET = MEBENCH
OBJS = main.o me_boot.o me_work.o ui.o exitseq.o

BUILD_NUM ?= 0
INCDIR =
CFLAGS = -O2 -G0 -Wall -Wextra -DBUILD_NUM=$(BUILD_NUM) $(TEST_FLAGS)
ASFLAGS = $(CFLAGS)
LIBDIR =
LDFLAGS = -Wl,--wrap=sceKernelExitGame -Wl,--wrap=scePowerRegisterCallback -Wl,--wrap=sceIoOpen -Wl,--wrap=me_boot_start -Wl,--wrap=me_boot_stop
LIBS = -lpsppower -lpspctrl -lpspkubridge -lpspdebug -lpspdisplay -lpspge

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = MEBENCH b$(BUILD_NUM) - Media Engine benchmark
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# ME-resident code: no libc calls GCC could synthesise, no jump tables (tools/me_check.py checks it)
me_work.o: me_work.c mebench.h
	$(CC) $(CFLAGS) $(CFLAGS_ME) -I$(PSPSDK)/include -c -o $@ $<
CFLAGS_ME = -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-jump-tables -fno-stack-protector
