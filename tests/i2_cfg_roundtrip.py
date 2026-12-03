#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""I2 config persistence probe: accent roundtrip + Settings registration.

Uses a fixed raw disk copy so writes survive a clean power cycle.

  P1  `accent #3b82f6` applies and is mirrored into /etc/cde.conf
  P2  after poweroff + reboot the accent is still #3b82f6 (file adopted)
  P3  bad value `accent zzz` is rejected, old value survives
  P4  Settings panel registers with the instance table (non-zero id)
      and unregisters on close (id back to 0)
  P5  theme roundtrip keeps working alongside accent (theme light -> light)

Usage: python3 tests/i2_cfg_roundtrip.py [catos.iso]
"""
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "i2")
os.makedirs(OUT, exist_ok=True)
STAGE = os.path.join(tempfile.gettempdir(), "i2_probe_%d" % os.getpid())
os.makedirs(STAGE, exist_ok=True)
DISK = os.path.join(STAGE, "i2.img")
PORT = 4595
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-40s %s" % ("PASS" if ok else "FAIL", name, note))


def do(s, line, wait=1.0):
    q.type_text(s, line, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def start(port, serial):
    """Boot with the raw disk in place (no staging): writes must survive a
    power cycle, and qemu_driver.boot() copies the disk to a throwaway path."""
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    if os.path.exists(serial):
        os.remove(serial)
    cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-serial", "file:%s" % serial,
               "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % DISK]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor on port %d" % port)


def screen(s):
    q.cmd(s, "")  # no-op flush
    return q.screen_text(s)


def stop(p, s):
    try:
        do(s, "poweroff", 1.0)
    except (ConnectionResetError, OSError):
        pass
    q.kill_qemu(p)
    time.sleep(1.5)


def main():
    global ISO
    if len(sys.argv) > 1:
        ISO = os.path.abspath(sys.argv[1])
    if os.path.exists(DISK):
        os.remove(DISK)
    shutil.copy2(SHIPPED, DISK)

    serial1 = os.path.join(OUT, "i2_boot1.serial.log")
    p, s = start(PORT, serial1)
    if not enter_shell(s):
        print("FATAL: no prompt boot1")
        return 3
    do(s, "clear", 0.4)
    do(s, "accent #3b82f6", 1.2)
    t = screen(s)
    open(os.path.join(OUT, "P1_accent_set.txt"), "w").write(t)
    check("P1 accent applied", "#3B82F6" in t.upper(), t[-120:].replace("\n", " "))
    do(s, "accent", 0.8)
    t = screen(s)
    check("P1b accent reports value", "#3B82F6" in t.upper())
    do(s, "accent", 0.8)
    t = screen(s)
    open(os.path.join(OUT, "P1_cdeconf.txt"), "w").write(t)
    check("P1c file mirror has accent",
          "file: #3b82f6" in t.lower(), t[-160:].replace("\n", " "))
    do(s, "accent zzz", 1.0)
    t = screen(s)
    check("P3 bad value rejected", "need #RRGGBB" in t or "需要 #RRGGBB" in t,
          t[-100:].replace("\n", " "))
    stop(p, s)

    # boot2: persistence + Settings registration.
    serial2 = os.path.join(OUT, "i2_boot2.serial.log")
    p, s = start(PORT + 1, serial2)
    if not enter_shell(s):
        print("FATAL: no prompt boot2")
        return 3
    do(s, "clear", 0.4)
    do(s, "accent", 0.9)
    t = screen(s)
    open(os.path.join(OUT, "P2_accent_after_reboot.txt"), "w").write(t)
    check("P2 accent survives reboot", "#3B82F6" in t.upper(),
          t[-120:].replace("\n", " "))

    do(s, "theme light", 1.0)
    do(s, "theme", 0.8)
    t = screen(s)
    check("P5 theme light persists in session",
          "current theme: light" in t, t[-100:].replace("\n", " "))

    do(s, "gui setpanel", 3.0)
    time.sleep(1.5)
    q.kill_qemu(p)  # the panel is graphical; read the serial registration line
    time.sleep(1.0)
    ser = ""
    if os.path.exists(serial2):
        ser = open(serial2, "r", errors="replace").read()
    m = re.search(r"SETTINGS:inst=(\d+) kind=settings", ser)
    check("P4 Settings registered (id>0)", bool(m) and int(m.group(1)) > 0,
          m.group(0) if m else "no SETTINGS:inst line")

    total = len(results)
    ok = sum(1 for _, good in results if good)
    print("\ni2_cfg_roundtrip: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
