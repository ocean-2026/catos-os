#!/usr/bin/env python3
"""disk_account_persist_probe.py -- T-23 盘装态账户持久化探针。

与 preview_account_note_probe 互补：那边证明"预览态不写"，这边证明
"盘装态真写且跨重启还在"。ISO 会话的 /etc 在内存盘，搜镜像无意义；
盘装态 /etc/passwd 就在 ATA 镜像里，搜镜像是对的方向。

判据：
  D1 盘引导（无 ISO）：串口 BOOTDEV:disk-stage1 + PREVIEW:mode=full
  D2 `useradd zk9q 150 150 0x0` -> 串口 ACCT:created uid=150
  D3 关机后**QEMU 实际打开的那份镜像**里出现 `zk9q`（真的落盘）
     —— 注意 qemu_driver 会把盘拷到 /tmp staging 再挂，回读必须用
        boot.staged_disk，搜调用方的种子盘恒为空（初版就错在这里）
  D4 把写过的那份盘拷回种子盘，二次冷启动仍为盘装 full
  D5 二次启动再执行同一 useradd：串口**不出现** ACCT:created
     （说明账户已存在 = 跨重启仍在；若丢了就会再打一次 created）

用法（单实例闸门）：
  sh tools/qemu_window.sh run disk-persist 8 -- python3 tests/disk_account_persist_probe.py
退出码 0/1/2。
"""
import argparse
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qemu_driver as qd  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 4714
USER = "zk9q"
CMD = "useradd %s 150 150 0x0" % USER


def read_text(p):
    try:
        with open(p, "rb") as f:
            return f.read().decode("utf-8", "replace")
    except FileNotFoundError:
        return ""


def img_has(path):
    with open(path, "rb") as f:
        return USER.encode() in f.read()


def one_boot(qemu, disk, serial, run_cmd):
    if os.path.exists(serial):
        os.remove(serial)
    proc, s = qd.boot(qemu, None, PORT, disk=disk,
                      extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                  "-serial", "file:" + serial],
                      disk_only=True)
    try:
        qd.force_text(s, settle=12.0)
        if not qd.wait_for_prompt(s, timeout=90.0):
            return False, read_text(serial)
        if run_cmd:
            qd.type_text(s, CMD, wait=0.6)
            qd.sendkey(s, "ret", wait=2.0)
            time.sleep(5.0)
    finally:
        qd.kill_qemu(proc)
        time.sleep(1.2)
    return True, read_text(serial), qd.boot.staged_disk


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default=os.path.join(REPO, "kernel_v25", "catos_disk.img"))
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "gate", "20261211-h1-disk"))
    args = ap.parse_args()
    if not os.path.isfile(args.src):
        print("NOT RUN: missing %s (run `sh build.sh disk`)" % args.src)
        return 2
    os.makedirs(args.out, exist_ok=True)
    disk = "/tmp/disk-persist.img"
    shutil.copyfile(args.src, disk)          # 不动规范盘
    qemu = qd.find_qemu()

    checks = []
    ok1, t1, staged1 = one_boot(qemu, disk, os.path.join(args.out, "serial-persist-1.log"), True)
    checks.append(("D0 first boot", ok1, "shell ready" if ok1 else "no prompt"))
    if not ok1:
        return 2
    checks.append(("D1 disk boot full", ("BOOTDEV:disk-stage1" in t1) and ("PREVIEW:mode=full" in t1),
                   "disk-stage1 + mode=full" if ("BOOTDEV:disk-stage1" in t1) else "not disk boot"))
    checks.append(("D2 account created", "ACCT:created uid=150" in t1,
                   "ACCT:created uid=150" if "ACCT:created uid=150" in t1 else "missing"))
    has1 = bool(staged1) and os.path.exists(staged1) and img_has(staged1)
    checks.append(("D3 persisted in image", has1,
                   "found '%s' in staged image" % USER if has1
                   else "not in staged image (%s)" % staged1))
    if staged1 and os.path.exists(staged1):
        shutil.copyfile(staged1, disk)      # 让下一次冷启动看到写过的盘

    ok2, t2, staged2 = one_boot(qemu, disk, os.path.join(args.out, "serial-persist-2.log"), True)
    checks.append(("D4 second boot", ok2 and "PREVIEW:mode=full" in t2,
                   "rebooted from disk" if ok2 else "no prompt"))
    again = "ACCT:created" in t2
    checks.append(("D5 survived reboot", ok2 and not again,
                   "no second ACCT:created (account already existed)" if not again
                   else "created again -> account was lost"))

    good = all(c[1] for c in checks)
    print("---- disk_account_persist_probe ----")
    for n, r, d in checks:
        print("%-24s %-5s %s" % (n, "PASS" if r else "FAIL", d))
    print("RESULT =", "GREEN" if good else "RED")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
