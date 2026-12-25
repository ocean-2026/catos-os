#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""links_argv_probe.py -- isolate whether empty argv is length- or colon-triggered.

Boots CatOS with the injected Links ELF, runs a couple of representative
command lines and dumps the shell/loader [SHARG]/[LDARG] serial snapshots.

Usage:
  python3 tests/links_argv_probe.py --iso kernel_v25/catos.iso \
      --elf-path /home/user/wt/links-port/kernel_v25/extapp/bin/links-musl.elf \
      --out artifacts/linux-elf/20261225-links-argv
"""
import argparse
import os
import shutil
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver  # noqa: E402
from linux_elf_probe import prep_disk  # noqa: E402

CMDS = [
    "/bin/links-musl.elf -dump AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
    "/bin/links-musl.elf -dump http://10.0.2.2:8123/test.html",
    "/bin/links-musl.elf -dump /TEST.HTML",
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--elf-path", required=True)
    ap.add_argument("--elfname", default="links-musl.elf")
    ap.add_argument("--port", type=int, default=4732)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_argv_")
    disk = os.path.join(stage, "disk.img")
    elf_bytes = open(args.elf_path, "rb").read()
    prep_disk(disk, elf_bytes, None, elfname=args.elfname)
    print("staged /bin/%s (%d B)" % (args.elfname, len(elf_bytes)))

    proc = sock = None
    try:
        serial_path = os.path.join(args.out, "serial.txt")
        proc, sock = qemu_driver.boot(
            qemu_driver.find_qemu(), args.iso, args.port, disk=disk,
            serial=serial_path)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path,
                                            timeout=120.0):
            raise RuntimeError("shell prompt never appeared")
        qemu_driver.force_text(sock)
        qemu_driver.wait_for_prompt(sock, 90)

        for c in CMDS:
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, c, 0.03)
            qemu_driver.sendkey(sock, "ret", 1.0)
            time.sleep(5.0)
            qemu_driver.wait_for_prompt(sock, 20)
        time.sleep(1.0)
        open(os.path.join(args.out, "screen.txt"), "w").write(
            qemu_driver.screen_text(sock))
        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=15)
        except Exception:
            qemu_driver.kill_qemu(proc)
        return 0
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
