#!/usr/bin/env python3
"""Cross-night window 2 (2026-12-09 00:20-01:30) evidence.

Three questions, in the order the brief asked for them:

  1. CS4231A at 48 kHz (fmtword 0x5C = 92) reported rate_back 47368 (-1.31%)
     against a <=1% criterion.  Two candidate answers: (a) 48 kHz is outside
     the part's base-frequency table, so the right verdict is "unsupported";
     (b) the number is a capture-window artefact.  This script decides with
     measurement: it counts tone cycles inside the burst, so the block
     duration comes from the tone itself instead of an amplitude threshold
     at the burst edges.
  2. HDA 250 ms block (T-2026-12-08-05): three 16 KiB BDL buffers.
  3. ES1370 residual +12 ms: measure the burst at 200/250/500 ms requests.
     A constant offset means the QEMU voice drains its queued period after we
     clear DAC1_EN; a proportional offset would mean our stop rule is late.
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

OUT = "/tmp/audio_w2"
ISO = os.environ.get("CATOS_ISO",
                     "/home/user/work/catos-audio/kernel_v25/catos.iso")
FLOOR = 300          # 0.9% of full scale at amp 70


def fld(lines, tag):
    """ser_hex() emits '<tag>%08x ' with no newline, so read the 8 hex digits
    right after the tag with a regex (never the last '=' on the line)."""
    rx = re.compile(re.escape(tag) + r"([0-9a-fA-F]{8})")
    for l in reversed(lines):
        m = rx.search(l)
        if m:
            return int(m.group(1), 16)
    return None


def load_mono(path):
    """audio_fft.load() patches QEMU's unfinalised RIFF sizes (it fills the
    size fields in only when the voice closes), which plain wave.open() will
    not touch; it also normalises samples to +-1."""
    rate, ch, bits, x = audio_fft.load(path)
    return [int(row[0] * 32768.0) for row in x], rate


def burst(mono):
    first = last = None
    for i, v in enumerate(mono):
        if v > FLOOR or v < -FLOOR:
            if first is None:
                first = i
            last = i
    return first, last


def cycles_in(mono, first, last):
    """Positive-going zero crossings inside the burst == tone periods."""
    n = 0
    prev = mono[first]
    for i in range(first + 1, last + 1):
        v = mono[i]
        if prev < 0 <= v:
            n += 1
        prev = v
    return n


def tone_block(path, hz, frames_req):
    mono, rate = load_mono(path)
    first, last = burst(mono)
    if first is None or last - first < 256:
        return dict(error="no burst", frames_file=len(mono), rate=rate,
                    cycles=0, block_s=0.0, rate_back=0.0, peak=0.0)
    cyc = cycles_in(mono, first, last)
    dur = cyc / float(hz)          # block length measured by the tone itself
    return dict(rate=rate, frames_file=len(mono),
                burst_s=(last - first + 1) / float(rate),
                cycles=cyc, block_s=dur,
                rate_back=(frames_req / dur if dur else 0.0),
                peak=max(abs(v) for v in mono) / 32768.0)


def run(devargs, command, wav, serial, port, wait_s):
    for p in (wav, serial):
        if os.path.exists(p):
            os.remove(p)
    extra = ["-audiodev", "wav,id=snd0,path=" + wav] + devargs
    proc, s = boot(M.QEMU, ISO, port, extra_args=extra, serial=serial)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        type_text(s, command, 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(wait_s)
        cmd(s, "quit", 0.3)
        time.sleep(0.7)
    finally:
        kill_qemu(proc)
    if not os.path.exists(serial):
        return []
    return open(serial, "rb").read().decode("utf-8", "replace").splitlines()


def main():
    os.makedirs(OUT, exist_ok=True)
    rep = {"cs4231": [], "hda": [], "es1370_control": []}
    port = M.MONITOR_BASE + 101
    cs_dev = ["-device", "cs4231a,iobase=0x534,irq=9,dma=3,audiodev=snd0"]
    es_dev = ["-device", "es1370,audiodev=snd0"]

    # ---- 1. CS4231A: three format words, cycle-based block duration ------
    for fw, assume in ((91, 44100), (87, 22050), (92, 48000)):
        wav = os.path.join(OUT, "cs4231_" + str(fw) + ".wav")
        ln = run(cs_dev, "cs4231code " + str(fw) + " 250 1000", wav,
                 "/tmp/w2_cs_" + str(fw) + ".log", port + 1, 3.4)
        frames = fld(ln, "[cs4231code] frames=")
        got = tone_block(wav, 1000.0, frames or 0)
        err = abs(got["rate_back"] - assume) / assume * 100.0
        rec = dict(fmtword_hex="0x%02X" % fw, assume=assume,
                   frames=frames, rate_err_pct=err, ok=err <= 1.0, **got)
        rep["cs4231"].append(rec)
        print("cs4231 0x%02X assume=%5d frames=%s cycles=%d block=%.4fs "
              "rate_back=%.0f (%+.2f%%) ok=%s"
              % (fw, assume, frames, got["cycles"], got["block_s"],
                 got["rate_back"], err, rec["ok"]))

    # ---- 2. HDA 250 ms block --------------------------------------------
    case = dict(freq=1000, tag="hda250", ms=250, rate=48000, fmt=1, ch=2,
                amp=70, pan=0)
    r = M.run_one("hda", case, OUT, port + 2)
    wav = os.path.join(OUT, "hda_hda250_48000r_2ch_B.wav")
    got = tone_block(wav, 1000.0, int(48000 * 0.250))
    ln = [l for l in open(M.wav_log("hda"), "rb").read()
          .decode("utf-8", "replace").splitlines() if "sndtest" in l]
    rec = dict(rc=fld(ln, "[sndtest] rc="), bufsz=fld(ln, "[sndtest] bufsz="),
               ok=bool(r.get("ok")), freq=r.get("freq"),
               freq_err_pct=r.get("freq_err_pct"), active_s=r.get("active_s"),
               fails=[c["name"] for c in r.get("checks", []) if not c["ok"]],
               **got)
    rep["hda"].append(rec)
    print("hda 250ms ok=%s rc=%s bufsz=%s freq=%.2f (%+.3f%%) active=%.3f "
          "block=%.4f cycles=%d peak=%.2f fails=%s"
          % (rec["ok"], rec["rc"], rec["bufsz"], rec["freq"] or 0,
             rec["freq_err_pct"] or 0, rec["active_s"] or 0,
             rec["block_s"], rec["cycles"], rec["peak"], rec["fails"]))

    # ---- 3. ES1370 residual offset: 200 / 250 / 500 ms -------------------
    for ms in (200, 250, 500):
        wav = os.path.join(OUT, "es1370_" + str(ms) + "ms.wav")
        ln = run(es_dev, "sndtest 1000 " + str(ms) + " 44100 1 2 70 0", wav,
                 "/tmp/w2_es_" + str(ms) + ".log", port + 3,
                 ms / 1000.0 + 1.6)
        want = int(44100 * ms / 1000.0)
        got = tone_block(wav, 1000.0, want)
        extra_ms = (got["block_s"] - ms / 1000.0) * 1000.0
        rec = dict(ms=ms, stoptick=fld(ln, "[sndtest] stoptick="),
                   stopmode=fld(ln, "[sndtest] stopmode="),
                   extra_ms=extra_ms, **got)
        rep["es1370_control"].append(rec)
        print("es1370 %3d ms -> block=%.4fs extra=%+.1f ms stoptick=%s "
              "stopmode=%s"
              % (ms, got["block_s"], extra_ms, rec["stoptick"],
                 rec["stopmode"]))

    with open(os.path.join(OUT, "report.json"), "w") as f:
        json.dump(rep, f, indent=1)
    print("report -> " + os.path.join(OUT, "report.json"))


if __name__ == "__main__":
    main()
