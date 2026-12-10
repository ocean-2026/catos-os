#!/usr/bin/env python3
"""T-31: launch the GUI desktop from the installed disk, capture frame."""
import os, sys, time, subprocess, socket
ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q
from qemu_regress import ppm_to_png
QEMU = "/home/user/.local/bin/qemu-system-i386"
DISK = "/tmp/t31_installed.img"
SER = os.path.join(ROOT, "artifacts/t31/serial/desktop-up.log")
PPM = os.path.join(ROOT, "artifacts/t31/frames/desktop-up.ppm")
PNG = os.path.join(ROOT, "artifacts/t31/frames/desktop-up.png")
PORT = 13897
for f in (SER, PPM, PNG):
    if os.path.exists(f): os.remove(f)
cmd = [QEMU, "-m", "256", "-no-reboot", "-net", "none",
       "-drive", "file=%s,format=raw,if=ide" % DISK,
       "-boot", "order=c", "-display", "none",
       "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
       "-serial", "file:" + SER]
proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
sock = None
for _ in range(40):
    if proc.poll() is not None: raise RuntimeError("qemu exited")
    try:
        sock = socket.create_connection(("127.0.0.1", PORT), timeout=5); break
    except OSError: time.sleep(2)
try:
    end = time.time()+30
    while time.time() < end:
        time.sleep(2)
        if "S9 shell prompt ready" in open(SER,errors="replace").read(): break
    q.type_text(sock, "gui"); q.sendkey(sock, "ret", 1.0)
    time.sleep(8.0)
    t = open(SER, errors="replace").read()
    print("desktop-up marker:", "IB:desktop-up" in t)
    print("desktop-fail:", "IB:desktop-fail" in t)
    print("fault:", ("page fault" in t) or ("PANIC" in t))
    q.cmd(sock, "screendump %s" % PPM, 0.6)
    time.sleep(1.0)
    if os.path.exists(PPM) and os.path.getsize(PPM) > 0:
        ppm_to_png(PPM, PNG); print("frame:", PNG)
    for l in t.splitlines():
        if "IB:desktop" in l or "S9" in l: print("  |", l)
finally:
    q.cmd(sock, "quit", 0.5)
    try: proc.wait(timeout=5)
    except Exception: proc.kill()
