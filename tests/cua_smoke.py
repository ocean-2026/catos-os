#!/usr/bin/env python3
"""cua_smoke.py -- CLI CUA 冒烟门禁（gui open / dump / click / key / quit over SSH）。

验证的是一条完整链路，不是单函数：
  文本控制台 `sshd -d` 起监听 → `gui open term` 引导桌面并常驻 →
  host 侧经 SSH 发 `gui dump / open / click / type / hit / quit` →
  内核回 `CUA:` 机读行 → 最后 `gui quit` 收桌面，串口见到 `CUA:desktop down`。

用法：
    python3 tests/cua_smoke.py [iso] [--line cua-smoke] [--keep]

约定：
  - QEMU 必须经 tools/qemu_window.sh 取时隙后再跑（单隙 ≤15 分钟）；
  - guest 用默认 -vga（不需要 screendump，也就不需要 -vga vmware）；
  - SSH 端口默认 2222，可用 --ssh-port 改。
"""
from __future__ import annotations

import argparse
import os
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (find_qemu, boot, kill_qemu, type_text,  # noqa: E402
                         sendkey, reach_text_shell, screen_text)

SSH_PORT = 2222
MON_PORT = 4613
ART = os.path.join(REPO, "artifacts", "gate")
CUA = os.path.join(REPO, "tools", "catos_cua.py")

results: list[tuple[str, bool, str]] = []


def step(name: str, ok: bool, note: str = "") -> None:
    results.append((name, bool(ok), note))
    print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note), flush=True)


def serial_has(path: str, needle: str, timeout: float = 0.0) -> bool:
    deadline = time.time() + timeout
    while True:
        try:
            txt = open(path, errors="ignore").read()
        except OSError:
            txt = ""
        if needle in txt:
            return True
        if time.time() >= deadline:
            return False
        time.sleep(1.0)


def cua(*args: str, timeout: float = 90.0, retries: int = 2):
    """跑一次 catos_cua.py --ssh，返回 (rc, stdout+stderr)。

    guest 的 sshd 是单会话顺序 accept（ssh.c 既有实现），相邻两条 exec 挨得太紧时
    有概率卡在上一连接的收尾上，表现为传输层超时 rc=9。这属于传输层抖动，不是命令
    失败，所以只在 rc==9 时重试，功能断言一律不重试（免得掩盖真问题）。
    """
    argv = [sys.executable, CUA, "--ssh", "127.0.0.1:%d" % SSH_PORT,
            "--user", "root", "--quiet"] + list(args)
    rc, out = 9, "TIMEOUT"
    for _ in range(retries):
        try:
            p = subprocess.run(argv, capture_output=True, text=True, timeout=timeout)
            rc, out = p.returncode, (p.stdout or "") + (p.stderr or "")
        except subprocess.TimeoutExpired:
            rc, out = 9, "TIMEOUT"
        if rc != 9:
            break
        time.sleep(1.2)
    return rc, out


def parse_wins(text: str) -> dict[str, dict]:
    out = {}
    for line in text.replace("\r", "").split("\n"):
        if not line.startswith("CUA:win"):
            continue
        kv = {}
        for tok in line.split()[1:]:
            k, sep, v = tok.partition("=")
            if sep:
                kv[k] = v
        if "name" in kv:
            out[kv["name"]] = kv
    return out


def port_open(port: int, timeout: float) -> bool:
    """host 侧直连 guest 的转发端口：sshd 的 vga_write 不上串口，
    所以「起来了没」只能靠 TCP 能不能连上，不能读串口文本。"""
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            s = socket.create_connection(("127.0.0.1", port), 2)
            s.close()
            return True
        except OSError:
            time.sleep(1.0)
    return False


