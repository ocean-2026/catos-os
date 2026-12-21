#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92 E9 开机动画长时/多轮压测探针（r2 轮，ISO catos-v2.91.2.iso）。

契约：bootui.c:57 `BU_BOOT_FRAMES 84`，每帧 50ms（5 ticks/帧，bootui.c:151）。
本探针在一次会话内重复 N 轮 `gui boot-anim run`，逐轮解析：
  - `GUI:bootanim start frames=84`
  - `GUI:bootanim done frames=84 pct=100 a=255 busy=0 reduced=0`
  - `GUI:bootanim perf frames=84 avg=<ms>ms min=<ms> max=<ms> total=<ms>`
汇总：轮数、帧数、avg/min/max 渲染耗时、总墙钟、是否出现 PANIC/CRASH/BD/三重故障。

证据：artifacts/review/v291/e-r2/e9-anim-stress.serial.log
      artifacts/review/v291/e-r2/e9-report.txt

用法: python3 tests/v292_e9_anim_stress.py [--rounds 6]
"""
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "e-r2")
ISO = os.path.join(REPO, "artifacts", "delivery", "catos-v2.91.2.iso")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "e-r2"
PORT = int(os.environ.get("V292_E9_PORT", "4693"))
BAD = ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "BAD-cur", "GUARD-CLOBBER",
       "PF:KS", "PF:SWAP", "PF:KSREFUSE", "BAD-CB")


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def read_serial(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def main():
    rounds = 6
    if "--rounds" in sys.argv:
        rounds = int(sys.argv[sys.argv.index("--rounds") + 1])
    os.makedirs(ART, exist_ok=True)
    serial = os.path.join(ART, "e9-anim-stress.serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    proc = sock = None
    report = []
    try:
        lease("acquire", 8)
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, serial=serial,
                             extra_args=["-vga", "vmware"])
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60):
            if not qd._serial_has(serial, "shell prompt ready"):
                raise RuntimeError("no shell prompt")

        wall0 = time.time()
        per_round = []
        for i in range(rounds):
            t0 = time.time()
            qd.type_text(sock, "gui boot-anim run", wait=0.05)
            qd.sendkey(sock, "ret", wait=0.3)
            # 等本轮 done 行出现
            dl = time.time() + 30.0
            done = False
            while time.time() < dl:
                time.sleep(0.5)
                txt = read_serial(serial)
                if txt.count("GUI:bootanim done") >= i + 1:
                    done = True
                    break
            per_round.append({"round": i + 1, "done": done,
                              "wall": time.time() - t0})
            print("E9 round %d done=%s wall=%.1fs" % (i + 1, done,
                                                      per_round[-1]["wall"]))

        wall = time.time() - wall0
        txt = read_serial(serial)

        perf = re.findall(
            r"GUI:bootanim perf frames=(\d+) avg=(\d+)ms min=(\d+) max=(\d+) total=(\d+)ms",
            txt)
        starts = txt.count("GUI:bootanim start frames=84")
        dones = txt.count("GUI:bootanim done frames=84")
        bad = [b for b in BAD if b in txt]

        report.append("E9 bootanim stress (%d rounds)" % rounds)
        report.append("wall total = %.1fs" % wall)
        report.append("start frames=84 count = %d" % starts)
        report.append("done frames=84  count = %d" % dones)
        report.append("perf rounds parsed = %d" % len(perf))
        if perf:
            avgs = [int(p[1]) for p in perf]
            mins = [int(p[2]) for p in perf]
            maxs = [int(p[3]) for p in perf]
            tots = [int(p[4]) for p in perf]
            report.append("avg render ms: mean=%.1f min=%d max=%d" %
                          (sum(avgs) / len(avgs), min(mins), max(maxs)))
            report.append("min frame ms: min=%d max=%d" % (min(mins), max(mins)))
            report.append("max frame ms: min=%d max=%d" % (min(maxs), max(maxs)))
            report.append("total render ms per round: min=%d max=%d" %
                          (min(tots), max(tots)))
        report.append("BAD markers = %s" % (",".join(bad) if bad else "-"))
        for p in perf:
            report.append("  perf frames=%s avg=%sms min=%s max=%s total=%sms" % p)

        ok = (starts == rounds and dones == rounds and not bad
              and len(perf) == rounds)
        report.append("RESULT=%s" % ("PASS" if ok else "FAIL"))
        print("\n".join(report))
        with open(os.path.join(ART, "e9-report.txt"), "w") as f:
            f.write("\n".join(report) + "\n")
        return 0 if ok else 1
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
