#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-2026-12-06-02 run4: unix socket 后端对照，核验假设 C（字节到 QEMU 但宿主没收下）。

QEMU `-serial unix:...,server=on,wait=off`；宿主侧 python 监听接受后持续排空到
run4.socket.log。对比三组数：ser_putc 调用计数 / THRE 丢字节计数 / socket 实收字节。

用法: python3 artifacts/serial-1207/serial1207_socket.py run4
"""
import json
import os
import re
import socket
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q  # noqa: E402

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
PE = os.path.join(ROOT, "kernel_v25", "build", "kernel.pe")
OUT = HERE
PORT = 4619
SOCK = "/tmp/catos-s1207-run4.sock"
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


def main():
    tag = sys.argv[1] if len(sys.argv) > 1 else "run4"
    addrs = {n: resolve(PE, n) for n in SYMS}
    base = addrs["ser_dbg_lsr"]
    socklog = os.path.join(OUT, "%s.socket.log" % tag)
    if os.path.exists(SOCK):
        os.unlink(SOCK)
    if os.path.exists(socklog):
        os.remove(socklog)

    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(SOCK)
    srv.listen(1)
    srv.settimeout(15)

    qemu = q.find_qemu()
    p, mon = q.boot(qemu, ISO, PORT, disk=None,
                    extra_args=["-serial", "unix:%s,server=on,wait=off" % SOCK])

    received = {"n": 0, "buf": bytearray()}
    drain = {"conn": None, "stop": False}

    def acceptor():
        try:
            conn, _ = srv.accept()
            drain["conn"] = conn
            conn.settimeout(0.5)
            while not drain["stop"]:
                try:
                    b = conn.recv(65536)
                except socket.timeout:
                    continue
                if not b:
                    break
                received["n"] += len(b)
                received["buf"] += b
        except Exception as e:
            print("drain error:", e)

    th = threading.Thread(target=acceptor, daemon=True)
    th.start()

    transcript = []

    def log(x):
        print(x)
        transcript.append(x)

    series = []
    try:
        log("== wait prompt ==")
        q.wait_for_prompt(mon, 120.0)
        time.sleep(1.0)

        c0, raw0 = read_counters(mon, base)
        n0 = received["n"]
        log("baseline socket_bytes=%d counters=%s" % (n0, c0))
        log("--- baseline xp ---\n" + raw0.strip())

        log("== type: gui notepad ==")
        q.type_text(mon, "gui notepad", 0.01)
        q.sendkey(mon, "ret", 1.0)
        time.sleep(4.0)

        for i in range(20):
            q.sendkey(mon, "a", 0.05)
            time.sleep(0.45)
            series.append((i + 1, received["n"]))
            log("key#%02d socket_bytes=%d" % (i + 1, received["n"]))

        q.sendkey(mon, "ctrl-s", 0.3)
        time.sleep(1.0)

        c1, raw1 = read_counters(mon, base)
        n1 = received["n"]
        log("post socket_bytes=%d counters=%s" % (n1, c1))
        log("--- post xp ---\n" + raw1.strip())

        q.kill_qemu(p)
        time.sleep(1.5)
        drain["stop"] = True
        n2 = received["n"]
        log("post-kill socket_bytes=%d (pre-kill=%d delta=%d)" % (n2, n1, n2 - n1))

        with open(socklog, "wb") as f:
            f.write(bytes(received["buf"]))
        tail = bytes(received["buf"])[-400:].decode("latin-1", "replace")
        log("--- socket tail ---\n" + tail)
    finally:
        try:
            q.kill_qemu(p)
        except Exception:
            pass
        srv.close()

    summary = {"addr": {k: ("0x%08x" % v) for k, v in addrs.items()},
               "baseline": {"socket": n0, "counters": c0},
               "post": {"socket_prekill": n1, "socket_postkill": n2, "counters": c1},
               "series": series}
    with open(os.path.join(OUT, "%s_summary.json" % tag), "w") as f:
        json.dump(summary, f, indent=2)
    with open(os.path.join(OUT, "%s_transcript.txt" % tag), "w") as f:
        f.write("\n".join(transcript))
    return 0


if __name__ == "__main__":
    sys.exit(main())
