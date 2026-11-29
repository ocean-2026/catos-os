#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""P1b 半出屏（x<0）实机取证探针：`gui offscreen before|after`。

复用真实记事本实例（kernel 侧 gui_notepad_open），经真实注入路径
gui_inject_press/move/release 把窗口从 x>=0 拖到 x=-120。两个独立 guest：

  * before：窗口在屏内（x>=0），screendump 留存；
  * after：左缘出屏（x<0），screendump 留存，并回读命中探针——
    被裁左段（屏外）未命中（hit_out=0），屏内右段仍命中（hit_in!=0）。

不改动既有门禁断言语义；本脚本为 P1b 新增独立取证入口。
产出落 artifacts/gui-p1b/。
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p1b")
VPROBE_DISK = os.path.join(HERE, "qemu_disk_vprobe.img")
os.makedirs(ART, exist_ok=True)

KV = re.compile(r"(\w+)=(-?\d+)")


def _s32(v):
    return v - (1 << 32) if v >= (1 << 31) else v


def parse_offscreen(txt):
    for ln in txt.splitlines():
        if "GUI:offscreen" in ln:
            kv = {k: int(v) for k, v in KV.findall(ln)}
            for k in ("x", "y", "ox", "oy"):
                if k in kv:
                    kv[k] = _s32(kv[k])
            return kv, ln
    return {}, ""


def shoot(sock, ppm):
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(sock, "screendump " + ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        raise RuntimeError("screendump produced no PPM: " + ppm)
    png = ppm[:-4] + ".png"
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    except Exception:
        png = None
    return ppm, png


def run_case(mode, port):
    serial = os.path.join(ART, "serial-offscreen-%s.log" % mode)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu(None)
    proc, sock = q.boot(qemu, ISO, port, disk=VPROBE_DISK,
                        extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                    "-serial", "file:" + serial])
    try:
        q.force_text(sock, settle=10)
        if not q.wait_for_prompt(sock, timeout=90):
            raise RuntimeError("no shell prompt (%s)" % mode)
        q.type_text(sock, "gui offscreen " + mode, 0.05)
        q.sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        txt = open(serial, "r", encoding="utf-8", errors="replace").read()
        kv, line = parse_offscreen(txt)
        print("  [%s] %s" % (mode, line))
        ppm = os.path.join(ART, "offscreen-%s.ppm" % mode)
        shoot(sock, ppm)
        return kv, line
    finally:
        q.kill_qemu(proc)


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "both"
    before, bline = ({}, "") if mode != "before" and mode != "both" else run_case("before", 4571)
    after, aline = ({}, "") if mode != "after" and mode != "both" else run_case("after", 4572)

    problems = []
    if mode in ("before", "both") and not before:
        problems.append("before: no GUI:offscreen line")
    if mode in ("after", "both") and not after:
        problems.append("after: no GUI:offscreen line")

    if before and before.get("x") is None:
        problems.append("before: missing x")
    if after:
        if after.get("x", 1) >= 0:
            problems.append("after: x=%s not <0" % after.get("x"))
        if after.get("hit_out", -1) != 0:
            problems.append("after: clipped segment still hit (hit_out=%s)"
                            % after.get("hit_out"))
        if after.get("hit_in", 0) == 0:
            problems.append("after: visible segment not hit (hit_in=0)")

    print("BEFORE", before)
    print("AFTER ", after)
    if problems:
        for p in problems:
            print("FAIL:", p)
        return 1
    print("OFFSCREEN_RESULT 1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
