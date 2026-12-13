#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_cr_run.py — PF:CR 崩态自抓窗口 runner（临时诊断，用完即摘）。

不挂 GDB 写点、不加 watchpoint；只启动诊断 ISO，复刻 menu 触发路径，
在串口上抓 `PF:CR` 转储行与 #PF 崩溃（`vector=0000000e` / `eip=2612`）。

纪律：走 tools/qemu_window.sh flock 单实例；不 kill 他人 qemu；不改产品逻辑。
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                        wait_for_prompt, type_text, sendkey)  # noqa: E402

PANIC_RE = re.compile(r"vector=0000000e|PANIC|eip=2612|check_exception")
PFCR_RE = re.compile(r"PF:CR")


def sha12(path):
    if not os.path.isfile(path):
        return None
    h = subprocess.run(["sha256sum", path], capture_output=True, text=True)
    return h.stdout.split()[0][:8] if h.returncode == 0 else None


def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    return open(path, errors="ignore").read()


def drive_menu(sock, settle):
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, "gui shot-menu-geo")
    sendkey(sock, "ret", 1.0)
    time.sleep(settle)
    # 重复下移，复刻稳定复现点的按键节奏。
    for _ in range(6):
        sendkey(sock, "down", 0.6)
    return True


def drive_window(sock, settle):
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, "gui")
    sendkey(sock, "ret", 1.0)
    time.sleep(settle)
    sendkey(sock, "alt-t", 0.6)
    sendkey(sock, "ret", 0.8)
    return True


def parse_args(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--pe", required=True)
    ap.add_argument("--out", default=None)
    ap.add_argument("--group", choices=["menu", "window"], default="menu")
    ap.add_argument("--port", type=int, default=4720)
    ap.add_argument("--timeout", type=float, default=480.0)
    ap.add_argument("--settle", type=float, default=6.0)
    ap.add_argument("--dry-run", action="store_true")
    return ap.parse_args(argv)


def main(argv):
    args = parse_args(argv)
    out = os.path.abspath(args.out or os.path.join(
        REPO, "artifacts", "gate", "pf-cr-%d" % int(time.time())))
    os.makedirs(out, exist_ok=True)
    serial = os.path.join(out, "serial-%s.log" % args.group)

    iso_sha = sha12(args.iso)
    pe_sha = sha12(args.pe)
    print("# PF:CR 崩态自抓 runner")
    print("# 证据目录：%s" % out)
    print("# ISO=%s sha=%s" % (args.iso, iso_sha))
    print("# PE =%s sha=%s" % (args.pe, pe_sha))
    print("# group=%s timeout=%.0fs" % (args.group, args.timeout))

    pe_copy = os.path.join(out, "kernel.pe.cr")
    shutil.copy2(args.pe, pe_copy)
    with open(os.path.join(out, "nm-cr.txt"), "w", encoding="utf-8") as f:
        subprocess.run(["nm", "-n", args.pe], stdout=f, check=True)

    if args.dry_run:
        print("# dry-run：不起 QEMU。")
        return 0

    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 3
    print("# qemu=%s" % qemu)

    extra = ["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
             "-serial", "file:" + serial]
    proc, sock = boot(qemu, args.iso, args.port, extra_args=extra)

    crashed = False
    pfcr = False
    try:
        driver = drive_menu if args.group == "menu" else drive_window
        if not driver(sock, args.settle):
            print("ERROR: 未到 shell 提示符")
            return 2
        deadline = time.time() + args.timeout
        while time.time() < deadline:
            txt = read_text(serial)
            if PFCR_RE.search(txt):
                pfcr = True
            if PANIC_RE.search(txt):
                crashed = True
                break
            time.sleep(1.0)
    finally:
        kill_qemu(proc)
        time.sleep(1.0)

    txt = read_text(serial)
    pfcr_lines = [ln for ln in txt.splitlines() if "PF:CR" in ln]
    summary = {
        "iso_sha": iso_sha, "pe_sha": pe_sha, "group": args.group,
        "crashed": crashed, "pfcr": pfcr,
        "pfcr_lines": pfcr_lines,
        "panic_hit": bool(PANIC_RE.search(txt)),
        "serial_bytes": len(txt),
    }
    with open(os.path.join(out, "cr-hit.json"), "w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=1)
    print("# 记录：crashed=%s pfcr=%s PF:CR 行=%d 串口=%dB"
          % (crashed, pfcr, len(pfcr_lines), len(txt)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
