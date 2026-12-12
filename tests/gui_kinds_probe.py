#!/usr/bin/env python3
"""P5 门禁：kind 元数据单表完整性（k_inst_kinds[]）。

判据（`gui rtest` 探针末尾的 kinds_selfcheck()，串口）：
  KINDS:ok n=<n> miss=<m>
  要求 m==0 且 n==INST_KIND_MAX-1（当前 6）；串口不得出现 `KINDS:missing`。
漏填一个 [INST_KIND_X] 表项时，C 的 designated initializer 不报错，只有这里会红。

用法: python3 tests/gui_kinds_probe.py [iso]
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from evid import evid_path  # noqa: E402
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p5")
os.makedirs(ART, exist_ok=True)
PORT = 4494
WANT_N = 7   # INST_KIND_MAX - 1（TERM/FM/BR/NP/IM/SET + TM 任务管理器）

OK_RE = re.compile(r"KINDS:ok n=(\d+) miss=(\d+)")


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found")
        return 2
    serial = evid_path(os.path.join(ART, "serial-kinds.log"))
    if os.path.exists(serial):
        os.remove(serial)

    proc, sock = boot(qemu, iso, PORT, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: prompt never appeared")
            return 3
        type_text(sock, "gui registry")
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        text = fh.read().decode("utf-8", "replace")

    ok = True
    miss_lines = [ln for ln in text.splitlines() if "KINDS:missing" in ln]
    if miss_lines:
        for ln in miss_lines:
            print("FAIL:", ln)
        ok = False
    rows = OK_RE.findall(text)
    if not rows:
        print("FAIL: no KINDS:ok line")
        return 4
    n, miss = (int(x) for x in rows[-1])
    if miss != 0:
        print("FAIL miss=%d want 0" % miss); ok = False
    if n != WANT_N:
        print("FAIL n=%d want %d (表项数与 kind 空间不符)" % (n, WANT_N)); ok = False
    print("KINDS ok n=%d miss=%d (want n=%d)" % (n, miss, WANT_N))
    print("RESULT=" + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
