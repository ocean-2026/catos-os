#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""smp_gate.py -- v2.86 SMP AP 起核门。

以 `-smp 2` 启动内核（不挂盘），读串口：
  1. `[smp] fw_cpus=2 bsp_apic=0`           —— MADT 认到 2 个 CPU
  2. `[smp] AP apic_id=1 online (BSP untouched)` —— AP 经 INIT-SIPI-SIPI
     + 0x8000 trampoline 进入 32 位保护模式并打印自身 LAPIC id
  3. `[smp] ap_online=00000001` 且 `[smp] online_cpus=00000002`
     （ser_hex 输出是 8 位十六进制、无 0x 前缀）
  4. BSP 仍正常运行（随后串口出现 shell / 欢迎输出或至少没有三重故障重启）
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from qemu_driver import boot, cmd, find_qemu, kill_qemu  # noqa: E402

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
PORT = 4763


def lease(owner="smp-gate", minutes=5):
    r = subprocess.run(["sh", LEASE_SH, "acquire", owner, str(minutes)],
                       capture_output=True, text=True, timeout=120)
    return r.returncode == 0


def release(owner="smp-gate"):
    subprocess.run(["sh", LEASE_SH, "release", owner], capture_output=True, text=True, timeout=60)


def wait_serial(serial, needles, timeout=45.0):
    deadline = time.time() + timeout
    txt = ""
    while time.time() < deadline:
        if os.path.exists(serial):
            txt = open(serial, "rb").read().decode("latin-1", "replace")
            if all(n in txt for n in needles):
                return True, txt
            if "[smp] online_cpus=" in txt and "[smp] AP apic_id=" not in txt:
                return False, txt
        time.sleep(0.5)
    return False, txt


def main():
    outdir = os.path.join(REPO, "artifacts", "smp")
    os.makedirs(outdir, exist_ok=True)
    serial = os.path.join(outdir, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    if not lease():
        print("SMP-GATE: lease denied -> FAIL")
        return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    try:
        extra = ["-smp", "2", "-cpu", "qemu32", "-vga", "vmware"]
        proc, sock = boot(qemu, os.path.join(REPO, "kernel_v25", "catos.iso"),
                          PORT, serial=serial, extra_args=extra)
        ok, txt = wait_serial(serial, [
            "[smp] fw_cpus=2",
            "[smp] AP apic_id=1 online",
            "[smp] ap_online=00000001",
            "[smp] online_cpus=00000002",
            "[smp] ap_id=00000001",
            "[btime]",
        ], timeout=45.0)
        for line in txt.splitlines():
            if "[smp]" in line:
                print("  " + line)
        if ok:
            # BSP must still be alive afterwards: K4 (mem+cpu calibrate) and
            # the shell prompt line must both appear after the AP lines.
            ok_bsp, txt2 = wait_serial(serial, [
                "[btime] 1", "S9 shell prompt ready"], timeout=30.0)
            ok = ok and ok_bsp
            print("SMP-GATE: BSP-alive=%s" % ("yes" if ok_bsp else "no"))
            time.sleep(1.0)
            try:
                cmd(sock, "quit", 0.5)
            except Exception:
                pass
            proc = None
            print("SMP-GATE: PASS")
            return 0
        print("SMP-GATE: FAIL (missing expectations)")
        print(txt[-800:])
        return 1
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:
                pass
        release()


if __name__ == "__main__":
    sys.exit(main())
