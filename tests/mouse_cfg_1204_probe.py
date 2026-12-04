#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""GM-2026-12-04-01: Settings 鼠标设置探针（速度倍率 + 光标样式）。

固定端口 4734（regression-ports.md 顺延：本批次 GM-1204 专用）。

覆盖验收
--------
1. 串口：改动前 / 后各一条 `MOUSE:cfg speed=N style=<default|white>`，
   行内含 speed 与 style 字段。
2. 截图：Settings 鼠标设置项一张；默认轮廓箭头 / 纯白实心箭头各一张。
3. 持久化：落盘 -> 断电重启 -> 串口回读 `MOUSE:cfg speed=2 style=white`，
   并截图重启后 Settings 选中态。
4. 速度倍率：同一段 HMP 位移在 speed=1 与 speed=2 下 `_abs_x` 增量之比
   约为 1:2（脚本给出 d1 / d2 数字与比值）。
5. 钳位回归：1024x768 右下角 (1023,767)、800x600 (799,599) 均不越界。

用法
----
    python3 tests/mouse_cfg_1204_probe.py [--iso catos.iso] [--iso-800 img.iso]
                                           [--port 4734] [--art DIR]
退出码：0 = 全部断言通过；1 = 有失败；2 = 环境/镜像问题。
"""
import argparse
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(REPO, "kernel_v25", "catos_disk.img")
PE = os.path.join(REPO, "kernel_v25", "build", "kernel.pe")
ART = os.path.join(REPO, "artifacts", "v283", "guibatch-1204",
                    "10-mouse-settings")
os.makedirs(ART, exist_ok=True)
STAGE = os.path.join(tempfile.gettempdir(), "mouse_cfg_1204_%d" % os.getpid())
os.makedirs(STAGE, exist_ok=True)
DISK = os.path.join(STAGE, "mouse.cfg.img")
PORT = 4734

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok), note))
    print("%-4s %-42s %s" % ("PASS" if ok else "FAIL", name, note))


def read_serial(path):
    if not os.path.exists(path):
        return ""
    return open(path, "r", errors="replace").read()


def resolve_symbol(pe, name):
    if not os.path.isfile(pe):
        return None
    out = subprocess.run(["nm", pe], capture_output=True,
                         text=True).stdout
    for ln in out.splitlines():
        parts = ln.split()
        if len(parts) >= 3 and parts[2] == ("_" + name):
            return int(parts[0], 16)
    return None


def read_kdata(sock, addr):
    if addr is None:
        return None
    out = q.cmd(sock, "xp /1 0x%x" % addr, 0.4)
    m = re.findall(r"0x([0-9a-fA-F]{8})", out)
    if not m:
        return None
    v = int(m[-1], 16)
    if v >= 0x80000000:
        v -= 0x100000000
    return v


def start(iso, disk, port, serial):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    if os.path.exists(serial):
        os.remove(serial)
    cmdline = [qemu, "-m", "512", "-no-reboot", "-net", "none",
               "-cdrom", iso, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-serial", "file:" + serial,
               "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % disk]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port),
                                                  timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor on port %d" % port)


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def shot(s, name):
    ppm = os.path.join(STAGE, name + ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(s, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        return None
    dest = os.path.join(ART, name + ".ppm")
    shutil.copy2(ppm, dest)
    try:
        from PIL import Image
        png = os.path.join(ART, name + ".png")
        Image.open(ppm).save(png)
        return png
    except Exception:
        return dest


def zoom_cursor(name):
    """Crop the near-white sprite bbox (above the taskbar) and upscale x4."""
    ppm = os.path.join(ART, name + ".ppm")
    if not os.path.exists(ppm):
        return
    try:
        from PIL import Image
        im = Image.open(ppm).convert("RGB")
        px = im.load()
        W, H = im.size
        xs, ys = [], []
        for y in range(H - 24):
            for x in range(W):
                r, g, b = px[x, y]
                if r >= 250 and g >= 250 and b >= 250:
                    xs.append(x); ys.append(y)
        if not xs:
            return
        x0, x1 = max(0, min(xs) - 14), min(W, max(xs) + 15)
        y0, y1 = max(0, min(ys) - 14), min(H, max(ys) + 15)
        im.crop((x0, y0, x1, y1)).resize(
            ((x1 - x0) * 4, (y1 - y0) * 4), Image.NEAREST
        ).save(os.path.join(ART, name + "-zoom.png"))
    except Exception as e:
        print("zoom skip %s: %s" % (name, e))


def leave_gui(s):
    q.sendkey(s, "esc", 2.0)
    time.sleep(1.5)


def stop(proc, sock):
    try:
        do(sock, "poweroff", 1.0)
    except (ConnectionResetError, OSError):
        pass
    q.kill_qemu(proc)
    time.sleep(1.5)


def measure_x(sock, ax, rounds=5, step=40):
    """Same HMP relative displacement; return (x0, x1, delta)."""
    x0 = read_kdata(sock, ax)
    for _ in range(rounds):
        q.cmd(sock, "mouse_move +%d 0" % step, 0.25)
    time.sleep(0.5)
    x1 = read_kdata(sock, ax)
    if x0 is None or x1 is None:
        return x0, x1, None
    return x0, x1, x1 - x0


def push_corner(sock, rounds=10):
    for _ in range(rounds):
        q.cmd(sock, "mouse_move +400 +400", 0.3)
        time.sleep(0.3)


def main():
    global ART
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=ISO)
    ap.add_argument("--iso-800", default=os.path.join(REPO, "kernel_v25",
                    "build", "catos-800-1204.iso"))
    ap.add_argument("--pe-800", default=os.path.join(REPO, "kernel_v25",
                    "build", "kernel-800-1204.pe"))
    ap.add_argument("--port", type=int, default=PORT)
    ap.add_argument("--art", default=ART)
    ap.add_argument("--qemu")
    args = ap.parse_args()

    ART = args.art
    os.makedirs(ART, exist_ok=True)

    if os.path.exists(DISK):
        os.remove(DISK)
    shutil.copy2(SHIPPED, DISK)

    ax = resolve_symbol(PE, "abs_x")
    ay = resolve_symbol(PE, "abs_y")
    mx = resolve_symbol(PE, "m_max_x")
    my = resolve_symbol(PE, "m_max_y")
    print("MOUSECFG symbols: _abs_x=0x%x _abs_y=0x%x _m_max_x=0x%x _m_max_y=0x%x"
          % (ax or 0, ay or 0, mx or 0, my or 0))
    if ax is None or ay is None:
        print("MOUSECFG FAIL: cannot resolve _abs_x/_abs_y in %s" % PE)
        return 2
    # The 800x600 build lays statics out slightly differently; resolve its
    # pointers from the matching PE (fall back to the default ones).
    ax800 = resolve_symbol(args.pe_800, "abs_x") or ax
    ay800 = resolve_symbol(args.pe_800, "abs_y") or ay
    mx800 = resolve_symbol(args.pe_800, "m_max_x") or mx
    my800 = resolve_symbol(args.pe_800, "m_max_y") or my
    print("MOUSECFG 800 symbols: _abs_x=0x%x _abs_y=0x%x _m_max_x=0x%x _m_max_y=0x%x"
          % (ax800, ay800, mx800 or 0, my800 or 0))

    # ---- boot 1: defaults -> apply speed=2 style=white -> measure -> clamp --
    serial1 = os.path.join(ART, "serial-boot1.log")
    proc = sock = None
    try:
        proc, sock = start(args.iso, DISK, args.port, serial1)
        if not enter_shell(sock):
            print("FATAL: no prompt boot1")
            return 3
        do(sock, "clear", 0.4)

        log1 = read_serial(serial1)
        m_before = re.search(r"MOUSE:cfg speed=(\d+) style=(\w+)", log1)
        check("boot1 default cfg logged", m_before is not None,
              m_before.group(0) if m_before else "no MOUSE:cfg line")
        if m_before:
            check("boot1 default = speed 1 / default",
                  m_before.group(1) == "1" and m_before.group(2) == "default",
                  m_before.group(0))

        # Settings panel (default state) + default outline arrow.
        do(sock, "gui shot-settings", 2.5)
        time.sleep(2.0)
        shot(sock, "settings-default")
        q.cmd(sock, "mouse_move -300 -200", 0.5)
        time.sleep(0.5)
        shot(sock, "cursor-default")
        zoom_cursor("cursor-default")
        leave_gui(sock)

        # Apply speed=2, style=white through the Settings headless probe.
        do(sock, "gui setpanel-mouse 2 1", 2.5)
        time.sleep(1.5)
        log1 = read_serial(serial1)
        m_after = re.findall(r"MOUSE:cfg speed=(\d+) style=(\w+)", log1)
        check("after apply: speed=2 style=white",
              ("2", "white") in m_after,
              " ".join("%s=%s/%s" % (i, a, b)
                       for i, (a, b) in enumerate(m_after)))
        check("probe ack line present",
              "SETTINGS:mouse-probe speed=2 style=white" in log1,
              "SETTINGS:mouse-probe line")

        # Speed measurement: speed=2 first (move away from the right edge).
        q.cmd(sock, "mouse_move -300 0", 0.5)
        time.sleep(0.4)
        _, _, d2 = measure_x(sock, ax)
        print("MOUSECFG speed=2 delta_x=%s" % d2)

        do(sock, "gui setpanel-mouse 1 0", 2.5)
        time.sleep(1.0)
        q.cmd(sock, "mouse_move -300 0", 0.5)
        time.sleep(0.4)
        _, _, d1 = measure_x(sock, ax)
        print("MOUSECFG speed=1 delta_x=%s" % d1)

        if d1 is not None and d2 is not None and d1 > 0:
            ratio = d2 / d1
            check("ratio speed2:speed1 ~= 2:1",
                  1.6 <= ratio <= 2.4,
                  "d1=%d d2=%d ratio=%.2f" % (d1, d2, ratio))
        else:
            check("ratio speed2:speed1 ~= 2:1", False,
                  "d1=%s d2=%s" % (d1, d2))

        # Restore persisted state to speed=2 / white before reboot.
        do(sock, "gui setpanel-mouse 2 1", 2.5)
        time.sleep(1.0)

        # Re-enter the VBE24 GUI so the mouse ceiling matches the live
        # 1024x768 surface; leaving the GUI switches the backend back to the
        # console, and clamping there would test the wrong surface size.
        do(sock, "gui shot-settings", 2.5)
        time.sleep(2.0)

        # Settings panel with 2x/white selected (panel still on screen).
        shot(sock, "settings-mouse")

        # Clamp: 1024x768 corner (1023, 767), inside the live VBE24 surface.
        push_corner(sock)
        x1, y1 = read_kdata(sock, ax), read_kdata(sock, ay)
        c1x, c1y = read_kdata(sock, mx), read_kdata(sock, my)
        print("MOUSECFG 1024x768 corner=(%s,%s) ceiling=(%s,%s)"
              % (x1, y1, c1x, c1y))
        check("1024x768 corner clamp (1023,767)",
              x1 == 1023 and y1 == 767, "got (%s,%s)" % (x1, y1))
        check("1024x768 ceiling m_max=(1023,767)",
              c1x == 1023 and c1y == 767, "got (%s,%s)" % (c1x, c1y))
        shot(sock, "clamp-1024x768")

        # White solid arrow: move back into the interior, capture, zoom.
        q.cmd(sock, "mouse_move -300 -200", 0.5)
        time.sleep(0.5)
        shot(sock, "cursor-white")
        zoom_cursor("cursor-white")
        leave_gui(sock)
    finally:
        stop(proc, sock)

    # ---- boot 2: power cycle, same disk -> persisted readback ---------------
    serial2 = os.path.join(ART, "serial-boot2.log")
    proc = sock = None
    try:
        proc, sock = start(args.iso, DISK, args.port, serial2)
        if not enter_shell(sock):
            print("FATAL: no prompt boot2")
            return 3
        log2 = read_serial(serial2)
        m_persist = re.search(r"MOUSE:cfg speed=(\d+) style=(\w+)", log2)
        check("reboot persisted speed=2 style=white",
              m_persist is not None and m_persist.group(1) == "2"
              and m_persist.group(2) == "white",
              m_persist.group(0) if m_persist else "no line")
        do(sock, "gui shot-settings", 2.5)
        time.sleep(2.0)
        shot(sock, "settings-persist")
        leave_gui(sock)
    finally:
        stop(proc, sock)

    # ---- boot 3: 800x600 build -> corner (799, 599) -------------------------
    if os.path.isfile(args.iso_800):
        serial3 = os.path.join(ART, "serial-boot3-800.log")
        proc = sock = None
        try:
            proc, sock = start(args.iso_800, DISK, args.port, serial3)
            time.sleep(14.0)
            push_corner(sock, rounds=8)
            x3, y3 = read_kdata(sock, ax800), read_kdata(sock, ay800)
            c3x, c3y = read_kdata(sock, mx800), read_kdata(sock, my800)
            print("MOUSECFG 800x600 corner=(%s,%s) ceiling=(%s,%s)"
                  % (x3, y3, c3x, c3y))
            check("800x600 corner clamp (799,599)",
                  x3 == 799 and y3 == 599, "got (%s,%s)" % (x3, y3))
            check("800x600 ceiling m_max=(799,599)",
                  c3x == 799 and c3y == 599, "got (%s,%s)" % (c3x, c3y))
            shot(sock, "clamp-800x600")
        finally:
            stop(proc, sock)
    else:
        check("800x600 corner clamp (799,599)", False,
              "iso-800 not found at %s" % args.iso_800)

    fails = [n for n, ok, _ in results if not ok]
    print("MOUSECFG fails=%d" % len(fails))
    for n in fails:
        print("MOUSECFG  FAIL: " + n)
    print("MOUSECFG result=%d" % (0 if not fails else 1))

    # Persist the acceptance summary alongside the evidence so a lost console
    # session still leaves a machine-readable PASS/FAIL record.
    try:
        with open(os.path.join(ART, "probe-run.log"), "w") as f:
            for n, ok, note in results:
                f.write("%s %s %s\n" % ("PASS" if ok else "FAIL", n, note))
            f.write("MOUSECFG fails=%d\n" % len(fails))
            f.write("MOUSECFG result=%d\n" % (0 if not fails else 1))
    except OSError:
        pass
    return 0 if not fails else 1


if __name__ == "__main__":
    sys.exit(main())
