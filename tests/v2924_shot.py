#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.4 交付截图：新 ISO 256MB 桌面截图（含可选主题参数）。"""
import os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd

ART = os.path.join(REPO, "artifacts", "review", "v2924", "ui")
os.makedirs(ART, exist_ok=True)
ISO = os.environ.get("V2924_SHOT_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
PORT = int(os.environ.get("V2924_SHOT_PORT", "4820"))
TAG = os.environ.get("V2924_SHOT_TAG", "new-256-desktop")
LEASE = os.path.join(REPO, "tools", "qemu_lease.sh")

subprocess.run(["sh", LEASE, "acquire", "v2924-shot", "6"], check=True)
t0 = time.time()
proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None, serial=os.path.join(ART, TAG + ".serial.log"))
try:
    while time.time() - t0 < 70:
        if "GUI:desktop ready" in open(os.path.join(ART, TAG + ".serial.log"), "rb").read().decode("latin-1", "replace"):
            break
        time.sleep(0.25)
    time.sleep(2.0)
    ppm = os.path.join(ART, TAG + ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    for _ in range(12):
        try:
            qd.cmd(sock, "screendump %s" % ppm, 0.5)
        except Exception:
            pass
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.5)
    from PIL import Image
    Image.open(ppm).save(os.path.join(ART, TAG + ".png"))
    os.remove(ppm)
    print("saved", TAG)
finally:
    qd.kill_qemu(proc)
    subprocess.run(["sh", LEASE, "release", "v2924-shot"])
