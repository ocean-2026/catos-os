#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""settings_scroll_probe.py -- 设置窗选项栏溢出取证（滚条是否出现）。

用法：
  sh tools/qemu_window.sh run settings-scroll 6 -- python3 tests/settings_scroll_probe.py [iso] [--tag before|after]

产出：artifacts/preview-20261211-settings-scroll/settings-<tag>.png（整帧）
      串口日志 serial-<tag>.log（SETTINGS:inst / GUI:audit 行）
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import qemu_driver as qd  # noqa: E402

PORT = int(os.environ.get("SET_PORT", "4644"))
ART = os.path.join(REPO, "artifacts", "preview-20261211-settings-scroll")


def main():
    iso = os.path.abspath(sys.argv[1])
    tag = "shot"
    if "--tag" in sys.argv:
        tag = sys.argv[sys.argv.index("--tag") + 1]
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "serial-%s.log" % tag)
    ppm = os.path.join(ART, "settings-%s.ppm" % tag)
    png = os.path.join(ART, "settings-%s.png" % tag)

    proc = s = None
    try:
        proc, s = qd.boot(qd.find_qemu(), iso, PORT, disk=None, serial=serial)
        qd.sendkey(s, "down", wait=0.6)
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
        qd.type_text(s, "gui audit settings")
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(8.0)
        qd.cmd(s, "screendump %s" % ppm, wait=2.0)
        time.sleep(1.5)
        try:
            from PIL import Image
            im = Image.open(ppm).convert("RGB")
            im.save(png)
            print("FRAME %s %dx%d" % (png, im.width, im.height))
        except Exception as e:                       # noqa: BLE001
            print("image tooling failed: %s" % e)
        try:
            txt = open(serial, "rb").read().decode("utf-8", "replace")
        except OSError:
            txt = ""
        for line in txt.splitlines():
            if line.startswith("SETTINGS:") or line.startswith("GUI:audit"):
                print("SER %s" % line.strip())
    finally:
        qd.kill_qemu(proc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
