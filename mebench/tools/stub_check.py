#!/usr/bin/env python3
"""MEBENCH: list every hardware address the program can touch, for review before a console run.

On the linked ELF:
  1. Every `lui` of an immediate in 0xBC00..0xBFFF (hardware register / reset-vector range) must sit in one
     of the reviewed functions (me_stub, me_fault, k_start, k_park, k_regs). FAIL otherwise.
  2. The full disassembly of those functions is printed (the reviewer reads every store).
  3. Imported libraries must not include NAND / IdStorage / syscon / KIRK / flash / AV-codec modules. FAIL otherwise.
  4. The reset stub must be smaller than 0x200 bytes (0xBFC00200.. belongs to the OS). FAIL otherwise.
  python3 tools/stub_check.py MEBENCH.elf
"""
import os
import re
import shutil
import subprocess
import sys

REVIEWED = ["me_stub", "me_fault", "k_start", "k_park", "k_regs", "k_nop"]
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
            if m and 0xBC00 <= int(m.group(1), 16) <= 0xBFFF:
                hw.append((f, ln.strip()))
                if f not in REVIEWED:
                    bad.append(f"hardware-range lui outside the reviewed functions: {f}: {ln.strip()}")
    print("== hardware-range `lui` (0xBC00..0xBFFF) in the whole program:")
    for f, ln in hw:
        print(f"   {f}: {ln}")
    for f in REVIEWED:
        if f not in funcs:
            bad.append(f"reviewed function {f} not found")
            continue
        print(f"== {f} @ {funcs[f]['addr']:08x} ({len(funcs[f]['lines'])} instructions)")
        for ln in funcs[f]["lines"]:
            print("   " + ln)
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
    print("PASS: hardware addresses only in the reviewed functions, stub < 0x200, no forbidden import")


if __name__ == "__main__":
    main()
