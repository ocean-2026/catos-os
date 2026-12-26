#!/bin/sh
# collect_ns_evidence.sh -- rebuild the Tier-0 Northstar datetime CE probe and
# dump sizes / sections / hashes / undefined symbols for the three sampled
# Northstar modules into artifacts/review/v296-clang/northstar-evidence.txt.
# Read-only wrt the CatOS source; outputs are build artifacts (gitignored) plus
# the text evidence.
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT="$ROOT/artifacts/review/v296-clang"
BUILD="$HERE/build"
EXT="$ROOT/kernel_v25/extapp"
mkdir -p "$OUT" "$BUILD"
EV="$OUT/northstar-evidence.txt"

TB=/home/user/toolchain/root/usr/bin
export LD_LIBRARY_PATH=/home/user/toolchain/root/usr/lib/x86_64-linux-gnu:/home/user/toolchain/root/usr/lib/llvm-14/lib
export PATH="$TB:$PATH"

COMMON="-ffreestanding -fno-pic -fno-stack-protector -fno-stack-check \
    -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-3dnow -mno-80387 \
    -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-omit-frame-pointer -O2"
INCS="-I$HERE/upstream -I$HERE/glib-lite -I$HERE/freestanding-stub \
    -I$ROOT/kernel_v25/include -I$EXT"

{
    echo "== toolchain =="
    clang-14 --version | head -1
    ld.lld-14 --version | head -1
    echo
    echo "== source provenance =="
    echo "local clone: /home/user/wt/cc-chrome/artifacts/review/_northstar_src/northstar"
    echo "HEAD: $(git -C /home/user/wt/cc-chrome/artifacts/review/_northstar_src/northstar log -1 --format='%H' 2>/dev/null)"
    echo "suggested upstream pin: tag 1.0.34 = a435316b (not present in grafted clone)"
    echo "meson C std: gnu2x,c2x,gnu11,c11; warning_level 2"
    echo

    echo "== [1] datetime.c (Tier-0, verbatim) =="
    clang-14 --target=i386-unknown-none-elf $COMMON -std=c99 $INCS \
        -c "$HERE/upstream/datetime.c" -o "$BUILD/ns_dt.o" 2>&1
    ls -la "$BUILD/ns_dt.o"
    echo "defined symbols:"; nm "$BUILD/ns_dt.o" | sed 's/^/  /'
    echo "undefined symbols: $(nm -u "$BUILD/ns_dt.o" | wc -l)"
    echo

    echo "== CE build: ns_dt.ce (datetime.o + driver + ce_stub) =="
    sh "$HERE/build_ns_dt.sh"
    ls -la "$BUILD/ns_dt.elf" "$BUILD/ns_dt.bin" "$EXT/bin/ns_dt.ce"
    readelf -S "$BUILD/ns_dt.elf" | awk '/\.text|\.rodata|\.data|\.bss|\.ce_api/{print "  "$2" "$7}'
    sha256sum "$EXT/bin/ns_dt.ce"

    echo
    echo "== [2] download_name.c (object only; GLib link blocked) =="
    clang-14 --target=i386-unknown-none-elf $COMMON -std=c99 $INCS \
        -c "$HERE/upstream/download_name.c" -o "$BUILD/dl_name.o" 2>&1 | \
        sed 's/^/  warn: /'
    ls -la "$BUILD/dl_name.o"
    nm -u "$BUILD/dl_name.o" | awk '{print $2}' | sed 's/@.*//' | sort -u > "$OUT/northstar-undef-dl_name.txt"
    echo "undefined symbols: $(wc -l < "$OUT/northstar-undef-dl_name.txt")"
    sed 's/^/  U /' "$OUT/northstar-undef-dl_name.txt"

    echo
    echo "== [3] media_types.c (preprocessor blocked) =="
    clang-14 --target=i386-unknown-none-elf $COMMON -std=c99 $INCS \
        -c "$HERE/upstream/media_types.c" -o "$BUILD/media_types.o" 2>&1 | \
        grep -E "fatal error|error:" | head -5 | sed 's/^/  /'
    echo "blocked internal headers: dom.h, audio/mp3.h, mse.h; plus glib string utils"
} 2>&1 | tee "$EV"
