#!/bin/sh
# run_probe.sh -- reproduce the v2.96 cc-chrome P1 acceptance sample (host-only, no QEMU).
#
# Flow:
#   1. Build the host cc from kernel_v25/extapp/cc.c via gcc -DCC_HOST + tests/host_shim.c
#   2. Compile probe/src/probe_p1.c to a CE image
#   3. Run it under tests/ce_sim.py with the staged INPUT.DAT and dump RESULT.DAT
#
# Usage:
#   sh artifacts/review/v296-cc-chrome/scripts/run_probe.sh
#
# Exit code: 0 only if cc compiles cleanly AND the simulator returns rc=89.
set -u

ROOT=$(cd "$(dirname "$0")/../../../.." && pwd)
PROBE="$ROOT/artifacts/review/v296-cc-chrome/probe"
CC_HOST="$PROBE/cc_host"
SRC="$PROBE/src/probe_p1.c"
CE="$PROBE/out/probe_p1.ce"
STAGE="$PROBE/stage/INPUT.DAT"
OUTDIR="$PROBE/out"

cd "$ROOT" || exit 2

echo "== [1/3] build host cc =="
gcc -DCC_HOST \
    -I kernel_v25/extapp -I kernel_v25/include \
    tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition \
    -o "$CC_HOST" || { echo "BUILD FAIL"; exit 2; }

mkdir -p "$PROBE" "$OUTDIR"

echo "== [2/3] compile probe =="
"$CC_HOST" "$SRC" "$CE" 2>&1 | tee "$OUTDIR/compile.log" || { echo "COMPILE FAIL"; exit 3; }

echo "== [3/3] run under ce_sim =="
python3 tests/ce_sim.py "$CE" \
    --file "$STAGE" INPUT.DAT \
    --dump-dir "$OUTDIR" 2>&1 | tee "$OUTDIR/sim.log"

grep -q "rc=89" "$OUTDIR/sim.log" || { echo "VERDICT FAIL: expected rc=89"; exit 4; }
echo "VERDICT PASS: probe_p1 rc=89, RESULT.DAT=$(wc -c < "$OUTDIR/RESULT.DAT") bytes"
