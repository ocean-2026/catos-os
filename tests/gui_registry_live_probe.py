#!/usr/bin/env python3
"""P4-b registry 产品路径取证探针：term 开/聚焦/注销在 registry 上的投影。

流程：起客人机 -> 文本控制台输入 `gui rtest` -> 内核自建帧、开 2 终端、聚焦 idx1，
依次三趟 dump（`REG:live`，由 inst_iterate 回填）：

  R1 开 2 终端并聚焦 idx1：n=2，active=第二条 inst_id，全表 active=1 恰一条；
  R2 关闭 idx1：n=1，active=剩余第一条 inst_id（focus 移交经 gui_focus_set）；
  R3 关闭 idx0：n=0，active=0（空表清钩子）。

断言口径（04-C3.1 / 04-C3.3 / 04-C4.1）：遍历计数 inst_iterate 与 inst_active()
一致；注销后记录从遍历结果消失；关闭当前焦点后 active 落到下一个在跑实例。

用法: python3 tests/gui_registry_live_probe.py [iso]
证据落 artifacts/gui-p4b/。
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
ART = os.path.join(REPO, "artifacts", "gui-p4b")
os.makedirs(ART, exist_ok=True)
PORT = 4491

LINE_RE = re.compile(r"REG:live n=(\d+) active=(\d+)(.*)")
ENT_RE = re.compile(r"id=(\d+) kind=(\d+) active=(\d+) title=(.*)")


def parse(line):
    m = LINE_RE.search(line)
    if not m:
        return None
    n = int(m.group(1))
    active = int(m.group(2))
    ents = []
    for chunk in m.group(3).split("|"):
        em = ENT_RE.search(chunk)
        if em:
            ents.append(dict(id=int(em.group(1)), kind=int(em.group(2)),
                             active=int(em.group(3)), title=em.group(4).strip()))
    return dict(n=n, active=active, ents=ents)


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else ISO
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu not found"); return 2
    serial = os.path.join(ART, "serial-rlive.log")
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
        type_text(sock, "gui rtest")
        sendkey(sock, "ret", 1.0)
        time.sleep(5.0)
    finally:
        kill_qemu(proc)

    with open(serial, "rb") as fh:
        text = fh.read().decode("utf-8", "replace")

    lines = [ln for ln in text.splitlines() if "REG:live" in ln]
    if len(lines) < 3:
        print("FAIL: expect 3 REG:live lines, got", len(lines))
        for ln in lines:
            print("  ", ln)
        return 4

    r1, r2, r3 = (parse(x) for x in lines[:3])
    ok = True

    # R1: 两条登记，active 命中其中一条，active=1 恰一条。
    if r1["n"] != 2:
        print("FAIL R1 n=%d want 2" % r1["n"]); ok = False
    act1 = [e for e in r1["ents"] if e["active"] == 1]
    if len(act1) != 1:
        print("FAIL R1 active_cnt=%d want 1" % len(act1)); ok = False
    if r1["active"] == 0 or not any(e["id"] == r1["active"] for e in r1["ents"]):
        print("FAIL R1 active=%d not in registry" % r1["active"]); ok = False

    # R2: 关 idx1 后剩一条，active 落到剩余那条。
    if r2["n"] != 1:
        print("FAIL R2 n=%d want 1" % r2["n"]); ok = False
    if r2["ents"] and r2["active"] != r2["ents"][0]["id"]:
        print("FAIL R2 active=%d != remaining %d" %
              (r2["active"], r2["ents"][0]["id"])); ok = False
    if r2["ents"] and r2["ents"][0]["active"] != 1:
        print("FAIL R2 remaining not active=1"); ok = False

    # R3: 全关，空表 active=0。
    if r3["n"] != 0 or r3["active"] != 0:
        print("FAIL R3 n=%d active=%d want 0/0" % (r3["n"], r3["active"])); ok = False

    for tag, r in (("R1", r1), ("R2", r2), ("R3", r3)):
        print("%s n=%d active=%d ents=%s" %
              (tag, r["n"], r["active"],
               [(e["id"], e["kind"], e["active"], e["title"]) for e in r["ents"]]))

    print("RLIVE result=%d" % (1 if ok else 0))
    return 0 if ok else 5


if __name__ == "__main__":
    sys.exit(main())
