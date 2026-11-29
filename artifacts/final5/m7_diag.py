#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""M7 取证：hist / error / edit 三例，抓串口 + 三张复核截图。"""
import os, sys, time, subprocess, socket
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = os.path.join(HERE, "browser")
os.makedirs(OUT, exist_ok=True)
CASES = [("edit",  "BR:edit",  "browser-url-edit.png",    "serial-m7-edit.log"),
         ("hist",  "BR:fwd",   "browser-back-forward.png", "serial-m7-hist.log"),
         ("error", "BR:error", "browser-error-page.png",  "serial-m7-error.log")]
PORT0 = 4860

def boot_serial(serial, port):
    vga = os.environ.get("VGA", "std")
    qemu = q.find_qemu() or os.path.expanduser("~/bin/qemu-system-i386")
    cmd = [qemu, "-m", "256", "-smp", "1", "-cpu", "qemu32",
           "-vga", vga, "-no-reboot", "-net", "none", "-display", "none",
           "-boot", "order=d", "-cdrom", ISO,
           "-serial", "file:" + serial,
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    if os.path.exists(ppm): os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    dl = time.time() + 10
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0: break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        os.remove(ppm)
    except Exception as e:
        print("  PNG fail", e)

def wait_marker(serial, marker, timeout=25.0):
    dl = time.time() + timeout
    while time.time() < dl:
        try:
            t = open(serial, encoding="utf-8", errors="replace").read()
            if marker in t: return t
        except OSError: pass
        time.sleep(0.3)
    return open(serial, encoding="utf-8", errors="replace").read()

def main():
    port = PORT0
    for mode, marker, png_rel, log_rel in CASES:
        serial = os.path.join(OUT, log_rel)
        png = os.path.join(OUT, png_rel)
        if os.path.exists(serial): os.remove(serial)
        proc, s = boot_serial(serial, port); port += 1
        try:
            q.force_text(s, settle=10)
            if not q.wait_for_prompt(s, timeout=90): raise RuntimeError("no prompt")
            q.type_text(s, "gfx gfx24", 0.05); q.sendkey(s, "ret", 1.0)
            time.sleep(3.0)
            q.type_text(s, "gui brcase " + mode, 0.05); q.sendkey(s, "ret", 1.0)
            wait_marker(serial, marker)
            time.sleep(1.0)
            shoot(s, png)
            print("=== %s -> %s ===" % (mode, png_rel))
            for l in open(serial, encoding="utf-8", errors="replace"):
                if l.startswith(("BROWSER:", "BR:", "br:")):
                    print("  " + l.rstrip())
        finally:
            q.kill_qemu(proc); time.sleep(1)

if __name__ == "__main__":
    main()
