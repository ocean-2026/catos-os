#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""hw_hwprobe_run.py -- feat/hw-1206 item 3: run `hwprobe` in QEMU and
capture the guest-side machine description into
artifacts/hw-20261206/hwprobe.txt.

Assertions:
  H1 PCI section present and non-empty
  H2 ACPI section: rsdp + fadt present
  H3 E820 section: at least 3 entries, mem_upper_kb sane
  H4 no panic
Exit 0 pass, 1 fail, 2 environment.
"""
import os, re, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import qemu_driver as q

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
OUT = os.path.join(ROOT, "artifacts", "hw-20261206")
os.makedirs(OUT, exist_ok=True)
SERIAL = "/tmp/hwprobe-serial.log"
DEST = os.path.join(OUT, "hwprobe.txt")
DISK = "/tmp/catos_nvmedisk.img"
PORT = 4581

img = bytearray(8 * 1024 * 1024)
img[0:8] = b"CATOSNV1"
img[510] = 0x55; img[511] = 0xAA
open(DISK, "wb").write(img)
if os.path.exists(SERIAL):
    os.remove(SERIAL)

qemu = q.find_qemu()
if not qemu:
    print("SKIP qemu not found"); sys.exit(2)

extra = ["-drive", "file=%s,format=raw,if=none,id=nvmedisk,file.locking=off" % DISK,
         "-device", "nvme,serial=CATOSNVME01,drive=nvmedisk",
         "-device", "piix3-usb-uhci,id=usb0"]
proc, sock = q.boot(qemu, ISO, PORT, extra_args=extra, serial=SERIAL)
ok = True
try:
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
        print("FAIL boot did not reach S9"); ok = False
    if ok:
        time.sleep(4)
        q.type_text(sock, "hwprobe\n", wait=0.10)
        deadline = time.time() + 25
        while time.time() < deadline:
            txt = open(SERIAL, "rb").read().decode("latin-1", "replace")
            if "hwprobe: end" in txt:
                break
            time.sleep(2)
finally:
    q.kill_qemu(proc)

txt = open(SERIAL, "rb").read().decode("latin-1", "replace")
i = txt.find("hwprobe: begin")
j = txt.find("hwprobe: end")
body = txt[i:j + len("hwprobe: end\n")] if i >= 0 and j > i else ""
with open(DEST, "w") as f:
    f.write(body if body else "# hwprobe produced no output\n")

def has(p, s=body): return re.search(p, s) is not None
m = re.search(r"mem_upper_kb=(\d+)", body)
checks = [
    ("H1 pci section",  has(r"hwprobe: pci\s*\n\s*\S+")),
    ("H2 acpi rsdp+fadt", has(r"rsdp=0x[0-9a-f:]+") and has(r"fadt=0x[0-9a-f:]+")),
    ("H3 e820 entries", has(r"entries=(\d+)") and int(re.search(r"entries=(\d+)", body).group(1)) >= 3
                        if re.search(r"entries=(\d+)", body) else False),
    ("H3b mem_upper",   bool(m) and int(m.group(1)) >= 1000),
    ("H4 no panic",     not has(r"PANIC|#PF|BSOD|page fault")),
]
for name, res in checks:
    print("%-4s %s" % ("PASS" if res else "FAIL", name))
    ok = ok and res
print("captured: %s (%d bytes)" % (DEST, len(body)))
print("RESULT: %s" % ("GREEN" if ok else "RED"))
sys.exit(0 if ok else 1)
