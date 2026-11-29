#!/usr/bin/env python3
"""P4-b focus 单点静态门禁（04-C3.3 F-2 / B3）。

口径：已迁入 registry 的组件（本批 = term）不得在业务路径直接写全局键/滚轮钩子；
钩子唯一合法写方是 registry.c 的 gui_focus_set 入口。input.c 是钩子槽定义与
inputbox 内部，豁免。

判定：
  - term.c 内 gui_set_key_hook / gui_set_wheel_hook 业务调用数必须为 0；
  - 其余未迁组件（filemgr/browser/notepad/canvas/images/settings/chrome）的直写
    仅计数上报，留待后续批次迁 registry，不在本门禁判失败。

用法: python3 tests/gui_focus_hook_gate.py
退出码 0 = term 直写 0；1 = term 仍有绕过 focus 入口的直写。
"""
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUI = os.path.join(REPO, "kernel_v25", "src", "gui")
HOOK = re.compile(r"gui_set_key_hook|gui_set_wheel_hook")
ALLOWED = {"registry.c", "input.c"}
MIGRATED = {"term.c"}

forbidden = {}
for fn in sorted(os.listdir(GUI)):
    if not fn.endswith(".c") or fn in ALLOWED:
        continue
    cnt = 0
    with open(os.path.join(GUI, fn), encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if HOOK.search(line) and not line.strip().startswith(("/*", "*", "//")):
                cnt += 1
    if cnt:
        forbidden[fn] = cnt

term = forbidden.pop("term.c", 0)
print("TERM direct hook writes = %d" % term)
for fn, cnt in sorted(forbidden.items()):
    print("  pending-migration %s: %d" % (fn, cnt))

ok = term == 0
print("FOCUS_HOOK_GATE result=%d" % (1 if ok else 0))
sys.exit(0 if ok else 1)
