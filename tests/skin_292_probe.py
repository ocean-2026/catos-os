#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
CatOS v2.92 个性化主题实机取证探针（原本 / 小清新 / 上游）。
每个场景独立起停 QEMU（一次 boot 只跑一个 `gui` 探针），HMP screendump 出 PPM 再转 PNG。
用法: python3 tests/skin_292_probe.py <catos.iso> [out_dir] [场景名过滤...]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd
from PIL import Image

PORT = int(os.environ.get("SKIN_PORT", "4665"))
SETTLE = float(os.environ.get("SKIN_SETTLE", "5.0"))

# name, shell probe command, settle seconds
SCENARIOS = [
    ("classic-desktop",   "gui shot-empty classic", 4.0),
    ("classic-settings-p", "gui shot-settings 1 0 classic", 5.0),
    ("fresh-desktop",     "gui shot-empty fresh", 4.0),
    ("fresh-menu",        "gui shot-menu fresh", 5.0),
    ("fresh-settings-p",  "gui shot-settings 1 0 fresh", 5.0),
    ("fresh-notepad",     "gui shot-notepad fresh", 5.0),
    ("fresh-files",       "gui shot-files fresh", 5.0),
    ("upstream-desktop",  "gui shot-empty upstream", 4.0),
    ("upstream-menu",     "gui shot-menu upstream", 5.0),
    ("upstream-settings-p", "gui shot-settings 1 0 upstream", 5.0),
    ("upstream-notepad",  "gui shot-notepad upstream", 5.0),
    ("upstream-files",    "gui shot-files upstream", 5.0),
    ("upstream-term",     "gui shot-term upstream", 5.0),
]

BAD = ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "BAD-cur", "GUARD-CLOBBER")


def main():
    iso = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else \
        os.path.join(REPO, "kernel_v25", "catos.iso")
    out = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else \
        os.path.join(REPO, "artifacts", "skin-292")
    filt = sys.argv[3:]
    os.makedirs(out, exist_ok=True)
    rc = 0
    for name, cmd_s, settle in SCENARIOS:
        if filt and not any(f in name for f in filt):
            continue
        ppm = os.path.join(out, name + ".ppm")
        png = os.path.join(out, name + ".png")
        serial = os.path.join(out, name + ".serial.log")
        for p in (serial, ppm, png):
            if os.path.exists(p):
                os.remove(p)
        proc = sock = None
        try:
            proc, sock = qd.boot(qd.find_qemu(), iso, PORT, disk=None,
                                 serial=serial, extra_args=["-vga", "vmware"])
            qd.force_text(sock)
            if not qd.wait_for_prompt(sock, timeout=90.0):
                print("FATAL: no shell prompt for", name, flush=True)
                rc = 3
                continue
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
                print("FAIL: screendump empty for", name, flush=True)
                rc = 4
                continue
            im = Image.open(ppm).convert("RGB")
            im.save(png)
            txt = ""
            try:
                txt = open(serial, "rb").read().decode("utf-8", "replace")
            except OSError:
                pass
            bad = [b for b in BAD if b in txt]
            marks = []
            for line in txt.splitlines():
                if line.startswith(("SETTINGS:", "ST:path=open", "GUI:settings-rows")):
                    marks.append(line.strip())
            print("FRAME %s %dx%d bad=%s" % (png, im.size[0], im.size[1],
                                             ",".join(bad) if bad else "-"), flush=True)
            for m in marks[-6:]:
                print("  SER", m, flush=True)
            os.remove(ppm)
        except Exception as e:  # noqa
            print("EXC", name, repr(e), flush=True)
            rc = 5
        finally:
            try:
                qd.kill_qemu(proc)
            except Exception:
                pass
    print("DONE rc=%d" % rc, flush=True)
    return rc


if __name__ == "__main__":
    sys.exit(main())