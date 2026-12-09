# profk2a.prx - PROFK2A's kernel module. Flags as sdbg.prx and the other kernel modules that run on the owner's
# PSPs under ARK; ThreadManForKernel imports with the 6.60 NIDs (libpspthreadman_kernel_660), as the
# firmware is 6.61.
TARGET = profk2a
OBJS   = profk2a_prx.o

CFLAGS  = -O2 -G0 -Wall -Wextra -Werror -fno-pic
ASFLAGS = $(CFLAGS)

BUILD_PRX       = 1
PRX_EXPORTS     = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LIBS            = -lpspthreadman_kernel_660

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak
