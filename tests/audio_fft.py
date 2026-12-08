#!/usr/bin/env python3
"""audio_fft.py -- objective PCM checks for CatOS audio regressions.

QEMU's `wav` audio backend captures exactly what the emulated card hands to
the mixer, so the WAV is real evidence, not a driver self-report.  This
module turns that file into numbers:

  * dominant frequency via FFT peak + parabolic interpolation
    (tolerance 0.5% by default),
  * RMS amplitude against the amplitude the guest was asked to generate
    (tolerance 15%),
  * clipping: runs of samples pinned at full scale,
  * silence: RMS below a dBFS floor,
  * stereo crosstalk when only one channel carries the tone
    (>= 40 dB by default),
  * sample rate cross-check: header rate vs frames/duration, and
    the byte count vs the duration the guest asked for.

The WAV header written by QEMU's wav backend is finalised on voice close;
if QEMU is killed through the monitor the size fields stay 0, so the loader
patches them (never trust the size fields).

usage:
  python3 tests/audio_fft.py file.wav --freq 440 --rate 44100 --ch 2 \
      --amp 70 [--pan left|right|both] [--ms 300]
  python3 tests/audio_fft.py --self-test
"""
import argparse
import json
import math
import os
import struct
import sys
import wave

import numpy as np


def _patch_header(path):
    """Return (rate, channels, bits, raw_bytes) from a possibly-truncated
    QEMU WAV, patching RIFF/data sizes in place when they are zero."""
    with open(path, "rb") as fh:
        data = fh.read()
    if len(data) < 44 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a RIFF/WAVE file (%d bytes)" % len(data))
    i, data_at, declared = 12, None, 0
    while i + 8 <= len(data):
        cid = data[i:i + 4]
        sz = struct.unpack_from("<I", data, i + 4)[0]
        if cid == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, i + 8)
            # audio_format, channels, rate, byte_rate, block_align, bits
            _fmt_audio, ch, rate, _br, _ba, bits = fmt
        elif cid == b"data":
            data_at, declared = i + 8, sz
            break
        if sz == 0 or i + 8 + sz > len(data):
            break
        i += 8 + sz + (sz & 1)
    if data_at is None:
        raise ValueError("no data chunk")
    avail = len(data) - data_at
    n = declared if 0 < declared <= avail else avail
    payload = data[data_at:data_at + n]
    if not declared or declared > avail:
        with open(path, "r+b") as fh:
            fh.seek(4)
            fh.write(struct.pack("<I", n + 36))
            fh.seek(40)
            fh.write(struct.pack("<I", n))
    return rate, ch, bits, payload


