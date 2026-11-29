#!/usr/bin/env python3
"""P4-a registry 自检探针：四接口注册/注销/遍历/活跃口径（04-C2.4 A1/A2/A3）。

流程：起客人机 -> force_text 回文本控制台 -> 输入 `gui registry` -> 内核跑
registry_selftest -> 串口落盘 -> 解析 `GUI:reg-test` 行并断言：

  empty=0 n3=3 n16=16 overflow=0 n13=13 n16b=16 nend=0
  - 空表遍历 0 条；注册 3 回填 3；填满 16 后第 17 个注册被拒（overflow=0）；
  - 注销 3 剩 13；再补 3 回到 16；收尾全注销回到空表（探针无残留）。
  - 三种状态堆 inuse 差值一并贴出（inuse0/inuse3/inuse16/inuseR）。

用法: python3 tests/gui_registry_probe.py [iso]
证据落 artifacts/gui-p4a/。
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p4a")
os.makedirs(ART, exist_ok=True)
PORT = 4490

LINE_RE = re.compile(
    r"GUI:reg-test empty=(\d+) n3=(\d+) act1=(\d+) act2=(\d+) "
    r"active_cnt=(\d+) act3=(\d+) n16=(\d+) overflow=(\d+) "
    r"n13=(\d+) n16b=(\d+) nend=(\d+) inuse0=(\d+) inuse3=(\d+) "
    r"inuse16=(\d+) inuseR=(\d+)\s+(GUI:reg-test=(OK|FAIL))")

EXPECT = dict(n0=0, n3=3, act1=1, act2=1, active_cnt=1, act3=1,
              n16=16, overflow=0, n13=13, n16b=16, nend=0)


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found"); return 2
    serial = os.path.join(ART, "serial-registry.log")
    if os.path.exists(serial):
        os.remove(serial)

    proc, sock = boot(qemu, iso, PORT, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: prompt never appeared"); return 3
        type_text(sock, "gui registry")
        sendkey(sock, "ret", 1.0)
        time.sleep(4.0)
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        text = fh.read().decode("utf-8", "replace")

    m = LINE_RE.search(text)
    if not m:
        print("FAIL: missing GUI:reg-test line")
        for ln in text.splitlines():
            if "reg-test" in ln:
                print("  ", ln)
        return 4

    vals = dict(n0=int(m.group(1)), n3=int(m.group(2)),
                act1=int(m.group(3)), act2=int(m.group(4)),
                active_cnt=int(m.group(5)), act3=int(m.group(6)),
                n16=int(m.group(7)), overflow=int(m.group(8)),
                n13=int(m.group(9)), n16b=int(m.group(10)),
                nend=int(m.group(11)),
                inuse0=int(m.group(12)), inuse3=int(m.group(13)),
                inuse16=int(m.group(14)), inuseR=int(m.group(15)),
                flag=m.group(17))

    print("REGISTRY empty=%(n0)d n3=%(n3)d act1=%(act1)d act2=%(act2)d "
          "active_cnt=%(active_cnt)d act3=%(act3)d n16=%(n16)d "
          "overflow=%(overflow)d n13=%(n13)d n16b=%(n16b)d nend=%(nend)d" % vals)
    print("REGISTRY inuse0=%(inuse0)d inuse3=%(inuse3)d inuse16=%(inuse16)d "
          "inuseR=%(inuseR)d" % vals)
    print("REGISTRY delta_full=%d delta_reopen=%d" %
          (vals["inuse16"] - vals["inuse0"], vals["inuseR"] - vals["inuse0"]))

    ok = vals["flag"] == "OK"
    for k, want in EXPECT.items():
        if vals[k] != want:
            print("FAIL: %s=%d want %d" % (k, vals[k], want))
            ok = False

    print("REGISTRY result=%d" % (1 if ok else 0))
    return 0 if ok else 5


if __name__ == "__main__":
    sys.exit(main())
