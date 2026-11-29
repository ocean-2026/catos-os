#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gui_product_term.py -- P3-b2d 纯产品路径开 Terminal 取证帧。

与探针分派（`gui mw term` / `gui scroll-residue`）严格区分：
  1. boot（同 pixel 门禁 vmware 800x600 序列）-> 文本控制台提示符；
  2. 普通 shell 命令 `gui` 进块桌面（不带任何探针子命令）；
  3. 走产品菜单键盘路径：Alt+T 加速键直达 Terminal 行 -> Enter 激活
     （on_menu_row -> gui_term_open，真实菜单处理器，不经探针命令）；
  4. 终端内敲 `echo hello`，settle 后 screendump。

量化：终端窗口矩形 (8,8,384,448) 与体块矩形 (12,40,376,392) 内非底色像素数。
判据：body ink > 0 -> 产品路径有字，探针态问题；body ink == 0 -> 产品侧真缺陷。

退出码：0 取证成功（ink 判定打印 PRODUCT_INK=...）；2 取证失败（非 800x600 等）。
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, kill_qemu, force_text,
                         wait_for_prompt, type_text, sendkey, cmd)
import gui_pixel_assert as pa  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p3b")
os.makedirs(ART, exist_ok=True)

TOL = 10
WIN = (8, 8, 384, 448)     # 终端级联首槽窗口
BODY = (12, 40, 376, 392)  # 体块


def shoot(sock, ppm, png):
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        return False
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    except Exception:
        pass
    return True


def rect_ink(ppm, rect):
    p = pa.Ppm(ppm)
    rx, ry, rw, rh = rect
    bg = p.px(rx, ry)
    ink = 0
    for y in range(ry, min(ry + rh, p.h)):
        for x in range(rx, min(rx + rw, p.w)):
            c = p.px(x, y)
            if any(abs(c[k] - bg[k]) > TOL for k in range(3)):
                ink += 1
    return p.w, p.h, ink


def main():
    serial = os.path.join(ART, "serial-product-term.log")
    if os.path.exists(serial):
        os.remove(serial)
    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    proc, sock = boot(qemu, ISO, 4713, disk=None,
                       extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                   "-serial", "file:" + serial])
    try:
        force_text(sock, settle=10.0)
        if not wait_for_prompt(sock, timeout=90):
            print("ERROR: prompt never appeared")
            return 2

        # 普通 `gui` 进桌面（无探针子命令）。
        type_text(sock, "gui")
        sendkey(sock, "ret", 1.0)
        time.sleep(8.0)

        # 产品菜单路径：Alt+T 直达 Terminal 行，Enter 激活。
        sendkey(sock, "alt-t", 0.6)
        sendkey(sock, "ret", 0.8)
        time.sleep(2.0)

        # 终端内敲一条可见命令。
        type_text(sock, "echo hello")
        sendkey(sock, "ret", 1.0)
        time.sleep(3.0)

        ppm = os.path.join(ART, "product-term.ppm")
        png = os.path.join(ART, "product-term.png")
        if not shoot(sock, ppm, png):
            print("ERROR: screendump no PPM")
            return 2

        w, h, win_ink = rect_ink(ppm, WIN)
        _, _, body_ink = rect_ink(ppm, BODY)
        print("frame=%dx%d" % (w, h))
        if (w, h) != (800, 600):
            print("ERROR: 非 800x600 图形帧（控制台假帧），终止取证")
            return 2
        print("WIN rect=%s ink=%d" % (WIN, win_ink))
        print("BODY rect=%s ink=%d" % (BODY, body_ink))
        print("PRODUCT_INK body=%d win=%d" % (body_ink, win_ink))

        txt = open(serial, encoding="utf-8", errors="replace").read()
        for line in txt.splitlines():
            if "term" in line.lower() or "TR:" in line or "MW:" in line:
                print("serial:", line)
        return 0
    finally:
        kill_qemu(proc)
        time.sleep(1)


if __name__ == "__main__":
    sys.exit(main())
