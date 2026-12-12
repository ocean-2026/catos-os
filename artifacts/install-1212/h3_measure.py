#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""H3 测量：跑 `gui repro-settings`，抓 RPS/RENDER 行（含 mem_free_frames/heap_inuse/
surf_pool 预算），用于定 surface 池预算。只读探针，不改排序/置 z/clip。"""
import os, sys, re, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd  # noqa: E402

PORT = 4703
ART = HERE
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
rounds = sys.argv[1] if len(sys.argv) > 1 else "3"
serial = os.path.join(ART, "serial", "serial-h3-repro.log")
os.makedirs(os.path.dirname(serial), exist_ok=True)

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
except Exception as e:
    print("measure error: %r" % e)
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
