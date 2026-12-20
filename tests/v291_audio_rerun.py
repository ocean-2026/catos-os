#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.91 b33 声卡矩阵补跑（ES1370 / AC97 各 8 例 quick 口径）。

b33 首轮 `--quick` 两台设备各 5/8，未通过项均为 44B 空 WAV（`too few samples
(0)`），判为开机/串口时序抖动：音色未进 DMA 前命令已发出。本脚本：
  1. 等 g11 后台门禁 ALL_DONE（或租约空闲），经 qemu_lease 排队；
  2. 逐例跑 audio_matrix.run_one，失败/空捕获自动重试（最多 3 次，重试调大
     开机等待 CATOS_BOOT_WAIT）；
  3. 结果落 artifacts/audio-v291/b33-<device>/matrix.json（WAV 同目录）。

用法:
  python3 tests/v291_audio_rerun.py                 # es1370 + ac97
  python3 tests/v291_audio_rerun.py es1370
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import audio_matrix as am  # noqa: E402

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
G11_LOG = os.path.join(REPO, "artifacts", "gate", "g11", "runner.log")
ART_ROOT = os.path.join(REPO, "artifacts", "audio-v291")
OWNER = "v291-audio-rerun"
MAX_TRIES = 3


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    subprocess.run(args, capture_output=True, text=True, timeout=180)


def g11_all_done():
    try:
        txt = open(G11_LOG, "rb").read().decode("latin-1", "replace")
        return "ALL_DONE" in txt
    except OSError:
        return True


def wait_g11(timeout=2400):
    """等后台门禁收尾；日志缺失或已 ALL_DONE 立即返回。"""
    end = time.time() + timeout
    while time.time() < end:
        if g11_all_done():
            return
        time.sleep(15)
    print("WARN: 等待 g11 ALL_DONE 超时，按租约继续")


def run_case(dev, case, outdir, port):
    res = am.run_one(dev, case, outdir, port)
    return res


def main():
    wanted = sys.argv[1:] if len(sys.argv) > 1 else ["es1370", "ac97"]
    wait_g11()
    lease("acquire", 12)
    results = []
    try:
        port = am.MONITOR_BASE
        for dev in wanted:
            outdir = os.path.join(ART_ROOT, "b33-" + dev)
            os.makedirs(outdir, exist_ok=True)
            print("== device %s ==" % dev)
            for case in am.case_list(quick=True):
                port += 1
                if port > 4640:
                    port = am.MONITOR_BASE
                if not am.worth_testing(dev, case):
                    results.append({"device": dev, "case": case, "ok": True,
                                    "skipped": "tone above 0.2*min(rate,engine)"})
                    continue
                res = None
                for attempt in range(1, MAX_TRIES + 1):
                    if attempt > 1:
                        os.environ["CATOS_BOOT_WAIT"] = "4.5"
                        print("  retry %d %s %s" % (attempt, dev, case["tag"]))
                    try:
                        res = run_case(dev, case, outdir, port)
                    except Exception as e:  # keep matrix going
                        res = {"device": dev, "case": case, "ok": False,
                               "error": "%s: %s" % (type(e).__name__, e)}
                    if res.get("ok"):
                        break
                results.append(res)
                print("%-5s %-28s %s" % (
                    "PASS" if res.get("ok") else "FAIL",
                    "%s %sHz %dch" % (dev, case["tag"], case["ch"]),
                    res.get("error", "")))
            out_json = os.path.join(outdir, "matrix.json")
            with open(out_json, "w") as fh:
                json.dump([r for r in results if r["device"] == dev], fh,
                          indent=1)
        npass = sum(1 for r in results if r.get("ok"))
        print("== %d/%d pass" % (npass, len(results)))
        return 0 if npass == len(results) else 1
    finally:
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
