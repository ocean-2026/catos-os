#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v298_tls_chain_probe.py -- v2.98 P0 取证：客态 P-384 验签 + SAN mismatch 真负例。

两项 P0 都卡在同一件事上：内核只信 115 个内置根，宿主拿不到真 CA 私钥，客态
没法构造"受信根 + 主机名不符"。解法是 **测试构建** 注入额外锚点：
    CATOS_TLS_TEST_ROOT=<chain 目录> sh kernel_v25/build.sh iso
即 `-DCATOS_TLS_TEST_ROOT -I<chain 目录>`，`src/tls.c` 把 `tls_test_root_der[]`
当第 116 个可信根参与锚点匹配；发布构建不带该宏。

本探针做三件事：
  A) 正例：`curl https://10.0.2.2:8171/`  P-384 链（ecdsa-with-SHA384）通过，
     串口 `TLS:chain ok anchor=CatOS Test Root P384` + `[curl] OK ... scheme=https`；
  B) SAN 负例：`curl https://10.0.2.2:8172/` 同一受信根签发、SAN=other.example，
     串口 `TLS:cert hostname mismatch host=10.0.2.2`，`[curl] FAIL rc=-9`，
     屏幕 `(60) TLS certificate rejected`，且不渲染页面正文；
  C) webdump 同端点同样拒绝（不误报页面）。

用法（必须先有测试构建的 ISO，见上）：
  sh tools/qemu_window.sh run tls-chain 12 -- python3 tests/v298_tls_chain_probe.py \
      --iso /tmp/catos-v298-testroot.iso --out artifacts/review/v298-tls/guest

