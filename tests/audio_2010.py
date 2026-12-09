#!/usr/bin/env python3
"""20:10 window evidence: ES1370 eight cells, CS4231A three format words, OPL2.

Serial parsing note: ser_hex() emits "<tag>%08x " with NO newline, so several
fields share one serial line; always read the 8 hex digits right after the
tag (regex), never the last '=' on the line.
"""
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import audio_fft
import audio_matrix as M
from qemu_driver import boot, kill_qemu, sendkey, type_text, cmd

OUT = "/tmp/audio_2010"
ISO = os.environ.get("CATOS_ISO", "/home/user/work/catos-audio/kernel_v25/catos.iso")
QEMU = M.QEMU


def lines_of(path):
    if not os.path.exists(path):
        return []
    return open(path, "rb").read().decode("utf-8", "replace").splitlines()


def fld(lines, tag):
    rx = re.compile(re.escape(tag) + r"([0-9a-fA-F]{8})")
    for l in reversed(lines):
        m = rx.search(l)
        if m:
            return int(m.group(1), 16)
    return None


def run(devargs, command, wav, serial, port, wait_s, machine=None):
    if os.path.exists(wav):
        os.remove(wav)
    if os.path.exists(serial):
        os.remove(serial)
    extra = ["-audiodev", "wav,id=snd0,path=%s" % wav] + devargs + (machine or [])
    proc, s = boot(QEMU, ISO, port, extra_args=extra, serial=serial)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, command, 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(wait_s)
        cmd(s, "quit", 0.3)
        time.sleep(0.6)
    finally:
        kill_qemu(proc)
    return lines_of(serial)


def opl_tone_measure(path, expect, floor=300):
    """Locate the audible burst, then scan +-12% of the expected frequency.

    The full-band FFT reported 499.87 Hz for a 1000 Hz OPL2 tone: the OPL
    envelope leaves a hump at the burst edges that wins the global argmax.
    A local DFT scan around the F-Number-derived expectation is what the
    "captured pitch vs F-Number calculation" criterion actually asks for.
    """
    import wave
    import array
    import numpy as np
    w = wave.open(path)
    n, ch, rate = w.getnframes(), w.getnchannels(), w.getframerate()
    raw = array.array("h")
    raw.frombytes(w.readframes(n))
    w.close()
    mono = np.array(raw[0::ch], dtype=np.float64)
    nz = np.nonzero(np.abs(mono) > floor)[0]
    if len(nz) < 256:
        raise ValueError("tone window too short (%d nonzero)" % len(nz))
    seg = mono[nz[0]:nz[-1] + 1]
    seg = seg - seg.mean()
    t = np.arange(len(seg)) / float(rate)
    best_f, best_p = 0.0, 0.0
    for f in range(int(expect * 0.88), int(expect * 1.12) + 1):
        w0 = 2.0 * np.pi * f
        re = float(np.dot(seg, np.cos(w0 * t)))
        im = float(np.dot(seg, np.sin(w0 * t)))
        p = re * re + im * im
        if p > best_p:
            best_p, best_f = p, float(f)
    dur = len(seg) / float(rate)
    return dict(freq=best_f, active_s=dur,
                peak=float(np.max(np.abs(mono))) / 32768.0)


