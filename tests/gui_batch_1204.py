#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""2026-12-04 guibatch-1204 取证探针（T-07 标题栏圆角 / T-10 关闭钮 / T-11 菜单外点关闭）。

只跑相关探针，端口固定 4732。用法：
  python3 tests/gui_batch_1204.py shot [np]      # 开记事本截屏（基线/修复后各跑一次）
  python3 tests/gui_batch_1204.py corner        # 内核侧角像素打点（T-07）
  python3 tests/gui_batch_1204.py close         # 关闭钮三态打点（T-10）
  python3 tests/gui_batch_1204.py menu         # 菜单外点关闭三目标 + 内部不误关（T-11）
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "guibatch-1204")
os.makedirs(OUT, exist_ok=True)
PORT = 4732


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def boot(serial):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("no qemu-system-i386")
    if os.path.exists(serial):
        os.remove(serial)
    return q.boot(qemu, ISO, PORT, disk=SHIPPED,
                  extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                              "-serial", "file:%s" % serial])


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "shot"
    what = sys.argv[2] if len(sys.argv) > 2 else "np"
    state = what if mode == "close" else (sys.argv[3] if len(sys.argv) > 3 else "idle")
    serial = os.path.join(OUT, "batch-%s.serial.log" % mode)
    p, s = boot(serial)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        if mode == "shot":
            do(s, "gui v283shot %s" % what, 4.0)
            time.sleep(3.0)
            ppm = "/tmp/batch_%s_base.ppm" % what
            q.cmd(s, "screendump %s" % ppm, 2.0)
            time.sleep(1.0)
            q.sendkey(s, "esc", 2.0)
            time.sleep(1.5)
        elif mode == "corner":
            do(s, "gui batch-corner", 6.0)
        elif mode == "close":
            do(s, "gui batch-close %s" % state, 6.0)
            time.sleep(2.0)
            ppm = "/tmp/batch_close_%s.ppm" % state
            q.cmd(s, "screendump %s" % ppm, 2.0)
            time.sleep(1.0)
            time.sleep(1.0)
        elif mode == "menu":
            do(s, "gui batch-menu", 6.0)
        elif mode == "corner":
            do(s, "gui batch-corner", 6.0)
            time.sleep(2.0)
            ppm = "/tmp/batch_corner.ppm"
            q.cmd(s, "screendump %s" % ppm, 2.0)
            time.sleep(1.0)
        elif mode == "tbar":
            do(s, "gui tbar", 6.0)
        time.sleep(1.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)

    ser = open(serial, "r", errors="replace").read() if os.path.exists(serial) else ""
    if mode == "shot":
        from PIL import Image
        ppm = "/tmp/batch_%s_base.ppm" % what
        if os.path.exists(ppm):
            png = os.path.join(OUT, "07-corner", "shot_%s_base.png" % what)
            Image.open(ppm).save(png)
            print("saved", png)
    elif mode == "close":
        from PIL import Image
        ppm = "/tmp/batch_close_%s.ppm" % state
        if os.path.exists(ppm):
            png = os.path.join(OUT, "06-close-btn", "close_%s.png" % state)
            Image.open(ppm).save(png)
            print("saved", png)
    elif mode == "corner":
        from PIL import Image
        ppm = "/tmp/batch_corner.ppm"
        if os.path.exists(ppm):
            png = os.path.join(OUT, "07-corner", "corner_after_calm.png")
            Image.open(ppm).save(png)
            print("saved", png)
    else:
        for ln in ser.splitlines():
            if ln.strip().startswith(("BATCH:", "GUI:itest", "TBAR:")):
                print(ln.strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
