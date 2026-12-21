#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.91 验收实拍探针（b33 载荷）。

租约空闲后逐条起停 QEMU，产出到 artifacts/review/v291/shots/：
  e5-pending-shutdown  首启 pending 态关机/重启拦截（串口 SHUTDOWN: refused init-pending）
  settings-general-b33 Settings 通用页（圆角 radius=8 / 文本无黑底 视觉复核）
  settings-about-b33   Settings 关于页（真实双语条款卡）
  installwiz-b33      安装向导 2× 大字号（无截断/越界复核）

用法: python3 tests/v291_acceptance_probe.py [--only e5|settings|about|wiz]
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "shots")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v291-accept"
PORT = int(os.environ.get("V291_PORT", "4671"))


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=120)


def serial_read(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def save_ppm(ppm, png, serial):
    size = 0
    if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
        try:
            from PIL import Image
            Image.open(ppm).convert("RGB").save(png)
            size = os.path.getsize(png)
        except Exception as e:  # noqa: BLE001
            print("PNG convert failed:", e)
    return size


def boot_one(serial, extra=None):
    proc = sock = None
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, serial=serial,
                         extra_args=(extra or ["-vga", "vmware"]))
    qd.force_text(sock, settle=12.0)
    if not qd.wait_for_prompt(sock, timeout=60):
        if not qd._serial_has(serial, "shell prompt ready"):
            raise RuntimeError("no shell prompt")
    return proc, sock


def shoot(proc, sock, sock_serial, tag, gui_cmd, settle=7.0):
    ppm = os.path.join(ART, tag + ".ppm")
    png = os.path.join(ART, tag + ".png")
    for p in (ppm,):
        if os.path.exists(p):
            os.remove(p)
    if gui_cmd:
        qd.type_text(sock, gui_cmd, wait=0.05)
        qd.sendkey(sock, "ret", wait=0.3)
    time.sleep(settle)
    qd.cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    sz = save_ppm(ppm, png, sock_serial)
    print("FRAME %s size=%d" % (png, sz))
    return sz


def run_e5():
    serial = os.path.join(ART, "e5-pending-shutdown.serial.log")
    proc = sock = None
    try:
        proc, sock = boot_one(serial)
        time.sleep(1.0)
        txt = serial_read(serial)
        phase = "INIT: phase=pending" in txt or "INIT: phase=pending" in txt
        # 发 shutdown（首启 pending 应被闸门拒绝）
        qd.type_text(sock, "shutdown", wait=0.05)
        qd.sendkey(sock, "ret", wait=2.0)
        time.sleep(1.5)
        txt = serial_read(serial)
        refused = "SHUTDOWN: result=refused reason=init-pending" in txt
        phase_line = [l for l in txt.splitlines() if "INIT: phase" in l]
        shutdown_lines = [l for l in txt.splitlines() if "SHUTDOWN:" in l]
        print("E5 phase_pending=%d refused=%d" % (phase, refused))
        for l in phase_line + shutdown_lines:
            print("  " + l.strip())
        # 同一 boot 顺手拍 Settings 通用页（D-c）
        shoot(proc, sock, serial, "settings-general-b33", "gui shot-settings 0 1")
        with open(serial, "w") as f:
            f.write(txt)
        return 0 if refused else 2
    finally:
        qd.kill_qemu(proc)


def run_about():
    serial = os.path.join(ART, "settings-about-b33.serial.log")
    proc = sock = None
    try:
        proc, sock = boot_one(serial)
        shoot(proc, sock, serial, "settings-about-b33", "gui shot-settings 4 0")  # v2.92: 新增个性化页后关于页号 3→4
        return 0
    finally:
        qd.kill_qemu(proc)


def run_wiz():
    serial = os.path.join(ART, "installwiz-b33.serial.log")
    proc = sock = None
    try:
        proc, sock = boot_one(serial)
        shoot(proc, sock, serial, "installwiz-b33", "gui installwiz", settle=8.0)
        txt = serial_read(serial)
        for l in txt.splitlines():
            if l.startswith("IB:") or "scale" in l.lower() or "installwiz" in l.lower():
                print("  " + l.strip())
        return 0
    finally:
        qd.kill_qemu(proc)


def main():
    only = sys.argv[sys.argv.index("--only") + 1] if "--only" in sys.argv else "all"
    os.makedirs(ART, exist_ok=True)
    lease("acquire", 12)
    rc = 0
    try:
        if only in ("all", "e5"):
            rc = run_e5() or rc
        if only in ("all", "about"):
            rc = run_about() or rc
        if only in ("all", "wiz"):
            rc = run_wiz() or rc
    finally:
        lease("release")
    return rc


if __name__ == "__main__":
    sys.exit(main())
