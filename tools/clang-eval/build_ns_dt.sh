#!/bin/sh
# build_ns_dt.sh -- Tier-0 Northstar datetime.c acceptance build for the
# clang evaluation line (route A: clang-14 + ld.lld, i386 freestanding CE).
#
# Pipeline (mirrors kernel_v25/extapp/build_ce_clang.sh):
#   upstream/datetime.c  (verbatim Northstar source, ignored upstream copy)
#   ns_dt_driver.c       (CE entry driver calling the real ns_dt_* entry points)
#   ce_stub.c            (freestanding runtime stub, shared with gcc flow)
#     -> clang --target=i386-unknown-none-elf -> ld.lld -m elf_i386 -T ce.ld
#     -> objcopy flat binary -> mkce.py CE01 header.
#
# The glib-lite / freestanding-stub include dirs are minimal type/prototype
# shims; they do NOT implement any GLib or libc runtime. See
# artifacts/review/v296-clang/clang-report.md for the stub inventory.
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
EXT=$ROOT/kernel_v25/extapp
BUILD=$HERE/build
OUT=$EXT/bin/ns_dt.ce

TB=/home/user/toolchain/root/usr/bin
if [ -z "$CLANG" ]; then
    if command -v clang-14 >/dev/null 2>&1; then CLANG=clang-14;
    elif [ -x "$TB/clang-14" ]; then CLANG="$TB/clang-14";
    else CLANG=clang; fi
fi
if [ -z "$LLD" ]; then
    if command -v ld.lld-14 >/dev/null 2>&1; then LLD=ld.lld-14;
    elif [ -x "$TB/ld.lld-14" ]; then LLD="$TB/ld.lld-14";
    else LLD=ld.lld; fi
fi
PY=$(command -v python3 || command -v python)
[ -n "$PY" ] || { echo "ERROR: no python"; exit 1; }

COMMON="-ffreestanding -fno-pic -fno-stack-protector -fno-stack-check \
    -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-3dnow -mno-80387 \
    -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-omit-frame-pointer -O2"
INCS="-I$HERE/upstream -I$HERE/glib-lite -I$HERE/freestanding-stub \
    -I$ROOT/kernel_v25/include -I$EXT"

mkdir -p "$BUILD"
echo "== [clang] building ns_dt.ce"
echo "  cc=$CLANG lld=$LLD"

$CLANG --target=i386-unknown-none-elf $COMMON -std=c99 $INCS \
    -c "$HERE/upstream/datetime.c"      -o "$BUILD/ns_dt.o"
$CLANG --target=i386-unknown-none-elf $COMMON -std=c99 $INCS \
    -c "$EXT/ns_dt_driver.c"            -o "$BUILD/ns_dt_driver.o"
$CLANG --target=i386-unknown-none-elf $COMMON -std=c99 \
    -I$ROOT/kernel_v25/include -I$EXT \
    -c "$EXT/ce_stub.c"                 -o "$BUILD/ce_stub.o"

for o in ns_dt ns_dt_driver ce_stub; do
    [ -s "$BUILD/$o.o" ] || { echo "ERROR: $BUILD/$o.o empty"; exit 1; }
done

$LLD -m elf_i386 -T "$EXT/ce.ld" -e ce_main \
    "$BUILD/ns_dt.o" "$BUILD/ns_dt_driver.o" "$BUILD/ce_stub.o" \
    -o "$BUILD/ns_dt.elf"

MAIN=$(nm "$BUILD/ns_dt.elf" | awk '/[TD] ce_main$/{print $1; exit}')
if [ -z "$MAIN" ] || { [ "$MAIN" != "02000000" ] && [ "$MAIN" != "2000000" ]; }; then
    echo "ERROR: ce_main not at image offset 0 (found '$MAIN')"; exit 1
fi
API=$(nm "$BUILD/ns_dt.elf" | awk '/[DR] _*__ce_api$/{print $1; exit}')
[ -n "$API" ] || { echo "ERROR: no __ce_api symbol"; exit 1; }
BSS=$(readelf -S "$BUILD/ns_dt.elf" | awk '/\.bss/{print strtonum("0x" $7); exit}')
[ -z "$BSS" ] && BSS=0
API_HEX=$($PY -c "print('%x' % (int('$API',16) - 0x2000000))")

objcopy -R .bss "$BUILD/ns_dt.elf" "$BUILD/ns_dt.nobss.elf"
objcopy -O binary "$BUILD/ns_dt.nobss.elf" "$BUILD/ns_dt.bin"
$PY "$EXT/build/mkce.py" "$BUILD/ns_dt.bin" "$OUT" "$BSS" "$API_HEX"

IMG=$(stat -c%s "$BUILD/ns_dt.bin")
CE=$(stat -c%s "$OUT")
echo "OK -> $OUT (image=$IMG bss=$BSS api_off=$API_HEX ce_bytes=$CE)"
