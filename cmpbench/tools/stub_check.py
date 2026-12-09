#!/usr/bin/env python3
"""CMPBENCH: list every hardware address the program can touch, for review before a console run.
(Reduced from MEBENCH's tools/stub_check.py: CMPBENCH has only MEBENCH's phase-1 writes.)

On the linked ELF:
  1. Every `lui` of an immediate in 0xBC00..0xBFFF (hardware registers / ME reset vector) whose register is then
     used as an ADDRESS (the base of a load, store or cache op, directly or after addiu/ori/addu) must sit in one
     of the reviewed functions (me_stub, me_fault, k_start, k_park, k_regs). FAIL otherwise. (zstd's hash
     multipliers, e.g. lui 0xbf9b feeding a mult, are constants: listed, not failed.)
  2. The full disassembly of those functions is printed (the reviewer reads every store).
  3. No `lui` of 0xA000..0xA0FF (the ME's uncached view of its eDRAM) and none of 0xBD40 (GE eDRAM registers)
     anywhere: CMPBENCH touches neither. FAIL otherwise.
  4. me_stub stores to 0xBC100050 exactly once, and the only value it can store there is 6. FAIL otherwise.
  5. The reset stub is smaller than 0x200 bytes. FAIL otherwise.
  6. k_regs only LOADS, and only from the listed clock / reset registers. FAIL otherwise.
  7. No forbidden import (NAND, IdStorage, syscon, KIRK, flash, AV codecs, kernel I/O). FAIL otherwise.
  python3 tools/stub_check.py CMPBENCH.elf
"""
import os
import re
import shutil
import subprocess
import sys

REVIEWED = ["me_stub", "me_fault", "k_start", "k_park", "k_regs", "k_prot", "cmd_protread"]
K_REGS_READS = {0xBC1000FC, 0xBC100068, 0xBC200000, 0xBC200004, 0xBC200008, 0xBC10004C}
# build 6, R5 (owner-approved, READS ONLY): k_prot (main CPU) and cmd_protread (ME) load 0xBC000000..0xBC000044
PROT_READS = set(range(0xBC000000, 0xBC000048, 4))
FORBIDDEN_LIBS = re.compile(r"sceNand|sceIdStorage|sceSyscon|sceKirk|sceUtility_?AvModule|sceAudiocodec|"
                            r"sceAtrac|sceMpeg|sceVideocodec|sceSas|sceMeCore|sceMeWrapper|sceMeCodecWrapper|"
                            r"flash|lflash|IoFileMgrForKernel", re.I)


def tool(name):
    for c in (name, os.path.expanduser("~/pspdev/bin/" + name)):
        if shutil.which(c) or os.path.exists(c):
            return c
    sys.exit(name + " not found")


def k_regs_reads(lines, allowed=K_REGS_READS, who="k_regs"):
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
                    bad.append(f"{who}: STORE to {a:08x}: {ln.strip()}")
                else:
                    reads.add(a)
                    if a not in allowed:
                        bad.append(f"{who}: read of {a:08x} not in the approved list: {ln.strip()}")
            elif op.startswith("s") and rs != "a0":
                bad.append(f"{who}: store through {rs} (not the result pointer a0): {ln.strip()}")
            if op.startswith("l"):
                base.pop(rt, None)
            continue
        m = re.match(r"^\s*[0-9a-f]+:\s+[0-9a-f]+\s+\w+\s+(\w+),", ln)
        if m and m.group(1) in base:
            base.pop(m.group(1))
    return reads, bad


MEM_OP = re.compile(r"\b(lw|lh|lhu|lb|lbu|lwl|lwr|sw|sh|sb|swl|swr|ll|sc|lwc1|swc1|lv\.\w|sv\.\w|cache)\s+[^,]+,(-?(?:0x)?[0-9a-f]*)\((\w+)\)")
DEST = re.compile(r"^\s*[0-9a-f]+:\s+[0-9a-f]+\s+(\S+)\s+(\w+)(?:,(\w+))?")


