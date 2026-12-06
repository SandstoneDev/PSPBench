#!/bin/bash
# Emulator smoke build of the CURRENT build number (never deploy): every results page saved as shotNNN.bmp.
# Leaves EBOOT_smoke.PBP; then rebuilds the normal EBOOT with the same number (no BUILD_NUM bump).
set -e
export PATH=$HOME/pspdev/bin:/usr/bin:/bin
cd "$(dirname "$0")/.."
N=$(cat BUILD_NUM)
make clean >/dev/null; make BUILD_NUM=$N TEST_FLAGS=-DMEBENCH_SMOKE >/dev/null 2>&1; cp EBOOT.PBP EBOOT_smoke.PBP
make clean >/dev/null; make BUILD_NUM=$N >/dev/null 2>&1
md5sum EBOOT.PBP EBOOT_smoke.PBP MEBENCH.elf
