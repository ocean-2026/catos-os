#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""微批次 M4 取证：任务栏实例按钮上屏（三张帧）+ 滚动探针 follow= 打点串口。

纯取证，不改 kernel_v25/src。每例独立起客人机：
  1) force_text 回文本控制台，等提示符；
  2) 主机先送 `gfx gfx24` 进 VBE24；
  3) 跑 `gui <探针>`，轮询串口摘要行后立即 screendump；
  4) 串口全文落 serial-*.log，截图落 taskbar/。
"""
import os, sys, time, subprocess, socket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = HERE
os.makedirs(os.path.join(OUT, "taskbar"), exist_ok=True)

# (gui 参数, 串口摘要 marker, 截图相对路径 or None, 串口日志相对路径, 过滤打点前缀)
CASES = [
    ("mw tb",        "TB:entry", "taskbar/taskbar-two-instances.png",   "taskbar/serial-two-instances.log",   ["TB:entry", "FOCUS:"]),
    ("mw tbactive",  "TB:entry", "taskbar/taskbar-active-highlight.png", "taskbar/serial-active-highlight.log", ["TB:entry", "FOCUS:"]),
    ("mw tbclose",   "TB:entry", "taskbar/taskbar-closed-removed.png",   "taskbar/serial-closed-removed.log",  ["TB:entry", "FOCUS:"]),
    ("scroll-term",  "SCROLL:term", None,                                "taskbar/serial-follow-up.log",       ["SCROLL:term"]),
    ("scroll-term-bottom", "SCROLL:term", None,                          "taskbar/serial-follow-bottom.log",   ["SCROLL:term"]),
]
PORT0 = 4840


def boot_serial(serial, port):
    vga = os.environ.get("VGA", "std")
    qemu = q.find_qemu() or os.path.expanduser("~/bin/qemu-system-i386")
    cmd = [qemu, "-m", "256", "-smp", "1", "-cpu", "qemu32",
           "-vga", vga, "-no-reboot", "-net", "none", "-display", "none",
           "-boot", "order=d", "-cdrom", ISO,
           "-serial", "file:" + serial,
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor")


def shoot(s, png):
    ppm = png.replace(".png", ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    dl = time.time() + 10
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        os.remove(ppm)
    except Exception as e:
        print("  PNG fail", e)


def wait_marker(serial, marker, timeout=25.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            txt = open(serial, encoding="utf-8", errors="replace").read()
            if marker in txt:
                return txt
        except OSError:
            pass
        time.sleep(0.3)
    return open(serial, encoding="utf-8", errors="replace").read()


def main():
    port = PORT0
    for arg, marker, png_rel, log_rel, prefixes in CASES:
        serial = os.path.join(OUT, log_rel)
        png = os.path.join(OUT, png_rel) if png_rel else None
        if os.path.exists(serial):
            os.remove(serial)
        proc, s = boot_serial(serial, port)
        port += 1
        try:
            q.force_text(s, settle=10)
            if not q.wait_for_prompt(s, timeout=90):
                raise RuntimeError("no prompt")
            q.type_text(s, "gfx gfx24", 0.05)
            q.sendkey(s, "ret", 1.0)
            time.sleep(3.0)
            q.type_text(s, "gui " + arg, 0.05)
            q.sendkey(s, "ret", 1.0)
            txt = wait_marker(serial, marker)
            if png:
                shoot(s, png)
            hits = [l.strip() for l in txt.splitlines()
                    if any(l.strip().startswith(p) for p in prefixes)]
            print("[gui %s] -> %s" % (arg, png_rel or log_rel))
            for l in hits:
                print("   ", l)
            if not hits:
                print("    !! no matching serial line; marker=%s" % marker)
        finally:
            q.kill_qemu(proc)
            time.sleep(1)
    print("done")


if __name__ == "__main__":
    main()
