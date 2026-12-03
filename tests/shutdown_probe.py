#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""R17 关机探针：开始菜单“关机”项 + 安全关机 + 真关机（ACPI/legacy/reboot）。

场景（序列化证据，全部来自串口 SHUTDOWN: 行 / QEMU 进程退出）：
  S1  shell `shutdown`      -> 完整 fs/clean/ahci/acpi/ports/done 序列，
                                result=poweroff，QEMU 进程在超时内退出。
  S2  开始菜单“关机”行       -> GUI 路径（菜单导航 + Enter，on_menu_row ->
                                sys_shutdown(0)），产出与 S1 相同的串口序列，
                                进程退出；菜单打开时截图留下“关机”行证据。
  S3  记事本脏 + `shutdown`  -> result=refused reason=notepad-dirty，
                                机器仍存活（QEMU 未退出，终端仍可回显）。
  S4  ich9-ahci + SATA 盘    -> `AHCI:stop port=...` 逐端口行，ahci=stopped；
                                无 SATA 的基线场景（S1）必须 ahci=none。
  S5  `-no-acpi` 启动        -> acpi=none ports=ok；legacy 端口写入后若仍存活，
                                诚实走 reboot（result=reboot + reason=...），不冒
                                称 poweroff。本机 QEMU 6.2 无 PM 设备，该项为
                                主机受限。

用法:
  python3 tests/shutdown_probe.py [s1 s2 s3 s4 s5]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "kernel_v25", "catos_disk.img")
OUT = os.path.join(REPO, "artifacts", "nightshift", "r17")
os.makedirs(OUT, exist_ok=True)

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-44s %s" % ("PASS" if ok else "FAIL", name, note))


def read_ser(path):
    if not os.path.exists(path):
        return ""
    return open(path, "r", errors="replace").read()


def has(ser, frag):
    return frag in ser


def kv(line, key, default=None):
    m = re.search(r"\b%s=([A-Za-z0-9]+)" % re.escape(key), line)
    return m.group(1) if m else default


def final_line(ser):
    for ln in reversed(ser.splitlines()):
        if ln.strip().startswith("SHUTDOWN:"):
            return ln.strip()
    return ""


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def do(s, text, wait=1.0):
    q.type_text(s, text, 0.01)
    q.sendkey(s, "ret", wait)


