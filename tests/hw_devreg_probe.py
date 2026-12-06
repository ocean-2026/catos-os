#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""hw_devreg_probe.py -- feat/hw-1206 item 2: driver registry + `devlist`.

Boot with an NVMe controller attached, type `devlist` at the shell, then
assert on the COM1 mirror (devreg_dump writes the same text to serial):

  D1 header "devlist: 4 drivers, N bound"
  D2 nvme row present with bound=1
  D3 ahci / e1000 / usb-uhci rows present (bound may be 0)
  D4 PCI inventory section non-empty
  D5 no panic

Exit 0 all pass, 1 fail, 2 environment.
"""
import os, re, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import qemu_driver as q

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
OUT = os.path.join(ROOT, "artifacts", "hw-20261206")
os.makedirs(OUT, exist_ok=True)
SERIAL = os.path.join(OUT, "devreg-serial.log")
DISK = "/tmp/catos_nvmedisk.img"
PORT = 4573

img = bytearray(8 * 1024 * 1024)
tag = b"CATOSNVME-LBA0-20261206"
img[0:len(tag)] = tag
img[510] = 0x55; img[511] = 0xAA
open(DISK, "wb").write(img)
if os.path.exists(SERIAL):
    os.remove(SERIAL)

qemu = q.find_qemu()
if not qemu:
    print("SKIP qemu not found"); sys.exit(2)

extra = ["-drive", "file=%s,format=raw,if=none,id=nvmedisk,file.locking=off" % DISK,
         "-device", "nvme,serial=CATOSNVME01,drive=nvmedisk"]
proc, sock = q.boot(qemu, ISO, PORT, extra_args=extra, serial=SERIAL)
ok = True
out = []
try:
    # GUI owns the screen at boot; `devlist` also mirrors to COM1, so drive
    # the shell blind once the serial log shows the prompt stage marker.
    deadline = time.time() + 60
    while time.time() < deadline:
        try:
            st = open(SERIAL, "rb").read().decode("latin-1", "replace")
        except OSError:
            st = ""
        if "S9 shell prompt ready" in st:
            break
        time.sleep(2)
    else:
        print("FAIL boot did not reach S9")
        ok = False
    if ok:
        time.sleep(4)
        q.type_text(sock, "devlist\n", wait=0.10)
        time.sleep(5)
        if "devlist: " not in open(SERIAL, "rb").read().decode("latin-1", "replace"):
            q.type_text(sock, "devlist\n", wait=0.10)
            time.sleep(5)
        txt = open(SERIAL, "rb").read().decode("latin-1", "replace")
        out.append(txt)
        def has(p): return re.search(p, txt) is not None
        checks = [
            ("D1 header",      has(r"devlist: 4 drivers, \d+ bound")),
            ("D2 nvme bound",  has(r"nvme\s+block\s+bound=1")),
            ("D3a ahci row",   has(r"ahci\s+block\s+bound=[01]")),
            ("D3b e1000 row",  has(r"e1000\s+net\s+bound=[01]")),
            ("D3c usb row",    has(r"usb-uhci\s+input\s+bound=[01]")),
            ("D4 pci list",    has(r"PCI:\s*\n\s*\S+")),
            ("D5 no panic",    not has(r"PANIC|#PF|BSOD|page fault")),
        ]
        for name, res in checks:
            print("%-4s %s" % ("PASS" if res else "FAIL", name))
            ok = ok and res
        if not ok:
            idx = txt.find("devlist: ")
            print("--- serial excerpt ---")
            print(txt[max(0, idx - 200): idx + 1500] if idx >= 0 else txt[-1200:])
finally:
    q.kill_qemu(proc)
print("serial log: %s (%d bytes)" % (SERIAL, os.path.getsize(SERIAL) if os.path.exists(SERIAL) else 0))
print("RESULT: %s" % ("GREEN" if ok else "RED"))
sys.exit(0 if ok else 1)
