#!/usr/bin/env python3
"""06:19 window: the three things after the gate.

1. ES1370 44.1k/48k eight cells with the STOPMODE readback (T-2026-12-08-02).
2. CS4231A: sndtest at 44.1k/22.05k/48k -> format words 0x5B/0x57/0x5C, plus
   a cs4231dbg dump; duration proves the real codec rate.
3. OPL2: sndtest 1 kHz -> facade estimates the fundamental, opl2chk prints the
   F-Number; the captured pitch is compared with the COMPUTED f_out (+-1%).
"""
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import audio_fft
import audio_matrix as M
from qemu_driver import boot, kill_qemu, sendkey, type_text, cmd

OUT = "/tmp/audio_new"
ISO = os.environ.get("CATOS_ISO", "/home/user/work/catos-audio/kernel_v25/catos.iso")
SER = "/tmp/catos_new_%s.log"


def hexlines(path):
    if not os.path.exists(path):
        return []
    with open(path, "rb") as f:
        raw = f.read()
    txt = raw.decode("utf-8", "replace")
    return [l.strip() for l in txt.splitlines() if "[" in l]


def last(tag, lines):
    for l in reversed(lines):
        if tag in l:
            try:
                return int(l.rsplit("=", 1)[1], 16)
            except ValueError:
                pass
    return None


def run_cmd(dev, devargs, machine, command, port, wait_s):
    """Boot the device, type one shell command, capture the serial log."""
    audiodev = "wav,id=snd0,path=%s" % os.path.join(OUT, "_scratch.wav")
    extra = ["-audiodev", audiodev] + devargs + machine
    for p in (os.path.join(OUT, "_scratch.wav"), SER % dev):
        if os.path.exists(p):
            os.remove(p)
    proc, s = boot(M.QEMU, ISO, port, extra_args=extra, serial=SER % dev)
    try:
        import time
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, command, 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(wait_s)
        cmd(s, "quit", 0.3)
        time.sleep(0.6)
    finally:
        kill_qemu(proc)
    return hexlines(SER % dev)


def main():
    os.makedirs(OUT, exist_ok=True)
    port = M.MONITOR_BASE + 40
    report = {"es1370": [], "cs4231": [], "opl2": []}

    # ---- 1. ES1370: 8 cells, fmt/chan/rate, with STOPMODE ----
    for rate in (44100, 48000):
        for fmt in (0, 1):
            for ch in (1, 2):
                case = dict(freq=1000, tag="%d_%d_%d" % (rate, fmt, ch),
                            ms=250, rate=rate, fmt=fmt, ch=ch, amp=70, pan=0)
                r = M.run_one("es1370", case, OUT, port)
                lines = hexlines(M.wav_log("es1370"))
                r["progress"] = last("progress=", lines)
                r["stopmode"] = last("stopmode=", lines)
                r["frames"] = last("frames=", lines)
                report["es1370"].append(dict(
                    rate=rate, fmt=fmt, ch=ch, ok=r.get("ok"),
                    freq=r.get("freq"), freq_err_pct=r.get("freq_err_pct"),
                    active_s=r.get("active_s"), stopmode=r.get("stopmode"),
                    progress=r.get("progress"), frames=r.get("frames"),
                    fails=[c["name"] for c in r.get("checks", []) if not c["ok"]]))
                print("es1370 %d %s %dch -> ok=%s freq=%.2f act=%.3f stop=%s prog=%s/%s %s"
                      % (rate, "u8" if fmt == 0 else "s16", ch, r.get("ok"),
                         r.get("freq", 0), r.get("active_s", 0), r.get("stopmode"),
                         r.get("progress"), r.get("frames"),
                         [c["name"] for c in r.get("checks", []) if not c["ok"]]))

    # ---- 2. CS4231A: dump + three format words ----
    lines = run_cmd("cs4231", ["-device", "cs4231a,iobase=0x534,irq=9,dma=3,audiodev=snd0"],
                    [], "cs4231dbg", port + 1, 4.0)
    report["cs4231"].append(dict(step="dbg",
        base=last("base=", lines), mode_id=last("mode_id=", lines),
        version=last("version=", lines), rc=last("rc=", lines)))
    print("cs4231dbg:", report["cs4231"][-1])

    for rate, fmtword in ((44100, "0x5B"), (22050, "0x57"), (48000, "0x5C")):
        case = dict(freq=1000, tag="cs%d" % rate, ms=250, rate=rate,
                    fmt=1, ch=2, amp=70, pan=0)
        r = M.run_one("cs4231", case, OUT, port + 1)
        lines = hexlines(M.wav_log("cs4231"))
        rec = dict(rate=rate, fmtword=fmtword, ok=r.get("ok"),
                   freq=r.get("freq"), freq_err_pct=r.get("freq_err_pct"),
                   active_s=r.get("active_s"), fmt=last("fmt=", lines),
                   native=last("native=", lines),
                   fails=[c["name"] for c in r.get("checks", []) if not c["ok"]],
                   error=r.get("error"))
        report["cs4231"].append(rec)
        print("cs4231 %d fmtword=%s -> ok=%s freq=%.2f act=%.3f reg_fmt=0x%02x %s"
              % (rate, fmtword, rec["ok"], rec["freq"] or 0, rec["active_s"] or 0,
                 rec["fmt"] or 0, rec["fails"]))

    # ---- 3. OPL2 ----
    lines = run_cmd("opl2", ["-device", "adlib,audiodev=snd0"], [],
                    "opl2chk 1000 250", port + 2, 3.5)
    dbg = dict(present=last("present=", lines), port=last("port=", lines),
               status=last("status=", lines), fnum=last("fnum=", lines),
               block=last("block=", lines), fcalc=last("fcalc=", lines),
               rc=last("rc=", lines))
    report["opl2"].append(dict(step="chk", **dbg))
    print("opl2chk:", dbg)

    case = dict(freq=1000, tag="opl1k", ms=250, rate=22050,
                fmt=1, ch=1, amp=70, pan=0)
    r = M.run_one("opl2", case, OUT, port + 2)
    fcalc = dbg.get("fcalc") or 0
    fmeas = r.get("freq") or 0
    tol = abs(fmeas - fcalc) / fcalc * 100.0 if fcalc and fmeas else 999.0
    rec = dict(freq_meas=fmeas, fcalc=fcalc, err_pct=tol,
               ok=(tol <= 1.0), active_s=r.get("active_s"), error=r.get("error"))
    report["opl2"].append(rec)
    print("opl2 capture: meas=%.2f calc=%s err=%.3f%% active=%.3f"
          % (fmeas, fcalc, tol, r.get("active_s") or 0))

    with open(os.path.join(OUT, "report.json"), "w") as f:
        json.dump(report, f, indent=1)
    print("wrote", os.path.join(OUT, "report.json"))


if __name__ == "__main__":
    main()
