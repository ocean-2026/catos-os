#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
CatOS 设置窗 v2.83 取证探针（1211 线）。
四页（通用/通知/隐私/关于）走持久桌面链路 `gui shot-settings <页> <展开>`，
每页独立起停 QEMU，settle 后 screendump 出 PPM 再转 PNG；串口留存
SETTINGS:inst= 与 ST:sb（路径/可见/视口/内容）证据。
用法: python3 tests/settings_1211_probe.py <catos.iso>
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd
from PIL import Image

PORT = int(os.environ.get("SET_PORT", "4655"))
ART = os.path.join(REPO, "artifacts", "settings-1211")
SETTLE = float(os.environ.get("SET_SETTLE", "5.0"))


def convert_png(ppm, png):
    Image.open(ppm).convert("RGB").save(png)

# 名称, 页号(-1=不切), 展开高级
SCENARIOS = [
    # v2.92：导航新增第 2 项「个性化」（PAGE_PERSONAL），其后页号顺延 +1
    ("general",  0, 1),
    ("personal", 1, 0),
    ("notif",    2, 0),
    ("privacy",  3, 0),
    ("about",    4, 0),
]


def serial_has(serial, needle):
    try:
        return needle in open(serial, "rb").read().decode("utf-8", "replace")
    except OSError:
        return False


def main():
    iso = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else \
        os.path.join(REPO, "kernel_v25", "catos.iso")
    os.makedirs(ART, exist_ok=True)

    for name, page, expand in SCENARIOS:
        ppm = os.path.join(ART, name + ".ppm")
        png = os.path.join(ART, name + ".png")
        serial = os.path.join(ART, "serial.log")
        if os.path.exists(serial):
            os.remove(serial)
        if os.path.exists(ppm):
            os.remove(ppm)

        proc = sock = None
        try:
            proc, sock = qd.boot(qd.find_qemu(), iso, PORT, disk=None,
                                 serial=serial,
                                 extra_args=["-vga", "vmware"])
            qd.force_text(sock)
            if not qd.wait_for_prompt(sock, timeout=90.0):
                print("FATAL: no shell prompt for", name)
                return 3

            if page >= 0:
                cmd = "gui shot-settings %d %d" % (page, expand)
            else:
                cmd = "gui shot-settings"
            qd.type_text(sock, cmd, wait=0.05)
            qd.sendkey(sock, "ret", wait=0.3)
            time.sleep(SETTLE)

            qd.cmd(sock, "screendump %s" % ppm, 1.0)
            deadline = time.time() + 10.0
            while time.time() < deadline:
                if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                    break
                time.sleep(0.3)
            if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
                print("FAIL: screendump empty for", name)
                return 4
            convert_png(ppm, png)

            inst = serial_has(serial, "SETTINGS:inst=")
            sb = serial_has(serial, "ST:sb ")
            print("FRAME %s %s inst=%d sb=%d" %
                  (png, os.path.getsize(png) and "1280x1024", inst, sb))
            if not inst:
                print("FAIL: settings instance not registered for", name)
                return 5
        finally:
            qd.kill_qemu(proc)

    # 汇总 ST:sb 证据
    txt = open(serial, "rb").read().decode("utf-8", "replace")
    for line in txt.splitlines():
        if line.startswith("ST:sb ") or line.startswith("SETTINGS:"):
            print("SER", line.strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
