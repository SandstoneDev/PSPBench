#!/bin/bash
# Build CMPBENCH in WSL / Linux with pspdev, then run both ME code checks (they must PASS).
#   ./build.sh            release build (BUILD_NUM from cmpbench.h; bump it by hand when the source changes)
#   SMOKE=1 ./build.sh    first an emulator smoke build (RUNS=1) as EBOOT_smoke.PBP - never deploy it
# zstd: ZSTD_SRC=/path/to/zstd-1.5.7 ./tools/build_zstd.sh once (zstd_psp/ is not in the repository).
set -e
export PSPDEV=${PSPDEV:-$HOME/pspdev}
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"
[ -f zstd_psp/libzstd.a ] || { echo "zstd_psp/libzstd.a missing: run tools/build_zstd.sh first"; exit 1; }
if [ "${SMOKE:-0}" = 1 ]; then
	make clean >/dev/null
	make EXTRA_CFLAGS=-DRUNS=1
	cp EBOOT.PBP EBOOT_smoke.PBP
fi
make clean >/dev/null
make
psp-size CMPBENCH.elf
python3 tools/me_check.py me_work.o --root me_main --full-word-stores dec_aligned | tee me_check.txt
python3 tools/stub_check.py CMPBENCH.elf | tee -a me_check.txt
md5sum EBOOT.PBP CMPBENCH.elf | tee MD5SUMS.txt
echo "build $(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' cmpbench.h)"
