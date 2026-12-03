#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.83 批3 探针：desk_default 圆角档 + 智能吸附 + 选择器持久化（需求 8）。

断言：
  R1 root 直属子块未声明 corner_radius 时取 desk_default（radius=16, mode=2）
  R2 智能吸附：贴左边缘 6px（≤8）的角降为方角；右侧角不受影响
  R3 关掉吸附后同位置不再贴边（阈值生效可关）
  R4 选择器三档：square -> shape_mode=0 且块 corner_mode=1；snap -> 2 且 on=1
  R5 `/etc/desk.cfg` 持久化：`round snap` 后重启 `round` 仍报 snap
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "round")
os.makedirs(OUT, exist_ok=True)
PORT = 4602
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note))


def kv(ln, key, default=None):
    m = re.search(r"\b%s=(\d+)" % re.escape(key), ln)
    return int(m.group(1)) if m else default


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def boot_once(port, serial):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("no qemu")
    if os.path.exists(serial):
        os.remove(serial)
    return q.boot(qemu, ISO, port, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])


def main():
    global ISO
    if len(sys.argv) > 1:
        ISO = os.path.abspath(sys.argv[1])

    serial1 = os.path.join(OUT, "round_boot1.serial.log")
    p, s = boot_once(PORT, serial1)
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        do(s, "gui rounds", 8.0)
        q.cmd(s, "screendump /tmp/round_mix.ppm", 2.0)
        do(s, "round snap", 1.2)          # 持久化：写 /etc/desk.cfg
        do(s, "round", 0.8)
        q.cmd(s, "screendump /tmp/round_snap.ppm", 2.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(2.0)

    ser = open(serial1, "r", errors="replace").read()

    def line(prefix):
        for ln in ser.splitlines():
            if ln.strip().startswith(prefix):
                return ln.strip()
        return ""

    md = line("ROUND:mode")
    df = line("ROUND:default")
    sn = line("ROUND:snap tl")
    ns = line("ROUND:nosnap")
    sq = line("ROUND:square")
    sm = line("ROUND:snapmode")

    check("R1 desk_default 继承（r16/mode2）",
          kv(df, "radius") == 16 and kv(df, "mode") == 2, df)
    check("R2 智能吸附：左贴边两角为方角", kv(sn, "tl") == 1 and kv(sn, "bl") == 1, sn)
    check("R2b 右角不受影响", kv(sn, "tr") == 0 and kv(sn, "br") == 0, sn)
    check("R3 关吸附后不贴边", kv(ns, "tl") == 0, ns)
    check("R4 直角档可选择", kv(sq, "mode") == 0, sq)
    check("R4b 智能吸附档可选择且吸附打开",
          kv(sm, "mode") == 2 and kv(sm, "on") == 1, sm)

    # 第二次启动读 /etc/desk.cfg，确认持久化
    serial2 = os.path.join(OUT, "round_boot2.serial.log")
    p2, s2 = boot_once(PORT + 1, serial2)
    try:
        if enter_shell(s2):
            do(s2, "clear", 0.4)
            do(s2, "round", 1.2)
    finally:
        try:
            do(s2, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p2)
        time.sleep(1.5)
    ser2 = open(serial2, "r", errors="replace").read()
    check("R5 /etc/desk.cfg 重启后仍为智能吸附", "round: snap" in ser2,
          [l for l in ser2.splitlines() if "round:" in l][-1:])

    total = len(results)
    ok = sum(1 for _, g in results if g)
    print("\ngui_round_probe: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
