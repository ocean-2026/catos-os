#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""GUI4 取证：canvas 演示（背景是否完好 / 方块是否在动）+ 记事本关闭弹窗（几何/圆角）。

用法：
  python3 artifacts/gui4-20261205/evidence/shots.py canvas  <tag>
  python3 artifacts/gui4-20261205/evidence/shots.py dlg      <tag>

每次独立起一次 QEMU（GUI 模式内不回 shell，避免互相污染）。
产出：artifacts/gui4-20261205/evidence/<tag>/<what>-*.png + serial.log + 摘要行。
"""
import os
import re
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(REPO, "kernel_v25", "catos_disk.img")


def shoot(s, ppm):
    q.cmd(s, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    return ppm


def crop(png_src, out, box=None, scale=1):
    from PIL import Image
    im = Image.open(png_src).convert("RGB")
    if box:
        im = im.crop(box)
    if scale > 1:
        im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    im.save(out)
    return out


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else "canvas"
    tag = sys.argv[2] if len(sys.argv) > 2 else what
    art = os.path.join(HERE, tag)
    os.makedirs(art, exist_ok=True)
    serial = os.path.join(art, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    disk = os.path.join(art, "disk.img")
    if not os.path.exists(disk):
        shutil.copyfile(SHIPPED, disk)
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, 4629 + (1 if what != "canvas" else 0), disk=disk,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                 "-serial", "file:" + serial])
    try:
        q.force_text(s, settle=10)
        if not q.wait_for_prompt(s, timeout=90):
            raise RuntimeError("no shell prompt")
        if what == "canvas":
            q.type_text(s, "gui canvas", 0.05)
            q.sendkey(s, "ret", 1.5)
            time.sleep(3.0)
            p1 = shoot(s, os.path.join(art, "canvas-a.ppm"))
            time.sleep(1.2)                     # 方块应在推进（帧 tick 生效）
            p2 = shoot(s, os.path.join(art, "canvas-b.ppm"))
            for src, name in ((p1, "canvas-a.png"), (p2, "canvas-b.png")):
                crop(src, os.path.join(art, name), box=(140, 60, 400, 300), scale=2)
        else:
            q.type_text(s, "gui notepad", 0.05)
            q.sendkey(s, "ret", 1.5)
            time.sleep(2.0)
            q.type_text(s, "abc", 0.08)         # 制造脏缓冲
            time.sleep(0.4)
            q.sendkey(s, "esc", 1.0)            # np_request_close -> 弹窗
            time.sleep(0.6)
            t0 = time.time()
            p = shoot(s, os.path.join(art, "dlg.ppm"))
            print("DLG_SHOT_DELAY_SEC %.2f" % (time.time() - t0))
            # 弹窗 300x120 @ (notepad.x+30, notepad.y+50) = (170,114)
            crop(p, os.path.join(art, "dlg-2x.png"), box=(160, 104, 480, 245), scale=2)
    finally:
        q.kill_qemu(proc)

    txt = open(serial, errors="replace").read() if os.path.exists(serial) else ""
    hints = [l for l in txt.splitlines()
             if l.startswith("[corner]") or l.startswith("[cv]")]
    out = os.path.join(art, "hints.txt")
    with open(out, "w") as f:
        f.write("\n".join(hints[-80:]) + "\n")
    print("HINTS", len(hints), "->", out)
    for l in hints[-6:]:
        print(l)


if __name__ == "__main__":
    main()
