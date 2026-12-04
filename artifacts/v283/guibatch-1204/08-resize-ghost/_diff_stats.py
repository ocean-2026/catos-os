#!/usr/bin/env python3
"""T-2026-12-04-12 宿主侧像素 diff 统计（after.ppm 为 post-grow 帧）。

口径（与探针一致）：
  - 桌面底色 desk=(30,30,38)，面板填充 fill=(42,42,52)，边框 bord=(85,90,102)。
  - 干净阈值：像素与 desk 三通道差均 <= 10 视为背景；超出即记为残留。
  - 缩小几何：旧 O=(200,150,120,90)，新 N=(200,150,70,50)；旧边缘条带 = O \\ N。
  - 放大几何：旧 G=(200,150,120,90)，新 N2=(200,150,160,120)；旧矩形 ⊂ 新矩形。

注意：探针两段背靠背执行，宿主无法在 shrink 相位结束、grow 相位开始之间插帧截屏；
缩小段旧边缘的宿主条带帧不可得，缩小残留判据以探针内部采样 pxr/pxb 为准（见
probe-ghost.log）。本脚本只对 post-grow 整帧做残留扫描。
"""
import os
import re
from collections import Counter
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PPM = os.path.join(HERE, "after.ppm")
LOG = os.path.join(HERE, "probe-ghost.log")
OUT = os.path.join(HERE, "diff-stats.txt")

DESK = (30, 30, 38)
FILL = (42, 42, 52)
BORD = (85, 90, 102)
TOL = 10


def close(p, c):
    return all(abs(p[i] - c[i]) <= TOL for i in range(3))


def cls(p):
    if close(p, BORD):
        return "bord"
    if close(p, FILL):
        return "fill"
    if close(p, DESK):
        return "desk"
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


def main():
    im = Image.open(PPM).convert("RGB")
    W, H = im.size
    px = im.load()

    lines = open(LOG, errors="replace").read().splitlines()
    shrink = next((l for l in lines if "ghost shrink" in l), "")
    grow = next((l for l in lines if "ghost grow" in l), "")

    # 边框色行列聚类 → 检测带框矩形
    bord = [(x, y) for y in range(H) for x in range(W) if close(px[x, y], BORD)]
    xs = sorted({x for x, _ in bord})
    ys = sorted({y for _, y in bord})
    xc, yc = clusters(xs), clusters(ys)

    rects = []
    for (x0, x1) in xc:
        for (y0, y1) in yc:
            cnt = sum(1 for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)
                      if close(px[x, y], BORD))
            if cnt > 20:
                rects.append((x0, y0, x1 - x0 + 1, y1 - y0 + 1, cnt))

    # 当前（grow 后）面板：几何读数 w/h 来自 grow 串口行
    m = re.search(r"w=(\d+) h=(\d+)", grow)
    gw, gh = (int(m.group(1)), int(m.group(2))) if m else (None, None)

    # 主面板按串口几何定位 (200,150)
    main = next((r for r in rects if r[0] == 200 and r[1] == 150), None)
    residual = [r for r in rects if not (r[0] == 200 and r[1] == 150)]

    # 主面板包围盒外、非 desk 像素计数（排除鼠标指针白色 28px）
    mx0, my0 = 200, 150
    mx1 = mx0 + (gw or 157)
    my1 = my0 + (gh or 117)
    outside = Counter()
    for y in range(H):
        for x in range(W):
            if mx0 <= x < mx1 and my0 <= y < my1:
                continue
            c = cls(px[x, y])
            if c != "desk":
                outside[c] += 1

    # 缩小旧边缘条带（仅记录几何；post-grow 帧已被放大面板覆盖，不做宿主判读）
    strips = {
        "shrink right strip x[270,320) y[150,240)": (270, 150, 320, 240),
        "shrink bottom strip x[200,270) y[200,240)": (200, 200, 270, 240),
    }

    with open(OUT, "w") as f:
        w = f.write
        w("T-2026-12-04-12 宿主侧像素 diff 统计\n")
        w("=====================================\n\n")
        w(f"帧: {os.path.basename(PPM)}  分辨率 {W}x{H}\n")
        w(f"阈值: 与 desk {DESK} 三通道差 <= {TOL} 记为背景（抗锯齿级）；超出记残留。\n")
        w(f"desk 采样 (600,500)={px[600,500]}  fill 采样 (230,170)={px[230,170]}\n\n")
        w("探针串口读数:\n")
        w("  " + shrink + "\n")
        w("  " + grow + "\n\n")
        w(f"检测到带框矩形: {len(rects)}\n")
        for r in rects:
            w(f"  bbox=({r[0]},{r[1]}) {r[2]}x{r[3]}  border_px={r[4]}\n")
        w("\n主面板(grow 后): bbox=")
        w(str(main) + ("  (串口 w=%s h=%s)" % (gw, gh)) if main else " 未定位\n")
        w(f"\n主面板包围盒外非 desk 像素: {dict(outside)}\n")
        w("\n未被主面板覆盖的残留矩形:\n")
        for r in residual:
            fill = sum(1 for y in range(r[1], r[1] + r[3])
                       for x in range(r[0], r[0] + r[2]) if cls(px[x, y]) == "fill")
            bord = r[4]
            w(f"  bbox=({r[0]},{r[1]}) {r[2]}x{r[3]}  border_px={bord} fill_px={fill}\n")
        w("\n缩小旧边缘条带几何（post-grow 帧已被放大面板覆盖，宿主条带帧不可得，"
          "缩小残留以探针内部 pxr/pxb 为准）:\n")
        for name, (x0, y0, x1, y1) in strips.items():
            cnt = sum(1 for y in range(y0, y1) for x in range(x0, x1)
                      if cls(px[x, y]) != "desk")
            w(f"  {name}: 非desk px={cnt}（参考值，非 shrink 相位判据）\n")

    print(open(OUT).read())


if __name__ == "__main__":
    main()
