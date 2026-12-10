#!/usr/bin/env python3
"""T-31 forensic check: preview (read-only) mode blocks the four write ops.
Shell-drivable paths: `pkg install` (install app), `useradd` (create user).
The notepad save and settings change are GUI paths; their ro_mode guards are
checked in code (notepad.c:740, settings.c:246).
"""
import os, sys, time, socket, subprocess

ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q

QEMU = "/home/user/.local/bin/qemu-system-i386"
DISK = "/tmp/t31_installed.img"
SERIAL = os.path.join(ROOT, "artifacts", "t31", "serial", "preview-block.log")
PORT = 13884

def boot_disk_only(img, port, serial):
    cmd = [QEMU, "-m", "256", "-no-reboot", "-net", "none",
           "-drive", "file=%s,format=raw,if=ide" % img,
           "-boot", "order=c", "-display", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
           "-serial", "file:" + serial]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor")

def main():
    if os.path.exists(SERIAL): os.remove(SERIAL)
    proc, sock = boot_disk_only(DISK, PORT, SERIAL)
    try:
        time.sleep(12.0)
        q.type_text(sock, "preview on"); q.sendkey(sock, "ret", 1.0)
        time.sleep(2.0)
        q.type_text(sock, "pkg install bc"); q.sendkey(sock, "ret", 1.0)
        time.sleep(3.0)
        q.type_text(sock, "useradd t31user"); q.sendkey(sock, "ret", 1.0)
        time.sleep(4.0)
        with open(SERIAL, "r", errors="replace") as f: txt = f.read()
        blocks = [l for l in txt.splitlines() if "ROMODE:block" in l]
        for b in blocks: print("  |", b)
        apps = any("install app" in b for b in blocks)
        users = any("create user" in b for b in blocks)
        print("preview-on:", ("ROMODE:set on" in txt) or ("ROMODE:preview-on" in txt))
        print("block install app:", apps)
        print("block create user:", users)
        return 0 if apps and users else 1
    finally:
        q.cmd(sock, "quit", 0.5)
        try: proc.wait(timeout=5)
        except Exception: proc.kill()

if __name__ == "__main__":
    sys.exit(main())
