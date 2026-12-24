#!/usr/bin/env python3
"""v2.92.7 复核：冷启自动进桌面后，Esc 回文本 shell，盲打 `desktop` 可再次进桌面。

用法: python3 tests/v2927_desktop_reenter.py [vmware|std|cirrus]
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import qemu_driver as qd  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ISO = os.path.join(REPO, "artifacts", "delivery", "catos-v2.92.7.iso")
OUT = os.path.join(REPO, "artifacts", "review", "v2927")
SER = os.path.join(OUT, "serial")
SHOT = os.path.join(OUT, "ui")

VGA = {
    "vmware": ["-vga", "vmware"],
    "std": ["-vga", "std"],
    "cirrus": ["-vga", "cirrus"],
}


def serial_text(p):
    try:
        with open(p, errors="ignore") as f:
            return f.read()
    except OSError:
        return ""


def main():
    var = sys.argv[1] if len(sys.argv) > 1 else "vmware"
    serial = os.path.join(SER, f"reenter-{var}.serial.txt")
    shot = os.path.join(SHOT, f"reenter-{var}.ppm")
    if os.path.exists(serial):
        os.remove(serial)

    proc, sock = qd.boot(qd.find_qemu(), ISO, 4928,
                         extra_args=VGA[var], serial=serial, monitor_wait=40)
    print(f"[reenter] {var} pid={proc.pid}")
    try:
        # 1. 等冷启自动进桌面
        deadline = time.time() + 55
        while time.time() < deadline:
            t = serial_text(serial)
            if "IB:desktop-up" in t or "IB:desktop-fail" in t:
                break
            time.sleep(1.5)
        t = serial_text(serial)
        if "IB:desktop-fail" in t:
            print("[reenter] cold boot already failed:",
                  [ln for ln in t.splitlines() if "why=" in ln])
            return
        print("[reenter] cold desktop-up OK")

        # 2. Esc 回文本 shell（force_text 内含 Esc + consent 重试）
        qd.force_text(sock, settle=8.0)
        if not qd.wait_for_prompt(sock, 30.0):
            print("[reenter] FAIL: no text prompt after Esc")
            return
        print("[reenter] back at text shell")

        # 3. 盲打 desktop 命令
        qd.type_text(sock, "desktop", 0.15)
        qd.sendkey(sock, "ret", 0.3)

        # 4. 等第二次 desktop-up
        deadline = time.time() + 40
        up2 = False
        while time.time() < deadline:
            t = serial_text(serial)
            if t.count("IB:desktop-up") >= 2:
                up2 = True
                break
            if "IB:desktop-fail" in t:
                break
            time.sleep(1.5)
        time.sleep(3.0)
        qd.cmd(sock, f"screendump {shot}", 1.2)
        if up2:
            print("[reenter] OK: typed `desktop` re-entered desktop (2nd up)")
        else:
            print("[reenter] FAIL: typed desktop did not re-enter")
            for ln in serial_text(serial).splitlines()[-15:]:
                print("  " + ln)
    finally:
        qd.kill_qemu(proc)


if __name__ == "__main__":
    main()
