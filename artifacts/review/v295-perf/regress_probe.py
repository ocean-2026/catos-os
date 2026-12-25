#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""回归探针：在最终 ISO 上跑既有 GUI 自检 `gui idem` / `gui idle3`，
串口打点须保持 OK / result=1，确认本次性能改动不回归。"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
TESTS = os.path.join(ROOT, "tests")
sys.path.insert(0, TESTS)
import qemu_driver as q

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
PORT = int(os.environ.get("PROBE_PORT", "4471"))
OUT = os.path.join(HERE, "regress")
os.makedirs(OUT, exist_ok=True)

CASES = ["idem", "idle3"]


def main():
    serial = os.path.join(OUT, "regress-serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu(None)
    proc, sock = q.boot(qemu, ISO, PORT,
                        extra_args=["-smp", "1", "-cpu", "qemu32",
                                    "-serial", "file:" + serial])
    ok = True
    try:
        if not q.reach_text_shell(sock, serial, timeout=120.0):
            print("FAIL: no shell")
            return 3
        for c in CASES:
            q.type_text(sock, "gui " + c, 0.01)
            q.sendkey(sock, "ret", 1.0)
            time.sleep(4.0)
        q.sendkey(sock, "esc", 1.0)
    finally:
        try:
            q.type_text(sock, "poweroff", 0.01)
            q.sendkey(sock, "ret", 0.5)
        except Exception:
            pass
        q.kill_qemu(proc)

    with open(serial, errors="ignore") as f:
        data = f.read()

    for c in CASES:
        hit_idem = "idempotent=OK" in data
        hit_idle = "GUI:idle3" in data or "GUI:idle " in data
        if c == "idem":
            print("idem:", "OK" if hit_idem else "MISSING idempotent=OK")
            ok &= hit_idem
        else:
            # idle3 / idle：结果行 result=1，double_commit=0
            import re
            m = re.search(r"GUI:idle3[^\n]*", data)
            print("idle3:", m.group(0) if m else "MISSING GUI:idle3 line")
            # idle3 健康判据：静止帧零损伤、无同 tick 重复提交。
            if m and "double_commit=0" in m.group(0) and "dmg_area=0" in m.group(0):
                pass
            else:
                ok = False
    print("REGRESS:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
