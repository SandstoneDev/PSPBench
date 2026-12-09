#!/usr/bin/env python3
"""MEBENCH: list every hardware address the program can touch, for review before a console run.

On the linked ELF:
  1. Every `lui` of an immediate in 0xBC00..0xBFFF (hardware register / reset-vector range) must sit in one
     of the reviewed functions (me_stub, me_fault, k_start, k_park, k_regs). FAIL otherwise.
  2. The full disassembly of those functions is printed (the reviewer reads every store).
  3. Imported libraries must not include NAND / IdStorage / syscon / KIRK / flash / AV-codec modules. FAIL otherwise.
  4. The reset stub must be smaller than 0x200 bytes (0xBFC00200.. belongs to the OS). FAIL otherwise.
  Build 10 (phase 2, T9) adds two narrower rules:
  5. A `lui` of 0xA000..0xA0FF (the ME's uncached kseg1 view of its eDRAM, writes E1 / reads E2) may sit only
     in the ME functions cmd_edram_probe / cmd_edram_test / cmd_edram_read / cmd_edram_restore. FAIL otherwise.
  6. A `lui` of 0xBD40 (GE eDRAM size registers, reads E3) may sit only in k_regs. FAIL otherwise.
  Build 11 (owner-approved conditional W5''):
  7. me_stub has exactly ONE store to 0xBC100050 (`sw <reg>,80(k0)`), and the values it can store are exactly the
     `li k1, N` between the selector load (`lw t3,52(t0)`) and that store: they must be {6, 7}. FAIL otherwise.
     The ME eDRAM functions are now cmd_edram_probe and cmd_edram_test only (build 11 removed read/restore).
  Build 12 (owner-approved E5 / W5'''): cmd_edram_ops (T10, the whole eDRAM window as memory) joins the list of
     functions allowed to form a kseg1 eDRAM address; rule 7 is unchanged (the stub can still store only 6 or 7).
  Build 13 (owner-approved second W5''' start):
  8. Only three functions may arm a 7-start, each with exactly one call to me_boot_arm_w5: edram_with_w5pp
     (W5''), test_edram_mem (W5''' #1) and t10_revive_after_ge (W5''' #2, the dead-after-GE path). The runtime
     guard in me_boot_arm_w5 (printed below) allows each kind once, and the revive only after the eDRAM was
     reported dead after the GE 4 MB -> 2 MB round trip. FAIL otherwise.
  Build 14 (R1, a read-only sysreg snapshot):
  9. k_regs only LOADS, and only from the listed addresses (K_REGS_READS: the clock / E3 registers and the 17 R1
     sysreg words). The base registers are followed through lui / addiu / ori; any store, or a load or address
     that cannot be resolved, through a hardware base FAILS. Stores through $a0 (the MeRegs result) are fine.
  python3 tools/stub_check.py MEBENCH.elf
"""
import os
import re
import shutil
import subprocess
import sys

REVIEWED = ["me_stub", "me_fault", "k_start", "k_park", "k_regs", "k_nop", "k_ge", "ge_find", "me_boot_arm_w5"]
ARM_W5_CALLERS = {"edram_with_w5pp": 1, "test_edram_mem": 1, "t10_revive_after_ge": 1}
EDRAM_FUNCS = ["cmd_edram_probe", "cmd_edram_test", "cmd_edram_ops"]
W5_ALLOWED = {6, 7}
GE_REG_FUNCS = ["k_regs"]
R1 = [0x00, 0x04, 0x10, 0x40, 0x4C, 0x50, 0x54, 0x58, 0x60, 0x64, 0x68, 0x70, 0x78, 0x7C, 0x80, 0x90, 0xFC]
K_REGS_READS = ({0xBC1000FC, 0xBC100068, 0xBC200000, 0xBC200004, 0xBC200008, 0xBC10004C, 0xBD400008, 0xBD400400,
                 0xBC100050, 0xBC100040} | {0xBC100000 + o for o in R1})


