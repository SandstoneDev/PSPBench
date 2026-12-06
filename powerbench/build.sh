#!/bin/bash
# Build POWERBENCH in WSL with pspdev.
#   from Linux / WSL with pspdev in $HOME/pspdev:  bash powerbench/build.sh
#   from Windows Git Bash:  MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/powerbench/build.sh
# The build number is BUILD_NUM in powerbench.h (bump it by hand when the source changes; it is
# in the XMB title and in every log block).
# Env: SMOKE=1 -> first also builds the emulator smoke build as EBOOT_smoke.PBP (never deploy it).
# Output: EBOOT.PBP, POWERBENCH.elf, MD5SUMS.txt
set -e
export PSPDEV=$HOME/pspdev
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"

# The host constants in powerbench.h must be the ones tools/refcalc.c computes for the current
# kernels.h and iteration counts; a stale constant would count every repeat as an error.
gcc -O2 -ffp-contract=off -fno-math-errno -o /tmp/powerbench_refcalc tools/refcalc.c -lm
/tmp/powerbench_refcalc > /tmp/powerbench_ref.txt
while read -r _ name value; do
	have=$(sed -n "s/^#define $name *\(0x[0-9A-Fa-f]*u\).*/\1/p" powerbench.h)
	if [ "$have" != "$value" ]; then
		echo "STALE $name in powerbench.h: has '$have', tools/refcalc.c says '$value'"
		exit 1
	fi
done < /tmp/powerbench_ref.txt
echo "host constants: OK ($(tr '\n' ' ' < /tmp/powerbench_ref.txt))"

if [ "${SMOKE:-0}" = 1 ]; then
	make clean >/dev/null
	make EXTRA_CFLAGS=-DPOWERBENCH_SMOKE
	cp EBOOT.PBP EBOOT_smoke.PBP
	echo "smoke build: EBOOT_smoke.PBP (emulator only)"
fi
make clean >/dev/null
make
psp-size POWERBENCH.elf
md5sum EBOOT.PBP POWERBENCH.elf | tee MD5SUMS.txt
echo "build $(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' powerbench.h)"
