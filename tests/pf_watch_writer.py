#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_watch_writer.py —— 用 QEMU gdbstub 的写监视点抓“谁写坏了
be_vbe24.mouse_cursor（+0x3C）”。

背景：崩溃现场 eip=cr2=0x2612070c、err=0，反汇编显示
`_con_mouse_poll` 里 `call *%eax`，eax 取自 `[0x1892504]+0x3c`
即 `be->mouse_cursor`；`be` = `_be_vbe24`（0x011d0360），
+0x3C = 0x011d039c 被写成像素样值（0x2612070c / 0x2612050c）。

做法：QEMU 加 `-s` 开 :1234 的 RSP，连上后 `Z2` 下 4 字节写监视点，
继续运行并注入 alt-t + 鼠标；命中即 dump 命中 PC / 寄存器 / 栈，
PC 由调用方用 nm 反查符号。

用法：
    python3 tests/pf_watch_writer.py [--seconds 25] [--screen 1280x1024]
"""
import argparse
import os
import socket
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import pf_repro_mouse as R  # noqa: E402
from qemu_driver import boot, cmd, force_text, kill_qemu, sendkey, type_text  # noqa: E402

ADDR = 0x011d039c          # _be_vbe24 + 0x3C
GDB_PORT = 1234


class Rsp:
    def __init__(self, port=GDB_PORT, timeout=30):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=timeout)
        self.s.settimeout(timeout)

    def _pkt(self):
        while True:
            c = self.s.recv(1)
            if not c:
                raise EOFError("rsp closed")
            if c == b"$":
                break
        data = b""
        while True:
            c = self.s.recv(1)
            if not c:
                raise EOFError("rsp closed")
            if c == b"#":
                break
            data += c
        self.s.recv(2)
        self.s.sendall(b"+")
        return data.decode("latin-1")

    def send(self, payload):
        p = payload.encode()
        self.s.sendall(b"$" + p + b"#%02x" % (sum(p) & 0xFF))
        return self._pkt()

    def send_nowait(self, payload):
        p = payload.encode()
        self.s.sendall(b"$" + p + b"#%02x" % (sum(p) & 0xFF))

    def wait_stop(self, timeout):
        """等一个停止包；超时返回 None。"""
        import select
        self.s.settimeout(timeout)
        try:
            return self._pkt()
        except (socket.timeout, TimeoutError):
            return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=R.DEFAULT_ISO)
    ap.add_argument("--seconds", type=float, default=40.0)
    ap.add_argument("--step", type=int, default=24)
    ap.add_argument("--clicks", type=int, default=1)
    ap.add_argument("--screen", default="1280x1024")
    a = ap.parse_args()

    lease = R.QemuLease("pf-watch", 8, 600)
    if not lease.acquire():
        print("WATCH: lease-timeout")
        return 2
    disk = os.path.join("/tmp", "pfwatch_disk.img")
    if os.path.exists(disk):
        os.remove(disk)
    R.make_disk(disk)
    serial = "/tmp/pfwatch_serial.log"
    if os.path.exists(serial):
        os.remove(serial)

    qemu = R.find_qemu("/home/user/bin/qemu-system-i386")
    port = 4755
    proc = None
    try:
        proc, sock = boot(qemu, a.iso, port, disk=disk, serial=serial,
                          extra_args=["-s", "-smp", "1", "-cpu", "qemu32",
                                      "-vga", "vmware"])
        force_text(sock, settle=8.0)
        for _ in range(80):
            txt = R.read_text(serial)
            if "IB:desktop-up" in txt:
                break
            time.sleep(0.5)
        print("WATCH: desktop up, attaching rsp")
        r = Rsp()
        # 连上时客人处于停机态，先排掉挂起的停止包，再下监视点
        print("WATCH: drain ->", r.send("?")[:24])
        z = r.send("Z2,%x,4" % ADDR)
        print("WATCH: Z2 ->", z)
        while not (z.startswith("OK") or z.startswith("E")):
            z = r._pkt()
            print("WATCH: Z2 ->", z)
        r.send_nowait("c")              # 异步继续，随后注入输入
        cmd(sock, "sendkey alt-t 500", 0.9)
        sendkey(sock, "ret", 0.5)
        import random as _rnd
        w, h = (int(x) for x in a.screen.lower().split("x"))
        targets = R.gen_targets("hscan", (w, h), a.step, 8, _rnd.Random(7), 0)
        cmd(sock, "mouse_move -4000 -4000", 0.4)
        cur = (0, 0)
        hit = None
        deadline = time.time() + a.seconds
        for tgt in targets:
            if time.time() > deadline:
                break
            cur = R.move_mouse(sock, cur, tgt, 0.15)
            if a.clicks:
                R.click_mouse(sock)
            hit = r.wait_stop(0.01)
            if hit and hit.startswith("T"):
                break
        if hit is None or not hit.startswith("T"):
            hit = r.wait_stop(6.0)
        if hit is None or not hit.startswith("T"):
            # 客人可能已崩（没人再写该字段）——先看串口有没有 PANIC
            pan = "PANIC" in R.read_text(serial)
            print("RESULT=nohit panic=%s" % pan)
            return 1
        print("WATCH: stop %s" % hit[:24])
        regs = r.send("g")
        vals = [int(regs[i:i + 8], 16) for i in range(0, len(regs), 8)][:9]
        names = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi", "eip"]
        hit = dict(zip(names, vals))
        print("RESULT=HIT pc=0x%08x esp=0x%08x" % (hit["eip"], hit["esp"]))
        print("WATCH: regs " + " ".join("%s=0x%08x" % (k, v)
                                        for k, v in hit.items()))
        mem = r.send("m%x,40" % (hit["esp"] - 0x10,))
        raw = bytes.fromhex(mem)
        base = hit["esp"] - 0x10
        print("WATCH: stack @0x%08x" % base)
        for i in range(0, len(raw), 16):
            print("  %08x  " % (base + i) + " ".join("%02x" % b for b in raw[i:i + 16]))
        return 0
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:  # noqa: BLE001
                pass
        lease.release()


if __name__ == "__main__":
    sys.exit(main())