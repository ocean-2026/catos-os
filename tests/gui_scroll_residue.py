#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gui_scroll_residue.py -- P3b 滚动残影取证（终端 scrollback 上翻）。

boot 序列对齐 gui_pixel_regress.py：控制台提示符 -> 单条 shell 命令
`gui scroll-residue bottom|up`（主流程 con_request_mode(VBE24) 切图形面 +
gui_begin + demo_build）-> settle -> screendump。**产物必须 800x600**，
否则判 ERROR（640x400 是控制台假帧，不得当 PASS）。

两条断言：
  1. 模型侧（串口）：编号行 L01..L30；dump 全部逻辑行文本，核对 up 帧
     顶部/底部行归属区间，旧编号不得残留在不应出现的位置。
  2. 像素侧（PPM + DMG damage 集合）：damage 矩形带内 diff>0（确实重绘），
     带外 diff==0（无残影外溢）。坐标以串口 dump 的块矩形 / DMG 矩形为准。

退出码：0 GREEN；1 断言失败；2 取证失败（含非 800x600 假帧）。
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
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        return False
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
    except Exception:
        pass
    return True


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
        time.sleep(8.0)
        ppm = os.path.join(ART, "scroll-%s.ppm" % mode)
        png = os.path.join(ART, "scroll-%s.png" % mode)
        if not shoot(sock, ppm, png):
            return None, serial, "screendump no PPM"
        txt = open(serial, encoding="utf-8", errors="replace").read()
        return ppm, txt, None
    finally:
        kill_qemu(proc)
        time.sleep(1)


def parse_residue(txt, tag):
    hdr = re.search(r"SCROLL:residue %s top=(\d+) total=(\d+) follow=(\d+)"
                    r"(?: rect x=(\d+) y=(\d+) w=(\d+) h=(\d+))?" % tag, txt)
    lines = {}
    for m in re.finditer(r"SCROLL:residue line=(\d+) text=(.*)", txt):
        lines[int(m.group(1))] = m.group(2).strip()
    if not hdr:
        return None, lines
    d = {"top": int(hdr.group(1)), "total": int(hdr.group(2)),
         "follow": int(hdr.group(3))}
    if hdr.group(4):
        d["rect"] = tuple(int(hdr.group(i)) for i in range(4, 8))
    return d, lines


def parse_dmg(txt, tag=None):
    """返回 (rects, area)。给 tag 时取该 SCROLL:residue 头之前最近一条 DMG；
    否则取最后一条。"""
    rects, area = [], None
    dmg_iter = list(re.finditer(r"DMG: rects=(\d+)(.*?) area=(\d+)", txt))
    if tag:
        hdr = re.search(r"SCROLL:residue %s " % tag, txt)
        if hdr:
            prior = [m for m in dmg_iter if m.start() < hdr.start()]
            dmg_iter = prior[-1:] if prior else []
    for m in dmg_iter:
        area = int(m.group(3))
        rects = [(int(a), int(b), int(c), int(d))
                 for a, b, c, d in re.findall(
                     r"rect\d+ x=(\d+) y=(\d+) w=(\d+) h=(\d+)", m.group(2))]
    return rects, area


def in_rects(x, y, rects):
    for rx, ry, rw, rh in rects:
        if rx <= x < rx + rw and ry <= y < ry + rh:
            return True
    return False


def main():
    bottom_ppm, bottom_txt, err = run_case("bottom", 4711)
    if err:
        print("ERROR bottom: %s" % err)
        return 2
    up_ppm, up_txt, err = run_case("up", 4712)
    if err:
        print("ERROR up: %s" % err)
        return 2

    bp = pa.Ppm(bottom_ppm)
    up = pa.Ppm(up_ppm)
    print("frame bottom=%dx%d up=%dx%d" % (bp.w, bp.h, up.w, up.h))
    if (bp.w, bp.h) != (800, 600) or (up.w, up.h) != (800, 600):
        print("ERROR: 非 800x600 图形帧（控制台假帧），终止取证")
        return 2

    b, b_lines = parse_residue(bottom_txt, "bottom")
    u, u_lines = parse_residue(up_txt, "up")
    u_dmg, u_area = parse_dmg(up_txt, "up")
    print("bottom=%s lines=%d" % (b, len(b_lines)))
    print("up=%s lines=%d" % (u, len(u_lines)))
    print("up DMG rects=%d area=%d %s" % (len(u_dmg), u_area or 0, u_dmg))

    problems = []

    # ---- 断言 1：模型侧行归属 ----
    if not b or not u:
        problems.append("SCROLL:residue 串口头缺失")
    else:
        if not (u["top"] < b["top"]):
            problems.append("up top=%d 未小于 bottom top=%d" % (u["top"], b["top"]))
        elif b["top"] >= 6 and u["top"] != b["top"] - 6:
            problems.append("滚动 delta=%d，期望 6（两轮滚轮 x 3 行）" % (b["top"] - u["top"]))
        for idx, text in sorted(u_lines.items()):
            m = re.search(r"L(\d{2})", text)
            if m and int(m.group(1)) > 30:
                problems.append("line=%d 出现越界编号 L%02d" % (idx, int(m.group(1))))
        # 可见区 = top .. top+22（T_ROWS-1=23 行）。顶部 6 行不得残留底部大
        # 编号 L25..L30；底部 6 行不得残留最早编号 L01..L03。
        rows = 23
        top0, top1 = u["top"], min(u["top"] + 6, u["total"])
        bot0, bot1 = max(u["top"] + rows - 6, 0), min(u["top"] + rows, u["total"])
        top_band = [u_lines[i] for i in range(top0, top1) if i in u_lines]
        bot_band = [u_lines[i] for i in range(bot0, bot1) if i in u_lines]
        for text in top_band:
            m = re.search(r"L(\d{2})", text)
            if m and int(m.group(1)) >= 25:
                problems.append("顶部 6 行残留底部编号: %r" % text)
        for text in bot_band:
            m = re.search(r"L(\d{2})", text)
            if m and int(m.group(1)) <= 3:
                problems.append("底部 6 行残留早期编号: %r" % text)
        print("up top band [%d..%d]: %s" % (top0, top1 - 1, top_band))
        print("up bottom band [%d..%d]: %s" % (bot0, bot1 - 1, bot_band))

    # ---- 断言 2：像素侧带内/带外 diff ----
    if not u_dmg:
        problems.append("up 帧 DMG damage 集合为空，无法划定带内/带外")
    else:
        in_diff = out_diff = in_px = out_px = 0
        for y in range(up.h):
            for x in range(up.w):
                a = up.px(x, y)
                c = bp.px(x, y)
                d = any(abs(a[k] - c[k]) > TOL for k in range(3))
                if in_rects(x, y, u_dmg):
                    in_px += 1
                    in_diff += d
                else:
                    out_px += 1
                    out_diff += d
        print("pixel band-in: px=%d diff=%d ; band-out: px=%d diff=%d"
              % (in_px, in_diff, out_px, out_diff))
        if in_diff == 0:
            problems.append("damage 带内 diff=0：滚动后未重绘")
        if out_diff != 0:
            problems.append("damage 带外 diff=%d：存在残影外溢（带外必须为 0）" % out_diff)

    if problems:
        for p in problems:
            print("FAIL:", p)
        print("SCROLL_RESIDUE_RESULT 0")
        return 1

    print("SCROLL_RESIDUE_RESULT 1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
