#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""drag 门的前置不变量断言 —— 宿主可跑，零 QEMU。

把 `tests/gui_drag_probe.py` 里那条"红/绿全靠跑 QEMU 才知道"的判据提出来，
做成可在宿主直接调用的纯函数：

    from drag_invariant import check_drag_line
    ok, why = check_drag_line("GUI:drag ax=0 ay=0 ... damage_rects=1 damage_area=768 ...")

不变量（与 gui_probe_drag 的场景常量一一对应）：
  ax/ay/bx/by = 0,0,200,100   A 不可拖（LAYER_WORK 无 drag_mode）→ 位移必须为 0
  total=5 subtree=2           A 子树两个节点
  damage_rects = 1            ★ 单一局部损伤矩形
  damage_area  = 768          ★ 768 px²（120x80 面板的标题带损伤）
  b_same=1                    B 几何未变
  result=1                    内核自判

⚠ 快照口径（2026-12-28 巡检）：本文件的 EXACT 常量是 v2.91.1 拖拽行为改动之前的
旧场景快照；现行内核场景真值以 tests/gui_drag_probe.py 的 DRAG_EXACT 为准
（A→110,100，damage_area=48216）。precheck_geom.sh 只跑 `--selftest`（历史
红/绿行自检），不打新内核日志，故暂不误报；若要对 fresh GUI:drag 日志做前置不变量
判定，先把下方 EXACT 与 gui_drag_probe.py 同步，避免两份常量再次漂移。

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
    "ax": 0, "ay": 0, "bx": 200, "by": 100,
    "measured": 0, "total": 5, "subtree": 2,
    "damage_rects": 1, "damage_area": 768, "b_same": 1,
}
AREA_CAP = 120000
KV_RE = re.compile(r"(\w+)=(-?\d+)")

RECORDED_RED = ("GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 "
                "damage_rects=0 damage_area=0 frame_us=792 budget_ok=1 b_same=1 result=1")
RECORDED_GREEN = ("GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 "
                  "damage_rects=1 damage_area=768 frame_us=4368 budget_ok=0 b_same=1 result=1")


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
