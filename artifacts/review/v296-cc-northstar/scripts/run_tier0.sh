#!/bin/sh
# run_tier0.sh -- reproduce the Tier-0 Northstar acceptance sample (host-only, no QEMU).
#
# Acceptance: the VERBATIM Northstar translation unit src/datetime.c (plus its
# header datetime.h) compiles under the CatOS cc subset and passes its assertions
# on the host CE simulator (ce_sim.py).  The Northstar source is NOT modified;
# the CatOS-side harness is tier0_main.c (driver) + include/cc_std/glib.h
# (glib-lite v1 shim) + the cc_rt runtime.
#
# Why a combined TU: cc is a single-translation-unit compiler and its
# preprocessor does not survive including a .c from a .c (recursive include
# exhausts the preprocess buffer).  The build therefore textually prepends the
# verbatim datetime.c to the driver into tier0_combined.c (a generated artifact);
# the verbatim source stays byte-identical in src/datetime.c.
#
# Flow:
#   1. Build the host cc (gcc -DCC_HOST + tests/host_shim.c).
#   2. Assemble tier0_combined.c = datetime.c (verbatim) + tier0_main.c (minus
#      its `#include "datetime.c"` line).
#   3. Compile to out/tier0.ce with cc_host.
#   4. Run ce_sim.py; expect rc=91 and RESULT.DAT `d2=20813 ms=45045500`.
#
# Usage:
#   sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh
set -u

ROOT=$(cd "$(dirname "$0")/../../../.." && pwd)
REVIEW="$ROOT/artifacts/review/v296-cc-northstar"
T0="$REVIEW/tier0"
SRC="$T0/src"
OUT="$T0/out"
CC_HOST="$REVIEW/cc_host"

cd "$ROOT" || exit 2
mkdir -p "$OUT"

# cc's local-include probe keys off the source argv path: on the host shim the
# absolute source dir does not resolve, so feed RELATIVE source/output paths.
REL_REVIEW="artifacts/review/v296-cc-northstar"
REL_SRC="$REL_REVIEW/tier0/src"
REL_OUT="$REL_REVIEW/tier0/out"

echo "== [1/4] build host cc =="
gcc -DCC_HOST \
    -I kernel_v25/extapp -I kernel_v25/include \
    tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition \
    -o "$CC_HOST" || { echo "BUILD FAIL"; exit 2; }

echo "== [2/4] assemble combined TU (verbatim datetime.c + driver) =="
cat "$SRC/datetime.c" > "$SRC/tier0_combined.c"
echo >> "$SRC/tier0_combined.c"
sed '/#include "datetime.c"/d' "$SRC/tier0_main.c" >> "$SRC/tier0_combined.c"

echo "== [3/4] compile tier0.ce =="
"$CC_HOST" "$REL_SRC/tier0_combined.c" "$REL_OUT/tier0.ce" || { echo "CC FAIL"; exit 2; }

echo "== [4/4] run ce_sim, expect rc=91 =="
python3 tests/ce_sim.py "$REL_OUT/tier0.ce" --dump-dir "$REL_OUT" 2>&1 | tee "$OUT/tier0.log"

RC=$(grep -o 'rc=[-0-9]*' "$OUT/tier0.log" | tail -1 | cut -d= -f2)
if [ "$RC" != "91" ]; then
    echo "TIER0 FAIL: rc=$RC (expected 91)"
    exit 1
fi
echo "RESULT.DAT:"; cat "$OUT/RESULT.DAT"; echo
echo "TIER0 PASS: rc=91"
