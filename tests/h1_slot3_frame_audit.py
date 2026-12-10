#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""h1_slot3_frame_audit.py -- T-2026-12-10-23 帧级复核（pre vs fix）。

被测对象：`/docs/welcome.md` 的 H1（slot 3 = 24px、font_bold=1、角色 accent）。

判据（都在 1280x1024 帧上算）
  1) pre 帧必须复现症状：字形带内有整行空洞（旧采样 16→24 每 3 行落空）；
  2) fix 帧字形带内不得再有整行空洞（行方向连续）；
  3) fix 帧墨量 >= 2x pre（旧实现丢 1/3 行 + 1/3 列）；
  4) fix 帧出现真实的半覆盖（面积加权）像素；旧实现只有 0/255 二值，
     空列靠伪粗复制左列填充 → 横向重影；
  5) H1 宽度仍是一份字形（150..180 px，4 汉字 + 空格 + CatOS）；
  6) H1 以下正文区（16px H2 / 8px 正文 / 列表）pre 与 fix 逐像素一致。
     状态行（y>=405）含动态统计数字，不参与比对。

用法：
    python3 tests/h1_slot3_frame_audit.py --pre a.png --fix b.png
"""
import argparse
import sys

from PIL import Image

ACC = (76, 141, 255)          # DARK 主题 accent（H1 role_fg=ROLE_ACCENT）
PANEL = (42, 42, 52)          # 窗口/面板底


def is_acc(p, tol=55):
    return (abs(p[0] - ACC[0]) <= tol and abs(p[1] - ACC[1]) <= tol
            and abs(p[2] - ACC[2]) <= tol)


def accent_bands(px, w, h, y0=40, y1=None, min_count=4):
    y1 = h if y1 is None else y1
    bands, cur = [], None
    for y in range(y0, y1):
        n = sum(1 for x in range(w) if is_acc(px[x, y]))
        if n >= min_count:
            if cur is None:
                cur = [y, y, n]
            else:
                cur[1] = y
                cur[2] = max(cur[2], n)
        elif cur is not None:
            bands.append(tuple(cur))
            cur = None
    if cur is not None:
        bands.append(tuple(cur))
    # 旧实现的行洞会把一条字带切成多个 2 行小段：间隔 <=2 行先合并。
    merged = []
    for b in bands:
        if merged and b[0] - merged[-1][1] <= 2:
            merged[-1] = (merged[-1][0], b[1], max(merged[-1][2], b[2]))
        else:
            merged.append(b)
    return merged


def titlebar(px, w, h):
    for y0, y1, n in accent_bands(px, w, h, min_count=200):
        if n >= 400:
            xs = [x for x in range(w)
                  if any(is_acc(px[x, y]) for y in range(y0, y1 + 1))]
            return xs[0], xs[-1]
    return None


def h1_band(px, w, h):
    for y0, y1, n in accent_bands(px, w, h):
        if 14 <= (y1 - y0 + 1) <= 30 and n <= 300:
            return y0, y1
    return None


def h1_metrics(px, w, band):
    y0, y1 = band
    xs = [x for x in range(w)
          if any(is_acc(px[x, y]) for y in range(y0, y1 + 1))]
    x0, x1 = xs[0], xs[-1]
    cols = [[1 if is_acc(px[x, y]) else 0 for y in range(y0, y1 + 1)]
            for x in range(x0, x1 + 1)]
    rows = [[cols[i][y - y0] for i in range(len(cols))]
            for y in range(y0, y1 + 1)]
    ink_col = [any(c) for c in cols]
    ink_row = [any(r) for r in rows]
    hole_rows = sum(1 for i in range(1, len(rows) - 1)
                    if not ink_row[i] and ink_row[i - 1] and ink_row[i + 1])
    dup_cols = sum(1 for i in range(1, len(cols))
                   if ink_col[i] and cols[i] == cols[i - 1])
    ink_cols = sum(1 for v in ink_col if v)
    mass = 0
    aa = 0
    for x in range(x0, x1 + 1):
        for y in range(y0, y1 + 1):
            p = px[x, y]
            if max(abs(p[0] - PANEL[0]), abs(p[1] - PANEL[1]),
                   abs(p[2] - PANEL[2])) <= 10:
                continue
            mass += 1
            # 半覆盖：色值落在 PANEL→ACC 的混色带内，且离两端都 >8（非纯色）。
            if all(min(PANEL[i], ACC[i]) - 2 <= p[i] <= max(PANEL[i], ACC[i]) + 2
                   for i in range(3)):
                d_fg = max(abs(p[i] - ACC[i]) for i in range(3))
                d_bg = max(abs(p[i] - PANEL[i]) for i in range(3))
                if d_fg > 8 and d_bg > 8:
                    aa += 1
    return {"bbox": (x0, y0, x1, y1), "w": x1 - x0 + 1,
            "ink_rows": sum(1 for v in ink_row if v),
            "ink_cols": ink_cols, "hole_rows": hole_rows,
            "dup_cols": dup_cols,
            "dup_ratio": round(dup_cols / ink_cols, 3) if ink_cols else 0.0,
            "mass": mass, "aa": aa}


def region_diff(a, b, x0, x1, y0, y1):
    pa, pb = a.load(), b.load()
    diff = 0
    bb = None
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            if pa[x, y] != pb[x, y]:
                diff += 1
                if bb is None:
                    bb = [x, y, x, y]
                else:
                    bb[0] = min(bb[0], x); bb[1] = min(bb[1], y)
                    bb[2] = max(bb[2], x); bb[3] = max(bb[3], y)
    return diff, bb


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pre", required=True)
    ap.add_argument("--fix", required=True)
    ap.add_argument("--status-y", type=int, default=405,
                    help="此 y 以下视为状态行（含动态统计数字），不参与比对")
    args = ap.parse_args()
    pre = Image.open(args.pre).convert("RGB")
    fix = Image.open(args.fix).convert("RGB")
    if pre.size != fix.size:
        print("FAIL: frame size differs %s vs %s" % (pre.size, fix.size))
        return 2
    w, h = pre.size
    print("FRAME %dx%d" % (w, h))

    bp = h1_band(pre.load(), w, h)
    bf = h1_band(fix.load(), w, h)
    if not bp or not bf:
        print("FAIL: H1 accent band not found (pre=%s fix=%s)" % (bp, bf))
        return 3
    mp = h1_metrics(pre.load(), w, bp)
    mf = h1_metrics(fix.load(), w, bf)
    for tag, m in (("PRE", mp), ("FIX", mf)):
        print("%s H1 bbox=%s w=%d ink_rows=%d ink_cols=%d hole_rows=%d "
              "dup_cols=%d dup_ratio=%.3f mass=%d aa_px=%d"
              % (tag, m["bbox"], m["w"], m["ink_rows"], m["ink_cols"],
                 m["hole_rows"], m["dup_cols"], m["dup_ratio"], m["mass"],
                 m["aa"]))

    tb = titlebar(fix.load(), w, h) or titlebar(pre.load(), w, h)
    if not tb:
        print("FAIL: window titlebar not found")
        return 4
    wx0, wx1 = tb
    y_from = max(mp["bbox"][3], mf["bbox"][3]) + 2
    diff, bb = region_diff(pre, fix, wx0 + 1, wx1 - 1, y_from,
                           min(args.status_y - 1, h - 1))
    print("BODY_REGION x=%d..%d y=%d..%d diff_pixels=%d bbox=%s "
          "(状态行 y>=%d 不比对)"
          % (wx0 + 1, wx1 - 1, y_from, args.status_y - 1, diff, bb,
             args.status_y))

    checks = [
        ("pre H1 reproduces row holes (>=4)", mp["hole_rows"] >= 4),
        ("fix H1 row holes == 0", mf["hole_rows"] == 0),
        ("fix H1 ink mass >= 2x pre", mf["mass"] >= 2 * mp["mass"]),
        ("fix H1 has area-weighted coverage (aa_px >= 200)", mf["aa"] >= 200),
        ("fix H1 single glyph width 150..180", 150 <= mf["w"] <= 180),
        ("16px/8px body region unchanged (diff == 0)", diff == 0),
    ]
    for name, ok in checks:
        print("  %s :: %s" % ("PASS" if ok else "FAIL", name))
    ok = all(x for _, x in checks)
    print("VERDICT %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
