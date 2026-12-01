#!/usr/bin/env bash
# run_png.sh -- PNG 容器层宿主自测（自包含）。
#   1) 生成语料（A: stored 自组装；B: PIL dynamic；N: 负例）+ 期望 .raw
#   2) gcc -DPZ_HOST 编译 png.c + inflate.c + unit_png.c
#   3) 跑单测：正例逐字节比对 PIL convert("RGB")，负例按错误码判定
#
# 开关：
#   FORCE_B=1   强制把 B 类后端不支持的用例记 FAIL（默认：记 SKIP，等 inflate）
#   KEEP_BUILD=1 保留 /tmp 下的可执行与 .su 栈报告
set -u
set -o pipefail
cd "$(dirname "$0")"

ROOT="$(cd ../.. && pwd)"
INC="$ROOT/kernel_v25/include"
SRC="$ROOT/kernel_v25/src"
BUILD="${BUILD_DIR:-/tmp/png_decode_build}"
BIN="$BUILD/unit_png"

echo "== [1/3] 生成语料 =="
python3 gen_corpus.py || { echo "gen_corpus.py FAILED"; exit 1; }

echo "== [2/3] 编译（-DPZ_HOST, -fstack-usage） =="
mkdir -p "$BUILD"
set -e
gcc -std=c99 -DPZ_HOST -Wall -Wextra -fstack-usage \
    -I "$INC" -I "$SRC" -c "$SRC/png.c"     -o "$BUILD/png.o"     2>&1 | tee "$BUILD/png.log"
gcc -std=c99 -DPZ_HOST -Wall -Wextra -fstack-usage \
    -I "$INC" -I "$SRC" -c "$SRC/inflate.c" -o "$BUILD/inflate.o" 2>&1 | tee "$BUILD/inflate.log"
gcc -std=c99 -DPZ_HOST -Wall -Wextra \
    -I "$INC" -I "$SRC" -c unit_png.c       -o "$BUILD/unit_png.o" 2>&1 | tee "$BUILD/unit.log"
gcc "$BUILD/unit_png.o" "$BUILD/png.o" "$BUILD/inflate.o" -o "$BIN"
set +e

echo "-- 最坏栈帧（png.c） --"
sort -k2 -n "$BUILD/png.su" | tail -3

echo "== [3/3] 跑单测 =="
"$BIN" corpus
rc=$?

if [ "${KEEP_BUILD:-0}" != "1" ]; then
    rm -rf "$BUILD"
fi
exit $rc
