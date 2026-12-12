#!/usr/bin/env python3
import os, sys, time
sys.path.insert(0, "/home/user/work/wt-shell-1212b/tests")
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,
                         type_text, sendkey, read_screen, reach_text_shell)

ROOT = "/home/user/work/wt-shell-1212b"
Q = find_qemu()
ISO = ROOT + "/kernel_v25/catos.iso"
DISK = ROOT + "/tests/attack_disk.img"
SER = ROOT + "/artifacts/gate/H10-ce-fork/fork-serial.log"
if os.path.exists(SER): os.remove(SER)

p, s = boot(Q, ISO, 4496, disk=DISK,
            extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                        "-serial", "file:" + SER])
try:
    ok = reach_text_shell(s, serial_path=SER, timeout=120.0)
    print("REACH=", ok)
    force_text(s)
    time.sleep(1.0)

    def step(label, cmd, wait=4.0):
        print("\n===== %s : %s =====" % (label, cmd))
        type_text(s, cmd); sendkey(s, "ret", 0.8)
        time.sleep(wait)
        print(read_screen(s))

    step("ls /bin", "ls /bin", 3.0)
    step("run builtin CC.CE", "run /bin/CC.CE", 5.0)
    step("run injected ATKPIPE.CE", "run /bin/ATKPIPE.CE", 4.0)
finally:
    kill_qemu(p)
