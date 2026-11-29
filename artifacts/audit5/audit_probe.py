#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""audit5 -- 独立只读功能审探针。不改产品源码；串口/截图落本目录。

口径同 artifacts/final5/m2_probe.py：
  每例独立起 QEMU（-m 256 -smp 1 -cpu qemu32 -vga std -net none -display none）；
  force_text(settle=10) -> wait_for_prompt -> 主机先送 `gfx gfx24` -> 跑 gui 探针 ->
  轮询串口摘要 marker -> screendump 转 PNG。
ISO = kernel_v25/catos-v2.82.iso（源 commit 357a00e）。
"""
import os, sys, time, subprocess, socket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q

ISO = os.path.join(REPO, "kernel_v25", "catos-v2.82.iso")
OUT = HERE
os.makedirs(OUT, exist_ok=True)
PORT0 = 4860

# name: 日志后缀 / 串口 marker / gui 命令 / 截图列表 / 探针后等待秒数
CASES = [
    # ① 拖拽残影
    ("a1-drag",          "GUI:drag",       "gui drag",            ["a1-drag.png"],            4.0),
    ("a1-drag-shot",     "GUI:frame",      "gui shot-drag",       ["a1-drag-shot.png"],       4.0),
    ("a1-drag-fling",    "GUI:frame",      "gui shot-free-interact", ["a1-drag-fling.png"],   4.0),
    ("a1-drag-crop",     "GUI:frame",      "gui shot-crop",       ["a1-drag-crop.png"],       4.0),
    # ③ 滚动
    ("a3-scroll-term",       "SCROLL:term up",       "gui scroll-term",       ["a3-term-mid.png"],        4.0),
    ("a3-scroll-term-bottom","SCROLL:term bottom",  "gui scroll-term-bottom",["a3-term-bottom.png"],     4.0),
    ("a3-scroll-note",       "SCROLL:note up top=37 total=60", "gui scroll-note", ["a3-note-mid.png"],        4.0),
    # ④ 汉化
    ("a4-menu",          "GUI:frame",      "gui shot-menu",       ["a4-menu.png"],            4.0),
    ("a4-accel",         "GUI:menu-accel", "gui menu-accel",       ["a4-accel.png"],           4.0),
    ("a4-titles",        "TB:entry",      "mw tb",               ["a4-titles.png"],          4.0),
    # ⑤ 浏览器
    ("a5-br-edit",       "BR:edit",        "brcase edit",         ["a5-br-edit.png"],         4.0),
    ("a5-br-hist",       "BR:fwd",         "brcase hist",         ["a5-br-hist.png"],         4.0),
    ("a5-br-error",      "BR:error",       "brcase error",        ["a5-br-error.png"],        4.0),
    ("a5-br-two",        "BROWSER:inst",  "brcase two",          ["a5-br-two.png"],          4.0),
    # ⑥ 任务栏
    ("a6-tb-two",        "TB:entry",       "mw tb",               ["a6-tb-two.png"],          4.0),
    ("a6-tb-active",     "TB:entry",       "mw tbactive",         ["a6-tb-active.png"],       4.0),
    ("a6-tb-close",      "TB:entry",       "mw tbclose",          ["a6-tb-close.png"],        4.0),
    # 附加：多实例隔离抽查
    ("ax-mw-term",       "MW:term",        "mw term",             ["ax-mw-term.png"],         4.0),
    ("ax-mw-fm",         "MW:fm",         "mw fm",               ["ax-mw-fm.png"],           4.0),
]


def boot_serial(serial, port):
    vga = os.environ.get("VGA", "std")
    qemu = q.find_qemu() or os.path.expanduser("~/bin/qemu-system-i386")
    cmd = [qemu, "-m", "256", "-smp", "1", "-cpu", "qemu32",
           "-vga", vga, "-no-reboot", "-net", "none", "-display", "none",
           "-boot", "order=d", "-cdrom", ISO,
           "-serial", "file:" + serial,
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor")


def shoot(s, png):
    ppm = png.replace(".png", ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    dl = time.time() + 10
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        os.remove(ppm)
    except Exception as e:
        print("  PNG fail", e)


def wait_marker(serial, marker, timeout=25.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            txt = open(serial, encoding="utf-8", errors="replace").read()
            if marker in txt:
                return txt
        except OSError:
            pass
        time.sleep(0.3)
    return open(serial, encoding="utf-8", errors="replace").read()


def wait_ready_serial(serial, timeout=90.0):
    """启动默认即 gfx24；文本控制台不可读，改轮询串口 'shell prompt ready'。"""
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            if "shell prompt ready" in open(serial, encoding="utf-8", errors="replace").read():
                return True
        except OSError:
            pass
        time.sleep(1.0)
    return False


def run_case(idx, name, marker, gui_cmd, shots, settle):
    serial = os.path.join(OUT, "serial-%s.log" % name)
    if os.path.exists(serial):
        os.remove(serial)
    proc, s = boot_serial(serial, PORT0 + idx)
    try:
        if not wait_ready_serial(serial):
            raise RuntimeError("no prompt ready marker")
        time.sleep(2.5)
        # 中文口径：每客人机 tmpfs 不持久，先 `lang zh`。
        q.type_text(s, "lang zh", 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(1.0)
        bare = gui_cmd[4:] if gui_cmd.startswith("gui ") else gui_cmd
        q.type_text(s, "gui " + bare, 0.05)
        q.sendkey(s, "ret", 1.0)
        txt = wait_marker(serial, marker)
        # 探针函数 gui_end() 后回文本模式：marker 一到立即截图，不留后置 sleep。
        for rel in shots:
            shoot(s, os.path.join(OUT, rel))
        time.sleep(settle * 0.25)
        hits = [l.strip() for l in txt.splitlines() if marker.split()[0] in l]
        print("[%s] -> %s" % (gui_cmd, shots[0]))
        for l in hits[:12]:
            print("   ", l)
        if not hits:
            print("    !! marker %s not found" % marker)
        return txt
    finally:
        q.kill_qemu(proc)
        time.sleep(1)


def cursor_case(idx):
    """② 鼠标局部刷新：空闲稳态帧 + 移动帧各留一条串口/截图。"""
    name = "a2-cursor"
    serial = os.path.join(OUT, "serial-%s.log" % name)
    if os.path.exists(serial):
        os.remove(serial)
    proc, s = boot_serial(serial, PORT0 + idx)
    try:
        if not wait_ready_serial(serial):
            raise RuntimeError("no prompt ready marker")
        time.sleep(2.5)
        q.type_text(s, "lang zh", 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(1.0)
        q.type_text(s, "gui", 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(6.0)
        idle = open(serial, encoding="utf-8", errors="replace").read()
        q.type_text(s, "gui perf reset", 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(1.0)
        # 相对移动两次，制造光标 old/new 精灵损伤帧。
        q.cmd(s, "mouse_move 120 80", 0.3)
        time.sleep(0.7)
        shoot(s, os.path.join(OUT, "a2-cursor-a.png"))
        q.cmd(s, "mouse_move 180 60", 0.3)
        time.sleep(0.7)
        shoot(s, os.path.join(OUT, "a2-cursor-b.png"))
        q.type_text(s, "gui perf", 0.05)
        q.sendkey(s, "ret", 1.0)
        time.sleep(2.0)
        txt = open(serial, encoding="utf-8", errors="replace").read()
        print("[cursor] idle/move frames + perf dump")
        for l in txt.splitlines():
            ls = l.strip()
            if ls.startswith("GUI:frame") or ls.startswith("GUI:perf") or ls.startswith("GUI:shadow"):
                print("   ", ls)
        return txt
    finally:
        q.kill_qemu(proc)
        time.sleep(1)


def main():
    only = set(sys.argv[1:])
    idx = 0
    if not only or "cursor" in only:
        cursor_case(idx); idx += 1
    for name, marker, gui_cmd, shots, settle in CASES:
        if only and name not in only:
            idx += 1
            continue
        run_case(idx, name, marker, gui_cmd, shots, settle)
        idx += 1
    print("done")


if __name__ == "__main__":
    main()
