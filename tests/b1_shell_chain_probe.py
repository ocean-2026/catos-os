#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""b1_shell_chain_probe.py -- B1 首刀目标探针（J17a/J17b + 主题零回归）。

断言：
  A. `$?` 三值：成功段 = 0；未知命令 = 127；失败内建 = 非 0。
  B. `&&` / `||` 短路：左真右执行、左假右跳过；左假 `||` 执行；左真 `||` 跳过。
  C. 引号内 `&&` 不切分；9 段链不崩（超限截断/告警，不 panic）。
  D. 主题零回归：桌面帧 dark→light→dark，dark 前后逐像素差异 < 0.1%（仅光标），
     且 light 与 dark 差异显著（证明切换真的生效）。

用法：python3 tests/b1_shell_chain_probe.py [catos.iso]
退出码：0 全过；1 有失败；2 环境错误。
"""
import hashlib
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import qemu_driver as q

ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "b1-shell-chain")
os.makedirs(OUT, exist_ok=True)
STAGE = os.path.join(tempfile.gettempdir(), "b1_probe_%d" % os.getpid())
os.makedirs(STAGE, exist_ok=True)
DISK = os.path.join(STAGE, "disk.img")
PORT = 4561

results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-40s %s" % ("PASS" if ok else "FAIL", name, note))


def boot_fixed(port, disk):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port]
    if disk:
        cmdline += ["-drive", "file=%s,format=raw,if=ide" % disk]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor on port %d" % port)


def do(sock, line, wait=1.0):
    # qemu_driver maps '?' to shift-dot (produces '>') and has no '"'.
    buf = ""
    for ch in line:
        if ch == "?":
            if buf: q.type_text(sock, buf, 0.01); buf = ""
            q.sendkey(sock, "shift-slash", 0.05)
        elif ch == '"':
            if buf: q.type_text(sock, buf, 0.01); buf = ""
            q.sendkey(sock, "shift-apostrophe", 0.05)
        else:
            buf += ch
    if buf: q.type_text(sock, buf, 0.01)
    q.sendkey(sock, "ret", wait)


def has_line(text, token):
    """True when some screen line is exactly `token` (ignores the echoed
    command line, which contains the same literal but is longer)."""
    return any(l.strip() == token for l in text.splitlines())


def shot(sock, name):
    ppm = os.path.join(OUT, name + ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(sock, "screendump %s" % ppm, 1.2)
    for _ in range(20):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    return ppm


def ppm_data(path):
    """Return (w, h, bytes) for a P6 PPM."""
    with open(path, "rb") as f:
        raw = f.read()
    # header: P6 <w> <h> <max>\n  (tokens separated by whitespace)
    idx = 0
    toks = []
    while len(toks) < 4:
        while idx < len(raw) and raw[idx:idx + 1].isspace():
            idx += 1
        if raw[idx:idx + 1] == b"#":
            while raw[idx:idx + 1] not in (b"\n", b""):
                idx += 1
            continue
        start = idx
        while idx < len(raw) and not raw[idx:idx + 1].isspace():
            idx += 1
        toks.append(raw[start:idx])
    while idx < len(raw) and raw[idx:idx + 1].isspace():
        idx += 1
    w, h = int(toks[1]), int(toks[2])
    return w, h, raw[idx:idx + w * h * 3]


def frame_diff(a, b):
    wa, ha, da = ppm_data(a)
    wb, hb, db = ppm_data(b)
    if (wa, ha) != (wb, hb):
        return 1.0, "size mismatch %dx%d vs %dx%d" % (wa, ha, wb, hb)
    n = wa * ha
    diff = 0
    for i in range(0, n * 3, 3):
        if da[i:i + 3] != db[i:i + 3]:
            diff += 1
    return diff / float(n), "%dx%d diff=%d (%.3f%%)" % (wa, ha, diff, 100.0 * diff / n)


def main():
    iso = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else ISO
    if not os.path.isfile(iso) or not os.path.isfile(SHIPPED):
        print("missing iso/disk: %s / %s" % (iso, SHIPPED))
        return 2
    nodisk = os.environ.get("B1_NO_DISK") == "1"
    if nodisk:
        # No disk => no /etc/autostart => no desktop auto-entry.  Used while a
        # pre-existing vbe24_shadow_init fault blocks the GUI boot path.
        disk_arg = None
    else:
        shutil.copy2(SHIPPED, DISK)
        disk_arg = DISK

    p, s = boot_fixed(PORT, disk_arg)
    try:
        time.sleep(12.0)
        if not nodisk:
            q.sendkey(s, "esc", 1.0)
            time.sleep(1.0)
        q.force_text(s)
        if not q.wait_for_prompt(s, 120.0):
            print("FATAL: no prompt")
            return 2

        # ---------------- A. $? 三值 ----------------
        do(s, "clear", 0.6)
        do(s, "echo rcok=1", 0.8)
        do(s, "echo q0=$?", 0.8)
        t = q.screen_text(s)
        check("$? after success == 0", has_line(t, "q0=0"), "q0=0")

        do(s, "zzz_nocmd_b1", 0.9)
        do(s, "echo q127=$?", 0.9)
        t = q.screen_text(s)
        check("$? after unknown == 127", has_line(t, "q127=127"), t[-80:].replace("\n", " | "))

        do(s, "cd /no_such_dir_b1", 0.9)
        do(s, "echo qcd=$?", 0.9)
        t = q.screen_text(s)
        ok = any(l.strip().startswith("qcd=") and l.strip() != "qcd=0" for l in t.splitlines())
        check("$? after failed cd != 0", ok, t[-80:].replace("\n", " | "))

        # ---------------- B. && / || 短路 ----------------
        do(s, "clear", 0.6)
        do(s, "echo A1 && echo B1", 1.0)
        t = q.screen_text(s)
        check("&& left true runs right", has_line(t, "A1") and has_line(t, "B1"), "A1+B1")

        do(s, "clear", 0.6)
        do(s, "cd /no_such_dir_b1 && echo C1", 1.0)
        t = q.screen_text(s)
        check("&& left false skips right", not has_line(t, "C1"), "C1 absent")

        do(s, "clear", 0.6)
        do(s, "cd /no_such_dir_b1 || echo D1", 1.0)
        t = q.screen_text(s)
        check("|| left false runs right", has_line(t, "D1"), "D1 present")

        do(s, "clear", 0.6)
        do(s, "echo E1 || echo F1", 1.0)
        t = q.screen_text(s)
        check("|| left true skips right", has_line(t, "E1") and not has_line(t, "F1"), "E1 only")

        # ---------------- B2. 内建 rc + 按段展开（J17 前置） ----------------
        do(s, "clear", 0.6)
        do(s, "mkdir /tmp/rcx", 0.9)
        do(s, "mkdir /tmp/rcx", 0.9)
        do(s, "echo m2=$?", 0.8)
        t = q.screen_text(s)
        check("mkdir duplicate -> rc!=0", not has_line(t, "m2=0"), t[-60:].replace("\n", " | "))

        do(s, "clear", 0.6)
        do(s, "rm /no_such_file_rcx", 0.9)
        do(s, "echo r=$?", 0.8)
        t = q.screen_text(s)
        check("rm missing -> rc!=0", not has_line(t, "r=0"), t[-60:].replace("\n", " | "))

        do(s, "clear", 0.6)
        do(s, "cp /no_such_file_rcx /tmp/q", 0.9)
        do(s, "echo c=$?", 0.8)
        t = q.screen_text(s)
        check("cp missing -> rc!=0", not has_line(t, "c=0"), t[-60:].replace("\n", " | "))

        do(s, "clear", 0.6)
        do(s, "mv /no_such_file_rcx /tmp/q2", 0.9)
        do(s, "echo v=$?", 0.8)
        t = q.screen_text(s)
        check("mv missing -> rc!=0", not has_line(t, "v=0"), t[-60:].replace("\n", " | "))

        # per-segment $? : the right side must see the LEFT segment's status
        do(s, "clear", 0.6)
        do(s, "cd /no_such_dir_rcx || echo seg=$?", 1.0)
        t = q.screen_text(s)
        check("|| right sees left rc (seg=1)", has_line(t, "seg=1"), t[-60:].replace("\n", " | "))

        do(s, "clear", 0.6)
        do(s, "echo ok && echo seg2=$?", 1.0)
        t = q.screen_text(s)
        check("&& right sees left rc 0", has_line(t, "seg2=0"), t[-60:].replace("\n", " | "))

        do(s, "clear", 0.6)
        do(s, "cd /no_such_dir_rcx && echo never_here", 1.0)
        do(s, "echo after=$?", 0.9)
        t = q.screen_text(s)
        check("chain skip leaves rc=1", (not has_line(t, "never_here")) and has_line(t, "after=1"),
              t[-70:].replace("\n", " | "))

        # ---------------- C. 引号 / 深度 ----------------
        do(s, "clear", 0.6)
        do(s, 'echo "a && b"', 1.0)
        t = q.screen_text(s)
        check("quoted && not split", has_line(t, "a && b"), t[-60:].replace("\n", " | "))

        do(s, "clear", 0.6)
        do(s, "echo 1 && echo 2 && echo 3 && echo 4 && echo 5 && echo 6 && echo 7 && echo 8 && echo 9", 2.5)
        t = q.screen_text(s)
        bad = ("PANIC" in t) or ("EXCEPTION" in t) or ("#PF" in t)
        check("9-link chain does not panic", not bad, "no panic marker")

        do(s, "echo alive_after_chain", 1.0)
        t = q.screen_text(s)
        check("shell alive after chain", has_line(t, "alive_after_chain"), "prompt usable")

        # ---------------- D. 主题零回归（桌面帧） ----------------
        if nodisk:
            print("SKIP theme frame checks (no disk / GUI blocked)")
            do(s, "poweroff", 1.0)
            ok = sum(1 for _, v in results if v)
            print("\nSUMMARY: %d/%d PASS" % (ok, len(results)))
            with open(os.path.join(OUT, "summary.txt"), "w") as f:
                for n, v in results:
                    f.write("%s %s\n" % ("PASS" if v else "FAIL", n))
                f.write("SUMMARY: %d/%d\n" % (ok, len(results)))
            return 0 if ok == len(results) else 1
        do(s, "theme dark", 1.2)
        do(s, "desktop", 1.0)
        time.sleep(8.0)
        f1 = shot(s, "01-dark-before")
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(s)
        q.wait_for_prompt(s, 90.0)

        do(s, "theme light", 1.2)
        do(s, "desktop", 1.0)
        time.sleep(8.0)
        f2 = shot(s, "02-light")
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(s)
        q.wait_for_prompt(s, 90.0)

        do(s, "theme dark", 1.2)
        do(s, "desktop", 1.0)
        time.sleep(8.0)
        f3 = shot(s, "03-dark-after")
        q.sendkey(s, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(s)
        q.wait_for_prompt(s, 90.0)

        if all(os.path.exists(f) for f in (f1, f2, f3)):
            r_loop, n_loop = frame_diff(f1, f3)
            r_switch, n_switch = frame_diff(f1, f2)
            check("theme round-trip zero regression (<0.1%)", r_loop < 0.001, n_loop)
            check("theme light actually repaints (>5%)", r_switch > 0.05, n_switch)
        else:
            check("screendump frames present", False, "missing ppm")

        do(s, "poweroff", 1.0)
    finally:
        try:
            q.kill_qemu(p)
        except Exception:
            pass

    ok = sum(1 for _, v in results if v)
    print("\nSUMMARY: %d/%d PASS" % (ok, len(results)))
    with open(os.path.join(OUT, "summary.txt"), "w") as f:
        for n, v in results:
            f.write("%s %s\n" % ("PASS" if v else "FAIL", n))
        f.write("SUMMARY: %d/%d\n" % (ok, len(results)))
    return 0 if ok == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
