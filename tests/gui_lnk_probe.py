#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.83 R15 `.lnk` 探针：桌面双击 .lnk 打开目标 / 链深 4 / 非绝对路径报错。"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "lnk")
os.makedirs(OUT, exist_ok=True)
PORT = 4612


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def main():
    qemu = q.find_qemu()
    serial = os.path.join(OUT, "lnk.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    p, s = q.boot(qemu, ISO, PORT, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])
    try:
        time.sleep(12.0)
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(s)
        if not q.wait_for_prompt(s, 120.0):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        do(s, "gui lnkprobe", 25.0)
        do(s, "lnk chain 5", 3.0)
        do(s, "lnk /l2.lnk", 2.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)

    ser = open(serial, "r", errors="replace").read()
    res = []

    def check(n, ok, note=""):
        res.append(ok)
        print("%-4s %-40s %s" % ("PASS" if ok else "FAIL", n, note))

    pl = [l for l in ser.splitlines() if l.strip().startswith("LNK:probe")]
    ch5 = [l for l in ser.splitlines() if l.strip().startswith("LNK:chain5")]
    ch3 = [l for l in ser.splitlines() if l.strip().startswith("LNK:chain3")]
    bad = [l for l in ser.splitlines() if l.strip().startswith("LNK:bad")]
    shl = [l for l in ser.splitlines() if l.strip().startswith("lnk chain 5 ->")]
    p0 = pl[0] if pl else ""
    check("R15a 桌面双击 .lnk 打开目标", " np=1 " in p0 and "path=/notes.txt" in p0, p0)
    check("R15b 5 层链报 too-deep", ch5 and "rc=too-deep" in ch5[0], ch5[0] if ch5 else "")
    check("R15c 3 层链可解析", ch3 and "rc=ok" in ch3[0] and "tgt=/lnkend.txt" in ch3[0],
          ch3[0] if ch3 else "")
    check("R15d 非绝对路径报 bad-path", bad and "rc=bad-path" in bad[0], bad[0] if bad else "")
    check("R15e shell `lnk chain 5` 也报 too-deep",
          bool(shl) and "too-deep" in shl[0], shl[0] if shl else "")
    print("\ngui_lnk_probe: %d/%d PASS" % (sum(res), len(res)))
    return 0 if all(res) else 1


if __name__ == "__main__":
    sys.exit(main())
