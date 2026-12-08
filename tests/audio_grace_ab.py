#!/usr/bin/env python3
"""ES1370 drain-grace A/B (T-2026-12-08-07).

The block ends one PIT tick after the requested duration.  Two explanations
were on the table: (a) the SCOUNT reload can only be observed at 10 ms
granularity, so the tick is measurement resolution, or (b) the grace tick is
real slack that lets the voice tail drain, and removing it truncates the tail.

This script settles it: same cell (44.1 kHz, S16 stereo, 1000 Hz, 250 ms), once
with `es1370gr 1` (default) and once with `es1370gr 0`.  Judgement is not "which
number looks nicer" but "does the last 10 ms of tone energy survive":
  * tail_rms_last10ms / tail_rms_body compared between the two runs
  * block length measured by tone cycles (1000 Hz -> 1 cycle = 1 ms)
"""
import array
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

OUT = "/tmp/audio_ab"
ISO = os.environ.get("CATOS_ISO",
                     "/home/user/work/catos-audio/kernel_v25/catos.iso")
ES_DEV = ["-device", "es1370,audiodev=snd0"]


def fld(lines, tag):
    rx = re.compile(re.escape(tag) + r"([0-9a-fA-F]{8})")
    for l in reversed(lines):
        m = rx.search(l)
        if m:
            return int(m.group(1), 16)
    return None


def load_mono(path):
    rate, ch, bits, x = audio_fft.load(path)
    return [int(row[0] * 32768.0) for row in x], rate


def analyse(path, hz=1000.0):
    mono, rate = load_mono(path)
    first = last = None
    for i, v in enumerate(mono):
        if v > 300 or v < -300:
            if first is None:
                first = i
            last = i
    if first is None:
        return dict(error="silence", frames_file=len(mono))
    cyc = 0
    prev = mono[first]
    for i in range(first + 1, last + 1):
        if prev < 0 <= mono[i]:
            cyc += 1
        prev = mono[i]
    block = cyc / hz
    tail_n = int(rate * 0.010)
    tail = mono[max(first, last - tail_n + 1):last + 1]
    body_end = mono[first:max(first + 1, last - tail_n + 1)]
    def rms(seq):
        if not seq:
            return 0.0
        s = 0.0
        for v in seq:
            s += float(v) * v
        return (s / len(seq)) ** 0.5
    return dict(frames_file=len(mono), rate=rate, cycles=cyc,
                block_s=block, burst_s=(last - first + 1) / float(rate),
                peak=max(abs(v) for v in mono) / 32768.0,
                rms_tail=rms(tail), rms_body=rms(body_end),
                tail_ratio=(rms(tail) / rms(body_end)) if rms(body_end) else 0.0)


def run(commands, wav, serial, port, wait_s):
    for p in (wav, serial):
        if os.path.exists(p):
            os.remove(p)
    extra = ["-audiodev", "wav,id=snd0,path=" + wav] + ES_DEV
    proc, s = boot(M.QEMU, ISO, port, extra_args=extra, serial=serial)
    try:
        time.sleep(2.5)
        sendkey(s, "ret", 0.2)
        for line in commands:
            type_text(s, line, 0.03)
            sendkey(s, "ret", 0.2)
            time.sleep(0.6)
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
    rep = {}
    port = M.MONITOR_BASE + 111
    for rep_i in (1, 2):
      for grace in (1, 0):
        wav = os.path.join(OUT, "es1370_grace%d_r%d.wav" % (grace, rep_i))
        ln = run(["es1370gr %d" % grace, "sndtest 1000 250 44100 1 2 70 0"],
                 wav, "/tmp/ab_%d_%d.log" % (grace, rep_i), port + 1, 2.4)
        got = analyse(wav)
        rec = dict(grace=grace, reported=fld(ln, "[es1370gr] grace="),
                   stoptick=fld(ln, "[sndtest] stoptick="),
                   stopmode=fld(ln, "[sndtest] stopmode="), **got)
        rep["grace%d_r%d" % (grace, rep_i)] = rec
        print("run%d grace=%d rc=%s stoptick=%s stopmode=%s block=%.4fs cycles=%d "
              "tail_rms=%.0f body_rms=%.0f ratio=%.3f peak=%.2f"
              % (rep_i, grace, rec["reported"], rec["stoptick"], rec["stopmode"],
                 rec["block_s"], rec["cycles"], rec["rms_tail"],
                 rec["rms_body"], rec["tail_ratio"], rec["peak"]))
    for grace in (1, 0):
        blocks = [rep["grace%d_r%d" % (grace, i)]["block_s"] for i in (1, 2)]
        tails = [rep["grace%d_r%d" % (grace, i)]["tail_ratio"] for i in (1, 2)]
        print("grace=%d blocks_ms=%s tail_ratio=%s"
              % (grace, [round(b * 1000.0, 1) for b in blocks], tails))
    with open(os.path.join(OUT, "report.json"), "w") as f:
        json.dump(rep, f, indent=1)


if __name__ == "__main__":
    main()
