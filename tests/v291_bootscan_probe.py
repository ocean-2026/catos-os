#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.91 E3 多盘启动选择菜单取证（b33 载荷，双 seeded 盘）。

流程：mkdisk 造两块 64MiB 盘并种 /etc/install.ok → QEMU 挂两块 IDE 盘 →
串口记录 `BOOTSCAN: installs=<n>`；菜单出现后发 Down/Enter 选第二块，记录
`BOOTSCAN: choose <label>`。VGA 文本菜单不产图形帧，证据以串口为准。

用法: python3 tests/v291_bootscan_probe.py
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "shots")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v291-bootscan"
PORT = int(os.environ.get("V291_BS_PORT", "4672"))
SEED_A = "/tmp/seed_a.img"
SEED_B = "/tmp/seed_b.img"


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=120)


def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "bootscan-b33.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    lease("acquire", 8)
    proc = sock = None
    try:
        extra = ["-drive", "file=%s,format=raw,if=ide" % SEED_B,
                 "-vga", "vmware"]
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=SEED_A,
                             serial=serial, extra_args=extra)
        # 菜单在 shell 之前阻塞；等 discovery 打点
        time.sleep(12.0)
        txt = open(serial, "rb").read().decode("latin-1", "replace")
        installs = [l for l in txt.splitlines() if "BOOTSCAN: installs=" in l]
        print("DISCOVERY:", installs)
        # 尝试在菜单里选第二块（Down -> Enter）
        qd.sendkey(sock, "down", wait=0.6)
        qd.sendkey(sock, "ret", wait=1.5)
        time.sleep(3.0)
        txt = open(serial, "rb").read().decode("latin-1", "replace")
        for l in txt.splitlines():
            if "BOOTSCAN:" in l:
                print("  " + l.strip())
        return 0
    finally:
        qd.kill_qemu(proc)
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
