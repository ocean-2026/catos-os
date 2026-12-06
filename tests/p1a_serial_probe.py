#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""P1-a 串口判据：boot 期必须出现 `SB:heap ok 8000000 B`（或 `SB:alloc fail`）。"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q  # noqa: E402

OUT = os.path.join(REPO, "artifacts", "gate", "P1A-20261207")
PORT = 4731


def main():
    os.makedirs(OUT, exist_ok=True)
    serial = os.path.join(OUT, "serial-boot.log")
    if os.path.exists(serial):
        os.remove(serial)
    proc, s = q.boot(q.find_qemu(None), os.path.join(REPO, "kernel_v25", "catos.iso"),
                     PORT, serial=serial,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    try:
        t0 = time.time()
        blob = ""
        while time.time() - t0 < 150:
            try:
                blob = open(serial, "rb").read().decode("utf-8", "replace")
            except OSError:
                blob = ""
            if "SB:heap ok" in blob or "SB:alloc fail" in blob:
                break
            time.sleep(1.0)
        time.sleep(1.0)
        try:
            blob = open(serial, "rb").read().decode("utf-8", "replace")
        except OSError:
            blob = ""
    finally:
        q.kill_qemu(proc)
    ok = "SB:heap ok 8000000 B" in blob
    fail = "SB:alloc fail" in blob
    print("serial bytes=%d" % len(blob))
    for line in blob.splitlines():
        if "SB:" in line or "_bss" in line or "kvheap" in line.lower():
            print("  | " + line[:100])
    print("SB_HEAP_OK=%s SB_ALLOC_FAIL=%s" % (ok, fail))
    return 0 if (ok and not fail) else 1


if __name__ == "__main__":
    sys.exit(main())
