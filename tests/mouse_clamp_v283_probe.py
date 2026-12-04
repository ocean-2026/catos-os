#!/usr/bin/env python3
"""mouse_clamp_v283_probe.py -- v2.83 P0 指针边界回归探针。

背景
----
v2.83 内核 `kernel_v25/src/mouse.c` 原先用编译期常量 799/599 在
`assemble_packet()` 里钳位绝对坐标；`render.c` 的 `switch_backend()` 每次
模式切换调用的 `mouse_clamp(px_w,px_h)` 只做一次性位置钳位，从不更新这两
个上限。v2.83 默认图形模式已是 1024x768，于是指针永远到不了 x>=800 /
y>=600，右下角图标点不到。

本探针在真实 QEMU 客人上复用 `qemu_driver` 的 boot / HMP `mouse_move` /
`screendump` 设施，直接经 monitor `xp` 读内核维护的绝对落点 `_abs_x /
_abs_y`（gfx24 下 0xB8000 文本平面读不回，不能靠 `read_screen` 读 `mouse`
命令行；这两个内核数据符号是落点最直接的证据）。

覆盖场景
--------
1. `--expect 1024x768`：把指针反复推到右下极限后，落点必须能到 (1023,767)。
2. `--expect 800x600`：800x600 构建下仍钳在 (799,599)，无越界。
3. `--switch-to 800x600`（在 1024x768 镜像上）：指针先走到画面内偏右下，
   运行期 `display mode 800x600` 重入后端后，原越界落点必须被拉回新边界
   内（x<=799, y<=599），客人不崩、monitor 仍应答。

用法
----
    python3 tests/mouse_clamp_v283_probe.py --iso <catos.iso> \
        --expect 1024x768 [--switch-to 800x600] [--art DIR] [--port N]

退出码：0 = 全部断言通过；1 = 有断言失败；2 = 环境/镜像问题。
"""
import argparse
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, kill_qemu, cmd,  # noqa: E402
                         type_text, sendkey, read_screen, wait_for_prompt)

# 固定私有端口（regression-ports.md 顺延：ime=4722，本探针 4723）。
PORT = 4723

EXPECT_BOUNDS = {
    "1280x1024": (1279, 1023),
    "1024x768": (1023, 767),
    "800x600":  (799, 599),
}


def resolve_symbol(pe, name):
    """Resolve a kernel data symbol to its load address via nm."""
    if not os.path.isfile(pe):
        return None
    out = subprocess.run(["nm", pe], capture_output=True, text=True).stdout
    for ln in out.splitlines():
        parts = ln.split()
        if len(parts) >= 3 and parts[2] == ("_" + name):
            return int(parts[0], 16)
    return None


def read_kdata(sock, addr):
    """Read one 32-bit kernel word via monitor xp; int(None) on failure."""
    if addr is None:
        return None
    out = cmd(sock, "xp /1 0x%x" % addr, 0.4)
    m = re.findall(r"0x([0-9a-fA-F]{8})", out)
    if not m:
        return None
    v = int(m[-1], 16)
    if v >= 0x80000000:
        v -= 0x100000000
    return v


