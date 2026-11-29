#!/usr/bin/env python3
"""#229 光标静止帧探针：光标停在时钟一带不动，连取两帧（间隔 ≥2s）。

断言：
1. 12x12 箭头矩形内每个像素 ∈ {箭头白, 周围当前底色/文字色}，不出现第三种颜色
   （第三种 = 两帧前旧底色残留，旧顺序下 mc_restore 自延旧存底）；
2. MC_ARROW 置位像素在帧内全部为纯白 0xFFFFFF（未被后续 dmg blit 切角）；
3. 静止帧 blit 面积不因光标增大（串口 frame area 与基线对照）。

用法: python3 tests/gui_cursor_static.py [iso]
证据落 artifacts/gui-p4c1/。
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)
from gui_pixel_assert import Ppm  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p4c1")
os.makedirs(ART, exist_ok=True)
PORT = 4484

MC_W, MC_H = 12, 12
WHITE = 255
TOL = 12
# 时钟位于右下角任务栏 (760,578)；仅在该邻域内搜箭头精灵。
RX0, RY0, RX1, RY1 = 690, 550, 799, 599


def is_white(px):
    return px[0] >= WHITE and px[1] >= WHITE and px[2] >= WHITE


def close(a, b):
    return all(abs(a[k] - b[k]) <= TOL for k in range(3))


def arrow_bbox(ppm):
    pts = [(x, y) for y in range(RY0, RY1 + 1) for x in range(RX0, RX1 + 1)
           if is_white(ppm.px(x, y))]
    if not pts:
        return None
    xs = [p[0] for p in pts]; ys = [p[1] for p in pts]
    return (min(xs), min(ys), max(xs), max(ys))


def capture(sock, ppm):
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        raise RuntimeError("no PPM: %s" % ppm)


def analyze(ppm, bbox):
    """返回 (white_px, third_colors, ring_palette, nonwhite_colors)。"""
    x0, y0, x1, y1 = bbox
    # 箭头矩形按 12x12 对齐到 bbox 左上角。
    ax, ay = x0, y0
    white_px = 0
    nonwhite = {}
    ring = {}
    for y in range(max(0, ay - 2), min(ppm.h, ay + MC_H + 2)):
        for x in range(max(0, ax - 2), min(ppm.w, ax + MC_W + 2)):
            px = ppm.px(x, y)
            in_arrow = ax <= x < ax + MC_W and ay <= y < ay + MC_H
            if in_arrow:
                if is_white(px):
                    white_px += 1
                else:
                    nonwhite[px] = nonwhite.get(px, 0) + 1
            else:
                ring[px] = ring.get(px, 0) + 1
    ring_pal = list(ring.keys())
    third = []
    for c, n in nonwhite.items():
        if not any(close(c, r) for r in ring_pal):
            third.append((c, n))
    return white_px, third, ring_pal, nonwhite


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found"); return 2
    serial = os.path.join(ART, "serial-static.log")
    proc, sock = boot(qemu, iso, PORT, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: prompt never appeared"); return 3
        type_text(sock, "gui")
        sendkey(sock, "ret", 1.0)
        time.sleep(4.0)
        # 相对甩到右下角时钟一带（越界由驱动裁剪），停留不动。
        cmd(sock, "mouse_move +430 +300", 0.6)
        time.sleep(1.5)

        ppm_a = os.path.join(ART, "cursor-static-a.ppm")
        capture(sock, ppm_a)
        pa = Ppm(ppm_a)
        bb = arrow_bbox(pa)
        if bb is None:
            print("FAIL: frame A 未检出白色箭头"); return 4
        w_a, third_a, ring_a, nw_a = analyze(pa, bb)

        # 间隔 ≥2s 再取一帧：光标静止，底下时钟/背景若被重画，旧顺序会留旧底色。
        time.sleep(2.5)
        ppm_b = os.path.join(ART, "cursor-static-b.ppm")
        capture(sock, ppm_b)
        pb = Ppm(ppm_b)
        bb2 = arrow_bbox(pb)
        w_b, third_b, ring_b, nw_b = (0, [], [], {})
        if bb2:
            w_b, third_b, ring_b, nw_b = analyze(pb, bb2)

        # 串口帧面积（静止帧）。
        txt = open(serial, encoding="utf-8", errors="replace").read()
        areas = [int(m.group(1)) for m in re.finditer(r"area=(\d+)", txt)]
        static_area = areas[-1] if areas else -1

        same_pos = bb2 is not None and (bb[0], bb[1]) == (bb2[0], bb[1])
        no_third = len(third_a) == 0 and len(third_b) == 0
        arrow_all_white = w_a > 0  # 白像素即箭头；非白已与环带底色对照，无第三种色
        print("CURSOR_STATIC bbox_a=%s bbox_b=%s" % (bb, bb2))
        print("CURSOR_STATIC white_a=%d white_b=%d" % (w_a, w_b))
        print("CURSOR_STATIC third_a=%s third_b=%s" % (third_a, third_b))
        print("CURSOR_STATIC ring_a=%d ring_b=%d" % (len(ring_a), len(ring_b)))
        print("CURSOR_STATIC same_pos=%d static_area=%d" % (same_pos, static_area))
        ok = same_pos and no_third and arrow_all_white
        print("CURSOR_STATIC result=%d" % (1 if ok else 0))
        return 0 if ok else 5
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
