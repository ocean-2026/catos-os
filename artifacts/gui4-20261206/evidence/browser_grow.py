#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-06-04 browser 窗：默认 + 拖动右下角拉高，各一张；串口回贴几何做算术复核。"""
import os, sys, time
REPO = os.environ.get("G4_REPO") or "/home/user/work/catos-os"
OUT = os.path.join(REPO, "artifacts/gui4-20261206/evidence/BR")
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q
ISO = os.path.join(REPO, "kernel_v25/catos.iso")

def shoot(s, ppm):
    q.cmd(s, "screendump %s" % ppm, 1.0)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0: return ppm
        time.sleep(0.3)
    raise RuntimeError(ppm)

def png(src, dst, box=None, scale=1):
    from PIL import Image
    im = Image.open(src).convert("RGB")
    if box: im = im.crop(box)
    if scale != 1: im = im.resize((im.width*scale, im.height*scale), Image.NEAREST)
    im.save(dst); print("PNG %s %dx%d" % (dst, im.width, im.height))

os.makedirs(OUT, exist_ok=True)
def one(port, cmd, tag):
    ser = os.path.join(OUT, "serial-%s.log" % tag)
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, port, serial=ser,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    try:
        q.force_text(s, settle=10)
        assert q.wait_for_prompt(s, timeout=150), "no prompt"
        q.type_text(s, cmd, 0.05); q.sendkey(s, "ret", 1.5); time.sleep(3.0)
        p = shoot(s, os.path.join(OUT, "%s.ppm" % tag))
        png(p, os.path.join(OUT, "%s.png" % tag))
    finally:
        q.kill_qemu(proc); time.sleep(0.3)
    txt = open(ser, "rb").read().decode("latin-1")
    for ln in txt.splitlines():
        if "GUI:browser-geo" in ln:
            print("SER", ln.strip())

one(4715, "gui shot-browser", "before")
one(4716, "gui shot-browser x grow", "after")
