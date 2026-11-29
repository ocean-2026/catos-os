#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gui_scroll_residue.py -- P3b 滚动残影取证（终端 scrollback 上翻）。

两个独立 guest：
  * bottom：`gui scroll-residue bottom`，30 行 echo 贴底跟随；
  * up：    `gui scroll-residue up`，同种子后滚轮上翻两格。

取证口径（护栏 ② 滚动残影）：
  1. 串口 SCROLL:residue 证明 up 帧 top < bottom 帧 top（确实上翻）；
  2. 终端体块区域 up/bottom 两帧存在像素差（滚动后内容按新偏移重绘，
     若脏位失效不重绘，两帧将逐像素相同，diff=0）；
  3. 严格「旧文本行残留在新位置」逐行比对留待下一批滚动内容可区分后补；
     本批先留帧与串口证据于 artifacts/gui-p3b/scroll-residue.*。

退出码：0 通过；1 断言失败；2 取证失败。
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, kill_qemu, force_text,
                         wait_for_prompt, type_text, sendkey, cmd)
import gui_pixel_assert as pa  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "gui-p3b")
os.makedirs(ART, exist_ok=True)

# 终端根块级联 (8,8) 384x448；体块 = root 内 pad4 + 标题24 + gap4。
T_WIN_W = 384
T_BODY_H = 392
BX, BY = 8, 8
BODY_X = BX + 4
BODY_Y = BY + 4 + 24 + 4
BODY_W = T_WIN_W - 8
BODY_H = T_BODY_H
TOL = 10


def shoot(sock, ppm, png):
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    ok = os.path.exists(ppm) and os.path.getsize(ppm) > 0
    if ok and png:
        try:
            from PIL import Image
            Image.open(ppm).convert("RGB").save(png)
        except Exception:
            png = None
    return ok


def run_case(mode, port):
    serial = os.path.join(ART, "serial-scroll-%s.log" % mode)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    proc, sock = boot(qemu, ISO, port, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                  "-serial", "file:" + serial])
    try:
        force_text(sock, settle=10.0)
        if not wait_for_prompt(sock, timeout=90):
            return None, None, "prompt never appeared"
        type_text(sock, "gui scroll-residue " + mode)
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        ppm = os.path.join(ART, "scroll-%s.ppm" % mode)
        png = os.path.join(ART, "scroll-%s.png" % mode)
        if not shoot(sock, ppm, png):
            return None, serial, "screendump no PPM"
        txt = open(serial, encoding="utf-8", errors="replace").read()
        return ppm, txt, None
    finally:
        kill_qemu(proc)
        time.sleep(1)


def parse_scroll(txt, tag):
    m = re.search(r"SCROLL:residue %s top=(\d+) total=(\d+) follow=(\d+)" % tag, txt)
    if not m:
        return None
    return {"top": int(m.group(1)), "total": int(m.group(2)),
            "follow": int(m.group(3))}


def main():
    bottom_ppm, bottom_txt, err = run_case("bottom", 4711)
    if err:
        print("ERROR bottom: %s" % err)
        return 2
    up_ppm, up_txt, err = run_case("up", 4712)
    if err:
        print("ERROR up: %s" % err)
        return 2

    b = parse_scroll(bottom_txt, "bottom")
    u = parse_scroll(up_txt, "up")
    print("bottom=%s" % b)
    print("up=%s" % u)

    problems = []
    if not b or not u:
        problems.append("SCROLL:residue serial line missing")
    else:
        if not (u["top"] < b["top"]):
            problems.append("up top=%d not < bottom top=%d" % (u["top"], b["top"]))
        elif b["top"] >= 6 and u["top"] != b["top"] - 6:
            problems.append("scroll delta=%d, expected 6 (two wheels x 3 rows)"
                            % (b["top"] - u["top"]))

    diff = 0
    total = 0
    if bottom_ppm and up_ppm:
        bp = pa.Ppm(bottom_ppm)
        up = pa.Ppm(up_ppm)
        for y in range(BODY_Y, min(BODY_Y + BODY_H, up.h)):
            for x in range(BODY_X, min(BODY_X + BODY_W, up.w)):
                total += 1
                a = up.px(x, y)
                c = bp.px(x, y)
                if any(abs(a[k] - c[k]) > TOL for k in range(3)):
                    diff += 1
        print("body region total=%d diff(up vs bottom)=%d" % (total, diff))
        if diff == 0:
            problems.append("body region identical up vs bottom: scroll did not repaint")

    if problems:
        for p in problems:
            print("FAIL:", p)
        print("SCROLL_RESIDUE_RESULT 0")
        return 1

    print("SCROLL_RESIDUE_RESULT 1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
