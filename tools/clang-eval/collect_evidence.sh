#!/bin/sh
# collect_evidence.sh -- rebuild the route-A CE probes + QuickJS host object and
# dump sizes / sections / hashes / undefined symbols into
# artifacts/review/v296-clang/build-evidence.txt. Read-only wrt the CatOS
# source; outputs are build artifacts (gitignored) plus the text evidence.
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT="$ROOT/artifacts/review/v296-clang"
mkdir -p "$OUT"
EV="$OUT/build-evidence.txt"

TB=/home/user/toolchain/root/usr/bin
export LD_LIBRARY_PATH=/home/user/toolchain/root/usr/lib/x86_64-linux-gnu:/home/user/toolchain/root/usr/lib/llvm-14/lib
export PATH="$TB:$PATH"

{
    echo "== toolchain =="
    clang-14 --version | head -1
    ld.lld-14 --version | head -1
    gcc --version | head -1
    echo
    echo "== route A: clang CE probes =="
    cd "$ROOT/kernel_v25/extapp"
    sh build_ce_clang.sh clangc.c
    sh build_ce_clang.sh clangcpp.cc
    echo
    for f in clangc clangcpp; do
        echo "--- $f ---"
        ls -la "build/$f.o" "build/$f.elf" "bin/$f.ce"
        sha256sum "bin/$f.ce"
        readelf -S "build/$f.elf" | awk '/\.text|\.rodata|\.data|\.bss|\.ce_api/{print "  "$2" "$7}'
    done
    echo
    echo "== baseline: gcc hello.ce =="
    sh build_ce.sh hello.c >/dev/null 2>&1 || true
    ls -la "build/hello.o" "build/hello.exe" "bin/hello.ce" 2>/dev/null || true
    sha256sum "bin/hello.ce" 2>/dev/null || true
    echo
    echo "== QuickJS real C module (host x86-64 object) =="
    QJS="$ROOT/tools/clang-eval/upstream/quickjs"
    V=$(cat "$QJS/VERSION")
    clang-14 -O2 -std=gnu99 -D_GNU_SOURCE -DCONFIG_VERSION="\"$V\"" -pthread \
        -c "$QJS/quickjs.c" -o "$OUT/quickjs-host.o"
    ls -la "$OUT/quickjs-host.o"
    echo "undefined symbols: $(nm -u "$OUT/quickjs-host.o" | wc -l)"
    nm -u "$OUT/quickjs-host.o" | awk '{print $2}' | sed 's/@.*//' | sort -u > "$OUT/quickjs-undef.txt"
    echo "undefined unique: $(wc -l < "$OUT/quickjs-undef.txt")"
    echo
    echo "== QuickJS i386 freestanding attempt (expected blocker) =="
    clang-14 --target=i386-unknown-none-elf -ffreestanding -O2 -std=gnu99 \
        -D_GNU_SOURCE -DCONFIG_VERSION="\"$V\"" -c "$QJS/quickjs.c" -o /tmp/qjs-i386.o 2>&1 | \
        grep -E "fatal error|error:" | head -5 || true
} 2>&1 | tee "$EV"
