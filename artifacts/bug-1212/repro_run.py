#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""BUG-B 复现：本地 ISO 跑 `gui repro-settings <rounds>`，抓 RPS/RENDER/ZO + 崩溃标记。"""
import os, sys, time, re

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd  # noqa: E402

PORT = 4702
ART = HERE
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
rounds = sys.argv[1] if len(sys.argv) > 1 else "3"
serial = os.path.join(ART, "repro-local.serial.log")
png = os.path.join(ART, "frames-after", "repro-local.png")

CRASH = re.compile(r"(PANIC|#PF|#GP|#UD|#DF|#SS|EIP|CR2|CR3|page fault|NULL pointer|"
                   r"KERNEL PANIC|BSOD|exception|divide error|general protection)", re.I)

if os.path.exists(serial):
    os.remove(serial)
q = qd.find_qemu()
proc = sock = None
crashed = False
try:
    proc, sock = qd.boot(q, ISO, PORT, disk=None, serial=serial,
                         extra_args=["-vga", "vmware", "-smp", "1", "-cpu", "qemu32"])
    qd.force_text(sock)
    if not qd.wait_for_prompt(sock, timeout=90.0):
        time.sleep(20)
    qd.type_text(sock, "gui repro-settings " + rounds, wait=0.3)
    qd.sendkey(sock, "ret", wait=1.0)
    deadline = time.time() + 90.0
    while time.time() < deadline:
        txt = open(serial, errors="ignore").read()
        if "RPS:done" in txt or "RESULT=FAIL" in txt:
            break
        if CRASH.search(txt):
            crashed = True
            break
        time.sleep(0.5)
    time.sleep(2.0)
    txt = open(serial, errors="ignore").read()
    crashed = bool(CRASH.search(txt))
    ppm = os.path.join(ART, "frames-after", "repro-local.ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    qd.cmd(sock, "screendump " + ppm, wait=2.0)
    time.sleep(1.0)
    if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
except Exception as e:
    print("repro error: %r" % e)
finally:
    try:
        qd.cmd(sock, "quit", 1.0)
    except Exception:
        pass
    qd.kill_qemu(proc)

print("crashed=%s" % crashed)
for ln in open(serial, errors="ignore").read().splitlines():
    if ln.startswith(("RPS:", "ZO:", "RENDER:")) or CRASH.search(ln):
        print(ln)
