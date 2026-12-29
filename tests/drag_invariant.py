#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""drag 门的前置不变量断言 —— 宿主可跑，零 QEMU。

把 `tests/gui_drag_probe.py` 里那条"红/绿全靠跑 QEMU 才知道"的判据提出来，
做成可在宿主直接调用的纯函数：

    from drag_invariant import check_drag_line
    ok, why = check_drag_line("GUI:drag ax=0 ay=0 ... damage_rects=1 damage_area=768 ...")

不变量（与 gui_probe_drag / gui_drag_probe.py DRAG_EXACT 一一对应；单一真值源）：
  ax/ay/bx/by = 110,100,200,100  A 显式 DRAG_TITLE，拖到 (110,100)，B 固定不动
  total=5 subtree=2              A 子树两个节点
  measured=2                     脏标节点不超子树（结构判据：measured <= subtree+1）
  damage_rects = 1               ★ 单一局部损伤矩形
  damage_area  = 48216           ★ 旧A∪新A = 120*80*2+pad px²（上限 120000）
  b_same=1                       B 几何未变
  result=1                       内核自判

⚠ 同步口径：下方 EXACT 必须与 tests/gui_drag_probe.py 的 DRAG_EXACT 保持一致；
若内核拖拽场景几何调整，两处一起改（host 不变量只做前置纯函数复核，QEMU 探针
承担最终像素/面积门禁）。

用法：
  python3 tests/drag_invariant.py --line "GUI:drag ..."     # 单行判定
  python3 tests/drag_invariant.py --selftest                # 用历史红/绿两行自检
  python3 tests/drag_invariant.py --file artifacts/.../drag.log   # 扫文件里的所有行
"""
import argparse
import os
import re
import sys

EXACT = {
    "ax": 110, "ay": 100, "bx": 200, "by": 100,
    "measured": 2, "total": 5, "subtree": 2,
    "damage_rects": 1, "damage_area": 48216, "b_same": 1,
}
AREA_CAP = 120000
KV_RE = re.compile(r"(\w+)=(-?\d+)")

RECORDED_RED = ("GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 "
                "damage_rects=0 damage_area=0 frame_us=792 budget_ok=1 b_same=1 result=1")
RECORDED_GREEN = ("GUI:drag ax=110 ay=100 bx=200 by=100 measured=2 total=5 subtree=2 "
                  "damage_rects=1 damage_area=48216 frame_us=4368 budget_ok=0 b_same=1 result=1")


def parse(line):
    return {k: int(v) for k, v in KV_RE.findall(line)}


def check_drag_line(line):
    """返回 (ok, problems:list[str])。frame_us/budget_ok 只报告不判定。"""
    f = parse(line)
    bad = []
    if "damage_rects" not in f:
        return False, ["不是 GUI:drag 行（缺少 damage_rects）"]
    for k, want in EXACT.items():
        if f.get(k) != want:
            bad.append("%s=%s(want %s)" % (k, f.get(k), want))
    if f.get("result") != 1:
        bad.append("result=%s(want 1)" % f.get("result"))
    if f.get("measured") is not None and f.get("subtree") is not None:
        if f["measured"] > f["subtree"] + 1:
            bad.append("measured=%d > subtree+1=%d" % (f["measured"], f["subtree"] + 1))
    if f.get("damage_area") is not None and f["damage_area"] > AREA_CAP:
        bad.append("damage_area=%d > cap %d" % (f["damage_area"], AREA_CAP))
    return (not bad), bad


def selftest():
    ok_r, why_r = check_drag_line(RECORDED_RED)
    ok_g, why_g = check_drag_line(RECORDED_GREEN)
    print("RED   line -> %s %s" % ("被判红 OK" if not ok_r else "！！误判为绿", why_r))
    print("GREEN line -> %s %s" % ("被判绿 OK" if ok_g else "！！误判为红", why_g))
    return (not ok_r) and ok_g


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--line")
    ap.add_argument("--file")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    ok = True
    if a.selftest:
        ok = selftest() and ok
    lines = []
    if a.line:
        lines.append(a.line)
    if a.file:
        with open(a.file, encoding="utf-8", errors="replace") as f:
            lines += [l.strip() for l in f if "GUI:drag" in l]
    for l in lines:
        good, why = check_drag_line(l)
        print("%s %s" % ("PASS" if good else "FAIL", l[:120]))
        for w in why:
            print("   - " + w)
        ok = ok and good
    if not lines and not a.selftest:
        print("nothing to check (use --line/--file/--selftest)")
        return 2
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
