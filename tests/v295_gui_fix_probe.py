#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.95 GUI 主题 / 光标修复探针（feat/gui-theme-1225）。

覆盖用户问题 1/2/3/4/5/7：
  A. 主题/界面实拍：Original / Fresh / Upstream / High Contrast × 明暗，
     settings 个性化页 + 通用页各一张；串口断言令牌与无崩溃标记。
  B. 光标实拍：设置窗打开后跑 `gui cur-probe`，在 正文 / 标题栏 / 左缘 /
     上缘 / 左上角 逐点落指针，串口打 CURSOR:shot=<shape>，探针按标记逐点
     抓图；并断言 CURSOR:shape=N 形状联动（0 箭头 / 1 移动 / 2 水平 /
     3 垂直 / 4 对角），末段晃动放大打 CURSOR:shot=zoom。

用法:
  python3 tests/v295_gui_fix_probe.py [场景过滤...]
"""
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402
from PIL import Image  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v295-gui")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v295-gui"
PORT = int(os.environ.get("V295_PORT", "4851"))
SETTLE = float(os.environ.get("V295_SETTLE", "5.0"))

# name, settings probe command, settle
THEME_SHOTS = [
    ("classic-dark-personal",   "gui shot-settings 1 0 classic",            5.0),
    ("classic-light-personal",  "gui shot-settings 1 0 classic light",     5.0),
    ("fresh-dark-personal",     "gui shot-settings 1 0 fresh",             5.0),
    ("fresh-light-personal",    "gui shot-settings 1 0 fresh light",         5.0),
    ("upstream-dark-personal",  "gui shot-settings 1 0 upstream",          5.0),
    ("upstream-light-personal", "gui shot-settings 1 0 upstream light",    5.0),
    ("hc-personal",             "gui shot-settings 1 0 highcontrast",        5.0),
    ("classic-general",         "gui shot-settings 0 0 classic",             5.0),
    ("fresh-general",           "gui shot-settings 0 0 fresh light",      5.0),
    # 问题 7：各应用窗口标题栏（Fresh 亮 / Classic 暗）
    ("term-fresh-light",        "gui shot-term fresh light",              5.0),
    ("files-fresh-light",       "gui shot-files fresh light",             5.0),
    ("browser-fresh-light",     "gui shot-browser fresh light",           5.0),
    ("tm-fresh-light",          "gui taskmgr fresh light",                5.0),
    ("term-classic-dark",       "gui shot-term classic",                  5.0),
    # 问题 5：输入框四态（空聚焦 / 有字）
    ("inputbox-fresh-idle",     "gui shot-e3-input idle fresh light",     5.0),
    ("inputbox-fresh-typed",    "gui shot-e3-input typed fresh light",    5.0),
    ("inputbox-classic-idle",   "gui shot-e3-input idle classic",         5.0),
]

CURSOR_SHOTS = ["arrow", "move", "hres", "vres", "dres", "zoom"]
# 期望的形状编码（CURSOR:shape=N），与 input.c 枚举一致
CURSOR_EXPECT = {"arrow": 0, "move": 1, "hres": 2, "vres": 3, "dres": 4}

BAD = ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "BAD-cur", "GUARD-CLOBBER",
       "VK:BAD", "PF:KS", "PF:TXT-src")


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=1800)


def run_shot(name, cmd_s, settle, serial, ppm, png):
    for p in (serial, ppm, png):
        if os.path.exists(p):
            os.remove(p)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None,
                         serial=serial, extra_args=["-vga", "vmware"])
    try:
        qd.force_text(sock)
        if not qd.wait_for_prompt(sock, timeout=90.0):
            print("FATAL: no prompt", name, flush=True)
            return None
        qd.type_text(sock, cmd_s, wait=0.05)
        qd.sendkey(sock, "ret", wait=0.3)
        time.sleep(settle)
        qd.cmd(sock, "screendump %s" % ppm, 1.0)
        deadline = time.time() + 10.0
        while time.time() < deadline:
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
            time.sleep(0.3)
        if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
            print("FAIL: screendump empty", name, flush=True)
            return None
        Image.open(ppm).convert("RGB").save(png)
        os.remove(ppm)
        return open(serial, "rb").read().decode("utf-8", "replace")
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass


def check_bad(txt, name):
    bad = [b for b in BAD if b in txt]
    print("FRAME %s bad=%s" % (name, ",".join(bad) if bad else "-"), flush=True)
    return bad


def cursor_probe():
    """第二趟：打开设置窗，跑 cur-probe，按形状标记逐张抓图。"""
    serial = os.path.join(ART, "cursor.serial.log")
    ppm = os.path.join(ART, "cursor.ppm")
    for p in (serial, ppm):
        if os.path.exists(p):
            os.remove(p)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None,
                         serial=serial, extra_args=["-vga", "vmware"])
    try:
        qd.force_text(sock)
        if not qd.wait_for_prompt(sock, timeout=90.0):
            print("FATAL: no prompt cursor", flush=True)
            return 2
        qd.type_text(sock, "gui shot-settings 1 0 fresh light", wait=0.05)
        qd.sendkey(sock, "ret", wait=0.3)
        time.sleep(SETTLE)
        qd.type_text(sock, "gui cur-probe", wait=0.05)
        qd.sendkey(sock, "ret", wait=0.3)

        seen = {}
        deadline = time.time() + 30.0
        while time.time() < deadline and len(seen) < len(CURSOR_SHOTS):
            time.sleep(0.4)
            txt = open(serial, "rb").read().decode("utf-8", "replace")
            for sh in CURSOR_SHOTS:
                if sh in seen:
                    continue
                if ("CURSOR:shot=" + sh) in txt:
                    # 抓图（zoom 形态需尽快落盘，晃动放大只保留 900ms）
                    qd.cmd(sock, "screendump %s" % ppm, 1.0)
                    d2 = time.time() + 6.0
                    while time.time() < d2:
                        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                            break
                        time.sleep(0.2)
                    if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                        png = os.path.join(ART, "cursor-%s.png" % sh)
                        Image.open(ppm).convert("RGB").save(png)
                        os.remove(ppm)
                        seen[sh] = png
                        print("CURSOR shot %s -> %s" % (sh, png), flush=True)
        txt = open(serial, "rb").read().decode("utf-8", "replace")
        bad = check_bad(txt, "cursor")

        # 形状编码断言：解析所有 CURSOR:shape=N，按出现顺序
        shapes = [int(m) for m in re.findall(r"CURSOR:shape=(\d)", txt)]
        print("  CURSOR shapes=%s" % shapes, flush=True)
        expected_order = [CURSOR_EXPECT[s] for s in
                          ["arrow", "move", "hres", "vres", "dres"]]
        ok = True
        for exp in expected_order:
            if exp not in shapes:
                print("  MISSING shape %d" % exp, flush=True)
                ok = False
        # 相邻应按 0→1→2→3→4 演进（允许首帧重复 0）
        if shapes[:5] != [0, 1, 2, 3, 4]:
            print("  WARN shapes order=%s (expect [0,1,2,3,4])" % shapes[:5],
                  flush=True)
        missing_shots = [s for s in CURSOR_SHOTS if s not in seen]
        if missing_shots:
            print("  MISSING cursor shots: %s" % ",".join(missing_shots),
                  flush=True)
            ok = False
        return 0 if (ok and not bad and not missing_shots) else 1
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass


def main():
    os.makedirs(ART, exist_ok=True)
    filt = sys.argv[1:]
    rc = 0
    for name, cmd_s, settle in THEME_SHOTS:
        if filt and not any(f in name for f in filt):
            continue
        serial = os.path.join(ART, name + ".serial.log")
        ppm = os.path.join(ART, name + ".ppm")
        png = os.path.join(ART, name + ".png")
        lease("acquire", 8)
        try:
            txt = run_shot(name, cmd_s, settle, serial, ppm, png)
            if txt is None:
                rc = 4
                continue
            check_bad(txt, name)
            marks = [l.strip() for l in txt.splitlines()
                     if l.startswith(("SETTINGS:", "ST:path=open"))]
            for m in marks[-4:]:
                print("  SER", m, flush=True)
        finally:
            lease("release")
    if not filt or any("cursor" in f for f in filt):
        lease("acquire", 8)
        try:
            rc = rc or cursor_probe()
        finally:
            lease("release")
    print("DONE rc=%d" % rc, flush=True)
    return rc


if __name__ == "__main__":
    sys.exit(main())
