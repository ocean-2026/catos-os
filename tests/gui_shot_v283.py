#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.83 视觉证据：记事本中文软换行 / 终端中文，各截一张 PNG。
用法：python3 tests/gui_shot_v283.py [np|term]（默认两张都拍）"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "bugs")
os.makedirs(OUT, exist_ok=True)
PORT = 4610


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def main():
    which = sys.argv[1:] or ["np", "term"]
    if which == ["live"]:
        which = ["v"]
    qemu = q.find_qemu()
    serial = os.path.join(OUT, "shot.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    p, s = q.boot(qemu, ISO, PORT, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])
    try:
        time.sleep(12.0)
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(s)
        if not q.wait_for_prompt(s, 120.0):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        for w in which:
            do(s, "gui v283shot %s" % w, 4.0)
            time.sleep(3.0)
            ppm = "/tmp/v283shot_%s.ppm" % w
            q.cmd(s, "screendump %s" % ppm, 2.0)
            time.sleep(1.0)
            if w == "v":
                for _ in range(6):
                    q.cmd(s, "mouse_move -220 -160", 0.4)
                time.sleep(2.0)
                q.cmd(s, "screendump /tmp/v283shot_v_after.ppm", 2.0)
            q.sendkey(s, "esc", 2.0)
            time.sleep(1.5)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)

    from PIL import Image
    for w in which:
        ppm = "/tmp/v283shot_%s.ppm" % w
        if os.path.exists(ppm):
            png = os.path.join(OUT, "shot_%s.png" % w)
            Image.open(ppm).save(png)
            print("saved", png)
    return 0


if __name__ == "__main__":
    sys.exit(main())
