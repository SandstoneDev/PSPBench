#!/bin/bash
# Build PROFV2 in WSL with pspdev.
#   from Linux / WSL with pspdev in $HOME/pspdev:  bash profv2/build.sh
#   from Windows Git Bash:  MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/profv2/build.sh
# The build number is BUILD_NUM in profv2.h (bump it by hand when the source changes; it is in the
# XMB title and in every log block).
# Env: SMOKE=1 -> first also builds the emulator boot-check build as EBOOT_smoke.PBP (never deploy it).
# Output: EBOOT.PBP + PROFV2.elf (for ms0:/PSP/GAME/PROFV2/), MD5SUMS.txt
set -e
set -o pipefail
export PSPDEV=$HOME/pspdev
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"
# every build from clean: build.mak's PARAM.SFO rule has no prerequisites
if [ "${SMOKE:-0}" = 1 ]; then
	make clean >/dev/null
	make EXTRA_CFLAGS=-DPROFV2_SMOKE
	cp EBOOT.PBP EBOOT_smoke.PBP
	echo "smoke build: EBOOT_smoke.PBP (emulator only)"
fi
make clean >/dev/null
make
psp-size PROFV2.elf
psp-nm -n PROFV2.elf > PROFV2.sym     # every symbol, statics included: tools/sprof2.py funcs PROFV2.sym
# build 6: the K3 access check of the linked ELF (tools/hwcheck.py, a copy of SandstonePSPTools tools/hwcheck.py);
# a violation stops the build (set -e)
psp-objdump -d PROFV2.elf > PROFV2.dis
python3 tools/hwcheck.py PROFV2.dis | tee HWCHECK.txt
md5sum EBOOT.PBP PROFV2.elf PROFV2.map PROFV2.sym | tee MD5SUMS.txt
rm -f PROFV2.dis
echo "build $(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' profv2.h)"
