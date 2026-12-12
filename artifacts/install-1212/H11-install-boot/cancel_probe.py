#!/usr/bin/env python3
import os, sys, time
sys.path.insert(0, "/home/user/work/wt-shell-1212b/tests")
from qemu_driver import (find_qemu, boot, kill_qemu, reach_text_shell,
                         sendkey, type_text, read_screen)

ROOT = "/home/user/work/wt-shell-1212b"
Q = find_qemu()
ISO = ROOT + "/kernel_v25/catos.iso"
DISK = ROOT + "/artifacts/install-1212/H11-install-boot/cancel-blank.img"
SER = ROOT + "/artifacts/install-1212/H11-install-boot/cancel-serial.log"
open(DISK, "wb").truncate(64 << 20)
if os.path.exists(SER): os.remove(SER)

p, s = boot(Q, ISO, 4497, disk=DISK,
            extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                        "-serial", "file:" + SER])
try:
    ok = reach_text_shell(s, serial_path=SER, timeout=120.0)
    print("REACH=", ok)
    time.sleep(2.0)
    print("=== screen ===")
    print(read_screen(s)[:400])
finally:
    kill_qemu(p)
