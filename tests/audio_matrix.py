#!/usr/bin/env python3
"""audio_matrix.py -- per-device tone matrix with QEMU `wav` capture.

What it does
------------
Boots CatOS once per test case with exactly one sound device and a `wav`
audio backend whose output rate is pinned to the device's native rate, so
the captured file is *real* audio: QEMU writes what the emulated card handed
to the mixer, not what a driver claims.

The guest command `sndtest HZ MS RATE FMT CH AMP PAN` generates the tone in
ring0 in the caller's format and calls snd_play_fmt(); the kernel converts
it to whatever the card needs.  That exercises the whole stack:
format conversion, channel map, resampling, DMA programming, IRQ/done.

Every case is then measured by audio_fft.py: dominant frequency, RMS
amplitude, clipping, crosstalk and duration.

usage:
  python3 tests/audio_matrix.py --list
  python3 tests/audio_matrix.py --device sb16 --out /tmp/audio
  python3 tests/audio_matrix.py --device all --quick
  python3 tests/audio_matrix.py --device ac97 --no-qemu   # analyse only
"""
import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import audio_fft  # noqa: E402
from qemu_driver import boot, kill_qemu, sendkey, type_text  # noqa: E402

REPO = os.path.dirname(HERE)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
QEMU = os.environ.get("CATOS_QEMU", "/home/user/.local/bin/qemu-system-i386")
MONITOR_BASE = int(os.environ.get("CATOS_MONPORT", "4520"))

# name -> (qemu args, native rate or None, extra machine args)
# QEMU 6.2's wav backend has NO rate/channel/format knobs: it always writes
# 44100 Hz / 16-bit / stereo and resamples the device voice into that.  So
# the WAV header is 44100 for every device; the *device* rate is proven by
# the tone's pitch and duration instead (a wrong engine rate shifts both).
WAV_RATE = 44100
DEVICES = {
    "sb16":   (["-device", "sb16,iobase=0x220,irq=5,dma=1,dma16=5,audiodev=snd0"],
               WAV_RATE, []),
    "ac97":   (["-device", "AC97,audiodev=snd0"], WAV_RATE, []),
    "es1370": (["-device", "es1370,audiodev=snd0"], WAV_RATE, []),
    "hda":    (["-device", "ich9-intel-hda",
                "-device", "hda-duplex,audiodev=snd0"], WAV_RATE, []),
    "pcspk":  ([], WAV_RATE, ["-machine", "pcspk-audiodev=snd0"]),
    # v2.84 new backends (T-2026-12-08-03): ISA CS4231A (8-bit DMA ch3) and
    # the OPL2 synthesizer.  adlib's voice runs at its own `freq` property
    # (44100) and the wav backend resamples it, so only the pitch is judged.
    "cs4231": (["-device", "cs4231a,iobase=0x534,irq=9,dma=3,audiodev=snd0"],
               WAV_RATE, []),
    "opl2":   (["-device", "adlib,audiodev=snd0"], WAV_RATE, []),
}

# 250 ms blocks fit every PCM backend's staging window now that HDA carries
# three 16 KiB BDL buffers (12288 S16-stereo frames = 256 ms at 48 kHz,
# v2.84 T-2026-12-08-05).  The PC speaker has no PCM engine at all, so its
# amplitude check is skipped and its duration tolerance is wider (10 ms PIT).
RATES = [8000, 11025, 22050, 44100, 48000]
TONES = [("440", 440), ("1k", 1000), ("3k", 3000)]
DEV_PARAMS = {
    "hda":   dict(ms=250),
    "cs4231": dict(dur_tol=0.015),
    "opl2":  dict(dur_tol=0.08, amp=0, rate_expect=None),
    "pcspk": dict(ms=400, amp=0, dur_tol=0.08, rate_expect=None),
    # Lowest sample rate each engine can actually run at.  A tone needs at
    # least ~5 samples per cycle to survive linear interpolation, so cases
    # above 0.2 * that rate are reported as skipped instead of failed.
    "lowrate": {"sb16": 8000, "ac97": 48000, "es1370": 5512, "hda": 48000,
                "pcspk": 22050},
}


def ceiling(dev):
    return DEV_PARAMS["lowrate"].get(dev, 22050)


def worth_testing(dev, case):
    return case["freq"] <= 0.2 * min(case["rate"], ceiling(dev))


def case_list(quick=False):
    cases = []
    rates = [8000, 22050, 48000] if quick else RATES
    tags = TONES if not quick else [TONES[0]]
    for name, hz in tags:
        for rate in rates:
            for ch in (1, 2):
                c = dict(freq=hz, tag=name, ms=250, rate=rate,
                         fmt=1, ch=ch, amp=70, pan=0)
                cases.append(c)
    # stereo separation: left-only and right-only at 44.1k
    for ch, pan, tag in ((2, 1, "L"), (2, 2, "R")):
        cases.append(dict(freq=1000, tag="1k%s" % tag, ms=250, rate=44100,
                          fmt=1, ch=ch, amp=70, pan=pan))
    # 8-bit U8 inputs: the facade must accept them on EVERY backend (SB16
    # plays them natively, the PCI cards get them converted to S16).
    if not quick:
        for rate, ch in ((22050, 1), (44100, 1), (44100, 2), (48000, 2)):
            cases.append(dict(freq=440, tag="440u8", ms=250, rate=rate,
                              fmt=0, ch=ch, amp=70, pan=0))
    return cases


