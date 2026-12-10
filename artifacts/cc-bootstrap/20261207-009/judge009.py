#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""judge009.py -- 判 pp_expand_line 首调用收到的实参（out/len/*o/cap）。

M1 cap<=0        -> 实参传递错（0x10/0x14/0x18 槽位）-> 入口守卫恒真、putc 全静默早退
M2 out != 35822120（stage1 基准） -> 写到了别的缓冲
M3 *o != 0      -> 进来时指针已被改写
三条全不成立    -> 推翻 cap 假设，转查 pp_expand_line 内部循环/守卫
退出码 0 命中 / 1 全否 / 2 NOT RUN
"""
import argparse, os, re, sys

RE = re.compile(r"P a=(\d+) b=(\d+) c=(\d+) d=(-?\d+)")

def grab(p):
    if not os.path.exists(p):
        return None
    m = RE.search(open(p, errors="replace").read())
    return tuple(int(x) for x in m.groups()) if m else None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True)
    a = ap.parse_args()
    s1 = grab(os.path.join(a.run, "s1_cc.txt"))
    s2 = grab(os.path.join(a.run, "s2_t1_noinclude.txt"))
    print("stage1: out=%s len=%s *o=%s cap=%s" % s1 if s1 else "stage1: 缺失")
    print("stage2: out=%s len=%s *o=%s cap=%s" % s2 if s2 else "stage2: 缺失")
    if s1 is None or s2 is None:
        print("NOT RUN: P 行缺失（stage1 未打印=补丁没编进去；stage2 未打印=未进 pp_expand_line）")
        return 2
    out2, len2, o2, cap2 = s2
    hits = []
    if cap2 <= 0:
        hits.append("M1 cap<=0：CC2 侧 cap=%d（stage1=%d）→ 实参传递错" % (cap2, s1[3]))
    if out2 != s1[0]:
        hits.append("M2 out 变了：CC2 out=%d vs stage1 %d" % (out2, s1[0]))
    if o2 != 0:
        hits.append("M3 *o!=0：CC2 *o=%d" % o2)
    if hits:
        for h in hits:
            print("HIT " + h)
        return 0
    print("RESULT: 三条全不成立（out/len/cap 都正常）→ 推翻 cap 假设，转查 pp_expand_line 内部")
    return 1

if __name__ == "__main__":
    sys.exit(main())
