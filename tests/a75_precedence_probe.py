#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""A7.5 key-conflict precedence probe (T1/T2/T3/T6).

The v2.72 rule is "hive stays primary": /etc/cde.conf is a mirror and is
adopted only when the hive carries no scheme label.  This probe pins that
order down on a real QEMU disk:

  T1  hive Theme=light + cde.conf theme=dark  -> light (hive wins)
  T2  hive Theme=light + no cde.conf          -> light (file missing)
  T3  fresh volume, no cde.conf               -> built-in dark
  T6  hive Theme=custom + cde.conf purple,dark-> dark (bad value rejected)

T4 (L1 accent) needs the Settings UI; T5 (read-only disk) needs a
read-only drive.  Both are recorded as not covered by this text probe.

Usage: python3 tests/a75_precedence_probe.py [catos.iso]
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
OUT = os.path.join(ROOT, "artifacts", "v282", "a75")
os.makedirs(OUT, exist_ok=True)
STAGE = os.path.join(tempfile.gettempdir(), "a75_probe_%d" % os.getpid())
os.makedirs(STAGE, exist_ok=True)
DISK = os.path.join(STAGE, "disk.img")
FRESH = os.path.join(STAGE, "fresh.img")
PORT = 4561
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-34s %s" % ("PASS" if ok else "FAIL", name, note))


def boot(port, disk):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % disk]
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


def do(sock, line, wait=1.0):
    q.type_text(sock, line, 0.01)
    q.sendkey(sock, "ret", wait)


def enter_shell(sock):
    time.sleep(12.0)
    q.sendkey(sock, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(sock)
    return q.wait_for_prompt(sock, 120.0)


def read_theme(sock, tag):
    do(sock, "clear", 0.4)
    do(sock, "theme", 1.0)
    text = q.screen_text(sock)
    open(os.path.join(OUT, tag + ".txt"), "w").write(text)
    m = re.search(r"current theme:\s*(\S+)", text)
    return m.group(1) if m else ""


def stop(p, s):
    try:
        do(s, "poweroff", 1.0)
    except (ConnectionResetError, OSError):
        pass
    q.kill_qemu(p)
    time.sleep(1.5)


def prepare(disk):
    if os.path.exists(disk):
        os.remove(disk)
    shutil.copy2(SHIPPED, disk)


def main():
    global ISO
    iso = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else ISO
    if not os.path.isfile(iso):
        print("ISO not found: %s" % iso)
        return 2
    ISO = iso

    # T1: hive light + file dark.
    prepare(DISK)
    p, s = boot(PORT, DISK)
    if not enter_shell(s):
        print("FATAL: no prompt T1 setup")
        return 3
    do(s, "hive set HKLM\\Software\\CatOS\\Terminal\\Theme light", 0.8)
    do(s, "hive save", 1.0)
    do(s, "echo theme=dark > /etc/cde.conf", 0.8)
    stop(p, s)
    p, s = boot(PORT + 1, DISK)
    if not enter_shell(s):
        print("FATAL: no prompt T1 read")
        return 3
    got = read_theme(s, "T1_hive_light_file_dark")
    check("T1 hive light beats file dark", got == "light", "got=%r" % got)
    stop(p, s)

    # T2: hive light, no file.
    do_disk = DISK
    p, s = boot(PORT + 2, do_disk)
    if not enter_shell(s):
        print("FATAL: no prompt T2")
        return 3
    do(s, "rm /etc/cde.conf", 0.8)
    do(s, "hive set HKLM\\Software\\CatOS\\Terminal\\Theme light", 0.8)
    do(s, "hive save", 1.0)
    stop(p, s)
    p, s = boot(PORT + 3, do_disk)
    if not enter_shell(s):
        print("FATAL: no prompt T2 read")
        return 3
    got = read_theme(s, "T2_hive_only")
    check("T2 hive light with no file", got == "light", "got=%r" % got)
    stop(p, s)

    # T3: fresh volume.
    if os.path.exists(FRESH):
        os.remove(FRESH)
    open(FRESH, "wb").truncate(64 * 1024 * 1024)
    p, s = boot(PORT + 4, FRESH)
    if not enter_shell(s):
        print("FATAL: no prompt T3")
        return 3
    do(s, "format", 1.0)
    q.sendkey(s, "y", 0.4)
    q.sendkey(s, "ret", 12.0)
    if not q.wait_for_prompt(s, 60.0):
        print("FATAL: no prompt after format")
        return 3
    got = read_theme(s, "T3_fresh_default")
    check("T3 fresh volume dark default", got == "dark", "got=%r" % got)
    stop(p, s)

    # T6: hive custom (unlabeled) + file purple then dark.
    prepare(DISK)
    p, s = boot(PORT + 5, DISK)
    if not enter_shell(s):
        print("FATAL: no prompt T6 setup")
        return 3
    do(s, "hive set HKLM\\Software\\CatOS\\Terminal\\Theme custom", 0.8)
    do(s, "hive save", 1.0)
    do(s, "echo theme=purple > /etc/cde.conf", 0.6)
    do(s, "echo theme=dark >> /etc/cde.conf", 0.6)
    stop(p, s)
    serial = os.path.join(OUT, "T6_serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    p, s = boot(PORT + 6, DISK,)
    if not enter_shell(s):
        print("FATAL: no prompt T6 read")
        return 3
    got = read_theme(s, "T6_bad_then_good")
    check("T6 invalid theme ignored, dark wins", got == "dark", "got=%r" % got)
    stop(p, s)

    print("\n%d/%d PASS" % (sum(1 for _, ok in results if ok), len(results)))
    print("NOT COVERED: T4 accent L1 (Settings UI), T5 read-only disk")
    return 0 if all(ok for _, ok in results) else 1


if __name__ == "__main__":
    sys.exit(main())
