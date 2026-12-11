#!/bin/sh
# B5 host-side repro/pins (no QEMU, no ISO, no push).
#   P1  host cc parses enum-body + typedef                     -> rc=0
#   P2  CC2 parses the same file                               -> rc=0
#   P3  CC2 self-compiles cc.c, image md5 == CC2               (fixed point)
#   P4  diagnostic names the FAILING token, not the next one   (T-2026-12-11 diagnostic fix)
#   P5  init-list class: scalar brace + nested 2-D rows          (040/041)
#   P6  multi-array: 2-D param row stride + 3-D layout, RUN and
#       value-checked via ce_native32 --exitval (047/048, no QEMU)
#   P7  union: sizeof/offset layout probe + local/global union, value-checked
#   P9  typedef fptr in a local slot, direct call `fp(1,2)` -> 3
#   N1  (optional) OLD_CC2 must fail -> the harness can see a broken compiler
# Exit: 0 GREEN, 1 RED, 2 NOT RUN (no CC2 artifact; never a pass).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
CC_SRC="$ROOT/kernel_v25/extapp/cc.c"
SHIM="$ROOT/tests/host_shim.c"
TMP=$(mktemp -d)
CC2=${CC2:-}
OLD_CC2=${OLD_CC2:-}
red=0
say() { echo "[repro] $*"; }

gcc -DCC_HOST -I "$ROOT/kernel_v25/extapp" -I "$ROOT/kernel_v25/include" \
    "$SHIM" "$CC_SRC" -Wl,--allow-multiple-definition -o "$TMP/cc_host" \
    >"$TMP/build.log" 2>&1 || { say "RED: host cc build failed"; tail -5 "$TMP/build.log"; exit 1; }

if "$TMP/cc_host" "$HERE/case-enum-typedef.c" "$TMP/p1.ce" >"$TMP/p1.log" 2>&1 && [ -s "$TMP/p1.ce" ]; then
    say "P1 PASS: host cc parses enum-body + typedef"
else
    say "P1 RED:"; grep -m1 '^cc:' "$TMP/p1.log"; red=1
fi

# P5: init-list class (040/041) -- scalar brace init and nested 2-D rows
p5=0
for c in case-init-scalar case-init-nested; do
    if "$TMP/cc_host" "$HERE/$c.c" "$TMP/$c.ce" >"$TMP/$c.log" 2>&1 && [ -s "$TMP/$c.ce" ]; then
        p5=$((p5+1))
    else
        say "P5 RED ($c): $(grep -m1 '^cc:' "$TMP/$c.log")"; red=1
    fi
done
[ "$p5" = 2 ] && say "P5 PASS: init-list 2/2 compile (scalar brace + nested 2-D rows)"

# P6: multi-array class -- compile BOTH shapes and read the value back.
# 2-D parameter decay (047) and 3-D layout (048) are semantic bugs that a
# compile-only PASS would hide; both probes return 42 when correct.
if [ ! -x "$ROOT/tests/ce_native32" ]; then
    sh "$ROOT/tests/build_ce_native32.sh" >"$TMP/runner.log" 2>&1 || { say "NOT RUN: runner build failed"; exit 2; }
fi
p6=0
for c in case-multiarray-2d-param case-multiarray-3d; do
    if "$TMP/cc_host" "$HERE/$c.c" "$TMP/$c.ce" >"$TMP/$c.log" 2>&1 && [ -s "$TMP/$c.ce" ]; then
        "$ROOT/tests/ce_native32" --root "$TMP" --exitval "$TMP/$c.ce"
        rc=$?
        if [ "$rc" = 42 ]; then p6=$((p6+1))
        else say "P6 RED ($c): runtime returned $rc, expected 42"; red=1; fi
    else
        say "P6 RED ($c): $(grep -m1 '^cc:' "$TMP/$c.log")"; red=1
    fi
done
[ "$p6" = 2 ] && say "P6 PASS: multi-array 2/2 compile + runtime 42 (2-D param stride, 3-D layout)"

# P7: union class -- compile AND read the layout back.  A compile-only PASS
# would not notice members at the wrong offset or a size of "sum of members".
# case-union-layout checks sizeof(union u)==4, sizeof(union big)==16, both
# members at offset 0 and char/int aliasing; it returns 42 when correct.
p7=0
if "$TMP/cc_host" "$HERE/case-union-layout.c" "$TMP/u.ce" >"$TMP/u.log" 2>&1 && [ -s "$TMP/u.ce" ]; then
    "$ROOT/tests/ce_native32" --root "$TMP" --exitval "$TMP/u.ce"
    rc=$?
    if [ "$rc" = 42 ]; then p7=$((p7+1))
    else say "P7 RED (layout): runtime returned $rc, expected 42"; red=1; fi
else
    say "P7 RED (layout): $(grep -m1 '^cc:' "$TMP/u.log")"; red=1
fi
for c in case-union-var case-union-global; do
    if "$TMP/cc_host" "$HERE/$c.c" "$TMP/$c.ce" >"$TMP/$c.log" 2>&1 && [ -s "$TMP/$c.ce" ]; then
        "$ROOT/tests/ce_native32" --root "$TMP" --exitval "$TMP/$c.ce"
        rc=$?
        if [ "$rc" = 1 ]; then p7=$((p7+1))
        else say "P7 RED ($c): runtime returned $rc, expected 1"; red=1; fi
    else
        say "P7 RED ($c): $(grep -m1 '^cc:' "$TMP/$c.log")"; red=1
    fi
