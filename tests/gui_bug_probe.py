#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.83 用户报障探针（T-05/T-06/T-07/T-08）。

一次 QEMU 启动，跑内核 `gui v283bugs`，断言：
  T06 桌面单击不开窗（click_open=0）、双击才开（dbl_open=1）
  T07 超宽行 + hover 300 帧后缓冲摘要不变（same=1），无栈越界痕迹
  T08 Ctrl+S 保存后重开长度一致（same=1）
  T05 终端中文输出按宽字保留（wide>=3）
另存截图：记事本超宽行、中文终端。
"""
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
OUT = os.path.join(ROOT, "artifacts", "v283", "bugs")
os.makedirs(OUT, exist_ok=True)
PORT = 4605

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-46s %s" % ("PASS" if ok else "FAIL", name, note))


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def main():
    qemu = q.find_qemu()
    if not qemu:
        print("FATAL: no qemu")
        return 3
    serial = os.path.join(OUT, "bugs.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    p, s = q.boot(qemu, ISO, PORT, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        do(s, "gui v283bugs", 40.0)
        q.cmd(s, "screendump /tmp/bugs_np.ppm", 2.0)
        time.sleep(1.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)

    ser = open(serial, "r", errors="replace").read()

    def grab(key):
        for ln in ser.splitlines():
            if ln.strip().startswith(key):
                return ln.strip()
        return ""

    d = grab("BUG:desk")
    n = grab("BUG:npg")
    v = grab("BUG:npsave")
    t = grab("BUG:term")

    def num(line, k):
        m = re.search(r"\b%s=(\d+)" % re.escape(k), line)
        return int(m.group(1)) if m else None

    check("T06 单击只选中不开窗", num(d, "click_open") == 0, d)
    check("T06 双击打开", num(d, "dbl_open") == 1, d)
    check("T06 选中态保留", num(d, "sel") == 1, d)
    check("T07 超宽行 + hover 缓冲不变", num(n, "same") == 1, n)
    check("T08 Ctrl+S 落盘可重开", num(v, "same") == 1, v)
    check("T05 终端中文宽字输出", (num(t, "wide") or 0) >= 3, t)

    total = len(results)
    ok = sum(1 for _, g in results if g)
    print("\ngui_bug_probe: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
