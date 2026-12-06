#!/bin/bash
# Build MEBENCH in WSL with pspdev and check the ME code.
#   ./build.sh          (Linux or WSL, pspdev in $HOME/pspdev; increases BUILD_NUM by one)
# Env: MUTATE=1 -> the mutation build (never ship it). Output: EBOOT.PBP, MEBENCH.elf, me_check.txt, MD5SUMS.txt
set -e
export PSPDEV=$HOME/pspdev
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"
N=$(cat BUILD_NUM 2>/dev/null || echo 0); N=$((N + 1)); echo $N > BUILD_NUM
FLAGS=""
if [ "${MUTATE:-0}" = 1 ]; then FLAGS="-DMEBENCH_MUTATE"; fi
make clean >/dev/null
make BUILD_NUM=$N TEST_FLAGS="$FLAGS"
psp-size MEBENCH.elf
python3 tools/me_check.py me_work.o --root me_main --root chain_run | tee me_check.txt
python3 tools/stub_check.py MEBENCH.elf | tee -a me_check.txt
md5sum EBOOT.PBP MEBENCH.elf | tee MD5SUMS.txt
echo "build $N"
