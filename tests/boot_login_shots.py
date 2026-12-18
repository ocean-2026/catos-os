#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""boot_login_shots.py -- v2.88 开机动画 + 登录界面真实 QEMU 停帧取证（HMP screendump）。

每张图独立起机（已安装盘免向导）→ 文本 shell → 停帧探针 → HMP screendump PPM → PNG：
  boot-f12.png      `gui boot-anim 12`     徽标淡入中段 / 进度条起步
  boot-f40.png      `gui boot-anim 40`     进度条中段 / 旋转指示
  boot-f83.png      `gui boot-anim 83`     终态 100%
  login-idle.png    `gui login hold`       登录界面（时钟/用户/口令框/按钮）
  login-typed.png   `gui login hold-typed` 已输入 6 位（圆点+光标）
  login-err.png     `gui login hold-err`   错口令：错误行 + 卡片 shake 中段
  desktop-e2e.png   真敲无参 `gui` → Enter（root 空口令）→ 桌面就绪后停帧截屏

证据：artifacts/boot-login/*.png
用法：python3 tests/boot_login_shots.py [--only boot|login|e2e]
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

from qemu_driver import (boot, cmd, find_qemu, force_text, kill_qemu,  # noqa: E402
                         reach_text_shell, sendkey, type_text, wait_for_prompt)
import boot_login_gate as G  # noqa: E402

ART = os.path.join(REPO, "artifacts", "boot-login")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "boot-login-shots"


def lease(action, minutes=10):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=120)


def convert_png(ppm, png):
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        return True
    except Exception as e:
        print("png convert failed:", e)
        return False


def boot_shell(port, serial, disk):
    for p in (serial,):
        if os.path.exists(p):
            os.remove(p)
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc, sock = boot(qemu, ISO, port, disk=disk, serial=serial)
    force_text(sock, settle=7.0)
    ok = reach_text_shell(sock, serial_path=serial, timeout=90.0)
    return proc, sock, ok


def shoot(sock, name, log_line):
    ppm = os.path.join(ART, name + ".ppm")
    png = os.path.join(ART, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 1.0)
    dl = time.time() + 10.0
    while time.time() < dl and not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        time.sleep(0.25)
    okp = os.path.exists(ppm) and os.path.getsize(ppm) > 0
    if okp:
        convert_png(ppm, png)
    print("SHOT %-14s %s | %s" % (name, "OK" if okp else "FAIL", log_line[:140]))
    return okp


def hold_shot(port, disk, cmdline, wait_needle, name, serial):
    proc, sock, ok = boot_shell(port, serial, disk)
    if not ok:
        kill_qemu(proc)
        print("SHOT %-14s FAIL no-shell" % name)
        return False
    type_text(sock, cmdline)
    sendkey(sock, "ret", 0.6)
    t = G.wait_serial(serial, wait_needle, timeout=45.0)
    line = ""
    for l in t.splitlines():
        if l.startswith(wait_needle.split("=")[0]) or l.startswith("GUI:login-hold"):
            line = l.strip()
    time.sleep(0.5)
    okp = shoot(sock, name, line or "no-hold-line")
    kill_qemu(proc)
    return okp


def phase_boot(disk):
    ok = True
    for n in (12, 40, 83):
        ok = hold_shot(4820 + n, disk, "gui boot-anim %d" % n, "GUI:bootanim-hold", "boot-f%d" % n,
                       os.path.join(ART, "hold-boot-%d.serial.log" % n)) and ok
    return ok


def phase_login(disk):
    ok = True
    ok = hold_shot(4850, disk, "gui login hold", "GUI:login-hold", "login-idle",
                   os.path.join(ART, "hold-login-idle.serial.log")) and ok
    ok = hold_shot(4851, disk, "gui login hold-typed", "GUI:login-hold", "login-typed",
                   os.path.join(ART, "hold-login-typed.serial.log")) and ok
    ok = hold_shot(4852, disk, "gui login hold-err", "GUI:login-hold", "login-err",
                   os.path.join(ART, "hold-login-err.serial.log")) and ok
    return ok


def phase_e2e(disk):
    serial = os.path.join(ART, "hold-e2e.serial.log")
    proc, sock, ok = boot_shell(4860, serial, disk)
    if not ok:
        kill_qemu(proc)
        print("SHOT %-14s FAIL no-shell" % "desktop-e2e")
        return False
    type_text(sock, "gui")
    sendkey(sock, "ret", 0.6)
    G.wait_serial(serial, "GUI:login ready", timeout=40.0)
    time.sleep(0.3)
    sendkey(sock, "ret", 0.3)
    G.wait_serial(serial, "GUI:desktop ready", timeout=25.0)
    time.sleep(0.5)
    okp = shoot(sock, "desktop-e2e", "bare gui -> Enter -> desktop")
    kill_qemu(proc)
    return okp


def main():
    only = None
    if "--only" in sys.argv:
        only = sys.argv[sys.argv.index("--only") + 1]
    os.makedirs(ART, exist_ok=True)
    disk = "/tmp/boot_login_shots_disk.img"
    if os.path.exists(disk):
        os.remove(disk)
    G.make_disk(disk)
    lease("acquire")
    ok = True
    try:
        if only in (None, "boot"):
            ok = phase_boot(disk) and ok
        if only in (None, "login"):
            ok = phase_login(disk) and ok
        if only in (None, "e2e"):
            ok = phase_e2e(disk) and ok
    finally:
        lease("release")
        if os.path.exists(disk):
            os.remove(disk)
    print("SHOTS %s" % ("ALL OK" if ok else "HAS FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())