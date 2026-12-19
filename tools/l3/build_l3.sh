#!/bin/sh
# ============================================================================
# build_l3.sh -- L3 MVP host build driver.
#
# Compiles the L3 assembler (as386) and CE01 packager (packce) on the HOST
# with gcc, assembles samples/l3hello.s into a flat binary, wraps it with the
# CE01 20-byte header and drops the result at
# kernel_v25/extapp/bin/l3hello.ce, where gen_builtin.py picks it up for the
# ISO /bin embedding.
#
# This is the M4-1/M4-2 host stage: the tools themselves are later ported to
# the cc subset so they can run inside CatOS (self-hosting, M4-3/M4-4).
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

echo "== L3: host-compile as386/packce =="
gcc -O2 -std=c99 -o "$TMP/as386"  "$HERE/as386.c"
gcc -O2 -std=c99 -o "$TMP/packce" "$HERE/packce.c"

echo "== L3: assemble l3hello.s =="
"$TMP/as386" "$HERE/samples/l3hello.s" "$TMP/l3hello.bin" \
    --base 0x2000000 --sym "$TMP/l3hello.sym"

API=$(awk '/^api_slot /{print $2; exit}' "$TMP/l3hello.sym")
if [ -z "$API" ]; then echo "ERROR: api_slot symbol missing"; exit 1; fi

echo "== L3: pack CE01 image =="
"$TMP/packce" "$TMP/l3hello.bin" "$BIN/l3hello.ce" 0 "$API"
echo "OK -> kernel_v25/extapp/bin/l3hello.ce (api_off=$API)"