def wait_exit(proc, timeout=30.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if proc.poll() is not None:
            return True
        time.sleep(1.0)
    return False


def shoot(s, name):
    ppm = os.path.join(OUT, name.replace(".png", ".ppm"))
    png = os.path.join(OUT, name)
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        print("SHOT", png)
    except Exception:
        pass


def boot_guest(port, log, extra=None):
    args = ["-serial", "file:" + log]
    if extra:
        args += extra
    return q.boot(q.find_qemu() or "/home/user/.local/bin/qemu-system-i386",
                  ISO, port, disk=DISK, extra_args=args)


def expect_poweroff(ser, expect_acpi, expect_ahci, require_ports=True):
    """Shared S1/S2/S4/S5 verdict.

    A working ACPI/legacy write cuts power inside the write, so stage lines
    after that point (and the ports line on the ACPI path) may never reach
    the serial port.  The planned verdict is the `stage=done` line printed
    before any power-cutting write.
    """
    req = ("fs", "clean", "ahci", "done")
    missing = [st for st in req if not has(ser, "SHUTDOWN: stage=%s" % st)]
    check("stage 序列完整 fs/clean/ahci/done", not missing,
          "missing=%s" % missing)
    check("clean 标记读回校验 FAT:clean-mark=ok",
          has(ser, "FAT:clean-mark=ok"), "")
    done = [ln.strip() for ln in ser.splitlines() if "stage=done" in ln]
    dl = done[-1] if done else final_line(ser)
    res = kv(dl, "result")
    acpi = kv(dl, "acpi")
    ahci = kv(dl, "ahci")
    ports = kv(dl, "ports")
    fallback = [ln.strip() for ln in ser.splitlines()
                if "reason=firmware-no-poweroff" in ln]
    check("无 reboot 兜底（真关机而非兜底重启）", not fallback,
          fallback[0] if fallback else "")
    check("总结果 result=poweroff", res == "poweroff" and not fallback, dl)
    check("acpi=%s" % expect_acpi, acpi == expect_acpi, dl)
    check("ahci=%s" % expect_ahci, ahci == expect_ahci, dl)
    if require_ports:
        check("ports=ok", ports == "ok", dl)
    return not missing and res == "poweroff" and not fallback \
        and acpi == expect_acpi and ahci == expect_ahci \
        and (not require_ports or ports == "ok")


def s1():
    log = os.path.join(OUT, "s1-shell-shutdown.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4731, log)
    try:
        if not enter_shell(s):
            check("S1 进 shell", False, "no prompt")
            return
        do(s, "clear", 0.4)
        do(s, "shutdown", 0.5)
        exited = wait_exit(p, 30.0)
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    check("S1 QEMU 进程退出（真关机）", exited, "poll=%r" % p.poll())
    expect_poweroff(ser, "pm1a", "none", False)


def s2():
    log = os.path.join(OUT, "s2-menu-shutdown.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4732, log)
    try:
        if not enter_shell(s):
            check("S2 进 shell", False, "no prompt")
            return
        do(s, "gui", 1.0)
        time.sleep(8.0)
        # Alt+N 开菜单（预选首项）；Down ×8 到末行“关机”（0..6 应用 / 7 demo /
        # 8 分隔行被导航跳过 / 9 关机）。
        q.sendkey(s, "alt-n", 0.8)
        time.sleep(1.0)
        shoot(s, "s2-menu-open.png")
        for _ in range(8):
            q.sendkey(s, "down", 0.25)
        time.sleep(0.5)
        shoot(s, "s2-menu-shutdown-row.png")
        q.sendkey(s, "ret", 0.8)
        exited = wait_exit(p, 30.0)
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    check("S2 QEMU 进程退出（GUI 路径真关机）", exited, "poll=%r" % p.poll())
    expect_poweroff(ser, "pm1a", "none", False)


def s3():
    log = os.path.join(OUT, "s3-notepad-dirty-refused.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4733, log)
    try:
        if not enter_shell(s):
            check("S3 进 shell", False, "no prompt")
            return
        do(s, "gui", 1.0)
        time.sleep(8.0)
        # Alt+N 开菜单直达记事本行，Enter 激活；敲一个字符 -> np_dirty=1。
        q.sendkey(s, "alt-n", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.0)
        q.type_text(s, "a", 0.2)
        time.sleep(0.5)
        # Alt+T 直达终端行，Enter 打开终端。
        q.sendkey(s, "alt-t", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.5)
        do(s, "shutdown", 0.5)
        time.sleep(3.0)
        rc = p.poll()
        alive = rc is None
        # 终端仍存活：再敲一条 echo 验证回显路径未断。
        do(s, "echo alive", 1.0)
        time.sleep(1.0)
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    refused = [ln.strip() for ln in ser.splitlines()
               if "result=refused" in ln]
    check("S3 result=refused reason=notepad-dirty",
          bool(refused) and "reason=notepad-dirty" in refused[0],
          refused[0] if refused else "no refused line")
    check("S3 机器仍存活（QEMU 未退出）", alive, "poll=%r" % rc)


def s3b():
    """菜单路径脏文件拦截：记事本脏 -> 开始菜单关机行 -> refused，机器存活。"""
    log = os.path.join(OUT, "s3b-menu-dirty-refused.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4736, log)
    try:
        if not enter_shell(s):
            check("S3b 进 shell", False, "no prompt")
            return
        do(s, "gui", 1.0)
        time.sleep(8.0)
        # 打开记事本并敲一个字符 -> dirty。
        q.sendkey(s, "alt-n", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.0)
        q.type_text(s, "a", 0.2)
        time.sleep(0.5)
        # 开菜单，Down×8 到关机行（分隔行被跳过），Enter 走守卫拒绝。
        q.sendkey(s, "alt-n", 0.8)
        time.sleep(0.5)
        for _ in range(8):
            q.sendkey(s, "down", 0.25)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(3.0)
        rc = p.poll()
        alive = rc is None
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    refused = [ln.strip() for ln in ser.splitlines()
               if "result=refused" in ln]
    check("S3b 菜单路径 result=refused reason=notepad-dirty",
          bool(refused) and "reason=notepad-dirty" in refused[0],
          refused[0] if refused else "no refused line")
    check("S3b 机器仍存活（QEMU 未退出）", alive, "poll=%r" % rc)


def s_reboot_guard():
    """脏记事本 + `reboot`：重启同样被守卫拒绝（action=reboot），机器存活。"""
    log = os.path.join(OUT, "s6-reboot-dirty-refused.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4737, log)
    try:
        if not enter_shell(s):
            check("S6rb 进 shell", False, "no prompt")
            return
        do(s, "gui", 1.0)
        time.sleep(8.0)
        # 记事本打开 + 一字 -> dirty。
        q.sendkey(s, "alt-n", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.0)
        q.type_text(s, "a", 0.2)
        time.sleep(0.5)
        # 终端打开，发 reboot。
        q.sendkey(s, "alt-t", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.5)
        do(s, "reboot", 0.5)
        time.sleep(3.0)
        rc = p.poll()
        alive = rc is None
        do(s, "echo alive", 1.0)
        time.sleep(1.0)
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    refused = [ln.strip() for ln in ser.splitlines()
               if "result=refused" in ln]
    check("S6rb reboot 被守卫拒绝 action=reboot",
          bool(refused) and "reason=notepad-dirty" in refused[0]
          and "action=reboot" in refused[0],
          refused[0] if refused else "no refused line")
    check("S6rb 机器仍存活（未重启）", alive, "poll=%r" % rc)


def s_close_clean():
    """开记事本 -> 打字 -> 关窗 -> shutdown：关窗放弃缓冲后脏标志复位，
    应正常关机，串口无 refused。"""
    log = os.path.join(OUT, "s7-close-then-shutdown.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4738, log)
    try:
        if not enter_shell(s):
            check("S7 进 shell", False, "no prompt")
            return
        do(s, "gui", 1.0)
        time.sleep(8.0)
        # 记事本打开 + 一字 -> dirty。
        q.sendkey(s, "alt-n", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.0)
        q.type_text(s, "a", 0.2)
        time.sleep(0.5)
        # Esc 关窗（既有语义：放弃未保存缓冲）。
        q.sendkey(s, "esc", 0.8)
        time.sleep(1.0)
        # 终端打开，关机。
        q.sendkey(s, "alt-t", 0.8)
        time.sleep(0.5)
        q.sendkey(s, "ret", 0.8)
        time.sleep(1.5)
        do(s, "shutdown", 0.5)
        exited = wait_exit(p, 30.0)
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    refused = [ln.strip() for ln in ser.splitlines()
               if "result=refused" in ln]
    check("S7 关窗后无 refused 拦截", not refused,
          refused[0] if refused else "")
    check("S7 QEMU 进程退出（正常关机）", exited, "poll=%r" % p.poll())
    expect_poweroff(ser, "pm1a", "none", False)


def s4():
    log = os.path.join(OUT, "s4-ahci-stop.serial.log")
    if os.path.exists(log):
        os.remove(log)
    scratch = "/tmp/r17_ahci_d0.img"
    if not os.path.exists(scratch):
        with open(scratch, "wb") as f:
            f.truncate(32 * 1024 * 1024)
    extra = [
        "-device", "ich9-ahci,id=ahci",
        "-drive", "if=none,id=d0,file=%s,format=raw" % scratch,
        "-device", "ide-hd,drive=d0,bus=ahci.0",
    ]
    p, s = boot_guest(4734, log, extra=extra)
    try:
        if not enter_shell(s):
            check("S4 进 shell", False, "no prompt")
            return
        do(s, "clear", 0.4)
        do(s, "shutdown", 0.5)
        exited = wait_exit(p, 30.0)
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    stop_lines = [ln.strip() for ln in ser.splitlines()
                  if ln.strip().startswith("AHCI:stop")]
    check("S4 AHCI:stop 逐端口行存在", len(stop_lines) > 0,
          "; ".join(stop_lines[:3]))
    summary = [ln.strip() for ln in ser.splitlines()
               if ln.strip().startswith("AHCI:stop-all")]
    check("S4 AHCI:stop-all 汇总 ok/fail 可见", len(summary) > 0,
          summary[0] if summary else "")
    check("S4 QEMU 进程退出", exited, "rc=%r" % p.returncode)
    expect_poweroff(ser, "pm1a", "stopped", False)


def s5():
    log = os.path.join(OUT, "s5-no-acpi-legacy.serial.log")
    if os.path.exists(log):
        os.remove(log)
    p, s = boot_guest(4735, log, extra=["-no-acpi"])
    try:
        if not enter_shell(s):
            check("S5 进 shell", False, "no prompt")
            return
        do(s, "clear", 0.4)
        do(s, "shutdown", 0.5)
        exited = wait_exit(p, 30.0)
        rc = p.returncode
    finally:
        q.kill_qemu(p)
    ser = read_ser(log)
    done = [ln.strip() for ln in ser.splitlines() if "stage=done" in ln]
    dl = done[-1] if done else ""
    check("S5 acpi=none（无 ACPI 表）", kv(dl, "acpi") == "none", dl)
    check("S5 legacy 端口已尝试 ports=ok", kv(dl, "ports") == "ok", dl)
    fallback = [ln.strip() for ln in ser.splitlines()
                if "reason=firmware-no-poweroff" in ln]
    # 诚实口径：非 ACPI 分支不提前声称 poweroff；端口写入后若仍存活，
    # 最后一行必须是 result=reboot + reason，不得出现第二次 poweroff。
    check("S5 存活后走 honest reboot（result=reboot + reason）",
          kv(dl, "result") == "reboot" and bool(fallback), dl)
    check("S5 无矛盾的 poweroff 结论",
          not any("result=poweroff" in ln for ln in ser.splitlines()), dl)
    if fallback:
        # 主机限制：QEMU 6.2 -no-acpi 只实例化 PIIX3，不挂 PIIX4 PM，
        # 0x604/0xB004/0x4004 均无人解码；固件无法断电，内核按契约 honest
        # reboot（-no-reboot 下 QEMU 随之退出）。代码侧 legacy 路径保留给
        # Bochs/VBox 与带 ACPI 但缺 FADT 的固件。
        check("S5 真断电 poweroff（主机受限，见报告 R17 §S5）",
              False, fallback[0])
    check("S5 进程退出（-no-reboot 下 reboot 同样退出）", exited,
          "rc=%r" % rc)


SCEN = {"s1": s1, "s2": s2, "s3": s3, "s3b": s3b, "s4": s4, "s5": s5,
        "s6rb": s_reboot_guard, "s7": s_close_clean}


def main():
    want = [a for a in sys.argv[1:] if a in SCEN] or list(SCEN)
    for name in want:
        print("\n=== %s ===" % name)
        try:
            SCEN[name]()
        except Exception as e:
            check(name + " 异常", False, "%s: %s" % (type(e).__name__, e))
    total = len(results)
    ok = sum(1 for _, g in results if g)
    print("\nshutdown_probe: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
