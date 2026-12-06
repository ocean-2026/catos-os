#!/usr/bin/env python3
"""T-2026-12-06-02 upper layer: does `[NP:save]` (a DIRECT ser_write in
gui/notepad.c:675) reach the serial file after the v2.83 GUI takes over?

The report says it does not.  tests/serial_probe.py already proved the UART
still emits bytes after GUI frames ([CE] spawn ...), so if NP:save is missing
the write path is not the problem -- the save code never ran.

No screen scraping: gfx24 boot means 0xB8000 is empty, so the script types
blind and reads only the serial byte stream.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, kill_qemu, sendkey,  # noqa: E402
                         type_text)

REPO = os.path.dirname(HERE)


def main():
    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    out = os.path.join(REPO, "artifacts", "nightshift", "ser")
    os.makedirs(out, exist_ok=True)
    log = os.path.join(out, "serial-notepad.log")
    if os.path.exists(log):
        os.remove(log)
    disk = os.path.join(HERE, "qemu_disk_ot.img")
    proc, s = boot(find_qemu(None), iso, 4488, disk=disk.replace("\\", "/"),
                   serial=log)

    def size():
        try:
            return os.path.getsize(log)
        except OSError:
            return 0

    def tag(t):
        print("%-28s %6d B" % (t, size()))

    try:
        time.sleep(20)
        tag("boot")
        type_text(s, "gui notepad"); sendkey(s, "ret", 4.0)
        tag("after gui notepad")
        type_text(s, "QAHELLO"); sendkey(s, "ret", 0.5)
        tag("after typing")
        sendkey(s, "ctrl-s", 3.0)
        tag("after ctrl-s")
        time.sleep(2.0)
        tag("settle")
        blob = open(log, "rb").read().decode("utf-8", "replace")
        for needle in ("NP:save", "GUI:desk key=enter", "[CE] spawn", "GUI:frame"):
            print("  %-22s %s" % (needle, "PRESENT" if needle in blob else "MISSING"))
    finally:
        kill_qemu(proc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
