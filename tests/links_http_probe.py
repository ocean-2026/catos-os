#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""links_http_probe.py -- CatOS Linux ELF: Links HTTP fetch over slirp user-net.

Boots CatOS with an e1000 NIC behind QEMU user-net (slirp), runs `netcfg dhcp`
to acquire the slirp lease (10.0.2.15 / gw 10.0.2.2), then executes an injected
Linux i386 ELF (Links musl) as `/bin/<elfname> -dump http://10.0.2.2:PORT/...`
and asserts the fetched page text shows up on the screen.

Host HTTP server serves a fixed page carrying a title, a link and a table row so
the probe can assert real HTML body traversal, not just a TCP connect.

Usage:
  python3 tests/links_http_probe.py --iso kernel_v25/catos.iso \
      --elf-path /home/user/wt/links-port/kernel_v25/extapp/bin/links-musl.elf \
      --elfname links-musl.elf --out artifacts/linux-elf/20261225-links-http
"""
import argparse
import http.server
import os
import shutil
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver  # noqa: E402
from linux_elf_probe import prep_disk  # noqa: E402

PAGE = """<!DOCTYPE html>
<html><head><title>CATOS_LINKS_HTTP_TITLE</title></head>
<body>
<h1>LINKS_HTTP_OK 12345</h1>
<p>See <a href="https://example.com/next-page">https://example.com/next-page</a>
for the next step.</p>
<table>
<tr><td>TableRow123</td><td>alpha</td><td>beta</td></tr>
</table>
</body></html>
"""

# Body-traversal assertions only. The <head><title> text is intentionally
# omitted: upstream links-2.30 -dump marks <title> INVISIBLE (html.c:1315-1319)
# and filters invisible fragments before the text stream (html.c:667/763), so the
# title never reaches stdout. It is NOT a kernel/probe gap; PAGE keeps its <title>
# unchanged and we do not assert it on body traversal.
EXPECT_DEFAULT = "LINKS_HTTP_OK 12345,TableRow123,https://example.com/next-page"


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = PAGE.encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


def wait_for_text(s, needles, timeout=30.0):
    deadline = time.time() + timeout
    last = ""
    while time.time() < deadline:
        last = qemu_driver.screen_text(s)
        if all(n in last for n in needles):
            return True, last
        time.sleep(0.5)
    return False, last


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--elf-path", required=True)
    ap.add_argument("--elfname", default="links-musl.elf")
    ap.add_argument("--url", default="http://10.0.2.2:8123/test.html")
    ap.add_argument("--expect", default=EXPECT_DEFAULT)
    ap.add_argument("--port", type=int, default=4731)
    ap.add_argument("--http-port", type=int, default=8123)
    ap.add_argument("--dhcp-timeout", type=float, default=25.0)
    ap.add_argument("--run-wait", type=float, default=12.0)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_links_http_")
    disk = os.path.join(stage, "disk.img")
    elf_bytes = open(args.elf_path, "rb").read()
    errs = prep_disk(disk, elf_bytes, None, elfname=args.elfname)
    print("staged /bin/%s (%d B), fs errs=%s" %
          (args.elfname, len(elf_bytes), errs or "none"))

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", args.http_port), Handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    print("host http server on 127.0.0.1:%d" % args.http_port)

    proc = sock = None
    log_lines = []
    try:
        serial_path = os.path.join(args.out, "serial.txt")
        proc, sock = qemu_driver.boot(
            qemu_driver.find_qemu(), args.iso, args.port, disk=disk,
            serial=serial_path,
            extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"])
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path,
                                            timeout=120.0):
            raise RuntimeError("guest shell prompt never appeared")
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt unavailable")
        qemu_driver.clear_screen(sock)

        qemu_driver.type_text(sock, "netcfg dhcp", 0.05)
        qemu_driver.sendkey(sock, "ret", 2.0)
        ok, txt = wait_for_text(sock, ["dhcp ok", "10.0.2.15"], args.dhcp_timeout)
        log_lines.append("DHCP lease acquired: %s" % ok)
        print("DHCP:", "PASS" if ok else "FAIL", txt[-160:])

        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/%s -dump %s" % (args.elfname, args.url), 0.03)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(args.run_wait)
        txt = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "screen.txt"), "w").write(txt)
        print("--- screen tail ---")
        print(txt[-1600:])

        expect = [e for e in args.expect.split(",") if e]
        missing = [m for m in expect if m not in txt]
        log_lines.append("expected tokens: %s" % expect)
        log_lines.append("missing: %s" % (missing or "none"))
        result = "PASS" if not missing else "FAIL"
        print("RESULT:", result)
        if missing:
            print("MISSING:", missing)

        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=15)
        except Exception:
            qemu_driver.kill_qemu(proc)
        open(os.path.join(args.out, "run.log"), "w").write("\n".join(log_lines) + "\n")
        return 0 if not missing else 1
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        srv.shutdown()
        shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
