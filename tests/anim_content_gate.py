#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""anim_content_gate.py -- v2.87 内容动画门（几何动画 -> 内容动画 P0）。

起客人机 -> 文本 shell -> 逐条 `gui cap2-<case>`，读串口日志断言
`GUI:cap2-<case> PASS ...`。覆盖：

  anim-stagger   容器 anim_stagger=2(32ms) + 3 子块(s=96ms 淡入+上浮)：
                 第 1 帧只有子 0 动、子 1/2 保持起始态；第 3 帧子 1 才起；
                 末帧全 255、y 落目标、busy=0
  anim-enter     ENTER_Y(dy=-12) + ENTER_A(a0=0)：起始帧 y=ty-12 / alpha=1，
                 末帧精确落 y=ty / alpha=255
  anim-scroll    OVF_SCROLL 视口 scroll_y 0->40（mask bit6）：单调推进、末帧=40
  anim-cap       20 子块抢 16 槽：16 建档、后 4 个直接终态、已建档全部收尾
  anim-zero      anim_ms==0 的子树 walk 不建档（16 槽全空、busy=0）
  anim-reenter   同一份声明重复提交不重置 elapsed（帧值单调）
  anim-outback   [回归] 既有几何动画 out-back 12 帧落点
  anim-interrupt [回归] 既有中途改目标接管
  anim-reduced   [回归] 既有 reduced motion 一帧直达

证据：artifacts/anim-content/serial.log
用法：python3 tests/anim_content_gate.py [--iso PATH] [--keep]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                         reach_text_shell, sendkey, type_text, wait_for_prompt)

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
ART = os.path.join(REPO, "artifacts", "anim-content")
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
PORT = 4768
OWNER = "anim-content-gate"

CASES = [
    "anim-stagger", "anim-enter", "anim-scroll", "anim-cap",
    "anim-zero", "anim-reenter",
    "anim-outback", "anim-interrupt", "anim-reduced", "anim-reduced2",
]


def acquire_lease(minutes=8):
    import subprocess
    r = subprocess.run(["sh", LEASE_SH, "acquire", OWNER, str(minutes)],
                       capture_output=True, text=True, timeout=180)
    return r.returncode == 0


def release_lease():
    import subprocess
    subprocess.run(["sh", LEASE_SH, "release", OWNER],
                   capture_output=True, text=True, timeout=60)


def make_disk(path):
    """64 MiB FAT32 + /etc/install.ok（与 play_wav_gate 同口径，免向导）。"""
    import mkdisk
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"ok 2026-12-17 anim-content-gate\n"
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




def check_settings_frames(frames):
    """设置页卡片逐张淡入：f1 卡0中间态/后卡起始态1；逐帧单调；末帧全255且busy=0。"""
    if len(frames) < 4:
        return False, "frames=%d (need >=4)" % len(frames)
    seq = []
    for l in frames:
        try:
            a_part = l.split(" a=", 1)[1].split(" ", 1)[0]
            al = [int(x) for x in a_part.split(",")]
            busy = int(l.split("busy=", 1)[1].strip())
            f_n = int(l.split("f=", 1)[1].split(" ", 1)[0])
        except Exception:
            return False, "unparsable: " + l
        seq.append((f_n, al, busy))
    first = seq[0][1]
    last = seq[-1][1]
    mono = True
    for i in range(1, len(seq)):
        for c in range(len(first)):
            if seq[i][1][c] < seq[i - 1][1][c]:
                mono = False
    ok = (len(first) >= 2 and 1 < first[0] < 255 and
          all(a == 1 for a in first[1:]) and
          mono and all(a == 255 for a in last) and seq[-1][2] == 0)
    note = "frames=%d f1=%s last=%s busy_last=%d mono=%d" % (
        len(seq), ",".join(map(str, first)), ",".join(map(str, last)),
        seq[-1][2], 1 if mono else 0)
    return ok, note

def main():
    keep = "--keep" in sys.argv
    iso = ISO
    if "--iso" in sys.argv:
        iso = sys.argv[sys.argv.index("--iso") + 1]
    os.makedirs(ART, exist_ok=True)
    disk = "/tmp/anim_content_disk.img"
    serial = os.path.join(ART, "serial.log")
    for p in (disk, serial):
        if os.path.exists(p):
            os.remove(p)
    make_disk(disk)
    if not acquire_lease():
        print("ANIM-CONTENT: lease denied -> FAIL")
        return 2
    qemu = find_qemu("/home/user/bin/qemu-system-i386")
    proc = None
    results = {}
    try:
        proc, sock = boot(qemu, iso, PORT, disk=disk, serial=serial)
        force_text(sock, settle=8.0)
        if not reach_text_shell(sock, serial_path=serial, timeout=90.0):
            if not wait_for_prompt(sock, timeout=30.0):
                print("ANIM-CONTENT: no shell prompt -> FAIL")
                return 1
        for case in CASES:
            mark = "GUI:cap2-%s " % case
            type_text(sock, "gui cap2-%s" % case)
            sendkey(sock, "ret", 0.6)
            deadline = time.time() + 30.0
            line = ""
            while time.time() < deadline:
                txt = read_serial(serial)
                pos = txt.find(mark)
                if pos >= 0:
                    end = txt.find("\n", pos)
                    line = txt[pos:(end if end > 0 else len(txt))].strip()
                    if " PASS" in line[:80] or " FAIL" in line[:80]:
                        break
                time.sleep(0.3)
            ok = " PASS" in line[:80]
            results[case] = (ok, line)
            print("ANIM-CONTENT %-15s %s | %s" % (case, "PASS" if ok else "FAIL", line[:160]))
            # 等回到 shell 提示符再发下一条
            wait_for_prompt(sock, timeout=20.0, poll=0.5)
        # ---- 生产消费点：设置页卡片逐张淡入（gui anim-settings run）----
        if proc is not None:
            type_text(sock, "gui anim-settings run")
            sendkey(sock, "ret", 0.6)
            deadline = time.time() + 45.0
            frames = []
            while time.time() < deadline:
                txt = read_serial(serial)
                frames = [l.strip() for l in txt.splitlines()
                          if l.startswith("GUI:anim-settings f=")]
                if frames and "busy=0" in frames[-1]:
                    break
                time.sleep(0.4)
            st_ok, st_note = check_settings_frames(frames)
            results["anim-settings"] = (st_ok, st_note)
            print("ANIM-CONTENT %-15s %s | %s" % ("anim-settings", "PASS" if st_ok else "FAIL", st_note[:200]))
    finally:
        if proc is not None:
            try:
                kill_qemu(proc)
            except Exception:
                pass
        release_lease()
        if not keep and os.path.exists(disk):
            os.remove(disk)

    passed = sum(1 for ok, _ in results.values() if ok)
    total = len(results)
    print("ANIM-CONTENT SUMMARY: %d/%d PASS" % (passed, total))
    return 0 if passed == total and total >= len(CASES) + 1 else 1


if __name__ == "__main__":
    sys.exit(main())