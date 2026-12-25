#!/bin/sh
# build_musl.sh - build and install a static i386 musl toolchain into
# third_party/musl-i386 (headers, libc.a, crt1/crti/crtn), used by the
# LINKS_MODE=musl build of tools/links/build_links.sh.
#
# Host prereq (Ubuntu 22.04 / gcc 11):
#   sudo apt-get update && sudo apt-get install -y gcc-multilib libc6-dev-i386
#
# Upstream musl release tarball was unreachable on this date (musl.libc.org
# 404/503), so we pin the GitHub mirror esmil/musl at the commit below; the
# commit hash is recorded here so the build is still reproducible.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC="$ROOT/third_party/musl-src"
PREFIX="$ROOT/third_party/musl-i386"
MUSL_REPO="https://github.com/esmil/musl"
MUSL_COMMIT="194f9cf93da8ae62491b7386edf481ea8565ae4e"

mkdir -p "$ROOT/third_party"

if [ ! -d "$SRC/.git" ]; then
    echo "musl: cloning $MUSL_REPO"
    git clone --no-checkout "$MUSL_REPO" "$SRC"
fi

cd "$SRC"
git fetch --depth=1 origin "$MUSL_COMMIT" || true
git checkout -f "$MUSL_COMMIT"

echo "musl: configure i386 static -> $PREFIX"
./configure --target=i386-linux-musl --prefix="$PREFIX" --disable-shared \
    CC="gcc -m32"

# -j1: a -j2 parallel build was OOM-killed (SIGKILL 137) on this host.
make -j1
make install

echo "musl: installed -> $PREFIX"
ls -l "$PREFIX/lib/libc.a" "$PREFIX/lib/crt1.o"
