#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""play_wav_gate.py -- v2.86 WAV 16-bit PCM 播放闭环门。

做四件事：
  1. 用 mkdisk 造 64 MiB FAT32 盘：/etc/install.ok + /TEST.WAV
     （440 Hz 正弦，16-bit PCM，立体声，22050 Hz，约 0.6 s）
  2. 以 sb16 + `-audiodev wav,path=...` 启动 QEMU（宿主机侧捕获 WAV）
  3. 串口模式下发 `play /test.wav`，要求串口出现 `[play] result=OK`
  4. 宿主机捕获的 WAV 必须非静音（和 snd_regress 同口径）

用法：
    python3 tests/play_wav_gate.py [--keep]
"""
import math
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, cmd, find_qemu, force_text, kill_qemu,  # noqa: E402
                         sendkey, type_text, wait_for_prompt)

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
PORT = 4762


def acquire_lease(owner="play-gate", minutes=6):
    import subprocess
    r = subprocess.run(["sh", LEASE_SH, "acquire", owner, str(minutes)],
                       capture_output=True, text=True, timeout=120)
    return r.returncode == 0


def release_lease(owner="play-gate"):
    import subprocess
    subprocess.run(["sh", LEASE_SH, "release", owner],
                   capture_output=True, text=True, timeout=60)


def make_wav(seconds=0.6, rate=22050, ch=2, freq=440.0):
    """16-bit PCM stereo sine."""
    n = int(seconds * rate)
    frames = bytearray()
    for i in range(n):
        v = int(22000.0 * math.sin(2.0 * math.pi * freq * i / rate))
        for _ in range(ch):
            frames += struct.pack("<h", v)
    data = bytes(frames)
    hdr = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * ch * 2,
                                 ch * 2, 16)
    hdr += b"data" + struct.pack("<I", len(data))
    return hdr + data


def make_disk(path, wav_bytes):
    sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
    import mkdisk  # noqa: E402
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"ok 2026-12-16 play-gate\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))    # v2.91: 已安装盘现默认直入桌面；门禁夹具放诊断标记 /etc/TEXTBOOT 以停在文本 shell
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)

    wclus = img.write_file(wav_bytes)
    img.dir_add(root, "TEST.WAV", 0x20, wclus, len(wav_bytes))
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 verify: %s" % errs[:3])


def captured_non_silent(path):
    if not os.path.isfile(path):
        return False, "no capture file"
    data = open(path, "rb").read()
    if len(data) < 44 or data[:4] != b"RIFF":
        return False, "capture too small (%d)" % len(data)
    i = 12
    data_at = None
    while i + 8 <= len(data):
        cid = data[i:i + 4]
        sz = struct.unpack_from("<I", data, i + 4)[0]
        if cid == b"data":
            data_at = i + 8
            break
        if sz == 0 or i + 8 + sz > len(data):
            break
        i += 8 + sz + (sz & 1)
    if data_at is None:
        return False, "no data chunk"
    payload = data[data_at:]
    if len(payload) < 1024:
        return False, "payload too small (%d)" % len(payload)
    distinct = len(set(payload))
    lo, hi = min(payload), max(payload)
    ok = distinct >= 8 and (hi - lo) >= 16
    return ok, "data=%d distinct=%d range=%d..%d" % (len(payload), distinct, lo, hi)


def main():
    keep = "--keep" in sys.argv
    outdir = os.path.join(REPO, "artifacts", "play-wav")
    os.makedirs(outdir, exist_ok=True)
    disk = "/tmp/play_gate_disk.img"
    capture = os.path.join(outdir, "capture.wav")
    serial = os.path.join(outdir, "serial.log")
    for p in (disk, capture, serial):
        if os.path.exists(p):
            os.remove(p)
    make_disk(disk, make_wav())
    print("PLAY-GATE: disk ready (%d bytes)" % os.path.getsize(disk))
    if not acquire_lease():
        print("PLAY-GATE: lease denied -> FAIL")
        return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    try:
        extra = ["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                 "-audiodev", "wav,id=snd0,path=%s" % capture,
                 "-device", "sb16,iobase=0x220,irq=5,dma=1,dma16=5,audiodev=snd0"]
        proc, sock = boot(qemu, os.path.join(REPO, "kernel_v25", "catos.iso"),
                          PORT, disk=disk, serial=serial, extra_args=extra)
        force_text(sock, settle=8.0)
        if not wait_for_prompt(sock, timeout=60):
            print("PLAY-GATE: no shell prompt -> FAIL")
            return 1
        type_text(sock, "play /test.wav")
        sendkey(sock, "ret", 0.5)
        deadline = time.time() + 25.0
        txt = ""
        ok = False
        while time.time() < deadline:
            time.sleep(0.5)
            if os.path.exists(serial):
                txt = open(serial, "rb").read().decode("latin-1", "replace")
                if "[play] result=OK" in txt:
                    ok = True
                    break
                if "[play] result=FAIL" in txt:
                    break
        if not ok:
            print("PLAY-GATE: serial has no OK")
            print(txt[-600:])
            return 1
        print("PLAY-GATE: serial OK")
        time.sleep(1.5)
        cmd(sock, "quit", 0.5)
        proc = None
        good, note = captured_non_silent(capture)
        print("PLAY-GATE: capture %s (%s)" % ("OK" if good else "SILENT", note))
        if not good:
            return 1
        print("PLAY-GATE: PASS")
        return 0
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:
                pass
        release_lease()
        if not keep and os.path.exists(disk):
            os.remove(disk)


if __name__ == "__main__":
    sys.exit(main())