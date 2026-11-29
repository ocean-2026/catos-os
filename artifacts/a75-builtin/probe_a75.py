#!/usr/bin/env python3
"""A7.5 on-metal acceptance: installer version+hash dual criterion.

Two boots against the SAME persistent raw disk image (no per-boot staging
copy, so persistence is not masked):

  Boot 1: format + seed.  Append a marker to one seeded builtin doc
          (/appdevelop/HELLO.C), leave every other builtin untouched.
  Boot 2: re-run the boot seeder.  The edited doc must keep the marker
          (kept user-modified); /etc/builtin.ver must be readable and carry
          version=2.82 plus per-file SHA-256 lines.
"""
import os
import re
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, force_text, type_text, sendkey,  # noqa: E402
                         screen_text, wait_for_prompt, cmd, kill_qemu)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
WORK_DISK = os.path.join(HERE, "probe_disk.img")
STAGE_DISK = os.path.join("/tmp", "catos_a75_stage.img")
SERIAL1 = os.path.join(HERE, "serial1.log")
SERIAL2 = os.path.join(HERE, "serial2.log")
PORT = 4481
MARK = "A75MARK"
EDITED = "/appdevelop/HELLO.C"

results = []


def step(name, ok, note=""):
    results.append((name, ok, note))
    print("%s %-34s %s" % ("PASS" if ok else "FAIL", name, note))


def run(s, text, wait=1.0):
    type_text(s, text, 0.02)
    sendkey(s, "ret", wait)


def boot_direct(serial_log):
    qemu = find_qemu()
    if not qemu:
        raise RuntimeError("qemu not found")
    cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
               "-drive", "file=%s,format=raw,if=ide" % STAGE_DISK,
               "-serial", "file:%s" % serial_log]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    sock = None
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", PORT), timeout=5)
            break
        except OSError:
            time.sleep(2)
    if sock is None:
        kill_qemu(proc)
        raise RuntimeError("no monitor")
    return proc, sock


def main():
    if not os.path.isfile(ISO):
        print("ISO not found:", ISO); return 2
    if not os.path.exists(WORK_DISK):
        with open(WORK_DISK, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    # Stage once to a local fs path; BOTH boots reuse this same image so the
    # second boot sees the first boot's writes (no per-boot re-copy).
    import shutil
    shutil.copy2(WORK_DISK, STAGE_DISK)

    # ---------- Boot 1: seed, then edit one builtin --------------------
    proc, s = boot_direct(SERIAL1)
    try:
        force_text(s, settle=10)
        wait_for_prompt(s)
        run(s, "format", 0.8)
        sendkey(s, "y", 0.2)
        sendkey(s, "ret", 3.5)
        wait_for_prompt(s, timeout=30)

        run(s, "clear", 0.5)
        run(s, "echo %s >> %s" % (MARK, EDITED), 1.0)
        run(s, "clear", 0.5)
        run(s, "edit -c %s" % EDITED, 1.0)
        t = screen_text(s)
        step("boot1 marker written to builtin doc", MARK in t, t[-120:])

        run(s, "clear", 0.5)
        run(s, "edit -c /etc/builtin.ver", 1.2)
        t = screen_text(s)
        has_ver = "version=2.82" in t
        has_hash = bool(re.search(r"[0-9a-f]{64}", t))
        step("boot1 manifest written (version + hash)", has_ver and has_hash,
             ("ver=%s hash=%s" % (has_ver, has_hash)))
    finally:
        cmd(s, "quit", 0.5)
        kill_qemu(proc)
        time.sleep(1.5)

    # ---------- Boot 2: persistent volume, re-run seeder --------------
    proc, s = boot_direct(SERIAL2)
    try:
        force_text(s, settle=10)
        wait_for_prompt(s)

        run(s, "clear", 0.5)
        run(s, "edit -c %s" % EDITED, 1.0)
        t = screen_text(s)
        step("boot2 edited doc keeps user version", MARK in t, t[-140:])

        run(s, "clear", 0.5)
        run(s, "edit -c /etc/builtin.ver", 1.2)
        t = screen_text(s)
        step("boot2 manifest still readable",
             "version=2.82" in t and bool(re.search(r"[0-9a-f]{64}", t)),
             t[-160:])

        # untouched builtin still present after second seeder run
        run(s, "clear", 0.5)
        run(s, "ls /bin", 1.0)
        t = screen_text(s)
        step("boot2 untouched builtins still installed", "calc.ce" in t, t[-120:])

        ppm = os.path.join(HERE, "builtin-ver.ppm")
        png = os.path.join(HERE, "builtin-ver.png")
        cmd(s, "screendump %s" % ppm, 1.0)
        for _ in range(10):
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
            time.sleep(0.3)
        if os.path.exists(ppm):
            subprocess.run(["convert", ppm, png], check=False)
            os.remove(ppm)
        print("shot:", png)
    finally:
        cmd(s, "quit", 0.5)
        kill_qemu(proc)

    # serial kept-line evidence (if the guest mirrors to COM1 at all)
    kept = False
    for sp in (SERIAL1, SERIAL2):
        if os.path.isfile(sp):
            kept = kept or ("kept user-modified" in open(sp, "latin-1").read())
    step("kept user-modified marker in console/serial log", kept,
         "serial mirror absent; persistence verified by retained marker" if not kept else "")

    fails = [r for r in results if not r[1]]
    print("steps=%d ok=%d fail=%d" % (len(results), len(results) - len(fails), len(fails)))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