def capture_ppm(sock, path):
    if os.path.exists(path):
        os.remove(path)
    cmd(sock, "screendump %s" % path, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(path) and os.path.getsize(path) > 0:
            break
        time.sleep(0.3)
    return os.path.exists(path) and os.path.getsize(path) > 0


def push_corner(sock, rounds=10, dx=400, dy=400):
    for _ in range(rounds):
        cmd(sock, "mouse_move +%d +%d" % (dx, dy), 0.3)
        time.sleep(0.3)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--expect", choices=list(EXPECT_BOUNDS), required=True)
    ap.add_argument("--switch-to", choices=list(EXPECT_BOUNDS))
    ap.add_argument("--art", default=os.path.join(REPO, "artifacts",
                                                   "v283", "mouse-clamp"))
    ap.add_argument("--port", type=int, default=PORT)
    ap.add_argument("--qemu")
    ap.add_argument("--settle", type=float, default=14.0)
    args = ap.parse_args()

    os.makedirs(args.art, exist_ok=True)
    qemu = find_qemu(args.qemu)
    if not qemu:
        print("MCLAMP FAIL: qemu not found")
        return 2

    pe = os.path.join(REPO, "kernel_v25", "build", "kernel.pe")
    ax = resolve_symbol(pe, "abs_x")
    ay = resolve_symbol(pe, "abs_y")
    mx = resolve_symbol(pe, "m_max_x")
    my = resolve_symbol(pe, "m_max_y")
    print("MCLAMP symbols: _abs_x=0x%x _abs_y=0x%x _m_max_x=0x%x _m_max_y=0x%x"
          % (ax or 0, ay or 0, mx or 0, my or 0))
    if ax is None or ay is None:
        print("MCLAMP FAIL: cannot resolve _abs_x/_abs_y in %s" % pe)
        return 2
    if mx is None or my is None:
        print("MCLAMP FAIL: cannot resolve _m_max_x/_m_max_y in %s" % pe)
        return 2

    want_x, want_y = EXPECT_BOUNDS[args.expect]
    serial = os.path.join(args.art, "serial-%s.log" % args.expect)
    fails = []

    proc = sock = None
    try:
        proc, sock = boot(qemu, args.iso, args.port,
                          extra_args=["-smp", "1", "-cpu", "qemu32",
                                      "-vga", "vmware",
                                      "-serial", "file:" + serial])
        time.sleep(args.settle)

        def pos():
            return read_kdata(sock, ax), read_kdata(sock, ay)

        def ceiling():
            return read_kdata(sock, mx), read_kdata(sock, my)

        x0, y0 = pos()
        print("MCLAMP boot  pos=(%s,%s) expect_surface=%s" % (x0, y0, args.expect))

        push_corner(sock)
        x1, y1 = pos()
        cx1, cy1 = ceiling()
        print("MCLAMP corner pos=(%s,%s) ceiling=(%s,%s) expect=(%d,%d)"
              % (x1, y1, cx1, cy1, want_x, want_y))
        shot = os.path.join(args.art, "corner-%s.ppm" % args.expect)
        capture_ppm(sock, shot)

        if x1 != want_x or y1 != want_y:
            fails.append("corner clamp: got (%s,%s), want (%d,%d)"
                         % (x1, y1, want_x, want_y))
        # L3 独立断言：内核上限必须随表面放开，而不只是落点被钳住。
        if cx1 != want_x or cy1 != want_y:
            fails.append("ceiling: m_max=(%s,%s), want (%d,%d)"
                         % (cx1, cy1, want_x, want_y))

        # 场景 3：运行期从大表面切到小表面，越界落点必须被拉回新边界。
        if args.switch_to:
            sx, sy = EXPECT_BOUNDS[args.switch_to]
            # 先走到画面内偏右下（能走到才说明边界已放开）。
            cmd(sock, "mouse_move -30 -60", 0.5)
            time.sleep(0.6)
            pre = pos()
            print("MCLAMP pre-switch pos=(%s,%s) -> %s" % (pre[0], pre[1],
                                                          args.switch_to))
            type_text(sock, "display mode %s" % args.switch_to)
            sendkey(sock, "ret", 1.0)
            time.sleep(6.0)
            post = pos()
            pcx, pcy = ceiling()
            print("MCLAMP post-switch pos=(%s,%s) ceiling=(%s,%s) bound=(%d,%d)"
                  % (post[0], post[1], pcx, pcy, sx, sy))
            shot2 = os.path.join(args.art, "switch-%s-to-%s.ppm"
                                 % (args.expect, args.switch_to))
            capture_ppm(sock, shot2)
            if post[0] is None or post[1] is None:
                fails.append("post-switch: guest unresponsive / symbols read failed")
            else:
                if post[0] > sx or post[1] > sy:
                    fails.append("post-switch OOB: (%d,%d) exceeds (%d,%d)"
                                 % (post[0], post[1], sx, sy))
                if post[0] < 0 or post[1] < 0:
                    fails.append("post-switch negative: (%d,%d)" % post)
                if pcx != sx or pcy != sy:
                    fails.append("post-switch ceiling: m_max=(%s,%s), want (%d,%d)"
                                 % (pcx, pcy, sx, sy))

        # 附：切回文本后端读 `mouse` 诊断行（文本面 0xB8000 可读），
        # 仅留诊断证据；文本表面 640x400，落点已按文本边界钳位。
        type_text(sock, "text")
        sendkey(sock, "ret", 1.0)
        sendkey(sock, "y", 0.6)
        sendkey(sock, "ret", 2.0)
        if wait_for_prompt(sock, timeout=20.0):
            type_text(sock, "mouse")
            sendkey(sock, "ret", 0.9)
            time.sleep(0.6)
            txt = read_screen(sock)
            mm = re.findall(r"mouse: x=(\d+) y=(\d+) btn=(\d+) "
                            r"sb=(\d+) pk=(\d+)", txt)
            if mm:
                print("MCLAMP mouse-diag text-mode: %s" % (" ".join(mm[-1])))
            else:
                print("MCLAMP mouse-diag: line not readable in text plane")

        print("MCLAMP surface=%s fails=%d" % (args.expect, len(fails)))
        for f in fails:
            print("MCLAMP  FAIL: " + f)
        print("MCLAMP result=%d" % (0 if not fails else 1))
        return 0 if not fails else 1
    finally:
        kill_qemu(proc)


if __name__ == "__main__":
    sys.exit(main())
