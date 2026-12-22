#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.2 shutdown 修复实拍（最终交付 ISO 默认配置：无盘 Live → 自动桌面）。

S1  Live → 桌面 → Esc 回 shell → `shutdown`           : pending 态此前被拒（request refused），现在应真断电 rc=0
S2  Live → 桌面 → Alt+N 开始菜单 → ↓×8 → Enter（关机）: GUI 菜单路径（menu_run_action → sys_shutdown(0)）
S3  Live → 桌面 → Esc → `reboot`                      : 统一入口 mode=1（SHUTDOWN: reason=deliberate-reboot）
"""
import os
import subprocess
import sys
import time

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v2922")
ISO = os.environ.get("V2922_ISO", os.path.join(REPO, "artifacts", "delivery", "catos-v2.92.2.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2922-shut"
PORT = int(os.environ.get("V2922_SHUT_PORT", "4730"))


def lease(action, minutes=10):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def rd(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def wait_serial(path, needle, timeout=60.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in rd(path):
            return True
        time.sleep(0.4)
    return False


def shot(sock, png):
    ppm = png[:-4] + ".ppm"
    for p in (ppm, png):
        if os.path.exists(p):
            os.remove(p)
    for _ in range(12):
        try:
            qd.cmd(sock, "screendump %s" % ppm, 0.5)
        except Exception:
            pass
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.5)
    try:
        Image.open(ppm).save(png)
        os.remove(ppm)
    except Exception as e:  # noqa: BLE001
        print("   shot failed:", e)


def lines(txt):
    return [l.strip() for l in txt.splitlines()
            if "SHUTDOWN" in l or "[acpi]" in l or "reason=" in l or "GUI:menu" in l]


def wait_exit(proc, timeout=30.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        rc = proc.poll()
        if rc is not None:
            return rc, time.time() - t0
        time.sleep(0.4)
    return None, time.time() - t0


def boot_live(port, sp):
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=None, serial=sp)
    ok = wait_serial(sp, "GUI:desktop ready", timeout=70)
    return proc, sock, ok


def s1(port):
    print("== S1 live -> desktop -> Esc -> shell -> shutdown ==")
    sp = os.path.join(ART, "shut2-s1-shell.serial.log")
    proc, sock, ok = boot_live(port, sp)
    try:
        print("   desktop-ready=%s" % ok)
        time.sleep(2.0)
        qd.sendkey(sock, "esc", 1.0)
        pr = qd.wait_for_prompt(sock, timeout=20.0, poll=0.5)
        print("   esc->prompt=%s" % pr)
        qd.type_text(sock, "shutdown", 0.05)
        qd.sendkey(sock, "ret", 0.3)
        rc, dt = wait_exit(proc, 30.0)
        print("   S1 rc=%r after %.1fs" % (rc, dt))
        for l in lines(rd(sp))[-8:]:
            print("   S1| " + l[:200])
        print("   S1 VERDICT:", "PASS" if rc == 0 else "FAIL")
    finally:
        qd.kill_qemu(proc)


def move_by(sock, dx, dy):
    step = 120
    while dx or dy:
        sx = max(-step, min(step, dx))
        sy = max(-step, min(step, dy))
        qd.cmd(sock, "mouse_move %d %d" % (sx, sy), 0.25)
        dx -= sx
        dy -= sy


def s2(port):
    print("== S2 live -> desktop -> Alt+N menu -> mouse click 关机 button ==")
    sp = os.path.join(ART, "shut2-s2-menu.serial.log")
    proc, sock, ok = boot_live(port, sp)
    try:
        print("   desktop-ready=%s" % ok)
        time.sleep(2.0)
        qd.sendkey(sock, "alt-n", 0.8)
        time.sleep(1.0)
        shot(sock, os.path.join(ART, "shut2-s2-menu-open.png"))
        # 上游开始菜单左栏底部「关机」按钮（面板像素 54,923；PS/2 相对位移实测约 0.962 缩放 → 目标 56,960）
        move_by(sock, -1200, -1200)
        time.sleep(0.4)
        move_by(sock, 56, 960)
        time.sleep(0.6)
        shot(sock, os.path.join(ART, "shut2-s2-menu-row.png"))
        qd.cmd(sock, "mouse_button 1", 0.5)
        time.sleep(0.2)
        qd.cmd(sock, "mouse_button 0", 0.5)
        rc, dt = wait_exit(proc, 30.0)
        print("   S2 rc=%r after %.1fs" % (rc, dt))
        for l in lines(rd(sp))[-8:]:
            print("   S2| " + l[:200])
        print("   S2 VERDICT:", "PASS" if rc == 0 else "FAIL")
    finally:
        qd.kill_qemu(proc)


def s3(port):
    print("== S3 live -> desktop -> Esc -> shell -> reboot ==")
    sp = os.path.join(ART, "shut2-s3-reboot.serial.log")
    proc, sock, ok = boot_live(port, sp)
    try:
        print("   desktop-ready=%s" % ok)
        time.sleep(2.0)
        qd.sendkey(sock, "esc", 1.0)
        pr = qd.wait_for_prompt(sock, timeout=20.0, poll=0.5)
        print("   esc->prompt=%s" % pr)
        qd.type_text(sock, "reboot", 0.05)
        qd.sendkey(sock, "ret", 0.3)
        rc, dt = wait_exit(proc, 30.0)
        print("   S3 rc=%r after %.1fs" % (rc, dt))
        for l in lines(rd(sp))[-8:]:
            print("   S3| " + l[:200])
        txt = rd(sp)
        print("   S3 VERDICT:", "PASS" if ("reason=deliberate-reboot" in txt) else "FAIL")
    finally:
        qd.kill_qemu(proc)


def main():
    os.makedirs(ART, exist_ok=True)
    which = (sys.argv[1] if len(sys.argv) > 1 else "all").upper()
    lease("acquire", 12)
    try:
        if which in ("ALL", "S1"):
            s1(PORT)
        if which in ("ALL", "S2"):
            s2(PORT + 1)
        if which in ("ALL", "S3"):
            s3(PORT + 2)
    finally:
        lease("release")


if __name__ == "__main__":
    main()