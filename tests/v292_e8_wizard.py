#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92 E8 安装向导 2× 大字号逐串复核探针（r2 轮，ISO catos-v2.91.2.iso）。

向导契约（instwiz.c）：窗 680×510；按钮 scale=2（:286）；文案 ts.scale=2（:415 一带）。
步骤链：lang -> disk -> confirm -> result，键盘 Enter = 下一步（:342/:348）。

本探针：
  挂一块 64MiB 空白 ATA 盘作为安装目标 -> `gui installwiz` 开向导 ->
  逐步 Enter 推进，每步 screendump 留证，并解析串口 `IB:ui-step=` 顺序。
  复核各步文案（见报告串表）在 2× 大字号下无截断/越界、按钮文案可读。

证据：artifacts/review/v291/e-r2/e8-{lang,disk,confirm}.png
      artifacts/review/v291/e-r2/e8-wizard.serial.log

用法: python3 tests/v292_e8_wizard.py
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402
from PIL import Image  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "e-r2")
ISO = os.environ.get("V292_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "e-r2"
PORT = int(os.environ.get("V292_E8_PORT", "4694"))
SCRATCH = "/tmp/catos_e8_scratch.img"


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def read_serial(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def shot(sock, png, timeout=10.0):
    ppm = png[:-4] + ".ppm"
    for p in (ppm, png):
        if os.path.exists(p):
            os.remove(p)
    qd.cmd(sock, "screendump %s" % ppm, 1.0)
    dl = time.time() + timeout
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        return None
    Image.open(ppm).convert("RGB").save(png)
    try:
        os.remove(ppm)
    except OSError:
        pass
    return png


def wait_step(serial, step, after, timeout=20.0):
    dl = time.time() + timeout
    while time.time() < dl:
        txt = read_serial(serial)
        if txt.count("IB:ui-step=" + step) > after:
            return True
        time.sleep(0.4)
    return False


def main():
    os.makedirs(ART, exist_ok=True)
    # 64MiB 空白目标盘（每轮重建，避免上一轮安装残留）
    if os.path.exists(SCRATCH):
        os.remove(SCRATCH)
    with open(SCRATCH, "wb") as f:
        f.truncate(64 * 1024 * 1024)
    serial = os.path.join(ART, "e8-wizard.serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    proc = sock = None
    fails = []
    try:
        lease("acquire", 8)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=SCRATCH,
                             serial=serial, extra_args=["-vga", "vmware"])
        # 全新 ISO 首启走 wizard-first 分支，内核自动打开安装向导（不等文本 shell）。
        # 直接挂钩 IB:ui-open 与各 IB:ui-step= 标记，逐步截图。
        dl = time.time() + 40.0
        opened = False
        while time.time() < dl:
            if "IB:ui-open" in read_serial(serial):
                opened = True
                break
            time.sleep(0.4)
        if not opened:
            raise RuntimeError("wizard ui-open not seen")
        if not wait_step(serial, "lang", 0, timeout=20.0):
            fails.append("lang-step-not-reached")
        time.sleep(2.5)
        f1 = shot(sock, os.path.join(ART, "e8-lang.png"))
        print("E8 lang frame=%s" % f1)

        # Enter -> disk 步
        qd.sendkey(sock, "ret", 0.5)
        if not wait_step(serial, "disk", 0, timeout=20.0):
            fails.append("disk-step-not-reached")
        time.sleep(2.0)
        f2 = shot(sock, os.path.join(ART, "e8-disk.png"))
        print("E8 disk frame=%s" % f2)

        # Enter -> confirm 步
        qd.sendkey(sock, "ret", 0.5)
        if not wait_step(serial, "confirm", 0, timeout=20.0):
            fails.append("confirm-step-not-reached")
        time.sleep(2.0)
        f3 = shot(sock, os.path.join(ART, "e8-confirm.png"))
        print("E8 confirm frame=%s" % f3)

        txt = read_serial(serial)
        steps = [l.strip() for l in txt.splitlines() if "IB:ui-step=" in l]
        print("E8 steps:", steps)
        bad = [b for b in ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "PF:KS") if b in txt]
        if bad:
            fails.append("bad-marker:" + ",".join(bad))

        with open(os.path.join(ART, "e8-wizard.serial.log"), "w") as f:
            f.write(txt)
        print("E8 SUMMARY fails=%s" % (fails or "none"))
        return 0 if not fails else 1
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
