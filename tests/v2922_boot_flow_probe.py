#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.2 开机自动进桌面 + shutdown 实拍探针（交付 ISO 默认配置，不注入任何按键）。

S1 无盘 Live（no disk）       : 冷启 30s → 截图 + 串口分支行（看落到 desktop 还是 text shell）
S2 已安装盘（pending）        : install-boot 磁盘副本 → 等 `GUI:desktop ready` → 截图
                                → Esc 回文本 → useradd/passwd 收口 done → 敲 `shutdown`
                                → 观察 QEMU 是否 25s 内退出 + 串口 SHUTDOWN/acpi 行（shutdown Case B）
S3 同盘（done）再冷启          : 30s → 截图 + 串口（看是否停登录卡片 / 自动桌面）

用法: python3 tests/v2922_boot_flow_probe.py [S1|S2|S3|all]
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
ISO = os.environ.get("V2922_ISO", os.path.join(REPO, "artifacts", "delivery", "catos-v2.91.3.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2922-flow"
PORT = int(os.environ.get("V2922_FLOW_PORT", "4720"))
DONE_DISK = "/tmp/catos_v2922_done_disk.img"
SRC_DISK = os.path.join(REPO, "artifacts", "gate", "g18", "install-boot", "disk.img")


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
        time.sleep(0.5)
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


def lines(txt, keys):
    out = []
    for l in txt.splitlines():
        if any(k in l for k in keys):
            out.append(l.strip()[:200])
    return out


def show(tag, txt):
    for l in lines(txt, ("IB:boot", "IB:installed", "BOOT:autostart", "GUI:login",
                         "GUI:desktop", "INIT:", "IB:desktop", "SHUTDOWN", "[acpi]",
                         "ACCT:", "GUI:bootanim done", "GUI:seed", "shell")):
        print("   %s| %s" % (tag, l))


def run_shell(s, cmd, wait=1.6):
    qd.type_text(s, cmd, wait=0.05)
    qd.sendkey(s, "ret", wait=0.2)
    time.sleep(wait)


def s1():
    print("== S1 no-disk Live ==")
    sp = os.path.join(ART, "flow-s1-nodisk.serial.log")
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None, serial=sp)
    try:
        wait_serial(sp, "shell prompt ready", timeout=60)
        time.sleep(20.0)
        rt = proc.poll()
        txt = rd(sp)
        print("   qemu poll =", rt)
        show("S1", txt)
        shot(sock, os.path.join(ART, "flow-s1-nodisk.png"))
    finally:
        qd.kill_qemu(proc)


def s2():
    print("== S2 installed disk (pending) -> desktop -> Esc -> setup -> shutdown ==")
    shutil.copyfile(SRC_DISK, DONE_DISK)
    sp = os.path.join(ART, "flow-s2-pending.serial.log")
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT + 1, disk=DONE_DISK, disk_only=True, serial=sp)
    try:
        ok = wait_serial(sp, "GUI:desktop ready", timeout=90)
        print("   desktop-ready =", ok)
        time.sleep(2.0)
        show("S2a", rd(sp))
        shot(sock, os.path.join(ART, "flow-s2-pending-desktop.png"))
        qd.sendkey(sock, "esc", wait=2.0)
        time.sleep(2.5)
        txt = rd(sp)
        print("   after-esc shell-ready =", "shell prompt ready" in txt or "desktop exit" in txt)
        run_shell(sock, "useradd alice 101 101 0", wait=2.0)
        run_shell(sock, "passwd alice pw12345", wait=2.0)
        time.sleep(1.0)
        txt = rd(sp)
        print("   committed-done =", "INIT: committed done" in txt)
        show("S2b", txt[-4000:])
        run_shell(sock, "shutdown", wait=2.0)
        t0 = time.time()
        rc = None
        while time.time() - t0 < 30.0:
            rc = proc.poll()
            if rc is not None:
                break
            time.sleep(0.5)
        print("   shutdown: qemu exited rc=%r after %.1fs" % (rc, time.time() - t0))
        txt = rd(sp)
        show("S2c", txt[-3000:])
        if rc is None:
            shot(sock, os.path.join(ART, "flow-s2-after-shutdown.png"))
    finally:
        qd.kill_qemu(proc)


def s3():
    print("== S3 same disk (done) cold boot, no input ==")
    sp = os.path.join(ART, "flow-s3-done.serial.log")
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT + 2, disk=DONE_DISK, disk_only=True, serial=sp)
    try:
        wait_serial(sp, "shell prompt ready", timeout=60)
        time.sleep(22.0)
        txt = rd(sp)
        print("   qemu poll =", proc.poll())
        show("S3", txt)
        shot(sock, os.path.join(ART, "flow-s3-done.png"))
    finally:
        qd.kill_qemu(proc)


def main():
    os.makedirs(ART, exist_ok=True)
    which = (sys.argv[1] if len(sys.argv) > 1 else "all").upper()
    lease("acquire", 14)
    try:
        if which in ("ALL", "S1"):
            s1()
        if which in ("ALL", "S2"):
            s2()
        if which in ("ALL", "S3"):
            s3()
    finally:
        lease("release")


if __name__ == "__main__":
    main()