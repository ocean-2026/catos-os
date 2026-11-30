#!/usr/bin/env python3
"""P4-c-1 收尾门禁：任务栏按钮去重 / 无死按钮 / 图片按钮可点击。

背景（407b5d5 引入的两个缺陷）：记事本既被 registry 投影、又被私有兜底扫一遍 →
两个 "notepad" 按钮；图片查看器因 tb_kind_from_reg 漏 INST_KIND_IM → kind=0 →
名字落 "?" 且点击无分支。

判据（`gui tbdedup` 探针，串口）：
  TB:dedup np=<n> im=<n> unknown=<n> click_im=<0|1> result=<0|1>
  要求 np==1（不许重复）、im==1（必须有且只有一个图片按钮）、unknown==0（无 "?" 死按钮）、
  click_im==1（点该按钮后 inst_active()->kind == INST_KIND_IM）。
同时文本扫描：dump 行内不得出现 `TB:entry kind=?`。

用法: python3 tests/gui_taskbar_dedup.py [iso]
证据落 artifacts/gui-p4c/。
"""
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tests"))
from evid import evid_path  # noqa: E402  §4.3
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p4c")
os.makedirs(ART, exist_ok=True)
PORT = 4493

DEDUP_RE = re.compile(r"TB:dedup np=(\d+) im=(\d+) unknown=(\d+) click_im=(\d+) result=(\d+)")


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found")
        return 2
    serial = evid_path(os.path.join(ART, "serial-tbdedup.log"))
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
        type_text(sock, "gui mw tbdedup")
        sendkey(sock, "ret", 1.0)
        time.sleep(5.0)
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        text = fh.read().decode("utf-8", "replace")

    dedup = [ln for ln in text.splitlines() if "TB:dedup" in ln]
    if not dedup:
        print("FAIL: no TB:dedup line")
        return 4
    m = DEDUP_RE.search(dedup[-1])
    if not m:
        print("FAIL: malformed line:", dedup[-1])
        return 5
    np_, im, unk, click_im, res = (int(x) for x in m.groups())

    ok = True
    if np_ != 1:
        print("FAIL np=%d want 1 (重复记事本按钮)" % np_); ok = False
    if im != 1:
        print("FAIL im=%d want 1 (图片按钮缺失或重复)" % im); ok = False
    if unk != 0:
        print("FAIL unknown=%d want 0 (出现 kind=? 死按钮)" % unk); ok = False
    if click_im != 1:
        print("FAIL click_im=%d want 1 (图片按钮点了不聚焦)" % click_im); ok = False
    if "TB:entry kind=?" in text:
        print("FAIL: dump 里出现 TB:entry kind=?")
        ok = False
    if res != 1:
        print("FAIL result=%d want 1" % res); ok = False

    for ln in [x for x in text.splitlines() if "TB:entry" in x][-8:]:
        print("  ", ln)
    print("%s np=%d im=%d unknown=%d click_im=%d" %
          ("PASS" if ok else "FAIL", np_, im, unk, click_im))
    print("RESULT=" + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
