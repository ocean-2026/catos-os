#!/usr/bin/env python3
"""T-2026-12-04-02: verify the two-pass symbol-table fixed point.

The BSOD nearest-symbol lookup reads the `g_symtab` array embedded in
bsod.o.  That array is generated from a linked PE; a single pass embeds
addresses from a provisional PE whose bsod .rodata is empty, which shifts
every later symbol.  The build therefore does two passes (L1 with the v1
full-size table, L2 with the v2 table regenerated from L1).  This checker
proves the fixed point held:

  --convergence L1.pe L2.pe
      Every nm symbol (name -> sorted address multiset) must be identical
      between the intermediate L1 PE and the final L2 PE.  v1 and v2 have
      the same entry count, so the section layout must not move.  Duplicate
      names (e.g. `_slots` x3) are compared as address lists, never as a
      dict key that would collapse the copies.

  --inc final.pe symtab.inc
      Every address recorded in symtab.inc must resolve to a symbol of the
      same name in the final PE (multiset membership).  Mismatch count must
      be 0.

Exit 0 = all checks pass; 1 = mismatch.
"""
import os
import re
import subprocess
import sys

NM = os.environ.get("NM", "nm")


def nm_multiset(pe):
    """name -> sorted list of addresses (leading underscore stripped)."""
    out = subprocess.run([NM, pe], capture_output=True, text=True,
                         check=True).stdout
    ms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) != 3:
            continue
        addr, _typ, name = parts
        if not all(ch in "0123456789abcdefABCDEF" for ch in addr):
            continue
        name = name[1:] if name.startswith("_") else name
        ms.setdefault(name, []).append(int(addr, 16))
    for addrs in ms.values():
        addrs.sort()
    return ms


def check_convergence(l1, l2):
    a = nm_multiset(l1)
    b = nm_multiset(l2)
    bad = []
    for name in sorted(set(a) | set(b)):
        if a.get(name) != b.get(name):
            bad.append((name, a.get(name), b.get(name)))
    if bad:
        print("[fixedpoint] CONVERGENCE FAIL: %d symbol(s) differ between "
              "L1 and L2" % len(bad))
        for name, x, y in bad[:10]:
            print("  `%s` L1=%s L2=%s" % (name, x, y))
        return 1
    print("[fixedpoint] convergence OK: %d symbols, L1 == L2 addresses"
          % len(a))
    return 0


def check_inc(final_pe, inc_path):
    final = nm_multiset(final_pe)
    text = open(inc_path, encoding="utf-8").read()
    entries = re.findall(r'\{ 0x([0-9a-fA-F]+)u, "([^"]+)" \}', text)
    bad = []
    for addr, name in entries:
        if int(addr, 16) not in final.get(name, []):
            bad.append((name, addr))
    if bad:
        print("[fixedpoint] SYMTAB FAIL: %d/%d entries do not match the "
              "final PE" % (len(bad), len(entries)))
        for name, addr in bad[:10]:
            print("  %s 0x%s" % (name, addr))
        return 1
    print("[fixedpoint] symtab OK: %d entries all resolve in final PE"
          % len(entries))
    return 0


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "--convergence":
        rc = check_convergence(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == "--inc":
        rc = check_inc(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        return 2
    return rc


if __name__ == "__main__":
    sys.exit(main())
