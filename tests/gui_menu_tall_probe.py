#!/usr/bin/env python3
"""P4-C0b 菜单第三态（超高例滚到底）帧重拍。

身份改显式 tag 后，旧帧不能当证据；本探针进 GUI 带 `tall` 探针：追加合成行并
menu_scroll_bottom()，抓滚到底帧，串口 `menu-rect` 必须 scroll>0、rows>8。

用法: python3 tests/gui_menu_tall_probe.py [iso]
证据落 artifacts/gui-p4c0b/。
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p4c0b")
os.makedirs(ART, exist_ok=True)
PORT = 4711


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found"); return 2
    serial = os.path.join(ART, "serial-menu-tall.log")
    proc, sock = boot(qemu, iso, PORT, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: prompt never appeared"); return 3
        type_text(sock, "gui shot-menu-geo tall")
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)

        ppm = os.path.join(ART, "menu-tall.ppm")
        if os.path.exists(ppm):
            os.remove(ppm)
        cmd(sock, "screendump %s" % ppm, 1.0)
        deadline = time.time() + 10.0
        while time.time() < deadline:
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
            time.sleep(0.3)

        txt = open(serial, encoding="utf-8", errors="replace").read()
        m = re.search(r"scroll=(\d+).*?rows=(\d+)", txt)
        scroll = int(m.group(1)) if m else -1
        rows = int(m.group(2)) if m else -1
        ppm_ok = os.path.exists(ppm) and os.path.getsize(ppm) > 0
        ok = ppm_ok and scroll > 0 and rows > 8
        print("MENU_TALL ppm=%s scroll=%d rows=%d" % (ppm_ok, scroll, rows))
        print("MENU_TALL result=%d" % (1 if ok else 0))
        return 0 if ok else 4
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
