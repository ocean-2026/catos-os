#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""links_local_probe.py -- Links musl (ET_EXEC or PIE) local `-dump /TEST.HTML`.

Injects the Links ELF plus a small local HTML page at `/TEST.HTML`, runs
`/bin/<elfname> -dump /TEST.HTML`, and asserts the rendered page text and a
clean `exit(0)`.  This is the argv / loader regression: a too-small initial
stack frame previously clobbered the longest argv[2] leading to
"URL expected after -dump" / "Unknown option?".

Usage:
  python3 tests/links_local_probe.py --iso kernel_v25/catos.iso \
      --elf-path /path/links-musl.elf --elfname links-musl.elf \
      --out artifacts/linux-elf/20261225-links-local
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

TEST_HTML = """<!DOCTYPE html>
<html><head><title>Links Probe Heading</title></head>
<body>
<h1>Links Probe Heading</h1>
<p>This is a paragraph with an entity: &amp; &lt; &gt; &quot;quoted&quot;.</p>
<table>
<tr><td>Col A</td><td>Col B</td></tr>
<tr><td>one</td><td>two</td></tr>
</table>
</body></html>
"""

EXPECT_DEFAULT = "Links Probe Heading,Col A,Col B"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--elf-path", required=True)
    ap.add_argument("--elfname", default="links-musl.elf")
    ap.add_argument("--expect", default=EXPECT_DEFAULT)
    ap.add_argument("--port", type=int, default=4733)
    ap.add_argument("--run-wait", type=float, default=10.0)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_links_local_")
    disk = os.path.join(stage, "disk.img")
    elf_bytes = open(args.elf_path, "rb").read()
    prep_disk(disk, elf_bytes, ("TEST.HTML", TEST_HTML.encode()),
              elfname=args.elfname)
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

        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/%s -dump /TEST.HTML" % args.elfname, 0.03)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(args.run_wait)
        txt = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "screen.txt"), "w").write(txt)
        print("--- screen tail ---")
        print(txt[-1600:])

        expect = [e for e in args.expect.split(",") if e]
        missing = [m for m in expect if m not in txt]
        # exit(0) reported by the shell after the task terminates cleanly.
        if "exit(0)" not in txt:
            missing.append("exit(0)")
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
        return 0 if not missing else 1
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
