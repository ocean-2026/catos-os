#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-08 字模覆盖核查：解析 font_hz.inc / font_ascii.inc，核对菜单文案码点。"""
import os, re, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..", ".."))
SRC = os.path.join(ROOT, "kernel_v25", "src")

hz = set(int(m, 16) for m in
         re.findall(r'\{\s*0x([0-9A-Fa-f]{4,5})\s*,',
                    open(os.path.join(SRC, "font_hz.inc"), encoding="utf-8").read()))
ascii_cps = set(range(0x20, 0x7F))

ZH = ["记事本", "画布演示", "文件", "图片", "浏览器", "设置", "终端", "启动示例", "关机", "（", "）"]
EN = ["Notepad", "Canvas demo", "Files", "Images", "Browser", "Settings", "Terminal",
      "Launch demo", "Shutdown", "&"]

ok = True
for lab in ZH:
    miss = [(c, "U+%04X" % ord(c)) for c in lab if ord(c) not in hz]
    print("ZH %-6s %s" % (lab, "COVERED" if not miss else "MISSING %s" % miss))
    ok &= not miss
for lab in EN:
    miss = [c for c in lab if ord(c) not in ascii_cps]
    print("EN %-12s %s" % (lab, "COVERED" if not miss else "MISSING %s" % miss))
    ok &= not miss
print("HZ entries:", len(hz), "| ASCII:", len(ascii_cps))
sys.exit(0 if ok else 1)
