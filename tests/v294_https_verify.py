#!/usr/bin/env python3
"""v2.94.0 HTTPS end-to-end verification (single QEMU boot, e1000+slirp).

Checks (screen text + serial markers, saved under --out):
  A  curl -s https://example.com/            -> "Example Domain", TLS:chain ok anchor=, [curl] OK 200
  B  curl -s -o /tmp/EX.HTML https://example.com/ -> no error; prints [curl] OK
  C  webdump https://example.com            -> page text rendered by Links
  D  curl -s https://10.0.2.2:8152/ (self-signed) -> "(60) TLS certificate rejected", [curl] FAIL rc=-9
  E  webdump https://10.0.2.2:8152/         -> failure message, no page
  F  curl -s http://10.0.2.2:8151/gz        -> gzip body decoded (marker on screen)
  G  curl -s http://10.0.2.2:8151/df        -> deflate body decoded
  H  curl -s -L http://10.0.2.2:8151/redir  -> 302 followed (relative Location)
  I  curl -s http://10.0.2.2:8151/loop      -> "(47) too many redirects"
  J  curl -s -o /tmp/GZ.HTML http://10.0.2.2:8151/gz + dir /tmp -> file present
"""
import argparse, gzip, http.server, os, socket, ssl, subprocess, sys, tempfile, threading, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver

MARK = "CATOS-V294-MARKER-9f2c"
# The body's first line (h1 MARK) scrolls off the 80x25 text screen after prompt
# echo + 12 <p> lines; any of the decoded <p> lines proves the body was decoded.
DEC = "line01 abcdefg"
PLAIN_PORT = 8151
TLS_PORT = 8152
MON_PORT = 4881


