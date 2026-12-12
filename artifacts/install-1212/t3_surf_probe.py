#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-03 第①步取证：`gui glwhite` 白底 A/B + `gui renderstat`，抓 GL 行 / RENDER 计数 / 帧。
用法: python3 t3_surf_probe.py <before|after>
只读探针，不改产品断言。"""
import os, sys, re, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd  # noqa: E402

LABEL = sys.argv[1] if len(sys.argv) > 1 else "before"
PORT = 4711
ART = os.path.join(REPO, "artifacts", "render-1212", "surf-on")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
serial = os.path.join(ART, "serial-t3-%s.log" % LABEL)
os.makedirs(ART, exist_ok=True)
if os.path.exists(serial): os.remove(serial)

CRASH = re.compile(r"(PANIC|#PF|#GP|#UD|#DF|EIP|CR2|CR3|page fault|NULL pointer|BSOD)", re.I)
q = qd.find_qemu()
proc = sock = None
crashed = False
try:
    proc, sock = qd.boot(q, ISO, PORT, disk=None, serial=serial,
                         extra_args=["-vga", "vmware", "-smp", "1", "-cpu", "qemu32"])
    if not qd.reach_text_shell(sock, serial_path=serial, timeout=120.0):
        time.sleep(10)
    qd.force_text(sock)
    qd.type_text(sock, "gui glwhite", wait=0.3)
    qd.sendkey(sock, "ret", wait=1.0)
    deadline = time.time() + 90.0
    got_final = False
    while time.time() < deadline:
        txt = open(serial, errors="ignore").read()
        if "GL:final" in txt: got_final = True; break
        if CRASH.search(txt): crashed = True; break
        time.sleep(0.5)
    time.sleep(1.0)
    qd.type_text(sock, "gui renderstat", wait=0.3)
    qd.sendkey(sock, "ret", wait=1.0)
    time.sleep(3.0)
    # 抓帧（探针会话留活在 GUI 模式）
    ppm = os.path.join(ART, "t3-%s.ppm" % LABEL)
    png = os.path.join(ART, "t3-%s.png" % LABEL)
    if os.path.exists(ppm): os.remove(ppm)
    qd.cmd(sock, "screendump " + ppm, wait=2.0)
    time.sleep(1.0)
    if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    txt = open(serial, errors="ignore").read()
    crashed = bool(CRASH.search(txt))
except Exception as e:
    print("probe error: %r" % e)
finally:
    try: qd.cmd(sock, "quit", 1.0)
    except Exception: pass
    qd.kill_qemu(proc)

print("label=%s crashed=%s got_final=%s" % (LABEL, crashed, got_final))
for ln in open(serial, errors="ignore").read().splitlines():
    if ln.startswith(("GL:", "RENDER:")) or CRASH.search(ln):
        print(ln)
