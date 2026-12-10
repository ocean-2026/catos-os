#!/usr/bin/env python3
"""T-31 four-step closed loop:
  1. boot ISO + fresh disk, run `install` (installer writes disk),
  2. quit, preserve the installed image,
  3. boot that image standalone (no ISO), capture serial + frame,
  4. report verdicts.

Evidence: artifacts/t31/serial/, artifacts/t31/frames/.
"""
import os, shutil, socket, subprocess, sys, time, re

ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q
from qemu_regress import ppm_to_png

QEMU = "/home/user/.local/bin/qemu-system-i386"
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SEED = "/tmp/catos_disk.img"
WORK = "/tmp/t31_work.img"
INSTALLED = "/tmp/t31_installed.img"
SER_DIR = os.path.join(ROOT, "artifacts", "t31", "serial")
FR_DIR = os.path.join(ROOT, "artifacts", "t31", "frames")
os.makedirs(SER_DIR, exist_ok=True); os.makedirs(FR_DIR, exist_ok=True)

def read_serial(p):
    if not os.path.exists(p): return ""
    with open(p, "r", errors="replace") as f: return f.read()

def spawn_disk_only(img, port, serial, ppm):
    cmd = [QEMU, "-m", "256", "-no-reboot", "-net", "none",
           "-drive", "file=%s,format=raw,if=ide" % img,
           "-boot", "order=c", "-display", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
           "-serial", "file:" + serial]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sock = None
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=5)
            break
        except OSError:
            time.sleep(2)
    return proc, sock

def main():
    # ---- step 1: install from ISO -------------------------------------
    shutil.copy(SEED, WORK)
    s1 = os.path.join(SER_DIR, "install-run.log")
    if os.path.exists(s1): os.remove(s1)
    proc, sock = q.boot(QEMU, ISO, 13882, disk=WORK, serial=s1, monitor_wait=40)
    staged = q.boot.staged_disk
    try:
        time.sleep(10.0)
        q.type_text(sock, "install"); q.sendkey(sock, "ret", 1.0)
        time.sleep(40.0)
        t1 = read_serial(s1)
        for line in t1.splitlines():
            if "INSTALL" in line: print("  |", line)
        ok1 = "INSTALL: complete" in t1
        print("STEP1 install:", "COMPLETE" if ok1 else "FAILED")
        if not ok1: return 1
        # preserve the installed staged image before atexit cleans it
        shutil.copy(staged, INSTALLED)
        print("preserved installed image ->", INSTALLED)
    finally:
        q.cmd(sock, "quit", 0.5)
        try: proc.wait(timeout=5)
        except Exception: proc.kill()

    # ---- step 2/3: standalone disk boot (no ISO) -----------------------
    s2 = os.path.join(SER_DIR, "disk-only-boot.log")
    if os.path.exists(s2): os.remove(s2)
    ppm = os.path.join(FR_DIR, "disk-only-boot.ppm")
    png = os.path.join(FR_DIR, "disk-only-boot.png")
    proc2, sock2 = spawn_disk_only(INSTALLED, 13883, s2, ppm)
    try:
        deadline = time.time() + 60
        t2 = ""
        while time.time() < deadline:
            time.sleep(2.0)
            t2 = read_serial(s2)
            if "S9 shell prompt ready" in t2 or "S0 shell_run enter" in t2:
                break
        time.sleep(3.0)
        q.cmd(sock2, "screendump %s" % ppm, 0.6)
        time.sleep(1.0)
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            ppm_to_png(ppm, png)
        t2 = read_serial(s2)
        for line in t2.splitlines():
            if "BOOTDEV" in line or "S0 shell" in line or "S9" in line:
                print("  |", line)
        boot_ok = ("disk-stage1" in t2 and "0x43415431" in t2 and
                   ("shell prompt ready" in t2 or "S0 shell_run enter" in t2))
        print("STEP3 standalone disk boot:", "OK" if boot_ok else "FAILED")
        return 0 if boot_ok else 2
    finally:
        q.cmd(sock2, "quit", 0.5)
        try: proc2.wait(timeout=5)
        except Exception: proc2.kill()

if __name__ == "__main__":
    sys.exit(main())
