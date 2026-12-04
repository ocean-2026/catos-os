#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""guibatch-1204 通用取证驱动：boot -> shell -> `gui <probe>` -> 留屏截屏 -> 串口落盘。

用法: python3 run_probe.py np05|np06|menu08 [--tag baseline|fixed]
端口固定 4731（regression-ports.md 未占用段；旧 4731 套件本批不并发）。
"""
import os, sys, time, re
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import driver_lib as d
import qemu_driver as q

MAP = {
    "np05":   ("01-notepad-enter",  "np05"),
    "np06":   ("02-notepad-save2",   "np06"),
    "np07":   ("02-notepad-save2",   "np07"),
    "menu08": ("04-menu-icons",     "menu08"),
}


def main():
    probe = sys.argv[1] if len(sys.argv) > 1 else "np05"
    tag = sys.argv[2] if len(sys.argv) > 2 else "run"
    sub, _ = MAP[probe]
    art = os.path.join(HERE, sub)
    os.makedirs(art, exist_ok=True)
    serial = os.path.join(art, "serial-%s-%s.log" % (probe, tag))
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
        q.type_text(s, "gui " + probe, 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(6.0)
        d.shoot(s, art, "%s-%s.png" % (probe, tag))
        # Esc 退出 idle 循环回控制台，便于干净关机
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        try:
            q.type_text(s, "poweroff", 0.3); q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
    finally:
        q.kill_qemu(proc)

    txt = d.read_serial(serial)
    keys = {"np05": "NPF:", "np06": "NPF:", "np07": "NPF:", "menu08": "M08:"}[probe]
    for ln in txt.splitlines():
        if keys in ln or "NP:save" in ln:
            print(" ", ln)
    return 0


if __name__ == "__main__":
    sys.exit(main())
