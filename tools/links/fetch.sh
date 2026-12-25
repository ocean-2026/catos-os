#!/bin/sh
# fetch.sh - retrieve and verify the Links 2.x upstream tarball for the
# CatOS "links" Linux-ABI probe line.
#
# The tarball itself is gitignored (see .gitignore); only this script, the
# SHA256SUMS manifest and the reproducible build scripts are tracked.  The
# produced links.elf is a tracked build input under kernel_v25/extapp/bin.
#
# Usage:  sh tools/links/fetch.sh
#         extracts to third_party/links/links-2.30/
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DIST="$ROOT/third_party/links"
VER="2.30"
URL="https://links.twibright.com/download/links-${VER}.tar.bz2"
TARBALL="$DIST/links-${VER}.tar.bz2"
MANIFEST="$ROOT/tools/links/SHA256SUMS"

mkdir -p "$DIST"

if [ ! -f "$TARBALL" ]; then
    echo "fetch: downloading $URL"
    curl -fSL --retry 3 -o "$TARBALL" "$URL"
fi

EXPECTED=$(awk -v t="links-${VER}.tar.bz2" '$2 == t { print $1; exit }' "$MANIFEST")
if [ -n "${EXPECTED:-}" ]; then
    echo "fetch: verifying sha256 against $MANIFEST"
    echo "$EXPECTED  $TARBALL" | sha256sum -c -
else
    echo "fetch: WARNING no recorded sha256 for $tarball; recording actual" >&2
    sha256sum "$TARBALL"
fi

echo "fetch: extracting"
tar xjf "$TARBALL" -C "$DIST"
echo "fetch: OK -> $DIST/links-${VER}"
