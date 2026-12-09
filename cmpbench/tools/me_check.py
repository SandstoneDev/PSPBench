#!/usr/bin/env python3
"""CMPBENCH (from MEBENCH): check that the code the Media Engine runs calls nothing it must not.

Adapted from an earlier ME check of the author's. Disassembles me_work.o (psp-objdump -dr), follows the
JAL relocations from the roots and FAILS on:
  - a call that leaves the object (libc, syscall stubs), except pure libgcc arithmetic helpers;
  - an indirect jump/call (jr/jalr through a register other than $ra): jump tables or function pointers;
  - a SYSCALL / BREAK instruction (GCC's divide-by-zero `break 7` is counted, not failed);
  - any data/rodata/bss section in the object (ME code must not use global data).
  CMPBENCH build 4 adds: --full-word-stores FUNC (repeatable) FAILS if FUNC contains a partial store (sb, sh, swl,
  swr): on a PSP-3008 the ME took a data bus error at the first swl of its LZ4 output (builds 2-3), so the ME's
  decoder must store whole aligned words only.
  python3 tools/me_check.py me_work.o --root me_main --full-word-stores cmd_decode
"""
import os
import re
import shutil
import subprocess
import sys

LIBGCC = {"__udivdi3", "__divdi3", "__umoddi3", "__moddi3", "__muldi3", "__ashldi3", "__lshrdi3", "__ashrdi3",
          "__udivmoddi4", "__clzsi2", "__ctzsi2", "__mulsi3"}


def tool(name):
    for c in (name, os.path.expanduser("~/pspdev/bin/" + name)):
        if shutil.which(c) or os.path.exists(c):
            return c
    sys.exit(name + " not found")


def parse(path):
    out = subprocess.run([tool("psp-objdump"), "-dr", path], capture_output=True, text=True, check=True).stdout
    funcs, cur, last_target = {}, None, None
    for line in out.splitlines():
        m = re.match(r"^[0-9a-f]+ <([^>]+)>:", line)
        if m:
            cur = m.group(1)
            funcs[cur] = {"calls": set(), "indirect": [], "sys": [], "div0": 0}
            continue
        if cur is None:
            continue
        m = re.search(r"R_MIPS_26\s+(\S+)", line)
        if m:
            sym = re.sub(r"\+0x[0-9a-f]+$", "", m.group(1))
            if sym.startswith(".text."):
                sym = sym[len(".text."):]
            elif sym.startswith("."):
                sym = last_target or sym
            funcs[cur]["calls"].add(sym)
            continue
        m = re.match(r"^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(\S+)\s*(.*)$", line)
        if not m:
            continue
        op, args = m.group(1), m.group(2)
        t = re.search(r"<([^>+]+)(\+0x[0-9a-f]+)?>", args)
        last_target = t.group(1) if op in ("jal", "j") and t else None
        if op == "jalr" or (op == "jr" and args.strip() not in ("ra", "$ra")):
            funcs[cur]["indirect"].append(line.strip())
        if op == "break" and args.strip() == "0x7":
            funcs[cur]["div0"] += 1
        elif op in ("syscall", "break"):
            funcs[cur]["sys"].append(line.strip())
    return funcs


def data_sections(path):
    out = subprocess.run([tool("psp-objdump"), "-h", path], capture_output=True, text=True, check=True).stdout
    bad = []
    for line in out.splitlines():
        m = re.match(r"^\s*\d+\s+(\S+)\s+([0-9a-f]+)", line)
        if m and int(m.group(2), 16) and re.match(r"^\.(data|rodata|bss|sdata|sbss)", m.group(1)):
            bad.append(f"{m.group(1)} ({int(m.group(2), 16)} bytes)")
    return bad


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    obj = sys.argv[1]
    funcs = parse(obj)
    roots = [a for i, a in enumerate(sys.argv) if i > 1 and sys.argv[i - 1] == "--root"] or ["me_main"]
    for r in roots:
        if r not in funcs:
            sys.exit(f"FAIL: {r} not in {obj}")
    seen, todo, bad, ext, div0 = set(), list(roots), [], set(), 0
    while todo:
        f = todo.pop()
        if f in seen:
            continue
        seen.add(f)
        info = funcs[f]
        for c in sorted(info["calls"]):
            if c in funcs:
                todo.append(c)
            elif c in LIBGCC:
                ext.add(c)
            else:
                bad.append(f"{f} calls {c} (outside the ME object)")
        bad += [f"{f}: indirect {ins}" for ins in info["indirect"]]
        bad += [f"{f}: {ins}" for ins in info["sys"]]
        div0 += info["div0"]
    bad += [f"data section in the ME object: {d}" for d in data_sections(obj)]
    full_word = [a for i, a in enumerate(sys.argv) if i > 1 and sys.argv[i - 1] == "--full-word-stores"]
    if full_word:
        dis = subprocess.run([tool("psp-objdump"), "-d", obj], capture_output=True, text=True, check=True).stdout
        cur = None
        found = {f: 0 for f in full_word}
        for line in dis.splitlines():
            m = re.match(r"^[0-9a-f]+ <([^>]+)>:", line)
            if m:
                cur = m.group(1).split(".")[0]
                continue
            if cur in found and re.search(r"\t(sb|sh|swl|swr)\t", line):
                found[cur] += 1
                bad.append(f"{cur}: partial store {line.strip()}")
        missing = [f for f in full_word if not re.search(r"^[0-9a-f]+ <" + re.escape(f) + r"[.>]", dis, re.M)]
        bad += [f"--full-word-stores: function {f} not found" for f in missing]
        print(f"partial stores (sb/sh/swl/swr) in {', '.join(full_word)}: {sum(found.values())}")
    print(f"ME code reachable from {', '.join(roots)}: {len(seen)} functions: {', '.join(sorted(seen))}")
    print(f"libgcc helpers called: {', '.join(sorted(ext)) or 'none'}")
    print(f"divide-by-zero traps (break 7): {div0}")
    if bad:
        print("FAIL:")
        for b in bad:
            print("   ", b)
        sys.exit(1)
    print("PASS: no call out of the object, no indirect jump, no syscall/break, no global data")


if __name__ == "__main__":
    main()
