#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""h1_diskboot_frame_probe.py -- T-2026-12-10-23 硬盘安装态取证探针。

与 h1_slot3_frame_probe.py（ISO 预览态）配对：本探针**不放 ISO**，从已安装
硬盘冷启动（`-boot order=c`，无 `-cdrom`），在同一 `/docs/welcome.md` 页、
1280x1024 下抓一帧，供硬盘安装态 H1 复核。

只做"单盘启动 + 开页 + 截图 + 串口留档"，不断言（判据由
h1_disk_state_audit.py 固化，避免把一次取证结论烧进采样脚本）。
QEMU 实例由 qemu_driver.py 按 PID 管理；调用方必须经
`tools/qemu_window.sh run <线名> <分钟> -- <cmd>` 拿到单实例窗口后执行。

用法：
    python3 tests/h1_diskboot_frame_probe.py \
        --disk kernel_v25/catos_disk.img \
        --out artifacts/gate/<ts>-h1-disk --tag disk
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


def ppm_size(ppm):
    """读 PPM P6 头，返回 (w, h)；头解析失败返回 None。"""
    try:
        with open(ppm, "rb") as f:
            magic = f.readline().strip()
            if magic != b"P6":
                return None
            dims = f.readline().split()
            return int(dims[0]), int(dims[1])
    except Exception:
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--disk", required=True, help="可引导硬盘镜像（无 ISO 冷启动）")
    ap.add_argument("--out", required=True, help="证据输出目录")
    ap.add_argument("--tag", default="disk", help="文件名标签")
    ap.add_argument("--port", type=int, default=4712)
    ap.add_argument("--boot-settle", type=float, default=12.0,
                    help="盘启动后等 shell 就绪的初始静默秒数")
    args = ap.parse_args()

    disk = os.path.abspath(args.disk)
    if not os.path.isfile(disk):
        print("FAIL: disk image not found: %s" % disk)
        return 2
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)

    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2
    serial = os.path.join(out, "serial-%s.log" % args.tag)
    if os.path.exists(serial):
        os.remove(serial)

    # 无 ISO：boot(disk_only=True) → -boot order=c，不放 -cdrom。
    proc, sock = boot(qemu, None, args.port, disk=disk,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial],
                      disk_only=True)
    # 客观留档：QEMU 命令行 + 盘指纹，证明本次为单盘冷启动（无 -cdrom）。
    import hashlib
    with open(os.path.join(out, "boot-manifest.txt"), "w") as mf:
        mf.write("time: %s\n" % time.strftime("%F %T"))
        mf.write("disk: %s\n" % disk)
        with open(disk, "rb") as f:
            mf.write("disk_md5: %s\n" % hashlib.md5(f.read()).hexdigest())
        mf.write("qemu_cmdline:\n  %s\n" % " ".join(proc.args))
        mf.write("has_cdrom: %s\n" %
                  ("-cdrom" in proc.args))
    ok = False
    try:
        force_text(sock, settle=args.boot_settle)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: shell prompt never appeared (disk-only boot)")
            return 3
        type_text(sock, "gui browser /docs/welcome.md")
        sendkey(sock, "ret", 1.0)
        time.sleep(10.0)
        ppm = os.path.join(out, "md-welcome-%s.ppm" % args.tag)
        ok = shoot(sock, ppm)
        if not ok:
            print("FAIL: screendump no PPM")
            return 4
        size = ppm_size(ppm)
        print("FRAME %s" % os.path.relpath(ppm, REPO))
        print("FRAME_SIZE %s" % (size,))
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

    txt = open(serial, encoding="utf-8", errors="replace").read() \
        if os.path.exists(serial) else ""
    # 留档引导来源 / 预览态标记：盘引导 stage2 走 CAT1 magic；ISO 走 GRUB。
    for pat in (r"ISO:[^\n]*", r"CAT1[^\n]*", r"BOOTDEV:[^\n]*",
                r"ROMODE:[^\n]*", r"PREVIEW[^\n]*", r"GFX:mode=[^\n]*",
                r"BROWSER:nav[^\n]*", r"GUI:br[^\n]*"):
        m = re.search(pat, txt, re.IGNORECASE)
        print("SERIAL %s" % (m.group(0) if m else "MISSING " + pat))
    return 0 if ok else 5


if __name__ == "__main__":
    sys.exit(main())
