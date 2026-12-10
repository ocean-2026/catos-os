#!/bin/sh
# B5 root-cause repro (host only: no QEMU, no ISO, no push).
#
# What it pins:
#   P1  host cc (gcc + tests/host_shim.c) parses enum-body + typedef -> rc=0
#   P2  CC2 (libcc .ce) parses the same file                    -> rc=0
#   P3  CC2 self-compiles cc.c and reproduces itself byte-for-byte
#   N1  (optional, OLD_CC2=<pre-fix cc2.ce>) a broken CC2 must FAIL,
#       proving this harness can actually detect a broken compiler
#
# Exit: 0 = all pins PASS; 1 = red; 2 = NOT RUN (no CC2 artifact).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
CC_SRC="$ROOT/kernel_v25/extapp/cc.c"
SHIM="$ROOT/tests/host_shim.c"
CASE="$HERE/case-enum-typedef.c"
TMP=$(mktemp -d)
CC2=${CC2:-}
OLD_CC2=${OLD_CC2:-}
red=0
say() { echo "[repro] $*"; }

gcc -DCC_HOST -I "$ROOT/kernel_v25/extapp" -I "$ROOT/kernel_v25/include" \
    "$SHIM" "$CC_SRC" -Wl,--allow-multiple-definition -o "$TMP/cc_host" \
    >"$TMP/build.log" 2>&1 || { say "RED: host cc build failed"; tail -5 "$TMP/build.log"; exit 1; }
say "host cc built ($(stat -c%s "$TMP/cc_host") B)"

if "$TMP/cc_host" "$CASE" "$TMP/p1.ce" >"$TMP/p1.log" 2>&1 && [ -s "$TMP/p1.ce" ]; then
    say "P1 PASS: host cc parses enum-body + typedef"
else
    say "P1 RED:"; grep -m1 '^cc:' "$TMP/p1.log"; red=1
fi

if [ -z "$CC2" ]; then
    CC2=$(ls -t "$ROOT"/artifacts/cc-bootstrap/*/logs/out/fixed/cc2.ce 2>/dev/null | head -1)
fi
if [ -z "$CC2" ] || [ ! -f "$CC2" ]; then
    say "NOT RUN: no CC2 artifact (set CC2=<cc2.ce>); this is NOT a pass"
    exit 2
fi
say "CC2 = $CC2 ($(stat -c%s "$CC2") B, md5 $(md5sum "$CC2" | cut -c1-12))"

if [ ! -x "$ROOT/tests/ce_native32" ]; then
    sh "$ROOT/tests/build_ce_native32.sh" >"$TMP/runner.log" 2>&1 || {
        say "NOT RUN: native runner build failed"; exit 2; }
fi

cp "$CASE" "$TMP/CASE.C"; cp "$CC_SRC" "$TMP/CC.C"
if "$ROOT/tests/ce_native32" --root "$TMP" "$CC2" /CASE.C /P2.CE >"$TMP/p2.log" 2>&1 \
   && [ -s "$TMP/P2.CE" ]; then
    say "P2 PASS: CC2 parses enum-body + typedef"
else
    say "P2 RED:"; grep -m1 '^cc:' "$TMP/p2.log"; red=1
fi

if "$ROOT/tests/ce_native32" --root "$TMP" "$CC2" /CC.C /P3.CE >"$TMP/p3.log" 2>&1 \
   && [ -s "$TMP/P3.CE" ]; then
    a=$(md5sum "$TMP/P3.CE" | cut -d' ' -f1)
    b=$(md5sum "$CC2"     | cut -d' ' -f1)
    if [ "$a" = "$b" ]; then
        say "P3 PASS: CC2 self-compiles cc.c, image md5 == CC2 ($a)"
    else
        say "P3 RED: fixed point broken ($a != $b)"; red=1
    fi
else
    say "P3 RED:"; grep -m1 '^cc:' "$TMP/p3.log"; red=1
fi

if [ -n "$OLD_CC2" ] && [ -f "$OLD_CC2" ]; then
    if "$ROOT/tests/ce_native32" --root "$TMP" "$OLD_CC2" /CASE.C /N1.CE >"$TMP/n1.log" 2>&1; then
        say "N1 RED: pre-fix CC2 unexpectedly passed (control is blind)"; red=1
    else
        say "N1 PASS: pre-fix CC2 fails as expected ($(grep -m1 'tokens' "$TMP/n1.log" | tr -d ' ')) -- harness can see a broken compiler"
    fi
fi

[ "$red" = 0 ] && { say "RESULT = GREEN (P1/P2/P3)"; exit 0; }
say "RESULT = RED"; exit 1
