#!/bin/sh
# build_tier0.sh -- reproduce the Tier-0 host compile + self-check for
# ns_datetime. Read-only against the Northstar source tree; outputs land in a
# scratch dir under this review folder.
#
# Usage:  NORTHSRC=/path/to/northstar-web-browser-main sh build_tier0.sh
# Default NORTHSRC: /home/user/src/northstar-web-browser-main
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
REVIEW=$(cd "$HERE/.." && pwd)
NORTHSRC="${NORTHSRC:-/home/user/src/northstar-web-browser-main}"
WORK="$REVIEW/build/tier0"
mkdir -p "$WORK"

if [ ! -f "$NORTHSRC/src/datetime.c" ]; then
  echo "ERROR: $NORTHSRC/src/datetime.c not found. Set NORTHSRC to the extracted tree."
  exit 1
fi

cp "$NORTHSRC/src/datetime.c" "$WORK/"
cp "$NORTHSRC/src/datetime.h" "$WORK/"
# Point the engine header at the minimal GLib type shim instead of <glib.h>.
sed -i 's#<glib.h>#"../../compat/ns-glib-lite.h"#' "$WORK/datetime.h"
cp "$REVIEW/scripts/build_tier0.c" "$WORK/"

CC="${CC:-gcc}"
CFLAGS="-std=c99 -Wall -Wextra -I$WORK -I$REVIEW/compat"

echo "== compile datetime.c =="
$CC $CFLAGS -c "$WORK/datetime.c" -o "$WORK/datetime.o"

echo "== compile + link self-check driver =="
$CC $CFLAGS "$WORK/build_tier0.c" "$WORK/datetime.o" -o "$WORK/tier0-check"

echo "== run =="
"$WORK/tier0-check"

echo "== artifacts =="
ls -la "$WORK"
