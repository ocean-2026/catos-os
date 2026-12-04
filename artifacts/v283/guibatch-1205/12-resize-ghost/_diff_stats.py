#!/usr/bin/env python3
"""T-2026-12-04-12 宿主侧整帧像素 diff 统计（独立 shrink / grow 两帧）。

口径（闭环判据，不用探针内部 result 代替）：
  - 桌面底色 desk 由空屏采样；与 desk 三通道差均 <=10 记背景。
  - 预期面板包围盒内不计残留（边框/填充属当前面板本身）。
  - 包围盒外非背景像素分类：bord=面板边框色, fill=面板填充色,
    cursor=近白鼠标指针, other=其余。残影残留 = bord+fill+other（cursor 单列）。
  - 另做边框色行列聚类，列出预期面板之外的带框矩形。

预期几何：
  shrink: (200,150) 70×50（120×90 大→小）
  grow  : (200,150) 160×120（120×90 小→大）
"""
import os
import re
from collections import Counter
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

DESK_REF = (30, 30, 38)
FILL_REF = (42, 42, 52)
BORD_REF = (85, 90, 102)
TOL = 10

# tag: (ppm, expected panel x,y,w,h)
PHASES = [
    ("shrink", "after-shrink.ppm", (200, 150, 70, 50)),
    ("grow",   "after-grow.ppm",   (200, 150, 160, 120)),
]

LOG = os.path.join(HERE, "runner-summary.txt")
OUT = os.path.join(HERE, "diff-stats.txt")


def close(p, c):
    return all(abs(p[i] - c[i]) <= TOL for i in range(3))


def classify(p, desk):
    if close(p, desk):
        return "desk"
    if p[0] > 180 and p[1] > 180 and p[2] > 180:
        return "cursor"
    if close(p, BORD_REF):
        return "bord"
    if close(p, FILL_REF):
        return "fill"
    return "other"


def clusters(v):
    out, s, p = [], None, None
    for i in v:
        if s is None:
            s = p = i
        elif i - p <= 2:
            p = i
        else:
            out.append((s, p))
            s = p = i
    if s is not None:
        out.append((s, p))
    return out


def analyze(tag, ppm, exp):
    im = Image.open(os.path.join(HERE, ppm)).convert("RGB")
    W, H = im.size
    px = im.load()
    ex, ey, ew, eh = exp

    # 空屏采样底色：远离预期面板的两个角。
    samples = [px[W - 20, H - 20], px[10, H - 20], px[W - 20, 10]]
    desk = tuple(sorted(s[i] for s in samples)[1] for i in range(3))

    outside = Counter()
    residual = 0
    for y in range(H):
        for x in range(W):
            if ex <= x < ex + ew and ey <= y < ey + eh:
                continue
            c = classify(px[x, y], desk)
            if c == "desk":
                continue
            outside[c] += 1
            if c != "cursor":
                residual += 1

    # 边框色聚类 → 预期面板之外的带框矩形。
    bord = [(x, y) for y in range(H) for x in range(W)
            if close(px[x, y], BORD_REF)]
    xs = sorted({x for x, _ in bord})
    ys = sorted({y for _, y in bord})
    rects = []
    for (x0, x1) in clusters(xs):
        for (y0, y1) in clusters(ys):
            cnt = sum(1 for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)
                      if close(px[x, y], BORD_REF))
            if cnt > 20:
                rects.append((x0, y0, x1 - x0 + 1, y1 - y0 + 1, cnt))
    extra = []
    for r in rects:
        if r[0] == ex and r[1] == ey:
            continue
        x0, y0, rw, rh, cnt = r
        fill = sum(1 for y in range(y0, y0 + rh) for x in range(x0, x0 + rw)
                   if classify(px[x, y], desk) == "fill")
        extra.append((x0, y0, rw, rh, cnt, fill))

    return {
        "tag": tag, "ppm": ppm, "size": (W, H), "desk": desk,
        "exp": exp, "outside": dict(outside), "residual": residual,
        "rects": rects, "extra": extra,
    }


def main():
    lines = []
    lines.append("T-2026-12-04-12 宿主侧整帧像素 diff 统计（独立 shrink / grow 运行）")
    lines.append("=" * 64)
    lines.append("判据: 与桌面底色三通道差 <=%d 记背景；预期面板包围盒外非背景记残留。" % TOL)
    lines.append("闭环: 残留(bord+fill+other, 不含 cursor) 必须为 0。探针内部读数仅辅助。")
    lines.append("")

    if os.path.exists(LOG):
        lines.append("探针串口读数:")
        for ln in open(LOG, errors="replace").read().splitlines():
            lines.append("  " + ln)
        lines.append("")

    results = []
    for tag, ppm, exp in PHASES:
        if not os.path.exists(os.path.join(HERE, ppm)):
            lines.append("[%s] 缺帧 %s，跳过" % (tag, ppm))
            continue
        results.append(analyze(tag, ppm, exp))

    for r in results:
        W, H = r["size"]
        ex, ey, ew, eh = r["exp"]
        lines.append("帧 %s  %s  分辨率 %dx%d  采样desk=%s"
                     % (r["tag"], r["ppm"], W, H, r["desk"]))
        lines.append("  预期面板: bbox=(%d,%d) %dx%d" % (ex, ey, ew, eh))
        lines.append("  包围盒外非背景像素: %s" % dict(r["outside"]))
        lines.append("  残留像素(不含cursor): %d" % r["residual"])
        lines.append("  检测到带框矩形: %d" % len(r["rects"]))
        for rc in r["rects"]:
            lines.append("    bbox=(%d,%d) %dx%d  border_px=%d"
                         % (rc[0], rc[1], rc[2], rc[3], rc[4]))
        if r["extra"]:
            lines.append("  !! 预期面板之外的残留矩形:")
            for rc in r["extra"]:
                lines.append("    bbox=(%d,%d) %dx%d border_px=%d fill_px=%d"
                             % (rc[0], rc[1], rc[2], rc[3], rc[4], rc[5]))
        else:
            lines.append("  预期面板之外无残留带框矩形。")
        lines.append("")

    lines.append("结论:")
    for r in results:
        verdict = "PASS (残留 0)" if r["residual"] == 0 else "FAIL (残留 %d)" % r["residual"]
        lines.append("  %s: %s" % (r["tag"], verdict))

    out = "\n".join(lines) + "\n"
    with open(OUT, "w") as f:
        f.write(out)
    print(out)


if __name__ == "__main__":
    main()
