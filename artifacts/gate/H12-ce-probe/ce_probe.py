#!/usr/bin/env python3
"""H12 ce 会话侧取证：复现 gate 的 boot(order=d, cdrom ISO + ata 攻击盘)，
reach_text_shell 后逐命令记录屏上内容，定位 gate 内 -2 与手动成功的差异。
落盘：ce-probe-serial.log / steps.txt（host 侧可读）。"""
import os, sys, time
sys.path.insert(0, "/home/user/work/wt-shell-1212b/tests")
import crash_attack as ca
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,
                         type_text, sendkey, read_screen, reach_text_shell)

ROOT = "/home/user/work/wt-shell-1212b"
Q = find_qemu()
ISO = ROOT + "/kernel_v25/catos.iso"
OUT = ROOT + "/artifacts/gate/H12-ce-probe"
SER = OUT + "/ce-probe-serial.log"
if os.path.exists(SER): os.remove(SER)

atk = dict(id="PROBE", name="probe", vector="", ce="ATKPIPE.CE", args="")
ca.prepare_disk(atk)
print("DISK_RUN=", ca.DISK_RUN)

p, s = boot(Q, ISO, 4497, disk=ca.DISK_RUN,
            extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                        "-serial", "file:" + SER])
steps = []
try:
    ok = reach_text_shell(s, serial_path=SER, timeout=120.0)
    print("REACH=", ok)
    force_text(s)
    time.sleep(1.0)

    def step(label, cmd, wait=4.0):
        line = "\n===== %s : %s =====\n" % (label, cmd)
        print(line)
        type_text(s, cmd); sendkey(s, "ret", 0.8)
        time.sleep(wait)
        scr = read_screen(s)
        print(scr)
        steps.append(line + scr)

    step("ls root", "ls", 3.0)
    step("ls /bin", "ls /bin", 3.0)
    step("df", "df", 3.0)
    step("bootdev", "bootdev", 3.0)
    step("cd / then ls", "cd /", 1.5)
    step("ls after cd /", "ls", 3.0)
    step("bare name lookup", "ATKPIPE.CE", 4.0)
    step("run absolute root", "run /ATKPIPE.CE", 4.0)
finally:
    kill_qemu(p)
    with open(OUT + "/steps.txt", "w") as f:
        f.write("\n".join(steps))