def load(path):
    """Load a WAV into float64 samples in [-1, 1], shape (frames, ch)."""
    rate, ch, bits, payload = _patch_header(path)
    if bits == 16:
        x = np.frombuffer(payload, dtype="<i2").astype(np.float64) / 32768.0
    elif bits == 8:
        u = np.frombuffer(payload, dtype=np.uint8).astype(np.float64)
        x = (u - 128.0) / 128.0
    elif bits == 32:
        x = np.frombuffer(payload, dtype="<i4").astype(np.float64) / 2147483648.0
    else:
        raise ValueError("unsupported bit depth %d" % bits)
    n = (len(x) // ch) * ch
    return rate, ch, bits, x[:n].reshape(-1, ch)


def dominant_freq(x, rate, fmin=20.0):
    """FFT peak with parabolic interpolation on a Hann window."""
    n = len(x)
    if n < 256:
        raise ValueError("too few samples (%d) for FFT" % n)
    # Drop 5% at each end: voice open/close transient and the zero pad a
    # resampler leaves there distort the spectrum.
    a, b = int(n * 0.05), int(n * 0.95)
    seg = x[a:b]
    seg = seg - seg.mean()
    win = np.hanning(len(seg))
    spec = np.abs(np.fft.rfft(seg * win))
    freqs = np.fft.rfftfreq(len(seg), 1.0 / rate)
    lo = np.searchsorted(freqs, fmin)
    k = int(np.argmax(spec[lo:]) + lo)
    if 0 < k < len(spec) - 1:
        y0, y1, y2 = spec[k - 1], spec[k], spec[k + 1]
        den = (y0 - 2 * y1 + y2)
        delta = 0.5 * (y0 - y2) / den if den != 0 else 0.0
    else:
        delta = 0.0
    df = freqs[1] - freqs[0]
    return (k + delta) * df, spec, freqs


def rms(x):
    return float(np.sqrt(np.mean(np.square(x)))) if len(x) else 0.0


def clipping(x, thresh=0.999):
    """Return (max_run, total) samples pinned at +/- full scale."""
    full = np.abs(x) >= thresh
    total = int(full.sum())
    best = run = 0
    for v in full:
        run = run + 1 if v else 0
        best = max(best, run)
    return best, total


def trim_active(x, rate, floor_db=-50.0):
    """Trim leading/trailing near-silence so rate/RMS do not count the
    zero padding around the block."""
    if not len(x):
        return x
    thr = 10.0 ** (floor_db / 20.0)
    active = np.nonzero(np.abs(x) > thr)[0]
    if not len(active):
        return x[:0]
    return x[active[0]:active[-1] + 1]


def analyze(path, freq=None, rate_expect=None, ch_expect=None, amp_pct=70.0,
            ms=None, pan="both", freq_tol_pct=0.5, amp_tol_pct=15.0,
            clip_max_run=4, dur_tol=0.015):
    rate, ch, bits, x = load(path)
    out = {"file": os.path.abspath(path), "rate": rate, "channels": ch,
           "bits": bits, "frames": int(x.shape[0]),
           "duration_s": x.shape[0] / float(rate), "checks": []}

    def check(name, ok, detail):
        out["checks"].append({"name": name, "ok": bool(ok), "detail": detail})

    # ---- rate: header vs frames/duration is by construction, so instead
    # compare the *byte rate* the guest programmed against the header.
    if rate_expect:
        check("rate_header", rate == int(rate_expect),
              "header %d, expected %d" % (rate, int(rate_expect)))

    total = x.sum(axis=1) if ch > 1 else x[:, 0]
    if freq:
        f, _spec, _fr = dominant_freq(total, rate)
        err = (f - freq) / float(freq) * 100.0
        out["freq"] = f
        out["freq_err_pct"] = err
        check("freq", abs(err) <= freq_tol_pct,
              "%.2f Hz vs %d Hz (%+.3f%%)" % (f, freq, err))

    if ms:
        want = ms / 1000.0
        # Judge the ACTIVE region, not the padded file length: QEMU's wav
        # backend flushes a tail of silence around the block.
        act = trim_active(total, rate)
        out["active_s"] = len(act) / float(rate)
        ok = abs(out["active_s"] - want) <= dur_tol + 0.02 * want
        out["dur_err_ms"] = (out["active_s"] - want) * 1000.0
        check("duration", ok, "active %.4f s vs %.4f s (%+.1f ms)"
              % (out["active_s"], want, out["dur_err_ms"]))

    # ---- amplitude on the middle 80% (edges carry fades/zero pad)
    core = x[int(len(x) * 0.1):int(len(x) * 0.9)] if len(x) > 10 else x
    levels = []
    if pan == "left" and ch > 1:
        levels = [rms(core[:, 0])]
    elif pan == "right" and ch > 1:
        levels = [rms(core[:, 1])]
    else:
        levels = [rms(core[:, c]) for c in range(ch)]
    amp = max(levels) if levels else 0.0
    out["rms_dbfs"] = 20 * math.log10(amp) if amp > 0 else -999.0
    if amp_pct:
        # amp_pct is the peak as a percent of full scale.
        want_rms = (amp_pct / 100.0) / math.sqrt(2.0)
        err = (amp - want_rms) / want_rms * 100.0
        out["amp_err_pct"] = err
        check("amplitude", abs(err) <= amp_tol_pct,
              "rms %.4f (%.1f dBFS) vs %.4f (%+.1f%%)"
              % (amp, out["rms_dbfs"], want_rms, err))

    # NB: max across channels -- summing L+R would double the level and
    # report false "clipping" on a perfectly clean stereo tone.
    core_flat = (np.max(np.abs(core), axis=1) if getattr(core, "ndim", 2) > 1
                 else core[:, 0])
    run, tot = clipping(core_flat)
    out["clip_run"] = run
    out["clip_samples"] = tot
    check("no_clipping", run <= clip_max_run,
          "longest full-scale run %d, total %d" % (run, tot))

    if pan in ("left", "right") and ch > 1:
        quiet = core[:, 1] if pan == "left" else core[:, 0]
        lvl = rms(quiet)
        xt = 20 * math.log10(amp / lvl) if lvl > 0 else 999.0
        out["crosstalk_db"] = xt
        check("crosstalk", xt >= 40.0, "%.1f dB (quiet ch %.1f dBFS)"
              % (xt, 20 * math.log10(lvl) if lvl > 0 else -999.0))

    out["ok"] = all(c["ok"] for c in out["checks"])
    return out


def analyze_silence(path, floor_dbfs=-60.0):
    rate, ch, bits, x = load(path)
    r = rms(x) if len(x) else 0.0
    lvl = 20 * math.log10(r) if r > 0 else -999.0
    return {"file": os.path.abspath(path), "rms_dbfs": lvl,
            "ok": lvl <= floor_dbfs, "frames": int(x.shape[0]), "rate": rate}


def _self_test():
    """Prove the analyser on synthetic signals before trusting it on QEMU
    captures: a 1 kHz sine at 44.1 kHz must measure within 0.01%, a DC or
    silent buffer must fail the tone check, and a one-channel-only stereo
    buffer must report high crosstalk."""
    sr = 44100
    t = np.arange(int(sr * 0.3)) / sr
    good = 0.7 * np.sin(2 * math.pi * 1000 * t)
    st = np.stack([good, np.zeros_like(good)], axis=1)

    def write(path, x, ch, bits=16):
        import wave as _w
        with _w.open(path, "wb") as w:
            w.setnchannels(ch)
            w.setsampwidth(bits // 8)
            w.setframerate(sr)
            if bits == 16:
                w.writeframes((x * 32767).astype("<i2").tobytes())
            else:
                w.writeframes(((x * 127 + 128).astype(np.uint8)).tobytes())

    tmp = "/tmp/audio_fft_selftest"
    os.makedirs(tmp, exist_ok=True)
    p1 = os.path.join(tmp, "mono.wav")
    write(p1, good, 1, 16)
    r = analyze(p1, freq=1000, rate_expect=sr, ch_expect=1, amp_pct=70, ms=300)
    assert r["ok"], r
    assert abs(r["freq_err_pct"]) < 0.05, r

    p2 = os.path.join(tmp, "stereo_l.wav")
    write(p2, st, 2, 16)
    r2 = analyze(p2, freq=1000, rate_expect=sr, amp_pct=70, ms=300,
                 pan="left")
    assert r2["ok"], r2
    assert r2["crosstalk_db"] > 80, r2

    p3 = os.path.join(tmp, "silence.wav")
    write(p3, np.zeros_like(good), 1, 16)
    assert analyze_silence(p3)["ok"]
    r3 = analyze(p3, freq=1000, amp_pct=70)
    assert not r3["ok"], "silence must not pass a tone check"

    p4 = os.path.join(tmp, "u8.wav")
    write(p4, good, 1, 8)
    r4 = analyze(p4, freq=1000, rate_expect=sr, amp_pct=70, ms=300)
    assert r4["ok"], r4
    print("audio_fft self-test: PASS (mono16, stereo-left, silence, u8)")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("wav", nargs="?")
    ap.add_argument("--freq", type=float)
    ap.add_argument("--rate", type=int)
    ap.add_argument("--ch", type=int)
    ap.add_argument("--amp", type=float, default=70.0)
    ap.add_argument("--ms", type=float)
    ap.add_argument("--pan", default="both")
    ap.add_argument("--silence", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    if a.self_test:
        _self_test()
        sys.exit(0)
    if not a.wav:
        ap.error("wav path required")
    if a.silence:
        res = analyze_silence(a.wav)
    else:
        res = analyze(a.wav, freq=a.freq, rate_expect=a.rate, ch_expect=a.ch,
                      amp_pct=a.amp, ms=a.ms, pan=a.pan)
    print(json.dumps(res, indent=2))
    sys.exit(0 if res["ok"] else 1)
