#!/usr/bin/env python3
"""Scratch runner: boot CatOS ISO+disk on fixed monitor port 4733, send one
`gui <sub>` command, wait for a result prefix, dump the serial log.

Usage: python3 _boot_run.py <sub> <needle> <out_serial> [--settle 14]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
DISK = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
PORT = 4733


def main():
    sub = sys.argv[1]
    needle = sys.argv[2]
    out = sys.argv[3]
    settle = 14.0
    if "--settle" in sys.argv:
        settle = float(sys.argv[sys.argv.index("--settle") + 1])

    qemu = q.find_qemu()
    if not qemu:
        print("FATAL: no qemu")
        return 2
    if os.path.exists(out):
        os.remove(out)
    proc, sock = q.boot(qemu, ISO, PORT, disk=None,
                        extra_args=["-serial", "file:" + out])
    try:
        time.sleep(settle)
        q.sendkey(sock, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(sock)
        if not q.wait_for_prompt(sock, timeout=120.0):
            print("FATAL: no shell prompt")
            return 2
        q.type_text(sock, "gui " + sub)
        q.sendkey(sock, "ret", 1.0)
        # wait for needle in serial file
        deadline = time.time() + 40.0
        line = None
        while time.time() < deadline:
            try:
                raw = open(out, "r", encoding="utf-8", errors="replace").read()
            except OSError:
                raw = ""
            line = next((ln for ln in raw.splitlines() if needle in ln), None)
            if line:
                break
            time.sleep(0.5)
        print("=== needle:", needle, "===")
        print(line if line else "<no result line>")
        # dump tail of serial for context
        try:
            raw = open(out, "r", encoding="utf-8", errors="replace").read()
            print("--- serial tail ---")
            print("\n".join(raw.splitlines()[-40:]))
        except OSError:
            pass
        return 0 if line else 1
    finally:
        q.kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