def k_regs_reads(lines):
    """Follow hardware base registers through lui/addiu/ori in straight-line k_regs; return (reads, problems)."""
    base, reads, bad = {}, set(), []
    for ln in lines:
        m = re.search(r"\blui\s+(\w+),0x([0-9a-f]+)", ln)
        if m:
            base[m.group(1)] = int(m.group(2), 16) << 16
            continue
        m = re.search(r"\b(addiu|ori)\s+(\w+),(\w+),(-?(?:0x)?[0-9a-f]+)", ln)
        if m and m.group(3) in base:
            imm = int(m.group(4), 0)
            v = base[m.group(3)]
            base[m.group(2)] = (v + imm) & 0xFFFFFFFF if m.group(1) == "addiu" else v | imm
            continue
        m = re.search(r"\b(lw|lh|lhu|lb|lbu|sw|sh|sb)\s+(\w+),(-?\d+)\((\w+)\)", ln)
        if m:
            op, rt, off, rs = m.group(1), m.group(2), int(m.group(3)), m.group(4)
            if rs in base:
                a = (base[rs] + off) & 0xFFFFFFFF
                if op.startswith("s"):
                    bad.append(f"k_regs: STORE to {a:08x}: {ln.strip()}")
                else:
                    reads.add(a)
                    if a not in K_REGS_READS:
                        bad.append(f"k_regs: read of {a:08x} not in the approved list: {ln.strip()}")
            elif op.startswith("s") and rs != "a0":
                bad.append(f"k_regs: store through {rs} (not the result pointer a0): {ln.strip()}")
            if op.startswith("l"):
                base.pop(rt, None)
            continue
        m = re.match(r"^\s*[0-9a-f]+:\s+[0-9a-f]+\s+\w+\s+(\w+),", ln)
        if m and m.group(1) in base:          # any other write of a tracked register drops it
            base.pop(m.group(1))
    return reads, bad
FORBIDDEN_LIBS = re.compile(r"sceNand|sceIdStorage|sceSyscon|sceKirk|semaphore_kernel_unused|sceUtility_?AvModule|sceAudiocodec|"
                            r"sceAtrac|sceMpeg|sceVideocodec|sceSas|sceMeCore|sceMeWrapper|sceMeCodecWrapper|"
                            r"flash|lflash|IoFileMgrForKernel", re.I)


def tool(name):
    for c in (name, os.path.expanduser("~/pspdev/bin/" + name)):
        if shutil.which(c) or os.path.exists(c):
            return c
    sys.exit(name + " not found")


