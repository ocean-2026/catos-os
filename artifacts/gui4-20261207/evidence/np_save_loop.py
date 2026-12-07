#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-06-15 判据：连续 30 次「改内容 → 关闭 → 点 Save」，结束桌面零 dialog 残留。

输出：串口日志（每轮 dlg_open/attached/np_open + result 行）+ 收尾截图。
"""
import os, sys, time
REPO = os.environ.get("G4_REPO") or "/home/user/work/catos-os"
OUT = os.path.join(REPO, "artifacts/gui4-20261207/evidence/T-06-15")
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25/catos.iso")
PORT = int(os.environ.get("G4_PORT", "4721"))
CMD = os.environ.get("G4_CMD", "gui np-save-loop")
TAG = os.environ.get("G4_TAG", "np-save-loop")

os.makedirs(OUT, exist_ok=True)
serial = os.path.join(OUT, TAG + "-serial.log")
ppm = os.path.join(OUT, TAG + ".ppm")

qemu = q.find_qemu(None)
proc, s = q.boot(qemu, ISO, PORT, serial=serial,
                 extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
try:
    q.force_text(s, settle=10)
    assert q.wait_for_prompt(s, timeout=180), "no prompt"
    q.type_text(s, CMD, 0.05); q.sendkey(s, "ret", 1.5)
    time.sleep(12)
    q.cmd(s, "screendump %s" % ppm, 2.0)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(os.path.join(OUT, TAG + ".png"))
    except Exception as e:
        print("png skip:", e)
finally:
    q.kill_qemu(proc)

txt = open(serial, "rb").read().decode("utf-8", "replace")
lines = [l for l in txt.splitlines() if "np-save" in l or "TBAR:min" in l]
print("\n".join(lines[-6:]))
print("---- tail ----")
print("\n".join(txt.splitlines()[-8:]))
