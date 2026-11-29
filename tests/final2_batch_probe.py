#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""final2 批次：hsel 串口；shot-hov / shot-sel / shot-light+sel；eight 上限。"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q
from PIL import Image
from desk_r4_probe import build_disk

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "desktop-icons", "final2")
VP = os.path.join(HERE, "qemu_disk_vprobe.img")
os.makedirs(ART, exist_ok=True)


def shoot(s, png):
    ppm = png.replace(".png", ".ppm")
    if os.path.exists(ppm): os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    dl = time.time() + 10
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0: break
        time.sleep(0.3)
    Image.open(ppm).convert("RGB").save(png)
    print("  SHOT", png)


def boot(disk, port, serial):
    proc, s = q.boot(q.find_qemu(None), ISO, port, disk=disk,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                 "-serial", "file:" + serial])
    q.force_text(s, settle=10)
    if not q.wait_for_prompt(s, timeout=90):
        raise RuntimeError("no prompt")
    return proc, s


def gui(s, cmd, wait=6.0):
    q.type_text(s, cmd, 0.05); q.sendkey(s, "ret", 1.0); time.sleep(wait)


# 1. hsel 串口
ser = os.path.join(ART, "serial-hsel.log")
if os.path.exists(ser): os.remove(ser)
proc, s = boot(VP, 4721, ser)
try:
    gui(s, "gui hsel")
finally:
    q.kill_qemu(proc)
print("  hsel:", [l for l in open(ser, errors="replace") if "hsel" in l])

# 2. hover
ser = os.path.join(ART, "serial-hov.log")
if os.path.exists(ser): os.remove(ser)
proc, s = boot(VP, 4722, ser)
try:
    gui(s, "gui shot-hov")
    shoot(s, os.path.join(ART, "desk-hover.png"))
finally:
    q.kill_qemu(proc)

# 3. selected dark
ser = os.path.join(ART, "serial-sel.log")
if os.path.exists(ser): os.remove(ser)
proc, s = boot(VP, 4723, ser)
try:
    gui(s, "gui shot-sel")
    shoot(s, os.path.join(ART, "desk-selected.png"))
finally:
    q.kill_qemu(proc)

# 4. selected light
ser = os.path.join(ART, "serial-sel-light.log")
if os.path.exists(ser): os.remove(ser)
proc, s = boot(VP, 4724, ser)
try:
    gui(s, "gui shot-light shot-sel")
    shoot(s, os.path.join(ART, "desk-selected-light.png"))
finally:
    q.kill_qemu(proc)

# 5. eight 上限
disk = build_disk("eight")
ser = os.path.join(ART, "serial-eight.log")
if os.path.exists(ser): os.remove(ser)
proc, s = boot(disk, 4725, ser)
try:
    gui(s, "gui")
    shoot(s, os.path.join(ART, "desk-eight.png"))
finally:
    q.kill_qemu(proc)
print("  eight:", [l for l in open(ser, errors="replace") if "GUI:desk" in l])
