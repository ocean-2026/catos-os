#!/usr/bin/env python3
"""replay_offline.py -- parse the dumped kernel ClientHello and replay it at an
OpenSSL s_server (and, optionally, a Python ssl server) to prove the handshake
gets past ServerHello.

Usage:
    # 1. build /tmp/ch.bin via the dump_ch.c harness (see README.md)
    python3 replay_offline.py            # replay against openssl s_server
    python3 replay_offline.py --python    # also replay against a Python ssl server
"""
import socket, subprocess, struct, sys, time, os

CH = "artifacts/review/v298-tls/chain"
PORT = 18320


def parse(body):
    """Return (header_bytes, {type: raw_slice}) for a ClientHello plaintext."""
    o = 2 + 32 + 1
    sl = int.from_bytes(body[o:o+2], 'big'); o += 2 + sl
    o += 1 + body[o]
    el = int.from_bytes(body[o:o+2], 'big'); o += 2
    ext = body[o:o+el]
    exts, p = {}, 0
    while p + 4 <= len(ext):
        t = int.from_bytes(ext[p:p+2], 'big')
        l = int.from_bytes(ext[p+2:p+4], 'big')
        exts[t] = ext[p:p+4+l]
        p += 4 + l
    return body[:o-2], exts


def replay_openssl(data, port):
    log = open("/tmp/srv.log", "w")
    srv = subprocess.Popen(
        ["openssl", "s_server", "-accept", str(port),
         "-cert", f"{CH}/chain-ok.pem", "-key", f"{CH}/ok.key",
         "-tls1_2", "-naccept", "1", "-quiet"],
        stdout=log, stderr=subprocess.STDOUT)
    time.sleep(0.6)
    try:
        s = socket.create_connection(("127.0.0.1", port), timeout=6)
        s.sendall(data); s.settimeout(3)
        d = s.recv(4096)
        verdict = "OK16 ServerHello" if d and d[0] == 22 else ("ALERT" if d and d[0] == 21 else "?")
        s.close()
    except Exception as e:
        verdict = f"recv: {e}"
    srv.terminate(); time.sleep(0.2)
    return verdict


def replay_python(data, port):
    import ssl, threading
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(f"{CH}/chain-ok.pem", f"{CH}/ok.key")
    srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port)); srv.listen(1)
    def acc():
        c, _ = srv.accept()
        try:
            cc = ctx.wrap_socket(c, server_side=True); cc.recv(4096)
        except Exception:
            pass
        c.close()
    threading.Thread(target=acc, daemon=True).start()
    time.sleep(0.5)
    s = socket.create_connection(("127.0.0.1", port), timeout=6)
    s.sendall(data); s.settimeout(3)
    d = s.recv(4096)
    verdict = "OK16 ServerHello" if d and d[0] == 22 else ("ALERT" if d and d[0] == 21 else "?")
    s.close(); srv.close()
    return verdict


def main():
    body = open("/tmp/ch.bin", "rb").read()[9:]
    hdr, exts = parse(body)
    print("extensions:", {f"0x{t:04X}": v.hex() for t, v in exts.items()})
    data = open("/tmp/ch.bin", "rb").read()
    print("openssl s_server:", replay_openssl(data, PORT))
    if "--python" in sys.argv:
        print("python ssl server:", replay_python(data, PORT + 1))


if __name__ == "__main__":
    main()