def wav_log(name):
    return "/tmp/catos_%s.log" % name


def run_one(dev, case, outdir, port):
    dp0 = DEV_PARAMS.get(dev, {})
    if "ms" in dp0:
        case = dict(case, ms=dp0["ms"])
    spec = DEVICES[dev]
    devargs, native, machine = spec
    tag = "%s_%s_%dr_%sch_%s" % (dev, case["tag"], case["rate"],
                                 case["ch"], "L" if case["pan"] == 1 else
                                 ("R" if case["pan"] == 2 else "B"))
    wav = os.path.join(outdir, tag + ".wav")
    if os.path.exists(wav):
        os.remove(wav)
    audiodev = "wav,id=snd0,path=%s" % wav
    extra = ["-audiodev", audiodev] + devargs + machine
    proc, s = boot(QEMU, ISO, port, extra_args=extra, serial=wav_log(dev))
    try:
        # 开机等待可经环境变量覆盖：b33 轮空捕获多为音色未进 DMA 前 guest
        # 尚未就绪（2.5s 在负载抖动下偏短）。默认保持 2.5s 既有口径。
        time.sleep(float(os.environ.get("CATOS_BOOT_WAIT", "2.5")))
        sendkey(s, "ret", 0.2)          # dismiss any leftover prompt line
        line = "sndtest %d %d %d %d %d %d %d" % (
            case["freq"], case["ms"], case["rate"], case["fmt"], case["ch"],
            case["amp"], case["pan"])
        type_text(s, line, 0.03)
        sendkey(s, "ret", 0.2)
        time.sleep(case["ms"] / 1000.0 + 1.2)
        # A second tone in left-only/right-only cases is not needed; quit.
        from qemu_driver import cmd
        cmd(s, "quit", 0.3)
        time.sleep(0.8)
    finally:
        kill_qemu(proc)

    dp = DEV_PARAMS.get(dev, {})
    res = audio_fft.analyze(wav, freq=case["freq"],
                            rate_expect=dp.get("rate_expect", native),
                            ch_expect=2, amp_pct=case["amp"] * 100.0 / 127.0,
                            ms=case["ms"], pan=("left" if case["pan"] == 1
                                                else "right" if case["pan"] == 2
                                                else "both"),
                            freq_tol_pct=0.5, amp_tol_pct=15.0,
                            dur_tol=dp.get("dur_tol", 0.012))
    res["case"] = case
    res["device"] = dev
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--device", default="sb16")
    ap.add_argument("--out", default="/tmp/catos_audio")
    ap.add_argument("--iso")
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--no-qemu", action="store_true")
    ap.add_argument("--json")
    a = ap.parse_args()

    if a.iso:
        global ISO
        ISO = os.path.abspath(a.iso)
    if a.list:
        print("devices:", ", ".join(DEVICES))
        for c in case_list(a.quick):
            print(c)
        return 0
    os.makedirs(a.out, exist_ok=True)
    devices = list(DEVICES) if a.device == "all" else [a.device]
    results = []
    port = MONITOR_BASE
    for dev in devices:
        print("== device %s ==" % dev)
        for case in case_list(a.quick):
            if not worth_testing(dev, case):
                results.append({"device": dev, "case": case, "ok": True,
                                "skipped": "tone above 0.2*min(rate,engine)"})
                print("SKIP  %-5s %-28s (tone %dHz vs engine %dHz)"
                      % (dev, "%sHz %dch" % (case["tag"], case["ch"]),
                         case["freq"], min(case["rate"], ceiling(dev))))
                continue
            port += 1
            if port > 4640:
                port = MONITOR_BASE
            if a.no_qemu:
                tag = "%s_%s_%dr_%sch_%s" % (
                    dev, case["tag"], case["rate"], case["ch"],
                    "L" if case["pan"] == 1 else
                    ("R" if case["pan"] == 2 else "B"))
                wav = os.path.join(a.out, tag + ".wav")
                if not os.path.exists(wav):
                    continue
                res = audio_fft.analyze(
                    wav, freq=case["freq"], rate_expect=DEVICES[dev][1],
                    amp_pct=case["amp"] * 100.0 / 127.0, ms=case["ms"],
                    pan=("left" if case["pan"] == 1 else
                         "right" if case["pan"] == 2 else "both"))
                res["case"] = case
                res["device"] = dev
            else:
                try:
                    res = run_one(dev, case, a.out, port)
                except Exception as e:      # keep the matrix going
                    res = {"device": dev, "case": case, "ok": False,
                           "error": "%s: %s" % (type(e).__name__, e)}
            results.append(res)
            print("%-5s %-28s freq=%8.2f err=%+6.3f%% amp=%+6.1f%% xtalk=%s %s"
                  % ("PASS" if res.get("ok") else "FAIL",
                     "%s %sHz %dch" % (dev, case["tag"], case["ch"]),
                     res.get("freq", 0), res.get("freq_err_pct", 0),
                     res.get("amp_err_pct", 0),
                     ("%.1f" % res["crosstalk_db"]) if "crosstalk_db" in res
                     else "-", res.get("error", "")))
    out_json = a.json or os.path.join(a.out, "matrix.json")
    with open(out_json, "w") as fh:
        json.dump(results, fh, indent=1)
    npass = sum(1 for r in results if r.get("ok"))
    print("== %d/%d pass -> %s" % (npass, len(results), out_json))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
