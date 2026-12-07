#!/bin/bash
# Build MEMMAP in WSL with pspdev.
#   from Linux / WSL with pspdev in $HOME/pspdev:  bash memmap/build.sh
#   from Windows Git Bash:  MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/memmap/build.sh
# The build number is BUILD_NUM in memmap.h (bump it by hand when the source changes; it is in the
# XMB title and in every log block).
# Env: SMOKE=1 -> first also builds the emulator smoke builds as EBOOT_smoke.PBP and
#                 memmapd/EBOOT_smoke.PBP (never deploy them).
# Output: EBOOT.PBP + MEMMAP.elf (for ms0:/PSP/GAME/MEMMAP/), memmapd/EBOOT.PBP + memmapd/MEMMAPD.elf
#         (build 3's dialog test with a small heap, for ms0:/PSP/GAME/MEMMAPD/), MD5SUMS.txt
set -e
export PSPDEV=$HOME/pspdev
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"
mkdir -p memmapd

# every build from clean: build.mak's PARAM.SFO rule has no prerequisites (a stale SFO would lose
# MEMSIZE or keep the other EBOOT's title), and the two EBOOTs share the object files
if [ "${SMOKE:-0}" = 1 ]; then
	make clean >/dev/null
	make EXTRA_CFLAGS=-DMEMMAP_SMOKE
	cp EBOOT.PBP EBOOT_smoke.PBP
	make clean >/dev/null
	make DIAG_EBOOT=1 EXTRA_CFLAGS=-DMEMMAP_SMOKE
	cp EBOOT.PBP memmapd/EBOOT_smoke.PBP
	make DIAG_EBOOT=1 clean >/dev/null
	echo "smoke builds: EBOOT_smoke.PBP, memmapd/EBOOT_smoke.PBP (emulator only)"
fi
make DIAG_EBOOT=1 clean >/dev/null
make DIAG_EBOOT=1
mv -f EBOOT.PBP memmapd/EBOOT.PBP
mv -f MEMMAPD.elf memmapd/MEMMAPD.elf
make DIAG_EBOOT=1 clean >/dev/null
make clean >/dev/null
make
psp-size MEMMAP.elf memmapd/MEMMAPD.elf
md5sum EBOOT.PBP MEMMAP.elf memmapd/EBOOT.PBP memmapd/MEMMAPD.elf | tee MD5SUMS.txt
echo "build $(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' memmap.h)"
