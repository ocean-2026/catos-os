#!/bin/sh
# run_std_tests.sh -- v298-glib cc_std / glib-lite v2 self-test runner (host only).
#
# Pipeline per case (no QEMU, no kernel build, no ISO):
#   1. Build the host cc from tests/host_shim.c + kernel_v25/extapp/cc.c.
#   2. Concatenate include/cc_std/cc_glib.c (the glib-lite definitions) with
#      the case source into one combined TU -- cc has no linker and the
#      preprocessor cannot recursively include a .c.
#   3. Compile to .ce with the host cc, then run tests/ce_sim.py; assert the
#      simulated exit code equals the `* exit: NN` value declared in the case.
#   4. Separately compile a one-include smoke program for every header under
#      include/cc_std/ to prove each header parses standalone.
#
# Usage:
#   sh tests/cc_std/run_std_tests.sh
#
# Exit: 0 when every case passes and every header parses; 1 otherwise.

set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT" || exit 2

CASES_DIR="tests/cc_std/cases"
OUT_DIR="artifacts/review/v298-glib/out"
CC_GLIB="include/cc_std/cc_glib.c"
CC_BIN="$OUT_DIR/cc_host"
SIM="tests/ce_sim.py"

mkdir -p "$OUT_DIR"

echo "== [1/3] build host cc =="
gcc -DCC_HOST \
    -I kernel_v25/extapp -I kernel_v25/include \
    tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition \
    -o "$CC_BIN" || { echo "BUILD FAIL"; exit 2; }

PASS=0
FAIL=0
FAIL_NAMES=""

echo "== [2/3] run cc_std / glib-lite cases =="
for src in "$CASES_DIR"/*.c; do
    name=$(basename "$src" .c)
    log="$OUT_DIR/$name.log"
    ce="$OUT_DIR/$name.ce"
    combined="$OUT_DIR/$name.combined.c"

    expected=$(grep -o 'exit: *[-0-9]*' "$src" | head -1 | cut -d: -f2 | tr -d ' ')
    if [ -z "$expected" ]; then expected=0; fi

    cat "$CC_GLIB" "$src" > "$combined"
    "$CC_BIN" "$combined" "$ce" > "$log" 2>&1
    if [ ! -s "$ce" ]; then
        echo "  FAIL $name: cc did not produce image"
        tail -5 "$log"
        FAIL=$((FAIL + 1)); FAIL_NAMES="$FAIL_NAMES $name(compile)"; continue
    fi

    simlog="$OUT_DIR/$name.sim.log"
    python3 "$SIM" "$ce" --dump-dir "$OUT_DIR" > "$simlog" 2>&1
    rc=$(grep -o 'rc=[-0-9]*' "$simlog" | tail -1 | cut -d= -f2)
    if [ "$rc" = "$expected" ]; then
        echo "  PASS $name (rc=$rc)"
        PASS=$((PASS + 1))
    else
        echo "  FAIL $name: rc=$rc expected=$expected"
        cat "$simlog"
        FAIL=$((FAIL + 1)); FAIL_NAMES="$FAIL_NAMES $name(rc=$rc!= $expected)"
    fi
done

echo "== [3/3] standalone header parse check =="
HDR_PASS=0
HDR_FAIL=0
for hdr in include/cc_std/*.h include/cc_std/glib/gstdio.h; do
    rel=${hdr#include/cc_std/}
    smoke="$OUT_DIR/header_$(echo "$rel" | tr '/' '_').c"
    smkce="$OUT_DIR/header_$(echo "$rel" | tr '/' '_').ce"
    if [ "$rel" = "glib/gstdio.h" ]; then
        inc='<glib/gstdio.h>'
    else
        inc="<$(basename "$hdr")>"
    fi
    { echo "#include $inc"; echo "int ce_main(int argc, char **argv) { return 0; }"; } > "$smoke"
    "$CC_BIN" "$smoke" "$smkce" > "$OUT_DIR/header_$(echo "$rel" | tr '/' '_').log" 2>&1
    if [ -s "$smkce" ]; then
        HDR_PASS=$((HDR_PASS + 1))
        echo "  PASS header $rel"
    else
        HDR_FAIL=$((HDR_FAIL + 1))
        echo "  FAIL header $rel"
        tail -5 "$OUT_DIR/header_$(echo "$rel" | tr '/' '_').log"
        FAIL_NAMES="$FAIL_NAMES $rel(header)"
    fi
done

echo "--------------------------------------"
echo "cases: PASS=$PASS FAIL=$FAIL ; headers parsed: PASS=$HDR_PASS FAIL=$HDR_FAIL"
if [ "$FAIL" -gt 0 ] || [ "$HDR_FAIL" -gt 0 ]; then
    echo "FAIL:$FAIL_NAMES"
    exit 1
fi
echo "ALL STD CASES PASS"
