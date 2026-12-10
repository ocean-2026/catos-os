#!/usr/bin/env python3
"""preview_filemgr_guard_probe.py -- T-32 预览模式下文件管理器写入口守卫探针。

背景：写盘在 fs 层早已被 ro_mode_block() 拦，但 UI 仍然"弹框让你改名/新建"，
用户按下回车才发现不落盘。本轮把 filemgr 右键菜单的 重命名/删除/新建文件夹
三项在预览态灰显并直接拦截。

判据（预览态，--mode preview）：
  1) 右键菜单能打开           串口 `FM:menu open=1 x=<x> y=<y>`
  2) 点击「新建文件夹」不放行   串口出现 `FM:romode-block act=3`
  3) 没有弹输入框              串口 **不**出现 `FM:dialog newdir`
  4) 状态栏给出人话           截图为证（"预览模式：只读，改动不会保存"）

否定对照（--mode full）：同一坐标点击必须 `FM:dialog newdir` —— 证明拦截不是"永远拦"。

用法（必须走单实例闸门）：
  sh tools/qemu_window.sh run preview-fm 6 -- \
      python3 tests/preview_filemgr_guard_probe.py --mode preview
退出码：0 全过 / 1 有 FAIL / 2 NOT RUN（缺 ISO）
"""
import argparse
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qemu_driver as qd  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 4495
MENU_ROW_H = 32
MENU_PAD = 4


def read_text(path):
    try:
        with open(path, "r", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def move_to(s, x, y, step=120):
    """HMP 只有相对位移且单次超 ±255 会被丢：先怼左上角，再分块走。"""
    def by(dx, dy):
        while dx or dy:
            sx = max(-step, min(step, dx))
            sy = max(-step, min(step, dy))
            qd.cmd(s, "mouse_move %d %d" % (sx, sy), 0.25)
            dx -= sx
            dy -= sy
    by(-1200, -1200)
    time.sleep(0.3)
    by(x, y)
    time.sleep(0.3)


def menu_box(png_path):
    """从截图里找右键菜单卡片：菜单是一条约 168px 宽的连续浅色横带。
    串口打印的 x/y 是请求值，实际绘制位置会被 layout 改掉，不能当点击坐标。
    做法：逐行找连续浅色像素 >=150 的长条，取这些行的包围盒。"""
    from PIL import Image
    im = Image.open(png_path).convert("RGB")
    w, h = im.size
    px = im.load()
    x0, y0, x1, y1 = w, h, -1, -1
    for y in range(120, h):
        run = 0; sx = -1; hits = []
        for x in range(w):
            r, g, b = px[x, y]
            if r > 200 and g > 200 and b > 200:
                if run == 0: sx = x
                run += 1
            else:
                if run >= 150: hits.append((sx, sx + run))
                run = 0
        if run >= 150: hits.append((sx, sx + run))
        for (a, b2) in hits:
            x0 = min(x0, a); x1 = max(x1, b2); y0 = min(y0, y); y1 = max(y1, y)
    if x1 < 0:
        return None
    return (x0, y0, x1, y1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="preview", choices=["preview", "full"])
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "preview-20261211-filemgr"))
    args = ap.parse_args()

    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    if not os.path.exists(iso):
        print("NOT RUN: missing kernel_v25/catos.iso")
        return 2
    os.makedirs(args.out, exist_ok=True)
    serial = os.path.join(args.out, "serial-%s.log" % args.mode)
    if os.path.exists(serial):
        os.remove(serial)
    disk = "/tmp/preview-fm-%s.img" % args.mode
    subprocess.call([sys.executable, os.path.join(REPO, "kernel_v25", "build", "mkdisk.py"),
                     "-o", disk, "-m", "64"])

    qemu = qd.find_qemu()
    proc, s = qd.boot(qemu, iso, PORT, disk=disk, serial=serial)
    checks = []
    try:
        # GRUB：默认高亮 = 安装(full)；试用(preview) 是第 2 项，↓ 一次再回车
        time.sleep(2.0)
        if args.mode == "preview":
            qd.sendkey(s, "down", wait=0.5)
        qd.sendkey(s, "ret", wait=1.0)
        # 等串口 S9（read_screen 对文本屏常取不到，直接看串口）
        deadline = time.time() + 60
        while time.time() < deadline:
            if "S9 shell prompt ready" in read_text(serial):
                break
            time.sleep(1.0)
        time.sleep(4)

        text = read_text(serial)
        m = re.search(r"^PREVIEW:mode=(\w+)", text, re.M)
        checks.append(("boot mode", bool(m) and m.group(1) == args.mode,
                       m.group(0) if m else "MISSING"))

        qd.type_text(s, "gui files", wait=0.4)
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(14)

        # 右键：落在文件列表中部
        move_to(s, 620, 480)
        qd.cmd(s, "mouse_button 4", 0.6)
        qd.cmd(s, "mouse_button 0", 0.6)
        time.sleep(1.8)
        qd.cmd(s, "screendump %s" % os.path.join(args.out, "menu-%s.ppm" % args.mode), 1.0)
        time.sleep(0.8)

        text = read_text(serial)
        mm = re.search(r"^FM:menu open=1 x=(\d+) y=(\d+)", text, re.M)
        checks.append(("menu opens", bool(mm), mm.group(0) if mm else "MISSING"))
        if not mm:
            raise RuntimeError("menu did not open; check screenshot")

        from PIL import Image
        menu_png = os.path.join(args.out, "menu-%s.png" % args.mode)
        Image.open(os.path.join(args.out, "menu-%s.ppm" % args.mode)).convert("RGB").save(menu_png)
        box = menu_box(menu_png)
        checks.append(("menu box found", box is not None, str(box)))
        if not box:
            raise RuntimeError("menu card not visible in screenshot")
        bx0, by0, bx1, by1 = box
        # 第 4 行（index 3）= 新建文件夹；卡片内 4px padding、行高 32
        row_cx = (bx0 + bx1) // 2
        row_cy = by0 + MENU_PAD + 3 * MENU_ROW_H + MENU_ROW_H // 2
        move_to(s, row_cx, row_cy)
        qd.cmd(s, "mouse_button 1", 0.6)
        qd.cmd(s, "mouse_button 0", 0.6)
        time.sleep(2.0)
        qd.cmd(s, "screendump %s" % os.path.join(args.out, "after-%s.ppm" % args.mode), 1.0)
        time.sleep(0.8)

        text = read_text(serial)
        blocked = "FM:romode-block act=3" in text
        dialog = "FM:dialog newdir" in text
        if args.mode == "preview":
            checks.append(("blocked act=3", blocked, "FM:romode-block act=3"))
            checks.append(("no dialog", not dialog, "FM:dialog newdir absent"))
        else:
            checks.append(("dialog opens (control)", dialog, "FM:dialog newdir"))
            checks.append(("not blocked (control)", not blocked, "no romode-block"))
    except Exception as exc:  # noqa: BLE001
        checks.append(("exception", False, repr(exc)))
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:  # noqa: BLE001
            pass

    ok = all(c[1] for c in checks)
    print("---- preview_filemgr_guard_probe mode=%s ----" % args.mode)
    for name, passed, detail in checks:
        print("%-26s %s  %s" % (name, "PASS" if passed else "FAIL", detail))
    print("RESULT = %s" % ("GREEN" if ok else "RED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
