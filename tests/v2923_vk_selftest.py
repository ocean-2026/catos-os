#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.3 b43 VK 守卫回归：自调度不再误报，真坏帧仍被拦截。

shell `vkprobe`（task_vk_selftest）：
  A) 当前任务 ksp 指向 +0x10=1 伪帧后 schedule_to(self) → 应原地返回（self-ok）；
  B) idle 任务 ksp 指向同款伪帧后 schedule_to(idle) → 守卫打印 VK:BAD 拒绝切换
     （bad-refused）。
证据：artifacts/review/v2923/evidence/vk/vk-selftest.serial.log + report.txt
用法：python3 tests/v2923_vk_selftest.py
"""
import os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd
ART = os.path.join(REPO, "artifacts", "review", "v2923", "evidence", "vk")
ISO = os.environ.get("V2923_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2923-vk"; PORT = int(os.environ.get("V2923_VK_PORT", "4700"))

def rs(p):
    try: return open(p, "rb").read().decode("latin-1", "replace")
    except OSError: return ""

def main():
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "vk-selftest.serial.log")
    if os.path.exists(serial): os.remove(serial)
    proc = sock = None; rep = []
    try:
        subprocess.run(["sh", LEASE, "acquire", OWNER, "8"], check=True, capture_output=True)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, serial=serial, extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60) and not qd._serial_has(serial, "shell prompt ready"):
            raise RuntimeError("no shell prompt")
        qd.type_text(sock, "vkprobe", wait=0.05); qd.sendkey(sock, "ret", 0.3)
        dl = time.time() + 15
        while time.time() < dl and "VKPROBE RESULT=" not in rs(serial): time.sleep(0.2)
        txt = rs(serial)
        for l in txt.splitlines():
            if l.startswith("VKPROBE") or l.startswith("VK:BAD"):
                rep.append(l)
        bad = [b for b in ("PANIC", "TRIPLE", "CRASH", "BAD-BE") if b in txt]
        ok = ("VKPROBE self-ok" in txt and "VKPROBE bad-refused" in txt
              and "VKPROBE RESULT=PASS" in txt and "VK:BAD" in txt and not bad)
        rep.append("BAD markers=%s" % (bad or "-"))
        rep.append("RESULT=%s" % ("PASS" if ok else "FAIL"))
        open(os.path.join(ART, "vk-selftest-report.txt"), "w").write("\n".join(rep) + "\n")
        print("\n".join(rep)); return 0 if ok else 1
    finally:
        try: qd.kill_qemu(proc)
        except Exception: pass
        subprocess.run(["sh", LEASE, "release", OWNER], capture_output=True)

if __name__ == "__main__": sys.exit(main())
