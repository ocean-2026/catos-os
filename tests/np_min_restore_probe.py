#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""np_min_restore_probe.py -- T-2026-12-06-17「最小化 → 还原」自动复测。

夹具来源：artifacts/gui4-20261207/evidence/np_save_loop.py 的 boot/落帧写法复用到
这里；内核侧夹具是 `gui np-min [hold]`（chrome.c:5871 `np-min`、:5554 `hold` 早退）。

两趟 QEMU（同一 ISO、同一端口基址加一）：
  A) `gui np-min hold`  -> 停在被最小化态，落 MINIMIZED 帧
  B) `gui np-min`       -> 自动再点一次黄点还原，落 RESTORED 帧
判据（全部落串口原文，不靠看图）：
  1. before vis=1                       —— 最小化前窗口可见
  2. f1/f2 vis=0                        —— 点黄点后两帧都不可见
  3. restore vis=1 且 same=1            —— 再点一次回到原位、可见
  4. MINIMIZED 帧：窗口矩形内非桌面底色像素占比 < 5%
  5. RESTORED 帧 ：窗口矩形内非桌面底色像素占比 > 40%
注：BEFORE 帧由 RESTORED 帧代表（记事本内容静态、rect 相同、serial same=1）；
严格"最小化前一帧"在自动路径里截不到，需内核侧在 minimize 前停一帧，属已知缺口。
"""
import argparse
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q                                    # noqa: E402
import gui_pixel_assert as pa                              # noqa: E402

BG = (30, 30, 38)          # DARK_BG
TOL = 8


def one_run(qemu, iso, port, cmd, tag, out, wait=14.0):
    serial = os.path.join(out, tag + "-serial.log")
    ppm = os.path.join(out, tag + ".ppm")
    png = os.path.join(out, tag + ".png")
    proc, s = q.boot(qemu, iso, port, serial=serial,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware"])
    try:
        q.force_text(s, settle=10)
        assert q.wait_for_prompt(s, timeout=180), "no prompt"
        q.type_text(s, cmd, 0.05)
        q.sendkey(s, "ret", 1.5)
        time.sleep(wait)
        q.cmd(s, "screendump %s" % ppm, 2.0)
        for _ in range(40):
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
            time.sleep(0.3)
        try:
            from PIL import Image
            Image.open(ppm).convert("RGB").save(png)
        except Exception as e:                               # pragma: no cover
            print("png skip:", e)
    finally:
        q.kill_qemu(proc)
    txt = open(serial, "rb").read().decode("utf-8", "replace")
    return txt, ppm, png


def parse(txt):
    out = {}
    m = re.search(r"GUI:min before rect (\d+),(\d+),(\d+),(\d+) vis=(-?\d+)", txt)
    if m:
        out["rect"] = tuple(int(m.group(i)) for i in range(1, 5))
        out["before_vis"] = int(m.group(5))
    for key in ("f1", "f2", "restore"):
        m = re.search(r"GUI:min %s vis=(-?\d+)" % key, txt)
        if m:
            out[key + "_vis"] = int(m.group(1))
    m = re.search(r"GUI:min restore .*same=(\d)", txt)
    if m:
        out["same"] = int(m.group(1))
    return out


def ink_ratio(ppm, rect):
    img = pa.Ppm(ppm)
    x, y, w, h = rect
    n = 0
    tot = 0
    for yy in range(y, min(y + h, img.h)):
        for xx in range(x, min(x + w, img.w)):
            tot += 1
            if not pa._close(img.px(xx, yy), BG, TOL):
                n += 1
    return (n / float(tot)) if tot else 0.0, n, tot


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(REPO, "catos-v2.83.iso"))
    ap.add_argument("--out", default=os.path.join(
        REPO, "artifacts/gui4-20261207/evidence/T-06-17"))
    ap.add_argument("--port", type=int, default=4731)
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)

    qemu = q.find_qemu(None)
    fails = []

    txt_a, ppm_a, png_a = one_run(qemu, args.iso, args.port,
                                  "gui np-min hold", "MINIMIZED", args.out)
    txt_b, ppm_b, png_b = one_run(qemu, args.iso, args.port + 1,
                                  "gui np-min", "RESTORED", args.out)
    A = parse(txt_a)
    B = parse(txt_b)
    rect = B.get("rect") or A.get("rect")
    print("serial A:", {k: A.get(k) for k in ("rect", "before_vis", "f1_vis", "f2_vis")})
    print("serial B:", {k: B.get(k) for k in ("rect", "restore_vis", "same")})

    def chk(name, cond, detail=""):
        print("%s %s %s" % ("PASS" if cond else "FAIL", name, detail))
        if not cond:
            fails.append(name)

    chk("before-visible", A.get("before_vis") == 1, "vis=%r" % A.get("before_vis"))
    chk("minimized-f1", A.get("f1_vis") == 0, "vis=%r" % A.get("f1_vis"))
    chk("minimized-f2", A.get("f2_vis") == 0, "vis=%r" % A.get("f2_vis"))
    chk("restore-visible", B.get("restore_vis") == 1, "vis=%r" % B.get("restore_vis"))
    chk("restore-same-rect", B.get("same") == 1, "same=%r" % B.get("same"))

    if rect:
        r_min, n_min, t_min = ink_ratio(ppm_a, rect)
        r_res, n_res, t_res = ink_ratio(ppm_b, rect)
        print("MINIMIZED ink=%.3f (%d/%d)  RESTORED ink=%.3f (%d/%d)  rect=%s"
              % (r_min, n_min, t_min, r_res, n_res, t_res, rect))
        chk("minimized-frame-blank", r_min < 0.05, "ink=%.3f" % r_min)
        chk("restored-frame-ink", r_res > 0.40, "ink=%.3f" % r_res)
    else:
        chk("rect-parsed", False, "serial 里没有 GUI:min before rect")

    print("\n%d FAIL" % len(fails) if fails else "\nALL PASS")
    print("frames: %s / %s" % (png_a, png_b))
    return 0 if not fails else 1


if __name__ == "__main__":
    sys.exit(main())
