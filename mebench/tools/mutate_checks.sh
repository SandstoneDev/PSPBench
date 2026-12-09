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
def expect_fail(label):
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            stub_check.main()
        print(f"stub_check {label}: PASSED (BAD - mutation not caught)")
    except SystemExit as e:
        print(f"stub_check {label}: FAIL as expected" if e.code == 1 else f"stub_check exit {e.code}")
# build 10 rules: the ME eDRAM writes are planted "outside" by dropping their function from the allowed list
keep = list(stub_check.EDRAM_FUNCS)
stub_check.EDRAM_FUNCS = [f for f in keep if f != "cmd_edram_test"]
expect_fail("with cmd_edram_test not allowed (kseg1 eDRAM write outside cmd_edram_*)")
stub_check.EDRAM_FUNCS = [f for f in keep if f != "cmd_edram_ops"]
expect_fail("with cmd_edram_ops not allowed (T10 eDRAM access outside the list)")
stub_check.EDRAM_FUNCS = keep
stub_check.GE_REG_FUNCS = []
expect_fail("with 0xBD40 allowed nowhere (GE register read outside k_regs)")
stub_check.GE_REG_FUNCS = ["k_regs"]
stub_check.W5_ALLOWED = {6}
expect_fail("with only W5 = 6 allowed (the W5'' value 7 must be caught)")
stub_check.W5_ALLOWED = {6, 7}
stub_check.ARM_W5_CALLERS = {"edram_with_w5pp": 1, "test_edram_mem": 1}
expect_fail("with the revive site not allowed (a third 7-start site must be caught)")
stub_check.ARM_W5_CALLERS = {"edram_with_w5pp": 1, "test_edram_mem": 1, "t10_revive_after_ge": 1}
# build 14, rule 9: drop 0xBC100070 from the approved reads -> its load in k_regs must be caught
keep_r = set(stub_check.K_REGS_READS)
stub_check.K_REGS_READS = keep_r - {0xBC100070}
expect_fail("with 0xBC100070 not approved (an R1 read outside the list)")
stub_check.K_REGS_READS = keep_r
# rule 9 on planted k_regs code: a store through a hardware base, and a store through another pointer
planted = ["  1000:\t3c02bc10 \tlui\tv0,0xbc10",
           "  1004:\tac400070 \tsw\tzero,112(v0)"]
_, kb = stub_check.k_regs_reads(planted)
print("stub_check rule 9, planted sw to 0xBC100070: " + ("FAIL as expected" if kb else "PASSED (BAD - mutation not caught)"))
planted2 = ["  1000:\t3c02bc10 \tlui\tv0,0xbc10",
            "  1004:\t24430070 \taddiu\tv1,v0,112",
            "  1008:\tac650000 \tsw\ta1,0(v1)"]
_, kb = stub_check.k_regs_reads(planted2)
print("stub_check rule 9, planted sw via addiu base: " + ("FAIL as expected" if kb else "PASSED (BAD - mutation not caught)"))
stub_check.FORBIDDEN_LIBS = __import__("re").compile("scePower")
try:
    with contextlib.redirect_stdout(io.StringIO()):
        stub_check.main()
    print("stub_check forbidding scePower: PASSED (BAD - mutation not caught)")
except SystemExit as e:
    print("stub_check forbidding scePower: FAIL as expected" if e.code == 1 else f"stub_check exit {e.code}")
P
rm -rf $T
