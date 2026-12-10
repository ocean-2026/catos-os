#!/usr/bin/env python3
"""T-31 install smoke probe: boot ISO + fresh disk, run `install`, capture
the installer serial trace.  Evidence goes to artifacts/t31/serial/.
"""
import os, shutil, sys, time, socket

ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q

QEMU = "/home/user/.local/bin/qemu-system-i386"
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
DISK_SEED = "/tmp/catos_disk.img"
SERIAL = os.path.join(ROOT, "artifacts", "t31", "serial", "install-run.log")
PORT = 13881

def main():
    os.makedirs(os.path.dirname(SERIAL), exist_ok=True)
    staged_disk = "/tmp/t31_disk.img"
    shutil.copy(DISK_SEED, staged_disk)
    if os.path.exists(SERIAL):
        os.remove(SERIAL)

    proc, sock = q.boot(QEMU, ISO, PORT, disk=staged_disk, serial=SERIAL,
                       monitor_wait=40)
    try:
        # The shell reports readiness over COM1 ("S9 shell prompt ready");
        # the gfx console hides the text prompt from screen scraping, so
        # settle on a fixed delay then type the command to the PS/2 queue.
        time.sleep(10.0)
        print("PROBE: sending `install`")
        q.type_text(sock, "install")
        q.sendkey(sock, "ret", 1.0)
        # let the installer run: mkfs + seed + boot code + kernel write
        time.sleep(40.0)
        with open(SERIAL, "r", errors="replace") as f:
            txt = f.read()
        for line in txt.splitlines():
            if "INSTALL" in line or "BOOTDEV" in line or "ROMODE" in line:
                print("  |", line)
        if "INSTALL: complete" in txt:
            print("PROBE: INSTALL REPORTED COMPLETE")
            return 0
        if "INSTALL failed" in txt or "INSTALL:" in txt:
            print("PROBE: installer reported a failure (see serial)")
            return 1
        print("PROBE: no INSTALL verdict in serial")
        return 3
    finally:
        q.cmd(sock, "quit", 0.5)
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()

if __name__ == "__main__":
    sys.exit(main())
