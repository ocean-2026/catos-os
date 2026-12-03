#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.83 批1 窗口 chrome 探针：标题栏统一 / 宽度跟随 / 拖动 / 最小化 / 全屏。

真 QEMU：启动交付 ISO + 交付盘，进 shell，跑内核内探针 `gui tbar`，再开一次
记事本窗口截屏取证。

断言（序列化证据，全部来自 TBAR: 行）：
  W1  `TBAR:build` 记到 min/full/close 三个钮（统一 helper 生效）
  W2  `TBAR:probe same=1`：标题条宽度 == 窗口宽度（需求 2）
  W3  `TBAR:px same=1`：关闭钮心像素与标题条同色 = 钮不铺底（需求 1）
  W4  最小化：vis=0 mined=1 且 active=0（实例保留、焦点让出），focus 后 vis=1（需求 4）
  W5  全屏：w,h == 工作区 且 maxed=1；再点还原到原尺寸（需求 4）
  W6  拖标题带：dx=40 dy=30 且拖动中损伤覆盖旧框与新框（需求 3）
  W7  开机不再自建 sample：`gui tbar` 前后 registry 里只有记事本实例

用法：python3 tests/gui_tbar_probe.py [catos.iso]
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
OUT = os.path.join(ROOT, "artifacts", "v283", "tbar")
os.makedirs(OUT, exist_ok=True)
PORT = 4597
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-46s %s" % ("PASS" if ok else "FAIL", name, note))


def line(serial, prefix):
    for ln in serial.splitlines():
        if ln.strip().startswith(prefix):
            return ln.strip()
    return ""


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
        print("FATAL: qemu-system-i386 not found")
        return 3
    serial = os.path.join(OUT, "tbar.serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    p, s = q.boot(qemu, ISO, PORT, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])
    try:
        if not enter_shell(s):
            print("FATAL: no prompt")
            return 3
        do(s, "clear", 0.4)
        do(s, "gui tbar", 6.0)
        # 截图走 HMP（screendump 是监控器命令，不能当键盘输入）
        q.cmd(s, "screendump /tmp/tbar_desk.ppm", 2.0)
        # 另外三个窗口的标题栏也走同一 helper（serial 里的 TBAR:build 行）
        for comp in ("notepad", "files", "browser", "settings"):
            do(s, "gui audit %s" % comp, 3.0)
        q.cmd(s, "screendump /tmp/tbar_comp.ppm", 2.0)
        time.sleep(1.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)

    ser = open(serial, "r", errors="replace").read() if os.path.exists(serial) else ""

    build = line(ser, "TBAR:build")
    check("W1 helper 建三钮", all(kv(build, k, 0) > 0 for k in ("min", "full", "close")), build)

    pr = line(ser, "TBAR:probe root_w=")
    check("W2 标题条宽度跟随窗口内容宽", kv(pr, "same") == 1, pr)

    px = line(ser, "TBAR:btn bg=")
    check("W3 关闭钮不铺底（NO_FILL + 无描边）",
          kv(px, "nofill") == 1 and kv(px, "noborder") == 1, px)

    ms = line(ser, "TBAR:minstate")
    mr = line(ser, "TBAR:minrestore")
    check("W4 最小化：隐藏+让焦点", kv(ms, "vis") == 0 and kv(ms, "mined") == 1
          and kv(ms, "active") == 0, ms)
    check("W4b 任务栏/focus 还原", kv(mr, "vis") == 1 and kv(mr, "mined") == 0, mr)

    fl = line(ser, "TBAR:full w=")
    fo = line(ser, "TBAR:fulloff")
    want = None
    m = re.search(r"want=(\d+),(\d+)", fl)
    if m:
        want = (int(m.group(1)), int(m.group(2)))
    check("W5 全屏铺满工作区",
          fl and want and kv(fl, "w") == want[0] and kv(fl, "h") == want[1]
          and kv(fl, "maxed") == 1, fl)
    check("W5b 全屏可还原", kv(fo, "maxed") == 0 and kv(fo, "back") == 1, fo)

    k10 = line(ser, "TBAR:key10 ")
    k10r = line(ser, "TBAR:key10restore")
    check("W4c F10 键盘最小化/还原",
          kv(k10, "vis") == 0 and kv(k10r, "vis") == 1, k10 + " | " + k10r)

    dr = line(ser, "TBAR:drag")
    check("W6 拖标题带移动整窗", kv(dr, "dx") == 40 and kv(dr, "dy") == 30, dr)
    check("W6b 拖动中旧框+新框都重绘", kv(dr, "old") == 1 and kv(dr, "new") == 1, dr)

    builds = [ln.strip() for ln in ser.splitlines() if ln.strip().startswith("TBAR:build")]
    ok4 = len(builds) >= 4 and all(kv(b, "full", 0) > 0 and kv(b, "close", 0) > 0 for b in builds)
    # Settings 不上任务栏 → 无最小化钮；其余三个窗口有
    with_min = sum(1 for b in builds if kv(b, "full")) and any(kv(b, "min") == 0 for b in builds)
    check("W1b 四个窗口都走同一 helper", ok4, "builds=%d" % len(builds))
    check("W1c Settings 无最小化钮（无任务栏位）", bool(with_min),
          "min=0 行存在=%s" % any(kv(b, "min") == 0 for b in builds))

    roots = line(ser, "TBAR:roots")
    check("W7 开机不自建 sample（工作层根数 0）", kv(roots, "n") == 0, roots)

    total = len(results)
    ok = sum(1 for _, g in results if g)
    print("\ngui_tbar_probe: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