前置：python3 tests/tls/gen_test_chain.py --out artifacts/review/v298-tls/chain
"""
import argparse
import os
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver  # noqa: E402

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "tls-chain"
PORT_OK = 8171
PORT_MISMATCH = 8172
MON_PORT = 4893


def serve_tls(port, chain_pem, key_pem, body):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(chain_pem, key_pem)
    raw = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    raw.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    raw.bind(("0.0.0.0", port))
    raw.listen(8)

    def worker(c):
        try:
            c.settimeout(8)
            cc = ctx.wrap_socket(c, server_side=True)
            cc.settimeout(8)
            try:
                cc.recv(4096)
            except Exception:
                pass
            cc.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
                       b"Content-Length: %d\r\nConnection: close\r\n\r\n%s"
                       % (len(body), body))
            cc.close()
        except Exception:
            try:
                c.close()
            except Exception:
                pass

    def loop():
        while True:
            try:
                c, _ = raw.accept()
            except OSError:
                break
            threading.Thread(target=worker, args=(c,), daemon=True).start()

    threading.Thread(target=loop, daemon=True).start()
    return raw


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default="/tmp/catos-v298-testroot.iso")
    ap.add_argument("--chain", default=os.path.join(REPO, "artifacts", "review",
                                                    "v298-tls", "chain"))
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "review",
                                                  "v298-tls", "guest"))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    serial_path = os.path.join(args.out, "serial.txt")
    if os.path.exists(serial_path):
        os.remove(serial_path)

    ch = args.chain
    body_ok = b"<html><body>P384-CHAIN-OK-PAGE</body></html>"
    body_mm = b"<html><body>SAN-MISMATCH-PAGE (must not render)</body></html>"
    serve_tls(PORT_OK, os.path.join(ch, "chain-ok.pem"),
              os.path.join(ch, "ok.key"), body_ok)
    serve_tls(PORT_MISMATCH, os.path.join(ch, "chain-mismatch.pem"),
              os.path.join(ch, "mismatch.key"), body_mm)

    stage = tempfile.mkdtemp(prefix="catos_v298_chain_")
    disk = os.path.join(stage, "disk.img")
    try:
        import v294_https_h34_probe as P
        P.make_disk(disk)
    except Exception as e:
        print("disk:", e)

    def lease():
        try:
            env = dict(os.environ, MAX_WAIT="1800")
            r = subprocess.run(["sh", LEASE_SH, "acquire", OWNER, "12"],
                               capture_output=True, text=True, timeout=1800, env=env)
            return r.returncode == 0
        except subprocess.TimeoutExpired:
            return False

    def release():
        try:
            subprocess.run(["sh", LEASE_SH, "release", OWNER],
                           capture_output=True, text=True, timeout=60)
        except Exception:
            pass

    qemu = qemu_driver.find_qemu(None)
    proc = None
    results = []

    def step(name, ok, note=""):
        results.append((name, bool(ok), note))
        print("%-4s %-46s %s" % ("PASS" if ok else "FAIL", name, str(note)[:150]),
              flush=True)

    def ser():
        try:
            return open(serial_path, "rb").read().decode("utf-8", "replace")
        except OSError:
            return ""

    if not lease():
        print("LEASE: denied")
        return 2
    try:
        proc, sock = qemu_driver.boot(
            qemu, args.iso, MON_PORT,
            extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"],
            disk=disk, serial=serial_path)
        qemu_driver.force_text(sock)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path, timeout=120.0):
            print("FATAL: no shell prompt")
            return 3
        qemu_driver.wait_for_prompt(sock, 90)

        def run(cmd, wait=10.0):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 0.4)
            time.sleep(wait)
            return qemu_driver.screen_text(sock)

        qemu_driver.type_text(sock, "netcfg dhcp")
        qemu_driver.sendkey(sock, "ret", 3.0)
        qemu_driver.screen_text(sock)

        # A) P-384 正例
        url_ok = "https://10.0.2.2:%d/" % PORT_OK
        s = len(ser())
        sc = run("curl -s %s" % url_ok, 16)
        open(os.path.join(args.out, "ok-screen.txt"), "w").write(sc)
        new = ser()[s:]
        open(os.path.join(args.out, "ok-serial.txt"), "w").write(new)
        anchor = [l for l in new.splitlines() if "chain ok anchor=" in l]
        step("A1 P-384 chain anchor ok", any("CatOS Test Root P384" in l for l in anchor),
             anchor[:1])
        ok_line = [l for l in new.splitlines()
                   if "[curl] OK" in l and "scheme=https" in l]
        step("A2 curl OK https (P-384)", bool(ok_line), ok_line[:1])
        step("A3 page body rendered", "P384-CHAIN-OK-PAGE" in sc,
             sc.replace("\n", " ")[:110])

        # B) SAN mismatch 真负例
        url_mm = "https://10.0.2.2:%d/" % PORT_MISMATCH
        s = len(ser())
        sc2 = run("curl -s %s" % url_mm, 12)
        open(os.path.join(args.out, "mismatch-screen.txt"), "w").write(sc2)
        new2 = ser()[s:]
        open(os.path.join(args.out, "mismatch-serial.txt"), "w").write(new2)
        host_mm = [l for l in new2.splitlines() if "hostname mismatch" in l]
        step("B1 serial hostname mismatch", bool(host_mm), host_mm[:1])
        fail_mm = [l for l in new2.splitlines() if "[curl] FAIL" in l and "rc=-9" in l]
        step("B2 curl FAIL rc=-9", bool(fail_mm), fail_mm[:1])
        step("B3 screen (60) rejected", "(60)" in sc2 and "rejected" in sc2,
             sc2.replace("\n", " ")[:110])
        step("B4 body not rendered", "SAN-MISMATCH-PAGE" not in sc2, "")

        # C) webdump 同端点
        s = len(ser())
        sc3 = run("webdump %s" % url_mm, 12)
        open(os.path.join(args.out, "mismatch-webdump-screen.txt"), "w").write(sc3)
        new3 = ser()[s:]
        open(os.path.join(args.out, "mismatch-webdump-serial.txt"), "w").write(new3)
        step("C1 webdump fails (no page)",
             ("fail" in sc3.lower() or "reject" in sc3.lower() or "(60)" in sc3),
             sc3.replace("\n", " ")[:110])
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        try:
            release()
        except Exception:
            pass

    npass = sum(1 for _, ok, _ in results if ok)
    print("== SUMMARY %d/%d PASS ==" % (npass, len(results)))
    for n, ok, _ in results:
        print("%-4s %s" % ("PASS" if ok else "FAIL", n))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
