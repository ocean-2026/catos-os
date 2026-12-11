#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""nightfix-1212 复验探针：合并 ui-shell-1211 后五条历史 GUI bug + shell 本体取证。

用法：
  python3 tests/nightfix_1212_probe.py A   # 功能探针：batch-menu / g1204term / g1204np / g1204rs8
  python3 tests/nightfix_1212_probe B   # 截图探针：batch-corner / shot-menu / search / menu-pins / tb-run / appicons

证据落 artifacts/nightfix-1212/<bug>/，串口文件留存于对应目录。
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q  # noqa: E402

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
DISK = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
ART = os.path.join(ROOT, "artifacts", "nightfix-1212")


def boot(serial, port):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("no qemu-system-i386")
    if os.path.exists(serial):
        os.remove(serial)
    return q.boot(qemu, ISO, port, disk=DISK,
                  extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                              "-serial", "file:" + serial])


def enter_shell(s):
    """镜像默认进 gfx24 桌面后端：先 Esc，再 force_text 切回文本后端读提示符。"""
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def read_serial(serial):
    try:
        return open(serial, errors="replace").read()
    except OSError:
        return ""


def step(s, serial, cmd, wait, png=None, ppm=None, esc=1):
    print("=== step: %s" % cmd)
    q.type_text(s, cmd, 0.01)
    q.sendkey(s, "ret", 1.0)
    time.sleep(wait)
    if png and ppm:
        if os.path.exists(ppm):
            os.remove(ppm)
        q.cmd(s, "screendump %s" % ppm, 2.0)
        time.sleep(1.0)
        try:
            from PIL import Image
            Image.open(ppm).save(png)
            print("    shot ->", png)
        except Exception as e:  # noqa: BLE001
            print("    png convert fail:", e)
    for _ in range(esc):
        q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    return read_serial(serial)


def grab(ser, prefixes):
    out = []
    for ln in ser.splitlines():
        t = ln.strip()
        if any(t.startswith(p) for p in prefixes):
            out.append(t)
    return out


def run_A():
    serial = os.path.join(ART, "11-menu-dismiss", "bootA.serial.log")
    os.makedirs(os.path.dirname(serial), exist_ok=True)
    p, s = boot(serial, 4741)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        q.clear_screen(s)
        ser = step(s, serial, "gui batch-menu", 6.0, esc=1)
        for ln in grab(ser, ["BATCH:menu"]):
            print("   ", ln)
        ser = step(s, serial, "gui g1204term", 5.0, esc=1)
        for ln in grab(ser, ["G1204:term"]):
            print("   ", ln)
        ser = step(s, serial, "gui g1204np", 5.0, esc=1)
        for ln in grab(ser, ["G1204:np"]):
            print("   ", ln)
        ser = step(s, serial, "gui g1204rs8", 6.0, esc=1)
        for ln in grab(ser, ["G1204:rs", "G1204:rs8"]):
            print("   ", ln)
    finally:
        try:
            q.type_text(s, "poweroff", 0.4)
            q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)
    return 0


def run_B1():
    serial = os.path.join(ART, "07-corner", "bootB1.serial.log")
    os.makedirs(os.path.dirname(serial), exist_ok=True)
    p, s = boot(serial, 4742)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        q.clear_screen(s)
        ser = step(s, serial, "gui batch-corner", 6.0,
                   png=os.path.join(ART, "07-corner", "after-calm.png"),
                   ppm="/tmp/nf1212-corner.ppm", esc=1)
        for ln in grab(ser, ["BATCH:corner"]):
            print("   ", ln)
        ser = step(s, serial, "gui shot-notepad calm", 5.0,
                   png=os.path.join(ART, "07-corner", "notepad-calm.png"),
                   ppm="/tmp/nf1212-np.ppm", esc=1)
        for ln in grab(ser, ["GUI:"]):
            print("   ", ln)
    finally:
        try:
            q.type_text(s, "poweroff", 0.4)
            q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)
    return 0


def run_B2():
    dsh = os.path.join(ART, "shell-merge")
    serial = os.path.join(dsh, "bootB2.serial.log")
    os.makedirs(dsh, exist_ok=True)
    p, s = boot(serial, 4743)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        q.clear_screen(s)
        ser = step(s, serial, "gui shot-menu nav", 5.0,
                   png=os.path.join(dsh, "01-default.png"),
                   ppm="/tmp/nf1212-menu-default.ppm", esc=2)
        for ln in grab(ser, ["GUI:menu-rect", "MENU:row"]):
            print("   ", ln)
        ser = step(s, serial, "gui shot-menu-geo search=notepad nav", 5.0,
                   png=os.path.join(dsh, "02-search.png"),
                   ppm="/tmp/nf1212-menu-search.ppm", esc=2)
        for ln in grab(ser, ["GUI:menu-rect", "MENU:row"]):
            print("   ", ln)
    finally:
        try:
            q.type_text(s, "poweroff", 0.4)
            q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)
    return 0


def run_B3():
    dsh = os.path.join(ART, "shell-merge")
    serial = os.path.join(dsh, "bootB3.serial.log")
    os.makedirs(dsh, exist_ok=True)
    p, s = boot(serial, 4744)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        q.clear_screen(s)
        ser = step(s, serial, "gui menu-pins", 5.0,
                   png=os.path.join(dsh, "03-pins.png"),
                   ppm="/tmp/nf1212-menu-pins.ppm", esc=2)
        for ln in grab(ser, ["GUI:pins", "GUI:menu-rect"]):
            print("   ", ln)
        ser = step(s, serial, "gui tb-run", 5.0,
                   png=os.path.join(dsh, "04-tb-run.png"),
                   ppm="/tmp/nf1212-tb-run.ppm", esc=2)
        for ln in grab(ser, ["GUI:pins"]):
            print("   ", ln)
        ser = step(s, serial, "gui appicons", 5.0,
                   png=os.path.join(dsh, "05-appicons.png"),
                   ppm="/tmp/nf1212-appicons.ppm", esc=1)
    finally:
        try:
            q.type_text(s, "poweroff", 0.4)
            q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)
    return 0


def run_T09():
    serial = os.path.join(ART, "09-titlebar-drag", "bootT09.serial.log")
    os.makedirs(os.path.dirname(serial), exist_ok=True)
    p, s = boot(serial, 4746)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        q.clear_screen(s)
        ser = step(s, serial, "gui g1204term", 5.0, esc=1)
        for ln in grab(ser, ["G1204:term"]):
            print("   ", ln)
        ser = step(s, serial, "gui g1204np", 5.0, esc=1)
        for ln in grab(ser, ["G1204:np"]):
            print("   ", ln)
    finally:
        try:
            q.type_text(s, "poweroff", 0.4)
            q.sendkey(s, "ret", 1.0)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)
    return 0


if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "A"
    if mode == "A":
        sys.exit(run_A())
    if mode == "B1":
        sys.exit(run_B1())
    if mode == "B2":
        sys.exit(run_B2())
    if mode == "B3":
        sys.exit(run_B3())
    sys.exit(run_T09())
