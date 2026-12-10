#!/usr/bin/env python3
"""T-31 four-step tail: change a setting, power-cycle, verify it persists.

Uses the cdeconf accent path (the same save/load layer the Settings UI
calls: cdeconf_save_accent / cdeconf_load). Phase A: boot installed disk,
set accent; Phase B: fresh boot (power cycle), read accent back.
"""
import os, sys, time, subprocess, socket, re
ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q
QEMU = "/home/user/.local/bin/qemu-system-i386"
DISK = "/tmp/t31_installed.img"
SER_A = os.path.join(ROOT, "artifacts/t31/serial/persist-set.log")
SER_B = os.path.join(ROOT, "artifacts/t31/serial/persist-read.log")
PORT_A, PORT_B = 13895, 13896
TARGET = "#2E7D32"

def boot_disk(img, port, serial):
    cmd = [QEMU, "-m", "256", "-no-reboot", "-net", "none",
           "-drive", "file=%s,format=raw,if=ide" % img,
           "-boot", "order=c", "-display", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
           "-serial", "file:" + serial]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc); raise RuntimeError("no monitor")

def wait_s9(serial, dl=40):
    t = ""
    end = time.time() + dl
    while time.time() < end:
        time.sleep(2)
        if os.path.exists(serial):
            t = open(serial, errors="replace").read()
            if "S9 shell prompt ready" in t: break
    return t

def read_file_accent(serial):
    t = open(serial, errors="replace").read()
    m = re.search(r"file:\s*([#][0-9A-Fa-f]{6})", t) or \
        re.search(r"restored=([#][0-9A-Fa-f]{6})", t) or \
        re.search(r"IB:cfg accent=([#][0-9A-Fa-f]{6})", t)
    return m.group(1) if m else None

# Phase A: set
for f in (SER_A, SER_B):
    if os.path.exists(f): os.remove(f)
proc, sock = boot_disk(DISK, PORT_A, SER_A)
try:
    wait_s9(SER_A)
    q.type_text(sock, "accent"); q.sendkey(sock, "ret", 1.0)
    time.sleep(1.0)
    q.type_text(sock, "accent %s" % TARGET); q.sendkey(sock, "ret", 1.0)
    time.sleep(2.0)
    ta = open(SER_A, errors="replace").read()
    print("phaseA set target:", TARGET)
    print("phaseA write-fail:", "CDECONF:write-fail" in ta)
finally:
    q.cmd(sock, "quit", 0.5)
    try: proc.wait(timeout=5)
    except Exception: proc.kill()

# Phase B: power cycle, read back
proc2, sock2 = boot_disk(DISK, PORT_B, SER_B)
try:
    wait_s9(SER_B)
    q.type_text(sock2, "accent"); q.sendkey(sock2, "ret", 1.0)
    time.sleep(1.5)
    tb = open(SER_B, errors="replace").read()
    after = read_file_accent(SER_B)
    print("phaseB accent on disk:", after)
    print("PERSIST OK:", after and after.upper() == TARGET.upper())
    for l in tb.splitlines():
        if "accent" in l.lower() or "S9" in l: print("  |", l)
finally:
    q.cmd(sock2, "quit", 0.5)
    try: proc2.wait(timeout=5)
    except Exception: proc2.kill()
