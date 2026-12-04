#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""np07s 分态留屏截图：boot -> shell -> `gui np07s <stage>` -> 截屏 -> 串口落盘。

用法: python3 run_np07s.py dlg|cancel|nosave|save|clean
"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import driver_lib as d
import qemu_driver as q

ART = os.path.join(HERE, "02-notepad-save2")


def main():
    stage = sys.argv[1] if len(sys.argv) > 1 else "dlg"
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "serial-np07-%s.log" % stage)
    if os.path.exists(serial):
        os.remove(serial)

    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, d.ISO, d.PORT, disk=d.DISK,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                 "-serial", "file:" + serial])
    try:
        if not d.enter_shell(s):
            print("FATAL: no prompt")
            return 3
        q.type_text(s, "clear", 0.3)
        q.sendkey(s, "ret", 0.5)
        q.type_text(s, "gui np07s " + stage, 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(6.0)
        d.shoot(s, ART, "np07-%s.png" % stage)
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        try:
            q.type_text(s, "poweroff", 0.3); q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
    finally:
        q.kill_qemu(proc)

    txt = d.read_serial(serial)
    for ln in txt.splitlines():
        if "NPF:" in ln:
            print(" ", ln)
    return 0


if __name__ == "__main__":
    sys.exit(main())
