#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-2026-12-12-07 BUG-B 10 分钟压力复现（headless，串口直接判死）。

用法：python3 tests/t1_settings_stress_10m.py <iso> [minutes]
镜像须为 SETTINGS_STRESS=1 GUI_AUTOSTART=1 构建；盘用 installed.img 夹具
（已安装，桌面直起，不弹安装向导）。

判据（全部来自 -serial file 日志）：
  - 崩溃：出现 "PANIC:" / "[bsod]" / "exc" / "CRASH:" → FAIL（留原文）
  - 假死：120s 内没有新的 "STS:round=" → FAIL
  - 超时：“STS:round=” 未到 5 轮 → FAIL
  - 全程有 STS 推进且无 PANIC → PASS
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "artifacts", "t2-1213", "stress")
os.makedirs(OUT, exist_ok=True)
PORT = 4631
DISK = os.path.join(ROOT, "tests", "fixture_disk", "installed.img")


def main():
    if len(sys.argv) < 2:
        print("usage: t1_settings_stress_10m.py <iso> [minutes]")
        return 2
    iso = os.path.abspath(sys.argv[1])
    minutes = int(sys.argv[2]) if len(sys.argv) > 2 else 10
    serial = os.path.join(OUT, "serial-stress.log")
    if os.path.exists(serial):
        os.remove(serial)
    # 夹具盘复制到 /tmp 再挂，避免 QEMU 锁原文件
    import shutil, tempfile
    tmpd = tempfile.mkdtemp(prefix="catos_stress_")
    disk = os.path.join(tmpd, "installed.img")
    shutil.copy2(DISK, disk)
    iso_stage = os.path.join(tmpd, "catos.iso")
    shutil.copy2(iso, iso_stage)

    qemu = shutil.which("qemu-system-i386")
    env = dict(os.environ)
    if not qemu:
        cand = "/home/user/qemu-local/root/usr/bin/qemu-system-i386"
        if os.path.exists(cand):
            qemu = cand
            env["LD_LIBRARY_PATH"] = ("/home/user/qemu-local/root/usr/lib/x86_64-linux-gnu:"
                                      + env.get("LD_LIBRARY_PATH", ""))
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 3
    cmd = [qemu, "-m", "256", "-no-reboot", "-net", "none",
           "-display", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
           "-cdrom", iso_stage, "-boot", "order=d", "-smp", "1",
           "-cpu", "qemu32", "-vga", "vmware",
           "-serial", "file:%s" % serial,
           "-drive", "file=%s,format=raw,if=ide" % disk]
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         env=env)
    start = time.time()
    last_sts = -1
    last_progress = time.time()
    verdict = "TIMEOUT"
    reason = ""
    try:
        while time.time() - start < minutes * 60:
            time.sleep(10)
            if p.poll() is not None:
                verdict = "FAIL"
                reason = "qemu exited rc=%r" % p.returncode
                break
            try:
                txt = open(serial, "r", encoding="utf-8", errors="replace").read()
            except OSError:
                continue
            if ("PANIC:" in txt or "[bsod]" in txt or "CRASH:" in txt
                    or "SURF:canary FAIL" in txt):
                verdict = "FAIL"
                reason = "fault marker in serial"
                break
            n = txt.count("STS:round=")
            if n != last_sts:
                last_sts = n
                last_progress = time.time()
            elif time.time() - last_progress > 120:
                verdict = "FAIL"
                reason = "no STS progress for 120s (hang)"
                break
        else:
            verdict = "PASS"
        txt = open(serial, "r", encoding="utf-8", errors="replace").read()
        rounds = txt.count("STS:round=")
        if verdict == "PASS" and rounds < 5:
            verdict = "FAIL"
            reason = "only %d STS rounds in %d min" % (rounds, minutes)
    finally:
        try:
            p.kill()
        except Exception:
            pass
        shutil.rmtree(tmpd, ignore_errors=True)

    txt = open(serial, "r", encoding="utf-8", errors="replace").read() \
        if os.path.exists(serial) else ""
    with open(os.path.join(OUT, "verdict.txt"), "w") as f:
        f.write("%s %s rounds=%d minutes=%d\n" % (verdict, reason,
                txt.count("STS:round="), minutes))
    print("%s %s rounds=%d" % (verdict, reason, txt.count("STS:round=")))
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
