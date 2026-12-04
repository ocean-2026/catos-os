#!/usr/bin/env python3
import os, sys, time, re
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import boot, find_qemu, kill_qemu, read_screen, cmd, sendkey, type_text

REPO = os.path.dirname(HERE)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
PORT = 4742

def xp(s, addr):
    return cmd(s, "xp /4 0x%x" % addr, 1.0)

def main():
    qemu = find_qemu(None)
    disk = os.path.join(HERE, "qemu_disk_sec1204_dbg.img")
    if os.path.exists(disk): os.remove(disk)
    with open(disk, "wb") as f: f.truncate(64 * 1024 * 1024)
    proc, s = boot(qemu, ISO, PORT, disk=disk,
                   extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    try:
        time.sleep(20)
        print("=== xp g_uid bss 0x0216c174 ===")
        print(xp(s, 0x0216c174))
        for attempt in range(6):
            type_text(s, "text"); sendkey(s, "ret", 1.0)
            sendkey(s, "y", 0.5); sendkey(s, "ret", 2.0)
            time.sleep(6)
            scr = read_screen(s)
            nonblank = [r for r in scr.splitlines() if r.strip()]
            print("--- attempt %d nonblank rows: %d" % (attempt, len(nonblank)))
            for r in nonblank[:8]:
                print("  |", r)
            if nonblank:
                print("=== full screen ===")
                print(scr)
                break
    finally:
        kill_qemu(proc)
    return 0

if __name__ == "__main__":
    sys.exit(main())
