#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_rag_batch.py — RAG 守卫两组各 6 次交替量化跑窗（临时诊断，用完即摘）。

组 A：基线 diag2；组 B：CATOS_PF_RAG=1 守卫镜像。
交替 A1 B1 A2 B2 ...；每窗独立进程 + 独立目录；硬闸由 runner 判 120 帧。
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
E = "/home/user/work/wt-pf-ctrl/artifacts/gate"
ROOT = os.path.join(E, "pf-rag-20261214")

A_ISO = os.path.join(E, "pf-cr-20261213-w1/diag2-pfcr.iso")
A_PE = os.path.join(E, "pf-cr-20261213-w1/diag2-pfcr.pe")
B_ISO = os.path.join(E, "pf-ab-20261213-w1/ab-h-rag.iso")
B_PE = os.path.join(E, "pf-ab-20261213-w1/ab-h-rag.pe")

WRAP = os.path.join(REPO, "tools/qemu_window.sh")
RUNNER = os.path.join(HERE, "pf_cr_run.py")


def run_one(group, n):
    sample = "%s%d" % (group, n)
    iso, pe = (A_ISO, A_PE) if group == "A" else (B_ISO, B_PE)
    out = os.path.join(ROOT, "%s%d" % (group.lower(), n))
    os.makedirs(out, exist_ok=True)
    runner_log = os.path.join(out, "runner.log")
    cmd = [
        "sh", WRAP, "run", "pf-rag-" + sample, "12", "--",
        "python3", RUNNER,
        "--iso", iso, "--pe", pe, "--out", out,
        "--group", "menu", "--timeout", "280",
        "--sample", sample, "--min-frames", "120",
    ]
    t0 = time.strftime("%H:%M:%S")
    with open(runner_log, "w") as lf:
        rc = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT).returncode
    t1 = time.strftime("%H:%M:%S")
    summary = {}
    sp = os.path.join(out, "run-summary.json")
    if os.path.exists(sp):
        summary = json.load(open(sp, errors="ignore"))
    return {
        "sample": sample, "group": group, "rc": rc, "started": t0, "ended": t1,
        "out": out,
        "verdict": summary.get("verdict"),
        "frames": summary.get("frames"),
        "crashed": summary.get("crashed"),
        "valid": summary.get("valid"),
        "eip": summary.get("eip"),
        "esp": summary.get("esp"),
        "iso_sha": summary.get("iso_sha"),
        "pe_sha": summary.get("pe_sha"),
        "mouse_events_approx": summary.get("mouse_events_approx"),
        "tick_proxy_frame_lines": summary.get("tick_proxy_frame_lines"),
        "rag_lines": summary.get("rag_lines", []),
    }


def main():
    nmax = int(sys.argv[1]) if len(sys.argv) > 1 else 6
    os.makedirs(ROOT, exist_ok=True)
    results = []
    for n in range(1, nmax + 1):
        for group in ("A", "B"):
            r = run_one(group, n)
            results.append(r)
            print("[%s] rc=%s %s frames=%s crash=%s valid=%s rag=%d" % (
                r["sample"], r["rc"], r["verdict"], r["frames"],
                r["crashed"], r["valid"], len(r["rag_lines"])), flush=True)
            # 两隙之间让出：释放锁后稍候再取下一隙
            time.sleep(3)
    manifest = os.path.join(ROOT, "manifest.json")
    json.dump(results, open(manifest, "w"), ensure_ascii=False, indent=1)
    print("== manifest:", manifest)
    ca = sum(1 for r in results if r["group"] == "A" and r["crashed"])
    cb = sum(1 for r in results if r["group"] == "B" and r["crashed"])
    print("== A crashed %d/%d ; B crashed %d/%d" % (
        ca, sum(1 for r in results if r["group"] == "A"),
        cb, sum(1 for r in results if r["group"] == "B")))


if __name__ == "__main__":
    main()
