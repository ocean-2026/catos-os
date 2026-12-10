#!/usr/bin/env python3
"""judge011.py -- pp_putc 首次调用时看到的 out/o/*o/c/cap。D1 out==0；D2 *o!=0；D3 cap!=139264。"""
import argparse, os, re, sys
RE = re.compile(r"R out=(\d+) o=(\d+) v=(\d+) c=(\d+) cap=(\d+)")
def grab(p):
    if not os.path.exists(p): return None
    m = RE.search(open(p, errors="replace").read())
    return tuple(int(x) for x in m.groups()) if m else None
ap = argparse.ArgumentParser(); ap.add_argument("--run", required=True)
a = ap.parse_args()
s1 = grab(os.path.join(a.run, "s1_cc.txt")); s2 = grab(os.path.join(a.run, "s2_t1_noinclude.txt"))
print("stage1 R:", s1); print("stage2 R:", s2)
if s2 is None:
    print("NOT RUN: stage2 无 R 行（pp_putc 在 CC2 里一次都没进？）"); sys.exit(2)
out2, o2, v2, c2, cap2 = s2
hits = []
if out2 == 0: hits.append("D1 pp_putc 收到 out=0（空指针）")
if v2 != 0: hits.append("D2 *o==%d（非 0）" % v2)
if cap2 != 139264: hits.append("D3 cap=%d（非 139264）" % cap2)
for h in hits: print("HIT " + h)
if hits: sys.exit(0)
print("RESULT: 三条全不成立（putc 收到的 out/o/*o/c/cap 全正常，而 008 仍观测到 out0=0）→ 怀疑 store 目标/回读口径")
sys.exit(1)
