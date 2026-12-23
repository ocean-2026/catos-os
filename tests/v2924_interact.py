#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.4 交互节拍实测：空闲段 vs 鼠标活动段的帧率 / 帧耗时。

复用 qemu_driver；`--iso` 指定对照镜像。
  - idle 段：静置 5s，统计 GUI:frame 打点（空闲节流帧率）；
  - active 段：连续注入小幅相对 mouse_move 8s，统计活动段帧率与帧均 us。
v2.92.3 基线活动段被 3-tick 帧门控压到 ~30fps；v2.92.4 活动段待处理事件时
帧门控缩到 1 tick，活动帧率应明显高于基线，空闲帧率与基线一致。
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
ISO = os.environ.get("V2924_INTERACT_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2924-interact"
PORT = int(os.environ.get("V2924_INTERACT_PORT", "4800"))


def lease(action, minutes=12):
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


def frames(seg):
    fr = re.findall(r"GUI:frame n=(\d+) us=(\d+)", seg)
    ns = [int(n) for n, _ in fr]
    us = [int(u) for _, u in fr]
    return ns, us


def main():
    os.makedirs(ART, exist_ok=True)
    tag = os.environ.get("V2924_TAG", "new")
    sp = os.path.join(ART, "interact-%s.serial.log" % tag)
    if os.path.exists(sp):
        os.remove(sp)
    lease("acquire", 12)
    t0 = time.time()
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None, serial=sp)
    out = {"tag": tag, "iso": ISO}
    try:
        ok = False
        while time.time() - t0 < 70:
            if "GUI:desktop ready" in rd(sp):
                ok = True
                break
            time.sleep(0.25)
        out["desktop_ready"] = ok
        if not ok:
            print("desktop never ready")
            return
        time.sleep(2.0)

        # idle 5s
        a = len(rd(sp)); ta = time.time()
        time.sleep(5.0)
        seg = rd(sp)[a:]; tb = time.time()
        ns, us = frames(seg)
        out["idle_frames"] = len(ns)
        out["idle_fps"] = round((ns[-1] - ns[0]) / max(0.001, tb - ta), 2) if len(ns) > 1 else 0.0
        out["idle_us_avg"] = round(sum(us) / len(us), 1) if us else None

        # active 8s: continuous small relative moves
        a = len(rd(sp)); ta = time.time()
        end = ta + 8.0
        step = 6
        while time.time() < end:
            qd.cmd(sock, "mouse_move %d %d" % (step, 0), 0)
            qd.cmd(sock, "mouse_move %d %d" % (-step, 0), 0)
            time.sleep(0.05)
        tb = time.time()
        seg = rd(sp)[a:]
        ns, us = frames(seg)
        out["active_frames"] = len(ns)
        out["active_fps"] = round((ns[-1] - ns[0]) / max(0.001, tb - ta), 2) if len(ns) > 1 else 0.0
        out["active_us_avg"] = round(sum(us) / len(us), 1) if us else None
        print(json.dumps(out, indent=1))
        path = os.path.join(ART, "interact-%s.json" % tag)
        old = []
        if os.path.exists(path):
            try:
                old = json.load(open(path))
            except Exception:
                old = []
        json.dump(old + [out], open(path, "w"), indent=1)
    finally:
        qd.kill_qemu(proc)
        lease("release")


if __name__ == "__main__":
    main()
