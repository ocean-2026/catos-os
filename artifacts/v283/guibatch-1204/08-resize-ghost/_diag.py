#!/usr/bin/env python3
"""一次性诊断：boot(交付盘) -> enter_shell -> 跑指定 gui 探针 -> 截屏 -> 落串口。"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "kernel_v25", "catos_disk.img")
probe = sys.argv[1] if len(sys.argv) > 1 else "tbar"
tag = sys.argv[2] if len(sys.argv) > 2 else probe
serial = os.path.join(HERE, "diag-%s.log" % tag)

qemu = q.find_qemu()
if os.path.exists(serial): os.remove(serial)
proc, s = q.boot(qemu, ISO, 4751, disk=DISK,
                 extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                             "-serial", "file:" + serial])
try:
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0); time.sleep(1.0)
    q.force_text(s)
    if not q.wait_for_prompt(s, 120.0):
        print("FATAL no prompt"); sys.exit(3)
    print("prompt ok")
    q.type_text(s, "gui " + probe, 0.05); q.sendkey(s, "ret", 1.0)
    time.sleep(6.0)
    ppm = os.path.join(HERE, "diag-%s.ppm" % tag)
    if os.path.exists(ppm): os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 2.0)
    time.sleep(1.0)
    from PIL import Image
    Image.open(ppm).convert("RGB").save(os.path.join(HERE, "diag-%s.png" % tag))
    print("shot done")
finally:
    q.kill_qemu(proc)

print("--- serial tail ---")
print("\n".join(open(serial, errors="replace").read().splitlines()[-25:]))