def used_as_address(lines, i, reg):
    """Follow `reg` (just loaded by a lui at lines[i]) for up to 16 instructions: True if it (or a register
    derived from it by addiu/ori/addu/or) is the base of a memory or cache operation."""
    tainted = {reg}
    for ln in lines[i + 1:i + 17]:
        m = MEM_OP.search(ln)
        if m and m.group(3) in tainted:
            return True
        d = DEST.match(ln)
        if not d:
            continue
        op, dst, src = d.group(1), d.group(2), d.group(3)
        if op in ("addiu", "ori", "addu", "or", "move") and src in tainted:
            tainted.add(dst)
        elif dst in tainted and not op.startswith(("s", "b", "j", "cache", "mult", "div", "mt")):
            tainted.discard(dst)
        if not tainted:
            return False
    return False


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
    bad, hw, consts = [], [], []
    for f in order:
        lines = funcs[f]["lines"]
        for i, ln in enumerate(lines):
            m = re.search(r"\blui\s+(\w+),\s*0x([0-9a-f]+)", ln)
            if not m:
                continue
            v = int(m.group(2), 16)
            if 0xBC00 <= v <= 0xBFFF and f not in REVIEWED and not used_as_address(lines, i, m.group(1)):
                consts.append((f, ln.strip()))
                continue
            if 0xBC00 <= v <= 0xBFFF:
                hw.append((f, ln.strip()))
                if f not in REVIEWED:
                    bad.append(f"hardware-range lui outside the reviewed functions: {f}: {ln.strip()}")
                if v == 0xBD40:
                    bad.append(f"GE eDRAM register lui (0xBD40): {f}: {ln.strip()}")
            if 0xA000 <= v <= 0xA0FF:
                bad.append(f"ME eDRAM (kseg1 0xA0xx) lui: {f}: {ln.strip()}")
    print(f"== hardware-range `lui` used only as constants (not addresses), outside the reviewed functions: {len(consts)}")
    for f, ln in consts:
        print(f"   const {f}: {ln}")
    print("== hardware-range `lui` (0xBC00..0xBFFF) used as addresses:")
    for f, ln in hw:
        print(f"   {f}: {ln}")
    for f in REVIEWED:
        if f not in funcs:
            bad.append(f"reviewed function {f} not found")
            continue
        print(f"== {f} @ {funcs[f]['addr']:08x} ({len(funcs[f]['lines'])} instructions)")
        for ln in funcs[f]["lines"]:
            print("   " + ln)
    if "k_regs" in funcs:
        reads, kb = k_regs_reads(funcs["k_regs"]["lines"])
        print("== k_regs hardware reads: " + " ".join(f"{a:08x}" for a in sorted(reads)))
        bad += kb
    for f in ("k_prot", "cmd_protread"):                 # build 6, R5: loads only, only 0xBC000000..44, all 18
        if f in funcs:
            reads, kb = k_regs_reads(funcs[f]["lines"], PROT_READS, f)
            print(f"== {f} hardware reads ({len(reads)}): " + " ".join(f"{a:08x}" for a in sorted(reads)))
            bad += kb
            if reads != PROT_READS:
                bad.append(f"{f}: reads {len(reads)} of the 18 protection words (expected exactly 0xBC000000..44)")
    if "me_stub" in funcs:
        st = funcs["me_stub"]["lines"]
        stores = [i for i, ln in enumerate(st) if re.search(r"\bsw\s+\w+,80\(k0\)", ln)]
        if len(stores) != 1:
            bad.append(f"me_stub: {len(stores)} stores to 0xBC100050 (expected 1)")
        else:
            vals = set()
            for ln in st[:stores[0]]:
                m = re.search(r"\b(?:li|addiu)\s+k1,(?:zero,)?(-?\d+)\s*$", ln)
                if m:
                    vals.add(int(m.group(1)))
            print(f"== me_stub: values it can store to 0xBC100050: {sorted(vals)}")
            if vals != {6}:
                bad.append(f"me_stub: 0xBC100050 values {sorted(vals)} != {{6}}")
    syms = subprocess.run([tool("psp-nm"), elf], capture_output=True, text=True, check=True).stdout
    stub_end = None
    for line in syms.splitlines():
        p = line.split()
        if len(p) == 3 and p[2] == "me_stub_end":
            stub_end = int(p[0], 16)
    size = (stub_end - funcs["me_stub"]["addr"] + 4) if stub_end and "me_stub" in funcs else None
    print(f"== reset stub: {size} bytes copied (limit 512)")
    if size is None or size > 0x200:
        bad.append(f"reset stub size {size}")
    raw = subprocess.run(["strings", "-n", "6", elf], capture_output=True, text=True).stdout
    names = sorted(set(w for w in raw.split() if re.match(r"^(sce|Kernel|Thread|IoFile|SysMem|LoadExec|Utils|"
                                                          r"KUBridge|SystemCtrl|Module|Interrupt|StdioFor)\w*$", w)))
    print("== imported libraries / module strings:", ", ".join(names))
    for n in names:
        if FORBIDDEN_LIBS.search(n):
            bad.append(f"forbidden import: {n}")
    if bad:
        print("FAIL:")
        for b in bad:
            print("   ", b)
        sys.exit(1)
    print("PASS: hardware addresses only in the reviewed functions, no ME/GE eDRAM, 0xBC100050 only 6, "
          "k_regs reads only the listed addresses, k_prot / cmd_protread only LOAD 0xBC000000..44, stub < 0x200, "
          "no forbidden import")


if __name__ == "__main__":
    main()
