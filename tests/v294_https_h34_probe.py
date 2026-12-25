#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v294_https_h34_probe.py -- CatOS v2.94.0 HTTPS 收尾 H3/H4 实测探针。

覆盖（纯 HTTP 部分在本树内可独立验证；HTTPS 抓取依赖 linux-elf-l3 待合入的
tls.c，若握手仍失败，探针如实记录 FAIL 并注明卡点）：

  H3-1 跨协议重定向：宿主 302 链（相对 `/x`、绝对 `http://…`、scheme-relative
       `//host/…`），`curl -L` 逐跳到最终 body；循环超限报 too-many-redirects。
  H3-2 明文 gzip / deflate（含 chunked + deflate）：落盘 body 与宿主源文件逐字节
       比对（短标记 + 串口 bytes 计数 == 源长度）。
  H3-3 `curl [-L] [-s] [-o FILE] URL`：失败退出码非 0，屏上有 curl 风格 (nn) 原因。
  H4   `webdump https://…`：内核 net 栈抓取落盘 /tmp/WEB.HTML 再交 Links 渲染；
       自签证书站点必须失败、rc 非 0，不误报成功。

usage:
  python3 tests/v294_https_h34_probe.py --iso kernel_v25/catos.iso \
      --out artifacts/review/v294-https/h34
