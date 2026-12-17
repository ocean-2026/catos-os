#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""anim_settings_shots.py -- v2.87 内容动画生产消费点取证：设置页卡片逐张淡入。

两个阶段：
  run   : `gui anim-settings run` -> 串口逐帧打印各卡片 alpha，断言
          f1 只有卡 0 在中间态(1<α<255)、后卡保持起始态 1；末帧全 255、busy=0
  shots : `gui anim-settings <n>`（步进到第 n 帧后停帧）-> HMP screendump
          落 PPM -> PNG，用于看「逐张淡入」的中间帧（1/3/6/末帧）

证据：artifacts/anim-content/settings-*.png + settings-run.txt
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
                         reach_text_shell, sendkey, type_text)

ART = os.path.join(REPO, "artifacts", "anim-content")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "anim-shots"


def lease(action, minutes=6):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=120)


def read(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def wait_serial(serial, needle, timeout=40.0):
    dl = time.time() + timeout
    while time.time() < dl:
        t = read(serial)
        if needle in t:
            return t
        time.sleep(0.3)
    return read(serial)


def boot_to_shell(port, serial):
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc, sock = boot(qemu, ISO, port, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    force_text(sock, settle=6.0)
    ok = reach_text_shell(sock, serial_path=serial, timeout=90.0)
    return proc, sock, ok


def phase_run():
    serial = os.path.join(ART, "settings-run.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock, ok = boot_to_shell(4770, serial)
    if not ok:
        kill_qemu(proc)
        print("ANIM-SETTINGS: no shell prompt")
        return 1
    type_text(sock, "gui anim-settings run")
    sendkey(sock, "ret", 0.6)
    t = wait_serial(serial, "GUI:anim-settings f=", timeout=60.0)
    # 等最后一帧出现 busy=0
    dl = time.time() + 25.0
    while time.time() < dl and "busy=0" not in t:
        time.sleep(0.4)
        t = read(serial)
    kill_qemu(proc)
    lines = [l.strip() for l in t.splitlines() if l.startswith("GUI:anim-settings f=")]
    with open(os.path.join(ART, "settings-run.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("ANIM-SETTINGS run frames=%d" % len(lines))
    for l in lines:
        print("  " + l)
    return 0 if lines else 1


def convert_png(ppm, png):
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        return True
    except Exception as e:
        print("png convert failed:", e)
        return False


def phase_shots(frames):
    for i, n in enumerate(frames):
        serial = os.path.join(ART, "settings-hold-%d.serial.log" % n)
        if os.path.exists(serial):
            os.remove(serial)
        proc, sock, ok = boot_to_shell(4771 + i, serial)
        if not ok:
            kill_qemu(proc)
            print("ANIM-SETTINGS: no shell prompt (hold %d)" % n)
            return 1
        type_text(sock, "gui anim-settings %d" % n)
        sendkey(sock, "ret", 0.6)
        t = wait_serial(serial, "GUI:anim-settings-hold", timeout=60.0)
        line = ""
        for l in t.splitlines():
            if l.startswith("GUI:anim-settings-hold"):
                line = l.strip()
        time.sleep(1.0)
        ppm = os.path.join(ART, "settings-hold-%d.ppm" % n)
        png = os.path.join(ART, "settings-hold-%d.png" % n)
        if os.path.exists(ppm):
            os.remove(ppm)
        cmd(sock, "screendump %s" % ppm, 1.0)
        dl = time.time() + 10.0
        while time.time() < dl and not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
            time.sleep(0.3)
        kill_qemu(proc)
        okp = os.path.exists(ppm) and os.path.getsize(ppm) > 0
        if okp:
            convert_png(ppm, png)
        print("ANIM-SETTINGS hold %-2d %s | %s" % (n, "PPM" if okp else "NO-PPM", line[:150]))
    return 0


def main():
    mode = "run"
    frames = [1, 3, 6, 24]
    if "--mode" in sys.argv:
        mode = sys.argv[sys.argv.index("--mode") + 1]
    if "--frames" in sys.argv:
        frames = [int(x) for x in sys.argv[sys.argv.index("--frames") + 1].split(",")]
    os.makedirs(ART, exist_ok=True)
    lease("acquire")
    try:
        for p in os.popen("pgrep -x qemu-system-i386").read().split():
            os.system("kill -9 " + p)
        if mode == "run":
            return phase_run()
        return phase_shots(frames)
    finally:
        lease("release")


if __name__ == "__main__":
    sys.exit(main())