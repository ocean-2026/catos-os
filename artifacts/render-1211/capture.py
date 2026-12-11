#!/usr/bin/env python3
"""render-1211 证据采集：静止 / 拖动中 / 两窗重叠三张截图 + 串口计数与 perf。

用法：
  python3 capture.py <iso> <out_dir>
经 qemu_window.sh 闸门调用；只杀本脚本启动的 guest。
"""
import os, sys, time, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q  # noqa

PORT = 4533


def screendump(sock, ppm):
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return True
        time.sleep(0.3)
    return False


def to_png(ppm, png):
    from PIL import Image
    Image.open(ppm).convert("RGB").save(png)


def main():
    iso = sys.argv[1]
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    serial = os.path.join(out, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    qemu = q.find_qemu("/home/user/.local/bin/qemu-system-i386")
    proc, sock = q.boot(qemu, iso, PORT,
                        extra_args=["-smp", "1", "-cpu", "qemu32",
                                    "-vga", "vmware",
                                    "-serial", "file:" + serial])
    try:
        q.force_text(sock)
        if not q.wait_for_prompt(sock, timeout=90.0):
            print("FAIL: prompt"); return 3

        # 静止桌面（进桌面后静置 ≥3 秒，供零重绘取证）
        q.type_text(sock, "gui"); q.sendkey(sock, "ret", 3.0)
        time.sleep(3.0)
        ppm = os.path.join(out, "static.ppm")
        if screendump(sock, ppm):
            to_png(ppm, os.path.join(out, "static.png"))

        # 计数 + perf 基线
        q.type_text(sock, "gui renderstat"); q.sendkey(sock, "ret", 1.0)
        q.type_text(sock, "gui perf reset"); q.sendkey(sock, "ret", 0.5)

        # 两窗重叠（两个 term）
        q.type_text(sock, "gui mw term"); q.sendkey(sock, "ret", 2.0)
        time.sleep(1.5)
        ppm = os.path.join(out, "overlap.ppm")
        if screendump(sock, ppm):
            to_png(ppm, os.path.join(out, "overlap.png"))

        # 拖动中（内核注入拖拽探针）
        q.type_text(sock, "gui g1204drag"); q.sendkey(sock, "ret", 1.0)
        time.sleep(0.4)
        ppm = os.path.join(out, "drag.ppm")
        if screendump(sock, ppm):
            to_png(ppm, os.path.join(out, "drag.png"))

        q.type_text(sock, "gui renderstat"); q.sendkey(sock, "ret", 1.0)
        q.type_text(sock, "gui perf"); q.sendkey(sock, "ret", 1.0)
        time.sleep(1.0)
        print("evidence done ->", out)
    finally:
        q.kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main() or 0)