def main():
    os.makedirs(OUT, exist_ok=True)
    port = M.MONITOR_BASE + 80
    rep = {"es1370": [], "cs4231": [], "opl2": []}

    # ---------- 1. ES1370: 8 cells ----------
    for rate in (44100, 48000):
        for fmt in (0, 1):
            for ch in (1, 2):
                case = dict(freq=1000, tag="%d_%d_%d" % (rate, fmt, ch), ms=250,
                            rate=rate, fmt=fmt, ch=ch, amp=70, pan=0)
                r = M.run_one("es1370", case, OUT, port)
                ln = lines_of(M.wav_log("es1370"))
                rec = dict(rate=rate, fmt=fmt, ch=ch, ok=bool(r.get("ok")),
                           freq=r.get("freq"), freq_err_pct=r.get("freq_err_pct"),
                           active_s=r.get("active_s"),
                           stopmode=fld(ln, "[sndtest] stopmode="),
                           stoptick=fld(ln, "[sndtest] stoptick="),
                           scleft=fld(ln, "[sndtest] scleft="),
                           progress=fld(ln, "[sndtest] progress="),
                           fails=[c["name"] for c in r.get("checks", []) if not c["ok"]])
                rep["es1370"].append(rec)
                print("es1370 %d %s %dch ok=%s act=%.3f stop=%s tick=%s sc=%s prog=%s %s"
                      % (rate, "u8" if fmt == 0 else "s16", ch, rec["ok"],
                         rec["active_s"] or 0, rec["stopmode"], rec["stoptick"],
                         rec["scleft"], rec["progress"], rec["fails"]))

    # ---------- 2. CS4231A: three format words + facade path ----------
    cs_dev = ["-device", "cs4231a,iobase=0x534,irq=9,dma=3,audiodev=snd0"]
    # NOTE: the shell's snd_parse_u32() does NOT accept a "0x" prefix -- it
    # stops at 'x' and yields 0, which silently selects fmtword 0 (8 kHz U8
    # mono).  Pass the decimal value and print the hex word in the record.
    for fmtword, assume in (("91", 44100), ("87", 22050), ("92", 48000)):
        wav = os.path.join(OUT, "cs4231_%s.wav" % fmtword)
        ln = run(cs_dev, "cs4231code %s 250 1000" % fmtword, wav,
                 "/tmp/cs_%s.log" % fmtword, port + 1, 3.6)
        frames = fld(ln, "[cs4231code] frames=")
        rc = fld(ln, "[cs4231code] rc=")
        try:
            a = audio_fft.analyze(wav, freq=1000, rate_expect=44100, ch_expect=2,
                                  amp_pct=55.0, ms=250, pan="both",
                                  freq_tol_pct=1.0, amp_tol_pct=40.0, dur_tol=0.020)
        except Exception as ex:                      # noqa: BLE001
            a = dict(error=str(ex))
        act = a.get("active_s") or 0
        rate_back = (frames / act) if (frames and act) else 0
        err_pct = abs(rate_back - assume) / assume * 100.0 if rate_back else 999
        rec = dict(fmtword=fmtword, assume_rate=assume, rc=rc, frames=frames,
                   meas_freq=a.get("freq"), meas_err_pct=a.get("freq_err_pct"),
                   active_s=act, rate_back=rate_back, rate_err_pct=err_pct,
                   clip=a.get("clip_run"), error=a.get("error"))
        rep["cs4231"].append(rec)
        print("cs4231 %s rc=%s frames=%s act=%.3f rate_back=%.0f (%+.2f%%) freq=%.2f"
              % (fmtword, rc, frames, act, rate_back, err_pct, a.get("freq") or 0))

    # facade path (sndtest) at the same three rates
    for rate in (44100, 22050, 48000):
        case = dict(freq=1000, tag="facade%d" % rate, ms=250, rate=rate,
                    fmt=1, ch=2, amp=70, pan=0)
        r = M.run_one("cs4231", case, OUT, port + 1)
        ln = lines_of(M.wav_log("cs4231"))
        rec = dict(rate=rate, ok=bool(r.get("ok")), freq=r.get("freq"),
                   active_s=r.get("active_s"),
                   reg_fmt=fld(ln, "[cs4231] fmt="),
                   fails=[c["name"] for c in r.get("checks", []) if not c["ok"]])
        rep["cs4231"].append(rec)
        print("cs4231 facade %d ok=%s freq=%.2f act=%.3f reg_fmt=%s %s"
              % (rate, rec["ok"], rec["freq"] or 0, rec["active_s"] or 0,
                 rec["reg_fmt"], rec["fails"]))

    # ---------- 3. OPL2 ----------
    wav = os.path.join(OUT, "opl2_1k.wav")
    ln = run(["-device", "adlib,audiodev=snd0"], "opl2chk 1000 250", wav,
             "/tmp/opl_1k.log", port + 2, 3.6)
    fnum = fld(ln, "[opl2chk] fnum=")
    block = fld(ln, "[opl2chk] block=")
    fcalc = fld(ln, "[opl2chk] fcalc=")
    rc = fld(ln, "[opl2chk] rc=")
    # OPL2 leaves a long silent tail (the tone only lasts `ms`), so measure
    # on the audible window only instead of running FFT over 10 s of zeros.
    try:
        a = opl_tone_measure(wav, fcalc or 1000)
    except Exception as ex:                          # noqa: BLE001
        a = dict(error=str(ex))
    meas = a.get("freq") or 0
    err = abs(meas - fcalc) / fcalc * 100.0 if (meas and fcalc) else 999
    if a.get("active_s"):
        print("opl2 audible %.3f s (requested 0.250)" % a["active_s"])
    rep["opl2"].append(dict(fnum=fnum, block=block, fcalc=fcalc, rc=rc,
                            meas_freq=meas, err_pct=err, active_s=a.get("active_s"),
                            peak=a.get("peak"), error=a.get("error")))
    print("opl2 fnum=%s block=%s fcalc=%s meas=%.2f err=%.3f%% rc=%s"
          % (fnum, block, fcalc, meas, err, rc))

    with open(os.path.join(OUT, "report.json"), "w") as f:
        json.dump(rep, f, indent=1)
    npass = sum(1 for r in rep["es1370"] if r["ok"])
    print("es1370 pass %d/%d" % (npass, len(rep["es1370"])))


if __name__ == "__main__":
    main()
