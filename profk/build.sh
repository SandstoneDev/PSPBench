#!/bin/bash
# Build PROFK1 and PROFK2A in WSL with pspdev.
#   from Windows Git Bash:  MSYS_NO_PATHCONV=1 wsl.exe -d Debian -- bash /mnt/<drive>/<repo>/profk/build.sh
# Output: out/PROFK1/EBOOT.PBP, out/PROFK2A/{EBOOT.PBP,profk2a.prx}; .elf/.map/.sym beside; out/MD5SUMS.txt
set -e
export PSPDEV=$HOME/pspdev
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")"
(cd prx && make clean >/dev/null && make && ls -la profk2a.prx)
rm -rf out && mkdir -p out/PROFK1 out/PROFK2A
for v in k1 k2a; do
	rm -f *.o PARAM.SFO EBOOT.PBP
	make VARIANT=$v clean >/dev/null
	make VARIANT=$v
	T=$([ $v = k1 ] && echo PROFK1 || echo PROFK2A)
	cp EBOOT.PBP out/$T/
	cp $T.elf $T.map out/$T/
	psp-nm -n $T.elf > out/$T/$T.sym
done
cp prx/profk2a.prx out/PROFK2A/
rm -f *.o PARAM.SFO EBOOT.PBP PROFK1.elf PROFK2A.elf PROFK1.map PROFK2A.map
(cd out && md5sum PROFK1/EBOOT.PBP PROFK2A/EBOOT.PBP PROFK2A/profk2a.prx | tee MD5SUMS.txt)
echo "build $(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' profk.h)"
