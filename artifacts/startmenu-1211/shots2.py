#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""取证截图驱动（1211 壳线）：开始菜单 / 任务栏固定与运行态 / 图标拼图。

复用 qemu_driver。每趟引导一次来宾，`gui <probe>` 进桌面，screendump 出 ppm
再转 png；串口落盘以便核对 MENU:nav / TB:entry / GUI:pins 等探针打点。
"""
import os, sys, time, re

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))

from qemu_driver import (boot, find_qemu, force_text, wait_for_prompt,
                         type_text, sendkey, cmd, kill_qemu)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = HERE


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


def boot_guest(port, serial):
    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    proc, sock = boot(qemu, ISO, port, serial=serial,
                      extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    return proc, sock


def run_probe(job, settle=7.0, preview=False):
    name, probe, expect = job
    ppm = os.path.join(OUT, name + ".ppm")
    png = os.path.join(OUT, name + ".png")
    serial = os.path.join(OUT, name + ".serial")
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = boot_guest(4711 + len(name), serial)
    try:
        if preview:
            time.sleep(2.0)
            sendkey(sock, "down", 0.5)   # GRUB 默认高亮 full，预览是第 2 项
            sendkey(sock, "ret", 1.0)
            deadline = time.time() + 90
            while time.time() < deadline:
                if os.path.exists(serial) and "S9 shell prompt ready" in open(serial, errors="replace").read():
                    break
                time.sleep(1.0)
            else:
                raise RuntimeError("no prompt (preview)")
            time.sleep(2.0)
        else:
            force_text(sock, settle=10.0)
            if not wait_for_prompt(sock, timeout=90.0):
                raise RuntimeError("no prompt")
        type_text(sock, probe)
        sendkey(sock, "ret", 1.0)
        time.sleep(settle)
        shoot(sock, ppm, png)
        # 串口取证打点核对
        if os.path.exists(serial):
            txt = open(serial, errors="replace").read()
            for exp in expect:
                hit = exp in txt
                print("  serial[%s] %s : %s" % (name, exp, "OK" if hit else "MISS"))
            open(os.path.join(OUT, name + ".serial"), "w").write(txt)
    finally:
        kill_qemu(proc)
        time.sleep(1)


def main():
    only = sys.argv[1] if len(sys.argv) > 1 else ""
    jobs = [
        # 菜单默认态：无固定项，全部应用列表 + 搜索框
        ("menu-default", "gui shot-menu-geo", ["IB:desktop-up"]),
        # 菜单固定态：固定网格 3 列可见
        ("menu-pinned", "gui menu-pins", ["GUI:pins n=4"]),
        # 菜单搜索命中态：预置搜索词 n；nav 打点取证焦点迁移
        ("menu-search", "gui shot-menu-geo search=c nav", ["MENU:nav", "after-down"]),
        # 所有应用滚动态：tall 档滚到底部
        ("menu-scroll", "gui shot-menu-geo tall", ["GUI:menu"]),
        # 任务栏固定项（内存态，只读会话不写盘）
        ("taskbar-pinned", "gui pins seed", ["GUI:pins n=4", "ro=1"]),
        # 任务栏运行态：固定项 + 已打开记事本的运行按钮
        ("taskbar-running", "gui tb-run", ["GUI:pins n=4"]),
        # 内置应用图标拼图（32px，逐个数得出）
        ("app-icons", "gui appicons", ["IB:desktop-up"]),
        # 预览只读态：种子固定项应被拦截，ro=1 且不写盘
        ("preview-ro", "gui pins seed", ["ro=1", "read-only"]),
    ]
    for job in jobs:
        if only and job[0] != only:
            continue
        run_probe(job, preview=(job[0] == "preview-ro"))


if __name__ == "__main__":
    main()
