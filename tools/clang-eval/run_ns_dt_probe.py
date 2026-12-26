#!/usr/bin/env python3
"""run_ns_dt_probe.py -- guest test for the verbatim Northstar datetime.c
probe (Tier-0 acceptance of the v2.96/v2.97 clang evaluation line).

Boots the shipped CatOS ISO with the probe disk, runs /bin/ns_dt.ce in the
guest shell and captures serial log + screen text as evidence.

Usage:
  python3 tools/clang-eval/run_ns_dt_probe.py

Lease: tests/qemu_lease.sh protocol, owner=clang-eval, <=5 min, released in
finally. Evidence lands in artifacts/review/v296-clang/.
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
INTEG = "/home/user/wt/integ"

sys.path.insert(0, os.path.join(INTEG, "tests"))
import qemu_driver as q  # noqa: E402

OUT = os.path.join(ROOT, "artifacts", "review", "v296-clang")
os.makedirs(OUT, exist_ok=True)
ISO = os.path.join(INTEG, "kernel_v25", "catos.iso")
DISK = os.path.join(OUT, "probe_disk.img")
SERIAL = os.path.join(OUT, "serial-nsdt.log")
LEASE = os.path.join(INTEG, "tools", "qemu_lease.sh")
OWNER = "clang-eval"
PORT = 4672

PROBE = "ns_dt"
# The title line ("ns_dt: verbatim Northstar datetime.c") is printed first and
# may scroll off the captured frame; it is informational, not a PASS gate.
MARKERS = [
    "ok: days 2026-12-26 == 20813",
    "ok: civil_from_days(20813) == 2026/12/26",
    "ok: rd_time -> ms=45045500",
    "ok: rd_date -> 2026/12/26",
    "ok: iso_week1_monday(2026) = 20451",
    "ns_dt: ALL PASS",
]

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-40s %s" % ("PASS" if ok else "FAIL", name, note))


def lease(action):
    subprocess.run(["sh", LEASE, action, OWNER, "5"], check=False)


def main():
    if not os.path.isfile(ISO):
        print("FATAL: ISO missing: %s" % ISO)
        return 2
    if not os.path.isfile(DISK):
        print("FATAL: probe disk missing: %s (run make_probe_disk.py)" % DISK)
        return 2

    lease("acquire")
    proc = None
    try:
        qemu = q.find_qemu()
        if not qemu:
            print("FATAL: qemu-system-i386 not found")
            return 2
        print("qemu: %s" % qemu)
        proc, sock = q.boot(qemu, ISO, PORT, disk=DISK, serial=SERIAL,
                             monitor_wait=50)
        time.sleep(12.0)
        q.sendkey(sock, "esc", 1.0)
        q.force_text(sock)
        if not q.wait_for_prompt(sock, 120.0):
            check("shell prompt", False, "no prompt after force_text")
            return 2

        q.type_text(sock, "clear")
        q.sendkey(sock, "ret", 0.6)
        q.type_text(sock, "run /bin/ns_dt.ce")
        q.sendkey(sock, "ret", 3.0)
        time.sleep(3.0)

        text = q.screen_text(sock)
        with open(os.path.join(OUT, "screen-ns_dt.txt"), "w") as fh:
            fh.write(q.read_screen(sock))
        for m in MARKERS:
            check(m, m in text, text[-160:].replace("\n", " | "))

        ppm = os.path.join(OUT, "shot-ns_dt.ppm")
        q.cmd(sock, "screendump %s" % ppm, 1.5)
        try:
            print("serial log: %s (%d bytes)" %
                  (SERIAL, os.path.getsize(SERIAL)))
        except OSError:
            pass
    finally:
        if proc is not None:
            q.kill_qemu(proc)
        lease("release")

    failed = [r for r in results if not r[1]]
    print("\n== summary: %d/%d PASS ==" %
          (len(results) - len(failed), len(results)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
