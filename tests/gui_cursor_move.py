#!/usr/bin/env python3
"""#229b 光标移动走廊探针：移动后旧位置不得留白色轨迹。

GUI 产品路径进桌面后，把指针沿水平方向走 6 步（每步 +24,+0），停稳 ≥1 帧后
screendump。断言：
1. 走廊矩形（箭头 12x12 扫过的水平带）内纯白 0xFFFFFF 像素数 = 0；
   纯白只有箭头用（标题字 232,232,236、面板 42,42,52），判别力够；
   时钟豁免矩形 (700,575,100,25) 排除。
2. 终点箭头 12x12 内白像素 = 28（MC_ARROW 置位数），箭头还在、没被误擦。

用法: python3 tests/gui_cursor_move.py [iso]
证据落 artifacts/gui-p4c2/。
"""
import os
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)
from gui_pixel_assert import Ppm  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p4c2")
os.makedirs(ART, exist_ok=True)
PORT = 4485

MC_W, MC_H = 12, 12
WHITE = 255
STEPS = 6
STEP_DX = 24
# 豁免矩形 (x,y,w,h)：时钟条 + 桌面占位字形（近白，非箭头）。
EXEMPT = [(700, 575, 100, 25), (370, 288, 60, 28)]


def is_white(px):
    return px[0] >= WHITE and px[1] >= WHITE and px[2] >= WHITE


def in_exempt(x, y):
    for ex, ey, ew, eh in EXEMPT:
        if ex <= x < ex + ew and ey <= y < ey + eh:
            return True
    return False


def arrow_bbox(ppm, x0=0, y0=0, x1=None, y1=None):
    x1 = x1 or ppm.w
    y1 = y1 or ppm.h
    pts = [(x, y) for y in range(y0, y1) for x in range(x0, x1)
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


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found"); return 2
    serial = os.path.join(ART, "serial-move.log")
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

        # 先甩到右下角唤醒箭头，再退到桌面中部纯底色区作为起点（无 hover 目标，
        # 旧位置不会被 hover 切换脏块覆盖，走廊才对"旧位置残留"有判别力）。
        cmd(sock, "mouse_move +430 +300", 0.6)
        time.sleep(1.0)
        cmd(sock, "mouse_move -250 -180", 0.6)
        time.sleep(1.5)
        ppm0 = os.path.join(ART, "cursor-move-start.ppm")
        capture(sock, ppm0)
        p0 = Ppm(ppm0)
        bb0 = arrow_bbox(p0)
        if bb0 is None:
            print("FAIL: start 帧未检出白色箭头"); return 4

        # 水平走 6 步，每步停稳 ≥1 帧。
        for _ in range(STEPS):
            cmd(sock, "mouse_move +%d +0" % STEP_DX, 0.4)
            time.sleep(0.6)

        ppm1 = os.path.join(ART, "cursor-move-end.ppm")
        capture(sock, ppm1)
        p1 = Ppm(ppm1)
        bb1 = arrow_bbox(p1)
        if bb1 is None:
            print("FAIL: end 帧未检出白色箭头"); return 5

        # 走廊：水平带 y ∈ [bb1.y, bb1.y+12]，x ∈ [bb0.x, bb1.x+12]。
        cy0, cy1 = bb1[1], bb1[1] + MC_H
        cx0, cx1 = bb0[0], bb1[2] + 1
        # 终点箭头矩形 = 最右 12 列（轨迹存在时 bbox 会把旧箭头并入，不能按合并
        # bbox 整体排除，否则走廊扫描被一起抹掉）。
        fx0 = bb1[2] - MC_W + 1
        fy0 = bb1[1]
        corridor_white = 0
        corridor_pts = []
        for y in range(cy0, min(cy1, p1.h)):
            for x in range(cx0, min(cx1, p1.w)):
                if in_exempt(x, y):
                    continue
                # 排除终点箭头矩形本身。
                if fx0 <= x <= bb1[2] and fy0 <= y <= bb1[3]:
                    continue
                if is_white(p1.px(x, y)):
                    corridor_white += 1
                    corridor_pts.append((x, y))

        # 终点箭头白像素数（最右 12x12）。
        end_white = 0
        for y in range(fy0, min(fy0 + MC_H, p1.h)):
            for x in range(fx0, min(fx0 + MC_W, p1.w)):
                if is_white(p1.px(x, y)):
                    end_white += 1

        corridor = (cx0, cy0, cx1 - cx0, cy1 - cy0)
        print("CURSOR_MOVE start_bbox=%s end_bbox=%s" % (bb0, bb1))
        print("CURSOR_MOVE corridor=(x=%d,y=%d,w=%d,h=%d) exempt=%s"
              % (corridor[0], corridor[1], corridor[2], corridor[3], EXEMPT))
        print("CURSOR_MOVE corridor_white=%d end_white=%d" % (corridor_white, end_white))
        if corridor_pts[:10]:
            print("CURSOR_MOVE white_pts=%s" % corridor_pts[:10])
        ok = corridor_white == 0 and end_white == 28
        print("CURSOR_MOVE result=%d" % (1 if ok else 0))
        return 0 if ok else 6
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
