#!/usr/bin/env python3
"""P3-c2 clip 栈去上限探针驱动。

起客人机 -> 文本控制台 -> `gui cap2-clip-deep`（内核侧建 16 层 OVF_CLIP
嵌套，叶子标记色越出最外层）-> 串口断言：depth>=16、窗外无泄漏、内层可见。
证据落 artifacts/gui-p3e/。
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey)

ART = os.path.join(REPO, "artifacts", "gui-p3e")
os.makedirs(ART, exist_ok=True)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
PORT = 4483


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2
    serial = os.path.join(ART, "serial-clip-deep.log")
    if os.path.exists(serial):
        os.remove(serial)
    scratch = os.environ.get(
        "SCRATCH_IMG",
        "/home/user/work/artifacts/gui-blocks/samples/gui-samples.img")
    disk = scratch if os.path.exists(scratch) else None
    proc, sock = boot(qemu, iso, PORT, disk=disk,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: shell prompt never appeared")
            return 3
        type_text(sock, "gui cap2-clip-deep")
        sendkey(sock, "ret", 1.0)
        time.sleep(4.0)
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        text = fh.read().decode("utf-8", "replace")

    line = next((ln for ln in text.splitlines()
                 if "clip-deep" in ln and "depth=" in ln), "")
    print("RAW:", line)
    m = re.search(r"depth=(\d+).*?leak=(\d+).*?inner=(\d+).*?result=(\d+)", line)
    if not m:
        print("FAIL: clip-deep serial line not found")
        return 4
    depth, leak, inner, result = (int(m.group(i)) for i in range(1, 5))
    ok = depth >= 16 and leak == 0 and inner == 1 and result == 1
    print("depth=%d leak=%d inner=%d result=%d" % (depth, leak, inner, result))
    print("RESULT=%s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 5


if __name__ == "__main__":
    sys.exit(main())
