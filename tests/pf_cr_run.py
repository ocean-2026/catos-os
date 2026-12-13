#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_cr_run.py — PF:CR 崩态自抓窗口 runner（临时诊断，用完即摘）。

不挂 GDB 写点、不加 watchpoint；只启动诊断 ISO，复刻 menu 触发路径，
在串口上抓 `PF:CR` 转储行与 #PF 崩溃（`vector=0000000e` / `eip=2612`）。

硬闸（A/B 判据，避免早起退出被记成 NO-CRASH）：
- 有效窗必须串口出现 `menu-rect` 且 `GUI:frame n=` 最大帧号 >= 60；
- 否则判 `INVALID-NO-MENU`，退出码 7，不当崩溃/不崩结论。
落盘：`serial-<group>.log`、`run-summary.json`、`verdict.txt`、`nm.txt`。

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
MENU_RE = re.compile(r"menu-rect")
FRAME_RE = re.compile(r"GUI:frame n=(\d+)")
EIP_RE = re.compile(r"eip=([0-9a-fA-F]+)")
ESP_RE = re.compile(r"esp=([0-9a-fA-F]+)")
MOUSE_EV_RE = re.compile(r"MOUSE:abs|MOUSE:click")
RAG_RE = re.compile(r"PF:RAG")
RAG_FN_RE = re.compile(r"PF:RAG(?:-CORRUPT)? fn=")
ESP_PROBE_RE = re.compile(r"PF:ESP")
SWAP_RE = re.compile(r"PF:SWAP")

MIN_FRAMES = 120


def sha12(path):
    if not os.path.isfile(path):
        return None
    h = subprocess.run(["sha256sum", path], capture_output=True, text=True)
    return h.stdout.split()[0][:8] if h.returncode == 0 else None


def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    return open(path, errors="ignore").read()


def analyze(txt, minframes=MIN_FRAMES):
    frames = [int(x) for x in FRAME_RE.findall(txt)]
    maxframe = max(frames) if frames else 0
    menu = bool(MENU_RE.search(txt))
    crash = bool(PANIC_RE.search(txt))
    me = EIP_RE.search(txt)
    ms = ESP_RE.search(txt)
    eip = me.group(1) if me else None
    esp = ms.group(1) if ms else None
    # 近似口径：PS/2 IRQ12 入队无现成串口标记；鼠标事件数仅统计注入条目
    # MOUSE:abs/MOUSE:click 行数；timer tick 无标记，以 GUI:frame 行数作调度活跃度代理。
    mouse_events = len(MOUSE_EV_RE.findall(txt))
    frame_lines = len(FRAME_RE.findall(txt))
    rag_lines = [ln for ln in txt.splitlines() if RAG_FN_RE.search(ln)]
    rag_boot = [ln for ln in txt.splitlines() if RAG_RE.search(ln) and not RAG_FN_RE.search(ln)]
    esp_lines = [ln for ln in txt.splitlines() if ESP_PROBE_RE.search(ln)]
    swap_lines = [ln for ln in txt.splitlines() if SWAP_RE.search(ln)]
    valid = menu and maxframe >= minframes
    if crash and valid:
        verdict = "CRASH eip=%s esp=%s frames=%d" % (eip or "?", esp or "?", maxframe)
    elif valid:
        verdict = "NO-CRASH frames=%d menu=yes" % maxframe
    else:
        verdict = "INVALID-NO-MENU frames=%d" % maxframe
    return {
        "crashed": crash, "valid": valid, "menu": menu,
        "frames": maxframe, "eip": eip, "esp": esp, "verdict": verdict,
        "mouse_events_approx": mouse_events,
        "tick_proxy_frame_lines": frame_lines,
        "rag_lines": rag_lines,
        "rag_boot": rag_boot,
        "esp_lines": esp_lines,
        "swap_lines": swap_lines,
    }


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
    ap.add_argument("--min-frames", type=int, default=MIN_FRAMES)
    ap.add_argument("--sample", default=None, help="样本标签，如 A1/B3，落盘台账")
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
    t_start = time.strftime("%H:%M:%S")
    print("# PF:CR 崩态自抓 runner")
    print("# 证据目录：%s" % out)
    print("# 样本：%s" % (args.sample or "?"))
    print("# ISO=%s sha=%s" % (args.iso, iso_sha))
    print("# PE =%s sha=%s" % (args.pe, pe_sha))
    print("# group=%s timeout=%.0fs min-frames=%d" % (args.group, args.timeout, args.min_frames))

    # 符号表落盘（nm.txt）。
    with open(os.path.join(out, "nm.txt"), "w", encoding="utf-8") as f:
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
            summary = {"sample": args.sample, "iso_sha": iso_sha, "pe_sha": pe_sha,
                       "group": args.group, "crashed": False, "valid": False,
                       "menu": False, "frames": 0, "eip": None, "esp": None,
                       "flt": False, "mouse_events_approx": 0,
                       "tick_proxy_frame_lines": 0, "rag_lines": [],
                       "verdict": "INVALID-NO-MENU frames=0", "serial_bytes": 0}
            _write_outputs(out, summary, [])
            return 7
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
    ana = analyze(txt, args.min_frames)
    t_end = time.strftime("%H:%M:%S")
    summary = {
        "sample": args.sample, "iso_sha": iso_sha, "pe_sha": pe_sha,
        "group": args.group, "started": t_start, "ended": t_end,
        "crashed": ana["crashed"], "valid": ana["valid"], "menu": ana["menu"],
        "frames": ana["frames"], "eip": ana["eip"], "esp": ana["esp"],
        "flt": pfcr, "pfcr_lines": pfcr_lines, "rag_lines": ana["rag_lines"],
        "rag_boot": ana["rag_boot"],
        "esp_lines": ana["esp_lines"][:80],
        "esp_total": len(ana["esp_lines"]),
        "swap_lines": ana["swap_lines"][:80],
        "swap_total": len(ana["swap_lines"]),
        "mouse_events_approx": ana["mouse_events_approx"],
        "tick_proxy_frame_lines": ana["tick_proxy_frame_lines"],
        "verdict": ana["verdict"], "serial_bytes": len(txt),
        "counters_note": "mouse_events_approx=MOUSE:abs/click 注入条目行数；"
                         "tick_proxy_frame_lines=GUI:frame 行数，均为串口近似口径，"
                         "PS/2 入队与 timer tick 无现成计数。",
    }
    _write_outputs(out, summary, pfcr_lines)
    print("# 记录：%s 串口=%dB RAG=%d" % (ana["verdict"], len(txt), len(ana["rag_lines"])))
    return 0 if ana["valid"] else 7


def _write_outputs(out, summary, pfcr_lines):
    with open(os.path.join(out, "run-summary.json"), "w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=1)
    with open(os.path.join(out, "verdict.txt"), "w", encoding="utf-8") as f:
        f.write(summary["verdict"] + "\n")
    with open(os.path.join(out, "rag.txt"), "w", encoding="utf-8") as f:
        for ln in summary.get("rag_lines", []):
            f.write(ln + "\n")
    with open(os.path.join(out, "esp.txt"), "w", encoding="utf-8") as f:
        for ln in summary.get("esp_lines", []):
            f.write(ln + "\n")
    with open(os.path.join(out, "swap.txt"), "w", encoding="utf-8") as f:
        for ln in summary.get("swap_lines", []):
            f.write(ln + "\n")


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
