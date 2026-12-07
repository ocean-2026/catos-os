#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""judge008.py -- 判 out 指针 / 首行长度 / 首字节。

K1 `out` 不在用户堆/arena 区 [0x2000000,0x2800000]  -> 3 号实参传错
K2 `len>0` 但 `out0==0`                             -> 调用了但没落到缓冲区
K3 `len>0` 且 `o==0`                                -> 指针写回丢失
三条都不成立 -> 推翻（继续下一层）
退出码：0 有命中 / 1 全不成立 / 2 NOT RUN
"""
import argparse
import os
import re
import sys

E_RE = re.compile(r"E out=(\d+) o=(\d+) out0=(\d+) len=(\d+)")
LO, HI = 0x2000000, 0x2800000


def grab(path):
    if not os.path.exists(path):
        return None
    m = E_RE.search(open(path, errors="replace").read())
    return tuple(int(x) for x in m.groups()) if m else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True)
    a = ap.parse_args()
    s1 = grab(os.path.join(a.run, "s1_cc.txt"))
    s2 = grab(os.path.join(a.run, "s2_t1_noinclude.txt"))
    print("stage1(cc.ce): %s" % (s1,))
    print("stage2(CC2)  : %s" % (s2,))
    if s1 is None or s2 is None:
        print("NOT RUN: 探针行缺失")
        return 2
    out2, o2, out0_2, len2 = s2
    hits = []
    if not (LO <= out2 <= HI):
        hits.append("K1 out 越界：CC2 out=%d 不在 [%d,%d]（stage1 out=%d）" % (out2, LO, HI, s1[0]))
    if len2 > 0 and out0_2 == 0:
        hits.append("K2 首字节仍为 0：len=%d 但 out0=0" % len2)
    if len2 > 0 and o2 == 0:
        hits.append("K3 指针写回丢失：len=%d 但 o=0" % len2)
    if hits:
        for h in hits:
            print("HIT " + h)
        return 0
    print("RESULT: 三条都不成立 —— 推翻（out 正常、首字节已写、o 已增）")
    return 1


if __name__ == "__main__":
    sys.exit(main())