def main():
    elf = sys.argv[1]
    dis = subprocess.run([tool("psp-objdump"), "-d", elf], capture_output=True, text=True, check=True).stdout
    funcs, cur, order = {}, None, []
    for line in dis.splitlines():
        m = re.match(r"^([0-9a-f]+) <([^>]+)>:", line)
        if m:
            cur = m.group(2)
            funcs[cur] = {"addr": int(m.group(1), 16), "lines": []}
            order.append(cur)
            continue
        if cur and re.match(r"^\s*[0-9a-f]+:", line):
            funcs[cur]["lines"].append(line.rstrip())
    bad = []
    hw = []
    for f in order:
        for ln in funcs[f]["lines"]:
            m = re.search(r"\blui\s+\S+,\s*0x([0-9a-f]+)", ln)
            if not m:
                continue
            v = int(m.group(1), 16)
            if 0xBC00 <= v <= 0xBFFF:
                hw.append((f, ln.strip()))
                if f not in REVIEWED:
                    bad.append(f"hardware-range lui outside the reviewed functions: {f}: {ln.strip()}")
                if v == 0xBD40 and f not in GE_REG_FUNCS:
                    bad.append(f"GE eDRAM register lui (0xBD40) outside {GE_REG_FUNCS}: {f}: {ln.strip()}")
            if 0xA000 <= v <= 0xA0FF:
                hw.append((f, ln.strip()))
                if f not in EDRAM_FUNCS:
                    bad.append(f"ME eDRAM (kseg1 0xA0xx) lui outside {EDRAM_FUNCS}: {f}: {ln.strip()}")
    print("== hardware-range `lui` (0xBC00..0xBFFF) and ME eDRAM `lui` (0xA000..0xA0FF) in the whole program:")
    for f, ln in hw:
        print(f"   {f}: {ln}")
    for f in REVIEWED + EDRAM_FUNCS:
        if f not in funcs:
            bad.append(f"reviewed function {f} not found")
            continue
        print(f"== {f} @ {funcs[f]['addr']:08x} ({len(funcs[f]['lines'])} instructions)")
        for ln in funcs[f]["lines"]:
            print("   " + ln)
    if "k_regs" in funcs:
        reads, kb = k_regs_reads(funcs["k_regs"]["lines"])
        print("== k_regs hardware reads (rule 9): " + " ".join(f"{a:08x}" for a in sorted(reads)))
        bad += kb
        missing = K_REGS_READS - reads
        if missing:
            print("   (listed but not read: " + " ".join(f"{a:08x}" for a in sorted(missing)) + ")")
    callers = {}
    for f in order:
        for ln in funcs[f]["lines"]:
            if re.search(r"\bjal\s+[0-9a-f]+\s+<me_boot_arm_w5>", ln):
                base = f.split(".")[0]          # GCC clones: name.constprop.0 / .isra.0 / .part.0
                callers[base] = callers.get(base, 0) + 1
    print(f"== callers of me_boot_arm_w5 (7-starts): {callers}")
    if callers != ARM_W5_CALLERS:
        bad.append(f"me_boot_arm_w5 callers {callers} != allowed {ARM_W5_CALLERS}")
    if "me_stub" in funcs:
        st = funcs["me_stub"]["lines"]
        stores = [i for i, ln in enumerate(st) if re.search(r"\bsw\s+\w+,80\(k0\)", ln)]
        sel = [i for i, ln in enumerate(st) if re.search(r"\blw\s+t3,52\(t0\)", ln)]
        if len(stores) != 1 or len(sel) != 1 or sel[0] > stores[0]:
            bad.append(f"me_stub: expected one W5 selector load and one store to 0xBC100050, got {len(sel)} / {len(stores)}")
        else:
            vals = set()
            for ln in st[sel[0]:stores[0]]:
                m = re.search(r"\b(?:li|addiu)\s+k1,(?:zero,)?(-?\d+)\s*$", ln)
                if m:
                    vals.add(int(m.group(1)))
            print(f"== me_stub: values it can store to 0xBC100050 (W5 / W5''): {sorted(vals)}")
            if vals != W5_ALLOWED:
                bad.append(f"me_stub: 0xBC100050 values {sorted(vals)} != allowed {sorted(W5_ALLOWED)}")
    if "me_stub" in funcs and "me_fault" in funcs:
        stub_end = None
        syms = subprocess.run([tool("psp-nm"), elf], capture_output=True, text=True, check=True).stdout
        for line in syms.splitlines():
            p = line.split()
            if len(p) == 3 and p[2] == "me_stub_end":
                stub_end = int(p[0], 16)
        size = (stub_end - funcs["me_stub"]["addr"] + 4) if stub_end else None
        print(f"== reset stub: {size} bytes copied (limit 512)")
        if size is None or size > 0x200:
            bad.append(f"reset stub size {size}")
    strings = subprocess.run([tool("psp-objdump"), "-s", "-j", ".rodata.sceModuleInfo", "-j", ".lib.stub",
                              "-j", ".rodata", elf], capture_output=True, text=True).stdout
    libs = sorted(set(re.findall(r"\b(sce[A-Za-z_]+|Kernel_Library|ThreadManForUser|IoFileMgrFor\w+|"
                                 r"SysMemUserForUser|LoadExecForUser|UtilsForUser|KUBridge|kubridge\w*)", strings)))
    imp = subprocess.run([tool("psp-readelf"), "-x", ".rodata.sceResident", elf], capture_output=True, text=True).stdout
    raw = subprocess.run(["strings", "-n", "6", elf], capture_output=True, text=True).stdout
    names = sorted(set(w for w in raw.split() if re.match(r"^(sce|Kernel|Thread|IoFile|SysMem|LoadExec|Utils|"
                                                          r"KUBridge|Module|Interrupt|StdioFor)\w*$", w)))
    print("== imported libraries / module strings:", ", ".join(names))
    for n in names:
        if FORBIDDEN_LIBS.search(n):
            bad.append(f"forbidden import: {n}")
    del libs, imp
    if bad:
        print("FAIL:")
        for b in bad:
            print("   ", b)
        sys.exit(1)
    print("PASS: hardware addresses only in the reviewed functions, ME eDRAM only in cmd_edram_*, 0xBD40 only in "
          "k_regs, 0xBC100050 only 6 or 7, 7-starts armed only at the 3 approved sites, k_regs reads only the listed "
          "addresses, stub < 0x200, no forbidden import")


if __name__ == "__main__":
    main()
