#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""审计上机驱动（只读）：复用 tests/qemu_driver，-vga std，串口落 artifacts/audit。
不修改产品源码、不改 tests/ 既有脚本。"""
import os, sys, time, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "tests", "qemu_disk_vprobe.img")
ART = HERE

MODES = [
    ("term",    "mw-term.png"),
    ("fm",      "mw-fm.png"),
    ("focus",   "mw-focus.png"),
    ("focusnp", "mw-focusnp.png"),
    ("cap",     "mw-cap.png"),
    ("close",   "mw-close.png"),
]

KEYS = ("MW:", "TERM:", "FM:", "POS:", "FOCUS:")

def shoot(s, png):
    ppm = png.replace(".png", ".ppm")
    if os.path.exists(ppm): os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    dl = time.time() + 10
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0: break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        os.remove(ppm)
        print("  SHOT", os.path.basename(png))
    except Exception as e:
        print("  PNG fail", e)

def run(mode, png, port=4660):
    serial = os.path.join(ART, "serial-mw-%s.log" % mode)
    if os.path.exists(serial): os.remove(serial)
    qemu = q.find_qemu() or os.path.expanduser("~/bin/qemu-system-i386")
    proc, s = q.boot(qemu, ISO, port, disk=DISK,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "std",
                                 "-serial", "file:" + serial])
    try:
        q.force_text(s, settle=10)
        if not q.wait_for_prompt(s, timeout=90):
            print("FAIL: no prompt", mode); return
        q.type_text(s, "gui mw " + mode, 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(6.0)
        txt = open(serial, encoding="utf-8", errors="replace").read()
        for ln in txt.splitlines():
            if any(k in ln for k in KEYS):
                print("[%s] %s" % (mode, ln))
        shoot(s, os.path.join(ART, png))
    finally:
        q.kill_qemu(proc)
        time.sleep(1)

if __name__ == "__main__":
    only = sys.argv[1:] or [m for m, _ in MODES]
    for i, (mode, png) in enumerate(MODES):
        if mode not in only: continue
        run(mode, png, 4660 + i)
