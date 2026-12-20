#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.91 E6 多盘启动选择菜单取证（b33 载荷，双 seeded 盘）。

流程：mkdisk 造两块 64MiB FAT32 盘并种 /etc/install.ok（+TEXTBOOT 诊断标记，
免向导、停在文本 shell）→ QEMU 挂两块 IDE 盘 → 串口记录
`BOOTSCAN: installs=<n>`；菜单出现后发 Down/Enter 选第二块，记录
`BOOTSCAN: choose <label>`。VGA 文本菜单不产图形帧，证据以串口为准。

历史夹具缺陷（b33 首轮）：旧脚本直接复用 /tmp 残留镜像且未在脚本内种盘，
且 discovery 阶段 fs_ready 仍为 0，fs_read_text 早返回 -1，导致 installs=0。
本脚本现自建两块已安装夹具盘；内核侧 bootscan.c 改为绕过 fs_ready 直读
活动卷（read_local_text），修复后应复现 installs=2。

用法: python3 tests/v291_bootscan_probe.py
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
OWNER = "v291-bootscan"
PORT = int(os.environ.get("V291_BS_PORT", "4672"))
SEED_A = "/tmp/seed_a.img"
SEED_B = "/tmp/seed_b.img"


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


def make_disk(path, marker):
    """64MiB FAT32 + /etc/install.ok + /etc/TEXTBOOT（与 boot_login_gate 同口径）。"""
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    first = img.write_file(marker)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(marker))
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 verify: %s" % errs[:3])


def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "bootscan-b33.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    make_disk(SEED_A, b"bootscan-a\n")
    make_disk(SEED_B, b"bootscan-b\n")
    wait_g11()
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
