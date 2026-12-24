#!/bin/sh
# build_links.sh - reproducibly build the CatOS-probe Links 2.30 static i386
# ELF and stage it to kernel_v25/extapp/bin/links.elf.
#
# Prereq on the build host (Ubuntu 22.04 / gcc 11):
#   sudo apt-get update && sudo apt-get install -y gcc-multilib libc6-dev-i386
# (musl-tools on this host ships x86_64-only crt, so -m32 static uses glibc;
#  see GAP.md "toolchain" note.)
#
# Upstream tarball is fetched/verified by fetch.sh; this script trims the
# embedded 33-language UI tables to English (trim_intl.py) so the static ELF
# fits CatOS' ~2 MiB kernel ELF file cap, then configures a text-only, no-SSL,
# no-compression, no-graphics build.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC="$ROOT/third_party/links/links-2.30"
OUT="$ROOT/kernel_v25/extapp/bin/links.elf"

sh "$ROOT/tools/links/fetch.sh"

if [ ! -d "$SRC" ]; then
    echo "build_links: source missing after fetch" >&2; exit 1
fi

cd "$SRC"

# English-only translation tables (idempotent).
python3 "$ROOT/tools/links/trim_intl.py" .

# Fresh configure each time; text mode only, strip every optional backend.
if [ ! -f Makefile ] || [ "$ROOT/tools/links/build_links.sh" -nt Makefile ]; then
    make distclean 2>/dev/null || true
    CC="gcc -m32" CFLAGS="-Os -fno-stack-protector -static" LDFLAGS="-static" \
    ./configure --host=i686-linux \
        --without-ssl --without-zlib --without-bzip2 \
        --without-x --without-fb --without-directfb --without-svgalib \
        --without-pmshell --without-windows --without-atheos --without-haiku \
        --without-grx --without-gpm \
        --without-libjpeg --without-libtiff --without-librsvg
fi

make -j2

strip -s links
cp links "$OUT"

echo "build_links: staged $OUT"
sha256sum "$OUT"
stat -c '%s bytes' "$OUT"
file "$OUT"
