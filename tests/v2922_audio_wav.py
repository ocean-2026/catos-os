#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.2 QEMU 真实音频后端（-audiodev wav）声卡实测。

每个设备各起一次 QEMU（最终交付 ISO，无盘 Live → 桌面 → Esc 回 shell）：
  -audiodev wav,id=snd0,path=<host.wav> -device <es1370|AC97>,audiodev=snd0
guest 内 `sndtest 440 600 44100 1 2 70 0`（440Hz 600ms 44.1k S16 2ch amp70 居中），
宿主回读 <host.wav>：size / 时长 / 采样率 / 峰值 / RMS / 非零样本占比 / 主频，
并与 guest 串口 `[sndtest] frames=… irqs=… busy=…` 交叉核对。

用法: python3 tests/v2922_audio_wav.py [es1370|ac97|all]
"""
import math
import os
import struct
import subprocess
import sys
import time
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v2922")
ISO = os.environ.get("V2922_ISO", os.path.join(REPO, "artifacts", "delivery", "catos-v2.92.2.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2922-audio"
PORT = int(os.environ.get("V2922_AUDIO_PORT", "4740"))
DEVS = {
    "es1370": ["-device", "es1370,audiodev=snd0"],
    "ac97":   ["-device", "AC97,audiodev=snd0"],
}


def lease(action, minutes=10):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def rd(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def wait_serial(path, needle, timeout=60.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in rd(path):
            return True
        time.sleep(0.4)
    return False


def analyze(wav_path, expect_hz=440.0):
    sz = os.path.getsize(wav_path) if os.path.exists(wav_path) else 0
    out = {"size": sz}
    if sz < 44:
        return out
    with wave.open(wav_path, "rb") as w:
        ch, sw, rate, nf = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(nf)
    out.update(ch=ch, sampwidth=sw, rate=rate, nframes=nf,
               dur=round(nf / float(rate), 3) if rate else 0)
    if sw != 2 or not raw:
        return out
    n = len(raw) // 2
    samples = struct.unpack("<%dh" % n, raw[:n * 2])
    peak = max(abs(v) for v in samples) if samples else 0
    rms = math.sqrt(sum(v * v for v in samples) / float(n)) if n else 0.0
    nz = sum(1 for v in samples if v != 0) / float(n) if n else 0.0
    out.update(peak=peak, peak_pct=round(peak * 100.0 / 32767.0, 2),
               rms=round(rms, 1), rms_pct=round(rms * 100.0 / 32767.0, 2),
               nonzero_pct=round(nz * 100.0, 2))
    # 主频：对单声道（取左声道）做向上过零计数
    left = samples[0::ch] if ch else samples
    zc = 0
    for i in range(1, len(left)):
        if left[i - 1] < 0 <= left[i]:
            zc += 1
    seg_dur = len(left) / float(rate) if rate else 0
    if seg_dur > 0:
        out["zc_hz"] = round(zc / seg_dur, 1)
    return out


def run_dev(dev, port):
    print("== device %s ==" % dev)
    wav = os.path.join(ART, "audio-%s.wav" % dev)
    sp = os.path.join(ART, "audio-%s.serial.log" % dev)
    for p in (wav, sp):
        if os.path.exists(p):
            os.remove(p)
    extra = ["-audiodev", "wav,id=snd0,path=%s" % wav] + DEVS[dev]
    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=None, extra_args=extra, serial=sp)
    try:
        ok = wait_serial(sp, "GUI:desktop ready", timeout=70)
        print("   desktop-ready=%s" % ok)
        time.sleep(1.5)
        qd.sendkey(sock, "esc", 1.0)
        pr = qd.wait_for_prompt(sock, timeout=20.0, poll=0.5)
        if not pr:
            qd.force_text(sock, settle=1.0)
            pr = qd.wait_for_prompt(sock, timeout=15.0, poll=0.5)
        print("   shell-prompt=%s" % pr)
        base = len(rd(sp))
        qd.type_text(sock, "sndtest 440 600 44100 1 2 70 0", 0.03)
        qd.sendkey(sock, "ret", 0.3)
        time.sleep(3.5)
        txt = rd(sp)[base:]
        for l in txt.splitlines():
            if "[sndtest]" in l or "SNDTEST" in l or "SND:" in l or "snd:" in l:
                print("   guest| " + l.strip()[:200])
        qd.type_text(sock, "shutdown", 0.03)
        qd.sendkey(sock, "ret", 0.3)
        t0 = time.time()
        rc = None
        while time.time() - t0 < 15.0:
            rc = proc.poll()
            if rc is not None:
                break
            time.sleep(0.3)
        print("   qemu rc=%r" % rc)
    finally:
        qd.kill_qemu(proc)
    st = analyze(wav)
    print("   host wav: %s" % st)
    return st


def main():
    os.makedirs(ART, exist_ok=True)
    which = (sys.argv[1] if len(sys.argv) > 1 else "all").lower()
    lease("acquire", 10)
    try:
        devs = list(DEVS) if which == "all" else [which]
        for i, d in enumerate(devs):
            run_dev(d, PORT + i)
    finally:
        lease("release")


if __name__ == "__main__":
    main()