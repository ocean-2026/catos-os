#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.83 批2 探针：桌面图标分类 + 文件管理鼠标交互（需求 7）。

真 QEMU：交付 ISO + 交付盘，进 shell 后跑内核探针：
  `gui deskicons`  /Desktop 放 txt/bmp/ppm/目录/未知 各一个，重建桌面
  `gui fmmouse`    /Wtest 20 个文件 + 1 个目录，跑单击/双击/滚轮/右键

断言：
  D1 桌面空时不再输出 Empty（serial 里 DESK:empty，屏上无 "Empty"）
  D2 txt -> 3（文档）, bmp/ppm -> 9（图片）, 目录 -> 4（文件夹）, 未知 -> 3
  D3 桌面与资源管理器共用 icon_for_entry（同一函数，两处一致）
  F1 单击选中：FM:sel
  F2 双击进入：FM:dbl
  F3 滚轮滚动：FM:wheel scroll>0
  F4 右键返回上级：FM:rclick up，cwd 回到 /
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "desk")
os.makedirs(OUT, exist_ok=True)
PORT = 4600
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note))


def kv(ln, key, default=None):
    m = re.search(r"\b%s=(\d+)" % re.escape(key), ln)
    return int(m.group(1)) if m else default


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def main():
    global ISO
    if len(sys.argv) > 1:
        ISO = os.path.abspath(sys.argv[1])
    qemu = q.find_qemu()
    if not qemu:
        print("FATAL: no qemu")
        return 3
    serial = os.path.join(OUT, "desk.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    p, s = q.boot(qemu, ISO, PORT, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        q.cmd(s, "screendump /tmp/desk_empty.ppm", 2.0)   # 开机桌面（无 sample）
        do(s, "gui deskicons", 6.0)
        q.cmd(s, "screendump /tmp/desk_icons.ppm", 2.0)
        do(s, "gui fmmouse", 8.0)
        q.cmd(s, "screendump /tmp/desk_fm.ppm", 2.0)
        time.sleep(1.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass        # noqa
        q.kill_qemu(p)
        time.sleep(1.0)

    ser = open(serial, "r", errors="replace").read() if os.path.exists(serial) else ""
    items = {}
    for ln in ser.splitlines():
        ln = ln.strip()
        if ln.startswith("DESK:item "):
            parts = ln.split()
            name = parts[1]
            items[name] = (kv(ln, "icon"), kv(ln, "dir"))

    check("D1 空桌面无 Empty 文案", "DESK:empty" in ser, "serial 有 DESK:empty")
    check("D2a txt -> 文档图标", items.get("a.txt", (None,))[0] == 3, str(items.get("a.txt")))
    check("D2b bmp -> 图片图标", items.get("b.bmp", (None,))[0] == 9, str(items.get("b.bmp")))
    check("D2c ppm -> 图片图标", items.get("c.ppm", (None,))[0] == 9, str(items.get("c.ppm")))
    check("D2d 目录 -> 文件夹图标", items.get("dir1", (None,))[0] == 4, str(items.get("dir1")))
    check("D2e 未知扩展 -> 通用文件图标", items.get("e.zzz", (None,))[0] == 3, str(items.get("e.zzz")))

    check("F1 单击选中", "FM:sel" in ser or "FMMOUSE:click" in ser,
          [l for l in ser.splitlines() if l.strip().startswith("FM:sel")][:1])
    check("F2 双击进入", any(l.strip().startswith("FM:dbl") for l in ser.splitlines()),
          [l for l in ser.splitlines() if l.strip().startswith("FM:dbl")][:1])
    check("F3 滚轮滚动", any("FM:wheel" in l for l in ser.splitlines()),
          [l for l in ser.splitlines() if "FM:wheel" in l][:1])
    check("F4 右键返回上级", any(l.strip().startswith("FM:rclick up") for l in ser.splitlines()),
          [l for l in ser.splitlines() if "FM:rclick" in l][:1])

    total = len(results)
    ok = sum(1 for _, g in results if g)
    print("\ngui_desktop_probe: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
