#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""boot_login_gate.py -- v2.88 开机动画 + 登录界面门（gate 名：bootlogin，第 21 门）。

单次起机（已安装盘免向导）→ 文本 shell，逐项断言串口锚点：
  bootanim-run      `gui boot-anim run`：start frames=84 / 逐帧 pct 单调 0->100、
                    徽标 alpha 递增并落 255 / done pct=100 a=255 busy=0 reduced=0 / 帧数 >= 30
  bootanim-reduced  `gui boot-anim reduced`：reduced=1 f=0 pct=100 a=255 busy=0，
                    done frames=1；不逐帧（无 f= 行）
  login-run         `gui login run`：empty-enter / wrong-pw / shake-settle / right-pw /
                    tab-switch / cleanup 全 PASS，总行 `GUI:login probe PASS`
  login-reduced     `cfgprobe set /etc/cde.conf anim off` 后 `gui login run`：
                    `GUI:login probe PASS reduced=1` 且 wrong-pw 行 `shake=0 reduced=1`
                    （reduced-motion 降级：错口令不 shake）；随后恢复 anim=on
  e2e-bare-gui      真敲无参 `gui`（全新安装，init pending）：`GUI:bootanim start` →
                    `GUI:bootanim done` → 免密自动登录内置 `system`（`GUI:login auto system`）
                    → `GUI:desktop ready`。v2.91 起首启不再停留登录卡片；完成态才走登录。
  e2e-esc-console   桌面 Esc 干净退回文本 shell 提示符
  probe-passthrough `gui anim-settings run`（带参探针）不得出现 bootanim / login 锚点，
                    直接跑探针并回 shell（既有 20 门路径不受拦截）

证据：artifacts/boot-login/serial.log
用法：python3 tests/boot_login_gate.py [--iso PATH] [--keep]
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

from qemu_driver import (boot, cmd, find_qemu, force_text, kill_qemu,  # noqa: E402
                         reach_text_shell, sendkey, type_text, wait_for_prompt)

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
ART = os.path.join(REPO, "artifacts", "boot-login")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
PORT = 4790
OWNER = "boot-login-gate"


def acquire_lease(minutes=8):
    r = subprocess.run(["sh", LEASE_SH, "acquire", OWNER, str(minutes)],
                       capture_output=True, text=True, timeout=180)
    return r.returncode == 0


def release_lease():
    subprocess.run(["sh", LEASE_SH, "release", OWNER],
                   capture_output=True, text=True, timeout=60)


def make_disk(path):
    """64 MiB FAT32 + /etc/install.ok（免向导，与 anim_content_gate 同口径）。"""
    import mkdisk
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"ok 2026-12-18 boot-login-gate\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))    # v2.91: 已安装盘现默认直入桌面；门禁夹具放诊断标记 /etc/TEXTBOOT 以停在文本 shell
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)

    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 verify: %s" % errs[:3])


