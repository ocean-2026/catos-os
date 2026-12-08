#!/usr/bin/env python3
"""ES1370 single-block cap probe (2026-12-09).

DAC1_SCOUNT is a 16-bit BYTE counter, so one armed block covers at most
65536 B = 16384 S16-stereo frames = 371 ms @44.1k.  Requests longer than
that must be refused (rc != 0), never silently truncated.

Runs `sndtest 1000 <ms> 44100 1 2 70 0` at 250 ms (control, must still
play) and 500 ms (must be refused with a non-zero rc and no burst).
"""
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import audio_matrix as M
from qemu_driver import boot, cmd, kill_qemu, sendkey, type_text

ISO = os.environ.get("CATOS_ISO",
                     "/home/user/work/catos-audio/kernel_v25/catos.iso")
QEMU = "/home/user/.local/bin/qemu-system-i386"
OUT = "/tmp/es_cap"
PORT = 4710


def run(ms, port):
    devargs, native, machine = M.DEVICES["es1370"]
    wav = os.path.join(OUT, "es1370_cap_%dms.wav" % ms)
    if os.path.exists(wav):
        os.remove(wav)
    log = "/tmp/es_cap_%d.log" % ms
    extra = ["-audiodev", "wav,id=snd0,path=%s" % wav] + devargs + machine
    proc, s = boot(QEMU, ISO, port, extra_args=extra, serial=log)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, "sndtest 1000 %d 44100 1 2 70 0" % ms, 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(ms / 1000.0 + 1.4)
        cmd(s, "quit", 0.3)
        time.sleep(0.8)
    finally:
        kill_qemu(proc)
    txt = open(log, "rb").read().decode("utf-8", "replace")
    rc = re.findall(r"rc=(-?\d+)", txt)
    size = os.path.getsize(wav) if os.path.exists(wav) else 0
    return dict(ms=ms, log=log, wav=wav, wav_bytes=size,
                rc=[int(x) for x in rc], tail=txt[-600:])


def main():
    os.makedirs(OUT, exist_ok=True)
    rep = {}
    for i, ms in enumerate((250, 500)):
        r = run(ms, PORT + i)
        rep[str(ms)] = r
        print("ms=%d rc=%s wav_bytes=%d" % (ms, r["rc"], r["wav_bytes"]))
        print(r["tail"])
    with open(os.path.join(OUT, "report.json"), "w") as f:
        json.dump(rep, f, indent=1)


if __name__ == "__main__":
    main()
