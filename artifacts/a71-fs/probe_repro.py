#!/usr/bin/env python3
"""A7.1 repro: fresh format, inspect /appdevelop, /foo, long-name dir."""
import os, sys, time, shutil, socket, subprocess, struct

REPO = "/home/user/Doubao/chats/38453665424926722/CatOs"
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, kill_qemu, cmd, sendkey, type_text,
                         read_screen, force_text, wait_for_prompt)

ART = os.path.join(REPO, "artifacts/a71-fs")
os.makedirs(ART, exist_ok=True)
ISO = os.path.join(REPO, "kernel_v25/catos.iso")
DISK = "/tmp/catos_a71.img"
SERIAL = os.path.join(ART, "serial-boot1.log")
AUDIT = os.path.join(ART, "repro-screen.txt")
PORT = 4571

fresh = os.environ.get("FRESH", "1") == "1"
if fresh and os.path.exists(DISK):
    os.remove(DISK)
if not os.path.exists(DISK):
    with open(DISK, "wb") as f:
        f.truncate(64 * 1024 * 1024)

if os.path.exists(SERIAL):
    os.remove(SERIAL)

qemu = find_qemu() or "/home/user/bin/qemu-system-i386"
cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
           "-cdrom", ISO, "-boot", "order=d", "-display", "none",
           "-vga", "vmware",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
           "-serial", "file:" + SERIAL,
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
    kill_qemu(proc)
    raise RuntimeError("no monitor")

audit = open(AUDIT, "w")

def dump(title, cmdline_=""):
    txt = read_screen(sock)
    audit.write("\n===== %s  cmd=%s =====\n%s\n" % (title, cmdline_, txt))
    audit.flush()
    print("---- %s ----" % title)
    print(txt)

def shot(name):
    ppm = os.path.join(ART, name + ".ppm")
    png = os.path.join(ART, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 0.5)
    for _ in range(40):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.5)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    except Exception:
        pass
    return png

def step(title, command, wait=1.6):
    type_text(sock, command)
    sendkey(sock, "ret", wait)
    dump(title, command)
    shot(title)

try:
    force_text(sock, settle=10)
    if not wait_for_prompt(sock, 90):
        raise RuntimeError("no prompt")
    dump("00_boot")

    if fresh:
        type_text(sock, "format")
        sendkey(sock, "ret", 1.5)
        sendkey(sock, "y", 0.3)
        sendkey(sock, "ret", 18.0)
        wait_for_prompt(sock, 30)
        dump("01_format")

    step("02_ls_root", "ls /")
    step("03_ls_appdevelop", "ls /appdevelop")
    step("04_mkdir_foo", "mkdir /foo")
    step("05_ls_foo", "ls /foo")
    step("06_write_a", "echo x > /foo/a.txt")
    step("07_read_a", "edit -c /foo/a.txt")
    step("08_mkdir_long", "mkdir /verylongdirectoryname")
    step("09_ls_long", "ls /verylongdirectoryname")
    step("10_ls_bin", "ls /bin")
    step("11_ls_etc", "ls /etc")

    cmd(sock, "quit", 1.0)
    time.sleep(1.0)
finally:
    kill_qemu(proc)
    audit.close()

shutil.copy2(DISK, os.path.join(ART, "disk-boot1.img"))
print("image copied to artifacts/a71-fs/disk-boot1.img")
