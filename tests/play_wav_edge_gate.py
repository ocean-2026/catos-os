#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""play_wav_edge_gate.py -- v2.86 音频边界门（AC97 重采样 + 截断文件）。

play_wav_gate.py 只覆盖 SB16（设备原生播放请求速率，走不到重采样）。
本门盯的是 v2.86 功能审点名的两条真实缺陷：

  1. **分块容量**：AC97/HDA 是固定 48 kHz 引擎，`snd_convert()` 在设备缓冲
     写满时静默截断（out = cap）。旧代码固定 32 KiB 块，22050 Hz 立体声每块
     丢 ~14%，4 kHz 单声道 32768 B=16384 帧→196608 输出帧被截到 15360，只播
     ~7.8%，却照样打印 PLAY OK。判据：`[play] frames=` 必须等于 `[play] want=`。
  2. **截断/空 data 不得报成功**：data 块声明长度大于文件实际长度时必须是
     `[play] result=FAIL`。

拓扑：`-device AC97,audiodev=snd0` + `-audiodev wav,path=...`，同一 guest 内
顺序播 3 个文件（AC97 是块设备，播完一块才起下一块，无并发）。
"""
import array
import os
import struct
import math
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

from qemu_driver import (boot, cmd, find_qemu, force_text, kill_qemu,  # noqa: E402
                         sendkey, type_text, wait_for_prompt)
import mkdisk  # noqa: E402
import play_wav_gate as pw  # noqa: E402  (make_wav / captured_non_silent)

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
PORT = 4767
GATE = "playedge"


def lease(owner=GATE, minutes=5):
    r = subprocess.run(["sh", LEASE_SH, "acquire", owner, str(minutes)],
                       capture_output=True, text=True, timeout=120)
    return r.returncode == 0


def release(owner=GATE):
    subprocess.run(["sh", LEASE_SH, "release", owner], capture_output=True,
                   text=True, timeout=60)


def wav_pcm16(sec, rate, ch, freq=440.0, amp=20000.0):
    n = int(sec * rate)
    buf = bytearray()
    for i in range(n):
        v = int(amp * math.sin(2.0 * math.pi * freq * i / rate))
        for _ in range(ch):
            buf += struct.pack("<h", v)
    d = bytes(buf)
    return (b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVE" +
            b"fmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * ch * 2,
                                  ch * 2, 16) +
            b"data" + struct.pack("<I", len(d)) + d)


def wav_truncated():
    """data 块声明 40000 B，文件里只放 1000 B（模拟传输中断的 WAV）。"""
    rate, ch = 22050, 2
    body = bytes(1000)
    return (b"RIFF" + struct.pack("<I", 36 + 40000) + b"WAVE" +
            b"fmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * ch * 2,
                                  ch * 2, 16) +
            b"data" + struct.pack("<I", 40000) + body)


def make_disk(path):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"ok 2026-12-16 playedge\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))    # v2.91: 已安装盘现默认直入桌面；门禁夹具放诊断标记 /etc/TEXTBOOT 以停在文本 shell
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)

    files = {
        "ST.WAV":  (pw.make_wav(), 0.6),                 # 22050 stereo
        "M4.WAV":  (wav_pcm16(1.0, 4000, 1), 1.0),       # 4 kHz mono
        "TRUNC.WAV": (wav_truncated(), None),
    }
    for name, (data, _) in files.items():
        c = img.write_file(data)
        img.dir_add(root, name, 0x20, c, len(data))
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    return files


def capture_seconds(path):
    d = open(path, "rb").read()
    i, fmt, at = 12, None, None
    while i + 8 <= len(d):
        cid = d[i:i + 4]
        sz = struct.unpack_from("<I", d, i + 4)[0]
        if cid == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", d, i + 8)
        elif cid == b"data":
            at = i + 8
            break
        i += 8 + sz + (sz & 1)
    if at is None or not fmt:
        return 0.0, 0
    ch, rate = fmt[1], fmt[2]
    frames = (len(d) - at) // (2 * ch)
    return frames / float(rate), frames


def peak_of(path, skip_bytes=0):
    d = open(path, "rb").read()
    at = d.find(b"data")
    if at < 0:
        return 0
    p = d[at + 8 + skip_bytes:]
    p = p[:len(p) - (len(p) % 2)]
    a = array.array("h")
    a.frombytes(p)
    return max((abs(v) for v in a), default=0)


def main():
    outdir = os.path.join(REPO, "artifacts", "play-wav")
    os.makedirs(outdir, exist_ok=True)
    disk = "/tmp/play_edge_disk.img"
    serial = os.path.join(outdir, "serial-edge.log")
    capture = "/tmp/play_edge_cap.wav"
    for p in (disk, serial, capture):
        if os.path.exists(p):
            os.remove(p)
    files = make_disk(disk)
    print("PLAYEDGE: disk ready")
    if not lease():
        print("PLAYEDGE: lease denied -> FAIL")
        return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    try:
        extra = ["-cpu", "qemu32", "-vga", "vmware",
                 "-audiodev", "wav,id=snd0,path=%s" % capture,
                 "-device", "AC97,audiodev=snd0"]
        proc, sock = boot(qemu, os.path.join(REPO, "kernel_v25", "catos.iso"),
                          PORT, disk=disk, serial=serial, extra_args=extra)
        force_text(sock, settle=8.0)
        if not wait_for_prompt(sock, timeout=60):
            print("PLAYEDGE: no shell prompt -> FAIL")
            return 1

        def run(cmdline, want_ok=True, timeout=30.0):
            before = 0
            if os.path.exists(serial):
                txt = open(serial, "rb").read().decode("latin-1", "replace")
                before = txt.count("[play] result=")
            time.sleep(0.3)
            type_text(sock, cmdline)
            sendkey(sock, "ret", 0.5)
            t0 = time.time()
            while time.time() - t0 < timeout:
                time.sleep(0.5)
                if os.path.exists(serial):
                    txt = open(serial, "rb").read().decode("latin-1", "replace")
                    if txt.count("[play] result=") > before:
                        return txt
            return txt if os.path.exists(serial) else ""

        txt = run("play /st.wav")
        txt = run("play /m4.wav")
        txt = run("play /trunc.wav")
        time.sleep(1.5)
        try:
            cmd(sock, "quit", 0.5)
        except Exception:
            pass
        proc = None

        # --- assertions ---------------------------------------------------
        fields = {}
        for line in txt.splitlines():
            if "[play]" not in line:
                continue
            for tok in line.split("[play] ")[1:]:
                tok = tok.strip()
                if "=" in tok:
                    k, v = tok.split("=", 1)
                    fields.setdefault(k.strip(), []).append(v.strip())
        ok_cnt = txt.count("[play] result=OK")
        fail_cnt = txt.count("[play] result=FAIL")
        print("PLAYEDGE: OK=%d FAIL=%d" % (ok_cnt, fail_cnt))
        problems = []
        if ok_cnt < 2:
            problems.append("expected 2 successful plays, saw %d" % ok_cnt)
        if fail_cnt < 1:
            problems.append("truncated WAV must FAIL")
        fr, wn = fields.get("frames", []), fields.get("want", [])
        for a, b in zip(fr, wn):
            if int(a, 16) != int(b, 16):
                problems.append("frames=%s != want=%s (block truncation)" % (a, b))
        dur, frames = capture_seconds(capture)
        want_sec = 0.6 + 1.0
        print("PLAYEDGE: capture %.2fs (%d frames), expect ~%.2fs" %
              (dur, frames, want_sec))
        if dur < want_sec * 0.75:
            problems.append("capture too short: %.2fs < 75%% of %.2fs" %
                            (dur, want_sec))
        pk = peak_of(capture)
        print("PLAYEDGE: capture peak=%d" % pk)
        if pk < 1000:
            problems.append("capture is (near) silent, peak=%d" % pk)
        for p in problems:
            print("PLAYEDGE: " + p)
        if problems:
            print("PLAYEDGE: FAIL")
            return 1
        print("PLAYEDGE: PASS")
        return 0
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:
                pass
        release()
        for p in (disk,):
            if os.path.exists(p):
                os.remove(p)


if __name__ == "__main__":
    sys.exit(main())
