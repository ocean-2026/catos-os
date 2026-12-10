#!/usr/bin/env python3
"""qemu_bootprobe.py -- boot a CatOS image in QEMU and capture evidence.

Used by the install-line verification; also handy for any "did it boot"
question.  It

  * starts ONE qemu-system-i386 guest (callers must still hold the
    tools/qemu_window.sh slot -- this script does not schedule),
  * waits `--wait` seconds (default 8) for the guest to reach a state,
  * dumps the VGA text buffer (0xB8000, text modes) through the HMP
    monitor, so early BIOS/stage1/stage2 text is readable without OCR,
  * writes a screendump to --shot and the serial log to --serial,
  * always kills exactly the process it started (never by image name).

usage:
  python3 tools/qemu_bootprobe.py --wait 8 --shot /tmp/a.ppm \
      --serial /tmp/a.log -- -drive file=img,format=raw,if=ide
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import time


def hmp(sock, cmd, settle=0.4, idle=1.2):
    sock.sendall((cmd + "\n").encode())
    time.sleep(settle)
    buf = b""
    t = time.time()
    while time.time() - t < idle:
        try:
            d = sock.recv(1 << 18)
            if not d:
                break
            buf += d
        except socket.timeout:
            break
    return buf.decode("utf-8", "replace")


def vga_text(sock):
    out = hmp(sock, "xp /4000xb 0xb8000", 0.6, 2.0)
    vals = []
    for line in out.splitlines():
        m = re.match(r"^[0-9a-f]{6,}:\s+(.*)$", line.strip())
        if not m:
            continue
        vals += [int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", m.group(1))]
    chars = [chr(v) if 32 <= v < 127 else " " for v in vals[0::2]]
    rows = ["".join(chars[i:i + 80]).rstrip() for i in range(0, len(chars), 80)]
    return [r for r in rows if r.strip()]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--wait", type=float, default=8.0)
    ap.add_argument("--shot", default="/tmp/qemu_bootprobe.ppm")
    ap.add_argument("--serial", default="/tmp/qemu_bootprobe.log")
    ap.add_argument("--mon", default="/tmp/qemu_bootprobe.mon")
    ap.add_argument("--mem", default="128")
    ap.add_argument("--dump", action="append", default=[],
                    help="ADDR:LEN hex dump through the monitor")
    ap.add_argument("qemu_args", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    qargs = [x for x in a.qemu_args if x != "--"]
    for p in (a.shot, a.serial, a.mon):
        try:
            os.unlink(p)
        except OSError:
            pass
    proc = subprocess.Popen(
        ["qemu-system-i386", "-m", a.mem] + qargs +
        ["-serial", "file:%s" % a.serial, "-display", "none",
         "-monitor", "unix:%s,server,nowait" % a.mon],
        stdout=subprocess.DEVNULL, stderr=open("/tmp/qemu_bootprobe.err", "wb"))
    try:
        time.sleep(a.wait)
        sock = socket.socket(socket.AF_UNIX)
        for _ in range(60):
            try:
                sock.connect(a.mon)
                break
            except OSError:
                time.sleep(0.25)
        sock.settimeout(3.0)
        rows = vga_text(sock)
        print("=== VGA TEXT ===")
        print("\n".join(rows) if rows else "(empty)")
        hmp(sock, "screendump %s" % a.shot, 0.3, 0.6)
        for d in a.dump:
            addr, ln = d.split(":")
            print("=== MEM %s ===" % addr)
            out = hmp(sock, "xp /%dxb %s" % (int(ln), addr), 0.4, 1.2)
            print("\n".join(l for l in out.splitlines()
                            if re.match(r"^[0-9a-f]{6,}:", l.strip())))
        for i in range(3):
            regs = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "",
                          hmp(sock, "info registers", 0.3, 0.8))
            m = re.search(r"EIP=([0-9a-f]+)", regs)
            print("=== CPU sample %d ===" % i)
            if m:
                print("EIP=0x%s" % m.group(1), "|", " ".join(
                    re.findall(r"E(?:(?:AX|BX|CX|DX|SI|DI|BP|SP))=[0-9a-f]+", regs))[:200])
            time.sleep(1.0)
        print("=== SERIAL ===")
        try:
            data = open(a.serial, "rb").read()
            print(repr(data[:1200]))
        except OSError:
            print("(none)")
    finally:
        proc.kill()
        try:
            proc.wait(5)
        except Exception:
            pass


if __name__ == "__main__":
    main()
