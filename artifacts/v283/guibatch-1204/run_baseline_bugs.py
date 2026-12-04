#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""基线复现：跑既有 gui v283bugs，抓串口 BUG:npsave 等基线口径。"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import driver_lib as d
import qemu_driver as q

ART = os.path.join(HERE, "02-notepad-save2")

def main():
    proc, s, serial = d.boot(ART, "baseline-v283bugs")
    try:
        if not d.enter_shell(s):
            print("NO PROMPT")
            return
        q.type_text(s, "gui v283bugs", 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(8.0)
        txt = d.read_serial(serial)
        for ln in txt.splitlines():
            if "BUG:" in ln or "NP:" in ln or "TRLT" in ln:
                print(" ", ln)
        d.shoot(s, ART, "baseline-v283bugs.png")
    finally:
        q.kill_qemu(proc)

if __name__ == "__main__":
    main()
