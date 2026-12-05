#!/bin/sh
# build_repro_check.sh -- determinism gate for the CatOS kernel build.
#
# T-2026-12-04-02: prove the same source tree produces byte-identical
# kernel.bin / kernel.pe across repeated builds, with no dependence on
# build history.
#
#   Phase H (hot tree):  two `sh build.sh kernel` builds back to back.
#   Phase C (cold tree): wipe build/ and src/symtab.inc (restoring the
#                        git-tracked build/ scripts + GRUB template),
#                        then two more builds.
#
# Assertions (all must hold, else exit 1):
#   H1.bin == H2.bin  (hot tree repeats)
#   C1.bin == C2.bin  (cold tree repeats)
#   C1.bin == H1.bin  (no build-history dependence)
#   same assertions for kernel.pe
#   M5: every address in src/symtab.inc resolves in the final kernel.pe
#       (multiset-aware; mismatch count must be 0)
#
# Usage:
#   sh tools/build_repro_check.sh [--out DIR]
#
# Output: <OUT>/repro-table.txt  (one row per build, per-layer sha256)
#         <OUT>/<phase>-<n>.log  (raw build logs)
set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
K="$REPO/kernel_v25"
OUT="$REPO/artifacts/nightshift/T20261204-02-determinism/repro"

while [ $# -gt 0 ]; do
    case "$1" in
        --out) shift; OUT="${1:-}" ;;
        *) echo "unknown arg: $1"; exit 2 ;;
    esac
    shift
done

mkdir -p "$OUT"
TABLE="$OUT/repro-table.txt"
: > "$TABLE"
echo "phase  build  bin_sha256  pe_sha256  sym_n  o_agg  ce_agg  so_agg" >> "$TABLE"

record() { # phase build
    phase=$1; build=$2
    bin=$(sha256sum "$K/build/kernel.bin" | awk '{print $1}')
    pe=$(sha256sum "$K/build/kernel.pe" | awk '{print $1}')
    sym_n=$(grep -c '0x[0-9a-fA-F]\{8\}u,' "$K/src/symtab.inc" 2>/dev/null || echo 0)
    o_agg=$(sha256sum "$K"/build/*.o 2>/dev/null | sort -k2 | sha256sum | awk '{print $1}')
    ce_agg=$(sha256sum "$K"/extapp/bin/*.ce "$K"/node/node.ce 2>/dev/null | sort -k2 | sha256sum | awk '{print $1}')
    so_agg=$(sha256sum "$K"/extapp/bin/*.so 2>/dev/null | sort -k2 | sha256sum | awk '{print $1}')
    echo "$phase  $build  $bin  $pe  $sym_n  $o_agg  $ce_agg  $so_agg" >> "$TABLE"
    echo "[$phase/$build] bin=$bin pe=$pe sym_n=$sym_n"
}

do_build() { # phase build
    phase=$1; build=$2
    echo "== $phase/$build: sh build.sh kernel =="
    ( cd "$K" && sh build.sh kernel ) > "$OUT/$phase-$build.log" 2>&1
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "FAIL: $phase/$build build rc=$rc (see $OUT/$phase-$build.log)"
        exit 1
    fi
    record "$phase" "$build"
}

# --- Phase H: hot tree -------------------------------------------------------
do_build H 1
do_build H 2

# --- Phase C: cold tree ------------------------------------------------------
# build/ holds git-tracked scripts + the GRUB template; wipe the object
# artifacts, then restore the tracked scripts/template from git.
rm -rf "$K/build"
git -C "$REPO" checkout -- kernel_v25/build
rm -f "$K/src/symtab.inc"
do_build C 1
do_build C 2

# --- Assertions ---------------------------------------------------------------
get() { # col phase build
    awk -v col="$1" -v p="$2" -v b="$3" '$1==p && $2==b {print $col}' "$TABLE"
}
fail=0
check() { # label a_phase a_build b_phase b_build col
    label=$1; ap=$2; ab=$3; bp=$4; bb=$5; col=$6
    av=$(get "$col" "$ap" "$ab")
    bv=$(get "$col" "$bp" "$bb")
    if [ "$av" = "$bv" ]; then
        echo "MATCH  $label ($ap/$ab == $bp/$bb, col=$col)"
    else
        echo "DIFFER $label ($ap/$ab=$av != $bp/$bb=$bv, col=$col)"
        fail=1
    fi
}

check hot-repeat-bin  H 1 H 2 3
check hot-repeat-pe   H 1 H 2 4
check cold-repeat-bin C 1 C 2 3
check cold-repeat-pe  C 1 C 2 4
check cold-vs-hot-bin C 1 H 1 3
check cold-vs-hot-pe  C 1 H 1 4

# --- Hard metric 5: embedded table addresses match the final PE --------------
echo "== symtab.inc vs kernel.pe address check =="
( cd "$K" && python3 tools/check_symtab_fixedpoint.py --inc build/kernel.pe src/symtab.inc ) \
    > "$OUT/symtab-inc-check.log" 2>&1
rc=$?
if [ "$rc" -eq 0 ]; then
    echo "MATCH  symtab-inc addresses resolve in final PE (0 mismatch)"
else
    echo "DIFFER symtab-inc check rc=$rc (see $OUT/symtab-inc-check.log)"
    fail=1
fi

echo
if [ "$fail" -eq 0 ]; then
    echo "RESULT = GREEN: all four builds agree (hot x2, cold x2, cold==hot)"
    exit 0
fi
echo "RESULT = RED: determinism check failed (see $TABLE)"
exit 1
