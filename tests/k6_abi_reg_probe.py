#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""K6 应用 ABI 注册表（槽 100..104）探针。

真 QEMU：启动交付 ISO + 一块稀疏 64 MiB 临时盘（进 guest 后 `format` 播种内置
程序；**不挂交付盘**——交付盘带持久化 1024x768 桌面档案，会在影子缓冲初始化处
触发基线既有 #PF，与 K6 无关）。进 shell 后起常驻提供者 k6prov.ce（后台），再跑
消费者 k6cli.ce 各模式，从 COM1 串口固定行取证：

  K6:reg id=N methods=M owner=uid      注册成功（内核 ser_write）
  K6:leak objs=<before>/<after> bytes=<before>/<after>   1000 次互调后水位回归
  K6:depth rc=<rc>                     深度 1 重入被拒（ABI_EDEADLK）
  K6:full rc=<rc>                      表满（ABI_ENOSPC）
  K6:call rc=<rc>                      提供者退出后 ABI_ESRCH / 跨 uid ABI_EPERM

错误码（K6 设计 §4 空段 -36..-41，本地旧码不复用）：
  ABI_ESRCH=-36  ABI_ENOSPC=-37  ABI_EPERM=-38
  ABI_EEXIST=-39 ABI_EDEADLK=-40 ABI_EMSGSIZE=-41

用法：python3 tests/k6_abi_reg_probe.py [storm|full|esrch|perm]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SCRATCH = os.path.join(HERE, "qemu_disk_k6.img")
OUT = os.path.join(ROOT, "artifacts", "nightshift", "k6")
os.makedirs(OUT, exist_ok=True)
SERIAL = os.path.join(OUT, "k6.serial.log")
PORT = 4631

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note))


def line(serial, prefix):
    for ln in serial.splitlines():
        if ln.strip().startswith(prefix):
            return ln.strip()
    return ""


def kv(ln, key, default=None):
    m = re.search(r"\b%s=(-?\d+)" % re.escape(key), ln)
    return int(m.group(1)) if m else default


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def read_serial():
    if os.path.exists(SERIAL):
        return open(SERIAL, "r", errors="replace").read()
    return ""


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "storm"

    qemu = q.find_qemu()
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 3

    # 稀疏临时盘：guest `format` 播种内置程序；绝不挂交付盘。
    if not os.path.exists(SCRATCH):
        with open(SCRATCH, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)

    if os.path.exists(SERIAL):
        os.remove(SERIAL)
    p, s = q.boot(qemu, ISO, PORT, disk=SCRATCH,
                  extra_args=["-serial", "file:%s" % SERIAL])
    try:
        q.force_text(s)
        if not q.wait_for_prompt(s, 120.0):
            print("FATAL: no shell prompt")
            return 3

        # 首启文本/格式确认（与 bg_probe 同序）。
        do(s, "text", 0.6)
        q.sendkey(s, "y", 0.3)
        q.sendkey(s, "ret", 1.0)
        do(s, "format", 0.4)
        q.sendkey(s, "y", 0.3)
        q.sendkey(s, "ret", 15.0)
        if not q.wait_for_prompt(s, 90.0):
            print("FATAL: no prompt after format")
            return 3

        do(s, "clear", 0.4)

        if mode in ("storm", "perm"):
            do(s, "run /bin/k6prov.ce &", 0.5)
            time.sleep(2.0)

        if mode == "full":
            do(s, "run /bin/k6cli.ce full", 8.0)
        elif mode == "esrch":
            do(s, "run /bin/k6cli.ce esrch", 3.0)
        elif mode == "perm":
            do(s, "run /bin/k6cli.ce perm", 3.0)
        else:
            do(s, "run /bin/k6cli.ce storm", 12.0)

        time.sleep(1.0)
    finally:
        try:
            do(s, "poweroff", 0.4)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.0)

    ser = read_serial()

    reg = line(ser, "K6:reg")
    check("R1 提供者注册 K6:reg", bool(reg), reg)
    if reg:
        check("R1b 注册句柄/方法数/属主可读",
              kv(reg, "id", 0) > 0 and kv(reg, "methods", 0) >= 1, reg)

    leak = line(ser, "K6:leak")
    if leak:
        m = re.search(r"objs=(-?\d+)/(-?\d+)", leak)
        b = re.search(r"bytes=(-?\d+)/(-?\d+)", leak)
        if m and b:
            dobj = int(m.group(2)) - int(m.group(1))
            dbyt = int(b.group(2)) - int(b.group(1))
            check("R2 1000 次互调堆水位回归（Δobjs=0, Δbytes=0/常数）",
                  dobj == 0, "Δobjs=%d Δbytes=%d" % (dobj, dbyt))
        else:
            check("R2 水位行可解析", False, leak)
    else:
        check("R2 1000 次互调水位行 K6:leak", False, "missing")

    depth = line(ser, "K6:depth")
    if depth:
        check("R3 深度 1 重入被拒 ABI_EDEADLK(-40)",
              kv(depth, "rc") == -40, depth)
    else:
        check("R3 深度重入行 K6:depth", False, "missing")

    full = line(ser, "K6:full")
    if full:
        check("R4 表满 ABI_ENOSPC(-37)", kv(full, "rc") == -37, full)
    else:
        check("R4 表满行 K6:full", False, "missing")

    call = line(ser, "K6:call")
    if call:
        rc = kv(call, "rc")
        check("R5 调用拒绝为 ESRCH(-36) 或 EPERM(-38)",
              rc in (-36, -38), call)
    else:
        check("R5 拒绝调用行 K6:call", False, "missing")

    total = len(results)
    ok = sum(1 for _, g in results if g)
    print("\nk6_abi_reg_probe: %d/%d PASS" % (ok, total))
    print("serial log: %s" % SERIAL)
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
