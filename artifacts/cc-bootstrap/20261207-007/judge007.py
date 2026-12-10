#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""judge007.py -- 判 007 探针的三条假设（H1 cap 丢失 / H2 指针异常 / H3 *o 垃圾）。

只读客人屏幕，不做任何推测；三条都不成立就明写"不成立"。
退出码：0 = 有假设成立（G5 根因确认） / 1 = 全部不成立（假设推翻） / 2 = NOT RUN
"""
import argparse
import os
import re
import sys

D_RE = re.compile(r"D &o=(\d+) \*o=(\d+) cap=(\d+) ocap=(\d+)")
LO, HI = 0x2000000, 0x2400000   # CE 镜像装载区（含数据段）


def grab(path):
    if not os.path.exists(path):
        return None
    m = D_RE.search(open(path, errors="replace").read())
    if not m:
        return None
    return tuple(int(x) for x in m.groups())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True, help="cc2_probe_small.py 的输出目录")
    a = ap.parse_args()

    s1 = grab(os.path.join(a.run, "s1_cc.txt"))
    s2 = grab(os.path.join(a.run, "s2_t1_noinclude.txt"))
    print("stage1(cc.ce): %s" % (s1,))
    print("stage2(CC2)  : %s" % (s2,))
    if s1 is None or s2 is None:
        print("NOT RUN: 探针行缺失（打点没生效 / 该阶段没跑到预处理）")
        return 2

    p1, o1, c1, oc1 = s1
    p2, o2, c2, oc2 = s2
    hits = []
    if c2 == 0:
        hits.append("H1 cap 丢失：CC2 侧 cap=0（stage1 cap=%d）" % c1)
    if not (LO <= p2 <= HI):
        hits.append("H2 指针异常：CC2 侧 &o=%d 不在 CE 镜像区 [%d,%d]" % (p2, LO, HI))
    if o2 != 0:
        hits.append("H3 *o 读到垃圾：CC2 侧 *o=%d（调用前必为 0）" % o2)

    if hits:
        for h in hits:
            print("HIT " + h)
        print("RESULT: 假设成立（G5 根因在 pp_putc 的入参）")
        return 0
    print("RESULT: 三条都不成立 —— 假设推翻，pp_putc 入参正常，需换下一层（写循环内部）")
    return 1


if __name__ == "__main__":
    sys.exit(main())
