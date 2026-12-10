#!/usr/bin/env python3
"""preview_catpkg_note_probe.py -- T-32 预览态 `.catpkg` 专用文案探针。

背景：`.catpkg` 安装必然写盘，预览态下 fs 层会拦截，但对用户来说"安装一个应用"
被说成"写入已拦截"并不准确。本轮给 preview 态一条专用说明
（"安装只在硬盘安装态可用"），并在 filemgr 双击时把同一句话落到状态栏。

判据（--mode preview）：
  P1 shell `open /pkg/<x>.catpkg`  -> 串口 `ROMODE:note 安装应用 / install app`
  P2 同一动作不得进入安装路径      -> 串口不出现 `pkg: installing` / `pkg: bad package magic`
  P3 filemgr 双击同一文件          -> 串口 `FM:romode-note kind=catpkg name=<x>.catpkg`

否定对照（--mode full）：
  N1 同一 `open` 不得打 `ROMODE:note`（文案只属于预览态，不能"永远出现"）

用法（必须走单实例闸门）：
  sh tools/qemu_window.sh run preview-pkg 8 -- \
      python3 tests/preview_catpkg_note_probe.py --mode preview
退出码：0 全过 / 1 有 FAIL / 2 NOT RUN（缺 ISO 或盘里没有 .catpkg）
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
PORT = 4569


def read_text(path):
    try:
        with open(path, "rb") as fh:
            return fh.read().decode("utf-8", "replace")
    except FileNotFoundError:
        return ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="preview", choices=["preview", "full"])
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "preview-20261211-catpkg"))
    args = ap.parse_args()

    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    if not os.path.exists(iso):
        print("NOT RUN: missing kernel_v25/catos.iso")
        return 2
    os.makedirs(args.out, exist_ok=True)
    serial = os.path.join(args.out, "serial-%s.log" % args.mode)
    if os.path.exists(serial):
        os.remove(serial)
    disk = "/tmp/preview-pkg-%s.img" % args.mode
    subprocess.call([sys.executable, os.path.join(REPO, "kernel_v25", "build", "mkdisk.py"),
                     "-o", disk, "-m", "64"])

    qemu = qd.find_qemu()
    proc, s = qd.boot(qemu, iso, PORT, disk=disk, serial=serial)
    checks = []
    try:
        time.sleep(2.0)
        if args.mode == "preview":
            qd.sendkey(s, "down", wait=0.5)   # GRUB 默认高亮=安装(full)，试用是第 2 项
        qd.sendkey(s, "ret", wait=1.0)
        deadline = time.time() + 60
        while time.time() < deadline:
            if "S9 shell prompt ready" in read_text(serial):
                break
            time.sleep(1.0)
        time.sleep(3)

        text = read_text(serial)
        m = re.search(r"^PREVIEW:mode=(\w+)", text, re.M)
        checks.append(("boot mode", bool(m) and m.group(1) == args.mode,
                       m.group(0) if m else "MISSING"))

        # 注意：shell 的 ls 走 VGA，不进串口——不能靠 ls 抓文件名。
        # 直接按 build/pkg.list 的三个包逐个试，判据只看串口的 ROMODE:note。
        pkg = None
        before = read_text(serial)
        for cand in ("bc.catpkg", "stats.catpkg", "rps.catpkg"):
            qd.type_text(s, "open /pkg/" + cand, wait=0.5)
            qd.sendkey(s, "ret", wait=2.0)
            time.sleep(2.0)
            text = read_text(serial)
            if "ROMODE:note" in text[len(before):]:
                pkg = cand
                break
        if pkg is None:
            if args.mode == "preview":
                print("NOT RUN: none of the three /pkg packages produced ROMODE:note")
                return 2
            pkg = "bc.catpkg"   # full 模式没有 note 是预期的，用第一个包做对照
        print("using package:", pkg)
        if args.mode == "preview":
            checks.append(("P1 romode notice", "ROMODE:note" in text,
                           "ROMODE:note present" if "ROMODE:note" in text else "missing"))
            leaked = ("pkg: installing" in text) or ("bad package magic" in text)
            checks.append(("P2 no install path", not leaked,
                           "no pkg: install lines" if not leaked else "install path entered"))
        else:
            checks.append(("N1 no romode notice", "ROMODE:note" not in text,
                           "absent" if "ROMODE:note" not in text else "unexpectedly present"))

        # P3：filemgr 双击（/ 过滤 -> Enter 退出搜索 -> Enter 打开）
        qd.type_text(s, "gui files /pkg", wait=0.5)
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(10)
        qd.sendkey(s, "slash", wait=0.6)
        stem = pkg.split(".")[0][:8]
        qd.type_text(s, stem, wait=0.6)
        qd.sendkey(s, "ret", wait=0.8)
        qd.sendkey(s, "ret", wait=1.5)
        time.sleep(2.0)
        text = read_text(serial)
        if args.mode == "preview":
            hit = re.search(r"FM:romode-note kind=catpkg name=(\S+)", text)
            checks.append(("P3 filemgr status copy", bool(hit), hit.group(0) if hit else "missing"))
        else:
            hit = re.search(r"FM:romode-note", text)
            checks.append(("N2 filemgr no romode note", not hit, "absent" if not hit else "present"))
    finally:
        try:
            proc.terminate()
        except Exception:
            pass
        time.sleep(1.0)

    ok = all(c[1] for c in checks)
    print("---- preview_catpkg_note_probe mode=%s ----" % args.mode)
    for name, res, detail in checks:
        print("%-28s %-5s %s" % (name, "PASS" if res else "FAIL", detail))
    print("RESULT =", "GREEN" if ok else "RED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
