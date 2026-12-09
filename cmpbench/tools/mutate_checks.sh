#!/bin/bash
# Shows that both code checks catch planted violations: builds with -DCMP_MUTATE (a hardware store outside
# the reviewed functions, W5 = 7 in the stub, global data in the ME object) and expects BOTH checks to FAIL.
# Then rebuilds the normal build. Never deploy the mutation build.
export PSPDEV=${PSPDEV:-$HOME/pspdev}
export PATH=$PSPDEV/bin:/usr/bin:/bin
cd "$(dirname "$0")/.."
make clean >/dev/null; make EXTRA_CFLAGS=-DCMP_MUTATE >/dev/null 2>&1 || { echo "mutation build failed"; exit 1; }
ok=1
if python3 tools/me_check.py me_work.o --root me_main --full-word-stores dec_aligned >/tmp/cmp_mut1.txt; then echo "me_check: NOT caught"; ok=0
else echo "me_check caught: $(grep -A3 FAIL /tmp/cmp_mut1.txt | tail -3 | tr '\n' ' ')"; fi
if python3 tools/stub_check.py CMPBENCH.elf >/tmp/cmp_mut2.txt; then echo "stub_check: NOT caught"; ok=0
else echo "stub_check caught:"; grep -A4 "^FAIL" /tmp/cmp_mut2.txt | tail -4; fi
make clean >/dev/null; make >/dev/null 2>&1
[ $ok = 1 ] && echo "MUTATION CHECK PASS (both checks fail on planted violations)" || { echo "MUTATION CHECK FAIL"; exit 1; }
