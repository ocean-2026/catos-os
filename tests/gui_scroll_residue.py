#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gui_scroll_residue.py -- P3b 滚动残影取证 + P3-b2c 三条判别。

boot 序列对齐 gui_pixel_regress.py：控制台提示符 -> 单条 shell 命令进 GUI ->
settle -> screendump。**产物必须 800x600**，否则判 ERROR（640x400 控制台假帧）。

判别 1（产品侧 vs 探针侧）：
  * mwterm：`gui mw term`（既有菜单/多实例探针路径）；
  * up：    `gui scroll-residue up`（本批探针路径）。
  两帧都在终端体块矩形内统计非底色像素数，量化对照。

判别 2（body 进没进绘制链）：解析 up 帧 DRAW_ORDER（带 snap= 字段），
  用 TR:render 上报的 body id 反查其是否入链、snap 是否为 1。

判别 3（render 时刻几何）：解析 TR:render id/w/h/show_limit。

像素侧口径（P3-b2c 修正）：
  * 带内（DMG damage 矩形）diff>0 只证明重绘过，依赖字形上屏；
  * 带外（damage 矩形之外）diff==0 才是残影的反面判据；
  * 时钟豁免矩形 EXEMPT 显式列出（跨独立 guest 时钟帧差天然不可消除），
    豁免区内 diff 不计入带外。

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
# 终端级联首槽 (8,8) 384x448；体块 = root 内 pad4 + 标题24 + gap4。
BODY = (12, 40, 376, 392)
# 任务栏时钟豁免矩形（右侧，跨 guest 时钟帧差不可消除；显式豁免，不靠口头解释）。
EXEMPT = [(700, 575, 100, 25)]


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


def run_case(label, shell_cmd, port):
    serial = os.path.join(ART, "serial-scroll-%s.log" % label)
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
        type_text(sock, shell_cmd)
        sendkey(sock, "ret", 1.0)
        time.sleep(8.0)
        ppm = os.path.join(ART, "scroll-%s.ppm" % label)
        png = os.path.join(ART, "scroll-%s.png" % label)
        if not shoot(sock, ppm, png):
            return None, serial, "screendump no PPM"
        txt = open(serial, encoding="utf-8", errors="replace").read()
        return ppm, txt, None
    finally:
        kill_qemu(proc)
        time.sleep(1)


def body_ink(ppm):
    """体块内非底色像素数（底色取体块左上角采样）。"""
    p = pa.Ppm(ppm)
    bx, by, bw, bh = BODY
    bg = p.px(bx, by)
    ink = 0
    for y in range(by, min(by + bh, p.h)):
        for x in range(bx, min(bx + bw, p.w)):
            c = p.px(x, y)
            if any(abs(c[k] - bg[k]) > TOL for k in range(3)):
                ink += 1
    return p.w, p.h, ink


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


def parse_draw_order(txt):
    order = {}
    for m in re.finditer(
            r"DRAW_ORDER: seq=\d+ id=(\d+) layer=\d+ z=\d+ x=\d+ y=\d+ "
            r"w=\d+ h=\d+ snap=(\d+)", txt):
        order[int(m.group(1))] = int(m.group(2))
    return order


def parse_tr_render(txt):
    out = []
    for m in re.finditer(r"TR:render id=(\d+) w=(\d+) h=(\d+) show_limit=(\d+)", txt):
        out.append({"id": int(m.group(1)), "w": int(m.group(2)),
                    "h": int(m.group(3)), "show_limit": int(m.group(4))})
    return out


def in_rects(x, y, rects):
    for rx, ry, rw, rh in rects:
        if rx <= x < rx + rw and ry <= y < ry + rh:
            return True
    return False


def in_exempt(x, y):
    for rx, ry, rw, rh in EXEMPT:
        if rx <= x < rx + rw and ry <= y < ry + rh:
            return True
    return False


def main():
    mw_ppm, mw_txt, err = run_case("mwterm", "gui mw term", 4710)
    if err:
        print("ERROR mwterm: %s" % err)
        return 2
    bottom_ppm, bottom_txt, err = run_case("bottom", "gui scroll-residue bottom", 4711)
    if err:
        print("ERROR bottom: %s" % err)
        return 2
    up_ppm, up_txt, err = run_case("up", "gui scroll-residue up", 4712)
    if err:
        print("ERROR up: %s" % err)
        return 2

    mw = pa.Ppm(mw_ppm)
    bp = pa.Ppm(bottom_ppm)
    up = pa.Ppm(up_ppm)
    print("frame mwterm=%dx%d bottom=%dx%d up=%dx%d"
          % (mw.w, mw.h, bp.w, bp.h, up.w, up.h))
    if not all((p.w, p.h) == (800, 600) for p in (mw, bp, up)):
        print("ERROR: 存在非 800x600 图形帧（控制台假帧），终止取证")
        return 2

    # ---- 判别 1：产品路径 vs 探针路径 body 非底色像素 ----
    mw_w, mw_h, mw_ink = body_ink(mw_ppm)
    up_w, up_h, up_ink = body_ink(up_ppm)
    print("判别1 body 非底色像素: mwterm=%d  up=%d (body=%s)"
          % (mw_ink, up_ink, BODY))

    # ---- 判别 2：body 是否进 DRAW_ORDER、snap ----
    order = parse_draw_order(up_txt)
    tr = parse_tr_render(up_txt)
    print("判别2 DRAW_ORDER blocks=%d ; TR:render=%s" % (len(order), tr))
    body_ids = [t["id"] for t in tr]
    for t in tr:
        snap = order.get(t["id"])
        print("  body id=%d in_order=%s snap=%s"
              % (t["id"], snap is not None, snap))

    # ---- 判别 3：render 时刻几何 ----
    for t in tr:
        print("判别3 TR:render id=%d w=%d h=%d show_limit=%d"
              % (t["id"], t["w"], t["h"], t["show_limit"]))

    b, b_lines = parse_residue(bottom_txt, "bottom")
    u, u_lines = parse_residue(up_txt, "up")
    u_dmg, u_area = parse_dmg(up_txt, "up")
    print("bottom=%s lines=%d" % (b, len(b_lines)))
    print("up=%s lines=%d" % (u, len(u_lines)))
    print("up DMG rects=%d area=%d %s" % (len(u_dmg), u_area or 0, u_dmg))

    problems = []

    # ---- 模型侧行归属 ----
    if not b or not u:
        problems.append("SCROLL:residue 串口头缺失")
    else:
        if not (u["top"] < b["top"]):
            problems.append("up top=%d 未小于 bottom top=%d" % (u["top"], b["top"]))
        elif b["top"] >= 6 and u["top"] != b["top"] - 6:
            problems.append("滚动 delta=%d，期望 6（两轮滚轮 x 3 行）" % (b["top"] - u["top"]))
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

    # ---- 像素侧：带内/带外（时钟豁免） ----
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
                elif in_exempt(x, y):
                    pass  # 时钟豁免矩形，不计带外
                else:
                    out_px += 1
                    out_diff += d
        print("pixel band-in: px=%d diff=%d ; band-out(excl. clock): px=%d diff=%d"
              % (in_px, in_diff, out_px, out_diff))
        # 带外为零是残影反面判据；带内 diff>0 仅证明重绘过（字形不上屏时不成立，
        # 记为信息项，不作硬失败）。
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
