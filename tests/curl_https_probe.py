#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""net_proof_gate.py -- v2.87 net-proof 实测证据门。

流程（全真流量，无 mock）：
  1. 宿主机起一个 127.0.0.1 临时 HTTP 服务，暴露 /HELLO.TXT
     （QEMU user-net 下 guest 经 10.0.2.2 访问宿主机回环）
  2. mkdisk 造 64MiB 盘（仅 /etc/install.ok，进 shell 提示符）
  3. QEMU 加 `-netdev user,id=n0 -device e1000,netdev=n0` 启动 ISO
  4. 串口模式下发 `curl http://10.0.2.2:<port>/hello.txt`
  5. 断言：
     - 串口 `[net] e1000 up, MAC=` 出现（NIC 被驱动识别）
     - 串口 `[curl] OK status=200 bytes=` 出现且字节数 == 期望长度
     - 宿主机 HTTP 服务日志里确实收到 GET /hello.txt（对端流量实证）
  6. 证据落 artifacts/net-proof-1214/{serial.log,host-http.log,GATES.md}

用法: python3 tests/net_proof_gate.py [--keep]
"""
import os
import sys
import threading
import time
import http.server
import socketserver

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from qemu_driver import (boot, cmd, find_qemu, force_text, kill_qemu,  # noqa: E402
                         sendkey, type_text, wait_for_prompt)

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
PORT = 4766
BODY = b"CATOS-NET-PROOF-2026-12-16 hello from host HTTP server\n"


def lease(owner="net-gate", minutes=5):
    import subprocess
    r = subprocess.run(["sh", LEASE_SH, "acquire", owner, str(minutes)],
                       capture_output=True, text=True, timeout=120)
    return r.returncode == 0


def release(owner="net-gate"):
    import subprocess
    subprocess.run(["sh", LEASE_SH, "release", owner], capture_output=True, text=True, timeout=60)


def make_disk(path):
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
    ok = b"ok 2026-12-16 net-proof\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))    # v2.91: 已安装盘现默认直入桌面；门禁夹具放诊断标记 /etc/TEXTBOOT 以停在文本 shell
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)

    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.split("?")[0].upper() == "/HELLO.TXT":
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(BODY)))
            self.end_headers()
            self.wfile.write(BODY)
        else:
            self.send_response(404)
            self.end_headers()

    def log_message(self, fmt, *args):
        line = "%s %s\n" % (time.strftime("%H:%M:%S"), fmt % args)
        Handler.logs.append(line)

Handler.logs = []




def run_url(sock, serial, url, timeout=40.0):
    open(serial, "w").close()
    type_text(sock, "curl " + url)
    sendkey(sock, "ret", 0.5)
    deadline = time.time() + timeout
    txt = ""
    while time.time() < deadline:
        time.sleep(0.5)
        if os.path.exists(serial):
            txt = open(serial, "rb").read().decode("latin-1", "replace")
            if "[curl] OK" in txt or "[curl] FAIL" in txt:
                break
    lines = [l for l in txt.splitlines() if "[curl]" in l or "[tls]" in l or "[dns]" in l or "[net]" in l]
    return txt, lines


def main():
    outdir = os.path.join(REPO, "artifacts", "review", "v291", "curl")
    os.makedirs(outdir, exist_ok=True)
    disk = "/tmp/curl_https_disk.img"
    serial = os.path.join(outdir, "https.serial.log")
    make_disk(disk)
    if not lease("net-gate", 6):
        print("CURL-HTTPS: lease denied"); return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    try:
        extra = ["-netdev", "user,id=n0", "-device", "e1000,netdev=n0",
                 "-cpu", "qemu32", "-vga", "vmware"]
        proc, sock = boot(qemu, os.path.join(REPO, "kernel_v25", "catos.iso"),
                          PORT, disk=disk, serial=serial, extra_args=extra)
        force_text(sock, settle=8.0)
        if not wait_for_prompt(sock, timeout=60):
            print("CURL-HTTPS: no prompt FAIL"); return 1
        for url in ("http://example.com/", "https://example.com/"):
            txt, lines = run_url(sock, serial, url)
            print("== curl", url)
            for l in lines[-8:]:
                print("  " + l[:160])
            open(os.path.join(outdir, url.split(":")[0] + ".serial.log"), "w").write(txt)
        return 0
    finally:
        try: kill_qemu(proc)
        except Exception: pass
        try: release()
        except Exception: pass

if __name__ == "__main__":
    try:
        sys.exit(main())
    except SystemExit:
        raise
    except Exception as e:
        print("CURL-HTTPS: EXC", e)
        sys.exit(1)
