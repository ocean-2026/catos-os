#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_repro_gate.py — T-2026-12-13-11 回归门禁（缺陷门）。

口径：
  * 场景：GUI -> Alt+T（长按）-> 开 Terminal -> 参数化鼠标轨迹；
  * 有效运行：IB:desktop-up 已出现且 GUI 帧数 >= 60（--require desktop）。
    2026-12-15 修正：原判据用 --require term（TERM:open），但本环境下
    alt-t 在 1280x1024 从未真正开出终端，旧 ISO 崩溃时 term_open 同样是
    false —— 用 term 做有效条件会让门永远 INVALID，判不出缺陷。
  * PASS：所有有效运行都无 #PF，且串口无 `BAD-BE` / `BAD-cur`；
  * FAIL：任一次触发 #PF，或出现野 be/mouse_cursor 槽（门禁红即缺陷复现）。

当前基线（f298b4e8 构建）上本门是 **RED**：缺陷未修，复现率见 summary。
故 gate_all 暂以 `|| true` 收集证据，人工确认后转硬门；修复补丁落地并
连续 3 轮 GREEN 后再去掉 `|| true`。

用法：
    python3 tests/pf_repro_gate.py [--runs 2] [--out DIR]
"""
import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=2)
    ap.add_argument("--duration", type=float, default=8.0)
    ap.add_argument("--out", default=None)
    a = ap.parse_args()
    out = a.out or os.path.join(REPO, "artifacts", "gate",
                                "pf-repro-" + __import__("time").strftime("%Y%m%d-%H%M%S"))
    cmd = [sys.executable, os.path.join(HERE, "pf_repro_mouse.py"),
           "--runs", str(a.runs), "--group", "terminal", "--require", "desktop",
           "--duration", str(a.duration), "--settle", "3",
           "--boot-settle", "8", "--min-frames", "60", "--out", out]
    print("+", " ".join(cmd))
    rc = subprocess.call(cmd)
    sp = os.path.join(out, "summary.json")
    if not os.path.exists(sp):
        print("PF-GATE: no summary.json -> FAIL")
        return 1
    s = json.load(open(sp))
    print("PF-GATE: valid=%d crashes=%d rate=%.1f%%"
          % (s["valid"], s["crashes"], s["rate_pct"]))
    if s["valid"] < a.runs:
        print("PF-GATE: 有效运行不足（场景未进入）-> FAIL")
        return 1
    if s["crashes"]:
        print("PF-GATE: #PF 复现 %d/%d -> FAIL（缺陷未闭合）"
              % (s["crashes"], s["valid"]))
        return 1
    # 野槽硬判：串口出现 BAD-BE / BAD-cur 也算红
    bad = 0
    for name in sorted(os.listdir(out)):
        f = os.path.join(out, name, "serial.log")
        if os.path.exists(f):
            t = open(f, "rb").read().decode("latin-1", "replace")
            bad += t.count("BAD-BE") + t.count("BAD-cur")
    if bad:
        print("PF-GATE: be/mouse_cursor 野槽 %d 次 -> FAIL" % bad)
        return 1
    print("PF-GATE: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())