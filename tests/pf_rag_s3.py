#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_rag_s3.py — 单变量 RAG 镜像 3 窗取证（临时诊断，用完即摘）。零鼠标注入。"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
E = "/home/user/work/wt-pf-ctrl/artifacts/gate"
ROOT = os.path.join(E, "pf-rag-20261214")
ISO = os.path.join(E, "rag-single.iso")
PE = os.path.join(E, "rag-single.pe")
WRAP = os.path.join(REPO, "tools/qemu_window.sh")
RUNNER = os.path.join(HERE, "pf_cr_run.py")


def run_one(n):
    sample = "s%d" % n
    out = os.path.join(ROOT, "s%d" % n)
    os.makedirs(out, exist_ok=True)
    runner_log = os.path.join(out, "runner.log")
    cmd = [
        "sh", WRAP, "run", "pf-rag-" + sample, "12", "--",
        "python3", RUNNER,
        "--iso", ISO, "--pe", PE, "--out", out,
        "--group", "menu", "--timeout", "280",
        "--sample", sample, "--min-frames", "120",
    ]
    t0 = time.strftime("%H:%M:%S")
    with open(runner_log, "w") as lf:
        rc = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT).returncode
    t1 = time.strftime("%H:%M:%S")
    sp = os.path.join(out, "run-summary.json")
    summary = json.load(open(sp, errors="ignore")) if os.path.exists(sp) else {}
    return {
        "sample": sample, "rc": rc, "started": t0, "ended": t1, "out": out,
        "verdict": summary.get("verdict"), "frames": summary.get("frames"),
        "crashed": summary.get("crashed"), "valid": summary.get("valid"),
        "eip": summary.get("eip"), "esp": summary.get("esp"),
        "iso_sha": summary.get("iso_sha"), "pe_sha": summary.get("pe_sha"),
        "mouse_events_approx": summary.get("mouse_events_approx"),
        "tick_proxy_frame_lines": summary.get("tick_proxy_frame_lines"),
        "rag_lines": summary.get("rag_lines", []),
    }


def main():
    nmax = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    os.makedirs(ROOT, exist_ok=True)
    results = []
    for n in range(1, nmax + 1):
        r = run_one(n)
        results.append(r)
        print("[%s] rc=%s %s frames=%s crash=%s valid=%s rag=%d" % (
            r["sample"], r["rc"], r["verdict"], r["frames"],
            r["crashed"], r["valid"], len(r["rag_lines"])), flush=True)
        time.sleep(3)
    json.dump(results, open(os.path.join(ROOT, "manifest-s3.json"), "w"),
              ensure_ascii=False, indent=1)
    cr = sum(1 for r in results if r["crashed"])
    print("== crashed %d/%d" % (cr, len(results)))


if __name__ == "__main__":
    main()
