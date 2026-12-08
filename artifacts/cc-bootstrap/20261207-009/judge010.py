#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""judge010.py -- 判 pp_expand_line 循环首迭代与宏查表（Q 行）。

C1 无 Q 行            -> 未判定（补丁没进去/没跑到 main）
C2 len=0              -> 循环一次没进（入口条件 i<len 或 len 在体内为 0）
C3 i=0 len>0 但 c 或 id 错位 -> 体内取值错误
C4 nm(g_nmac) 异常大/负 -> 宏表计数被污染（下一步查 g_nmac 初始化）
C5 m != 0             -> 未定义标识符被 pp_mac_find 命中（伪条目 -> g_err+continue -> 整段静默丢弃）
退出码 0 命中 / 1 全否 / 2 NOT RUN
"""
import argparse, os, re, sys

RE = re.compile(r"Q i=(\d+) len=(\d+) c=(\d+) id=(\d+) nl=(\d+) nm=(-?\d+) m=(-?\d+)")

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
    print("stage1 Q:", s1)
    print("stage2 Q:", s2)
    if s2 is None:
        print("NOT RUN: stage2 无 Q 行")
        return 2
    i2, len2, c2, id2, nl2, nm2, m2 = s2
    hits = []
    if len2 == 0:
        hits.append("C2 循环未进：len=0（stage1 len=%s）" % (s1[1] if s1 else "?"))
    if len2 > 0 and (i2 != 0 or c2 != 105 or id2 != 1):
        hits.append("C3 体内取值错位：i=%d c=%d id=%d（期望 0/105/1）" % (i2, c2, id2))
    if nm2 > 64 or nm2 < 0:
        hits.append("C4 宏表计数异常：g_nmac=%d（正常 0..64）" % nm2)
    if m2 != 0:
        hits.append("C5 pp_mac_find 命中伪条目：m=0x%x nl=%d g_nmac=%d" % (m2 & 0xFFFFFFFF, nl2, nm2))
    if hits:
        for h in hits:
            print("HIT " + h)
        return 0
    print("RESULT: 四条全不成立（进了循环、取值正确、宏表 0 或无伪命中）→ 回到 pp_putc 调用点传参")
    return 1

if __name__ == "__main__":
    sys.exit(main())
