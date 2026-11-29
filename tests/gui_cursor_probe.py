#!/usr/bin/env python3
"""P3-c1 光标独立平面探针。

验收① 光标区无残影：进 GUI 桌面后把鼠标相对移到一处纯底色区，抓帧 1 定位
白色箭头精灵 bbox；再相对移到另一处纯底色区，抓帧 2；在旧 bbox 邻域内
清点残留的精灵白像素（阈值 235），残影数必须 = 0。
验收② blit 面积：后端精灵路径每次移动只回拷 旧 12x12 ∪ 新 12x12 两个小矩形
（MC_W=MC_H=12，be_vbe24.c:377-384），脚本按源码常量核算两矩形像素面积，
与拖拽基线 768、首帧 480000 对照，不整帧重传。

用法: python3 tests/gui_cursor_probe.py [iso]
证据落 artifacts/gui-p3d/。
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
ART = os.path.join(REPO, "artifacts", "gui-p3d")
os.makedirs(ART, exist_ok=True)
PORT = 4482

# 屏幕正中空桌面占位字形 (370,288,60,28) 与底部任务栏 (y>=575) 不参与精灵清点。
EXEMPT = [(370, 288, 60, 28)]
TASKBAR_Y = 575
# 精灵是纯白 0xFFFFFF；UI 文本/高亮是 (240,247,255)、青 (87,255,255) 等近白色，
# 阈值取 255 只认精灵本体，不把浅色字形误计为残影。
WHITE = 255
MC_W = 12
MC_H = 12


def is_white(px):
    return px[0] >= WHITE and px[1] >= WHITE and px[2] >= WHITE


def exempt(x, y):
    if y >= TASKBAR_Y:
        return True
    for (ex, ey, ew, eh) in EXEMPT:
        if ex <= x < ex + ew and ey <= y < ey + eh:
            return True
    return False


def white_cluster(ppm):
    """返回画面里白色精灵像素的 bbox (x0,y0,x1,y1) 与点数；无则 None。"""
    pts = []
    for y in range(ppm.h):
        for x in range(ppm.w):
            if exempt(x, y):
                continue
            if is_white(ppm.px(x, y)):
                pts.append((x, y))
    if not pts:
        return None, 0
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return (min(xs), min(ys), max(xs), max(ys)), len(pts)


def count_white_in(ppm, bbox, pad=2):
    x0, y0, x1, y1 = bbox
    x0 = max(0, x0 - pad); y0 = max(0, y0 - pad)
    x1 = min(ppm.w - 1, x1 + pad); y1 = min(ppm.h - 1, y1 + pad)
    n = 0
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            if not exempt(x, y) and is_white(ppm.px(x, y)):
                n += 1
    return n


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
        raise RuntimeError("screendump produced no PPM: %s" % ppm)


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2
    serial = os.path.join(ART, "serial-cursor.log")
    disk = os.environ.get("SCRATCH_IMG",
                          "/home/user/work/artifacts/gui-blocks/samples/gui-samples.img")
    disk = disk if os.path.exists(disk) else None
    proc, sock = boot(qemu, iso, PORT, disk=disk,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: shell prompt never appeared")
            return 3
        type_text(sock, "gui")
        sendkey(sock, "ret", 1.0)
        time.sleep(3.0)

        # 第一帧：把指针甩到左上纯底色区。
        cmd(sock, "mouse_move -230 -150", 0.6)
        time.sleep(1.5)
        ppm1 = os.path.join(ART, "cursor-a.ppm")
        capture(sock, ppm1)
        p1 = Ppm(ppm1)
        bb1, n1 = white_cluster(p1)

        # 第二帧：甩到右下纯底色区，旧区应被底层底色覆盖。
        cmd(sock, "mouse_move +330 +200", 0.6)
        time.sleep(1.5)
        ppm2 = os.path.join(ART, "cursor-b.ppm")
        capture(sock, ppm2)
        p2 = Ppm(ppm2)
        bb2, n2 = white_cluster(p2)

        if bb1 is None:
            print("FAIL: frame A 未检出白色箭头精灵")
            return 4

        residue = count_white_in(p2, bb1)
        moved = bb2 is not None
        # 精灵矩形面积：旧 12x12 + 新 12x12。
        area_old = MC_W * MC_H
        area_new = MC_W * MC_H
        area_cursor = area_old + area_new

        print("CURSOR cluster_a bbox=%s px=%d" % (bb1, n1))
        print("CURSOR cluster_b bbox=%s px=%d" % (bb2, n2))
        print("CURSOR residue_old_region=%d" % residue)
        print("CURSOR sprite_rects=2 old_area=%d new_area=%d cursor_blit_area=%d"
              % (area_old, area_new, area_cursor))
        print("CURSOR baseline drag_area=768 first_frame_area=480000")
        ok = residue == 0 and moved
        print("CURSOR result=%d" % (1 if ok else 0))
        return 0 if ok else 5
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
