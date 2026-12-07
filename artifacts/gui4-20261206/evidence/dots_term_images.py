#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""term / images 右上三键统一三色圆点：两次开机各拍一张 + 2x 裁剪。"""
import os, sys, time
REPO = os.environ.get("G4_REPO") or "/home/user/work/catos-os"
OUT = os.path.join(REPO, "artifacts/gui4-20261206/evidence/D-dots")
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q
ISO = os.path.join(REPO, "kernel_v25/catos.iso")
SAMPLES = "/home/user/work/artifacts/gui-blocks/samples/gui-samples.img"

def shoot(s, ppm):
    q.cmd(s, "screendump %s" % ppm, 1.0)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return ppm
        time.sleep(0.3)
    raise RuntimeError(ppm)

def png(src, dst, box=None, scale=1):
    from PIL import Image
    im = Image.open(src).convert("RGB")
    if box: im = im.crop(box)
    if scale != 1: im = im.resize((im.width*scale, im.height*scale), Image.NEAREST)
    im.save(dst); print("PNG %s %dx%d" % (dst, im.width, im.height))

os.makedirs(OUT, exist_ok=True)

def one(port, cmd, tag, disk, crop):
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, port, disk=disk,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    try:
        q.force_text(s, settle=10)
        assert q.wait_for_prompt(s, timeout=150), "no prompt"
        q.type_text(s, cmd, 0.05); q.sendkey(s, "ret", 1.5); time.sleep(3.5)
        p = shoot(s, os.path.join(OUT, "%s.ppm" % tag))
        png(p, os.path.join(OUT, "%s.png" % tag))
        png(p, os.path.join(OUT, "%s-crop2x.png" % tag), box=crop, scale=2)
    finally:
        q.kill_qemu(proc); time.sleep(0.3)

one(4713, "gui shot-term", "term", SAMPLES, (300, 4, 400, 40))
one(4714, "gui images", "images", SAMPLES, (600, 62, 692, 96))
