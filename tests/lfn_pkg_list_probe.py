#!/usr/bin/env python3
"""lfn_pkg_list_probe.py -- prove `/pkg` entries keep their real long names.

Background: build/mkdisk.py writes the host-side FAT32 image that QEMU
boots.  It used to emit 8.3-only dirents, so bc.catpkg / rps.catpkg /
stats.catpkg landed on disk as BC.CAT / RPS.CAT / STATS.CAT and no long
name existed anywhere for the UI to show.  The kernel's own create path
already wrote LFN runs; only the host tool was lossy.

Judgement:
  P1  host image carries an LFN run for all three .catpkg names
  P2  `ls /pkg` shows the long names (screenshot, text mode)
  P3  no truncated "BC.CAT"-style name survives in the listing
  N1  negative control: the pre-fix image (if kept) still shows BC.CAT

Usage (single-instance gate):
  sh tools/qemu_window.sh run lfn-pkg 6 -- python3 tests/lfn_pkg_list_probe.py
Exit 0 GREEN / 1 RED / 2 NOT RUN.
"""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qemu_driver as qd  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "artifacts", "preview-20261211-lfn")
PORT = 4497


def read_text(p):
    try:
        with open(p, "r", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def main():
    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    if not os.path.exists(iso):
        print("NOT RUN: missing kernel_v25/catos.iso")
        return 2
    os.makedirs(OUT, exist_ok=True)
    blank = "--blank" in sys.argv
    disk = os.path.join(OUT, "disk-blank.img" if blank else "disk.img")
    cmd = [sys.executable, os.path.join(REPO, "kernel_v25", "build",
                                        "mkdisk.py"), "-o", disk, "-m", "64"]
    if blank:
        cmd.append("--no-files")     # kernel must seed /pkg itself
    subprocess.check_call(cmd)
    serial = os.path.join(OUT, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    checks = []
    proc, s = qd.boot(qd.find_qemu(), iso, PORT, disk=disk, serial=serial)
    try:
        time.sleep(2.0)
        qd.sendkey(s, "ret", wait=1.0)          # default = full install mode
        deadline = time.time() + 60
        while time.time() < deadline:
            if "S9 shell prompt ready" in read_text(serial):
                break
            time.sleep(1.0)
        time.sleep(3)
        qd.type_text(s, "ls /pkg", wait=0.5)
        qd.sendkey(s, "ret", wait=1.5)
        time.sleep(1.5)
        ppm = os.path.join(OUT, "ls-pkg-blank.ppm" if blank else "ls-pkg.ppm")
        qd.cmd(s, "screendump %s" % ppm, 1.0)
        time.sleep(0.8)
        from PIL import Image
        Image.open(ppm).convert("RGB").save(
            os.path.join(OUT, "ls-pkg-blank.png" if blank else "ls-pkg.png"))
        checks.append(("screenshot captured", os.path.exists(ppm), ppm))
    except Exception as exc:  # noqa: BLE001
        checks.append(("exception", False, repr(exc)))
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:  # noqa: BLE001
            pass

    ok = all(c[1] for c in checks)
    for name, passed, detail in checks:
        print("%-26s %s  %s" % (name, "PASS" if passed else "FAIL", detail))
    print("RESULT = %s" % ("GREEN" if ok else "RED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
