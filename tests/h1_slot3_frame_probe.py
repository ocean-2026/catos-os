#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""h1_slot3_frame_probe.py -- T-2026-12-10-23 真机取证：1280x1024 下打开
/docs/welcome.md，抓一帧，供 H1（24px 档）横向重影 / 16px、8px 对照复核。

只做"开页 + 截图 + 串口留档"，不做断言（帧比对由调用方脚本做，避免把
一次取证的结论烧进采样脚本）。QEMU 实例由 tests/qemu_driver.py 按 PID 管理，
调用方必须经 tools/qemu_window.sh 拿到单实例窗口后执行本脚本。

用法：
    python3 tests/h1_slot3_frame_probe.py --out artifacts/gate/<ts>-h1 --tag fix
"""
import argparse
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")


def shoot(sock, ppm, wait=1.0):
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, wait)
    cmd(sock, "screendump %s" % ppm, wait)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return True
        time.sleep(0.3)
    return os.path.exists(ppm) and os.path.getsize(ppm) > 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, help="证据输出目录")
    ap.add_argument("--tag", default="frame", help="文件名标签（pre/fix）")
    ap.add_argument("--port", type=int, default=4711)
    ap.add_argument("--disk", default=None,
                    help="可写卷（缺省在输出目录建 64MiB scratch；"
                         "内置文档装在可写卷上，ISO 直启无卷时 /docs 读不到）")
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)

    disk = args.disk or os.path.join(out, "scratch-disk.img")
    fresh = not os.path.exists(disk) or os.path.getsize(disk) == 0
    if not os.path.exists(disk):
        with open(disk, "wb") as f:
            f.truncate(64 * 1024 * 1024)

    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2
    serial = os.path.join(out, "serial-%s.log" % args.tag)
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = boot(qemu, ISO, args.port, disk=disk,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    ok = False
    try:
        force_text(sock, settle=12.0)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: shell prompt never appeared")
            return 3
        if fresh:
            # 内置应用/文档是复制到可写卷的覆盖层：先格式化并等装完。
            type_text(sock, "format")
            sendkey(sock, "ret", 1.5)
            sendkey(sock, "y", 0.3)
            sendkey(sock, "ret", 15.0)
            time.sleep(4.0)
            # 把已格式化、已装 builtin 的卷回写 scratch，下一次取证直接复用。
            staged = getattr(boot, "staged_disk", None)
            if staged and os.path.isfile(staged):
                import shutil
                shutil.copy2(staged, disk)
        type_text(sock, "gui browser /docs/welcome.md")
        sendkey(sock, "ret", 1.0)
        time.sleep(10.0)
        ppm = os.path.join(out, "md-welcome-%s.ppm" % args.tag)
        ok = shoot(sock, ppm)
        if not ok:
            print("FAIL: screendump no PPM")
            return 4
        print("FRAME %s" % os.path.relpath(ppm, REPO))
        try:
            from PIL import Image
            Image.open(ppm).convert("RGB").save(
                os.path.join(out, "md-welcome-%s.png" % args.tag))
            print("PNG %s" % os.path.relpath(
                os.path.join(out, "md-welcome-%s.png" % args.tag), REPO))
        except Exception as e:                     # 无 PIL 时 PPM 仍可用
            print("PNG convert skipped: %s" % e)
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt = open(serial, encoding="utf-8", errors="replace").read() if os.path.exists(serial) else ""
    for pat in (r"BROWSER:nav[^\n]*", r"GUI:br[^\n]*", r"ISO:[^\n]*"):
        m = re.search(pat, txt)
        print("SERIAL %s" % (m.group(0) if m else "MISSING " + pat))
    return 0 if ok else 5


if __name__ == "__main__":
    sys.exit(main())
