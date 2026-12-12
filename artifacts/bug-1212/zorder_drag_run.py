#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""BUG-A z 序取证：本地 ISO 跑 `gui zorder-drag`，抓 ZO: before/after + 帧。"""
import os, sys, time, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd  # noqa: E402

PORT = 4701
ART = HERE
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
serial = os.path.join(ART, "zorder-local.serial.log")
ppm = os.path.join(ART, "frames-after", "zorder-drag-local.ppm")
png = os.path.join(ART, "frames-after", "zorder-drag-local.png")

if os.path.exists(serial):
    os.remove(serial)
q = qd.find_qemu()
proc = sock = None
try:
    proc, sock = qd.boot(q, ISO, PORT, disk=None, serial=serial,
                         extra_args=["-vga", "vmware"])
    qd.force_text(sock)
    if not qd.wait_for_prompt(sock, timeout=60.0):
        time.sleep(20)
    qd.type_text(sock, "gui zorder-drag", wait=0.3)
    qd.sendkey(sock, "ret", wait=1.0)
    deadline = time.time() + 30.0
    saw_after = False
    while time.time() < deadline:
        txt = open(serial, errors="ignore").read()
        if "tag=after" in txt and "tm_rect=" in txt:
            saw_after = True
            break
        time.sleep(0.5)
    time.sleep(2.0)
    if os.path.exists(ppm):
        os.remove(ppm)
    qd.cmd(sock, "screendump " + ppm, wait=2.0)
    time.sleep(1.0)
    if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    print("saw_after=%s" % saw_after)
finally:
    try:
        qd.cmd(sock, "quit", 1.0)
    except Exception:
        pass
    qd.kill_qemu(proc)

txt = open(serial, errors="ignore").read()
for ln in txt.splitlines():
    if ln.startswith("ZO:"):
        print(ln)
