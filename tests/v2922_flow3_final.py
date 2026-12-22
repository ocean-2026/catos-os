#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.2 开机自动进 desktop 实拍验证（最终交付 ISO 默认配置，不注入任何按键）。

冷启动矩阵（都不输入任何键鼠）：
  L1..L3  无盘 Live（-cdrom only）      : 期望 GUI:login auto system → GUI:desktop ready → 截图
  P1      已安装盘 pending              : 期望自动桌面 → Esc 回 shell → useradd/passwd 收口 done
                                            → `shutdown` 真断电（rc=0）→ 保存 done 盘
  D1,D2   已装盘 done（= P1 收口后）     : 期望 GUI:login auto system (autologin) → 桌面（不停登录卡片）

用法: python3 tests/v2922_flow2.py [L|P|D|all]
"""
import os
import shutil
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
OWNER = "v2922-flow"
PORT = int(os.environ.get("V2922_FLOW_PORT", "4720"))
DONE_DISK = "/tmp/catos_v2922_done_disk.img"
SRC_DISK = os.environ.get("V2922_SRC_DISK", os.path.join(REPO, "artifacts", "gate", "g18", "install-boot", "disk.img"))


def lease(action, minutes=12):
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
        return True
    except Exception as e:  # noqa: BLE001
        print("   shot failed:", e)
        return False


KEYS = ("IB:boot", "IB:installed", "IB:boot-branch", "BOOT:autostart", "GUI:login",
        "GUI:desktop", "INIT:", "IB:desktop", "SHUTDOWN", "[acpi]", "ACCT:",
        "GUI:bootanim done", "S9 shell prompt ready")


def show(tag, txt):
    for l in txt.splitlines():
        if any(k in l for k in KEYS):
            print("   %s| %s" % (tag, l.strip()[:200]))


def run_shell(s, cmd, wait=1.6):
    qd.type_text(s, cmd, wait=0.05)
    qd.sendkey(s, "ret", wait=0.2)
    time.sleep(wait)


def live_case(idx, port):
    tag = "L%d" % idx
    print("== %s no-disk Live cold boot #%d (no input) ==" % (tag, idx))
    sp = os.path.join(ART, "flow3-%s-live.serial.log" % tag.lower())
    if os.path.exists(sp):
        os.remove(sp)
    t0 = time.time()
    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=None, serial=sp)
    try:
        ok = wait_serial(sp, "GUI:desktop ready", timeout=90)
        dt = time.time() - t0
        print("   %s desktop-ready=%s in %.1fs" % (tag, ok, dt))
        time.sleep(2.5)
        shot(sock, os.path.join(ART, "flow3-%s-live-desktop.png" % tag.lower()))
        txt = rd(sp)
        show(tag, txt)
        bad = "GUI:login ready" in txt
        print("   %s VERDICT: %s (login-card=%s)" % (tag, "PASS" if (ok and not bad) else "FAIL", bad))
    finally:
        qd.kill_qemu(proc)


def pending_then_done(port):
    print("== P1 installed disk (pending) -> desktop -> Esc -> setup -> done -> shutdown ==")
    shutil.copyfile(SRC_DISK, DONE_DISK)
    sp = os.path.join(ART, "flow3-p1-pending.serial.log")
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=DONE_DISK, disk_only=True, serial=sp)
    try:
        ok = wait_serial(sp, "GUI:desktop ready", timeout=90)
        print("   P1 desktop-ready=%s" % ok)
        time.sleep(2.5)
        shot(sock, os.path.join(ART, "flow3-p1-pending-desktop.png"))
        show("P1a", rd(sp))
        qd.sendkey(sock, "esc", 1.0)
        pr = qd.wait_for_prompt(sock, timeout=25.0, poll=0.5)
        print("   P1 esc->prompt=%s" % pr)
        if not pr:
            qd.force_text(sock, settle=1.0)
            pr = qd.wait_for_prompt(sock, timeout=20.0, poll=0.5)
            print("   P1 force_text->prompt=%s" % pr)
        run_shell(sock, "useradd alice 101 101 0", wait=2.0)
        run_shell(sock, "passwd alice pw12345", wait=2.0)
        time.sleep(1.0)
        txt = rd(sp)
        print("   P1 committed-done=%s" % ("INIT: committed done" in txt))
        run_shell(sock, "shutdown", wait=1.0)
        t0 = time.time()
        rc = None
        while time.time() - t0 < 30.0:
            rc = proc.poll()
            if rc is not None:
                break
            time.sleep(0.4)
        print("   P1 shutdown: qemu exited rc=%r after %.1fs" % (rc, time.time() - t0))
        txt = rd(sp)
        show("P1b", txt[-6000:])
        if rc is None:
            shot(sock, os.path.join(ART, "flow3-p1-after-shutdown.png"))
        else:
            staged = getattr(qd.boot, "staged_disk", None)
            if staged and os.path.exists(staged):
                shutil.copyfile(staged, DONE_DISK)
                print("   P1 saved done disk -> %s (%d B)" % (DONE_DISK, os.path.getsize(DONE_DISK)))
    finally:
        qd.kill_qemu(proc)


def done_case(idx, port):
    tag = "D%d" % idx
    print("== %s installed disk (done) cold boot #%d (no input) ==" % (tag, idx))
    sp = os.path.join(ART, "flow3-%s-done.serial.log" % tag.lower())
    if os.path.exists(sp):
        os.remove(sp)
    t0 = time.time()
    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=DONE_DISK, disk_only=True, serial=sp)
    try:
        ok = wait_serial(sp, "GUI:desktop ready", timeout=90)
        dt = time.time() - t0
        print("   %s desktop-ready=%s in %.1fs" % (tag, ok, dt))
        time.sleep(2.5)
        shot(sock, os.path.join(ART, "flow3-%s-done-desktop.png" % tag.lower()))
        txt = rd(sp)
        show(tag, txt)
        print("   %s VERDICT: %s (autologin=%s card=%s)" % (
            tag, "PASS" if ok else "FAIL",
            "GUI:login auto system (autologin)" in txt, "GUI:login ready" in txt))
    finally:
        qd.kill_qemu(proc)


def main():
    os.makedirs(ART, exist_ok=True)
    which = (sys.argv[1] if len(sys.argv) > 1 else "all").upper()
    lease("acquire", 14)
    try:
        if which in ("ALL", "L"):
            live_case(1, PORT)
            live_case(2, PORT + 1)
            live_case(3, PORT + 2)
        if which in ("ALL", "P"):
            pending_then_done(PORT + 3)
        if which in ("ALL", "D"):
            done_case(1, PORT + 4)
            done_case(2, PORT + 5)
    finally:
        lease("release")


if __name__ == "__main__":
    main()