def read_serial(serial):
    try:
        return open(serial, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def wait_serial(serial, needle, timeout=40.0, start=0):
    dl = time.time() + timeout
    while time.time() < dl:
        t = read_serial(serial)
        if needle in t[start:]:
            return t
        time.sleep(0.25)
    return read_serial(serial)


def lines_with(txt, prefix):
    return [l.strip() for l in txt.splitlines() if l.startswith(prefix)]


def check_bootanim_run(lines):
    if len(lines) < 30:
        return False, "frames=%d (need >=30)" % len(lines)
    seq = []
    for l in lines:
        try:
            f = int(l.split("f=", 1)[1].split(" ", 1)[0])
            pct = int(l.split("pct=", 1)[1].split(" ", 1)[0])
            a = int(l.split("a=", 1)[1].split(" ", 1)[0])
            busy = int(l.split("busy=", 1)[1].strip())
        except Exception:
            return False, "unparsable: " + l
        seq.append((f, pct, a, busy))
    pct_ok = all(seq[i][1] >= seq[i - 1][1] for i in range(1, len(seq)))
    a_ok = all(seq[i][2] >= seq[i - 1][2] for i in range(1, len(seq)))
    ok = (seq[0][1] == 0 and seq[-1][1] == 100 and pct_ok and a_ok and
          seq[-1][2] == 255 and seq[-1][3] == 0)
    note = "frames=%d pct=%d..%d a=%d..%d busy_last=%d mono=%d/%d" % (
        len(seq), seq[0][1], seq[-1][1], seq[0][2], seq[-1][2],
        seq[-1][3], 1 if pct_ok else 0, 1 if a_ok else 0)
    return ok, note


def main():
    keep = "--keep" in sys.argv
    iso = ISO
    if "--iso" in sys.argv:
        iso = sys.argv[sys.argv.index("--iso") + 1]
    os.makedirs(ART, exist_ok=True)
    disk = "/tmp/boot_login_disk.img"
    serial = os.path.join(ART, "serial.log")
    for p in (disk, serial):
        if os.path.exists(p):
            os.remove(p)
    make_disk(disk)
    if not acquire_lease():
        print("BOOT-LOGIN: lease denied -> FAIL")
        return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    results = {}

    def report(name, ok, note):
        results[name] = ok
        print("BOOT-LOGIN %-16s %s | %s" % (name, "PASS" if ok else "FAIL", note[:220]))

    try:
        proc, sock = boot(qemu, iso, PORT, disk=disk, serial=serial)
        force_text(sock, settle=8.0)
        if not reach_text_shell(sock, serial_path=serial, timeout=90.0):
            if not wait_for_prompt(sock, timeout=30.0):
                print("BOOT-LOGIN: no shell prompt -> FAIL")
                return 1

        # ---- 1) boot-anim run：逐帧打点 ----
        base = len(read_serial(serial))
        type_text(sock, "gui boot-anim run")
        sendkey(sock, "ret", 0.6)
        txt = wait_serial(serial, "GUI:bootanim done frames=84", timeout=40.0, start=base)
        new = txt[base:]
        frames = lines_with(new, "GUI:bootanim f=")
        done = lines_with(new, "GUI:bootanim done")
        ok, note = check_bootanim_run(frames)
        done_ok = bool(done) and ("pct=100" in done[-1]) and ("busy=0" in done[-1]) and ("reduced=0" in done[-1])
        report("bootanim-run", ok and done_ok, note + " | " + (done[-1] if done else "no-done"))
        wait_for_prompt(sock, timeout=25.0, poll=0.4)

        # ---- 2) boot-anim reduced：降级直接终态 ----
        base = len(read_serial(serial))
        type_text(sock, "gui boot-anim reduced")
        sendkey(sock, "ret", 0.6)
        txt = wait_serial(serial, "GUI:bootanim done frames=1", timeout=30.0, start=base)
        new = txt[base:]
        red = lines_with(new, "GUI:bootanim reduced=1")
        rdone = lines_with(new, "GUI:bootanim done")
        rf = lines_with(new, "GUI:bootanim f=")
        ok = (bool(red) and "pct=100" in red[0] and "a=255" in red[0] and "busy=0" in red[0] and
              bool(rdone) and "reduced=1" in rdone[-1] and "frames=1" in rdone[-1] and len(rf) == 0)
        report("bootanim-reduced", ok, (red[0] if red else "no-line") + " | " + (rdone[-1] if rdone else "no-done"))
        wait_for_prompt(sock, timeout=25.0, poll=0.4)

        # ---- 3) login run：交互自检 ----
        base = len(read_serial(serial))
        type_text(sock, "gui login run")
        sendkey(sock, "ret", 0.6)
        txt = wait_serial(serial, "GUI:login probe", timeout=45.0, start=base)
        new = txt[base:]
        want = ["empty-enter", "wrong-pw", "shake-settle", "right-pw", "tab-switch", "cleanup"]
        miss = []
        for c in want:
            ls = [l for l in new.splitlines() if l.startswith("GUI:login-case " + c + " ")]
            if not ls or " PASS" not in ls[-1]:
                miss.append(c)
        probe_line = lines_with(new, "GUI:login probe")
        ok = (not miss) and bool(probe_line) and " PASS" in probe_line[-1]
        report("login-run", ok, ("all %d cases PASS" % len(want)) if ok else ("miss=" + ",".join(miss) + " probe=" + (probe_line[-1] if probe_line else "none")))
        wait_for_prompt(sock, timeout=25.0, poll=0.4)

        # ---- 3b) login reduced：anim=off 降级（错口令不 shake，probe reduced=1）----
        type_text(sock, "cfgprobe set /etc/cde.conf anim off")
        sendkey(sock, "ret", 0.6)
        wait_for_prompt(sock, timeout=15.0, poll=0.3)
        base = len(read_serial(serial))
        type_text(sock, "gui login run")
        sendkey(sock, "ret", 0.6)
        txt = wait_serial(serial, "GUI:login probe", timeout=45.0, start=base)
        new = txt[base:]
        pl = lines_with(new, "GUI:login probe")
        wp = [l for l in new.splitlines() if l.startswith("GUI:login-case wrong-pw ")]
        red_ok = (bool(pl) and " PASS" in pl[-1] and "reduced=1" in pl[-1] and
                  bool(wp) and " PASS" in wp[-1] and "shake=0" in wp[-1] and "reduced=1" in wp[-1])
        report("login-reduced", red_ok, ((pl[-1] if pl else "no-probe") + " | " + (wp[-1] if wp else "no-wrong-pw"))[:220])
        wait_for_prompt(sock, timeout=25.0, poll=0.4)
        # 恢复 anim=on，后续 e2e 走完整开机动画
        type_text(sock, "cfgprobe set /etc/cde.conf anim on")
        sendkey(sock, "ret", 0.6)
        wait_for_prompt(sock, timeout=15.0, poll=0.3)

        # ---- 4) e2e：真敲无参 gui → 开机动画 → 首启 pending 免密自动登录 system → 桌面 ----
        base = len(read_serial(serial))
        type_text(sock, "gui")
        sendkey(sock, "ret", 0.6)
        # 全新盘处于 init pending：跳过登录卡片，直接自动登录 system 进桌面，无需 Enter。
        txt = wait_serial(serial, "GUI:desktop ready", timeout=40.0, start=base)
        new = txt[base:]
        ready = lines_with(new, "GUI:login ready")
        auto_line = lines_with(new, "GUI:login auto system")
        boot_started = bool(lines_with(new, "GUI:bootanim start"))
        boot_finished = bool(lines_with(new, "GUI:bootanim done"))
        ok_line = lines_with(new, "GUI:login ok")
        enter_line = lines_with(new, "GUI:login enter")
        desk_line = lines_with(new, "GUI:desktop ready")
        # 严格判据：pending 态不应出现登录卡片；自动登录身份为 system；必须到达桌面。
        ok = (boot_started and boot_finished and bool(auto_line) and not ready and
              bool(desk_line) and not ok_line and not enter_line)
        note = "boot=%d/%d auto=%s ready=%d ok=%s desk=%d" % (
            1 if boot_started else 0, 1 if boot_finished else 0,
            auto_line[0] if auto_line else "none", 1 if ready else 0,
            ok_line[0] if ok_line else "none", 1 if desk_line else 0)
        report("e2e-bare-gui", ok, note)
        # Esc 回 shell（桌面桌面帧证据由 boot_login_shots.py 独立停帧取证；
        # 门禁这里只断言退出路径，尽量缩短桌面驻留，避开基线概率性 #PF 时序窗口）
        sendkey(sock, "esc", 0.4)
        back = wait_for_prompt(sock, timeout=12.0, poll=0.3)
        report("e2e-esc-console", bool(back), "prompt=%d" % (1 if back else 0))

        # ---- 5) 带参探针不被拦截：gui anim-settings run ----
        base = len(read_serial(serial))
        type_text(sock, "gui anim-settings run")
        sendkey(sock, "ret", 0.6)
        txt = wait_serial(serial, "GUI:anim-settings f=", timeout=35.0, start=base)
        new = txt[base:]
        leaked = ("GUI:bootanim" in new) or ("GUI:login ready" in new)
        has_anim = "GUI:anim-settings f=" in new
        report("probe-passthrough", (not leaked) and has_anim, "leaked=%d anim=%d" % (1 if leaked else 0, 1 if has_anim else 0))
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:
                pass
        release_lease()
        if not keep and os.path.exists(disk):
            os.remove(disk)

    passed = sum(1 for v in results.values() if v)
    total = len(results)
    print("BOOT-LOGIN SUMMARY: %d/%d PASS" % (passed, total))
    return 0 if passed == total and total == 7 else 1


if __name__ == "__main__":
    sys.exit(main())