#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""decl-img / bad-only fallback 计数 / hover 态上机取证（只读，valid 播种盘）。"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q
from audit_a import make_disk, OK_VALID, FOLDER_VALID, boot, shoot, gui

def run(cmd, tag, port):
    disk = make_disk("valid-a2", OK_VALID, FOLDER_VALID)
    serial = os.path.join(HERE, "serial-a2-%s.log" % tag)
    if os.path.exists(serial): os.remove(serial)
    proc, s = boot(disk, port, serial)
    try:
        gui(s, cmd, 6.0)
        txt = open(serial, encoding="utf-8", errors="replace").read()
        fb = [l.strip() for l in txt.splitlines() if "fallback" in l]
        for ln in txt.splitlines():
            if "GUI:decl-img" in ln or "fallback" in ln or "fault" in ln.lower():
                print("[%s] %s" % (tag, ln.strip()))
        print("[%s] fallback_line_count=%d" % (tag, len(fb)))
        shoot(s, os.path.join(HERE, "a2-%s.png" % tag))
    finally:
        q.kill_qemu(proc); time.sleep(1)

if __name__ == "__main__":
    run("gui shot-decl-img", "decl", 4781)
    run("gui shot-icons-bad", "bad", 4782)
    run("gui shot-icons-hover", "hover", 4783)
