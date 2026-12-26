#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.96 G3: clock_ms() monotonic-clock CE regression probe.

Closes Northstar platform gap G3: a monotonic uptime-ms clock exposed to CE
apps (ABI slot 106, append-only), mapped to GLib g_get_monotonic_time() /
CLOCK_MONOTONIC by the browser adapter.

Flow (host-side, no QEMU lease required):
  1. Build tests/probe/v296_g3_clock_ms.c into a .ce via extapp/build_ce.sh.
  2. Run the .ce under tests/ce_sim.py (host simulator).
  3. Assert rc=91 and the marker line "G3 clock_ms OK".

Pass criteria:
  - simulator exits 91 (probe's own pass code);
  - the slot-106 thunk reaches the modelled clock and two samples are
    non-decreasing.

Exit code 0 on PASS, 1 on FAIL.  Log is written to
artifacts/review/v296-northstar/g3_clock_ms_probe.log.
"""
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
EXTAPP = os.path.join(REPO, "kernel_v25", "extapp")
SRC = os.path.join(HERE, "probe", "v296_g3_clock_ms.c")
STAGE = "v296g3_stage"
ART = os.path.join(REPO, "artifacts", "review", "v296-northstar")
LOG = os.path.join(ART, "g3_clock_ms_probe.log")

RC_RE = re.compile(r"rc=(\d+)")
MARKER = "G3 clock_ms OK"


def log(f, msg):
    print(msg)
    f.write(msg + "\n")


def main():
    os.makedirs(ART, exist_ok=True)
    with open(LOG, "w") as f:
        # 1. build the .ce (outdir is joined under extapp/, matching build_ce.sh)
        log(f, "== build G3 probe .ce ==")
        b = subprocess.run(
            ["sh", os.path.join(EXTAPP, "build_ce.sh"), SRC, STAGE],
            capture_output=True, text=True, cwd=REPO,
        )
        log(f, b.stdout.strip())
        if b.returncode != 0:
            log(f, b.stderr.strip())
            log(f, "FAIL: build_ce.sh returned %d" % b.returncode)
            return 1

        stage_dir = os.path.join(EXTAPP, STAGE)
        ce = None
        if os.path.isdir(stage_dir):
            for n in os.listdir(stage_dir):
                if n.endswith(".ce"):
                    ce = os.path.join(stage_dir, n)
        if ce is None:
            log(f, "FAIL: .ce not found under %s" % stage_dir)
            return 1
        log(f, "== built %s ==" % ce)

        # 2. run under the host simulator
        log(f, "== ce_sim run ==")
        s = subprocess.run(
            [sys.executable, os.path.join(HERE, "ce_sim.py"), ce],
            capture_output=True, text=True, cwd=REPO,
        )
        out = s.stdout.strip() + "\n" + s.stderr.strip()
        log(f, out.strip())

        result = 0
        m = RC_RE.search(out)
        rc = int(m.group(1)) if m else None
        if rc != 91:
            log(f, "FAIL: expected rc=91, got rc=%s" % rc)
            result = 1
        elif MARKER not in out:
            log(f, "FAIL: marker '%s' missing from sim output" % MARKER)
            result = 1
        else:
            log(f, "PASS: G3 clock_ms monotonic probe rc=91, marker present")

        # build_ce.sh stages the .ce under extapp/<STAGE>/; remove it so the
        # worktree carries source + this probe only (the .ce is reproducible).
        shutil.rmtree(stage_dir, ignore_errors=True)
        return result


if __name__ == "__main__":
    sys.exit(main())
