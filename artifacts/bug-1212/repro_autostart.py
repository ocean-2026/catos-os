#!/usr/bin/env python3
"""BUG-B 编译期自测驱动（不经 shell 注入）。

配合 REPRO=1 构建的镜像：桌面 autostart 后，内核 idle 帧里的 rps_frame_tick
自动驱动 设置窗 开/关/重开，串口落 RPS:/RENDER:/ZO: 与异常面包屑。
本脚本只负责起 guest、等待足够帧、收尾，不向 shell 发任何键。

用法: python3 repro_autostart.py <iso> <serial-out> [wait_sec]
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import find_qemu, boot, kill_qemu  # noqa: E402

PORT = 4710
CRASH_RE = re.compile(
    r"#|PANIC|exc |eip=|cr2=|cr3=|GP|PF|UD|intr\]")


def main():
    iso = sys.argv[1]
    serial = sys.argv[2]
    wait = float(sys.argv[3]) if len(sys.argv) > 3 else 30.0
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found")
        return 2
    if os.path.exists(serial):
        os.remove(serial)

    proc, sock = boot(qemu, iso, PORT, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial],
                      monitor_wait=40)
    crashed = False
    try:
        t0 = time.time()
        while time.time() - t0 < wait:
            time.sleep(1.0)
            if os.path.exists(serial):
                with open(serial, "rb") as fh:
                    txt = fh.read().decode("utf-8", "replace")
                if re.search(r"\[intr\] exc |PANIC", txt):
                    crashed = True
                    break
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        txt = fh.read().decode("utf-8", "replace")

    rps = [ln for ln in txt.splitlines() if ln.startswith("RPS:")]
    rend = [ln for ln in txt.splitlines() if ln.startswith("RENDER:")]
    print("== RPS ==")
    print("\n".join(rps) if rps else "(none)")
    print("== RENDER (deg/af) ==")
    for ln in rend:
        print(ln)
    print("== crash ==", "YES" if crashed else "no")
    return 0 if not crashed else 1


if __name__ == "__main__":
    sys.exit(main())
