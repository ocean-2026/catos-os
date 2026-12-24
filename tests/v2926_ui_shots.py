#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.6 设置页三主题实拍探针（液态玻璃）。

每场景独立起停 QEMU（一次 boot 只跑一个 `gui` 探针），HMP screendump 落 PPM 转 PNG，
串口日志同名 .serial.log。复用 skin_292_probe 的命令口径：
  `gui shot-settings <页> <展开> <主题>`
页：0 通用 / 1 个性化 / 4 关于；主题：classic / fresh / upstream。

用法:
  python3 tests/v2926_ui_shots.py [场景过滤...]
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

ART = os.path.join(REPO, "artifacts", "review", "v2926", "ui")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2926-shot"
PORT = int(os.environ.get("V2925_SHOT_PORT", "4841"))
SETTLE = float(os.environ.get("V2925_SHOT_SETTLE", "5.0"))

# name, shell probe command, settle seconds
SCENARIOS = [
    ("classic-settings-general",  "gui shot-settings 0 0 classic", 5.0),
    ("classic-settings-personal", "gui shot-settings 1 0 classic", 5.0),
    ("classic-settings-about",     "gui shot-settings 4 0 classic", 5.0),
    ("fresh-settings-general",    "gui shot-settings 0 0 fresh",   5.0),
    ("fresh-settings-personal",   "gui shot-settings 1 0 fresh",   5.0),
    ("fresh-settings-about",      "gui shot-settings 4 0 fresh",   5.0),
    ("upstream-settings-general", "gui shot-settings 0 0 upstream", 5.0),
    ("upstream-settings-personal","gui shot-settings 1 0 upstream",5.0),
    ("upstream-settings-about",   "gui shot-settings 4 0 upstream", 5.0),
]

BAD = ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "BAD-cur", "GUARD-CLOBBER",
       "VK:BAD", "PF:KS")


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=1800)


def main():
    os.makedirs(ART, exist_ok=True)
    filt = sys.argv[1:]
    rc = 0
    for name, cmd_s, settle in SCENARIOS:
        if filt and not any(f in name for f in filt):
            continue
        ppm = os.path.join(ART, name + ".ppm")
        png = os.path.join(ART, name + ".png")
        serial = os.path.join(ART, name + ".serial.log")
        for p in (serial, ppm, png):
            if os.path.exists(p):
                os.remove(p)
        proc = sock = None
        try:
            lease("acquire", 8)
            proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None,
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
            txt = open(serial, "rb").read().decode("utf-8", "replace")
            bad = [b for b in BAD if b in txt]
            marks = [l.strip() for l in txt.splitlines()
                     if l.startswith(("SETTINGS:", "ST:path=open", "GUI:settings-rows"))]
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
            lease("release")
    print("DONE rc=%d" % rc, flush=True)
    return rc


if __name__ == "__main__":
    sys.exit(main())
