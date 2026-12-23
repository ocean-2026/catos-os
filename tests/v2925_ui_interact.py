#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.5 设置页交互取证：切页 / 拖标题栏 / 液态玻璃开关前后对比。

坐标基于 1280x1024、classic 主题实测（设置窗 root 240,16,800,600）：
  - 侧栏「个性化」导航行中心 ~ (330, 178)
  - 液态玻璃开关（个性化页 外观微调 卡末行）中心 ~ (960, 444)
  - 标题栏拖拽起点 ~ (400, 32)

用法: python3 tests/v2925_ui_interact.py [场景过滤...]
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

ART = os.path.join(REPO, "artifacts", "review", "v2925", "ui")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2925-interact"
PORT = int(os.environ.get("V2925_IA_PORT", "4850"))

BAD = ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "BAD-cur", "GUARD-CLOBBER",
       "VK:BAD", "PF:KS")


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=1800)


def reset_to_origin(sock):
    qd.cmd(sock, "mouse_move -1200 -1200", 0.3)
    time.sleep(0.5)
    return [0, 0]


def move_to(sock, cur, target, step=120, wait=0.22):
    tx, ty = target
    while cur[0] != tx or cur[1] != ty:
        dx = max(-step, min(step, tx - cur[0]))
        dy = max(-step, min(step, ty - cur[1]))
        qd.cmd(sock, "mouse_move %d %d" % (dx, dy), wait)
        cur[0] += dx
        cur[1] += dy
    time.sleep(0.3)


def click(sock, cur, target, settle=3.0):
    move_to(sock, cur, target)
    qd.cmd(sock, "mouse_button 1", 0.3)
    time.sleep(0.15)
    qd.cmd(sock, "mouse_button 0", 0.3)
    time.sleep(settle)


def shoot(sock, name):
    ppm = os.path.join(ART, name + ".ppm")
    png = os.path.join(ART, name + ".png")
    serial = os.path.join(ART, name + ".serial.log")
    for p in (ppm, png, serial):
        if os.path.exists(p):
            os.remove(p)
    qd.cmd(sock, "screendump %s" % ppm, 1.0)
    dl = time.time() + 10.0
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    Image.open(ppm).convert("RGB").save(png)
    os.remove(ppm)
    ia = os.path.join(ART, "_ia.serial.log")
    txt = open(ia, "rb").read().decode("utf-8", "replace") if os.path.exists(ia) else ""
    bad = [b for b in BAD if b in txt]
    print("FRAME %s bad=%s" % (png, ",".join(bad) if bad else "-"), flush=True)
    return png


def boot_settings(proc_holder, cmd_s):
    lease("acquire", 8)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None,
                         serial=os.path.join(ART, "_ia.serial.log"),
                         extra_args=["-vga", "vmware"])
    proc_holder[0] = proc
    qd.force_text(sock)
    if not qd.wait_for_prompt(sock, timeout=90.0):
        raise RuntimeError("no shell prompt")
    qd.type_text(sock, cmd_s, wait=0.05)
    qd.sendkey(sock, "ret", 0.6)
    time.sleep(5.0)
    return sock


def main():
    os.makedirs(ART, exist_ok=True)
    filt = sys.argv[1:]
    rc = 0

    # 1) 液态玻璃开关：on 实拍 → 点击 → off 实拍
    if not filt or "glass" in filt:
        holder = [None]
        try:
            sock = boot_settings(holder, "gui shot-settings 1 0 classic")
            shoot(sock, "glass-on-personal")
            cur = reset_to_origin(sock)
            click(sock, cur, (986, 444), settle=3.5)
            shoot(sock, "glass-off-personal")
        except Exception as e:  # noqa
            print("EXC glass", repr(e), flush=True); rc = 5
        finally:
            qd.kill_qemu(holder[0]); lease("release")

    # 2) 切页：通用页 → 点侧栏「个性化」
    if not filt or "nav" in filt:
        holder = [None]
        try:
            sock = boot_settings(holder, "gui shot-settings 0 0 classic")
            shoot(sock, "nav-general")
            cur = reset_to_origin(sock)
            click(sock, cur, (330, 178), settle=3.0)
            shoot(sock, "nav-to-personal")
        except Exception as e:  # noqa
            print("EXC nav", repr(e), flush=True); rc = 5
        finally:
            qd.kill_qemu(holder[0]); lease("release")

    # 3) 标题栏拖拽：开窗后拖标题栏平移
    if not filt or "drag" in filt:
        holder = [None]
        try:
            sock = boot_settings(holder, "gui shot-settings 1 0 classic")
            shoot(sock, "drag-before")
            cur = reset_to_origin(sock)
            move_to(sock, cur, (400, 32))
            qd.cmd(sock, "mouse_button 1", 0.35)
            time.sleep(0.2)
            # 按住拖 (120, 60)
            for _ in range(3):
                qd.cmd(sock, "mouse_move 40 20", 0.22)
                cur[0] += 40; cur[1] += 20
            time.sleep(0.3)
            qd.cmd(sock, "mouse_button 0", 0.35)
            time.sleep(2.0)
            shoot(sock, "drag-after")
        except Exception as e:  # noqa
            print("EXC drag", repr(e), flush=True); rc = 5
        finally:
            qd.kill_qemu(holder[0]); lease("release")

    print("DONE rc=%d" % rc, flush=True)
    return rc


if __name__ == "__main__":
    sys.exit(main())
