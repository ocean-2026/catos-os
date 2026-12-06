#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-2026-12-06-02 run3: `gui canvas` 长稳压测，观察串口后期是否停滞。

每 2s 一拍采样：宿主文件大小 + 三组计数器(calls/drop/txok) + LSR 快照；
间歇 sendkey / mouse_move 驱动输入路径。结束后 kill，再量宿主大小（flush 对照）。

用法: python3 artifacts/serial-1207/serial1207_stress.py run3 [seconds]
"""
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q  # noqa: E402

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
PE = os.path.join(ROOT, "kernel_v25", "build", "kernel.pe")
OUT = HERE
PORT = 4618
SYMS = ["ser_dbg_lsr", "ser_dbg_txok", "ser_dbg_drop", "ser_dbg_calls"]


def resolve(pe, name):
    out = subprocess.run(["nm", pe], capture_output=True, text=True).stdout
    for ln in out.splitlines():
        p = ln.split()
        if len(p) >= 3 and p[2] == ("_" + name):
            return int(p[0], 16)
    return None


def read_counters(sock, addr):
    out = q.cmd(sock, "xp /4xw 0x%x" % addr, wait=0.6)
    words = re.findall(r"0x([0-9a-fA-F]{8})", out)
    vals = []
    for w in words[:4]:
        v = int(w, 16)
        if v >= 0x80000000:
            v -= 0x100000000
        vals.append(v)
    if len(vals) < 4:
        return None, out
    return {"lsr": vals[0] & 0xFF, "txok": vals[1] & 0xFFFFFFFF,
            "drop": vals[2] & 0xFFFFFFFF, "calls": vals[3] & 0xFFFFFFFF}, out


def hsize(path):
    return os.path.getsize(path) if os.path.exists(path) else -1


def main():
    tag = sys.argv[1] if len(sys.argv) > 1 else "run3"
    secs = int(sys.argv[2]) if len(sys.argv) > 2 else 150
    addrs = {n: resolve(PE, n) for n in SYMS}
    base = addrs["ser_dbg_lsr"]
    print("== addresses ==", {k: ("0x%08x" % v) for k, v in addrs.items()})

    serial = os.path.join(OUT, "%s.serial.log" % tag)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu()
    p, sock = q.boot(qemu, ISO, PORT, disk=None,
                     extra_args=["-serial", "file:%s" % serial])
    transcript = []

    def log(x):
        print(x)
        transcript.append(x)

    series = []
    try:
        log("== wait prompt ==")
        q.wait_for_prompt(sock, 120.0)
        time.sleep(1.0)

        s0 = hsize(serial)
        c0, raw0 = read_counters(sock, base)
        ch0 = q.cmd(sock, "info chardev", wait=0.5)
        log("baseline host=%s counters=%s" % (s0, c0))
        log("--- baseline xp ---\n" + raw0.strip())
        log("--- chardev ---\n" + ch0.strip())

        log("== type: gui canvas ==")
        q.type_text(sock, "gui canvas", 0.01)
        q.sendkey(sock, "ret", 1.0)
        time.sleep(4.0)

        deadline = time.time() + secs
        i = 0
        while time.time() < deadline:
            i += 1
            if i % 3 == 0:
                q.cmd(sock, "mouse_move %d %d" % (100 + (i * 37) % 600,
                                                  80 + (i * 53) % 500), 0.05)
            if i % 5 == 0:
                q.sendkey(sock, "a", 0.05)
            time.sleep(1.9)
            sz = hsize(serial)
            c, _ = read_counters(sock, base)
            series.append({"t": i * 2, "host": sz, "c": c})
            log("t=%3ds host=%s calls=%s drop=%s txok=%s lsr=%s"
                % (i * 2, sz, c and c["calls"], c and c["drop"],
                   c and c["txok"], c and c["lsr"]))

        s1 = hsize(serial)
        c1, raw1 = read_counters(sock, base)
        ch1 = q.cmd(sock, "info chardev", wait=0.5)
        log("pre-kill host=%s counters=%s" % (s1, c1))
        log("--- post xp ---\n" + raw1.strip())
        log("--- chardev post ---\n" + ch1.strip())

        q.kill_qemu(p)
        time.sleep(1.5)
        s2 = hsize(serial)
        log("post-kill host=%s (pre-kill=%s flush_delta=%s)" % (s2, s1, s2 - s1))

        if os.path.exists(serial):
            with open(serial, "r", errors="replace") as f:
                content = f.read()
            log("== serial bytes=%d lines=%d ==" % (len(content), len(content.splitlines())))
            log("--- tail 30 ---\n" + "\n".join(content.splitlines()[-30:]))
    finally:
        try:
            q.kill_qemu(p)
        except Exception:
            pass

    summary = {"addr": {k: ("0x%08x" % v) for k, v in addrs.items()},
               "baseline": {"host": s0, "counters": c0},
               "post": {"host_prekill": s1, "host_postkill": s2, "counters": c1},
               "series": series}
    with open(os.path.join(OUT, "%s_summary.json" % tag), "w") as f:
        json.dump(summary, f, indent=2)
    with open(os.path.join(OUT, "%s_transcript.txt" % tag), "w") as f:
        f.write("\n".join(transcript))
    return 0


if __name__ == "__main__":
    sys.exit(main())
