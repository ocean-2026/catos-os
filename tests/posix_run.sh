#!/bin/sh
# posix_run.sh -- one-command rerun for the posix-1206 minimal closed loop.
#
# Phases (each logs under artifacts/posix-1206/run/):
#   1. build        kernel_v25/build.sh iso (skip with --no-build)
#   2. posix-probe  live fork/exec/waitpid: exit 0, exit 7, signaled
#   3. pipe-regress existing `A | B` pipeline regression (no regression)
#   4. bg-regress   existing background-job / `jobs` / `log TID` probe
#   5. gate-14      full 14-gate suite against the just-built ISO
#
# Usage:
#   sh tests/posix_run.sh            # build + every phase
#   sh tests/posix_run.sh --no-build # reuse the current kernel.pe / ISO
#
# Exit code: 0 only if every phase passes; otherwise the first failing phase
# leaves its log under run/ and the script exits non-zero.
set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
K="$REPO/kernel_v25"
OUT="$REPO/artifacts/posix-1206/run"
mkdir -p "$OUT"

DO_BUILD=1
while [ $# -gt 0 ]; do
    case "$1" in
        --no-build) DO_BUILD=0 ;;
        *) echo "unknown arg: $1"; exit 2 ;;
    esac
    shift
done

PATH=/home/user/bin:$PATH
export PATH

PHASE_FAIL=""

run_phase() {
    name="$1"; shift
    log="$OUT/$name.log"
    echo "== phase: $name =="
    "$@" > "$log" 2>&1
    rc=$?
    if [ "$rc" -eq 0 ]; then
        echo "GREEN $name"
    else
        echo "RED   $name (rc=$rc) -- see $log"
        PHASE_FAIL="$PHASE_FAIL $name"
    fi
    return $rc
}

if [ "$DO_BUILD" = "1" ]; then
    run_phase build sh -c "cd '$K' && sh build.sh iso" || exit 1
fi

run_phase posix-probe  python3 "$REPO/tests/posix_probe.py"
run_phase pipe-regress python3 "$REPO/tests/p12_pipe_regress.py"
run_phase bg-regress  python3 "$REPO/tests/bg_probe.py"

# Full 14-gate suite against the current kernel.pe / ISO.  The gate itself
# records HEAD + payload sha on every log line; its SUMMARY.txt decides green.
run_phase gate-14     sh "$REPO/tools/gate_all.sh" --no-build

if [ -n "$PHASE_FAIL" ]; then
    echo "POSIX-1206 RESULT: RED:$PHASE_FAIL"
    exit 1
fi
echo "POSIX-1206 RESULT: GREEN (build, posix-probe, pipe, bg, 14 gates)"
exit 0