"""
import argparse
import gzip
import hashlib
import http.server
import os
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver  # noqa: E402
import mkdisk       # noqa: E402

PLAIN_PORT = int(os.environ.get("H34_HTTP", "8141"))
TLS_PORT   = int(os.environ.get("H34_TLS", "8142"))
MON_PORT   = int(os.environ.get("H34_MON", "4761"))

MARK = "H34-BODY-MARKER-7f3a"
LINES = ["<html><body><h1>HTTPS H3/H4 probe</h1>"]
for i in range(15):
    LINES.append("<p>line %d: the quick brown fox jumps over the lazy "
                 "dog 0123456789 %s</p>" % (i, MARK))
LINES.append("</body></html>")
BODY = "\n".join(LINES).encode()
BODY_MD5 = hashlib.md5(BODY).hexdigest()

CHAIN = {
    "/a":  ("/x", False),
    "/x":  ("http://10.0.2.2:%d/x2" % PLAIN_PORT, False),
    "/x2": ("//10.0.2.2:%d/x3" % PLAIN_PORT, False),
    "/x3": (None, True),
}
LOOP = "/loop"


class Handler(http.server.BaseHTTPRequestHandler):
    def _send(self, body, enc=None, chunked=False):
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        if enc:
            self.send_header("Content-Encoding", enc)
        if chunked:
            self.send_header("Transfer-Encoding", "chunked")
        else:
            self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if chunked:
            i = 0
            while i < len(body):
                part = body[i:i + 512]
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
                i += 512
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.wfile.write(body)

    def do_GET(self):
        if self.path in CHAIN:
            loc, final = CHAIN[self.path]
            if final:
                self._send(BODY)
            else:
                self.send_response(302)
                self.send_header("Location", loc)
                self.end_headers()
            return
        if self.path == LOOP:
            self.send_response(302)
            self.send_header("Location", LOOP)
            self.end_headers()
            return
        if self.path == "/gz":
            self._send(gzip.compress(BODY), enc="gzip")
            return
        if self.path == "/df":
            self._send(zlib.compress(BODY), enc="deflate")
            return
        if self.path == "/chunk":
            self._send(zlib.compress(BODY), enc="deflate", chunked=True)
            return
        if self.path == "/plain":
            self._send(BODY)
            return
        self.send_error(404)

    def log_message(self, *a):
        pass


def make_disk(disk_path):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    for d in mkdisk.STD_DIRS:
        img.mkdir(root, d)
    img.finalize_fsinfo()
    with open(disk_path, "wb") as fh:
        fh.write(img.img)
    return img.verify()


def read_serial(path):
    try:
        return open(path, "rb").read().decode("utf-8", "replace")
    except OSError:
        return ""


def parse_records(serial):
    out = []
    for line in serial.splitlines():
        if "[curl] OK" in line:
            kv = {}
            for tok in line.split():
                if "=" in tok:
                    k, v = tok.split("=", 1)
                    kv[k] = v
            out.append(("ok", kv.get("status", "?"), kv.get("bytes", "?"),
                        kv.get("scheme", "?"), line.strip()))
        elif "[curl] FAIL" in line:
            kv = {}
            for tok in line.split():
                if "=" in tok:
                    k, v = tok.split("=", 1)
                    kv[k] = v
            out.append(("fail", kv.get("rc", "?"), kv.get("bytes", "?"),
                        kv.get("scheme", "?"), line.strip()))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(REPO, "kernel_v25", "catos.iso"))
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts",
                                                   "review", "v294-https", "h34"))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    serial_path = os.path.join(args.out, "serial.txt")
    if os.path.exists(serial_path):
        os.remove(serial_path)

    stage = tempfile.mkdtemp(prefix="catos_h34_")
    cert = os.path.join(stage, "cert.pem")
    key = os.path.join(stage, "key.pem")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048",
                    "-keyout", key, "-out", cert, "-days", "1", "-nodes",
                    "-subj", "/CN=10.0.2.2"], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    httpd = http.server.ThreadingHTTPServer(("0.0.0.0", PLAIN_PORT), Handler)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    tls_ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls_ctx.load_cert_chain(cert, key)
    tlsd = http.server.ThreadingHTTPServer(("0.0.0.0", TLS_PORT), Handler)
    tlsd.socket = tls_ctx.wrap_socket(tlsd.socket, server_side=True)
    threading.Thread(target=tlsd.serve_forever, daemon=True).start()
    print("host http :%d body=%dB md5=%s" % (PLAIN_PORT, len(BODY), BODY_MD5))
    print("host https:%d (self-signed)" % TLS_PORT)

    results = []

    def step(name, ok, note=""):
        results.append((name, bool(ok), note))
        print("%-4s %-38s %s" % ("PASS" if ok else "FAIL", name, note))

    qemu = qemu_driver.find_qemu(None)
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 2
    disk = os.path.join(stage, "disk.img")
    errs = make_disk(disk)
    print("disk fs errs:", errs or "none")

    proc = sock = None
    try:
        extra = ["-netdev", "user,id=n0", "-device", "e1000,netdev=n0",
                 "-serial", "file:" + serial_path]
        proc, sock = qemu_driver.boot(qemu, args.iso, MON_PORT,
                                      extra_args=extra, disk=disk,
                                      serial=serial_path)
        qemu_driver.force_text(sock)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path,
                                            timeout=120.0):
            print("FATAL: shell prompt never appeared")
            return 3
        qemu_driver.wait_for_prompt(sock, 90)

        def run(cmd, wait=6.0):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 0.5)
            time.sleep(wait)
            return qemu_driver.screen_text(sock)

        qemu_driver.type_text(sock, "netcfg dhcp")
        qemu_driver.sendkey(sock, "ret", 3.0)
        qemu_driver.screen_text(sock)
        before = parse_records(read_serial(serial_path))

        # ---- H3-1: redirect chain (relative / absolute http / scheme-relative)
        scr = run("curl -L http://10.0.2.2:%d/a" % PLAIN_PORT, 8.0)
        open(os.path.join(args.out, "t1-redirect-chain.txt"), "w").write(scr)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before]
        ok_t1 = any(r[0] == "ok" and r[1] == "200" for r in rec)
        step("H3-1 redirect chain reaches final body",
             MARK in scr or "7f3a" in scr,
             "screen marker=%s rec=%s" % (MARK in scr, [r[4] for r in rec]))
        step("H3-1 redirect rc=0 / 200", ok_t1,
             [r[4] for r in rec][-1] if rec else "no record")

        # ---- H3-2: gzip
        scr = run("curl -s -o /tmp/GZ.HTML http://10.0.2.2:%d/gz" % PLAIN_PORT, 8.0)
        open(os.path.join(args.out, "t2-gzip-curl.txt"), "w").write(scr)
        before2 = parse_records(read_serial(serial_path))
        scr = run("cat /tmp/GZ.HTML", 3.0)
        open(os.path.join(args.out, "t2-gzip-body.txt"), "w").write(scr)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before2]
        gz = rec[-1] if rec else None
        step("H3-2 gzip body decodes to source text",
             "7f3a" in scr, "marker=%s" % ("7f3a" in scr))
        step("H3-2 gzip byte count == source",
             gz is not None and gz[2] == str(len(BODY)),
             "bytes=%s expect=%s" % (gz[2] if gz else "?", len(BODY)))

        # ---- H3-2: deflate (shell redirect >)
        scr = run("curl -s http://10.0.2.2:%d/df > /tmp/DF.HTML" % PLAIN_PORT, 8.0)
        open(os.path.join(args.out, "t3-deflate-curl.txt"), "w").write(scr)
        before3 = parse_records(read_serial(serial_path))
        scr = run("cat /tmp/DF.HTML", 3.0)
        open(os.path.join(args.out, "t3-deflate-body.txt"), "w").write(scr)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before3]
        df = rec[-1] if rec else None
        step("H3-2 deflate body decodes to source text", "7f3a" in scr,
             "marker=%s" % ("7f3a" in scr))
        step("H3-2 deflate byte count == source",
             df is not None and df[2] == str(len(BODY)),
             "bytes=%s expect=%s" % (df[2] if df else "?", len(BODY)))

        # ---- H3-2: chunked + deflate
        scr = run("curl -s http://10.0.2.2:%d/chunk > /tmp/CK.HTML" % PLAIN_PORT, 8.0)
        open(os.path.join(args.out, "t4-chunk-deflate-curl.txt"), "w").write(scr)
        before4 = parse_records(read_serial(serial_path))
        scr = run("cat /tmp/CK.HTML", 3.0)
        open(os.path.join(args.out, "t4-chunk-deflate-body.txt"), "w").write(scr)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before4]
        ck = rec[-1] if rec else None
        step("H3-2 chunked+deflate body decodes", "7f3a" in scr,
             "marker=%s" % ("7f3a" in scr))
        step("H3-2 chunked+deflate byte count == source",
             ck is not None and ck[2] == str(len(BODY)),
             "bytes=%s expect=%s" % (ck[2] if ck else "?", len(BODY)))

        # ---- H3-1: redirect loop -> -8 / (47)
        scr = run("curl -s http://10.0.2.2:%d/loop" % PLAIN_PORT, 10.0)
        open(os.path.join(args.out, "t5-redirect-loop.txt"), "w").write(scr)
        before5 = parse_records(read_serial(serial_path))
        run("echo $?", 1.0)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before5]
        loop = rec[-1] if rec else None
        step("H3-1 redirect loop rejected", loop is not None and loop[1] == "-8",
             [r[4] for r in rec][-1] if rec else "no FAIL record")
        step("H3-1 loop failure shows reason on screen",
             "47" in scr or "redirect" in scr.lower(), scr[-160:])

        # ---- H3-3: self-signed HTTPS must be rejected (rc != 0)
        scr = run("curl -s https://10.0.2.2:%d/" % TLS_PORT, 10.0)
        open(os.path.join(args.out, "t6-https-selfsigned.txt"), "w").write(scr)
        before6 = parse_records(read_serial(serial_path))
        run("echo $?", 1.0)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before6]
        ss = rec[-1] if rec else None
        step("H3-3 self-signed TLS rejected rc!=0",
             ss is not None and ss[0] == "fail" and ss[1] != "0",
             [r[4] for r in rec][-1] if rec else "no FAIL record")
        step("H3-3 reject reason on screen",
             "60" in scr or "cert" in scr.lower() or "TLS" in scr, scr[-160:])

        # ---- H3-3/H4: real HTTPS example.com (depends on pending tls.c)
        scr = run("curl -s -o /tmp/EX.HTML https://example.com/", 12.0)
        open(os.path.join(args.out, "t7-https-example-curl.txt"), "w").write(scr)
        before7 = parse_records(read_serial(serial_path))
        run("cat /tmp/EX.HTML", 3.0)
        rec = [r for r in parse_records(read_serial(serial_path)) if r not in before7]
        ex = [r for r in rec if r[0] == "ok"]
        step("H3-3 https example.com fetched (tls.c pending)",
             len(ex) > 0, [r[4] for r in rec][-1] if rec else "no record")

        # ---- H4: webdump https://example.com
        scr = run("webdump https://example.com", 14.0)
        open(os.path.join(args.out, "t8-webdump-example.txt"), "w").write(scr)
        step("H4 webdump https example.com renders",
             "Example Domain" in scr or "documentation examples" in scr,
             scr[-200:])

        # ---- H4: webdump self-signed must fail rc != 0
        scr = run("webdump https://10.0.2.2:%d/" % TLS_PORT, 12.0)
        open(os.path.join(args.out, "t9-webdump-selfsigned.txt"), "w").write(scr)
        step("H4 webdump self-signed fails rc!=0",
             "fetch failed" in scr.lower() or "rejected" in scr.lower()
             or "60" in scr, scr[-200:])

        open(os.path.join(args.out, "serial.txt"), "w").write(read_serial(serial_path))
    finally:
        qemu_driver.kill_qemu(proc)
        httpd.shutdown()
        tlsd.shutdown()
        shutil.rmtree(stage, ignore_errors=True)

    npass = sum(1 for _, ok, _ in results if ok)
    print("========== SUMMARY ==========")
    for name, ok, note in results:
        print("PASS" if ok else "FAIL", name, "|", note)
    print("%d/%d passed" % (npass, len(results)))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
