#!/bin/bash
# Test the checks by mutation: each planted violation must make its check FAIL (exit 1).
export PATH=$HOME/pspdev/bin:/usr/bin:/bin
cd "$(dirname "$0")/.."
T=$(mktemp -d)
cat > $T/m1.c <<'C'
#include <string.h>
void me_main(char *c, unsigned n) { memcpy(c, c + 4096, n); }
C
cat > $T/m2.c <<'C'
typedef void (*fn)(void);
void me_main(fn f) { f(); }
C
cat > $T/m3.c <<'C'
static int tbl[4] = {1, 2, 3, 4};
int me_main(int i) { return tbl[i & 3]; }
C
for m in m1 m2 m3; do
  psp-gcc -O2 -G0 -c -o $T/$m.o $T/$m.c
  if python3 tools/me_check.py $T/$m.o --root me_main >/dev/null; then echo "me_check $m: PASSED (BAD - mutation not caught)"; else echo "me_check $m: FAIL as expected"; fi
done
python3 - <<'P'
import sys, io, contextlib
sys.argv = ["stub_check.py", "MEBENCH.elf"]
sys.path.insert(0, "tools")
import stub_check
stub_check.REVIEWED = [f for f in stub_check.REVIEWED if f != "k_park"]
try:
    with contextlib.redirect_stdout(io.StringIO()):
        stub_check.main()
    print("stub_check without k_park reviewed: PASSED (BAD - mutation not caught)")
except SystemExit as e:
    print("stub_check without k_park reviewed: FAIL as expected" if e.code == 1 else f"stub_check exit {e.code}")
stub_check.REVIEWED.append("k_park")
stub_check.FORBIDDEN_LIBS = __import__("re").compile("scePower")
try:
    with contextlib.redirect_stdout(io.StringIO()):
        stub_check.main()
    print("stub_check forbidding scePower: PASSED (BAD - mutation not caught)")
except SystemExit as e:
    print("stub_check forbidding scePower: FAIL as expected" if e.code == 1 else f"stub_check exit {e.code}")
P
rm -rf $T
