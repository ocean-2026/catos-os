#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.95 GUI 链路性能测量探针（before/after 复用同一份脚本）。

三场景由内核夹具 `gui perfbench <mode>` 在客态跑真实 gui_idle_step 节拍：
  static  静态桌面（无注入，3-tick 节流帧）
  mouse   指针沿矩形轨迹注入绝对移动（hover 重绘 + 光标 hide/show）
  drag    开窗后按住标题条拖拽（move_only / surface 复用路径）

夹具结束后 dump GUI:perf（整帧 us 环）与 RENDER:stage_us（阶段耗时环）到串口。

用法：
  PHASE=before SCEN=all python3 perf_probe.py
  PHASE=after  SCEN=static,mouse,drag python3 perf_probe.py

产物落在 artifacts/review/v295-perf/<PHASE>/：
  serial-<scen>.log   串口全量（含 GUI:perf / RENDER:stage_us / PERFBENCH 行）
  shot-<scen>.png     观感截图（真实桌面）
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
TESTS = os.path.join(ROOT, "tests")
sys.path.insert(0, TESTS)
import qemu_driver as q

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
PHASE = os.environ.get("PHASE", "before")
SCEN = os.environ.get("SCEN", "all")
OUT = os.path.join(HERE, PHASE)
os.makedirs(OUT, exist_ok=True)
PORT = int(os.environ.get("PORT", "4631"))

SCENS = ["static", "mouse", "drag"] if SCEN == "all" else SCEN.split(",")


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def shoot(s, name):
    ppm = os.path.join(OUT, name + ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    png = os.path.join(OUT, "shot-" + name + ".png")
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        print("SHOT", png)
    except Exception as e:
        print("shot png fail", e)


def main():
    serial = os.path.join(OUT, "serial-all.log")
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu(None)
    proc, sock = q.boot(qemu, ISO, PORT,
                         extra_args=["-smp", "1", "-cpu", "qemu32",
                                     "-serial", "file:" + serial])
    try:
        if not q.reach_text_shell(sock, serial, timeout=120.0):
            print("FATAL: no shell")
            return 3
        do(sock, "clear", 0.4)

        for scen in SCENS:
            scen_log = os.path.join(OUT, "serial-%s.log" % scen)
            if os.path.exists(scen_log):
                os.remove(scen_log)
            # 每条 perfbench 独立夹具：起新桌面 -> 跑 120 tick -> dump -> 退桌面。
            do(sock, "gui perfbench %s" % scen, 3.0)
            time.sleep(1.0)
            try:
                with open(serial, errors="ignore") as f:
                    data = f.read()
                with open(scen_log, "w") as f:
                    f.write(data)
            except Exception as e:
                print("serial copy fail", e)

        # 真实桌面观感截图（最后进一次桌面）
        do(sock, "desktop", 5.0)
        time.sleep(3.0)
        for scen in SCENS:
            shoot(sock, scen)
        q.sendkey(sock, "esc", 2.0)
    finally:
        try:
            do(sock, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(proc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
