#!/usr/bin/env python3
"""v2.92.7 VGA 矩阵探针：QEMU 各 -vga 组合冷启 v2.92.6 ISO，抓串口 + screendump，
判定 bootanim→自动进 desktop 是否成立 / 是否回 shell。

用法:
  python3 tests/v2927_vga_probe.py <variant>
variant: vmware16 | vmware4 | std | cirrus
"""
import os
import sys
import time
import socket

sys.path.insert(0, os.path.join(os.path.dirname(__file__)))
import qemu_driver as qd  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ISO = os.path.join(REPO, "artifacts", "delivery", "catos-v2.92.7.iso")
OUT = os.path.join(REPO, "artifacts", "review", "v2927")
SER = os.path.join(OUT, "serial")
SHOT = os.path.join(OUT, "ui")
os.makedirs(SER, exist_ok=True)
os.makedirs(SHOT, exist_ok=True)

VARIANTS = {
    "vmware16": ["-vga", "vmware"],
    "vmware4": ["-vga", "vmware", "-global", "vmware-svga.vgamem_mb=4"],
    "std": ["-vga", "std"],
    "cirrus": ["-vga", "cirrus"],
}

MARKERS = ["IB:desktop-up", "IB:desktop-fail", "GUI:login auto system",
           "GUI:login auto system failed", "shell prompt ready",
           "GUI:bootanim done", "GUI:bootanim mode-fail",
           "GUI:login no-account", "gui: 进入图形块桌面失败"]


def serial_text(path):
    try:
        with open(path, errors="ignore") as f:
            return f.read()
    except OSError:
        return ""


def main():
    var = sys.argv[1] if len(sys.argv) > 1 else "vmware16"
    extra = VARIANTS[var]
    serial = os.path.join(SER, f"{var}.serial.txt")
    shot_ppm = os.path.join(SHOT, f"{var}.ppm")
    shot_png = os.path.join(SHOT, f"{var}.png")
    if os.path.exists(serial):
        os.remove(serial)

    qemu = qd.find_qemu()
    port = 4927
    proc, sock = qd.boot(qemu, ISO, port, extra_args=extra,
                         serial=serial, monitor_wait=40)
    print(f"[probe] {var}: qemu pid={proc.pid} extra={extra}")

    outcome = "timeout"
    deadline = time.time() + 55
    while time.time() < deadline:
        t = serial_text(serial)
        hits = [m for m in MARKERS if m in t]
        if "IB:desktop-fail" in t or "GUI:login auto system failed" in t \
                or "GUI:bootanim mode-fail" in t or "gui: 进入图形块桌面失败" in t:
            outcome = "fail"; break
        if "IB:desktop-up" in t and "GUI:login auto system" in t:
            outcome = "desktop"; break
        if "shell prompt ready" in t:
            outcome = "shell"; break
        time.sleep(1.5)

    time.sleep(3.0)  # 让动画/桌面稳定
    try:
        qd.cmd(sock, f"screendump {shot_ppm}", 1.2)
    except Exception as e:
        print("[probe] screendump failed:", e)
    qd.kill_qemu(proc)

    t = serial_text(serial)
    print(f"[probe] {var}: outcome={outcome}")
    for m in MARKERS:
        if m in t:
            print(f"  marker: {m}")
    # 摘要串口尾部
    lines = [ln for ln in t.splitlines() if ln.strip()][-25:]
    print("---- serial tail ----")
    for ln in lines:
        print("  " + ln)
    print("---- shot:", shot_ppm)


if __name__ == "__main__":
    main()
