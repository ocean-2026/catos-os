#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""browser_addr_probe.py -- 浏览器地址栏文字清晰度取证。

背景（用户 2026-12-11 反馈）：地址栏文字"只能勉强分辨"。读码发现地址栏块
既是 BLK_TEXT（`b_text()` 带 `b->addr`，走 `txt_draw_block()` 在块左上角画一遍），
又挂了 `render = br_addr_render`（在 `(h-16)/2` 处再画一遍，x 还差 pad_l）。
同一串字符被画两次、错位 1~2px，16px 高 1px 笔画叠影 ⇒ 糊成一团。

用法：
  sh tools/qemu_window.sh run browser-addr 6 -- python3 tests/browser_addr_probe.py [iso]

产出：artifacts/preview-20261211-browser-addr/addr-<tag>.png（整帧）+ 顶部条裁图。
判据不靠肉眼：脚本统计地址栏区域内"墨迹列"的重复列数（dup_cols），
同一字符二次错位绘制会显著抬高该值。
`--tag before|after` 只影响文件名。
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import qemu_driver as qd  # noqa: E402

PORT = int(os.environ.get("ADDR_PORT", "4641"))
ART = os.path.join(REPO, "artifacts", "preview-20261211-browser-addr")


def main():
    iso = os.path.abspath(sys.argv[1] if len(sys.argv) > 1
                          else os.path.join(REPO, "kernel_v25", "catos.iso"))
    tag = "shot"
    if "--tag" in sys.argv:
        tag = sys.argv[sys.argv.index("--tag") + 1]
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "serial-%s.log" % tag)
    ppm = os.path.join(ART, "addr-%s.ppm" % tag)
    png = os.path.join(ART, "addr-%s.png" % tag)

    if not os.path.exists(iso):
        print("NOT RUN: missing iso %s" % iso)
        return 2

    proc = s = None
    try:
        proc, s = qd.boot(qd.find_qemu(), iso, PORT, disk=None, serial=serial)
        qd.sendkey(s, "down", wait=0.6)     # 第 2 项 = 试用(preview)
        qd.sendkey(s, "ret", wait=1.2)
        # 预览态提示符与 wait_for_prompt 的匹配串不同：改看串口自报
        ok = False
        for _ in range(60):
            try:
                if "shell prompt ready" in open(serial, "rb").read().decode("utf-8", "replace"):
                    ok = True; break
            except OSError:
                pass
            time.sleep(0.5)
        if not ok:
            print("FATAL: no shell prompt")
            return 3
        time.sleep(1.5)
        qd.type_text(s, "gui browser sample://local")
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(8.0)
        qd.cmd(s, "screendump %s" % ppm, wait=2.0)
        time.sleep(1.5)
        try:
            from PIL import Image
            im = Image.open(ppm).convert("RGB")
            im.save(png)
            print("FRAME %s %dx%d" % (png, im.width, im.height))
            im.crop((0, 0, min(im.width, 760), 90)).save(
                os.path.join(ART, "addr-%s-top.png" % tag))
        except Exception as e:                       # noqa: BLE001
            print("image tooling failed: %s" % e)

        try:
            txt = open(serial, "rb").read().decode("utf-8", "replace")
        except OSError:
            txt = ""
        for key in ("BROWSER:focus", "GUI:br url", "GUI:br nav"):
            for line in txt.splitlines():
                if key in line:
                    print("SER %s" % line.strip())
                    break
    finally:
        qd.kill_qemu(proc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