done
[ "$p7" = 3 ] && say "P7 PASS: union 3/3 compile + runtime (sizeof/offset, local, global)"

# P8: function-pointer dereference call `(*fp)(args)`: assign the function
# address, then call through the parenthesized dereference; must return 3.
if "$TMP/cc_host" "$HERE/case-fptr-deref-call.c" "$TMP/p8.ce" >"$TMP/p8.log" 2>&1 && [ -s "$TMP/p8.ce" ]; then
    "$ROOT/tests/ce_native32" --root "$TMP" --exitval "$TMP/p8.ce"
    rc=$?
    if [ "$rc" = 3 ]; then say "P8 PASS: (*fp)(1,2) indirect call returns 3"
    else say "P8 RED (deref-call): runtime returned $rc, expected 3"; red=1; fi
else
    say "P8 RED (deref-call): $(grep -m1 '^cc:' "$TMP/p8.log")"; red=1
fi

# P9: typedef'd fptr held in a local slot, called through the variable
# directly (`fp(1,2)`): the SY_LVAR pointer path must emit `call eax`.
# Must return 3, same arithmetic as P8.
if "$TMP/cc_host" "$HERE/case-fptr-lvar-call.c" "$TMP/p9.ce" >"$TMP/p9.log" 2>&1 && [ -s "$TMP/p9.ce" ]; then
    "$ROOT/tests/ce_native32" --root "$TMP" --exitval "$TMP/p9.ce"
    rc=$?
    if [ "$rc" = 3 ]; then say "P9 PASS: fptr local-slot indirect call returns 3"
    else say "P9 RED (lvar-call): runtime returned $rc, expected 3"; red=1; fi
else
    say "P9 RED (lvar-call): $(grep -m1 '^cc:' "$TMP/p9.log")"; red=1
fi

# P4: the bracketed token must be the offender (SRC_MAX), never the next token ('y')
if "$TMP/cc_host" "$HERE/case-bad-token.c" "$TMP/p4.ce" >"$TMP/p4.log" 2>&1; then
    say "P4 RED: bad-token case unexpectedly compiled"; red=1
elif grep -q "id 'SRC_MAX'" "$TMP/p4.log" && ! grep -q "id 'y'" "$TMP/p4.log"; then
    say "P4 PASS: diagnostic names the failing token ($(grep -m1 '^cc:' "$TMP/p4.log"))"
else
    say "P4 RED: wrong token named -- $(grep -m1 '^cc:' "$TMP/p4.log")"; red=1
fi

if [ -z "$CC2" ]; then
    CC2=$(ls -t "$ROOT"/artifacts/cc-bootstrap/*/logs/out/fixed/cc2.ce 2>/dev/null | head -1)
fi
if [ -z "$CC2" ] || [ ! -f "$CC2" ]; then
    say "NOT RUN: no CC2 artifact (set CC2=<cc2.ce>); this is NOT a pass"
    exit 2
fi
say "CC2 = $CC2 ($(stat -c%s "$CC2") B, md5 $(md5sum "$CC2" | cut -c1-12))"

cp "$HERE/case-enum-typedef.c" "$TMP/CASE.C"; cp "$CC_SRC" "$TMP/CC.C"
if "$ROOT/tests/ce_native32" --root "$TMP" "$CC2" /CASE.C /P2.CE >"$TMP/p2.log" 2>&1 && [ -s "$TMP/P2.CE" ]; then
    say "P2 PASS: CC2 parses enum-body + typedef"
else
    say "P2 RED:"; grep -m1 '^cc:' "$TMP/p2.log"; red=1
fi

if "$ROOT/tests/ce_native32" --root "$TMP" "$CC2" /CC.C /P3.CE >"$TMP/p3.log" 2>&1 && [ -s "$TMP/P3.CE" ]; then
    a=$(md5sum "$TMP/P3.CE" | cut -d' ' -f1); b=$(md5sum "$CC2" | cut -d' ' -f1)
    if [ "$a" = "$b" ]; then say "P3 PASS: CC2 reproduces itself byte-for-byte ($a)"
    else say "P3 RED: not a fixed point ($a != $b)"; red=1; fi
else
    say "P3 RED:"; grep -m1 '^cc:' "$TMP/p3.log"; red=1
fi

if [ -n "$OLD_CC2" ] && [ -f "$OLD_CC2" ]; then
    if "$ROOT/tests/ce_native32" --root "$TMP" "$OLD_CC2" /CASE.C /N1.CE >"$TMP/n1.log" 2>&1; then
        say "N1 RED: pre-fix CC2 unexpectedly passed (control is blind)"; red=1
    else
        say "N1 PASS: pre-fix CC2 fails as expected -- harness can see a broken compiler"
    fi
fi

[ "$red" = 0 ] && { say "RESULT = GREEN (P1/P2/P3/P4/P5/P6/P7/P8/P9)"; exit 0; }
say "RESULT = RED"; exit 1
