#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92 E1 图标/字号运行时切档 + E2 字号边界复核探针（r2 轮，ISO catos-v2.91.2.iso）。

E1 消费点（静态核对 + 运行时回读）：
  - chrome.c:1333 `int ipref = gui_pref_iconsize();`（桌面图标按档缩放）
  - textlayout.c:47 `int pref = gui_pref_fontsize();`（文本槽位按档偏移）
  - settings.c:586/587 切档后 `gui_desktop_icons_rebuild()` / `gui_repaint_all()`。

E2 字号边界/夹紧：
  - 档位仅 0=小 / 1=默认 / 2=大（settings.c:544-546, 555）；组合切换走
    `(*d->ptr+1)%d->n`（:575），不可能写出 0..2 之外的值。
  - 配置加载夹紧（:272-283）：只认 small/large，其余未知串一律回 default=1。
  - 本探针逐档 `gui setpanel-b 1 <i>`（grp=1 = g_fontsize），回读串口
    `UI:theme=... font=small/default/large`，验证最小/最大档可达、不崩、不越界。

证据：artifacts/review/v291/e-r2/e1e2-font-*.png
      artifacts/review/v291/e-r2/e1e2-prefs.serial.log
      artifacts/review/v291/e-r2/e1e2-report.txt

用法: python3 tests/v292_e1e2_prefs.py
"""
import os
import re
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
PORT = int(os.environ.get("V292_E1_PORT", "4696"))
SCRATCH1 = "/tmp/catos_e1_disk.img"
FONT_TOK = {0: "small", 1: "default", 2: "large"}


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


def seed_disk(path):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"e1/e2 prefs probe\n"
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


def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "e1e2-prefs.serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    proc = sock = None
    report = []
    readback = {}
    try:
        lease("acquire", 8)
        seed_disk(SCRATCH1)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=SCRATCH1,
                             serial=serial, extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60):
            if not qd._serial_has(serial, "shell prompt ready"):
                raise RuntimeError("no shell prompt")

        # 逐档切字号（grp=1），每档回读 font= 档位
        for i in (0, 1, 2):
            qd.type_text(sock, "gui setpanel-b 1 %d" % i, wait=0.05)
            qd.sendkey(sock, "ret", wait=0.3)
            time.sleep(2.0)
            png = os.path.join(ART, "e1e2-font-%d.png" % i)
            shot(sock, png)
            txt = read_serial(serial)
            m = re.findall(r"UI:theme=.*?font=(\w+)", txt)
            readback[i] = m[-1] if m else "?"
            report.append("fontsize i=%d -> font=%s frame=%s" %
                          (i, readback[i], os.path.basename(png)))
            print(report[-1])

        txt = read_serial(serial)
        bad = [b for b in ("PANIC", "TRIPLE", "CRASH", "BAD-BE") if b in txt]
        report.append("BAD markers=%s" % (bad or "-"))

        # E2 判定：三档回读与期望档位一致
        expect = {0: "small", 1: "default", 2: "large"}
        e2_ok = all(readback[i] == expect[i] for i in expect)
        report.append("E2 font boundary readback match=%s" % e2_ok)
        report.append("RESULT=%s" % ("PASS" if e2_ok and not bad else "FAIL"))
        print("\n".join(report))

        with open(os.path.join(ART, "e1e2-report.txt"), "w") as f:
            f.write("\n".join(report) + "\n")
        with open(serial, "w") as f:
            f.write(txt)
        return 0 if e2_ok and not bad else 1
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
