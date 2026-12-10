#!/usr/bin/env python3
"""preview_mode_probe.py -- T-32 预览模式真机探针（ISO 侧）。

判据（对偶可验）：
  串口一行   PREVIEW:mode=preview reason=cmdline:catos.mode=preview
  `preview`  PREVIEW:selftest fs_write_text rc=-6 expect=-6   （写闸门真拦）
  `gui`      PREVIEW:badge=1 / PREVIEW:notice=1               （角标 + 首次提示）
  记事本     NP:save rc=-6                                    （保存被拒）
  截屏       artifacts/preview-20261210/preview-<phase>.png

用法（必须经单实例闸门）：
  sh tools/qemu_window.sh run preview 10 -- python3 tests/preview_mode_probe.py --phase all
  --expect full   用于硬盘/全功能构建对照（无角标、保存成功）

RC：0 全部关键串口命中；1 有缺失（不冒充通过）。
"""
import argparse
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import find_qemu, boot, kill_qemu, type_text, cmd  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(HERE, "qemu_disk_preview.img")
SHOT_DIR = os.path.join(REPO, "artifacts", "preview-20261210")
LOG_DIR = os.path.join(REPO, "artifacts", "preview-20261210")
BOOT_WAIT = 25.0
PORT = 4587


def read_serial(path):
    try:
        with open(path, "rb") as f:
            return f.read().decode("latin-1", "replace")
    except OSError:
        return ""


def shoot(sock, name):
    ppm = os.path.join(SHOT_DIR, name + ".ppm")
    png = os.path.join(SHOT_DIR, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        raise RuntimeError("screendump empty: %s" % name)
    from PIL import Image
    Image.open(ppm).convert("RGB").save(png)
    os.remove(ppm)
    print("SHOT %s" % png)
    return png


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--phase", default="all", choices=["serial", "gui", "all"])
    ap.add_argument("--expect", default="preview", choices=["preview", "full"])
    ap.add_argument("--iso", default=ISO)
    ap.add_argument("--disk", default=DISK)
    ap.add_argument("--keep", action="store_true", help="leave the guest running")
    args = ap.parse_args()

    os.makedirs(SHOT_DIR, exist_ok=True)
    os.makedirs(LOG_DIR, exist_ok=True)
    serial = os.path.join(LOG_DIR, "serial-%s-%s.log" % (args.expect, args.phase))
    if os.path.exists(serial):
        os.remove(serial)

    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 1

    proc = None
    checks = []
    try:
        proc, sock = boot(qemu, args.iso, PORT,
                          disk=args.disk if args.disk and os.path.exists(args.disk) else None,
                          extra_args=["-serial", "file:" + serial])
        time.sleep(BOOT_WAIT)

        cmd(sock, "sendkey ret", 0.5)
        if args.expect == "full":
            # 全功能种子盘带 /etc/autostart，开机直接进桌面；Esc 退回 shell
            cmd(sock, "sendkey esc", 0.5)
        time.sleep(2.0)

        # 判据 1：引导模式行
        text = read_serial(serial)
        m = re.search(r"^PREVIEW:mode=(\w+) reason=(\S+)$", text, re.M)
        ok = bool(m) and m.group(1) == args.expect
        if args.expect == "preview":
            ok = ok and m.group(2) == "cmdline:catos.mode=preview"
        checks.append(("boot mode line", ok, m.group(0) if m else "MISSING"))
        print("SERIAL %s" % (m.group(0) if m else "MISSING PREVIEW:mode="))

        # 判据 2：写闸门自检（shell `preview`）
        type_text(sock, "preview")
        cmd(sock, "sendkey ret", 0.5)
        time.sleep(2.0)
        text = read_serial(serial)
        if args.expect == "preview":
            sm = re.search(r"^PREVIEW:selftest fs_write_text rc=(-?\d+) expect=(-?\d+)$",
                           text, re.M)
            ok = bool(sm) and sm.group(1) == "-6" and sm.group(2) == "-6"
            checks.append(("write gate self-test", ok, sm.group(0) if sm else "MISSING"))
            print("SERIAL %s" % (sm.group(0) if sm else "MISSING PREVIEW:selftest"))
        else:
            # 全功能态：写闸门必须放行——真写一次再删，rc 必须是 0
            sm = re.search(r"^PREVIEW:selftest fs_write_text rc=(-?\d+) expect=0$",
                           text, re.M)
            checks.append(("write path open in full mode",
                           bool(sm) and sm.group(1) == "0",
                           sm.group(0) if sm else "MISSING selftest"))
            print("SERIAL %s" % (sm.group(0) if sm else "MISSING PREVIEW:selftest"))

        if args.phase in ("gui", "all"):
            type_text(sock, "gui previewshot")
            cmd(sock, "sendkey ret", 0.5)
            time.sleep(22.0)
            shoot(sock, "%s-%s" % (args.expect, args.phase))
            text = read_serial(serial)
            if args.expect == "preview":
                checks.append(("badge", "PREVIEW:badge=1" in text, ""))
                checks.append(("first-entry notice", "PREVIEW:notice=1" in text, ""))
                nm = re.search(r"^NP:save rc=(-?\d+)", text, re.M)
                checks.append(("notepad save rejected",
                               bool(nm) and nm.group(1) == "-6",
                               nm.group(0) if nm else "MISSING NP:save"))
                print("SERIAL %s" % (nm.group(0) if nm else "MISSING NP:save"))
            else:
                checks.append(("no badge in full mode",
                               "PREVIEW:badge=0" in text, ""))
                # 全功能态：记事本保存必须真的写成（rc=0）
                nm = re.search(r"^NP:save rc=(-?\d+)", text, re.M)
                checks.append(("notepad save works in full mode",
                               bool(nm) and nm.group(1) == "0",
                               nm.group(0) if nm else "MISSING NP:save"))
                print("SERIAL %s" % (nm.group(0) if nm else "MISSING NP:save"))
    finally:
        if proc is not None and not args.keep:
            kill_qemu(proc)

    print("\n== SUMMARY (%s / expect=%s) ==" % (args.phase, args.expect))
    bad = 0
    for name, ok, detail in checks:
        print("%s %s%s" % ("PASS" if ok else "FAIL", name,
                           (" :: " + detail) if (detail and not ok) else ""))
        if not ok:
            bad += 1
    print("serial log: %s" % serial)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
