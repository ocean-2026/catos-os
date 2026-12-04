#!/usr/bin/env python3
"""fatcache_layout_probe.py -- T-2026-12-04-01 regression guardrail.

Asserts the FAT #1 cache (`fat_cache`, 4 MiB) and its dirty-sector map
(`fat_jsec`) sit below the ring3 arena floor 0x02000000 in the linked PE.

Both are read/written on the FAT syscall path while the kernel still runs
on the caller task's CR3 (same failure class as T-09: a task-mapped slot
can shadow the supervisor mirror frame and silently corrupt the cache
instead of raising #PF).  `fat.o` is linked right after `paging.o` so the
4 MiB cache stays below the floor; this probe fails the build if the linker
drifts either symbol back into the arena window.

Usage:
  python tests/fatcache_layout_probe.py [kernel.pe]
"""
import os
import subprocess
import sys

ARENA_LO = 0x02000000
WATCH = ("fat_cache", "fat_jsec")

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PE = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
    ROOT, "kernel_v25", "build", "kernel.pe")


def parse_symbols(pe):
    out = subprocess.run(["nm", "-S", "--size-sort", pe],
                         capture_output=True, text=True, check=True).stdout
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) < 3:
            continue
        try:
            addr = int(parts[0], 16)
        except ValueError:
            continue
        size = 0
        if len(parts) >= 4:
            try:
                size = int(parts[1], 16)
            except ValueError:
                size = 0
            name = parts[3].lstrip("_")
        else:
            name = parts[2].lstrip("_")
        syms[name] = (addr, size)
    return syms


def main():
    if not os.path.isfile(PE):
        print("FAIL kernel.pe not found: %s" % PE)
        return 2

    syms = parse_symbols(PE)
    fails = []
    for name in WATCH:
        if name not in syms:
            print("FAIL %s: symbol missing in %s" % (name, PE))
            fails.append(name)
            continue
        addr, size = syms[name]
        end = addr + size
        ok = end < ARENA_LO
        print("%-4s %-12s 0x%08x..0x%08x (size 0x%x) floor 0x%08x"
              % ("PASS" if ok else "FAIL", name, addr, end, size, ARENA_LO))
        if not ok:
            fails.append(name)

    if fails:
        print("RESULT = FAIL: %d fat static(s) reach the arena floor" % len(fails))
        return 1
    print("RESULT = GREEN: fat_cache / fat_jsec below the arena floor.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
