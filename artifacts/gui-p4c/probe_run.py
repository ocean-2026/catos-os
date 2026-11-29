#!/usr/bin/env python3
"""P4-c 通用探针驱动：起客人机 -> 文本控制台输入一条命令 -> 捕获串口匹配行。
用法: python3 probe_run.py "<command>" <logfile> <match-regex>
"""
import os, re, sys, time
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa
                         wait_for_prompt, type_text, sendkey)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
cmd = sys.argv[1]
serial = sys.argv[2]
pat = sys.argv[3] if len(sys.argv) > 3 else "REG:live|MW:"
PORT = 4493

def main():
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found"); return 2
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = boot(qemu, ISO, PORT, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: prompt never appeared"); return 3
        type_text(sock, cmd)
        sendkey(sock, "ret", 1.0)
        time.sleep(5.0)
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        text = fh.read().decode("utf-8", "replace")
    rx = re.compile(pat)
    for ln in text.splitlines():
        if rx.search(ln):
            print(ln)
    return 0

if __name__ == "__main__":
    sys.exit(main())
