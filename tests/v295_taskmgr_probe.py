#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.95 任务管理器回归探针。

背景：用户反馈「任务管理器始终只有 shell 一个进程」。
根因：taskmgr 原先只遍历内核 PCB（task_stat），而本内核的块桌面与各 GUI 窗口
（文件/浏览器/记事本/设置…）都在 shell 同一个协作进程内、没有独立 PCB；开放窗口
登记在 GUI registry（inst_iterate）。修后任务管理器合并两类在跑实体：
  - src=0 内核 PCB 任务（shell / ring0 守护 / ring3 CE-Linux 进程）
  - src=1 GUI registry 窗口会话（同进程内）

本探针：
  1. QEMU 起 ISO + 预装盘，落到文本 shell；
  2. `gui tm` 进桌面并打开任务管理器；
  3. 串口回读 TM:open nr= 与 TM:row pid= src= ring= name= …；
  4. 断言：nr >= 2（含 shell PCB 行 + 至少一个其它条目）；串口无崩溃/BSOD；
  5. 截图落 artifacts/review/v295-taskmgr/。

用法:
  python3 tests/v295_taskmgr_probe.py [iso] [disk]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ISO = sys.argv[1] if len(sys.argv) > 1 else \
    os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = sys.argv[2] if len(sys.argv) > 2 else \
    os.path.join(REPO, "kernel_v25", "catos_disk.img")
OUT = os.path.join(REPO, "artifacts", "review", "v295-taskmgr")
os.makedirs(OUT, exist_ok=True)
SER = os.path.join(OUT, "v295-taskmgr.serial.txt")
PORT = 4711

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-42s %s" % ("PASS" if ok else "FAIL", name, note))


def ser_text():
    try:
        return open(SER, "r", encoding="utf-8", errors="replace").read()
    except OSError:
        return ""


def wait_serial(needle, timeout=60.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in ser_text():
            return True
        time.sleep(0.5)
    return False


def shoot(s, png):
    ppm = png.replace(".png", ".ppm")
    qd.cmd(s, "screendump " + ppm, 1.5)
    dl = time.time() + 10
    while time.time() < dl and not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        print("SHOT", png)
    except Exception as e:  # noqa: BLE001
        print("shot convert failed:", e)


def main():
    if os.path.exists(SER):
        os.remove(SER)
    disk = DISK if os.path.exists(DISK) else None
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=disk,
                         extra_args=["-cpu", "qemu32", "-smp", "1", "-vga", "vmware"],
                         serial=SER, monitor_wait=40)
    try:
        # 1. 落到文本 shell
        qd.force_text(sock, settle=10)
        if not qd.wait_for_prompt(sock, timeout=90.0):
            check("shell prompt", False, "未等到提示符")
            return 2
        check("shell prompt", True)

        # 2. 进桌面 + 打开任务管理器
        qd.type_text(sock, "gui tm", 0.05)
        qd.sendkey(sock, "ret", 1.0)

        if not wait_serial("IB:desktop-up", 60.0):
            check("desktop-up", False, ser_text()[-400:])
            shoot(sock, os.path.join(OUT, "v295-taskmgr-nodev.png"))
            return 3
        check("desktop-up", True)

        if not wait_serial("TM:open", 30.0):
            check("taskmgr opened", False, "串口无 TM:open")
            shoot(sock, os.path.join(OUT, "v295-taskmgr-notm.png"))
            return 4
        check("taskmgr opened", True)
        time.sleep(2.0)

        txt = ser_text()
        nr_m = re.search(r"TM:open nr=(\d+)", txt)
        nr = int(nr_m.group(1)) if nr_m else -1
        rows = re.findall(r"TM:row pid=(\d+) src=(\d) ring=(\d) name=(\S+)", txt)

        check("tm list has >=2 entries", nr >= 2, "nr=%d" % nr)
        pcb = [r for r in rows if r[1] == "0"]
        gui = [r for r in rows if r[1] == "1"]
        check("shell PCB row present",
              any(r[3].lower().startswith("shell") for r in pcb),
              "pcb=%s" % pcb)
        check("non-shell entry present",
              len(rows) >= 2 and (len(gui) >= 1 or len(pcb) >= 2),
              "rows=%s" % rows)

        # 3. 崩溃/BSOD 回归（显式标记；避免把 default/speed 等普通词误判）
        bad = []
        for ln in txt.splitlines():
            low = ln.lower()
            if ("bsod" in low or "page fault" in low or "panic" in low
                    or "triple fault" in low or low.startswith("#pf")
                    or "fault:" in low):
                bad.append(ln)
        check("no crash/fault in serial", not bad, str(bad[:3]))

        shoot(sock, os.path.join(OUT, "v295-taskmgr.png"))
        print("== TM rows ==")
        for r in rows:
            print("  pid=%s src=%s ring=%s name=%s" % r)
    finally:
        qd.kill_qemu(proc)

    ok = all(g for _, g in results)
    print("RESULT=%s (%d/%d)" % ("PASS" if ok else "FAIL",
                                sum(g for _, g in results), len(results)))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
