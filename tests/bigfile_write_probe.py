#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""bigfile_write_probe.py -- guest-side large-file write test (no cc involved).

目的：把"cc 的 save_image 分块追加写"和"内核大文件写"分开。
做法：盘里注入一份 132,695 B 的 /SRC/CC.C（prep_disk 默认行为），
      guest 里用 shell 的 `cp` 把它复制三份（/TMP、/BIN 各若干），
      关机后从 **QEMU 实际打开的 stage 盘** 回读，与源逐字节比对。

判读：
  * 三份全部 132,695 B 且 md5 == 源  => 内核大文件写正常，半截问题在 cc 的 append 链
  * 有任一份被截断             => 内核大文件写在中途死，cc 只是受害者
  * 三份长度互不相同            => 确定性/竞态问题（写入位置随运行变化）

用法：
  python3 tests/bigfile_write_probe.py --iso kernel_v25/catos.iso \
          --src kernel_v25/extapp/cc.c --out /tmp/bigwrite --port 4721
"""

import argparse
import hashlib
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import qemu_driver  # noqa: E402
import cc_bootstrap_driver as drv  # noqa: E402

TARGETS = [
    ("/TMP/B1.C", "B1.C"),
    ("/TMP/B2.C", "B2.C"),
    ("/BIN/B3.C", "B3.C"),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4721)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    qemu = qemu_driver.find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2

    with open(args.src, "rb") as fh:
        src = fh.read()
    src_md5 = hashlib.md5(src).hexdigest()
    print("source: %d B md5=%s" % (len(src), src_md5))

    stage = tempfile.mkdtemp(prefix="catos_bigwrite_")
    disk = os.path.join(stage, "disk.img")
    n, errs = drv.prep_disk(disk, args.src)
    print("disk staged: injected source %d B, errs=%s" % (n, errs))

    proc = sock = None
    try:
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk,
                                      serial=os.path.join(args.out, "bigwrite.serial"))
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt never appeared")
        qemu_driver.clear_screen(sock)
        for path, _name in TARGETS:
            qemu_driver.type_text(sock, "cp /SRC/CC.C %s" % path, 0.02)
            qemu_driver.sendkey(sock, "ret", 1.5)
        time.sleep(3)
        qemu_driver.type_text(sock, "ls /TMP", 0.02)
        qemu_driver.sendkey(sock, "ret", 2.0)
        print("guest screen tail:\n%s" % qemu_driver.screen_text(sock)[-600:])

        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        for _ in range(30):
            if proc.poll() is not None:
                break
            time.sleep(1)
    finally:
        if proc is not None and proc.poll() is None:
            qemu_driver.kill_qemu(proc)

    rb_disk = qemu_driver.boot.staged_disk or disk
    print("readback disk: %s" % rb_disk)
    lines = []
    ok_all = True
    for _path, name in TARGETS:
        r = drv.read_back(rb_disk, name)
        if r is None:
            print("%-6s MISSING" % name)
            lines.append("%s MISSING" % name)
            ok_all = False
            continue
        data, size, md5 = r
        full = (size == len(src) and md5 == src_md5)
        prefix = src.startswith(data) if size < len(src) else False
        print("%-6s size=%d md5=%s full=%s prefix_of_src=%s"
              % (name, size, md5, full, prefix))
        lines.append("%s size=%d md5=%s full=%s prefix=%s" % (name, size, md5, full, prefix))
        ok_all = ok_all and full

    verdict = "large file write OK (kernel fine; blame cc append)" if ok_all \
        else "large file write TRUNCATED (kernel write path)"
    print("VERDICT: %s" % verdict)
    with open(os.path.join(args.out, "bigwrite-result.txt"), "w") as fh:
        fh.write("source size=%d md5=%s\n" % (len(src), src_md5))
        fh.write("\n".join(lines) + "\n")
        fh.write("VERDICT: %s\n" % verdict)
    return 0 if ok_all else 1


if __name__ == "__main__":
    sys.exit(main())
