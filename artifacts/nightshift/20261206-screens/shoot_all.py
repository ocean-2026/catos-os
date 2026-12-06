#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""17:00 收束轮：三个可见改动的截图证据（只出图，不改代码）。

一次运行 = 三次开机：
  1) 三色圆点 · 正常主题：gui shot-notepad            -> lights-normal.png + lights-crop2x.png
  2) 三色圆点 · HC 主题：gui shot-notepad x hc         -> lights-hc.png (+ lights-hc-crop2x.png)
  3) A v2 底部贴底 + 07 圆角：gui notepad -> F11 前后   -> bottom-stick-before/after.png
     随后 abc + ESC 弹出关闭对话框                       -> radius-check.png

用法： python3 shoot_all.py
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.environ.get("G4_REPO") or "/home/user/work/catos-os"
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")


def shoot(s, ppm):
    q.cmd(s, "screendump %s" % ppm, 1.0)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return ppm
        time.sleep(0.3)
    raise RuntimeError("screendump 无输出: %s" % ppm)


def png(src, dst, box=None, scale=1):
    from PIL import Image
    im = Image.open(src).convert("RGB")
    if box:
        im = im.crop(box)
    if scale != 1:
        im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    im.save(dst)
    print("PNG %s %dx%d" % (dst, im.width, im.height))


def boot(idx):
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, 4700 + idx,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    q.force_text(s, settle=10)
    if not q.wait_for_prompt(s, timeout=150):
        raise RuntimeError("no shell prompt")
    return proc, s


def run(idx, cmds):
    proc, s = boot(idx)
    try:
        for text, wait in cmds:
            q.type_text(s, text, 0.05)
            q.sendkey(s, "ret", wait)
    finally:
        q.kill_qemu(proc)
        time.sleep(0.3)


def main():
    os.makedirs(HERE, exist_ok=True)
    # ---- 1) 正常主题三色圆点 ----
    proc, s = boot(1)
    try:
        q.type_text(s, "gui shot-notepad", 0.05)
        q.sendkey(s, "ret", 1.5)
        time.sleep(3.0)
        p = shoot(s, os.path.join(HERE, "lights-normal.ppm"))
        png(p, os.path.join(HERE, "lights-normal.png"))
        png(p, os.path.join(HERE, "lights-crop2x.png"), box=(588, 60, 664, 96), scale=2)
    finally:
        q.kill_qemu(proc)
        time.sleep(0.3)

    # ---- 2) HC 主题三色圆点 ----
    proc, s = boot(2)
    try:
        q.type_text(s, "gui shot-notepad x hc", 0.05)
        q.sendkey(s, "ret", 1.5)
        time.sleep(3.0)
        p = shoot(s, os.path.join(HERE, "lights-hc.ppm"))
        png(p, os.path.join(HERE, "lights-hc.png"))
        png(p, os.path.join(HERE, "lights-hc-crop2x.png"),
            box=(588, 60, 664, 96), scale=2)
    finally:
        q.kill_qemu(proc)
        time.sleep(0.3)

    # ---- 3) 底部贴底（F11 拉高前后）+ 圆角对话框 ----
    proc, s = boot(3)
    try:
        q.type_text(s, "gui notepad", 0.05)
        q.sendkey(s, "ret", 1.5)
        time.sleep(2.5)
        p1 = shoot(s, os.path.join(HERE, "bottom-stick-before.ppm"))
        png(p1, os.path.join(HERE, "bottom-stick-before.png"))
        png(p1, os.path.join(HERE, "bottom-stick-before-crop.png"),
            box=(120, 40, 700, 420), scale=1)
        q.sendkey(s, "f11", 1.0)          # 全屏/还原：窗口拉高到工作区
        time.sleep(1.2)
        p2 = shoot(s, os.path.join(HERE, "bottom-stick-after.ppm"))
        png(p2, os.path.join(HERE, "bottom-stick-after.png"))
        png(p2, os.path.join(HERE, "bottom-stick-after-crop.png"),
            box=(120, 24, 700, 620), scale=1)
        # 07 圆角：正文里打 abc 后 ESC 触发关闭对话框（圆角 16 + 三颗 r8 按钮）
        q.type_text(s, "abc", 0.08)
        time.sleep(0.4)
        q.sendkey(s, "esc", 1.2)
        time.sleep(0.8)
        p3 = shoot(s, os.path.join(HERE, "radius.ppm"))
        png(p3, os.path.join(HERE, "radius-check.png"))
        png(p3, os.path.join(HERE, "radius-check-2x.png"),
            box=(480, 380, 800, 560), scale=2)
    finally:
        q.kill_qemu(proc)
        time.sleep(0.3)


if __name__ == "__main__":
    main()
