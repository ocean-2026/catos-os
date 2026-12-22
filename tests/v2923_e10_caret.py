#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.3 E10 caret 亮灭交替像素证据（bootui hold 修复后）。

修复点 bootui.c：`gui login hold` 的驻留循环原先只 task_sleep_ticks(6)，
不再调用 gui_frame()，导致全局 caret 相位（50 ticks = 0.5s 亮/灭）虽在走，
但帧缓冲永不刷新，screendump 恒为同一帧。修复后 hold 循环每 5 ticks
gui_frame() 一次，登录口令框内 2×18 强调色 caret 随相位真实闪烁。

判据：在登录卡片口令框区域（x 488..620, y 380..460）逐帧检测
2 列 × 18 行强调色竖条；要求序列中出现亮/灭两种状态且至少 2 次翻转。

证据：artifacts/review/v2923/evidence/e10/*.png + e10-report.txt
用法：python3 tests/v2923_e10_caret.py
"""
import os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver as qd
import mkdisk
from PIL import Image

ART = os.path.join(REPO, "artifacts", "review", "v2923", "evidence", "e10")
ISO = os.environ.get("V2923_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2923-e10"; PORT = int(os.environ.get("V2923_E10_PORT", "4698"))
SCRATCH = "/tmp/catos_v2923_e10_disk.img"
ACC = (76, 141, 255)

def lease(a, m=10):
    args = ["sh", LEASE, a] + ([OWNER, str(m)] if a == "acquire" else ([OWNER] if a == "release" else []))
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if a == "acquire" and r.returncode != 0:
        raise RuntimeError("lease denied: %s %s" % (r.stdout, r.stderr))

def rs(p):
    try: return open(p, "rb").read().decode("latin-1", "replace")
    except OSError: return ""

def seed_disk(path):
    img = mkdisk.FatImage(64); img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512); rbuf[0:64] = mkdisk.dots_dents(root); img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    b = b"e10 probe\n"; c = img.write_file(b); img.dir_add(etc, "INSTALL.OK", 0x20, c, len(b))
    tb = img.write_file(b"1\n"); img.dir_add(etc, "TEXTBOOT", 0x20, tb, 2)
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

def caret_on(png):
    im = Image.open(png).convert("RGB"); px = im.load(); w, h = im.size
    # 口令框区域（默认 1280x1024，卡片居中）：找 2 列相邻且纵向连续 16..20 的强调色条
    best = 0
    for x in range(488, min(660, w - 2)):
        for y in range(360, min(470, h - 20)):
            if px[x, y] != ACC: continue
            if px[x - 1, y] == ACC or px[x + 1, y] == ACC:
                # 连续高度
                n = 0; yy = y
                while yy < h and px[x, yy] == ACC: n += 1; yy += 1
                if 16 <= n <= 20 and (px[x + 1, y] == ACC or px[x - 1, y] == ACC):
                    # 上下边缘均非强调色（避免把边框长竖线当成 caret）
                    if y > 0 and px[x, y - 1] != ACC and yy < h and px[x, yy] != ACC:
                        best = max(best, n)
    return best

def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "e10-serial.log")
    if os.path.exists(serial): os.remove(serial)
    proc = sock = None; rep = []
    try:
        lease("acquire", 10); seed_disk(SCRATCH)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=SCRATCH, serial=serial,
                             extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60) and not qd._serial_has(serial, "shell prompt ready"):
            raise RuntimeError("no shell prompt")
        qd.type_text(sock, "gui login hold", wait=0.05); qd.sendkey(sock, "ret", 0.3)
        dl = time.time() + 20
        while time.time() < dl and "GUI:login-hold" not in rs(serial): time.sleep(0.2)
        if "GUI:login-hold" not in rs(serial): raise RuntimeError("hold anchor missing")
        time.sleep(0.5)
        states = []; ts = []
        for i in range(14):
            png = os.path.join(ART, "e10-frame-%02d.png" % i)
            if not shot(sock, png): break
            t = time.time()
            h = caret_on(png); states.append(h); ts.append(t)
            rep.append("frame %02d t=%.2f caret_px=%d state=%s" % (i, t, h, "ON" if h else "OFF"))
            time.sleep(0.08)
        tr = sum(1 for i in range(1, len(states)) if bool(states[i]) != bool(states[i-1]))
        ons = sum(1 for s in states if s); offs = len(states) - ons
        txt = rs(serial)
        bad = [b for b in ("PANIC", "TRIPLE", "CRASH", "BAD-BE") if b in txt]
        rep.append("caret ON=%d OFF=%d transitions=%d" % (ons, offs, tr))
        rep.append("BAD markers=%s" % (bad or "-"))
        ok = ons > 0 and offs > 0 and tr >= 2 and not bad
        rep.append("RESULT=%s" % ("PASS" if ok else "FAIL"))
        open(os.path.join(ART, "e10-report.txt"), "w").write("\n".join(rep) + "\n")
        print("\n".join(rep)); return 0 if ok else 1
    finally:
        try: qd.kill_qemu(proc)
        except Exception: pass
        lease("release")

if __name__ == "__main__": sys.exit(main())
