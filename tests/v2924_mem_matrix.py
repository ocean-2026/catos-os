#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.4 内存矩阵实测（基线 ISO，无盘 Live -> 自动桌面）。

对 -m 32/64/128/256/512/1024/2048/4096 各测一轮：
  - 开机 -> GUI:desktop ready 墙钟
  - 桌面空闲窗口内 GUI:frame 打点（帧耗时 us / fps）
  - SURF:stat 末值（alloc_fail / surf / deg / heap）
  - Esc 回文本 shell 后 `mem` 的 VGA 文本（Total / PMM used / free frames）
结果写 artifacts/review/v2924/mem_matrix.json + 控制台表格。

用法:
    python3 tests/v2924_mem_matrix.py [32 64 128 ...]
"""
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v2924")
ISO = os.environ.get(
    "V2924_ISO", os.path.join(REPO, "artifacts", "delivery", "catos-v2.92.3.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2924-mem"
PORT = int(os.environ.get("V2924_MEM_PORT", "4780"))

DEFAULT_SIZES = [32, 64, 128, 256, 512, 1024, 2048, 4096]


def lease(action, minutes=10):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def rd(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def shot(sock, png):
    ppm = png[:-4] + ".ppm"
    for p in (ppm, png):
        if os.path.exists(p):
            os.remove(p)
    for _ in range(12):
        try:
            qd.cmd(sock, "screendump %s" % ppm, 0.5)
        except Exception:
            pass
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.5)
    try:
        from PIL import Image
        Image.open(ppm).save(png)
        os.remove(ppm)
    except Exception as e:  # noqa: BLE001
        print("   shot failed:", e)


def crash_marker(serial):
    for line in serial.splitlines():
        if re.search(r"CRASH:|PANIC|#PF|#UD|BSOD|triple", line):
            return line.strip()[:160]
    return None


def one(mem_mb, port):
    tag = "m%d" % mem_mb
    sp = os.path.join(ART, "mem-%s.serial.log" % tag)
    if os.path.exists(sp):
        os.remove(sp)
    os.environ["QEMU_MEM"] = str(mem_mb)
    print("== QEMU_MEM=%d ==" % mem_mb)
    t0 = time.time()
    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=None, serial=sp)
    out = {"mem_mb": mem_mb}
    try:
        ok = False
        while time.time() - t0 < 70:
            if "GUI:desktop ready" in rd(sp):
                ok = True
                break
            m = crash_marker(rd(sp))
            if m:
                out["crash"] = m
                break
            time.sleep(0.25)
        out["desktop_ready"] = ok
        out["t_desktop_s"] = round(time.time() - t0, 2)
        print("   desktop_ready=%s in %.2fs" % (ok, out["t_desktop_s"]))
        if not ok:
            return out
        time.sleep(2.0)
        shot(sock, os.path.join(ART, "mem-%s-desktop.png" % tag))
        # idle window: 8 s
        a = len(rd(sp))
        ta = time.time()
        time.sleep(8.0)
        seg = rd(sp)[a:]
        tb = time.time()
        fr = re.findall(r"GUI:frame n=(\d+) us=(\d+)", seg)
        ns = [int(n) for n, _ in fr]
        us = [int(u) for _, u in fr]
        out["idle_frames_logged"] = len(fr)
        if ns:
            dfr = (ns[-1] - ns[0]) if len(ns) > 1 else ns[0]
            out["idle_fps"] = round(dfr / max(0.001, tb - ta), 2)
        out["idle_us_avg"] = round(sum(us) / len(us), 1) if us else None
        out["idle_us_max"] = max(us) if us else None
        surf = re.findall(
            r"SURF:stat pool_used=(\d+) pool_peak=(\d+) alloc_fail=(\d+) surf=(\d+) deg=(\d+) heap=(\d+)",
            rd(sp))
        if surf:
            u, pk, af, sf, dg, hp = [int(v) for v in surf[-1]]
            out.update(surf_alloc_fail=af, surf=sf, degraded=dg, heap=hp,
                       pool_peak=pk)
        # Esc -> text shell -> mem
        qd.sendkey(sock, "esc", 1.0)
        pr = qd.wait_for_prompt(sock, timeout=20.0, poll=0.4)
        out["shell_prompt"] = pr
        if pr:
            qd.type_text(sock, "mem", 0.05)
            qd.sendkey(sock, "ret", 1.2)
            scr = qd.read_screen(sock)
            out["mem_screen"] = scr
            shot(sock, os.path.join(ART, "mem-%s-mem.png" % tag))
            for l in scr.splitlines():
                if any(k in l for k in ("Total approx", "PMM allocator",
                                        "Upper memory", "Lower memory")):
                    print("   mem| " + l.strip()[:120])
        print("   idle: frames=%s fps=%s us_avg=%s us_max=%s" % (
            out.get("idle_frames_logged"), out.get("idle_fps"),
            out.get("idle_us_avg"), out.get("idle_us_max")))
        print("   surf: alloc_fail=%s surf=%s deg=%s heap=%s peak=%s" % (
            out.get("surf_alloc_fail"), out.get("surf"), out.get("degraded"),
            out.get("heap"), out.get("pool_peak")))
    finally:
        qd.kill_qemu(proc)
    return out


def main():
    os.makedirs(ART, exist_ok=True)
    which = sys.argv[1:] or DEFAULT_SIZES
    which = [int(x) for x in which]
    lease("acquire", 15)
    res = []
    try:
        for i, m in enumerate(which):
            res.append(one(m, PORT + i))
    finally:
        lease("release")
    path = os.path.join(ART, "mem_matrix.json")
    old = []
    if os.path.exists(path):
        try:
            old = json.load(open(path))
        except Exception:
            old = []
    keep = [r for r in old if r.get("mem_mb") not in {x["mem_mb"] for x in res}]
    json.dump(keep + res, open(path, "w"), indent=1)
    print("\n=== summary ===")
    for r in res:
        print({k: v for k, v in r.items() if k != "mem_screen"})


if __name__ == "__main__":
    main()
