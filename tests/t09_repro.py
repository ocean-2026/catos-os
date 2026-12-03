#!/usr/bin/env python3
"""t09_repro.py -- T-2026-12-03-09 repro driver with COM1 serial capture.

Mirrors vprobe_regress.py's `fr` flow, but boots QEMU with
`-serial file:<out>` so the ring0 fault breadcrumb ([intr] exc ... eip/cr2/
eax/esp) lands on disk even when the guest halts on the crash screen.

usage:
  python3 tests/t09_repro.py [catos.iso] [--serial PATH] [--only CASE]
"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import subprocess
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, cmd, force_text, kill_qemu,  # noqa
                         screen_text, sendkey, type_text, wait_for_prompt)

REPO = os.path.dirname(HERE)
MONITOR_PORT = 4473
CASES = ["fr", "cat", "hw", "str", "strcpy", "wr", "fw", "pw"]
CRASH_MARKERS = ("page fault", "kernel fault", "system halted")


def main():
    args = sys.argv[1:]
    iso = os.path.abspath(args.pop(0)) if args and not args[0].startswith("--") \
        else os.path.join(REPO, "kernel_v25", "catos.iso")
    serial = "/tmp/t09_repro.serial.log"
    only = None
    if "--serial" in args:
        i = args.index("--serial"); serial = args[i + 1]; del args[i:i + 2]
    if "--only" in args:
        i = args.index("--only"); only = args[i + 1]; del args[i:i + 2]
    cases = [only] if only else CASES

    qemu = find_qemu(None)
    disk = os.path.join(HERE, "qemu_disk_vprobe.img")
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    if os.path.exists(serial):
        os.remove(serial)

    proc, s = boot(qemu, iso, MONITOR_PORT, disk=disk,
                   extra_args=["-serial", "file:" + serial])
    force_text(s)
    results = []
    try:
        if not wait_for_prompt(s, timeout=120.0):
            print("FATAL: prompt never appeared"); return 3
        type_text(s, "format"); sendkey(s, "ret", 1.0)
        sendkey(s, "y", 0.4); sendkey(s, "ret", 15.0)
        wait_for_prompt(s, timeout=90.0)
        type_text(s, "clear"); sendkey(s, "ret", 0.6)

        halted = False
        for case in cases:
            if halted:
                results.append((case, False, "already halted")); continue
            type_text(s, "clear"); sendkey(s, "ret", 0.6)
            type_text(s, "run /bin/vprobe.ce %s" % case); sendkey(s, "ret", 1.5)
            ok, crashed = False, False
            deadline = time.time() + 35.0
            last = ""
            while time.time() < deadline:
                last = screen_text(s)
                low = last.lower()
                if any(m in low for m in CRASH_MARKERS):
                    crashed = True; break
                if "VPROBE %s PASS" % case in last:
                    ok = True; break
                if "VPROBE %s FAIL" % case in last:
                    break
                time.sleep(0.4)
            results.append((case, ok, "fault: %s" % last[-220:] if crashed else
                            ("PASS" if ok else "FAIL/timeout")))
            if crashed:
                halted = True
    finally:
        kill_qemu(proc)

    for name, ok, note in results:
        print("%-4s %-6s %s" % ("PASS" if ok else "FAIL", name, note))
    print("serial:", serial)
    return 0 if all(ok for _, ok, _ in results) else 1


if __name__ == "__main__":
    sys.exit(main())
