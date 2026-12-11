#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""anim_probe.py -- browser-gap-1211 rAF 等价物 + transform 演示取证。

链路：boot ISO -> shell 输入 `gui brcase animshot` -> 演示页挂合成帧回调，
方块做 translate(三角波) + scale(宽高脉冲)，计数器逐帧刷新。
取证：
  - 串口 BR:anim 行：frames / drops / box=x,y,w,h / counter=frame N
  - 两帧 screendump（间隔 ~3s）：方块位置/尺寸随帧变化，PNG 落本目录。

用法：
  sh tools/qemu_window.sh run browser-anim 8 -- python3 artifacts/browser-gap-1211/anim_probe.py
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))

import qemu_driver as qd  # noqa: E402

PORT = int(os.environ.get("ANIM_PORT", "4651"))
ART = HERE


def wait_prompt(serial, timeout=90.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            if "shell prompt ready" in open(serial, "rb").read().decode("utf-8", "replace"):
                return True
        except OSError:
            pass
        time.sleep(0.5)
    return False


def shoot(s, ppm, png):
    qd.cmd(s, "screendump %s" % ppm, wait=2.0)
    time.sleep(1.0)
    try:
        from PIL import Image
        im = Image.open(ppm).convert("RGB")
        im.save(png)
        print("FRAME %s %dx%d" % (png, im.width, im.height))
        return im
    except Exception as e:  # noqa: BLE001
        print("image tooling failed: %s" % e)
        return None


def main():
    iso = os.path.abspath(sys.argv[1] if len(sys.argv) > 1
                          else os.path.join(REPO, "kernel_v25", "catos.iso"))
    if not os.path.exists(iso):
        print("NOT RUN: missing iso %s" % iso)
        return 2

    serial = os.path.join(ART, "serial-anim.log")
    ppm1 = os.path.join(ART, "anim-frame1.ppm")
    png1 = os.path.join(ART, "anim-frame1.png")
    ppm2 = os.path.join(ART, "anim-frame2.ppm")
    png2 = os.path.join(ART, "anim-frame2.png")
    for f in (serial, ppm1, png1, ppm2, png2):
        if os.path.exists(f):
            os.remove(f)

    proc = s = None
    try:
        proc, s = qd.boot(qd.find_qemu(), iso, PORT, disk=None, serial=serial)
        if not wait_prompt(serial):
            print("FATAL: no shell prompt")
            return 3
        time.sleep(1.0)

        qd.type_text(s, "gui brcase animshot")
        qd.sendkey(s, "ret", wait=1.5)
        time.sleep(2.5)

        shoot(s, ppm1, png1)
        time.sleep(3.0)
        shoot(s, ppm2, png2)

        # 客机动画循环 ≈8s；轮询等待 BR:anim 行落盘。
        anim_lines = []
        for _ in range(40):
            try:
                txt = open(serial, "rb").read().decode("utf-8", "replace")
            except OSError:
                txt = ""
            anim_lines = [ln.strip() for ln in txt.splitlines() if "BR:anim" in ln]
            if anim_lines:
                break
            time.sleep(0.5)
        for ln in anim_lines:
            print("SER %s" % ln)
        if not anim_lines:
            print("WARN: no BR:anim serial line")
            return 4
        return 0
    finally:
        qd.kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
