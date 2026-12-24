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
echo "OK -> kernel_v25/extapp/bin/l3hello.ce, l3multi.ce (api=$MAPI bss=$MBSS)"
