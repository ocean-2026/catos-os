#!/usr/bin/env python3
"""A7.5: builtin doc survives two reboots; fixed image, monitor quit each boot."""
import os, sys, time, shutil, socket, subprocess, re

REPO = "/home/user/Doubao/chats/38453665424926722/CatOs"
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, kill_qemu, cmd, sendkey, type_text,
                         read_screen, force_text, wait_for_prompt)

ART = os.path.join(REPO, "artifacts/a71-fs")
os.makedirs(ART, exist_ok=True)
ISO = os.path.join(REPO, "kernel_v25/catos.iso")
DISK = "/tmp/catos_a75.img"
PORT = 4572
MARK = "A75MARK_USER_PATCH"
EDITED = "/appdevelop/HELLO.C"

def boot(serial_log):
    qemu = find_qemu() or "/home/user/bin/qemu-system-i386"
    if os.path.exists(serial_log): os.remove(serial_log)
    cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-vga", "vmware",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
               "-serial", "file:" + serial_log,
               "-drive", "file=%s,format=raw,if=ide" % DISK]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
    sock = None
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", PORT), timeout=5)
            break
        except OSError:
            time.sleep(1)
    if sock is None:
        kill_qemu(proc); raise RuntimeError("no monitor")
    force_text(sock, settle=10)
    if not wait_for_prompt(sock, 90):
        raise RuntimeError("no prompt")
    return proc, sock

def shot(sock, name):
    ppm = os.path.join(ART, name + ".ppm")
    png = os.path.join(ART, name + ".png")
    if os.path.exists(ppm): os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 0.5)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0: break
        time.sleep(0.5)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    except Exception: pass
    return png

def serial_kept(serial_log):
    if not os.path.isfile(serial_log): return False
    return ("kept user-modified " + EDITED) in open(serial_log, "latin-1").read()

def step(sock, title, command, wait=1.6):
    type_text(sock, command); sendkey(sock, "ret", wait)
    time.sleep(0.4)
    txt = read_screen(sock)
    print("---- %s ----\n%s" % (title, txt))
    shot(sock, title)
    return txt

results = []
def check(name, ok, note=""):
    results.append((name, ok, note))
    print("%s %-38s %s" % ("PASS" if ok else "FAIL", name, note))

# ---- boot 1: fresh format, append marker to the builtin doc ----
if os.path.exists(DISK): os.remove(DISK)
with open(DISK, "wb") as f: f.truncate(64 * 1024 * 1024)

proc, sock = boot(os.path.join(ART, "a75-serial-boot1.log"))
try:
    type_text(sock, "format"); sendkey(sock, "ret", 1.5)
    sendkey(sock, "y", 0.3); sendkey(sock, "ret", 18.0)
    wait_for_prompt(sock, 30)
    step(sock, "a75-b1-lsdocs", "ls /appdevelop")
    step(sock, "a75-b1-patch", "echo " + MARK + " >> " + EDITED)
    t = step(sock, "a75-b1-verify", "edit -c " + EDITED)
    check("boot1 marker in builtin doc", MARK in t)
    step(sock, "a75-b1-mkdirlong", "mkdir /verylongdirectoryname")
    step(sock, "a75-b1-cdlong", "cd /verylongdirectoryname")
    step(sock, "a75-b1-back", "cd /")
    cmd(sock, "quit", 1.0); time.sleep(1.0)
finally:
    kill_qemu(proc)
shutil.copy2(DISK, os.path.join(ART, "disk-a75-after-b1.img"))

# ---- boot 2: same fixed image ----
proc, sock = boot(os.path.join(ART, "a75-serial-boot2.log"))
try:
    boot_txt = read_screen(sock)
    open(os.path.join(ART, "a75-screen-boot2.txt"), "w").write(boot_txt)
    shot(sock, "a75-b2-bootscreen")
    kept2 = serial_kept(os.path.join(ART, "a75-serial-boot2.log"))
    check("boot2 kept-user-modified line on serial", kept2)
    t = step(sock, "a75-b2-read", "edit -c " + EDITED)
    check("boot2 doc keeps user marker", MARK in t)
    step(sock, "a75-b2-ls", "ls /appdevelop")
    cmd(sock, "quit", 1.0); time.sleep(1.0)
finally:
    kill_qemu(proc)
shutil.copy2(DISK, os.path.join(ART, "disk-a75-after-b2.img"))

# ---- boot 3: same image again, still kept ----
proc, sock = boot(os.path.join(ART, "a75-serial-boot3.log"))
try:
    boot_txt = read_screen(sock)
    open(os.path.join(ART, "a75-screen-boot3.txt"), "w").write(boot_txt)
    shot(sock, "a75-b3-bootscreen")
    kept3 = serial_kept(os.path.join(ART, "a75-serial-boot3.log"))
    check("boot3 kept-user-modified line on serial", kept3)
    t = step(sock, "a75-b3-read", "edit -c " + EDITED)
    check("boot3 doc still keeps user marker", MARK in t)
    cmd(sock, "quit", 1.0); time.sleep(1.0)
finally:
    kill_qemu(proc)
shutil.copy2(DISK, os.path.join(ART, "disk-a75-after-b3.img"))

fails = [r for r in results if not r[1]]
print("steps=%d ok=%d fail=%d" % (len(results), len(results) - len(fails), len(fails)))
sys.exit(1 if fails else 0)