def main(argv=None) -> int:
    global SSH_PORT
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", nargs="?", default=os.path.join(REPO, "kernel_v25", "catos.iso"))
    ap.add_argument("--ssh-port", type=int, default=SSH_PORT)
    ap.add_argument("--keep", action="store_true", help="跑完不杀 guest（排障用）")
    args = ap.parse_args(argv)
    SSH_PORT = args.ssh_port

    os.makedirs(ART, exist_ok=True)
    stamp = time.strftime("%H%M%S")
    serial = "/tmp/cua-smoke-%s.log" % stamp
    log = os.path.join(ART, "cua-smoke-%s.log" % stamp)

    qemu = find_qemu(None)
    if not qemu:
        print("qemu-system-i386 not found")
        return 2
    if not os.path.exists(args.iso):
        print("FATAL: iso missing:", args.iso)
        return 2

    proc = None
    try:
        proc, s = boot(qemu, args.iso, MON_PORT, serial=serial, extra_args=[
            # -vga vmware：与既有 GUI 门禁同一档，svga/VBE24 后端才起得来
            "-vga", "vmware",
            "-netdev", "user,id=n0,hostfwd=tcp::%d-:22" % SSH_PORT,
            "-device", "e1000,netdev=n0",
        ])
        if not reach_text_shell(s, serial, timeout=150.0):
            step("boot -> text shell", False, "no prompt in serial log")
            return 3
        step("boot -> text shell", True, os.path.basename(serial))

        # 1) sshd 起监听（USERAUTH 现状直接 SUCCESS，本门禁不测认证）
        #    只探 TCP 端口会把 guest 的单会话 accept 循环卡在一个没握手就断开的
        #    连接上，后续真实 exec 全部空回包；所以直接用一条真命令来探活。
        type_text(s, "sshd -d")
        sendkey(s, "ret", 2.0)
        time.sleep(8.0)          # 等 DHCP + 监听就绪；stealth 探测见下方 retry
        step("sshd -d started", True, "8s settle, liveness proven by first exec")

        # 2) gui open term：无桌面 → 引导进桌面并常驻（阻塞 shell）
        type_text(s, "gui open term")
        sendkey(s, "ret", 2.0)
        desk = serial_has(serial, "CUA:desktop up", timeout=40.0)
        step("gui open term boots desktop", desk,
             "CUA:desktop up" if desk else "no CUA:desktop up")
        if not desk:
            # 失败必须能自证：命令行有没有到 cua.c（CUA:cmd）、VBE24 有没有起
            # （CUA:desktop fail）、控制台现在长什么样（屏幕文本）。
            raw = open(serial, errors="ignore").read() if os.path.exists(serial) else ""
            for probe in ("CUA:cmd", "CUA:desktop fail", "IB:desktop-up", "IB:desktop-fail"):
                print("   probe %-20s %s" % (probe, "YES" if probe in raw else "no"))
            try:
                print("   screen:", repr(screen_text(s)[-500:]))
            except Exception as e:                    # noqa: BLE001
                print("   screen: <unavailable %s>" % e)
            return 3

        # 3) SSH 侧只读转储：应看到 term 实例（同时也是 sshd 活着的证明）
        rc, out = 1, ""
        for _ in range(25):
            rc, out = cua("dump", "windows")
            if rc == 0 and "CUA:ok cmd=dump" in out:
                break
            time.sleep(1.5)
        step("ssh gui dump windows rc=0", rc == 0 and "CUA:ok cmd=dump" in out, out.strip()[-160:])
        wins = parse_wins(out)
        step("dump lists term", "term" in wins, str(list(wins)))
        term = wins.get("term", {})

        # 4) SSH 侧开第二个窗
        rc, out = cua("open", "notepad")
        step("ssh gui open notepad", rc == 0 and "cmd=open name=notepad" in out, out.strip()[-160:])
        rc, out = cua("dump", "windows")
        wins = parse_wins(out)
        step("dump lists notepad", "notepad" in wins, str(list(wins)))
        np = wins.get("notepad", {})

        # 5) 点记事本标题条（几何取自上一步 dump，不猜坐标）
        if np:
            cx = int(np["x"]) + max(20, int(np["w"]) // 3)
            cy = int(np["y"]) + 10
            rc, out = cua("click", str(cx), str(cy))
            step("click notepad title (%d,%d)" % (cx, cy), rc == 0 and "cmd=click" in out,
                 out.strip()[-120:])
            rc, out = cua("hit", str(cx), str(cy))
            step("hit returns a block", rc == 0 and "blk=" in out and "blk=0" not in out,
                 out.strip()[-120:])
        else:
            step("click notepad title", False, "no notepad geometry")

        # 6) 键盘注入：打字 + 回车
        rc, out = cua("type", "abc")
        step("keyboard type abc", rc == 0 and "cmd=type n=3" in out, out.strip()[-120:])
        rc, out = cua("key", "enter")
        step("key enter", rc == 0 and "cmd=key" in out, out.strip()[-120:])

        # 7) 失败码口径：未知窗口名必须 rc=2，不准静默开错窗
        rc, out = cua("open", "nosuchwin")
        step("open unknown name -> rc=2", rc == 2 and "rc=2" in out, out.strip()[-120:])

        # 8) 收桌面
        rc, out = cua("quit")
        step("ssh gui quit rc=0", rc == 0, out.strip()[-120:])
        down = serial_has(serial, "CUA:desktop down", timeout=20.0)
        step("desktop down after quit", down)

        # 9) term 几何回读（给截图/回归复用的一份自证）
        if term:
            step("term geometry sane",
                 int(term.get("w", 0)) > 0 and int(term.get("h", 0)) > 0 and
                 int(term.get("x", -1)) >= 0,
                 "x=%s y=%s w=%s h=%s" % (term.get("x"), term.get("y"),
                                          term.get("w"), term.get("h")))
    finally:
        if proc and not args.keep:
            kill_qemu(proc)
        try:
            txt = open(serial, errors="ignore").read()
        except OSError:
            txt = ""
        with open(log, "w", encoding="utf-8") as f:
            f.write("# cua_smoke %s\n" % time.strftime("%Y-%m-%d %H:%M:%S"))
            for n, ok, note in results:
                f.write("%-4s %-44s %s\n" % ("PASS" if ok else "FAIL", n, note))
            f.write("\n--- serial ---\n" + txt[-20000:])
        print("\nlog:", log)

    bad = [r for r in results if not r[1]]
    print("\n%d/%d PASS" % (len(results) - len(bad), len(results)))
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
