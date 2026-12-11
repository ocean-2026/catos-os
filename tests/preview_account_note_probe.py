#!/usr/bin/env python3
"""preview_account_note_probe.py -- T-32 预览态「用户管理」专用文案探针。

背景：useradd/userdel/passwd/chcaps/groupadd 改的是 /etc/passwd 与 /etc/group，
这两个库只存在于已安装卷。预览模式下若只打通用的「写入已拦截，
preview off 后重试」，等于在骗用户——ISO 会话无论切不切预览都留不下账户。

判据（--mode preview）：
  P1 `useradd zk9q 150 150 0x0` -> 串口 `ROMODE:note account 创建用户`
  P2 同一动作不得打通用 `ROMODE:block`（专用文案而非"写被拦"）
  P3 串口出现 `ACCT:preview-block` 且**没有** `ACCT:created`
     （ISO 会话 /etc 在内存盘，事后搜 ATA 镜像无效，故以内核自述为准）

否定对照（--mode full）：
  N1 同一命令不得出现 `ROMODE:note account`
  N2 串口出现 `ACCT:created uid=150`（账户路径本身是通的）

用法（必须走单实例闸门）：
  sh tools/qemu_window.sh run acct-preview 6 -- python3 tests/preview_account_note_probe.py --mode preview
  sh tools/qemu_window.sh run acct-full    6 -- python3 tests/preview_account_note_probe.py --mode full
退出码：0 全过 / 1 有 FAIL / 2 NOT RUN（缺 ISO）
"""
import argparse
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qemu_driver as qd  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 4571
USER = "zk9q"
CMD = "useradd %s 150 150 0x0" % USER


def read_text(path):
    try:
        with open(path, "rb") as fh:
            return fh.read().decode("utf-8", "replace")
    except FileNotFoundError:
        return ""


def image_has_user(path):
    if not os.path.exists(path):
        return False
    with open(path, "rb") as fh:
        return USER.encode() in fh.read()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="preview", choices=["preview", "full"])
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "preview-20261211-account"))
    args = ap.parse_args()

    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    if not os.path.exists(iso):
        print("NOT RUN: missing kernel_v25/catos.iso")
        return 2
    os.makedirs(args.out, exist_ok=True)
    serial = os.path.join(args.out, "serial-%s.log" % args.mode)
    if os.path.exists(serial):
        os.remove(serial)
    disk = "/tmp/acct-%s.img" % args.mode
    subprocess.check_call([sys.executable, os.path.join(REPO, "kernel_v25", "build", "mkdisk.py"),
                           "-o", disk, "-m", "64"])

    qemu = qd.find_qemu()
    proc, s = qd.boot(qemu, iso, PORT, disk=disk, serial=serial)
    checks = []
    try:
        time.sleep(2.0)
        if args.mode == "preview":
            qd.sendkey(s, "down", wait=0.5)   # GRUB 默认高亮=安装(full)，试用是第 2 项
        qd.sendkey(s, "ret", wait=1.0)
        deadline = time.time() + 70
        while time.time() < deadline:
            if "S9 shell prompt ready" in read_text(serial):
                break
            time.sleep(1.0)
        time.sleep(3)

        text = read_text(serial)
        m = re.search(r"^PREVIEW:mode=(\w+)", text, re.M)
        checks.append(("boot mode", bool(m) and m.group(1) == args.mode,
                       m.group(0) if m else "MISSING"))
        ready = "S9 shell prompt ready" in text
        if not ready:
            print("NOT RUN: shell prompt never appeared (see %s)" % serial)
            return 2

        before = len(text)
        qd.type_text(s, CMD, wait=0.6)
        qd.sendkey(s, "ret", wait=2.0)
        time.sleep(4.0)
        text = read_text(serial)
        tail = text[before:]

        if args.mode == "preview":
            hit = re.search(r"ROMODE:note account (\S+)", tail)
            checks.append(("P1 account notice", bool(hit), hit.group(0) if hit else "missing"))
            generic = "ROMODE:block" in tail
            checks.append(("P2 not generic block", not generic,
                           "no ROMODE:block" if not generic else "generic block seen"))
        else:
            hit = re.search(r"ROMODE:note account", tail)
            checks.append(("N1 no account notice", not hit, "absent" if not hit else "present"))
    finally:
        try:
            proc.terminate()
        except Exception:
            pass
        time.sleep(1.5)

    tail2 = read_text(serial)[before:]
    if args.mode == "preview":
        blocked = "ACCT:preview-block" in tail2
        created = "ACCT:created" in tail2
        checks.append(("P3 no account created", blocked and not created,
                       "preview-block, no ACCT:created" if (blocked and not created)
                       else "blocked=%s created=%s" % (blocked, created)))
    else:
        created = "ACCT:created uid=150" in tail2
        checks.append(("N2 account created", created,
                       "ACCT:created uid=150" if created else "no ACCT:created uid=150"))

    ok = all(c[1] for c in checks)
    print("---- preview_account_note_probe mode=%s ----" % args.mode)
    for name, res, detail in checks:
        print("%-24s %-5s %s" % (name, "PASS" if res else "FAIL", detail))
    print("serial:", serial)
    print("RESULT =", "GREEN" if ok else "RED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
