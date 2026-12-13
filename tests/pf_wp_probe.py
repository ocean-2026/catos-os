#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_wp_probe.py — 临时探针：判定 gdbstub 连上后 vCPU 是否被挂起、c 能否续跑。"""
import json
import os
import re
import socket
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu_driver import boot, find_qemu  # noqa: E402

ISO = "/home/user/work/wt-pf-ctrl/kernel_v25/catos.iso"


def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    try:
        return open(path, errors="ignore").read()
    except OSError:
        return ""


class P:
    def __init__(self, host, port, timeout=10.0):
        self.s = socket.create_connection((host, port), timeout=timeout)
        self.s.settimeout(timeout)

    def _rd(self, timeout=1.0):
        old = self.s.gettimeout(); self.s.settimeout(timeout)
        try:
            while True:
                ch = self.s.recv(1)
                if not ch:
                    raise RuntimeError("closed")
                if ch in (b"+", b"-"):
                    continue
                if ch == b"$":
                    break
            body = b""
            while True:
                b = self.s.recv(1)
                if not b:
                    raise RuntimeError("trunc")
                if b == b"#":
                    self.s.recv(2); break
                body += b
            return body.decode("latin-1", "replace")
        finally:
            self.s.settimeout(old)

    def _send(self, p):
        c = "%02x" % (sum(p.encode()) & 0xff)
        self.s.sendall(("$%s#%s" % (p, c)).encode())

    def pkt(self, p):
        self._send(p); return self._rd()

    def eip(self):
        raw = self.pkt("g")
        try:
            bs = bytes.fromhex(raw)
            w = [int.from_bytes(bs[i:i+4], "little") for i in range(0, len(bs)-3, 4)]
            return w[8] if len(w) > 8 else None
        except ValueError:
            return None

    def close(self):
        try: self.s.close()
        except OSError: pass


def main(argv):
    out = os.path.abspath(argv[1] if len(argv) > 1 else "/tmp/pf-wp-probe")
    os.makedirs(out, exist_ok=True)
    serial = os.path.join(out, "serial.log")
    extra = ["-s", "-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
             "-serial", "file:" + serial]
    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    proc, sock = boot(qemu, ISO, 4720, extra_args=extra)
    res = {"steps": []}
    try:
        dl = time.time() + 25.0
        while time.time() < dl:
            t = read_text(serial)
            if "desktop-up" in t or "PANIC" in t or "eip=2612" in t:
                break
            time.sleep(0.5)
        res["serial_before_connect"] = read_text(serial)[-400:]

        p = P("127.0.0.1", 1234, timeout=8)
        rep = p.pkt("qSupported:xml-target-features+")
        try:
            while True:
                p._rd(0.3)
        except Exception:
            pass
        vcont = p.pkt("vCont?")
        res["steps"].append({"t": "handshake", "reply_head": rep[:60],
                             "vCont?": vcont[:80]})

        # 优先 vCont 全线程续跑；不支持再回退裸 c。
        if "vCont;c" in vcont or "vCont;C" in vcont:
            p._send("vCont;c")
        else:
            p._send("c")
        time.sleep(6.0)
        res["serial_after_cont6"] = read_text(serial)[-500:]
        res["frames_after"] = len(re.findall(r"GUI:frame", read_text(serial)))
        p.close()
    finally:
        subprocess.run(["kill", "-9", str(proc.pid)], capture_output=True)

    with open(os.path.join(out, "probe.json"), "w") as f:
        json.dump(res, f, ensure_ascii=False, indent=2)
    print(json.dumps(res, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
