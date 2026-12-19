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
PORT = 4764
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


def main():
    keep = "--keep" in sys.argv
    outdir = os.path.join(REPO, "artifacts", "net-proof-1214")
    os.makedirs(outdir, exist_ok=True)
    disk = "/tmp/net_proof_disk.img"
    serial = os.path.join(outdir, "serial.log")
    httplog = os.path.join(outdir, "host-http.log")
    for p in (disk, serial, httplog):
        if os.path.exists(p):
            os.remove(p)
    make_disk(disk)

    srv = socketserver.TCPServer(("127.0.0.1", 0), Handler)
    hport = srv.server_address[1]
    th = threading.Thread(target=srv.serve_forever, daemon=True)
    th.start()
    print("NET-GATE: host http server on 127.0.0.1:%d" % hport)

    if not lease():
        print("NET-GATE: lease denied -> FAIL")
        return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    try:
        extra = ["-netdev", "user,id=n0", "-device", "e1000,netdev=n0",
                 "-cpu", "qemu32", "-vga", "vmware"]
        proc, sock = boot(qemu, os.path.join(REPO, "kernel_v25", "catos.iso"),
                          PORT, disk=disk, serial=serial, extra_args=extra)
        force_text(sock, settle=8.0)
        if not wait_for_prompt(sock, timeout=60):
            print("NET-GATE: no shell prompt -> FAIL")
            return 1
        time.sleep(0.5)
        url = "http://10.0.2.2:%d/HELLO.TXT" % hport
        type_text(sock, "curl " + url)
        sendkey(sock, "ret", 0.5)
        deadline = time.time() + 30.0
        txt = ""
        ok = False
        while time.time() < deadline:
            time.sleep(0.5)
            if os.path.exists(serial):
                txt = open(serial, "rb").read().decode("latin-1", "replace")
                if "[curl] OK status=200 bytes=%d" % len(BODY) in txt:
                    ok = True
                    break
                if "[curl] FAIL" in txt:
                    break
        with open(httplog, "w") as f:
            f.writelines(Handler.logs)
        nic_ok = "[net] e1000 up, MAC=" in txt
        joined = "".join(Handler.logs)
        got_req = ("GET /HELLO.TXT HTTP/" in joined) and (' 200' in joined)
        print("NET-GATE: serial-cur-ok=%s nic=%s host-req=%s" % (ok, nic_ok, got_req))
        if not ok:
            for ln in txt.splitlines():
                if "[curl]" in ln or "[net]" in ln:
                    print("  " + ln)
            return 1
        if not (nic_ok and got_req):
            print("NET-GATE: evidence incomplete -> FAIL")
            return 1
        with open(os.path.join(outdir, "GATES.md"), "w") as f:
            f.write("# net-proof 2026-12-16\n\n")
            f.write("- URL: `%s`\n" % url)
            f.write("- NIC: `-netdev user,id=n0 -device e1000,netdev=n0`\n")
            f.write("- serial: `[net] e1000 up, MAC=...`, `[curl] OK status=200 bytes=%d`\n" % len(BODY))
            f.write("- host server log: `%s`\n" % "".join(Handler.logs).strip().replace("\n", " | "))
        try:
            cmd(sock, "quit", 0.5)
        except Exception:
            pass
        proc = None
        print("NET-GATE: PASS")
        return 0
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:
                pass
        release()
        srv.shutdown()
        if not keep and os.path.exists(disk):
            os.remove(disk)


if __name__ == "__main__":
    sys.exit(main())
