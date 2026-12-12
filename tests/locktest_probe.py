#!/usr/bin/env python3
"""locktest_probe.py -- J7 mutex/waitqueue on-metal regression.

Boots the ISO, reaches the text shell, runs the kernel builtin `locktest`,
and reads the five `LK:` assertion lines off the COM1 serial:

  1. LK:mutex  sum=10000 expect=10000 PASS   -- 16 tasks x 625, no lost update
  2. LK:reentry depth=2 held=1 released=1 PASS -- same-tid recursive lock
  3. LK:wq one sleeps=1000 wakes=1000 PASS    -- single-wake wq
  4. LK:wq all  sleeps=1000 wakes=1000 PASS    -- broadcast wq
  5. LK:isr   rounds=1000 lost=0 PASS          -- ISR-context wake, zero loss

All five must be PASS; any FAIL line or missing line = gate RED.

usage: python3 tests/locktest_probe.py [catos.iso] [--out DIR]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, force_text, kill_qemu,
                         screen_text, type_text,
                         sendkey, wait_for_prompt)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
MONITOR_PORT = 4471

EXPECT_LINES = [
    r"^LK:mutex sum=10000 expect=10000 PASS$",
    r"^LK:reentry depth=2 held=1 released=1 PASS$",
    r"^LK:wq one sleeps=1000 wakes=1000 PASS$",
    r"^LK:wq all sleeps=1000 wakes=1000 PASS$",
    r"^LK:isr rounds=1000 lost=0 PASS$",
]


def read_serial(path):
    try:
        with open(path, "r", errors="ignore") as fh:
            return fh.read()
    except OSError:
        return ""


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    iso = os.path.abspath(args[0]) if args else ISO
    out_dir = os.path.join(REPO, "artifacts", "lock-1212")
    if "--out" in sys.argv:
        i = sys.argv.index("--out")
        out_dir = sys.argv[i + 1]
    os.makedirs(out_dir, exist_ok=True)
    serial = os.path.join(out_dir, "serial-locktest.txt")
    if os.path.exists(serial):
        os.remove(serial)

    qemu = find_qemu(None)
    if not qemu:
        print("qemu-system-i386 not found")
        return 2
    if not os.path.isfile(iso):
        print("ISO not found: %s" % iso)
        return 2

    proc, s = boot(qemu, iso, MONITOR_PORT, disk=None,
                   serial=serial,
                   extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    try:
        # Bare-shell guest: no wizard to exit.  force_text does the blind
        # text/y/ret and polls until the text back-end owns 0xB8000.
        force_text(s)
        if not wait_for_prompt(s, timeout=60.0):
            print("FATAL: no prompt after boot")
            return 3

        type_text(s, "locktest")
        sendkey(s, "ret", 1.0)

        # diagnostic: what does the shell screen show after 8s?
        time.sleep(8.0)
        print("=== screen after locktest ===\n" + screen_text(s)[-800:])

        deadline = time.time() + 90.0
        lines = []
        while time.time() < deadline:
            text = read_serial(serial)
            lines = [ln.strip() for ln in text.splitlines() if ln.startswith("LK:")]
            if len(lines) >= len(EXPECT_LINES):
                break
            # crash banner in serial?
            if "ring0 kernel fault" in text or "system halted" in text:
                print("FATAL: guest halted")
                return 1
            time.sleep(0.8)

        text = read_serial(serial)
        print("=== LK: serial lines ===")
        for ln in lines:
            print(ln)

        ok = True
        failures = []
        for pattern in EXPECT_LINES:
            if not any(re.match(pattern, ln) for ln in lines):
                ok = False
                failures.append("missing/FAIL: %s" % pattern)
        # any explicit FAIL line
        for ln in lines:
            if ln.endswith("FAIL"):
                ok = False
                failures.append(ln)

        if not ok:
            for f in failures:
                print("FAIL " + f)
            print("RESULT=FAIL")
            return 1

        print("RESULT=PASS")
        return 0
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
