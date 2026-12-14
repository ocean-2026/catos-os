#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-2026-12-13-07 取证：给定 ISO，开任务管理器（gui tm），截整帧 + 裁标题条 3x。
同时抓串口 TBAR:dots / TBAR:align，用于 A/B 对照。
用法：python3 tests/t2_tm_tbar_shot.py <iso> <tag>
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "t2-1213")
os.makedirs(OUT, exist_ok=True)
PORT = 4621


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def main():
    if len(sys.argv) < 3:
        print("usage: t2_tm_tbar_shot.py <iso> <tag>")
        return 2
    iso = os.path.abspath(sys.argv[1])
    tag = sys.argv[2]
    serial = os.path.join(OUT, "serial-%s.log" % tag)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu()
    p, s = q.boot(qemu, iso, PORT, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])
    ppm = "/tmp/t2_tm_%s.ppm" % tag
    try:
        time.sleep(12.0)
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(s)
        if not q.wait_for_prompt(s, 120.0):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        do(s, "gui tm", 5.0)
        time.sleep(4.0)
        q.cmd(s, "screendump %s" % ppm, 2.0)
        time.sleep(1.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)

    from PIL import Image
    if not os.path.exists(ppm):
        print("FATAL: no screendump", ppm)
        return 4
    img = Image.open(ppm)
    full = os.path.join(OUT, "tm-%s.png" % tag)
    img.save(full)
    # TM 默认落位 (80,60)，宽 576、标题高 16+边距 → 裁 [76,56,664,104]
    crop = img.crop((76, 56, 664, 104))
    crop = crop.resize((crop.width * 3, crop.height * 3), Image.NEAREST)
    crop.save(os.path.join(OUT, "tm-%s-titlebar-3x.png" % tag))

    ser = open(serial, "r", encoding="utf-8", errors="replace").read()
    for ln in ser.splitlines():
        if "TBAR:" in ln:
            print(ln.strip())
    print("saved", full)
    return 0


if __name__ == "__main__":
    sys.exit(main())
