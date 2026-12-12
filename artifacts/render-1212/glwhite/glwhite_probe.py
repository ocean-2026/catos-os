#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-03 第②③步 glwhite 门1 取证：起客人机 -> 文本 shell -> `gui glwhite`，
留存 GL:sample / GL:blur / GL:hl-in 三行串口原文 + 1280x1024 帧。"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd
from PIL import Image

PORT = int(os.environ.get("GL_PORT", "4711"))
ART = os.path.join(REPO, "artifacts", "render-1212", "glwhite")
os.makedirs(ART, exist_ok=True)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
SER = os.path.join(ART, "glwhite-serial.log")
PPM = os.path.join(ART, "glwhite.ppm")
PNG = os.path.join(ART, "glwhite.png")

for f in (SER, PPM, PNG):
    if os.path.exists(f): os.remove(f)

proc = sock = None
try:
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None,
                         serial=SER, extra_args=["-vga", "vmware"])
    qd.force_text(sock)
    if not qd.wait_for_prompt(sock, timeout=90.0):
        print("FATAL: no shell prompt"); sys.exit(3)
    qd.type_text(sock, "gui glwhite", wait=0.05)
    qd.sendkey(sock, "ret", wait=0.3)
    time.sleep(6.0)
    qd.cmd(sock, "screendump %s" % PPM, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(PPM) and os.path.getsize(PPM) > 0: break
        time.sleep(0.3)
    if os.path.exists(PPM) and os.path.getsize(PPM) > 0:
        Image.open(PPM).convert("RGB").save(PNG)
        print("FRAME", PNG)
    else:
        print("FAIL: screendump empty")
finally:
    qd.kill_qemu(proc)

txt = open(SER, "rb").read().decode("utf-8", "replace")
for line in txt.splitlines():
    if line.startswith(("GL:", "GLASS:", "RENDER")):
        print("SER", line.strip())
