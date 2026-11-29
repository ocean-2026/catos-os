#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""R5 A7.4 /dev 取证：cat /version；> /dev/null；> /dev/full 报错；/dev 拒写三类。"""
import os, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "desktop-icons", "round5")
VPROBE_DISK = os.path.join(HERE, "qemu_disk_vprobe.img")
os.makedirs(ART, exist_ok=True)
serial = os.path.join(ART, "serial-dev.log")
if os.path.exists(serial):
    os.remove(serial)

qemu = q.find_qemu(None)
proc, s = q.boot(qemu, ISO, 4629, disk=VPROBE_DISK,
                 extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                             "-serial", "file:" + serial])
try:
    q.force_text(s, settle=10)
    if not q.wait_for_prompt(s, timeout=90):
        raise RuntimeError("no shell prompt")
    cmds = ["cat /version",
            "echo hello > /dev/null",
            "echo hello > /dev/full",
            "echo x > /dev",
            "touch /dev",
            "rm /dev"]
    for c in cmds:
        q.type_text(s, c, 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(1.5)
    time.sleep(2.0)
finally:
    q.kill_qemu(proc)

txt = open(serial, "r", encoding="utf-8", errors="replace").read()
for ln in txt.splitlines():
    if any(k in ln for k in ["version", "full", "read-only", "No space", "hello", "touch", "rm:"]):
        print("  ", ln)
