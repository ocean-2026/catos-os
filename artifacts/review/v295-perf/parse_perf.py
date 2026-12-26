#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""解析 serial-*.log，提取 GUI:perf（整帧 us）与 RENDER:stage_us（阶段 avg/p95）。

用法：python3 parse_perf.py <logdir>
输出每个场景一行：场景 帧数 us_avg us_median us_p95 px_avg rects_avg
        以及各阶段 avg/p95。
"""
import os
import re
import sys
import glob

PERF_RE = re.compile(
    r"GUI:perf n=(\d+) us_avg=(\d+) us_median=(\d+) us_p95=(\d+) "
    r"px_avg=(\d+) rects_avg=(\d+)")
STAGE_RE = re.compile(r"RENDER: stage_us:(.*)")


def parse_log(path):
    perf = []
    stages = []
    with open(path, errors="ignore") as f:
        for ln in f:
            m = PERF_RE.search(ln)
            if m:
                perf.append(tuple(int(x) for x in m.groups()))
                continue
            m = STAGE_RE.search(ln)
            if m:
                seg = m.group(1)
                pairs = re.findall(r"(\w+)=avg(\d+)/p95=(\d+)", seg)
                stages.append(pairs)
    return perf, stages


def main():
    d = sys.argv[1] if len(sys.argv) > 1 else "."
    for path in sorted(glob.glob(os.path.join(d, "serial-*.log"))):
        scen = os.path.basename(path).replace("serial-", "").replace(".log", "")
        if scen == "all":
            continue
        perf, stages = parse_log(path)
        print("== %s (%s)" % (scen, os.path.basename(d)))
        if perf:
            p = perf[-1]
            print("  perf n=%d us_avg=%d us_median=%d us_p95=%d px_avg=%d rects_avg=%d"
                  % p)
        if stages:
            pairs = stages[-1]
            print("  stages: " + " ".join(
                "%s avg=%s p95=%s" % (k, a, b) for k, a, b in pairs))


if __name__ == "__main__":
    main()