def make_handlers():
    body = ("<html><body><h1>%s</h1>\n" % MARK + "".join("<p>line%02d abcdefg</p>\n" % i for i in range(12)) + "</body></html>\n").encode()
    gz = gzip.compress(body)
    df = zlib.compress(body)

    class H(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *a):
            pass

        def do_GET(self):
            p = self.path
            if p == "/plain":
                self.send_response(200); self.send_header("Content-Type", "text/html")
                self.send_header("Content-Length", str(len(body))); self.end_headers()
                self.wfile.write(body)
            elif p == "/gz":
                self.send_response(200); self.send_header("Content-Type", "text/html")
                self.send_header("Content-Encoding", "gzip")
                self.send_header("Content-Length", str(len(gz))); self.end_headers()
                self.wfile.write(gz)
            elif p == "/df":
                self.send_response(200); self.send_header("Content-Type", "text/html")
                self.send_header("Content-Encoding", "deflate")
                self.send_header("Content-Length", str(len(df))); self.end_headers()
                self.wfile.write(df)
            elif p == "/chunk":
                self.send_response(200); self.send_header("Content-Type", "text/html")
                self.send_header("Transfer-Encoding", "chunked"); self.end_headers()
                for i in range(0, len(body), 100):
                    c = body[i:i + 100]
                    self.wfile.write(b"%x\r\n" % len(c) + c + b"\r\n")
                self.wfile.write(b"0\r\n\r\n")
            elif p == "/redir":
                self.send_response(302); self.send_header("Location", "/plain")
                self.send_header("Content-Length", "0"); self.end_headers()
            elif p == "/loop":
                self.send_response(302); self.send_header("Location", "/loop")
                self.send_header("Content-Length", "0"); self.end_headers()
            else:
                self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers()
    return H


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(REPO, "kernel_v25", "catos.iso"))
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "review", "v294-https", "final"))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    serial_path = os.path.join(args.out, "serial.txt")
    for f in (serial_path,):
        if os.path.exists(f):
            os.remove(f)

    stage = tempfile.mkdtemp(prefix="catos_v294_")
    cert = os.path.join(stage, "neg.crt"); key = os.path.join(stage, "neg.key")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
                    "-keyout", key, "-out", cert, "-days", "1", "-nodes",
                    "-subj", "/CN=10.0.2.2"], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    disk = os.path.join(stage, "disk.img")
    try:
        import v294_https_h34_probe as P
        P.make_disk(disk)
    except Exception as e:
        print("disk:", e)

    H = make_handlers()
    httpd = http.server.ThreadingHTTPServer(("0.0.0.0", PLAIN_PORT), H)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    # Self-signed HTTPS endpoint.  Do the TLS handshake per connection in a
    # worker thread (a wrapped ThreadingHTTPServer handshakes in the accept
    # thread and wedges forever when CatOS aborts after rejecting the cert).
    _tls_raw = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    _tls_raw.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    _tls_raw.bind(("0.0.0.0", TLS_PORT)); _tls_raw.listen(8)
    def _tls_serve():
        while True:
            try: c, _ = _tls_raw.accept()
            except OSError: break
            def h(c=c):
                try:
                    c.settimeout(8)
                    cc = ctx.wrap_socket(c, server_side=True)
                    cc.settimeout(8)
                    try: cc.recv(4096)
                    except Exception: pass
                    body = b"<html><head><title>selfsigned</title></head><body>SELFSIGNED-PAGE</body></html>"
                    cc.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(body) + body)
                    cc.close()
                except Exception:
                    try: c.close()
                    except Exception: pass
            threading.Thread(target=h, daemon=True).start()
    threading.Thread(target=_tls_serve, daemon=True).start()

    qemu = qemu_driver.find_qemu(None)
    proc = None
    results = []

    def step(name, ok, note=""):
        results.append((name, bool(ok), note))
        print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note[:150]), flush=True)

    def ser():
        try:
            return open(serial_path, "rb").read().decode("utf-8", "replace")
        except OSError:
            return ""

    try:
        proc, sock = qemu_driver.boot(qemu, args.iso, MON_PORT,
                                      extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"],
                                      disk=disk, serial=serial_path)
        qemu_driver.force_text(sock)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path, timeout=120.0):
            print("FATAL: no shell prompt"); return 3
        qemu_driver.wait_for_prompt(sock, 90)

        def run(cmd, wait=6.0):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 0.4)
            time.sleep(wait)
            return qemu_driver.screen_text(sock)

        qemu_driver.type_text(sock, "netcfg dhcp"); qemu_driver.sendkey(sock, "ret", 3.0)
        qemu_driver.screen_text(sock)
        s0 = len(ser())

        sc = run("curl -s https://example.com/", 14)
        open(os.path.join(args.out, "a-curl-https-example.txt"), "w").write(sc)
        new = ser()[s0:]
        step("A1 curl https example.com body text", "ExampleDomain" in sc.replace(" ", "").replace("\n", ""), sc.replace("\n", " ")[:100])
        step("A2 serial TLS:chain ok anchor", "TLS:chain ok anchor=" in new,
             [l for l in new.splitlines() if "chain ok" in l][:1])
        step("A3 serial [curl] OK 200 https", "[curl] OK status=200" in new and "scheme=https" in new,
             [l for l in new.splitlines() if "[curl]" in l][:2])

        s1 = len(ser())
        sc = run("curl -s -o /tmp/EX.HTML https://example.com/", 14)
        open(os.path.join(args.out, "b-curl-o-example.txt"), "w").write(sc)
        new = ser()[s1:]
        step("B1 curl -o https example.com ok", "[curl] OK status=200" in new and "rejected" not in sc,
             (sc.replace("\n", " ")[:80] + " | " + str([l for l in new.splitlines() if "[curl]" in l][:1])))
        sc = run("dir /tmp", 4)
        open(os.path.join(args.out, "b2-dir-tmp.txt"), "w").write(sc)

        s2 = len(ser())
        sc = run("webdump https://example.com", 14)
        open(os.path.join(args.out, "c-webdump-example.txt"), "w").write(sc)
        step("C webdump https example.com renders", "documentation examples" in sc or "Example Domain" in sc,
             sc.replace("\n", " ")[:110])

        s3 = len(ser())
        sc = run("curl -s https://10.0.2.2:%d/" % TLS_PORT, 12)
        open(os.path.join(args.out, "d-curl-selfsigned.txt"), "w").write(sc)
        new = ser()[s3:]
        step("D1 curl self-signed rejected (60)", "(60)" in sc and "rejected" in sc, sc.replace("\n", " ")[:100])
        step("D2 serial [curl] FAIL rc=-9", "[curl] FAIL" in new and "rc=-9" in new,
             [l for l in new.splitlines() if "[curl]" in l][:1])

        s4 = len(ser())
        sc = run("webdump https://10.0.2.2:%d/" % TLS_PORT, 12)
        open(os.path.join(args.out, "e-webdump-selfsigned.txt"), "w").write(sc)
        step("E webdump self-signed fails (no page)", ("fail" in sc.lower() or "reject" in sc.lower() or "(60)" in sc)
             and "documentation examples" not in sc, sc.replace("\n", " ")[:110])

        s5 = len(ser())
        sc = run("curl -s http://10.0.2.2:%d/gz" % PLAIN_PORT, 10)
        open(os.path.join(args.out, "f-http-gzip.txt"), "w").write(sc)
        step("F http gzip decoded (decoded text on screen)", MARK in sc or DEC in sc, sc.replace("\n", " ")[:100])

        sc = run("curl -s http://10.0.2.2:%d/df" % PLAIN_PORT, 10)
        open(os.path.join(args.out, "g-http-deflate.txt"), "w").write(sc)
        step("G http deflate decoded", MARK in sc or DEC in sc, sc.replace("\n", " ")[:100])

        sc = run("curl -s http://10.0.2.2:%d/chunk" % PLAIN_PORT, 10)
        open(os.path.join(args.out, "g2-http-chunked.txt"), "w").write(sc)
        step("G2 http chunked decoded", MARK in sc or DEC in sc, sc.replace("\n", " ")[:100])

        sc = run("curl -s -L http://10.0.2.2:%d/redir" % PLAIN_PORT, 10)
        open(os.path.join(args.out, "h-redirect.txt"), "w").write(sc)
        step("H http 302 relative Location followed", MARK in sc or DEC in sc, sc.replace("\n", " ")[:100])

        sc = run("curl -s http://10.0.2.2:%d/loop" % PLAIN_PORT, 12)
        open(os.path.join(args.out, "i-loop.txt"), "w").write(sc)
        step("I redirect loop -> (47) too many", "(47)" in sc, sc.replace("\n", " ")[:110])

        sc = run("curl -s -o /tmp/GZ.HTML http://10.0.2.2:%d/gz" % PLAIN_PORT, 10)
        open(os.path.join(args.out, "j-curl-o-gz.txt"), "w").write(sc)
        new = ser()[s5:]
        step("J curl -o gzip file ok", "[curl] OK" in new and "bytes=" in new,
             [l for l in new.splitlines() if "[curl]" in l][-1:])
        sc = run("dir /tmp", 4)
        open(os.path.join(args.out, "j2-dir-tmp.txt"), "w").write(sc)
        sc = run("webdump /tmp/GZ.HTML", 10)
        open(os.path.join(args.out, "k-saved-gz-render.txt"), "w").write(sc)
        step("K saved /tmp/GZ.HTML holds decoded body", MARK in sc or DEC in sc or "abcdefg" in sc,
             sc.replace("\n", " ")[:110])
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)

    # save de-noised serial
    raw = ser()
    keep = [l for l in raw.splitlines(True) if not l.startswith("[tls] gdt6 base=") and not l.startswith("PF:")]
    open(serial_path, "w").write("".join(keep[-400:]))
    npass = sum(1 for _, ok, _ in results if ok)
    print("== SUMMARY %d/%d PASS ==" % (npass, len(results)))
    for n, ok, note in results:
        print("%-4s %s" % ("PASS" if ok else "FAIL", n))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())