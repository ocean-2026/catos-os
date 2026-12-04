#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-05/06/08 取证驱动公共库（端口固定 4731，见 regression-ports.md 未占用段）。"""
import os, sys, time, socket, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
TESTS = os.path.join(REPO, "tests")
sys.path.insert(0, TESTS)
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "kernel_v25", "catos_disk.img")
PORT = 4731


def boot(art_dir, tag):
    os.makedirs(art_dir, exist_ok=True)
    serial = os.path.join(art_dir, "serial-%s.log" % tag)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, PORT, disk=DISK,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                 "-serial", "file:" + serial])
    return proc, s, serial


def shoot(s, art_dir, png_name):
    ppm = os.path.join(art_dir, png_name.replace(".png", ".ppm"))
    png = os.path.join(art_dir, png_name)
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    from PIL import Image
    Image.open(ppm).convert("RGB").save(png)
    print("SHOT", png)
    return png


def enter_shell(s, settle=12.0):
    """发货盘自启块桌面；Esc 退回控制台，再切文本后端读提示符。"""
    time.sleep(settle)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def read_serial(serial):
    time.sleep(0.5)
    with open(serial, "r", encoding="utf-8", errors="replace") as f:
        return f.read()
