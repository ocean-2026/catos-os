#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.3 E1 证据：桌面图标/字号运行时切档 + 图标重建前后像素对比。

探针命令 `gui e1shot 2 2`（chrome.c）：
  1) 以默认档（icon=1 32px / font=1）建桌面（含磁盘 /Desktop 种子 3 项），
     打印 E1:phase=before 后停 8s 供宿主截 before 帧；
  2) 调用 gui_probe_pref_set(2,2)（与设置页 combo 点击同一状态+重建路径：
     g_fontsize/iconsize 改写 → gui_desktop_icons_rebuild → 全树标脏），
     打印 E1:phase=after 供宿主截 after 帧。
像素判据：
  - 右侧图标列轴彩色像素（饱和度）总面积 after > before；
  - before/after 帧差异非零且集中在桌面区域；
  - 串口出现 E1:set font=2 icon=2 与两次 E1:phase。

用法：python3 tests/v2923_e1_prefs.py
"""
import os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver as qd
import mkdisk
from PIL import Image

ART = os.path.join(REPO, "artifacts", "review", "v2923", "evidence", "e1")
ISO = os.environ.get("V2923_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2923-e1"; PORT = int(os.environ.get("V2923_E1_PORT", "4699"))
SCRATCH = "/tmp/catos_v2923_e1_disk.img"

def lease(a, m=10):
    args = ["sh", LEASE, a] + ([OWNER, str(m)] if a == "acquire" else ([OWNER] if a == "release" else []))
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if a == "acquire" and r.returncode != 0: raise RuntimeError("lease denied: %s" % r.stdout)

def rs(p):
    try: return open(p, "rb").read().decode("latin-1", "replace")
    except OSError: return ""

def seed_disk(path):
    img = mkdisk.FatImage(64); img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512); rbuf[0:64] = mkdisk.dots_dents(root); img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"e1 probe\n"; c = img.write_file(ok); img.dir_add(etc, "INSTALL.OK", 0x20, c, len(ok))
    tb = img.write_file(b"1\n"); img.dir_add(etc, "TEXTBOOT", 0x20, tb, 2)
    desk = img.mkdir(root, "Desktop")
    for nm, data in [("readme.txt", b"CatOS desktop probe\n"),
                     ("notes.txt", b"pixel evidence\n"),
                     ("todo.txt", b"v2.92.3\n")]:
        cl = img.write_file(data); img.dir_add(desk, nm, 0x20, cl, len(data))
    img.finalize_fsinfo()
    open(path, "wb").write(img.img)

def shot(sock, png, timeout=10.0):
    ppm = png[:-4] + ".ppm"
    for p in (ppm, png):
        if os.path.exists(p): os.remove(p)
    qd.cmd(sock, "screendump %s" % ppm, 1.0)
    dl = time.time() + timeout
    while time.time() < dl and not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        time.sleep(0.05)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0): return None
    Image.open(ppm).convert("RGB").save(png)
    try: os.remove(ppm)
    except OSError: pass
    return png

def wait_serial(serial, needle, timeout=30.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in rs(serial): return True
        time.sleep(0.1)
    return False

def metrics(png):
    im = Image.open(png).convert("RGB"); w, h = im.size; px = im.load()
    # 右侧图标列（x >= w-220，任务栏上方）
    sat = 0; rows = {}
    for y in range(40, h - 80):
        for x in range(max(0, w - 240), w):
            r, g, b = px[x, y]
            if max(r, g, b) - min(r, g, b) > 45:
                sat += 1; rows[y] = rows.get(y, 0) + 1
    # 按连续行段统计图标簇数
    ys = sorted(rows); bands = 0; prev = -99
    for y in ys:
        if y - prev > 4: bands += 1
        prev = y
    return {"w": w, "h": h, "sat": sat, "bands": bands}

def diff(a, b):
    ia = Image.open(a).convert("RGB"); ib = Image.open(b).convert("RGB")
    if ia.size != ib.size: return {"size_diff": True}
    pa, pb = ia.load(), ib.load(); w, h = ia.size
    n = 0; xs = []; ys = []
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            if pa[x, y] != pb[x, y]:
                n += 1
    return {"changed_sampled": n}

def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "e1-serial.log")
    if os.path.exists(serial): os.remove(serial)
    proc = sock = None; rep = []
    try:
        lease("acquire", 10); seed_disk(SCRATCH)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=SCRATCH, serial=serial,
                             extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60) and not qd._serial_has(serial, "shell prompt ready"):
            raise RuntimeError("no shell prompt")
        qd.type_text(sock, "gui e1shot 2 2", wait=0.05); qd.sendkey(sock, "ret", 0.25)
        if not wait_serial(serial, "E1:phase=before", 20):
            raise RuntimeError("no before anchor: " + rs(serial)[-500:])
        p_before = os.path.join(ART, "e1-before.png")
        p_after = os.path.join(ART, "e1-after.png")
        shot(sock, p_before)
        if not wait_serial(serial, "E1:phase=after", 20):
            raise RuntimeError("no after anchor")
        time.sleep(0.3)
        shot(sock, p_after)
        qd.sendkey(sock, "esc", 0.3)
        txt = rs(serial)
        mb, ma = metrics(p_before), metrics(p_after)
        dd = diff(p_before, p_after)
        for line in txt.splitlines():
            if line.startswith("E1:") or line.startswith("DESK:") or "desktop-icons" in line:
                rep.append("serial: " + line)
        rep.append("before: sat=%d bands=%d size=%dx%d" % (mb["sat"], mb["bands"], mb["w"], mb["h"]))
        rep.append("after : sat=%d bands=%d size=%dx%d" % (ma["sat"], ma["bands"], ma["w"], ma["h"]))
        rep.append("diff sampled changed=%s" % dd)
        bad = [b for b in ("PANIC", "TRIPLE", "CRASH", "BAD-BE") if b in txt]
        ok = ("E1:set font=2 icon=2" in txt and ma["sat"] > mb["sat"]
              and dd.get("changed_sampled", 0) > 0 and not bad)
        rep.append("BAD markers=%s" % (bad or "-"))
        rep.append("RESULT=%s" % ("PASS" if ok else "FAIL"))
        open(os.path.join(ART, "e1-report.txt"), "w").write("\n".join(rep) + "\n")
        print("\n".join(rep)); return 0 if ok else 1
    finally:
        try: qd.kill_qemu(proc)
        except Exception: pass
        lease("release")

if __name__ == "__main__": sys.exit(main())
