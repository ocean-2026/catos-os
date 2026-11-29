#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""滚动自检取证：三态分别起客人机，跑 kernel `gui scroll-*` 探针，
抓串口 SCROLL:term / SCROLL:note 的 top/total，并落截图到本目录。"""
import os, sys, time, subprocess, socket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = HERE
os.makedirs(OUT, exist_ok=True)

CASES = [
    ("scroll-term",        "term-scroll-mid.png",         "SCROLL:term up"),
    ("scroll-term-bottom", "term-scroll-bottom-follow.png", "SCROLL:term bottom"),
    ("scroll-note",        "note-scroll-60l-mid.png",      "SCROLL:note up"),
]
PORT0 = 4820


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
    """Poll the serial file until the probe's summary SCROLL line appears."""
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
    for sub, png, marker in CASES:
        serial = os.path.join(OUT, "serial-" + sub + ".log")
        if os.path.exists(serial):
            os.remove(serial)
        proc, s = boot_serial(serial, port)
        port += 1
        lines = []
        try:
            q.force_text(s, settle=10)
            if not q.wait_for_prompt(s, timeout=90):
                raise RuntimeError("no prompt")
            # 早期 return 的 scroll 探针自身不切视频模式（主流程 3746 行才
            # con_request_mode(VBE24)）；主机先进 gfx24，探针合成帧才落在
            # screendump 能抓到的 LFB 上。
            q.type_text(s, "gfx gfx24", 0.05)
            q.sendkey(s, "ret", 1.0)
            time.sleep(3.0)
            q.type_text(s, "gui " + sub, 0.05)
            q.sendkey(s, "ret", 1.0)
            txt = wait_marker(serial, marker)
            lines = [l.strip() for l in txt.splitlines() if "SCROLL:" in l]
            shoot(s, os.path.join(OUT, png))
            print("[%s] -> %s" % (sub, png))
            for l in lines:
                print("   ", l)
        finally:
            q.kill_qemu(proc)
            time.sleep(1)
    print("done")


if __name__ == "__main__":
    main()
