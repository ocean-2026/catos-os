#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-2026-12-06-02 serial-1207: GUI 接管后 COM1 静音 对照实验。

判定三种可能（对 serial_log.c 内三组计数器做 xp 直读）：
  (A) ser_putc 根本没被调用       -> calls 增量 == 0
  (B) 调用了但 THRE 超时丢字节     -> drop 增量 > 0，txok 增量 ≈ 0，LSR bit5=0
  (C) 字节到了 QEMU 宿主没落盘     -> txok 增量 > 0，宿主文件不增长；kill 后无 flush 跳变

协议：
  1. 起 guest（-serial file:），等 shell prompt。
  2. 基线：宿主文件大小 + 计数器(calls/drop/txok/lsr) + UART 寄存器 + info chardev。
  3. `gui notepad` 进 GUI，等 4s。
  4. 连按 20 次键（每 0.5s 一次），每拍采样串口文件大小，画增长曲线与停止点。
  5. Ctrl+S 触发 NP:save 面包屑（ser_write 路径）。
  6. 二次快照计数器/寄存器/chardev；记录 kill 前宿主大小；kill QEMU；再记大小（排除宿主缓冲假象）。

用法: python3 artifacts/serial-1207/serial1207_probe.py
"""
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
DISK = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
PE = os.path.join(ROOT, "kernel_v25", "build", "kernel.pe")
OUT = HERE
PORT = 4617

# 计数器 BSS 符号（nm build/kernel.pe，-fleading-underscore 带前导 _）
SYMS = ["ser_dbg_lsr", "ser_dbg_txok", "ser_dbg_drop", "ser_dbg_calls"]


def resolve(pe, name):
    out = subprocess.run(["nm", pe], capture_output=True, text=True).stdout
    for ln in out.splitlines():
        p = ln.split()
        if len(p) >= 3 and p[2] == ("_" + name):
            return int(p[0], 16)
    return None


def read_words(sock, addr, n=4):
    out = q.cmd(sock, "xp /%dxw 0x%x" % (n, addr), wait=0.8)
    words = re.findall(r"0x([0-9a-fA-F]{8})", out)
    vals = []
    for w in words[:n]:
        v = int(w, 16)
        if v >= 0x80000000:
            v -= 0x100000000
        vals.append(v)
    return vals, out


def read_counters(sock, addr):
    vals, raw = read_words(sock, addr, 4)
    if len(vals) < 4:
        return None, raw
    return {
        "lsr": vals[0] & 0xFF,
        "txok": vals[1] & 0xFFFFFFFF,
        "drop": vals[2] & 0xFFFFFFFF,
        "calls": vals[3] & 0xFFFFFFFF,
    }, raw


def read_port(sock, port):
    out = q.cmd(sock, "i /b 0x%x" % port, wait=0.4)
    m = re.search(r"0x([0-9a-fA-F]{2})", out)
    return (int(m.group(1), 16) if m else None), out


def host_size(path):
    return os.path.getsize(path) if os.path.exists(path) else -1


def main():
    addrs = {n: resolve(PE, n) for n in SYMS}
    print("== symbol addresses ==")
    for n, a in addrs.items():
        print("  %-14s %s" % (n, ("0x%08x" % a) if a else "NOT FOUND"))
    if any(a is None for a in addrs.values()):
        print("FATAL: counter symbol missing in %s" % PE)
        return 2
    base = addrs["ser_dbg_lsr"]

    tag = sys.argv[1] if len(sys.argv) > 1 else "run2"
    serial = os.path.join(OUT, "%s.serial.log" % tag)
    if os.path.exists(serial):
        os.remove(serial)

    qemu = q.find_qemu()
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 2

    # 不带盘启动：避免陈旧盘镜像里的 /etc/autostart 自动进桌面，停在 shell prompt。
    p, sock = q.boot(qemu, ISO, PORT, disk=None,
                     extra_args=["-serial", "file:%s" % serial])
    transcript = []

    def log(line):
        print(line)
        transcript.append(line)

    try:
        log("== boot wait prompt ==")
        if not q.wait_for_prompt(sock, 120.0):
            log("WARN: no shell prompt; continue with xp counters anyway")

        # ---- baseline snapshot ----
        time.sleep(1.0)
        s0 = host_size(serial)
        c0, raw0 = read_counters(sock, base)
        lsr0, lsr0_raw = read_port(sock, 0x3FD)
        ier0, _ = read_port(sock, 0x3F9)
        lcr0, _ = read_port(sock, 0x3FB)
        ch0 = q.cmd(sock, "info chardev", wait=0.5)
        log("baseline host_bytes=%d counters=%s LSR=0x%02x IER=0x%02x LCR=0x%02x"
            % (s0, c0, lsr0 or 0, ier0 or 0, lcr0 or 0))
        log("--- baseline xp raw ---\n" + raw0.strip())
        log("--- info chardev (baseline) ---\n" + ch0.strip())

        # ---- enter GUI: gui notepad ----
        log("== type: gui notepad ==")
        q.type_text(sock, "gui notepad", 0.01)
        q.sendkey(sock, "ret", 1.0)
        time.sleep(4.0)

        # ---- 20 keys @ 0.5s, sample serial size each tick ----
        series = []
        log("== 20 keys @0.5s, size sampling ==")
        for i in range(20):
            q.sendkey(sock, "a", 0.05)
            time.sleep(0.45)
            sz = host_size(serial)
            series.append((i + 1, sz))
            log("  key#%02d host_bytes=%d" % (i + 1, sz))

        # ---- Ctrl+S -> NP:save breadcrumb ----
        log("== send ctrl-s (NP:save) ==")
        q.sendkey(sock, "ctrl-s", 0.3)
        time.sleep(1.0)

        # ---- post snapshot ----
        s1 = host_size(serial)
        c1, raw1 = read_counters(sock, base)
        lsr1, lsr1_raw = read_port(sock, 0x3FD)
        ier1, _ = read_port(sock, 0x3F9)
        lcr1, _ = read_port(sock, 0x3FB)
        thr1, _ = read_port(sock, 0x3F8)
        ch1 = q.cmd(sock, "info chardev", wait=0.5)
        log("post-GUI pre-kill host_bytes=%d counters=%s LSR=0x%02x IER=0x%02x LCR=0x%02x THR=0x%02x"
            % (s1, c1, lsr1 or 0, ier1 or 0, lcr1 or 0, thr1 or 0))
        log("--- post xp raw ---\n" + raw1.strip())
        log("--- info chardev (post) ---\n" + ch1.strip())

        # ---- kill, then re-measure host size (flush check) ----
        log("== kill qemu ==")
        q.kill_qemu(p)
        time.sleep(1.5)
        s2 = host_size(serial)
        log("post-kill host_bytes=%d (pre-kill=%d, flush_delta=%d)"
            % (s2, s1, s2 - s1))

        # ---- serial tail ----
        if os.path.exists(serial):
            with open(serial, "r", errors="replace") as f:
                content = f.read()
            lines = content.splitlines()
            log("== serial total bytes=%d lines=%d ==" % (len(content), len(lines)))
            log("--- serial head (first 40 lines) ---")
            log("\n".join(lines[:40]))
            log("--- serial tail (last 40 lines) ---")
            log("\n".join(lines[-40:]))
    finally:
        try:
            q.kill_qemu(p)
        except Exception:
            pass

    # ---- machine-readable summary ----
    summary = {
        "addr": {n: ("0x%08x" % a) for n, a in addrs.items()},
        "baseline": {"host": s0, "counters": c0, "LSR": lsr0, "IER": ier0, "LCR": lcr0},
        "post": {"host_prekill": s1, "host_postkill": s2, "counters": c1,
                 "LSR": lsr1, "IER": ier1, "LCR": lcr1, "THR": thr1},
        "size_series": series,
    }
    import json
    with open(os.path.join(OUT, "%s_summary.json" % tag), "w") as f:
        json.dump(summary, f, indent=2)
    with open(os.path.join(OUT, "%s_transcript.txt" % tag), "w") as f:
        f.write("\n".join(transcript))

    # ---- A/B/C verdict from deltas ----
    if c0 and c1:
        dc = c1["calls"] - c0["calls"]
        dd = c1["drop"] - c0["drop"]
        dt = c1["txok"] - c0["txok"]
        dhost = s2 - s0
        log("== deltas: calls=%d drop=%d txok=%d host_bytes=%d" % (dc, dd, dt, dhost))
        if dc == 0:
            verdict = "A: ser_putc 未被调用（GUI 事件路径未走到串口）"
        elif dd > 0 and dt == 0:
            verdict = "B: 调用了但 THRE 超时全部丢字节（UART 状态问题）"
        elif dt > 0 and dhost == 0:
            verdict = "C: 字节到了 QEMU 但宿主未落盘（chardev 缓冲/采样假象）"
        else:
            verdict = "混合/待人工复核: calls=%d drop=%d txok=%d host=%d" % (dc, dd, dt, dhost)
        log("VERDICT: " + verdict)
    return 0


if __name__ == "__main__":
    sys.exit(main())
