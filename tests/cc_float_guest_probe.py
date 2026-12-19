#!/usr/bin/env python3
"""cc_float_guest_probe.py -- M1b: prove x87 float/double codegen actually
executes in CatOS ring3 (not just on the host ce_sim).

Boots one disposable QEMU guest, compiles /SRC/CC.C with the in-ISO /bin/cc.ce
(built from the current cc.c), then runs the resulting /BIN/F.CE and checks
its exit code (expected 94).
"""
import argparse
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

import qemu_driver  # noqa: E402
import mkdisk  # noqa: E402

SRC = (
    "double add3(double a, double b, int c) { return a + b + c; }\n"
    "int ce_main(int argc, char **argv) {\n"
    "  double d = 3.7; int i = (int)d; float f = (float)d;\n"
    "  double e = (double)i + f;\n"
    "  return (int)(e * 10.0) + (int)(add3(1.25, 2.5, 3) * 4.0);\n"
    "}\n"
)
WANT = 94


def prep_disk(disk_path, src_text):
    g = mkdisk._load_gen_builtin()
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    selected = list(g.FILES)
    for path, src in g.OPTIONAL:
        if os.path.exists(src):
            selected.append((path, src))
    for path, src in getattr(g, "PKG_FILES", []):
        selected.append((path, src))
    for path, src in selected:
        if not os.path.exists(src):
            continue
        with open(src, "rb") as fh:
            data = fh.read()
        top = path.strip("/").split("/")[0]
        if top not in dirs:
            dirs[top] = img.mkdir(root, top)
        first = img.write_file(data)
        img.dir_add(dirs[top], os.path.basename(path), 0x20, first, len(data))
    srcdir = img.mkdir(root, "src")
    data = src_text.encode()
    first = img.write_file(data)
    img.dir_add(srcdir, "CC.C", 0x20, first, len(data))
    img.finalize_fsinfo()
    with open(disk_path, "wb") as fh:
        fh.write(img.img)
    return img.verify()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4632)
    ap.add_argument("--wait", type=float, default=12.0)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_float_stage_")
    disk = os.path.join(stage, "disk.img")
    prep_disk(disk, SRC)
    qemu = qemu_driver.find_qemu()
    serial_path = os.path.join(a.out, "float-serial.txt")
    proc = sock = None
    try:
        proc, sock = qemu_driver.boot(qemu, a.iso, a.port, disk=disk, serial=serial_path)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path, timeout=120.0):
            raise RuntimeError("shell prompt never appeared")
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("guest shell prompt never appeared")

        def runcmd(cmd):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 1.0)
            time.sleep(a.wait)
            return qemu_driver.screen_text(sock)

        s1 = runcmd("/BIN/CC.CE /SRC/CC.C /BIN/F.CE")
        s2 = runcmd("/BIN/F.CE")
        with open(os.path.join(a.out, "float-screen.txt"), "w") as fh:
            fh.write("== compile ==\n%s\n\n== run ==\n%s\n" % (s1, s2))
        print(s1[-400:])
        print("----")
        print(s2[-400:])
        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=20)
        except Exception:
            qemu_driver.kill_qemu(proc)
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        try:
            sock.close()
        except Exception:
            pass
        import shutil
        shutil.rmtree(stage, ignore_errors=True)

    # check serial for the exit code of F.CE
    txt = open(serial_path, errors="replace").read()
    ok = ("exit(%d)" % WANT) in txt or ("code=%d" % WANT) in txt
    print("VERDICT:", "PASS" if ok else "FAIL", "(want exit %d)" % WANT)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
