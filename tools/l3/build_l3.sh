#!/bin/sh
# ============================================================================
# build_l3.sh -- L3 MVP host build driver.
#
# Compiles the L3 toolchain on the HOST with gcc:
#   * as386  -- i386 flat-image assembler
#   * packce -- CE01 20-byte header packager
#   * ldce   -- M4-3 multi-module flat-image linker
#
# Then produces two guest probes in kernel_v25/extapp/bin/, where
# gen_builtin.py picks them up for the ISO /bin embedding:
#   * l3hello.ce  -- single-module image (M4-1/M4-2)
#   * l3multi.ce  -- two-module linked image (M4-3)
#
# This is the host stage; the tools are later ported to the cc subset so they
# can run inside CatOS (self-hosting, M4-4).
#
# Usage: sh tools/l3/build_l3.sh
# ============================================================================
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
BIN="$ROOT/kernel_v25/extapp/bin"
mkdir -p "$BIN"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

echo "== L3: host-compile as386/packce/ldce =="
gcc -O2 -std=c99 -o "$TMP/as386"  "$HERE/as386.c"
gcc -O2 -std=c99 -o "$TMP/packce" "$HERE/packce.c"
gcc -O2 -std=c99 -o "$TMP/ldce"   "$HERE/ldce.c"

# ---- single-module probe (M4-1/M4-2) ------------------------------------
echo "== L3: assemble l3hello.s =="
"$TMP/as386" "$HERE/samples/l3hello.s" "$TMP/l3hello.bin" \
    --base 0x2000000 --sym "$TMP/l3hello.sym"

API=$(awk '/^api_slot /{print $2; exit}' "$TMP/l3hello.sym")
if [ -z "$API" ]; then echo "ERROR: api_slot symbol missing"; exit 1; fi

echo "== L3: pack CE01 image (l3hello.ce) =="
"$TMP/packce" "$TMP/l3hello.bin" "$BIN/l3hello.ce" 0 "$API"

# ---- multi-module probe (M4-3) -------------------------------------------
echo "== L3: assemble multi-module objects =="
"$TMP/as386" "$HERE/samples/hello_main.s" --obj "$TMP/main.o32"
"$TMP/as386" "$HERE/samples/hello_lib.s"  --obj "$TMP/lib.o32"

echo "== L3: link modules =="
"$TMP/ldce" "$TMP/linked.bin" --base 0x2000000 \
    --map "$TMP/linked.map" --bss "$TMP/linked.bss" \
    "$TMP/main.o32" "$TMP/lib.o32"

MAPI=$(awk '/^api_slot /{print $2; exit}' "$TMP/linked.map")
if [ -z "$MAPI" ]; then echo "ERROR: linked api_slot symbol missing"; exit 1; fi
MBSS=$(cat "$TMP/linked.bss")

echo "== L3: pack CE01 image (l3multi.ce) =="
"$TMP/packce" "$TMP/linked.bin" "$BIN/l3multi.ce" "$MBSS" "$MAPI"

# M4-4 guest link probe: keep the host-produced .o32 objects alongside the
# builtin CE images so gen_builtin can embed them under /bin for the in-guest
# cc-built linker (l3ldce.ce) to consume.
cp "$TMP/main.o32" "$BIN/l3main.o32"
cp "$TMP/lib.o32"  "$BIN/l3lib.o32"

# ---- M4-4 cc self-host tool images (host cc compiles the subset sources) --
# cc_host is the bootstrap compiler built from cc.c against the host shim; it
# emits the i386 CE01 .ce images that later run inside CatOS.  If the host cc
# build fails, skip the self-host images (host gcc chain above still works).
echo "== L3: host cc compile subset as/packce/ldce -> l3as/l3packce/l3ldce.ce =="
SHIM="$ROOT/tests/host_shim.c"
CCSRC="$ROOT/kernel_v25/extapp/cc.c"
if [ -f "$SHIM" ] && [ -f "$CCSRC" ]; then
    if gcc -DCC_HOST -I "$ROOT/kernel_v25/extapp" -I "$ROOT/kernel_v25/include" \
        "$SHIM" "$CCSRC" -Wl,--allow-multiple-definition -o "$TMP/cc_host"; then
        "$TMP/cc_host" "$HERE/cc/as.c"     "$BIN/l3as.ce"
        "$TMP/cc_host" "$HERE/cc/packce.c" "$BIN/l3packce.ce"
        "$TMP/cc_host" "$HERE/cc/ldce.c"   "$BIN/l3ldce.ce"
        echo "OK -> l3as.ce, l3packce.ce, l3ldce.ce"
    else
        echo "WARNING: host cc_host build failed; l3as.ce/l3packce.ce/l3ldce.ce skipped" >&2
    fi
else
    echo "WARNING: cc.c/host_shim.c missing; self-host images skipped" >&2
fi

echo "OK -> kernel_v25/extapp/bin/l3hello.ce, l3multi.ce (api=$MAPI bss=$MBSS)"
