#!/usr/bin/env python3
"""run_qemu_probe.py -- route-A guest test: boot the shipped CatOS ISO with the
probe disk (clang-built CE C + C++ images) and run both probes in the guest
shell, capturing serial log + screen text as evidence.

Usage:
  python3 tools/clang-eval/run_qemu_probe.py

Lease: follows tests/qemu_lease.sh protocol (acquire/release owner=clang-eval).
Evidence lands in artifacts/review/v296-clang/.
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
SERIAL = os.path.join(OUT, "serial.log")
LEASE = os.path.join(INTEG, "tools", "qemu_lease.sh")
OWNER = "clang-eval"
PORT = 4671

PROBES = [
    ("clangc", [
        "Hello from clang-cross CE!",
        "route A: clang 14 + ld.lld",
        "alloc test:",
    ]),
    ("clangcpp", [
        "Hello from clang C++ probe!",
        "C++ namespace+class+template",
        "box.twice()=42",
        "add<int>=42",
        "add<long>=7",
    ]),
]

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-28s %s" % ("PASS" if ok else "FAIL", name, note))


def lease(action):
    subprocess.run(["sh", LEASE, action, OWNER, "20"], check=False)


def save_text(fname, text):
    with open(os.path.join(OUT, fname), "w") as fh:
        fh.write(text)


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

        for name, markers in PROBES:
            cmd = "run /bin/%s.ce" % name
            print("== guest: %s" % cmd)
            q.type_text(sock, "clear")
            q.sendkey(sock, "ret", 0.6)
            q.type_text(sock, cmd)
            q.sendkey(sock, "ret", 3.0)
            time.sleep(3.0)
            text = q.screen_text(sock)
            save_text("screen-%s.txt" % name, q.read_screen(sock))
            for m in markers:
                check("%s: %s" % (name, m), m in text,
                      text[-120:].replace("\n", " | "))
            # HMP screendump as a static frame
            ppm = os.path.join(OUT, "shot-%s.ppm" % name)
            q.cmd(sock, "screendump %s" % ppm, 1.5)

        # serial log snapshot
        try:
            time.sleep(0.5)
            print("serial log: %s (%d bytes)" %
                  (SERIAL, os.path.getsize(SERIAL)))
        except OSError:
            pass
    finally:
        if proc is not None:
            q.kill_qemu(proc)
        lease("release")

    failed = [r for r in results if not r[1]]
    print("\n== summary: %d/%d PASS ==" % (len(results) - len(failed), len(results)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
