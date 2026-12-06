TARGET = GEBENCH
OBJS = main.o throughput.o gestate.o probe.o mesh.o textures.o clock.o sampler.o costmodel.o \
       bigscene.o texformats.o portgeom.o vtxformats.o offload.o report.o screen.o stallfix.o

INCDIR =
CFLAGS = -O2 -G0 -Wall $(EXTRA_CFLAGS)
# Smoke builds for PPSSPP (no buttons needed):
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_VALIDATE   sampler validation + a screenshot at boot
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_COST       GE cost model at boot
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_BIG        big scenes + a screenshot at boot
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_TEX        texture formats + a screenshot at boot
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_GEOM       port geometry + a screenshot at boot
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_VTX        vertex formats + screenshots of both pages at boot
#   make EXTRA_CFLAGS=-DGEBENCH_AUTO_OFFLOAD    offload (CPU vs VFPU vs GE) + screenshots of both pages at boot
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
# stallfix.c: route libgu's stall-address calls through __wrap_ functions
LDFLAGS = -Wl,--wrap=sceGeListUpdateStallAddr -Wl,--wrap=sceGeListEnQueue -Wl,--wrap=sceGeListEnQueueHead
LIBS = -lpspgum -lpspgu -lpspdisplay -lpspge -lpsppower -lpspctrl -lm

EXTRA_TARGETS = EBOOT.PBP
# the XMB title carries the build number (read from gebench.h), so the run on the PSP is never ambiguous
BUILD_NUM_SRC := $(shell sed -n 's/^\#define BUILD_NUM \([0-9]*\).*/\1/p' gebench.h)
PSP_EBOOT_TITLE = GEBENCH b$(BUILD_NUM_SRC) - GE triangle throughput
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
