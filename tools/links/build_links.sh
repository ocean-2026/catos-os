#!/bin/sh
# build_links.sh - reproducibly build the CatOS-probe Links 2.30 static i386
# ELF and stage it to kernel_v25/extapp/bin/.
#
# LINKS_MODE=glibc (default): host glibc -m32 static link -> links.elf.
#   This build carries R_386_IRELATIVE IFUNC relocs (23 in .rel.plt) that the
#   baseline CatOS loader does not resolve (see GAP.md P0); kept only as the
#   baseline ABI reference.
#
# LINKS_MODE=musl: self-built musl i386 static link (see build_musl.sh) ->
#   links-musl.elf.  The musl binary has no IRELATIVE/RELATIVE relocations and
#   no PT_TLS, so it clears the loader IFUNC blocker; ~0.8 MiB stripped.
#   NOTE: this is a non-PIE ET_EXEC; the baseline/l3 loader rebases it into the
#   ext arena but does not adjust baked absolute 0x08048xxx addresses, so it
#   faults before main (see GAP.md "ET_EXEC rebase" gap).
#
# LINKS_MODE=musl-pie: self-built musl i386 PIE link -> links-musl-pie.elf.
#   ET_DYN with R_386_RELATIVE slots (loader-rebase compatible), but the current
#   loader caps the reloc table at 128 entries; this binary has ~16k RELATIVE
#   slots and is rejected with spawn fail=-5 (see GAP.md "reloc cap" gap).
#
# Host prereq (Ubuntu 22.04 / gcc 11):
#   sudo apt-get update && sudo apt-get install -y gcc-multilib libc6-dev-i386
#
# The embedded 33-language UI tables are trimmed to English (trim_intl.py) so the
# static ELF fits CatOS' ~2 MiB kernel ELF file cap.  Configure is text-only,
# no SSL, no compression, no graphics.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC="$ROOT/third_party/links/links-2.30"
MODE="${LINKS_MODE:-glibc}"

sh "$ROOT/tools/links/fetch.sh"

if [ ! -d "$SRC" ]; then
    echo "build_links: source missing after fetch" >&2; exit 1
fi

cd "$SRC"

# English-only translation tables (idempotent).
python3 "$ROOT/tools/links/trim_intl.py" .

case "$MODE" in
    glibc)
        CC="gcc -m32"
        HOST="i686-linux"
        CFLAGS="-Os -fno-stack-protector -static"
        LDFLAGS="-static"
        OUT="$ROOT/kernel_v25/extapp/bin/links.elf"
        ;;
    musl)
        if [ ! -f "$ROOT/third_party/musl-i386/lib/libc.a" ]; then
            echo "build_links: musl toolchain missing; run tools/links/build_musl.sh" >&2
            exit 1
        fi
        CC="$ROOT/tools/links/musl-i386-gcc"
        HOST="i386-linux-musl"
        CFLAGS="-Os -fno-stack-protector"
        LDFLAGS="-static"
        OUT="$ROOT/kernel_v25/extapp/bin/links-musl.elf"
        ;;
    musl-pie)
        if [ ! -f "$ROOT/third_party/musl-i386/lib/libc.a" ]; then
            echo "build_links: musl toolchain missing; run tools/links/build_musl.sh" >&2
            exit 1
        fi
        CC="$ROOT/tools/links/musl-i386-pie-gcc"
        HOST="i386-linux-musl"
        CFLAGS="-Os -fPIE -fno-stack-protector"
        LDFLAGS="-pie"
        OUT="$ROOT/kernel_v25/extapp/bin/links-musl-pie.elf"
        ;;
    *)
        echo "build_links: unknown LINKS_MODE=$MODE (glibc|musl|musl-pie)" >&2; exit 1
        ;;
esac

# Fresh configure each time; text mode only, strip every optional backend.
make distclean 2>/dev/null || true
CC="$CC" CFLAGS="$CFLAGS" LDFLAGS="$LDFLAGS" \
    ./configure --host="$HOST" \
        --without-ssl --without-zlib --without-bzip2 \
        --without-x --without-fb --without-directfb --without-svgalib \
        --without-pmshell --without-windows --without-atheos --without-haiku \
        --without-grx --without-gpm \
        --without-libjpeg --without-libtiff --without-librsvg

make -j1

strip -s links
cp links "$OUT"

echo "build_links [$MODE]: staged $OUT"
sha256sum "$OUT"
stat -c '%s bytes' "$OUT"
file "$OUT"
