#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.8 curl / DNS / 重定向 / 追加 实测矩阵。

每个 NIC 变体（e1000 / pcnet=vlance）一次 QEMU，slirp 用户网络：
  netcfg dhcp -> netdiag -> dns neverssl.com
  curl http://neverssl.com/ > 1.txt
  ls -l 1.txt
  curl http://neverssl.com/ >> 1.txt
  ls -l 1.txt
  curl https://example.com/
  curl http://10.0.2.2:8765/big.txt > big.txt   (宿主 12300B 静态页，验证 >8KB 不截断)
  ls -l big.txt
宿主侧回读 staged 盘镜像，核对 1.txt / big.txt 非空、追加翻倍、字节数一致。
证据落 artifacts/review/v2928/curl/。
"""
import os
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v2928", "curl")
ISO = os.environ.get("V2928_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2928-curl"
BASE_PORT = int(os.environ.get("V2928_CURL_PORT", "4770"))
HTTP_PORT = 8765
WWW = "/tmp/v2928_www"

sys.path.insert(0, os.path.join(REPO, "tests"))
from fat32_list import Fat32  # noqa: E402


def lease(action, minutes=15):
    args = ["sh", LEASE_SH, action]
    args += [OWNER] if action == "release" else [OWNER, str(minutes)]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease denied: %s" % r.stdout)
    return r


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
    ok = b"ok 2026-12-24 curl\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))
    tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)


def rd(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def wait_serial(path, needle, timeout=70.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in rd(path):
            return True
        time.sleep(0.5)
    return False


def read_back(disk_path, name):
    """Return (size, bytes) for root-level file `name`; (None, None) if absent."""
    try:
        fs = Fat32(disk_path)
        for full, attr, clus, size in fs.listdir(fs.root_clus):
            if full.upper() == name.upper() and not (attr & 0x10):
                return size, fs.read_file(clus, size)
    except Exception as e:
        return None, ("ERR %s" % e).encode()
    return None, None


def run_nic(nic, port, disk, http_proc):
    print("== NIC %s ==" % nic)
    sp = os.path.join(ART, "%s.serial.log" % nic)
    if os.path.exists(sp):
        os.remove(sp)
    if nic == "e1000":
        extra = ["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]
    else:
        extra = ["-netdev", "user,id=n0", "-device", "pcnet,netdev=n0"]

    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=disk,
                         extra_args=extra, serial=sp)
    result = {"nic": nic}
    try:
        if not wait_serial(sp, "shell prompt ready", 70):
            print("   no prompt")
            return result
        time.sleep(1.5)

        def sendline(line, wait=1.0):
            qd.type_text(sock, line, 0.02)
            qd.sendkey(sock, "ret", 0.3)
            time.sleep(wait)

        sendline("netcfg dhcp", 3.0)
        sendline("netdiag", 1.0)
        sendline("dns neverssl.com", 3.0)
        sendline("curl http://neverssl.com/ > 1.txt", 4.0)
        sendline("ls -l 1.txt", 1.0)
        sendline("curl http://neverssl.com/ >> 1.txt", 4.0)
        sendline("ls -l 1.txt", 1.0)
        sendline("curl https://example.com/", 5.0)
        sendline("curl http://10.0.2.2:%d/big.txt > big.txt" % HTTP_PORT, 4.0)
        sendline("ls -l big.txt", 1.0)
        # connect failure must leave err.txt empty/absent, not dump the error
        # text into the file.
        sendline("curl http://10.0.2.2:9/nope > err.txt", 3.0)
        sendline("ls -l err.txt", 1.0)
        # shared tee regression: help/ls still capture to their file
        sendline("help > h.txt", 1.0)
        sendline("ls > ls.txt", 1.0)

        txt = rd(sp)
        open(sp, "w").write(txt)
        for line in txt.splitlines():
            if any(k in line for k in ("[curl]", "[dns]", "dns=", "ip=", "gw=", "dns server")):
                print("   guest| " + line.strip()[:170])

        # host readback
    finally:
        staged = getattr(qd.boot, "staged_disk", None)
        qd.kill_qemu(proc)

    if staged and os.path.exists(staged):
        for name in ("1.txt", "big.txt", "err.txt", "h.txt", "ls.txt"):
            sz, bb = read_back(staged, name)
            result[name + "_size"] = sz
            if isinstance(bb, bytes):
                result[name + "_head"] = bb[:60]
        b = result.get("big.txt_head")
        result["big.txt_match"] = (result.get("big.txt_size") == 12300)
        head1 = result.get("1.txt_head") or b""
        result["1.txt_clean"] = (isinstance(head1, bytes) and
                                 head1.startswith(b"<!DOCTYPE html>"))
        print("   readback 1.txt=%s clean=%s  big.txt=%s match=%s  err=%s h=%s ls=%s" %
              (result.get("1.txt_size"), result.get("1.txt_clean"),
               result.get("big.txt_size"), result.get("big.txt_match"),
               result.get("err.txt_size"), result.get("h.txt_size"),
               result.get("ls.txt_size")))
    return result


def main():
    os.makedirs(ART, exist_ok=True)
    # host static file server for the >8KB truncation check
    http_proc = subprocess.Popen(
        [sys.executable, "-m", "http.server", str(HTTP_PORT), "--bind", "0.0.0.0"],
        cwd=WWW, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    disk = "/tmp/v2928_curl_disk.img"
    make_disk(disk)
    lease("acquire", 15)
    results = []
    try:
        for i, nic in enumerate(["e1000", "pcnet"]):
            results.append(run_nic(nic, BASE_PORT + i, disk, http_proc))
    finally:
        http_proc.terminate()
        lease("release")
    print("\n=== summary ===")
    for r in results:
        print(" ", r)


if __name__ == "__main__":
    main()
