#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-06-03 images 窗贴底取证：默认几何 + F11 拉高后 各一张（含状态行/正文贯穿判据）。"""
import os, sys, time
REPO = os.environ.get("G4_REPO") or "/home/user/work/catos-os"
OUT = os.path.join(REPO, "artifacts/gui4-20261206/evidence/A-images")
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25/catos.iso")


def shoot(s, ppm):
    q.cmd(s, "screendump %s" % ppm, 1.0)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return ppm
        time.sleep(0.3)
    raise RuntimeError("screendump: %s" % ppm)


def png(src, dst, box=None, scale=1):
    from PIL import Image
    im = Image.open(src).convert("RGB")
    if box:
        im = im.crop(box)
    if scale != 1:
        im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    im.save(dst)
    print("PNG %s %dx%d" % (dst, im.width, im.height))


os.makedirs(OUT, exist_ok=True)
qemu = q.find_qemu(None)
proc, s = q.boot(qemu, ISO, 4711,
                 disk="/home/user/work/artifacts/gui-blocks/samples/gui-samples.img",
                 extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
try:
    q.force_text(s, settle=10)
    assert q.wait_for_prompt(s, timeout=150), "no prompt"
    q.type_text(s, "gui images", 0.05)
    q.sendkey(s, "ret", 1.5)
    time.sleep(3.5)
    p1 = shoot(s, os.path.join(OUT, "images-default.ppm"))
    png(p1, os.path.join(OUT, "images-default.png"))
    q.sendkey(s, "f11", 1.0)
    time.sleep(1.5)
    p2 = shoot(s, os.path.join(OUT, "images-grow.ppm"))
    png(p2, os.path.join(OUT, "images-grow.png"))
finally:
    q.kill_qemu(proc)
    time.sleep(0.3)


# 量：状态行文字墨迹的最低 y（贴底判据）、视口内是否有真实图像像素
def rows_with_ink(p, x0, x1, y0, y1, bg, tol=8):
    from PIL import Image
    im = Image.open(p).convert("RGB"); px = im.load()
    hit = []
    for y in range(y0, y1):
        n = 0
        for x in range(x0, x1, 2):
            c = px[x, y]
            if max(abs(c[0]-bg[0]), abs(c[1]-bg[1]), abs(c[2]-bg[2])) > tol:
                n += 1
        if n > 2:
            hit.append(y)
    return hit


# 桌面底色 ~ (36,39,44)；面板 ~ (48,52,60)
DARKBG = (36, 39, 44)
for p in ("images-default.ppm", "images-grow.ppm"):
    ink = rows_with_ink(os.path.join(OUT, p), 120, 660, 60, 1010, DARKBG)
    print("%s ink rows y=%d..%d (n=%d)" % (p, ink[0] if ink else -1, ink[-1] if ink else -1, len(ink)))
