#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.94.1 HTTPS 真实站点 + 三类负例客态实测探针（单 QEMU 启动，e1000+slirp）。

任务书口径：
  A) QEMU 客态实测 ≥2 个可达真实 HTTPS 站点，留屏幕/串口证据：
       串口含 `TLS:chain ok anchor=<cn>`、`[curl] OK ... scheme=https
       trust=verified-root-anchor`；屏幕保留 body 片段。
  B) 三类负例必须被明确拒绝：
       自签（untrusted anchor）、错主机名（SAN 不匹配）、过期（validity 窗口）；
       屏幕含 `(60) TLS certificate rejected`，串口 `[curl] FAIL rc=-9`；
       webdump 同端点同样失败、不误报页面。

边界说明（如实记录）：
  - 客态直连经本机网关 TLS 拦截，所有外部站呈现的证书链都是 EC P-256 /
    ecdsa-with-SHA256（两级，签发者 alb-outbound-gateway CA，已在内置根表），
    因此客态能端到端验到的只有 ECDSA-P256-SHA256 这一条路径；上游站点真实
    证书算法被网关掩盖，RSA / ECDSA-SHA384 / SHA512 等由宿主 KAT 覆盖。
  - 错主机名端点在客态无法走到 hostname 比对：测试侧 CA 私钥不可得，客态不会
    信任宿主自签 CA，故该证书在 anchor 检查即被拒。hostname-mismatch 的判定
    由宿主 KAT `leaf_mismatch`（host_cert_test / gen_cert_vectors.py）覆盖。

usage:
  python3 tests/v2941_https_sites.py --iso kernel_v25/catos.iso \
      --out artifacts/review/v2941-https/sites
