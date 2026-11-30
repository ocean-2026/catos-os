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
FOCUS = re.compile(r"gui_focus_set\(")
RAISE = re.compile(r"gui_raise_to_front")
ALLOWED = {"registry.c", "input.c"}
MIGRATED = {"term.c", "notepad.c", "images.c", "filemgr.c"}

forbidden = {}
focus_cnt = {}
raise_cnt = {}
for fn in sorted(os.listdir(GUI)):
    if not fn.endswith(".c") or fn in ALLOWED:
        continue
    hook = focus = raise_ = 0
    with open(os.path.join(GUI, fn), encoding="utf-8", errors="replace") as fh:
        for line in fh:
            code = not line.strip().startswith(("/*", "*", "//"))
            if code and HOOK.search(line):
                hook += 1
            if code and FOCUS.search(line):
                focus += 1
            if code and RAISE.search(line):
                raise_ += 1
    if fn in MIGRATED:
        focus_cnt[fn] = focus
        raise_cnt[fn] = raise_
    if hook:
        forbidden[fn] = hook

migrated_cnt = 0
for fn in MIGRATED:
    migrated_cnt += forbidden.pop(fn, 0)
print("MIGRATED direct hook writes = %d" % migrated_cnt)
for fn in sorted(MIGRATED):
    print("  %s focus_set=%d raise=%d" % (fn, focus_cnt[fn], raise_cnt[fn]))
for fn, cnt in sorted(forbidden.items()):
    print("  pending-migration %s: %d" % (fn, cnt))

ok = migrated_cnt == 0
# 防绕过：已迁组件必须真的走 focus 入口（≥1），且 open 路径不得二次 raise（=0）。
for fn in MIGRATED:
    if focus_cnt[fn] < 1:
        print("FAIL %s: gui_focus_set() < 1" % fn); ok = False
    if raise_cnt[fn] != 0:
        print("FAIL %s: raise_to_front = %d (want 0)" % (fn, raise_cnt[fn])); ok = False

print("FOCUS_HOOK_GATE result=%d" % (1 if ok else 0))
sys.exit(0 if ok else 1)
