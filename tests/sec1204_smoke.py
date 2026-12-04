#!/usr/bin/env python3
"""Smoke boot for sec-1204: verify QEMU + text backend + prompt come up."""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, kill_qemu, screen_text,
                         sendkey, type_text, wait_for_prompt, force_text)

REPO = os.path.dirname(HERE)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
PORT = 4731

def main():
    qemu = find_qemu(None)
    print("qemu:", qemu)
    disk = os.path.join(HERE, "qemu_disk_sec1204_smoke.img")
    if os.path.exists(disk): os.remove(disk)
    with open(disk, "wb") as f: f.truncate(64 * 1024 * 1024)
    proc, s = boot(qemu, ISO, PORT, disk=disk)
    try:
        force_text(s)
        if not wait_for_prompt(s, timeout=120):
            print("FATAL: no prompt"); return 3
        type_text(s, "whoami"); sendkey(s, "ret", 1.5)
        print("=== screen ===")
        print(screen_text(s))
    finally:
        kill_qemu(proc)
    return 0

if __name__ == "__main__":
    sys.exit(main())
