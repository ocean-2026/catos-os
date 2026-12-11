#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""取证截图驱动：开始菜单 / 固定任务栏 / 应用图标拼图。复用 qemu_driver。"""
import os, sys, time, subprocess, socket, re

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))

from qemu_driver import (boot, find_qemu, force_text, wait_for_prompt,
                         type_text, sendkey, cmd, kill_qemu)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = os.path.dirname(os.path.abspath(__file__))


def convert_png(ppm, png):
    from PIL import Image
    Image.open(ppm).convert("RGB").save(png)


def shoot(sock, ppm, png, wait=1.0):
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, wait)
    cmd(sock, "screendump %s" % ppm, wait)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    convert_png(ppm, png)
    print("shot ->", png)


def boot_guest(port):
    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    proc, sock = boot(qemu, ISO, port, extra_args=["-smp", "1", "-cpu", "qemu32",
                                                   "-vga", "vmware"])
    return proc, sock


def run_probe(probe, png, port, pre_keys=None, settle=6.0):
    ppm = os.path.join(OUT, os.path.basename(png).replace(".png", ".ppm"))
    proc, sock = boot_guest(port)
    try:
        force_text(sock, settle=10.0)
        if not wait_for_prompt(sock, timeout=90.0):
            raise RuntimeError("no prompt")
        type_text(sock, probe)
        sendkey(sock, "ret", 1.0)
        time.sleep(settle)
        if pre_keys:
            for k in pre_keys:
                sendkey(sock, k, 0.6)
            time.sleep(1.0)
        shoot(sock, ppm, png)
    finally:
        kill_qemu(proc)
        time.sleep(1)


def main():
    base = OUT
    only = sys.argv[1] if len(sys.argv) > 1 else ""
    jobs = [
        ("menu-all", "gui shot-menu-geo", None),
        ("menu-search", "gui shot-menu-geo", ["n"]),
        ("taskbar-pinned", "gui pins seed", None),
        ("app-icons", "gui appicons", None),
    ]
    for name, cmd, keys in jobs:
        if only and name != only:
            continue
        run_probe(cmd, os.path.join(base, name + ".png"),
                  4711 + hash(name) % 100, pre_keys=keys)


if __name__ == "__main__":
    main()
