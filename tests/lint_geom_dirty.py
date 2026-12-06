#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""几何脏位（geo_changed）静态预检 —— 宿主可跑，零 QEMU。

为什么需要它
------------
`desc.c:apply_spec()` 用一串「无花括号的 if」把各类属性差异折算成一个局部变量
`geo_changed`，末尾 `if (geo_changed) b->dirty_layout = 1;`。这种写法对
"往 if 链里插一条新判断"极其脆弱：只要新加的 `if (...)` 行插在某个既有
`if (...)` 与它的唯一语句之间，原语句就从 if 体里掉出来变成**无条件执行**
（dangling-if），整个 apply_spec 便恒判"几何变了"，全树每帧 dirty_layout=1。

v3 的 `grow` 补丁（6877afb）正是踩了这个坑：

    if (b->pct_w != s->pct_w || ... || b->overflow != s->overflow)
    if (b->grow != s->grow) geo_changed = 1;      <- 新插入
        geo_changed = 1;                          <- 原语句，掉了出来

后果：任何 spec 提交都判几何变化 → 拖拽探针看到的局部损伤（1 条 768 px²）被
整树脏标吞成"没有局部损伤"，drag 门 `damage_rects=0/area=0` 稳定红。

用法
----
  python3 tests/lint_geom_dirty.py [--file <path>] [--selftest]
退出码 0 = 干净；1 = 检出 dangling-if / 无条件 geo_changed。
"""
import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DEFAULT = os.path.join(ROOT, "kernel_v25", "src", "gui", "desc.c")


def apply_spec_lines(text):
    lines = text.splitlines()
    start = None
    for i, l in enumerate(lines):
        if "static void apply_spec(" in l:
            start = i
            break
    if start is None:
        return []
    out = []
    depth = 0
    for l in lines[start:]:
        out.append(l)
        depth += l.count("{") - l.count("}")
        if depth == 0 and len(out) > 2:
            break
    return out


COND_STMT = re.compile(r"^\s*(geo_changed|dirty_\w+)\s*=\s*1\s*;")


def _stmts(body):
    """把 apply_spec 的行切成 [(indent, text, raw_index)]，跳过空行/注释/
    以及跨行 if 条件的续行（行首括号深度 > 0 的行是上一行的延续，不是新语句）。"""
    out, depth = [], 0
    for i, l in enumerate(body):
        t = l.strip()
        start_depth = depth
        if t and not t.startswith("/*") and not t.startswith("*") and not t.startswith("//"):
            depth += l.count("(") - l.count(")")
        if not t or t.startswith("/*") or t.startswith("*") or t.startswith("//"):
            continue
        if start_depth > 0:
            continue
        out.append((len(l) - len(l.lstrip()), t, i))
    return out


def _if_header(body, i):
    """判断 body[i] 是否是「无花括号的 if 头」（可能跨行）。返回 (is_header, close_idx)。"""
    t = body[i].strip()
    if not t.startswith("if") or not re.match(r"^if\s*\(", t):
        return False, i
    depth, j = 0, i
    while j < len(body):
        seg = body[j]
        if not seg.strip().startswith("/*"):
            depth += seg.count("(") - seg.count(")")
        if depth <= 0:
            return ("{" not in seg and ";" not in seg.split(")")[-1]), j
        j += 1
    return False, i


def scan(text):
    """检出两类结构性缺陷：if 无语句体（dangling-if）、裸 geo_changed。"""
    problems, notes = [], []
    body = apply_spec_lines(text)
    if not body:
        return ["apply_spec() 未找到"], notes
    st = _stmts(body)
    for k, (ind, t, raw_i) in enumerate(st):
        if not t.startswith("if"):
            continue
        is_hdr, close_i = _if_header(body, raw_i)
        if not is_hdr:
            continue
        if k + 1 >= len(st):
            continue
        nind, nt, nraw = st[k + 1]
        if nind <= ind:
            problems.append(
                "dangling-if @desc.c:%d 这个 if 没有语句体（下一条 :%d 与它同缩进 %d）："
                "\n    %s\n    %s\n  与其后面的语句实际已脱离该 if 的条件保护。"
                % (raw_i + 1, nraw + 1, nind, t[:90], nt[:90]))
    # 裸 geo_changed：缩进等于函数体基线、且不受 if 保护
    base = None
    for ind, t, _ in st:
        if t.startswith("int geo_changed"):
            base = ind
            break
    if base is not None:
        stmt_inds = [x[2] for x in st]
        for k, (ind, t, raw) in enumerate(st):
            if ind == base and COND_STMT.match(t):
                prev = st[k - 1][1] if k else ""
                if not (prev.endswith(")") and st[k - 1][0] < ind) and not prev.endswith("{"):
                    problems.append("无条件 geo_changed @desc.c:%d：%s 前面的语句不是它的 if 保护体"
                                    % (raw + 1, t))
    return problems, notes


RECORDED_RED = ("GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 "
                "damage_rects=0 damage_area=0 frame_us=792 budget_ok=1 b_same=1 result=1")
RECORDED_GREEN = ("GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 "
                  "damage_rects=1 damage_area=768 frame_us=4368 budget_ok=0 b_same=1 result=1")


def selftest():
    """用两条历史实测行自检：RED 必须判红、GREEN 必须判绿。"""
    sys.path.insert(0, HERE)
    from drag_invariant import check_drag_line  # noqa: E402
    ok_red, why_red = check_drag_line(RECORDED_RED)
    ok_grn, why_grn = check_drag_line(RECORDED_GREEN)
    print("selftest RED  -> %s %s" % ("PASS" if not ok_red else "FAIL(应为红)", why_red))
    print("selftest GREEN-> %s %s" % ("PASS" if ok_grn else "FAIL", why_grn))
    return (not ok_red) and ok_grn


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--file", default=DEFAULT)
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    ok = True
    if a.selftest:
        ok = selftest() and ok
    with open(a.file, encoding="utf-8", errors="replace") as f:
        text = f.read()
    problems, notes = scan(text)
    for n in notes:
        print("note: " + n)
    if problems:
        ok = False
        for p in problems:
            print("LINT_FAIL " + p)
    else:
        print("LINT_OK %s: 无 dangling-if，无无条件 geo_changed" % os.path.relpath(a.file, ROOT))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
