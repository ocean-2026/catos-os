#!/usr/bin/env python3
"""posix_probe.py -- posix-1206 minimal fork/exec/waitpid live probe.

Boots the CatOS ISO, switches to text mode, formats the disk, then runs the
`posixtest.ce` CE fixture.  The fixture forks a child three times:

  T0-exit0   child execs pecho0.ce (exit 0)  -> parent waitpid: normal, code 0
  T1-exit7   child execs pecho7.ce  (exit 7) -> parent waitpid: normal, code 7
  T2-signaled child spins; parent kills it    -> parent waitpid: signaled

The probe asserts the console carries all three PASS lines and the
`POSIXTEST SUMMARY 3/3` line.  Exit code 0 = all pass, 1 = any FAIL.

Usage:
  python3 tests/posix_probe.py [catos.iso] [--qemu PATH]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                         read_screen, sendkey, type_text,
                         wait_for_prompt)

DEFAULT_ISO = os.path.join(HERE, "..", "kernel_v25", "catos.iso")
MONITOR_PORT = 4512
SHOTS = os.path.join(HERE, "qemu_shots_posix")
os.makedirs(SHOTS, exist_ok=True)

MARKERS = [
    "T0-exit0 PASS",
    "T1-exit7 PASS",
    "T2-signaled PASS",
    "POSIXTEST SUMMARY 3/3",
]


def main():
    iso = DEFAULT_ISO
    qemu = None
    argv = sys.argv[1:]
    while argv:
        a = argv.pop(0)
        if a == "--qemu":
            qemu = argv.pop(0)
        else:
            iso = a
    if qemu is None:
        qemu = find_qemu()

    disk = os.path.join(SHOTS, "disk.img")
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)

    proc, s = boot(qemu, iso, MONITOR_PORT, disk=disk,
                   log=os.path.join(SHOTS, "qemu.log"),
                   serial=os.path.join(SHOTS, "serial.log"))
    failures = []
    try:
        force_text(s)
        if not wait_for_prompt(s, timeout=90.0):
            print("FATAL: shell prompt never appeared")
            return 3
        type_text(s, "format"); sendkey(s, "ret", 1.0)
        sendkey(s, "y", 0.4); sendkey(s, "ret", 15.0)
        if not wait_for_prompt(s, timeout=90.0):
            print("FATAL: no prompt after format")
            return 3

        type_text(s, "clear"); sendkey(s, "ret", 0.8)
        type_text(s, "posixtest.ce"); sendkey(s, "ret", 0.5)

        text = ""
        deadline = time.time() + 30.0
        while time.time() < deadline:
            time.sleep(1.0)
            text = read_screen(s)
            if "POSIXTEST SUMMARY" in text:
                break

        print("=== posixtest console ===\n" + text[-1600:])
        with open(os.path.join(SHOTS, "last_screen.txt"), "w") as fh:
            fh.write(text)

        for m in MARKERS:
            if m not in text:
                failures.append("missing marker: %s" % m)
        # explicit failure lines must not be present
        for bad in ("T0-exit0 FAIL", "T1-exit7 FAIL", "T2-signaled FAIL"):
            if bad in text:
                failures.append("probe reported: %s" % bad)

        if failures:
            for f in failures:
                print("FAIL", f)
            return 1
        print("POSIX-1206 LIVE PROBE PASS (3/3)")
        return 0
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
