#!/usr/bin/env python3
import os, sys, time, subprocess, socket
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
CASES = [("mw tb", "TB:entry", "dbg-tb.log", "dbg-tb.png"),
         ("brcase edit", "BR:edit", "dbg-br.log", "dbg-br.png")]

def boot_serial(serial, port):
    qemu = q.find_qemu() or os.path.expanduser("~/bin/qemu-system-i386")
    cmd = [qemu, "-m", "256", "-smp", "1", "-cpu", "qemu32",
           "-vga", "std", "-no-reboot", "-net", "none", "-display", "none",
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

def main():
    port = 4860
    for arg, marker, log, png in CASES:
        serial = os.path.join(HERE, log)
        if os.path.exists(serial): os.remove(serial)
        proc, s = boot_serial(serial, port); port += 1
        try:
            q.force_text(s, settle=10)
            q.wait_for_prompt(s, timeout=90)
            q.type_text(s, "gfx gfx24", 0.05); q.sendkey(s, "ret", 1.0)
            time.sleep(3.0)
            q.type_text(s, "gui " + arg, 0.05); q.sendkey(s, "ret", 1.0)
            dl = time.time() + 25
            while time.time() < dl:
                txt = open(serial, encoding="utf-8", errors="replace").read()
                if marker in txt: break
                time.sleep(0.3)
            time.sleep(1.0)
            ppm = os.path.join(HERE, png.replace(".png", ".ppm"))
            q.cmd(s, "screendump " + ppm, 1.0)
            time.sleep(1.0)
            try:
                from PIL import Image
                Image.open(ppm).convert("RGB").save(os.path.join(HERE, png))
                os.remove(ppm)
            except Exception as e:
                print("PNG fail", e)
            print("==== %s ====" % arg)
            print(open(serial, encoding="utf-8", errors="replace").read())
        finally:
            q.kill_qemu(proc); time.sleep(1)

main()
