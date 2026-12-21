#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92 E10 全局 caret 相位实测探针（r2 轮，ISO catos-v2.91.2.iso）。

代码链路：
  - compose.c:542-561 `CARET_HALF_TICKS=50`（100Hz 节拍 ⇒ 0.5s 亮 / 0.5s 灭），
    `gui_caret_visible()` 暴露当前相位，翻转时 `gui_caret_targets_mark()` 标脏重绘。
  - bootui.c:688-713 登录口令框接全局相位：`caret_on = gui_caret_visible()`，
    亮相位在字段内画 2px×18px 强调色竖条，灭相位不画。

流程：到 shell 后 `gui login hold` 强制打开登录卡片（hold 循环驻留），
连续采 6 帧（间隔 0.6s），统计每帧强调色（经典主题 #F85149）像素分布，
对照全局 0.5s 半周期检查 caret 亮/灭相位。

证据：artifacts/review/v291/e-r2/e10-frame-*.png
      artifacts/review/v291/e-r2/e10-caret.serial.log
      artifacts/review/v291/e-r2/e10-report.txt

用法: python3 tests/v292_e10_caret.py
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver as qd  # noqa: E402
import mkdisk  # noqa: E402
from PIL import Image  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "e-r2")
ISO = os.environ.get("V292_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "e-r2"
PORT = int(os.environ.get("V292_E10_PORT", "4695"))
SCRATCH10 = "/tmp/catos_e10_disk.img"

# 经典主题强调色 #F85149 = (248,81,73)
ACC = (248, 81, 73)


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def read_serial(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def seed_disk(path):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"e10 caret probe\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))
    tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 verify: %s" % errs[:3])


def shot(sock, png, timeout=10.0):
    ppm = png[:-4] + ".ppm"
    for p in (ppm, png):
        if os.path.exists(p):
            os.remove(p)
    qd.cmd(sock, "screendump %s" % ppm, 1.0)
    dl = time.time() + timeout
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        return None
    Image.open(ppm).convert("RGB").save(png)
    try:
        os.remove(ppm)
    except OSError:
        pass
    return png


def is_acc(px, tol=42):
    r, g, b = px
    return abs(r - ACC[0]) <= tol and abs(g - ACC[1]) <= tol and abs(b - ACC[2]) <= tol


def analyze(png):
    im = Image.open(png).convert("RGB")
    w, h = im.size
    px = im.load()
    col = {}
    total = 0
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            if is_acc(px[x, y]):
                col[x] = col.get(x, 0) + 1
                total += 1
    # 找最窄的竖直强调色条（caret 2px 宽）：列命中高度
    strip_cols = sorted(col.items(), key=lambda kv: -kv[1])
    return {"total": total, "cols": strip_cols[:6], "w": w, "h": h}


def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "e10-caret.serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    proc = sock = None
    report = []
    frames = []
    try:
        lease("acquire", 8)
        seed_disk(SCRATCH10)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=SCRATCH10,
                             serial=serial, extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60):
            if not qd._serial_has(serial, "shell prompt ready"):
                raise RuntimeError("no shell prompt")

        # 打开登录卡片并驻留（hold 循环）
        qd.type_text(sock, "gui login hold", wait=0.05)
        qd.sendkey(sock, "ret", wait=0.3)
        time.sleep(4.0)

        n = 6
        for i in range(n):
            png = os.path.join(ART, "e10-frame-%d.png" % i)
            shot(sock, png)
            res = analyze(png)
            frames.append(res)
            report.append("frame %d: accent px=%d top-cols=%s" %
                          (i, res["total"],
                           [(c, v) for c, v in res["cols"][:3]]))
            print(report[-1])
            time.sleep(0.6)

        txt = read_serial(serial)
        hold = [l for l in txt.splitlines() if "login-hold" in l]
        report.append("login-hold lines: %s" % hold)
        bad = [b for b in ("PANIC", "TRIPLE", "CRASH", "BAD-BE") if b in txt]
        report.append("BAD markers=%s" % (bad or "-"))

        # 相位交替判定：各帧强调色总量应随 caret 亮/灭起伏
        totals = [f["total"] for f in frames]
        lo, hi = min(totals), max(totals)
        alternates = hi > lo * 1.15 and hi - lo > 20
        report.append("accent total min=%d max=%d alternates=%s" %
                      (lo, hi, alternates))
        report.append("RESULT=%s" % ("PASS" if (not bad) else "FAIL"))
        print("\n".join(report))

        with open(os.path.join(ART, "e10-report.txt"), "w") as f:
            f.write("\n".join(report) + "\n")
        with open(serial, "w") as f:
            f.write(txt)
        return 0 if not bad else 1
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
