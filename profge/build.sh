#!/bin/bash
# Build PROFGE with pspdev.
#   from Linux / WSL with pspdev in $HOME/pspdev:  bash profge/build.sh
#   from Windows Git Bash:  MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/profge/build.sh
# The build number is BUILD_NUM in main.c (bump it by hand when the source changes; it is in the XMB title
# and in every log block).
# Env: SMOKE=1 -> first also builds the emulator boot-check build as EBOOT_smoke.PBP (never deploy it).
# Output: EBOOT.PBP + PROFGE.elf (for ms0:/PSP/GAME/PROFGE/), MD5SUMS.txt
set -e
export PSPDEV=$HOME/pspdev
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"
# every build from clean: build.mak's PARAM.SFO rule has no prerequisites
if [ "${SMOKE:-0}" = 1 ]; then
	make clean >/dev/null
	make EXTRA_CFLAGS=-DPROFGE_SMOKE
	cp EBOOT.PBP EBOOT_smoke.PBP
	echo "smoke build: EBOOT_smoke.PBP (emulator only)"
fi
make clean >/dev/null
make
psp-size PROFGE.elf
md5sum EBOOT.PBP PROFGE.elf | tee MD5SUMS.txt
echo "build $(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' main.c)"
