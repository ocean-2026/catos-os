#!/usr/bin/env python3
"""cc_bootstrap_driver.py -- B1 self-hosting fixed-point driver (host side).

Drives ONE disposable QEMU guest to run the two-stage cc bootstrap inside the
freshly built ISO, then reads cc2.ce / cc3.ce back out of the staged FAT
disk image for the host-side size + md5 comparison done by verify_bootstrap.sh.

Pipeline:
  stage 1:  /bin/cc.ce   /SRC/CC.C /BIN/CC2.CE   (system compiler -> cc2)
  stage 2:  /BIN/CC2.CE  /SRC/CC.C /BIN/CC3.CE   (cc2 -> cc3)
  fixed point <=> cc2.ce and cc3.ce are byte-identical (size + md5 equal).

The disk image is rebuilt host-side from the same gen_builtin file list the
kernel seeds, then the self-host source is injected as /SRC/CC.C.  Only the
PID-spawned guest is killed; no other QEMU instance is touched.

usage:
  python3 tests/cc_bootstrap_driver.py --iso catos.iso --src cc.c \
      --out artifacts/.../stage [--port 4611] [--stage-wait 12]
"""
import argparse
import hashlib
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


def prep_disk(disk_path, src_path):
    """Rebuild a seeded FAT32 disk and inject /SRC/CC.C."""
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
        if top not in dirs:          # e.g. /docs, /samples: STD_DIRS 不建，按需建
            dirs[top] = img.mkdir(root, top)
        parent = dirs[top]
        first = img.write_file(data)
        img.dir_add(parent, os.path.basename(path), 0x20, first, len(data))

    with open(src_path, "rb") as fh:
        src_data = fh.read()
    srcdir = img.mkdir(root, "src")
    first = img.write_file(src_data)
    img.dir_add(srcdir, "CC.C", 0x20, first, len(src_data))

    img.finalize_fsinfo()
    os.makedirs(os.path.dirname(disk_path) or ".", exist_ok=True)
    with open(disk_path, "wb") as fh:
        fh.write(img.img)
    return len(src_data), img.verify()


def read_back(disk_path, name):
    """Return (bytes, size, md5) for a file anywhere under the root tree."""
    sys.path.insert(0, HERE)
    from fat32_list import Fat32
    fs = Fat32(disk_path)
    target = name.upper()
    for _full, _attr, sub, _size in fs.listdir(fs.root_clus):
        if not (_attr & 0x10):
            continue
        for full, attr, clus, size in fs.listdir(sub):
            if full.upper() == target:
                data = fs.read_file(clus, size)
                return data, size, hashlib.md5(data).hexdigest()
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--src", required=True, help="self-host compiler source (cc.c)")
    ap.add_argument("--out", required=True, help="host dir for cc2.ce/cc3.ce")
    ap.add_argument("--port", type=int, default=4611)
    ap.add_argument("--stage-wait", type=float, default=12.0)
    ap.add_argument("--keep-stage", action="store_true")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_qemu_stage_")
    disk = os.path.join(stage, "disk.img")

    src_size, errs = prep_disk(disk, args.src)
    print("disk staged: %s (source %d B, fs verify errs=%d)"
          % (disk, src_size, len(errs or [])))
    for e in (errs or []):
        print("  fs verify: %s" % e)

    qemu = qemu_driver.find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2

    proc = sock = None
    stage1 = stage2 = ""
    try:
        serial_path = os.path.join(args.out, "serial.txt")
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk, serial=serial_path)
        # wizard-first 会话先 Esc+Enter 退向导回文本 shell（T-2026-12-12-04），
        # 盲打 Ret 会被向导推进成真实安装；与 e3_regress / vprobe_regress 同序。
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path, timeout=120.0):
            raise RuntimeError("guest shell prompt never appeared (wizard escape failed)")
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("guest shell prompt never appeared")

        def runcmd(cmd):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 1.0)
            time.sleep(args.stage_wait)
            return qemu_driver.screen_text(sock)

        print("== stage 1: /bin/cc.ce /SRC/CC.C /BIN/CC2.CE ==")
        stage1 = runcmd("/bin/cc.ce /SRC/CC.C /BIN/CC2.CE")
        print(stage1[-400:])

        print("== stage 2: /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE ==")
        stage2 = runcmd("/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE")
        print(stage2[-400:])

        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=20)
        except Exception:
            qemu_driver.kill_qemu(proc)
    finally:
        # read back regardless of guest exit state
        rb_disk = qemu_driver.boot.staged_disk or disk
        for name in ("CC2.CE", "CC3.CE"):
            rb = read_back(rb_disk, name)
            if rb is None:
                print("readback: %s missing" % name)
                continue
            data, size, md5 = rb
            host = os.path.join(args.out, name.lower())
            with open(host, "wb") as fh:
                fh.write(data)
            print("readback: %s size=%d md5=%s" % (name, size, md5))
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        if not args.keep_stage:
            import shutil
            shutil.rmtree(stage, ignore_errors=True)

    # persist the guest screen logs for the evidence archive
    with open(os.path.join(args.out, "bootstrap-screen.txt"), "w") as fh:
        fh.write("== stage 1 ==\n%s\n\n== stage 2 ==\n%s\n" % (stage1, stage2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
