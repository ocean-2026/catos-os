#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""D5 尺寸二分：播种不同体积合法 SVG，单趟启动跑 gui icon-audit，记录是否出 btn 行。"""
import os, sys, time, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q
from audit_a import make_disk, FOLDER_VALID, boot

HEAD_SVG = b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">\n'
FOOT_SVG = b'<rect x="1" y="1" width="14" height="14" fill="#4C8DFF"/>\n</svg>\n'
PAD = b'<!-- p -->\n'

def svg_of(target):
    pad_n = max(0, (target - len(HEAD_SVG) - len(FOOT_SVG)) // len(PAD))
    return HEAD_SVG + PAD * pad_n + FOOT_SVG

SIZES = [8192, 16384, 32768, 49152, 57344, 65536, 69632]

def main():
    port = 4800
    for t in SIZES:
        ok = svg_of(t)
        disk = make_disk("d5-%d" % t, ok, FOLDER_VALID)
        serial = os.path.join(HERE, "serial-d5-%d.log" % t)
        if os.path.exists(serial): os.remove(serial)
        proc, s = boot(disk, port, serial); port += 1
        try:
            q.type_text(s, "gui icon-audit", 0.05); q.sendkey(s, "ret", 1.0)
            time.sleep(8.0)
            txt = open(serial, encoding="utf-8", errors="replace").read()
            btn0 = [l for l in txt.splitlines() if "btn=0" in l]
            fb = [l.strip() for l in txt.splitlines() if "GUI:img fallback" in l]
            fault = [l.strip() for l in txt.splitlines() if "fault" in l.lower() or "halt" in l.lower()]
            audit = [l.strip() for l in txt.splitlines() if "icon-audit slots" in l]
            print("[%d B] actual=%d btn0=%d fallback=%d fault=%d" %
                  (t, len(ok), len(btn0), len(fb), len(fault)))
            for l in (btn0 + fb + fault + audit): print("   ", l)
        finally:
            q.kill_qemu(proc); time.sleep(1)

if __name__ == "__main__":
    main()
