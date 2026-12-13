#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-2026-12-12-02 取证：开始菜单 A–Z 分组字母头不被裁切。

流程：起客人机 → 退文本 shell → `gui menu-headers`（开菜单并逐块打点字母头）
→ 抓全帧 PPM/PNG + 右侧应用列局部放大帧 → 串口落 menuhdr 几何行。

判据（机读 + 人眼双轨）：
  - 串口每个 menuhdr 块 h == 16（8×16 固定字高；旧 14px 块把字形下沿裁成碎片）；
  - 全帧截图里字母头完整可读；局部放大帧逐字确认。
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.join(REPO, "tests"))

import qemu_driver as qd  # noqa: E402

PORT = 4731
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
SAMPLES = "/home/user/work/artifacts/gui-blocks/samples/gui-samples.img"
SERIAL = os.path.join(HERE, "serial-menu-headers.log")
PPM = os.path.join(HERE, "menu-full.ppm")
PNG = os.path.join(HERE, "menu-full.png")
CROP = os.path.join(HERE, "menu-headers-zoom.png")

CRASH = re.compile(
    r"(PANIC|#PF|#GP|#UD|#DF|#SS|EIP|CR2|CR3|page fault|NULL pointer|"
    r"KERNEL PANIC|BSOD|exception|divide error|general protection)", re.I)


def main():
    if os.path.exists(SERIAL):
        os.remove(SERIAL)
    qemu = qd.find_qemu()
    if not qemu:
        print("FAIL: no qemu-system-i386")
        return 2
    disk = SAMPLES if os.path.exists(SAMPLES) else None
    proc = sock = None
    crashed = False
    try:
        proc, sock = qd.boot(qemu, ISO, PORT, disk=disk,
                              extra_args=["-smp", "1", "-cpu", "qemu32",
                                          "-vga", "vmware",
                                          "-serial", "file:" + SERIAL])
        if not qd.reach_text_shell(sock, serial_path=SERIAL, timeout=120.0):
            print("FAIL: shell prompt never appeared")
            return 3
        qd.force_text(sock)
        qd.type_text(sock, "gui menu-headers")
        qd.sendkey(sock, "ret", 1.0)

        deadline = time.time() + 60.0
        got = False
        while time.time() < deadline:
            txt = open(SERIAL, errors="ignore").read()
            if "GUI:menuhdr count=" in txt:
                got = True
                break
            if CRASH.search(txt):
                crashed = True
                break
            time.sleep(0.5)

        time.sleep(2.0)
        if os.path.exists(PPM):
            os.remove(PPM)
        qd.cmd(sock, "screendump %s" % PPM, 1.0)
        time.sleep(2.0)
        d = time.time() + 10.0
        while time.time() < d:
            if os.path.exists(PPM) and os.path.getsize(PPM) > 0:
                break
            time.sleep(0.3)

        from PIL import Image
        im = Image.open(PPM).convert("RGB")
        im.save(PNG)
        # 右侧主列（应用列）局部放大：菜单宽 ≈1/3 屏，贴 Start 左边；
        # 取屏左 60%、中上部区域，2× 放大便于逐字确认字母头。
        box = (0, 60, int(im.width * 0.62), min(im.height - 1, int(im.height * 0.75)))
        crop = im.crop(box)
        crop = crop.resize((crop.width * 2, crop.height * 2), Image.NEAREST)
        crop.save(CROP)

        txt = open(SERIAL, errors="ignore").read()
        crashed = bool(CRASH.search(txt))
        hdrs = [ln for ln in txt.splitlines() if ln.startswith("GUI:menuhdr")]
        print("crashed=%s" % crashed)
        print("headers=%d" % len(hdrs))
        for ln in hdrs:
            print(ln)
        if not got:
            print("FAIL: no GUI:menuhdr count line")
            return 4
        # 机读判据：每个字母头块 h == 16
        bad = []
        for ln in hdrs:
            if ln.startswith("GUI:menuhdr count="):
                continue
            m = re.search(r"h=(\d+)", ln)
            if m and int(m.group(1)) != 16:
                bad.append(ln)
        if bad:
            print("FAIL: header height != 16:")
            for ln in bad:
                print("  " + ln)
            return 5
        print("RESULT=PASS: all header blocks h=16")
        return 0
    finally:
        try:
            qd.cmd(sock, "quit", 1.0)
        except Exception:
            pass
        qd.kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
