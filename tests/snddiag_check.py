#!/usr/bin/env python3
"""snddiag smoke: run `snddiag` on a chosen -device set and dump its lines.

Usage: python3 tests/snddiag_check.py <tag> <qemu-device-args...>
e.g.   python3 tests/snddiag_check.py es1370 -device es1370,audiodev=snd0
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from qemu_driver import boot, cmd, kill_qemu, sendkey, type_text

QEMU = "/home/user/.local/bin/qemu-system-i386"
ISO = os.environ.get("CATOS_ISO",
                     "/home/user/work/catos-audio/kernel_v25/catos.iso")
OUT = "/tmp/snddiag"


def main():
    tag = sys.argv[1]
    devargs = sys.argv[2:]
    os.makedirs(OUT, exist_ok=True)
    wav = os.path.join(OUT, tag + ".wav")
    if os.path.exists(wav):
        os.remove(wav)
    log = os.path.join(OUT, tag + ".log")
    extra = ["-audiodev", "wav,id=snd0,path=%s" % wav] + devargs + [
        "-smp", "1", "-cpu", "qemu32", "-vga", "vmware"]
    proc, s = boot(QEMU, ISO, 4720 + abs(hash(tag)) % 60, extra_args=extra,
                   serial=log)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, "snddiag", 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(1.5)
        cmd(s, "quit", 0.3)
        time.sleep(0.8)
    finally:
        kill_qemu(proc)
    txt = open(log, "rb").read().decode("utf-8", "replace")
    print("== %s ==" % tag)
    for ln in txt.splitlines():
        if "snddiag" in ln or "backend=" in ln or "audio" in ln.lower():
            print(ln)
    r = re.findall(r"\[snddiag\] ncand=([0-9a-f]{8})", txt)
    b = re.findall(r"\[snddiag\] backend=([0-9a-f]{8})", txt)
    print("ncand=%s backend=%s" % (r, b))


if __name__ == "__main__":
    main()
