#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.91 E4 setup 提交后 system 账号隐藏实测探针（b33 载荷）。

流程：
  1. mkdisk 造一块 64MiB 已安装夹具盘（/etc/install.ok + /etc/TEXTBOOT，
     免向导、停文本 shell；无 /etc/init.state → 首启 pending）。
  2. 起机，会话以内置 system 身份进入文本 shell。
  3. `useradd alice 101 101 0` 建普通账号 → `passwd alice pw12345` 设口令。
     initstate_maybe_complete 同时满足「有普通账号 + 有口令」后提交 done，
     串口应出现 `INIT: committed done; system account hidden`。
  4. `login alice pw12345` 切到普通会话（非特权观察者），`lsuser` 列表里
     应只看到 alice，不再出现 system（隐藏账号对非特权观察者不可见）。

证据：
  artifacts/review/v291/shots/setup-hide-b33.serial.log
  artifacts/review/v291/shots/setup-hide-b33.lsuser.txt

用法: python3 tests/v291_setup_hide_probe.py
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver as qd  # noqa: E402
import mkdisk  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "shots")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v291-setup-hide"
PORT = int(os.environ.get("V291_SH_PORT", "4673"))
DISK = "/tmp/setup_hide_disk.img"
USER = "alice"
PW = "pw12345"


G11_LOG = os.path.join(REPO, "artifacts", "gate", "g11", "runner.log")


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=120)


def wait_g11(timeout=2400):
    """等后台 g11 门禁 ALL_DONE，避免与分片回归并发抢 QEMU。"""
    end = time.time() + timeout
    while time.time() < end:
        try:
            if "ALL_DONE" in open(G11_LOG, "rb").read().decode("latin-1", "replace"):
                return
        except OSError:
            return
        time.sleep(15)
    print("WARN: 等待 g11 ALL_DONE 超时，按租约继续")


def make_disk(path):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"setup-hide probe\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 verify: %s" % errs[:3])


def serial_read(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def run(s, c, wait=1.4):
    qd.type_text(s, c, wait=0.05)
    qd.sendkey(s, "ret", wait=0.2)
    time.sleep(wait)
    return qd.screen_text(s)


def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "setup-hide-b33.serial.log")
    lsuser_out = os.path.join(ART, "setup-hide-b33.lsuser.txt")
    if os.path.exists(serial):
        os.remove(serial)
    make_disk(DISK)
    wait_g11()
    lease("acquire", 8)
    proc = sock = None
    fails = []
    try:
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=DISK,
                             serial=serial, extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60):
            if not qd._serial_has(serial, "shell prompt ready"):
                raise RuntimeError("no shell prompt")

        run(sock, "clear", 0.8)
        run(sock, "useradd %s 101 101 0" % USER, 1.6)
        run(sock, "passwd %s %s" % (USER, PW), 1.6)

        txt = serial_read(serial)
        committed = "INIT: committed done; system account hidden" in txt
        acct = "ACCT:created uid=101" in txt
        print("E4 committed-hidden=%d acct-created=%d" % (committed, acct))
        for l in txt.splitlines():
            if "INIT:" in l or "ACCT:" in l:
                print("  " + l.strip())
        if not committed:
            fails.append("committed-done-flag-missing")
        if not acct:
            fails.append("account-created-marker-missing")

        # 切到普通（非特权）会话再列账户：隐藏的 system 不应出现
        run(sock, "login %s %s" % (USER, PW), 1.6)
        run(sock, "clear", 0.8)
        t = run(sock, "lsuser", 1.6)
        with open(lsuser_out, "w") as f:
            f.write(t)
        sees_alice = USER in t
        sees_system = "system" in t
        print("E4 lsuser(as %s): alice=%d system-hidden=%d" %
              (USER, sees_alice, not sees_system))
        print("---- lsuser screen ----")
        print(t)
        if not sees_alice:
            fails.append("regular-user-missing-from-lsuser")
        if sees_system:
            fails.append("system-visible-to-unprivileged-lsuser")

        # 回写最终串口日志（含后续登录/lsuser 期间的串口打点）
        with open(serial, "w") as f:
            f.write(serial_read(serial))
        return 0 if not fails else 2
    finally:
        qd.kill_qemu(proc)
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
