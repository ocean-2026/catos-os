#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.93 CDE 借鉴收尾探针：`gui cde` -> 串口 `GUI:cde ... result=1`。

覆盖：活动窗口内 Tab/Shift+Tab 焦点循环、控件内拖动 20px 取消 click、
点击松开命中、顶层窗口纯位移复用有效 surface（surf_reuse>=1）。
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "desktop-icons", "round5")
VPROBE_DISK = os.path.join(HERE, "qemu_disk_vprobe.img")
os.makedirs(ART, exist_ok=True)


def main():
    serial = os.path.join(ART, "serial-cde.log")
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, 4623, disk=VPROBE_DISK,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                 "-serial", "file:" + serial])
    line = None
    try:
        q.force_text(s, settle=10)
        if not q.wait_for_prompt(s, timeout=90):
            raise RuntimeError("no shell prompt")
        q.type_text(s, "gui cde", 0.05)
        q.sendkey(s, "ret", 1.0)
        deadline = time.time() + 12.0
        while time.time() < deadline:
            if os.path.exists(serial):
                txt = open(serial, "r", encoding="utf-8", errors="replace").read()
                for ln in txt.splitlines():
                    if "GUI:cde" in ln:
                        line = ln
                        break
            if line:
                break
            time.sleep(0.3)
        print("  [cde]", line or "NO RESULT")
        if not line or "result=1" not in line:
            return 1
        return 0
    finally:
        q.kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
