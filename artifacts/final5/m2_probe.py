#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""微批次 M2 取证：任务栏实例按钮 + 浏览器多实例池/地址栏/历史/错误页。

纯取证，不改 kernel_v25/src。每例独立起客人机：
  1) force_text 回文本控制台，等提示符；
  2) 主机先送 `gfx gfx24` 进 VBE24（brcase 探针自身不切模式，early return 前
     主流程 3746 行的 con_request_mode 不执行，LFB 为空会抓到文本控制台帧）；
  3) 跑 `gui <探针>`，轮询串口摘要行后立即 screendump；
  4) 串口全文落 serial-*.log，截图落本目录子文件夹。
"""
import os, sys, time, subprocess, socket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = HERE
os.makedirs(os.path.join(OUT, "taskbar"), exist_ok=True)
os.makedirs(os.path.join(OUT, "browser"), exist_ok=True)

# (gui 参数, 串口摘要 marker, 截图相对路径, 串口日志相对路径, 过滤打点前缀)
CASES = [
    ("mw tb",       "TB:entry",       "taskbar/taskbar-two-instances.png",  "taskbar/serial-two-instances.log",  ["TB:entry", "FOCUS:"]),
    ("mw tbactive", "TB:entry",       "taskbar/taskbar-active-highlight.png", "taskbar/serial-active-highlight.log", ["TB:entry", "FOCUS:"]),
    ("mw tbclose",  "TB:entry",        "taskbar/taskbar-closed-removed.png", "taskbar/serial-closed-removed.log",  ["TB:entry", "FOCUS:"]),
    ("brcase edit", "BR:edit",         "browser/browser-url-edit.png",       "browser/serial-url-edit.log",       ["BR:edit", "BROWSER:", "FOCUS:"]),
    ("brcase hist", "BR:fwd",          "browser/browser-back-forward.png",    "browser/serial-back-forward.log",   ["BR:", "BROWSER:", "FOCUS:"]),
    ("brcase error","BR:error",         "browser/browser-error-page.png",    "browser/serial-error-page.log",     ["BR:error", "BROWSER:", "FOCUS:"]),
    ("brcase two",  "BROWSER:inst",    "browser/browser-two-instances.png",  "browser/serial-two-instances.log",  ["BROWSER:", "BR:", "FOCUS:"]),
]
PORT0 = 4830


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
        png = os.path.join(OUT, png_rel)
        if os.path.exists(serial):
            os.remove(serial)
        proc, s = boot_serial(serial, port)
        port += 1
        try:
            q.force_text(s, settle=10)
            if not q.wait_for_prompt(s, timeout=90):
                raise RuntimeError("no prompt")
            # 主机先进 gfx24，探针合成帧才落在 screendump 能抓到的 LFB 上。
            q.type_text(s, "gfx gfx24", 0.05)
            q.sendkey(s, "ret", 1.0)
            time.sleep(3.0)
            q.type_text(s, "gui " + arg, 0.05)
            q.sendkey(s, "ret", 1.0)
            txt = wait_marker(serial, marker)
            shoot(s, png)
            hits = [l.strip() for l in txt.splitlines()
                    if any(l.strip().startswith(p) for p in prefixes)]
            print("[gui %s] -> %s" % (arg, png_rel))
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
