#!/usr/bin/env python3
"""07:09 spot check (window ends 07:20).

Correct serial parsing: ser_hex() appends "<tag>%08x " with NO newline, so
one serial line carries several fields; the value must be read right after
the tag, not after the last '=' on the line.
"""
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import audio_matrix as M
from qemu_driver import boot, kill_qemu, sendkey, type_text, cmd

OUT = "/tmp/audio_new"
ISO = os.environ.get("CATOS_ISO", "/home/user/work/catos-audio/kernel_v25/catos.iso")


def val(lines, tag):
    rx = re.compile(re.escape(tag) + r"([0-9a-fA-F]{8})")
    for l in reversed(lines):
        m = rx.search(l)
        if m:
            return int(m.group(1), 16)
    return None


def lines_of(path):
    if not os.path.exists(path):
        return []
    return open(path, "rb").read().decode("utf-8", "replace").splitlines()


def main():
    os.makedirs(OUT, exist_ok=True)
    port = M.MONITOR_BASE + 60
    res = {}

    for rate, fmt, ch in ((44100, 1, 2), (48000, 1, 2)):
        case = dict(freq=1000, tag="spot%d" % rate, ms=250, rate=rate,
                    fmt=fmt, ch=ch, amp=70, pan=0)
        r = M.run_one("es1370", case, OUT, port)
        ln = lines_of(M.wav_log("es1370"))
        res["es1370_%d" % rate] = dict(
            ok=r.get("ok"), freq=r.get("freq"), active_s=r.get("active_s"),
            stopmode=val(ln, "[sndtest] stopmode="),
            progress=val(ln, "[sndtest] progress="),
            frames=val(ln, "[sndtest] frames="),
            fails=[c["name"] for c in r.get("checks", []) if not c["ok"]])
        print("es1370 %d -> ok=%s act=%.3f stop=%s prog=%s/%s"
              % (rate, r.get("ok"), r.get("active_s") or 0,
                 res["es1370_%d" % rate]["stopmode"],
                 res["es1370_%d" % rate]["progress"],
                 res["es1370_%d" % rate]["frames"]))

    # CS4231A dump
    wav = os.path.join(OUT, "_s.wav")
    serial = "/tmp/catos_spot_cs.log"
    proc, s = boot(M.QEMU, ISO, port + 1,
                   extra_args=["-audiodev", "wav,id=snd0,path=%s" % wav,
                               "-device", "cs4231a,iobase=0x534,irq=9,dma=3,audiodev=snd0"],
                   serial=serial)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, "cs4231dbg", 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(3.5)
        cmd(s, "quit", 0.3)
        time.sleep(0.6)
    finally:
        kill_qemu(proc)
    ln = lines_of(serial)
    res["cs4231_dbg"] = dict(rc=val(ln, "[cs4231dbg] rc="),
                             base=val(ln, "[cs4231dbg] base="),
                             mode_id=val(ln, "[cs4231dbg] mode_id="),
                             version=val(ln, "[cs4231dbg] version="),
                             p0=val(ln, "[cs4231dbg] p0="),
                             p1=val(ln, "[cs4231dbg] p1="))
    print("cs4231dbg ->", res["cs4231_dbg"])

    # OPL2 tone probe
    serial = "/tmp/catos_spot_opl.log"
    proc, s = boot(M.QEMU, ISO, port + 2,
                   extra_args=["-audiodev", "wav,id=snd0,path=%s" % wav,
                               "-device", "adlib,audiodev=snd0"],
                   serial=serial)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, "opl2chk 1000 250", 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(3.5)
        cmd(s, "quit", 0.3)
        time.sleep(0.6)
    finally:
        kill_qemu(proc)
    ln = lines_of(serial)
    res["opl2"] = dict(present=val(ln, "[opl2] present="),
                       port=val(ln, "[opl2] port="),
                       status=val(ln, "[opl2] status="),
                       fnum=val(ln, "[opl2chk] fnum="),
                       block=val(ln, "[opl2chk] block="),
                       fcalc=val(ln, "[opl2chk] fcalc="),
                       rc=val(ln, "[opl2chk] rc="))
    print("opl2 ->", res["opl2"])

    with open(os.path.join(OUT, "spot.json"), "w") as f:
        json.dump(res, f, indent=1)


if __name__ == "__main__":
    main()
