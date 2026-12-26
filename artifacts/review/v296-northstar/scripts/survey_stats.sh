#!/bin/sh
# survey_stats.sh -- reproducible Northstar source statistics for the v2.96
# CatOS porting review. Read-only: does not modify the source checkout.
#
# Usage:  sh survey_stats.sh [NORTHSRC_DIR]
#   NORTHSRC_DIR  extracted source tree (default: /home/user/src/northstar-web-browser-main)
#
# Numbers are line counts of working-tree files at the pinned commit. They
# are reported verbatim so a reviewer can re-run the script against the same
# tree and diff the counts.

set -u
SRC="${1:-/home/user/src/northstar-web-browser-main}"
cd "$SRC" || { echo "ERROR: source dir not found: $SRC"; exit 1; }

echo "## source tree: $SRC"
echo "## top-level commit (if a git checkout):"
git rev-parse HEAD 2>/dev/null || echo "(not a git checkout)"
git tag --points-at HEAD 2>/dev/null | tr '\n' ' '; echo

echo "== total files =="
find . -type f | wc -l

echo "== files by extension =="
find . -type f | sed 's/.*\.//' | sort | uniq -c | sort -rn | head -25

echo "== non-C/non-H source types (expect 0 Rust / 0 C++ / 0 asm in Northstar) =="
find . -type f \( -name '*.rs' -o -name 'Cargo.toml' -o -name 'build.rs' \) | wc -l
find . -type f \( -name '*.cpp' -o -name '*.cc' -o -name '*.cxx' -o -name '*.s' -o -name '*.S' -o -name '*.asm' -o -name '*.m' \) | wc -l

echo "== C/H LOC, in-tree regions =="
echo -n "flat src/*.c (engine) files: "; ls src/*.c 2>/dev/null | wc -l
echo -n "flat src/*.c (engine) LOC:  "; wc -l src/*.c 2>/dev/null | tail -1
echo -n "flat src/*.h files:          "; ls src/*.h 2>/dev/null | wc -l
echo -n "src/gtk/*.c LOC:             "; find src/gtk -name '*.c' | xargs wc -l 2>/dev/null | tail -1
echo -n "src/audio/*.c LOC:           "; find src/audio -name '*.c' | xargs wc -l 2>/dev/null | tail -1
echo -n "src/web-text-lib/*.c LOC:    "; find src/web-text-lib -name '*.c' | xargs wc -l 2>/dev/null | tail -1
echo -n "src/web-text-lib/*.h LOC:    "; find src/web-text-lib -name '*.h' | xargs wc -l 2>/dev/null | tail -1
echo -n "subprojects/plmpeg LOC:      "; wc -l subprojects/plmpeg/*.c subprojects/plmpeg/*.h 2>/dev/null | tail -1

echo "== third-party wrap pins (fetched at build, not in this tree) =="
for f in subprojects/*.wrap; do echo "-- $f"; sed -n '1,12p' "$f"; done

echo "== GLib call surface (engine flat src/*.c) -- top 25 =="
grep -rhoE '\bg_[a-z0-9_]+' src --include='*.c' | sort | uniq -c | sort -rn | head -25

echo "== GLib headers included =="
grep -rl '#include <glib' src --include='*.c' | wc -l

echo "== pthread usage =="
grep -rhoE 'pthread_[a-z_]+' src --include='*.c' | sort | uniq -c | sort -rn

echo "== POSIX / system headers included =="
grep -rhoE '#include <(sys|unistd|fcntl|string|stdio|stdlib|errno|time|locale|stdint|stdarg|stddef|limits|stdbool|math|poll|netdb|netinet|arpa|dl)\.[a-z0-9_./]+>' src --include='*.c' --include='*.h' \
  | sort | uniq -c | sort -rn | head -30

echo "== external library headers included =="
grep -rhoE '#include <(curl|openssl|sqlite3|lexbor|quickjs|zlib|hb|fribidi|fontconfig|freetype|SDL|gst|epoxy|vpx|avif|enchant|thai|psl)[a-z0-9_./]*\.h>' src --include='*.c' | sort | uniq -c | sort -rn

echo "== C language features used in flat engine sources =="
for feat in 'g_autofree' '__attribute__' '_Atomic|g_atomic' '_Thread_local' 'restrict' 'va_list|stdarg' 'typeof|__typeof' 'inline' 'pthread'; do
  n=$(grep -rlE "$feat" src/*.c 2>/dev/null | wc -l)
  echo "$feat : $n files"
done
