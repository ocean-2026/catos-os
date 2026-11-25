#!/usr/bin/env python3
"""
check_spec.py -- 块树规格机器校验。

用法:
    python3 check_spec.py specs/*.json          # 全部通过 -> RC=0
    python3 check_spec.py tests/bad-*.json      # 任一违规 -> RC≠0

校验项（任一不满足即 RC≠0）:
  G1  网格对齐: rect x/y/w/h 落在 4pt 网格（8pt 主网格半档，G2 §4.1）；
      padding/gap ∈ {0,2,4,8,12,16,24}；font scale ∈ {1,2}。
  R1  贴边侧角半径必须为 0（§14.1，量化后坐标精确相等，容差 0）。
  S1  贴边侧不得有描边（§14.3：共享边只画 1px 分隔线，各自贴边侧描边省略）。
  S2  贴边侧不得投影（§14.3：阴影只出现在自由边外侧）。
  B1  子块不得超出父内容矩形（含 padding 扣除，容差 0）。
  T1  文本必须能在自身内容矩形内放下（8×16 位图度量，§3 / G2 §6）。
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import core  # noqa: E402


class Report:
    def __init__(self):
        self.violations = []
        self.passed = 0

    def check(self, ok, node, code, msg):
        if ok:
            self.passed += 1
        else:
            self.violations.append((node["id"], node["kind"], code, msg))


def validate_node(node, parent, rep, spec):
    x, y, w, h = node["rect"]
    pt, pr, pb, pl = node["pad"]
    screen = spec["meta"]["screen"]
    sw, sh = int(screen["w"]), int(screen["h"])

    # G1: 网格对齐（主网格 8pt，允许 4px 半档；禁止 3/5/6/7 零散值，G2 §4.1）
    rep.check(x % 4 == 0, node, "G1", f"x={x} 不在 4pt 网格线上（8pt 主网格的半档）")
    rep.check(y % 4 == 0, node, "G1", f"y={y} 不在 4pt 网格线上（8pt 主网格的半档）")
    rep.check(w % 4 == 0 and w > 0, node, "G1", f"w={w} 不是 4 的倍数")
    rep.check(h % 4 == 0 and h > 0, node, "G1", f"h={h} 不是 4 的倍数")
    for name, v in (("pad_t", pt), ("pad_r", pr), ("pad_b", pb),
                     ("pad_l", pl), ("gap", node["gap"])):
        rep.check(v in core.ALLOWED_PAD, node, "G1",
                  f"{name}={v} 不在允许间距档 {sorted(core.ALLOWED_PAD)}")
    rep.check(node["scale"] in (1, 2), node, "G1",
              f"font scale={node['scale']} 仅允许 1/2")

    # 半径合法档（G2 §2.1: 8/12/16/24，0 为直角）
    for corner, r in zip(("tl", "tr", "br", "bl"), node["radius"]):
        rep.check(r in (0, 8, 12, 16, 24), node, "G1",
                  f"radius.{corner}={r} 不在半径档 0/8/12/16/24")

    flush = core.flush_sides(parent, node) if parent else set()

    # R1: 贴边角半径 = 0（容差 0）
    for corner, r in zip(("tl", "tr", "br", "bl"), node["radius"]):
        sides = core.corner_sides(corner)
        if any(s in flush for s in sides):
            rep.check(r == 0, node, "R1",
                      f"贴边角 {corner} 半径={r} 必须为 0（贴边侧: {','.join(sides)}）")

    # S1: 贴边侧不得描边
    if node["stroke_w"] > 0:
        leaked = node["stroke_sides"] & flush
        rep.check(not leaked, node, "S1",
                  f"贴边侧 {','.join(sorted(leaked))} 不得有描边（共享边仅 1px 分隔线）")

    # S2: 贴边侧不得投影
    if node["shadow_mode"] != "none":
        leaked = node["shadow_sides"] & flush
        rep.check(not leaked, node, "S2",
                  f"贴边侧 {','.join(sorted(leaked))} 不得投影")

    # B1: 子块落在父内容矩形内（任务栏条为溢出容器，几何越界由 T1 策略规则管辖）
    if parent and parent["kind"] != "taskbar":
        cx0, cy0, cx1, cy1 = core.content_rect(parent)
        rep.check(x >= cx0, node, "B1",
                  f"x={x} 越出父内容左边 {cx0}")
        rep.check(y >= cy0, node, "B1",
                  f"y={y} 越出父内容上边 {cy0}")
        rep.check(x + w <= cx1, node, "B1",
                  f"右边界 {x + w} 越出父内容右边 {cx1}")
        rep.check(y + h <= cy1, node, "B1",
                  f"下边界 {y + h} 越出父内容下边 {cy1}")

    # T1: 文本可放下
    if node["text"]:
        tw, th = core.text_metrics(node["text"], node["scale"])
        cw = w - pl - pr
        ch = h - pt - pb
        rep.check(tw <= cw, node, "T1",
                  f"文本宽 {tw}px > 内容宽 {cw}px（{node['text']!r}）")
        rep.check(th <= ch, node, "T1",
                  f"文本高 {th}px > 内容高 {ch}px（{node['text']!r}）")

    # ---- Q1: radio 外圈 16px（内圆 8px 由渲染器按选中态绘制） ----
    if node["kind"] == "radio":
        rep.check(w == 16 and h == 16, node, "Q1",
                  f"radio 外圈必须 16×16，当前 {w}×{h}")

    # ---- C1: close 热区 ≥24×24 ----
    if node["role"] == "close":
        rep.check(w >= 24 and h >= 24, node, "C1",
                  f"close 热区必须 ≥24×24，当前 {w}×{h}")

    # ---- C2: 标题与 close 间距 ≥8pt（同父兄弟，水平方向） ----
    if parent and node["role"] == "close":
        for sib in parent["children"]:
            if sib is node or sib["kind"] != "text":
                continue
            sx, sy, sw2, sh2 = sib["rect"]
            if x >= sx + sw2:  # close 在文本右侧
                rep.check(x - (sx + sw2) >= 8, node, "C2",
                          f"标题与 close 水平间距 {x - (sx + sw2)}px < 8pt")
            elif sx >= x + w:
                rep.check(sx - (x + w) >= 8, node, "C2",
                          f"close 与标题水平间距 {sx - (x + w)}px < 8pt")

    # ---- O1: overlay 完整落在屏幕安全区（含 8pt 外边距） ----
    if node["layer"] == "overlay":
        rep.check(x >= core.SAFE_MARGIN, node, "O1",
                  f"overlay x={x} 越出安全左边距 {core.SAFE_MARGIN}")
        rep.check(y >= core.SAFE_MARGIN, node, "O1",
                  f"overlay y={y} 越出安全上边距 {core.SAFE_MARGIN}")
        rep.check(x + w <= sw - core.SAFE_MARGIN, node, "O1",
                  f"overlay 右边界 {x + w} 越出安全右边 {sw - core.SAFE_MARGIN}")
        rep.check(y + h <= sh - core.SAFE_MARGIN, node, "O1",
                  f"overlay 下边界 {y + h} 越出安全下边 {sh - core.SAFE_MARGIN}")

    # ---- O2: overlay 与任务栏矩形零交叠 ----
    if node["layer"] == "overlay":
        for tb in core.iter_nodes(spec["root"]):
            if tb["kind"] == "taskbar" and core.rects_overlap(node, tb):
                rep.check(False, node, "O2",
                          f"overlay 与任务栏 #{tb['id']} 矩形交叠（必须零交叠）")

    # ---- T1: 任务栏子块 x 方向不重叠；溢出必须声明折叠或滚动 ----
    if node["kind"] == "taskbar":
        kids = [c for c in node["children"] if c["visible"]]
        for i, a in enumerate(kids):
            ax, ay, aw, ah = a["rect"]
            for b in kids[i + 1:]:
                bx, by, bw, bh = b["rect"]
                if ax < bx + bw and bx < ax + aw:
                    rep.check(False, a, "TB1",
                              f"任务栏子块 #{a['id']} 与 #{b['id']} x 方向重叠")
        total = sum(c["rect"][2] for c in kids) + node["gap"] * (len(kids) - 1)
        if total > w:
            rep.check(node["overflow_mode"] in ("collapse", "scroll"), node, "TB1",
                      f"任务栏溢出（内容宽 {total} > 栏宽 {w}）必须声明 overflow_mode=collapse|scroll")

    for ch in node["children"]:
        validate_node(ch, node, rep, spec)


def check_file(path):
    rep = Report()
    try:
        spec = core.load_spec(path)
    except Exception as e:  # 规格解析失败也算违规
        print(f"[FAIL] {path}: 解析错误: {e}")
        return 1, 0, 1
    validate_node(spec["root"], None, rep, spec)
    nblocks = core.count_blocks(spec["root"])
    if rep.violations:
        print(f"[FAIL] {path}: {len(rep.violations)} 项违规 / {nblocks} 块")
        for nid, kind, code, msg in rep.violations:
            print(f"  - #{nid} ({kind}) [{code}] {msg}")
        return 1, rep.passed, len(rep.violations)
    print(f"[PASS] {path}: {nblocks} 块, {rep.passed} 项检查全部通过")
    return 0, rep.passed, 0


def main(argv=None):
    ap = argparse.ArgumentParser(description="块树规格校验器")
    ap.add_argument("specs", nargs="+", help="规格文件 JSON/YAML")
    args = ap.parse_args(argv)

    rc = 0
    total_passed = 0
    total_viol = 0
    for p in args.specs:
        r, passed, viol = check_file(p)
        rc |= r
        total_passed += passed
        total_viol += viol
    print(f"\n汇总: 通过检查项 {total_passed}, 违规 {total_viol}")
    return rc


if __name__ == "__main__":
    sys.exit(main())
