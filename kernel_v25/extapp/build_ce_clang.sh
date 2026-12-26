#!/bin/sh
# build_ce_clang.sh <app.c|app.cc> [outdir] - build a CatOS CE01 image with the
# clang/ld.lld cross toolchain (route A of the v2.96 clang evaluation).
#
#   sh build_ce_clang.sh clangc.c            -> bin/clangc.ce
#   sh build_ce_clang.sh clangcpp.cc         -> bin/clangcpp.ce
#
# Pipeline mirrors build_ce.sh (gcc -> PE -> objcopy -> mkce.py) but uses an
# ELF32 intermediate: clang --target=i386-unknown-none-elf -> ld.lld -m elf_i386
# -T ce.ld -> objcopy -R .bss -O binary -> mkce.py CE01 header.
# The CE loader consumes only the flat image + header, so the ELF container is
# an intermediate; the on-image ABI is identical to the gcc-built CE apps.
#
# Toolchain resolution: CLANG/CLANGXX/LLD env vars override; otherwise PATH,
# then the local extracted toolchain under /home/user/toolchain/root.
set -e

SRC=$1
if [ -z "$SRC" ]; then echo "usage: sh build_ce_clang.sh <app.c|app.cc> [outdir]"; exit 1; fi
OUTREL=${2:-bin}

CEBASE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$CEBASE/.." && pwd)
NAME=$(basename "$SRC" .c); NAME=$(basename "$NAME" .cc)

# ---- toolchain resolution -------------------------------------------------
TB=/home/user/toolchain/root/usr/bin
if [ -z "$CLANG" ]; then
    if command -v clang-14 >/dev/null 2>&1; then CLANG=clang-14;
    elif [ -x "$TB/clang-14" ]; then CLANG="$TB/clang-14";
    else CLANG=clang; fi
fi
if [ -z "$CLANGXX" ]; then
    if command -v clang++-14 >/dev/null 2>&1; then CLANGXX=clang++-14;
    elif [ -x "$TB/clang++-14" ]; then CLANGXX="$TB/clang++-14";
    else CLANGXX=clang++; fi
fi
if [ -z "$LLD" ]; then
    if command -v ld.lld-14 >/dev/null 2>&1; then LLD=ld.lld-14;
    elif [ -x "$TB/ld.lld-14" ]; then LLD="$TB/ld.lld-14";
    else LLD=ld.lld; fi
fi
PY=$(command -v python3 || command -v python)
[ -n "$PY" ] || { echo "ERROR: no python"; exit 1; }

mkdir -p "$CEBASE/build" "$CEBASE/$OUTREL"
cd "$CEBASE"

case "$SRC" in
    *.cc|*.cxx|*.cpp) CXX=1;;
    *) CXX=0;;
esac

COMMON="-ffreestanding -fno-pic -fno-stack-protector -fno-stack-check \
    -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-3dnow -mno-80387 \
    -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-omit-frame-pointer -O2"

if [ "$CXX" = "1" ]; then
    CC_BIN="$CLANGXX"
    STD="-std=c++17 -fno-exceptions -fno-rtti"
else
    CC_BIN="$CLANG"
    STD="-std=c99"
fi

echo "== [clang] building $NAME.ce ($([ "$CXX" = 1 ] && echo C++ || echo C)) =="
echo "  cc=$CC_BIN lld=$LLD"

# 1) compile app + freestanding runtime stub (same stub as gcc flow)
T0=$($PY -c 'import time;print(time.time())')
$CC_BIN --target=i386-unknown-none-elf $COMMON $STD \
    -I"$ROOT/include" -I"$CEBASE" -c "$SRC" -o "build/$NAME.o"
$CLANG --target=i386-unknown-none-elf $COMMON -std=c99 \
    -I"$ROOT/include" -I"$CEBASE" -c ce_stub.c -o "build/ce_stub.o"
T1=$($PY -c 'import time;print(time.time())')
echo "  compile+stub: $($PY -c "print('%.3f' % ($T1-$T0))")s"

for o in "$NAME" ce_stub; do
    [ -s "build/$o.o" ] || { echo "ERROR: build/$o.o empty"; exit 1; }
    objcopy --remove-section=.comment --remove-section=.note.GNU-stack \
        "build/$o.o" "build/$o.o" 2>/dev/null || true
done

# 2) ELF32 link at the CE load base (ce.ld: 0x2000000, ce_main at offset 0)
$LLD -m elf_i386 -T ce.ld -e ce_main \
    "build/$NAME.o" "build/ce_stub.o" -o "build/$NAME.elf"

# 3) entry-point / api-slot checks (same contract as build_ce.sh)
MAIN=$(nm "build/$NAME.elf" | awk '/[TD] ce_main$/{print $1; exit}')
if [ -z "$MAIN" ] || { [ "$MAIN" != "02000000" ] && [ "$MAIN" != "2000000" ]; }; then
    echo "ERROR: ce_main not at image offset 0 (found '$MAIN')"; exit 1
fi
API=$(nm "build/$NAME.elf" | awk '/[DR] _*__ce_api$/{print $1; exit}')
if [ -z "$API" ]; then echo "ERROR: no __ce_api symbol"; exit 1; fi

# 4) bss size from ELF sections (loader zeroes bss_size bytes after image)
BSS=$(readelf -S "build/$NAME.elf" | awk '/\.bss/{print strtonum("0x" $7); exit}')
[ -z "$BSS" ] && BSS=0
API_HEX=$($PY -c "print('%x' % (int('$API',16) - 0x2000000))")

# 5) strip .bss, flatten to raw image, wrap CE01 header
objcopy -R .bss "build/$NAME.elf" "build/$NAME.nobss.elf"
objcopy -O binary "build/$NAME.nobss.elf" "build/$NAME.bin"
$PY "$CEBASE/build/mkce.py" "build/$NAME.bin" "$OUTREL/$NAME.ce" "$BSS" "$API_HEX"

IMG=$(stat -c%s "build/$NAME.bin")
CE=$(stat -c%s "$OUTREL/$NAME.ce")
echo "OK -> $OUTREL/$NAME.ce (image=$IMG bss=$BSS api_off=$API_HEX ce_bytes=$CE)"
