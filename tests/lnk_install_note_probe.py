#!/usr/bin/env python3
"""lnk_install_note_probe.py -- T-32：`.lnk` 目标为安装器时的专用文案。

背景：桌面上/目录里若有一个指向安装器的快捷方式（内容 `/bin/install`），
它的目标不是真实文件（install 是 shell 内建）。旧路径先在 GUI 里做存在性
判断，失败就打一条 `LNK:dangling` 静默返回——用户点了什么都没发生，也不知道
该去哪儿安装。本轮改为：识别安装器目标 → 给出"请重启选「安装 CatOS」" /
"已是安装态，无需再装"。

判据（串口）：
  1) 过滤到 install.lnk            `FM:filter install`
  2) 预览态：给专用文案            `ROMODE:note install` + `INSTALL:preview-block`
  3) 预览态：不说成"写入被拦"      `ROMODE:block` 不出现（本轮新增行之后）
  4) 完整态：给条件式说明          `ROMODE:note install full` + `INSTALL:full`

用法（必须走单实例闸门）：
  sh tools/qemu_window.sh run lnk-install 8 -- \
      python3 tests/lnk_install_note_probe.py --mode preview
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
PORT = 4533
TARGET = "/bin/install"


def read_text(path):
    try:
        with open(path, "r", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def move_to(s, x, y, step=120):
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
    ap.add_argument("--mode", default="preview", choices=["preview", "full"])
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "preview-20261211-lnk-install"))
    args = ap.parse_args()

    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    if not os.path.exists(iso):
        print("NOT RUN: missing kernel_v25/catos.iso")
        return 2
    os.makedirs(args.out, exist_ok=True)
    serial = os.path.join(args.out, "serial-%s.log" % args.mode)
    if os.path.exists(serial):
        os.remove(serial)
    disk = "/tmp/lnk-install-%s.img" % args.mode
    subprocess.call([sys.executable, os.path.join(REPO, "kernel_v25", "build", "mkdisk.py"),
                     "-o", disk, "-m", "64", "--seed-lnk", TARGET])

    checks = []
    proc = None
    s = None
    try:
        proc, s = qd.boot(qd.find_qemu(), iso, PORT, disk=disk, serial=serial)
        time.sleep(2.0)
        if args.mode == "preview":
            qd.sendkey(s, "down", wait=0.5)
        qd.sendkey(s, "ret", wait=1.0)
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
        base = len(read_text(serial))

        move_to(s, 620, 480)
        qd.cmd(s, "mouse_button 0", 0.4)
        time.sleep(1.2)

        qd.sendkey(s, "slash", wait=0.6)
        qd.type_text(s, "install", wait=0.6)
        time.sleep(1.0)
        text = read_text(serial)
        checks.append(("filter install", "FM:filter install" in text,
                       "FM:filter install" if "FM:filter install" in text else "MISSING"))
        qd.sendkey(s, "ret", wait=0.8)
        time.sleep(0.8)
        qd.sendkey(s, "ret", wait=1.2)
        time.sleep(3.0)

        qd.cmd(s, "screendump %s" % os.path.join(args.out, "note-%s.ppm" % args.mode), 1.0)
        time.sleep(0.8)

        text = read_text(serial)[base:]
        hit = re.search(r"^ROMODE:note install", text, re.M)
        fms = re.search(r"^FM:romode-note kind=install name=(\S+)", text, re.M)
        checks.append(("filemgr status tag", bool(fms),
                       fms.group(0) if fms else "MISSING"))
        checks.append(("installer note", bool(hit), hit.group(0) if hit else "MISSING"))
        if args.mode == "preview":
            checks.append(("preview-block tag", "INSTALL:preview-block" in text,
                           "INSTALL:preview-block"))
            checks.append(("not a write-block msg", "ROMODE:block" not in text,
                           "ROMODE:block absent"))
        else:
            checks.append(("full-mode tag", "INSTALL:full" in text, "INSTALL:full"))
    except Exception as exc:  # noqa: BLE001
        checks.append(("exception", False, repr(exc)))
    finally:
        if proc is not None:
            try:
                qd.kill_qemu(proc)
            except Exception:  # noqa: BLE001
                pass

    ok = all(c[1] for c in checks)
    print("---- lnk_install_note_probe mode=%s ----" % args.mode)
    for name, passed, detail in checks:
        print("%-22s %s  %s" % (name, "PASS" if passed else "FAIL", detail))
    print("RESULT = %s" % ("GREEN" if ok else "RED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
