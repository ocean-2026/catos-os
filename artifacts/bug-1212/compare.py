#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""BUG 对照：同一脚本在 .22 / .23 上复现 设置窗 打开→再开→崩溃。
抓串口（异常号/EIP/CR2/PANIC）+ 崩溃前后帧 PPM/PNG。只读复现，不改被测件。

走与 settings_1211_probe.py 相同的已验证链路：force_text -> 等提示符 ->
`gui shot-settings` 在持久桌面打开设置；第二次再开（open 内部先 close 再建）。
"""
import os, sys, time, re

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))

from qemu_driver import (boot, find_qemu, kill_qemu, cmd, sendkey, type_text,
                         wait_for_prompt, force_text)  # noqa: E402

ART = HERE
DELIVERY = os.path.join(REPO, "artifacts", "delivery")
ISOS = {
    "22": os.path.join(DELIVERY, "catos-v2.83.22.iso"),
    "23": os.path.join(DELIVERY, "catos-v2.83.23.iso"),
}
PORT = {"22": 4822, "23": 4823}

CRASH_RE = re.compile(
    r"(PANIC|#PF|#GP|#DF|#SS|#NP|exception|EIP|CR2|CR3|page fault|"
    r"fault at|null pointer|NULL pointer|KERNEL PANIC|BSOD|REGNUM|"
    r"exception number|vector|divide error|general protection)", re.I)


def shoot(sock, ppm, png, wait=1.0):
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, wait)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    ok = os.path.exists(ppm) and os.path.getsize(ppm) > 0
    if ok and png:
        try:
            from PIL import Image
            Image.open(ppm).convert("RGB").save(png)
        except Exception as e:
            print("PNG convert fail: %s" % e)
    return ok


def serial_tail(path, n=8000):
    if not os.path.exists(path):
        return ""
    return open(path, encoding="utf-8", errors="replace").read()[-n:]


def open_settings(sock, nth):
    type_text(sock, "gui shot-settings", wait=0.05)
    sendkey(sock, "ret", wait=0.3)
    time.sleep(6.0)


def run(tag, iso):
    serial = os.path.join(ART, "serial-%s.txt" % tag)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = find_qemu("/home/user/.local/bin/qemu-system-i386") or find_qemu()
    proc, sock = boot(qemu, iso, PORT[tag], serial=serial,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", "vmware"])
    print("== boot v2.83.%s (pid %s) ==" % (tag, proc.pid), flush=True)
    crashed = False
    try:
        force_text(sock)
        if not wait_for_prompt(sock, timeout=90.0):
            print("  WARN: no shell prompt", flush=True)

        open_settings(sock, 1)
        shoot(sock, os.path.join(ART, "frames-before", "settings-%s-1.ppm" % tag),
              os.path.join(ART, "frames-before", "settings-%s-1.png" % tag))

        open_settings(sock, 2)
        shoot(sock, os.path.join(ART, "frames-after", "settings-%s-2.ppm" % tag),
              os.path.join(ART, "frames-after", "settings-%s-2.png" % tag))

        txt = serial_tail(serial)
        hits = [ln for ln in txt.splitlines() if CRASH_RE.search(ln)]
        if hits:
            crashed = True
            print("  CRASH markers in serial:", flush=True)
            for ln in hits[:25]:
                print("   |", ln.strip(), flush=True)
        else:
            print("  no crash marker in serial", flush=True)
    finally:
        try:
            cmd(sock, "quit", 1.0)
        except Exception:
            pass
        kill_qemu(proc)
        time.sleep(1)
    return crashed


if __name__ == "__main__":
    results = {}
    for tag, iso in ISOS.items():
        try:
            results[tag] = run(tag, iso)
        except Exception as e:
            print("v2.83.%s run error: %r" % (tag, e), flush=True)
            results[tag] = "ERROR"
    print("== summary ==")
    for tag, r in results.items():
        print("v2.83.%s crash=%s" % (tag, r))
