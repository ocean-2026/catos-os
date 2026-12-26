#!/bin/sh
# run_probe.sh -- reproduce the v2.96 cc -> Northstar route evidence (host-only, no QEMU).
#
# Flow:
#   1. Build the host cc from kernel_v25/extapp/cc.c via gcc -DCC_HOST + tests/host_shim.c
#   2. Compile P1 sample probe/src/probe_p1.c and run it under ce_sim.py (rc=89)
#   3. Compile the Northstar-derived lifted module northstar/src/ns_dt_probe.c
#      and run it under ce_sim.py (rc=91)
#
# Usage:
#   sh artifacts/review/v296-cc-northstar/scripts/run_probe.sh
#
# Exit code 0 only if both images compile cleanly AND the simulators return
# rc=89 and rc=91 respectively.
set -u

ROOT=$(cd "$(dirname "$0")/../../../.." && pwd)
REVIEW="$ROOT/artifacts/review/v296-cc-northstar"
PROBE="$REVIEW/probe"
NS="$REVIEW/northstar"
CC_HOST="$REVIEW/cc_host"

cd "$ROOT" || exit 2

echo "== [1/4] build host cc =="
gcc -DCC_HOST \
    -I kernel_v25/extapp -I kernel_v25/include \
    tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition \
    -o "$CC_HOST" || { echo "BUILD FAIL"; exit 2; }

mkdir -p "$PROBE/out" "$NS/out"

echo "== [2/4] compile P1 sample =="
"$CC_HOST" "$PROBE/src/probe_p1.c" "$PROBE/out/probe_p1.ce" 2>&1 | tee "$PROBE/out/compile.log" \
    || { echo "P1 COMPILE FAIL"; exit 3; }

echo "== [3/4] run P1 under ce_sim =="
python3 tests/ce_sim.py "$PROBE/out/probe_p1.ce" \
    --file "$PROBE/stage/INPUT.DAT" INPUT.DAT \
    --dump-dir "$PROBE/out" 2>&1 | tee "$PROBE/out/sim.log"
grep -q "rc=89" "$PROBE/out/sim.log" || { echo "VERDICT FAIL: P1 expected rc=89"; exit 4; }

echo "== [4/4] compile + run Northstar lifted module =="
"$CC_HOST" "$NS/src/ns_dt_probe.c" "$NS/out/ns_dt_probe.ce" 2>&1 | tee "$NS/out/compile.log" \
    || { echo "NORTHSTAR COMPILE FAIL"; exit 5; }
python3 tests/ce_sim.py "$NS/out/ns_dt_probe.ce" \
    --dump-dir "$NS/out" 2>&1 | tee "$NS/out/sim.log"
grep -q "rc=91" "$NS/out/sim.log" || { echo "VERDICT FAIL: northstar probe expected rc=91"; exit 6; }

echo "VERDICT PASS: P1 rc=89, northstar lifted module rc=91"
