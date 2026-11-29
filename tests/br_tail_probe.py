#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""br_tail_probe.py -- 浏览器地址栏「长文本 -> 短文本」旧尾零残留帧差验收。

探针 ``gui brcase tail``（chrome.c 夹具，非运行期路径）：
  1. 样本页起浏览器；地址栏键入一条长文本，出一帧；
  2. 清空改写为短文本 ``ab``，再出一帧；串口回打两帧地址栏块与工具栏行矩形。

宿主对最终（短文本）帧 screendump，在「短文本右缘 -> 工具栏行右缘」的条带内
逐像素比对工具栏底色：旧长文本尾部必须零残留（非底色像素数 = 0）。
另校验长文本右缘确实越过被检区左界（否则本帧差不构成有效对照）。

usage:
    python3 tests/br_tail_probe.py [catos.iso]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (find_qemu, boot, kill_qemu, force_text,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)

REPO = os.path.dirname(HERE)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p3b")
os.makedirs(ART, exist_ok=True)
SERIAL = os.path.join(ART, "br-tail-serial.log")
PPM = os.path.join(ART, "br-tail-short.ppm")
PNG = os.path.join(ART, "br-tail-short.png")
PORT = int(os.environ.get("BR_TAIL_MON", "4581"))
TOL = 10


def parse_rects(text):
    out = {}
    m = re.search(r"BR:tail-long len=(\d+) ab=(\d+),(\d+),(\d+),(\d+) "
                  r"bar=(\d+),(\d+),(\d+),(\d+)", text)
    if m:
        g = list(map(int, m.groups()))
        out["long"] = {"len": g[0], "ab": g[1:5], "bar": g[5:9]}
    m = re.search(r"BR:tail-short len=(\d+) ab=(\d+),(\d+),(\d+),(\d+)", text)
    if m:
        g = list(map(int, m.groups()))
        out["short"] = {"len": g[0], "ab": g[1:5]}
    return out


def close(a, b, tol=TOL):
    return all(abs(a[k] - b[k]) <= tol for k in range(3))


def main():
    iso = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ISO)
    qemu = find_qemu(None)
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2

    if os.path.exists(SERIAL):
        os.remove(SERIAL)
    for f in (PPM, PNG):
        if os.path.exists(f):
            os.remove(f)

    proc = sock = None
    try:
        proc, sock = boot(qemu, iso, PORT,
                          extra_args=["-smp", "1", "-cpu", "qemu32",
                                       "-vga", "vmware",
                                       "-serial", "file:" + SERIAL])
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("FAIL: shell prompt never appeared")
            return 3

        type_text(sock, "gui brcase tail")
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)

        hmp = cmd(sock, "screendump %s" % PPM, 1.0)
        if hmp.strip():
            print("hmp:", hmp.strip()[:200])
        deadline = time.time() + 10.0
        while time.time() < deadline:
            if os.path.exists(PPM) and os.path.getsize(PPM) > 0:
                break
            time.sleep(0.3)
        if not (os.path.exists(PPM) and os.path.getsize(PPM) > 0):
            print("FAIL: screendump produced no PPM")
            return 4

        text = open(SERIAL, "rb").read().decode("utf-8", "replace")
        rec = parse_rects(text)
        if "long" not in rec or "short" not in rec:
            print("FAIL: probe rects missing:", rec)
            return 5

        long_ab = rec["long"]["ab"]
        bar = rec["long"]["bar"]
        short_ab = rec["short"]["ab"]
        lx, ly, lw, lh = long_ab
        bx, by, bw, bh = bar
        sx, sy, sw, sh = short_ab
        long_len = rec["long"]["len"]
        short_len = rec["short"]["len"]

        import gui_pixel_assert as pa
        ppm = pa.Ppm(PPM)

        # 工具栏底色取行内右侧未被长文本覆盖的干净像素。
        bg = ppm.px(bx + bw - 4, by + bh // 2)

        # 地址块几何在纯文本变更后不重排（脏位只带 paint），块宽是冻结值；
        # 长文本视觉右缘按 ASCII 8px 步进估算，覆盖判定以此为准。
        CHAR_ADV = 8
        long_visual_right = lx + CHAR_ADV * long_len

        # 被检条带：短文本右缘（留 4px 避开输入光标竖线）-> 长文本视觉右缘；
        # 上下各留 2px 避描边。超出长文本右缘的区段本来就是干净底色，不计入。
        x0 = sx + sw + 4
        x1 = min(bx + bw, long_visual_right)
        y0 = by + 2
        y1 = by + bh - 2
        residue = 0
        for y in range(y0, y1):
            for x in range(x0, x1):
                if not close(ppm.px(x, y), bg):
                    residue += 1

        coverage = long_len > short_len and long_visual_right > x0

        print("long ab=(%d,%d,%d,%d) len=%d visual_right=%d"
              % (lx, ly, lw, lh, long_len, long_visual_right))
        print("short ab=(%d,%d,%d,%d) len=%d" % (sx, sy, sw, sh, short_len))
        print("bar=(%d,%d,%d,%d) bg=%s region x=[%d,%d) y=[%d,%d)"
              % (bx, by, bw, bh, bg, x0, x1, y0, y1))
        print("residue_non_bg=%d" % residue)

        ok = residue == 0 and coverage
        step = lambda name, good, note="": print("%-4s %-36s %s"
              % ("PASS" if good else "FAIL", name, note))
        step("long text reached inspected strip", coverage,
             "visual_right=%d region_left=%d" % (long_visual_right, x0))
        step("old tail zero residue after shorten", residue == 0,
             "residue=%d expect=0" % residue)

        # 留存 PNG。
        try:
            from PIL import Image
            Image.open(PPM).convert("RGB").save(PNG)
        except Exception:
            pass

        return 0 if ok else 1
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
