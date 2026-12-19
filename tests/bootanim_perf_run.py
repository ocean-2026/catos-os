#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""bootanim_perf_run.py -- v2.91 需求2: 开机动画逐帧渲染耗时实测。
开机到 shell，跑 `gui boot-anim run`，采集 perf 聚合行（avg/min/max/total ms）
与 done 行，作为优化前后对比证据。无磁盘冷启动。

用法：python3 tests/bootanim_perf_run.py [--iso PATH] [--out SERIAL]
"""
import os, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

from qemu_driver import (boot, kill_qemu, reach_text_shell, sendkey, type_text,
                        find_qemu)  # noqa: E402

LEASE = os.path.join(REPO, "tools", "qemu_lease.sh")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
PORT = 4792


def acquire(minutes=6):
    r = subprocess.run(["sh", LEASE, "acquire", "bootanim-perf", str(minutes)],
                       capture_output=True, text=True, timeout=180)
    return r.returncode == 0


def release():
    subprocess.run(["sh", LEASE, "release", "bootanim-perf"],
                   capture_output=True, text=True, timeout=60)


def main():
    iso = ISO
    out = os.path.join(REPO, "artifacts", "boot-login", "v291-bootanim-perf.serial")
    if "--iso" in sys.argv:
        iso = sys.argv[sys.argv.index("--iso") + 1]
    if "--out" in sys.argv:
        out = sys.argv[sys.argv.index("--out") + 1]
    os.makedirs(os.path.dirname(out), exist_ok=True)

    if not acquire():
        print("PERF: lease denied"); return 2

    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    try:
        proc, sock = boot(qemu, iso, PORT, serial=out)
        if not reach_text_shell(sock, serial_path=out, timeout=120.0):
            print("PERF: no shell prompt"); return 1
        type_text(sock, "gui boot-anim run")
        sendkey(sock, "ret", 0.6)
        dl = time.time() + 40
        perf = ""
        while time.time() < dl:
            time.sleep(1.0)
            txt = open(out, "rb").read().decode("latin-1", "replace")
            for line in txt.splitlines():
                if line.startswith("GUI:bootanim perf"):
                    perf = line.strip()
            if "GUI:bootanim done" in txt and perf:
                break
        print("PERF:", perf)
        print("PERF: captured ->", out)
    finally:
        if proc is not None:
            kill_qemu(proc)
        release()


if __name__ == "__main__":
    sys.exit(main())