"""
import argparse
import datetime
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
OWNER = "https-algos"

# 负例 TLS 端点（宿主 10.0.2.2:port）
PORT_SELF = 8161   # 自签：untrusted anchor
PORT_MISMATCH = 8162  # 错主机名：SAN=other.example（客态在 anchor 即拒）
PORT_EXPIRED = 8163  # 过期：validity 窗口 2000-2005
MON_PORT = 4891

# 真实可达站点（宿主探测 200/301，体量小、32KB 客态缓冲可容纳）
SITES = [
    "https://example.com/",
    "https://httpbin.org/",
    "https://www.baidu.com/",
]

# 每个 TLS 端点独立 raw socket + 每连接 worker 线程：CatOS 拒证后会中止握手，
# 包在 accept 线程里会永久卡死（沿用 v294_https_verify 的模式）。


def gen_negative_certs(outdir):
    """生成三张 EC P-256 PEM 证书 + 私钥，返回 {(label): (cert_path, key_path)}。"""
    from cryptography import x509
    from cryptography.x509.oid import NameOID
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec

    def key():
        return ec.generate_private_key(ec.SECP256R1())

    def self_signed(cn, san_dns, not_before, not_after):
        k = key()
        name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
        cert = (x509.CertificateBuilder()
                .subject_name(name).issuer_name(name)
                .public_key(k.public_key())
                .serial_number(x509.random_serial_number())
                .not_valid_before(not_before)
                .not_valid_after(not_after)
                .add_extension(
                    x509.SubjectAlternativeName([x509.DNSName(san_dns)]),
                    critical=False)
                .sign(k, hashes.SHA256()))
        crt = cert.public_bytes(serialization.Encoding.PEM)
        kpem = k.private_bytes(serialization.Encoding.PEM,
                               serialization.PrivateFormat.PKCS8,
                               serialization.NoEncryption())
        return crt, kpem

    specs = {
        "self": ("10.0.2.2", "10.0.2.2",
                 datetime.datetime(2025, 1, 1), datetime.datetime(2027, 1, 1)),
        "mismatch": ("other.example", "other.example",
                     datetime.datetime(2025, 1, 1), datetime.datetime(2027, 1, 1)),
        "expired": ("10.0.2.2", "10.0.2.2",
                    datetime.datetime(2000, 1, 1), datetime.datetime(2005, 1, 1)),
    }
    out = {}
    for label, (cn, san, nb, na) in specs.items():
        crt, kpem = self_signed(cn, san, nb, na)
        cp = os.path.join(outdir, "%s.pem" % label)
        kp = os.path.join(outdir, "%s.key" % label)
        open(cp, "wb").write(crt)
        open(kp, "wb").write(kpem)
        out[label] = (cp, kp)
    return out


def serve_tls(port, cert, key, body):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    raw = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    raw.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    raw.bind(("0.0.0.0", port))
    raw.listen(8)

    def _worker(c):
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

    def _serve():
        while True:
            try:
                c, _ = raw.accept()
            except OSError:
                break
            threading.Thread(target=_worker, args=(c,), daemon=True).start()

    threading.Thread(target=_serve, daemon=True).start()
    return raw


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(REPO, "kernel_v25", "catos.iso"))
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "review",
                                                   "v2941-https", "sites"))
    ap.add_argument("--neg-only", action="store_true",
                    help="skip the real-site section (reuse saved real evidence)")
    ap.add_argument("--neg-target", default="",
                    help="only this negative label (self|mismatch|expired)")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    serial_path = os.path.join(args.out, "serial.txt")
    if os.path.exists(serial_path):
        os.remove(serial_path)

    stage = tempfile.mkdtemp(prefix="catos_v2941_")
    certs = gen_negative_certs(args.out)

    bodies = {
        "self": b"<html><body>SELF-SIGNED-PAGE (must not render)</body></html>",
        "mismatch": b"<html><body>MISMATCH-PAGE (must not render)</body></html>",
        "expired": b"<html><body>EXPIRED-PAGE (must not render)</body></html>",
    }
    for label, port in (("self", PORT_SELF), ("mismatch", PORT_MISMATCH),
                        ("expired", PORT_EXPIRED)):
        serve_tls(port, certs[label][0], certs[label][1], bodies[label])

    disk = os.path.join(stage, "disk.img")
    try:
        import v294_https_h34_probe as P
        P.make_disk(disk)
    except Exception as e:
        print("disk:", e)

    def lease():
        try:
            env = dict(os.environ, MAX_WAIT="1800")
            r = subprocess.run(["sh", LEASE_SH, "acquire", OWNER, "15"],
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
        print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note[:150]), flush=True)

    def ser():
        try:
            return open(serial_path, "rb").read().decode("utf-8", "replace")
        except OSError:
            return ""

    if not lease():
        print("LEASE: denied"); return 2

    try:
        proc, sock = qemu_driver.boot(
            qemu, args.iso, MON_PORT,
            extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"],
            disk=disk, serial=serial_path)
        qemu_driver.force_text(sock)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path, timeout=120.0):
            print("FATAL: no shell prompt"); return 3
        qemu_driver.wait_for_prompt(sock, 90)

        def run(cmd, wait=8.0):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 0.4)
            time.sleep(wait)
            return qemu_driver.screen_text(sock)

        qemu_driver.type_text(sock, "netcfg dhcp"); qemu_driver.sendkey(sock, "ret", 3.0)
        qemu_driver.screen_text(sock)

        # ---- A) 真实站点 ----
        for site in ([] if args.neg_only else SITES):
            tag = site.split("//")[1].split("/")[0].replace(".", "_")
            s = len(ser())
            sc = run("curl -s %s" % site, 16)
            open(os.path.join(args.out, "real-%s-screen.txt" % tag), "w").write(sc)
            new = ser()[s:]
            anchor = [l for l in new.splitlines() if "chain ok" in l]
            curl = [l for l in new.splitlines() if "[curl]" in l]
            open(os.path.join(args.out, "real-%s-serial.txt" % tag), "w").write(new)
            step("REAL %s anchor" % tag, bool(anchor), anchor[:1])
            ok_line = any("[curl] OK" in l and "scheme=https" in l
                          and "trust=verified-root-anchor" in l for l in curl)
            step("REAL %s curl OK https" % tag, ok_line, curl[:1])

        # ---- B) 负例 ----
        negatives = [
            ("self", PORT_SELF, "N-self"),
            ("mismatch", PORT_MISMATCH, "N-mismatch"),
            ("expired", PORT_EXPIRED, "N-expired"),
        ]
        if args.neg_target:
            negatives = [n for n in negatives if n[0] == args.neg_target]
        for label, port, tag in negatives:
            try:
                url = "https://10.0.2.2:%d/" % port
                s = len(ser())
                sc = run("curl -s %s" % url, 12)
                open(os.path.join(args.out, "%s-curl-screen.txt" % tag), "w").write(sc)
                new = ser()[s:]
                open(os.path.join(args.out, "%s-curl-serial.txt" % tag), "w").write(new)
                rejected_screen = "(60)" in sc and "rejected" in sc
                rejected_serial = "[curl] FAIL" in new and "rc=-9" in new
                step("%s curl rejected (60)" % tag, rejected_screen,
                     sc.replace("\n", " ")[:100])
                step("%s serial FAIL rc=-9" % tag, rejected_serial,
                     [l for l in new.splitlines() if "[curl]" in l][:1])

                # webdump 同端点同样失败、不误报
                s2 = len(ser())
                sc2 = run("webdump %s" % url, 12)
                open(os.path.join(args.out, "%s-webdump-screen.txt" % tag), "w").write(sc2)
                new2 = ser()[s2:]
                fail = ("fail" in sc2.lower() or "reject" in sc2.lower() or "(60)" in sc2)
                step("%s webdump fails (no page)" % tag, fail,
                     sc2.replace("\n", " ")[:110])
            except Exception as e:
                step("%s driver error" % tag, False, repr(e)[:120])
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        try:
            release()
        except Exception:
            pass

    raw = ser()
    keep = [l for l in raw.splitlines(True)
            if not l.startswith("[tls] gdt6 base=") and not l.startswith("PF:")]
    open(serial_path, "w").write("".join(keep[-600:]))
    npass = sum(1 for _, ok, _ in results if ok)
    print("== SUMMARY %d/%d PASS ==" % (npass, len(results)))
    for n, ok, note in results:
        print("%-4s %s" % ("PASS" if ok else "FAIL", n))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
