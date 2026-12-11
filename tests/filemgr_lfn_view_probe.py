#!/usr/bin/env python3
"""filemgr_lfn_view_probe.py -- T-32：文件管理器窗口内的 LFN 显示复验。

背景：`mkdisk.py dir_add()` 只写 8.3 单条，导致 /pkg 里的 `bc.catpkg` 显示成
`bc.cat`（问题清单 §44）。宿主侧已修（`needs_lfn`/`lfn_run`），并已用 shell
的 `ls /pkg` 取证。但 shell 与文件管理器都走 `fat_list_dir_view()`，shell 对
不代表 GUI 对——列表项名字是同一份 `f->names[]`，仍应在 GUI 里复验一次。

判据（全程用串口，不靠看图）：
  1) 预览态引导                   串口 `PREVIEW:mode=preview`
  2) `/` 过滤生效                 串口 `FM:filter pkg`
  3) 进入 /pkg                    `FM:open-entry name=pkg type=dir`
  4) 窗口内首项保留长名            `FM:open-entry name=bc.catpkg type=file`
  5) 反向：不出现截断名            `FM:open-entry name=bc.cat `（带空格/换行）不出现

为什么第 4 条能当判据：`FM:open-entry` 打印的是 `f->names[i]`，而绘制列表用的
也是这个字符串——同一个字段，读到什么就画什么。

用法（必须走单实例闸门）：
  sh tools/qemu_window.sh run filemgr-lfn 8 -- \
      python3 tests/filemgr_lfn_view_probe.py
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
PORT = 4521


def read_text(path):
    try:
        with open(path, "r", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def move_to(s, x, y, step=120):
    """HMP 相对位移单次超 ±255 会被丢：先怼左上角再分块走。"""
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "preview-20261211-lfn-fm"))
    args = ap.parse_args()

    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    if not os.path.exists(iso):
        print("NOT RUN: missing kernel_v25/catos.iso")
        return 2
    os.makedirs(args.out, exist_ok=True)
    serial = os.path.join(args.out, "serial-fm-lfn.log")
    if os.path.exists(serial):
        os.remove(serial)
    disk = "/tmp/lfn-fm.img"
    subprocess.call([sys.executable, os.path.join(REPO, "kernel_v25", "build", "mkdisk.py"),
                     "-o", disk, "-m", "64"])

    checks = []
    proc = None
    s = None
    try:
        proc, s = qd.boot(qd.find_qemu(), iso, PORT, disk=disk, serial=serial)
        time.sleep(2.0)
        qd.sendkey(s, "down", wait=0.5)          # 第 2 项 = 试用(preview)
        qd.sendkey(s, "ret", wait=1.0)
        deadline = time.time() + 60
        while time.time() < deadline:
            if "S9 shell prompt ready" in read_text(serial):
                break
            time.sleep(1.0)
        time.sleep(4)

        text = read_text(serial)
        m = re.search(r"^PREVIEW:mode=(\w+)", text, re.M)
        checks.append(("boot preview", bool(m) and m.group(1) == "preview",
                       m.group(0) if m else "MISSING"))

        qd.type_text(s, "gui files", wait=0.4)
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(14)

        # 点一下文件列表：让 PM 窗口拿到键盘焦点
        move_to(s, 620, 480)
        qd.cmd(s, "mouse_button 0", 0.4)
        time.sleep(1.2)

        # `/` 进入搜索框，过滤出 pkg
        qd.sendkey(s, "slash", wait=0.6)
        qd.type_text(s, "pkg", wait=0.6)
        time.sleep(1.0)
        text = read_text(serial)
        checks.append(("filter pkg", "FM:filter pkg" in text,
                       "FM:filter pkg" if "FM:filter pkg" in text else "MISSING"))
        qd.sendkey(s, "ret", wait=0.8)           # 收搜索框，保留过滤
        time.sleep(0.8)
        qd.sendkey(s, "ret", wait=1.2)           # 打开 sel = pkg
        time.sleep(3.5)

        text = read_text(serial)
        nav = re.search(r"^FM:open-entry name=pkg type=dir", text, re.M)
        checks.append(("enter /pkg", bool(nav), nav.group(0) if nav else "MISSING"))

        qd.cmd(s, "screendump %s" % os.path.join(args.out, "lfn-pkg.ppm"), 1.0)
        time.sleep(0.8)
        # 注：图标视图会把长名省略成 `bc.cat...`（任何长名都如此，与 8.3 无关），
        # 但右侧信息栏是完整名。列表视图按钮的命中区随窗口几何漂移、串口坐标
        # 不可信，试了三轮仍点不中，故不把"切列表视图"写成判据——判据只认串口。

        # /pkg 内首项：回车打开，看它自报的名字
        qd.sendkey(s, "ret", wait=1.2)
        time.sleep(3.0)
        text = read_text(serial)
        hit = re.search(r"^FM:open-entry name=(bc\.[^ ]+) type=file", text, re.M)
        checks.append(("long name kept", bool(hit) and hit.group(1) == "bc.catpkg",
                       hit.group(1) if hit else "MISSING"))
        trunc = re.search(r"^FM:open-entry name=(bc\.cat) type=file", text, re.M)
        checks.append(("no 8.3 truncation", not trunc,
                       "bc.cat absent" if not trunc else "bc.cat seen"))
        # filemgr 打开 .catpkg 走自己的分支，打 `FM:romode-note kind=catpkg`，
        # 不经 lnk_dispatch 的 ro_mode_notice —— 两条都算"预览态给了说明"。
        note = re.search(r"^FM:romode-note kind=catpkg name=(\S+)", text, re.M)
        checks.append(("preview note fired", bool(note) or "ROMODE:note" in text,
                       note.group(0) if note else ("ROMODE:note" if "ROMODE:note" in text else "MISSING")))
    except Exception as exc:  # noqa: BLE001
        checks.append(("exception", False, repr(exc)))
    finally:
        if proc is not None:
            try:
                qd.kill_qemu(proc)
            except Exception:  # noqa: BLE001
                pass

    ok = all(c[1] for c in checks)
    print("---- filemgr_lfn_view_probe ----")
    for name, passed, detail in checks:
        print("%-22s %s  %s" % (name, "PASS" if passed else "FAIL", detail))
    print("RESULT = %s" % ("GREEN" if ok else "RED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
