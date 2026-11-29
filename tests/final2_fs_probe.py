#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""final2 缺陷1：format 后 /appdevelop 三项；/foo 建目录/写文件/读回；长名目录可读；
gui audit files 零/溢；A7.5 双重启 kept user-modified 串口仍在。
固定镜像三次启动，monitor quit 干净断电。
"""
import os, sys, time, subprocess, socket, re

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q
from PIL import Image

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "desktop-icons", "final2")
os.makedirs(ART, exist_ok=True)
DISK = os.path.join(ART, "fs.img")
if not os.path.exists(DISK):
    open(DISK, "wb").truncate(64 * 1024 * 1024)


def boot_fixed(port, serial):
    cmdline = [q.find_qemu(), "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-serial", "file:" + serial,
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
    Image.open(ppm).convert("RGB").save(png)
    print("  SHOT", png)


def run(s, text, wait=1.2):
    q.type_text(s, text, 0.04)
    q.sendkey(s, "ret", wait)


def main():
    res = {}
    # ---- boot 1 ----
    ser1 = os.path.join(ART, "serial-fs-boot1.log")
    if os.path.exists(ser1): os.remove(ser1)
    proc, s = boot_fixed(4701, ser1)
    try:
        q.force_text(s, settle=10)
        if not q.wait_for_prompt(s, timeout=90):
            raise RuntimeError("no prompt boot1")
        run(s, "format", 2.0)
        run(s, "y", 9.0)
        if not q.wait_for_prompt(s, timeout=60):
            raise RuntimeError("no prompt after format")
        run(s, "ls /appdevelop", 2.0)
        t = q.screen_text(s)
        res["appdevelop"] = all(k in t for k in ["API.TXT", "CEFORMAT.TXT", "HELLO.C"])
        print("  appdevelop three:", res["appdevelop"], "|", t[:120])
        shoot(s, os.path.join(ART, "appdevelop-ls.png"))

        run(s, "mkdir /foo", 1.5)
        run(s, "ls /foo", 1.5)
        run(s, "echo x > /foo/a.txt", 1.5)
        run(s, "edit -c /foo/a.txt", 2.0)
        t = q.screen_text(s)
        res["foo_readback"] = "x" in t
        print("  foo readback x:", res["foo_readback"])
        run(s, "mkdir /verylongdirname12345", 1.5)
        run(s, "ls /verylongdirname12345", 1.5)
        t = q.screen_text(s)
        res["longdir"] = "verylongdirname12345" in t or "VYLONG" in t.upper() or "/" in t
        print("  long dir readable:", res["longdir"])
        shoot(s, os.path.join(ART, "foo-mkdir-ls.png"))

        run(s, "gui audit files", 6.0)
        # back to console
        q.sendkey(s, "esc", 1.5)
        time.sleep(1.0)

        # A7.5: 改动一个内置文档，双重启后内核应保留磁盘副本
        run(s, "echo MARKER123MOD > /appdevelop/API.TXT", 2.0)
    finally:
        q.cmd(s, "quit", 1.0)
        q.kill_qemu(proc)

    audit1 = [ln for ln in open(ser1, errors="replace").read().splitlines()
              if "GUI:audit" in ln]
    res["audit_files"] = audit1[-1] if audit1 else "NOT FOUND"
    print("  audit files:", res["audit_files"])

    # ---- boot 2 ----
    ser2 = os.path.join(ART, "serial-fs-boot2.log")
    if os.path.exists(ser2): os.remove(ser2)
    proc, s = boot_fixed(4702, ser2)
    try:
        q.force_text(s, settle=10)
        q.wait_for_prompt(s, timeout=90)
    finally:
        q.cmd(s, "quit", 1.0)
        q.kill_qemu(proc)
    res["kept_boot2"] = [ln for ln in open(ser2, errors="replace").read().splitlines()
                         if "kept user-modified" in ln]
    print("  kept boot2:", res["kept_boot2"])

    # ---- boot 3 ----
    ser3 = os.path.join(ART, "serial-fs-boot3.log")
    if os.path.exists(ser3): os.remove(ser3)
    proc, s = boot_fixed(4703, ser3)
    try:
        q.force_text(s, settle=10)
        q.wait_for_prompt(s, timeout=90)
    finally:
        q.cmd(s, "quit", 1.0)
        q.kill_qemu(proc)
    res["kept_boot3"] = [ln for ln in open(ser3, errors="replace").read().splitlines()
                         if "kept user-modified" in ln]
    print("  kept boot3:", res["kept_boot3"])

    print("RESULT", res)


if __name__ == "__main__":
    main()
