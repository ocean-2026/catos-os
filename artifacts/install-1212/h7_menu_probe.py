#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""H7 菜单骨架取证：向导退 shell → `gui menu` 探针（开菜单/点击/关闭全路径）。
只验证不崩、能开能关；不改产品断言。帧在桌面态另抓。"""
import os, sys, re, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd  # noqa: E402

PORT = 4707
ART = HERE
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
serial = os.path.join(ART, "serial", "serial-h7-menu.log")
frames = os.path.join(ART, "frames")
os.makedirs(os.path.dirname(serial), exist_ok=True)
os.makedirs(frames, exist_ok=True)

CRASH = re.compile(r"(PANIC|#PF|#GP|#UD|#DF|#SS|EIP|CR2|CR3|page fault|NULL pointer|"
                   r"KERNEL PANIC|BSOD|exception|divide error|general protection)", re.I)

if os.path.exists(serial):
    os.remove(serial)
q = qd.find_qemu()
proc = sock = None
crashed = False
menu_line = ""
try:
    proc, sock = qd.boot(q, ISO, PORT, disk=None, serial=serial,
                         extra_args=["-vga", "vmware", "-smp", "1", "-cpu", "qemu32"])
    if not qd.reach_text_shell(sock, serial_path=serial, timeout=120.0):
        time.sleep(10)
    qd.force_text(sock)
    qd.type_text(sock, "gui menu", wait=0.3)
    qd.sendkey(sock, "ret", wait=1.0)
    deadline = time.time() + 90.0
    while time.time() < deadline:
        txt = open(serial, errors="ignore").read()
        m = [ln for ln in txt.splitlines() if ln.startswith("GUI:menu")]
        if m:
            menu_line = m[-1]
            break
        if CRASH.search(txt):
            crashed = True
            break
        time.sleep(0.5)
    time.sleep(1.5)
    txt = open(serial, errors="ignore").read()
    crashed = bool(CRASH.search(txt))
except Exception as e:
    print("probe error: %r" % e)
finally:
    try:
        qd.cmd(sock, "quit", 1.0)
    except Exception:
        pass
    qd.kill_qemu(proc)

print("crashed=%s" % crashed)
print("menu: %s" % menu_line)
for ln in open(serial, errors="ignore").read().splitlines():
    if ln.startswith("GUI:menu") or CRASH.search(ln):
        print(ln)
