#!/bin/sh
# check_cc_std.sh -- 9 个 cc_std 必需头的宿主语法自检（B5/M1a）。
#
# 口径: 对 include/cc_std/ 下每个头跑 `gcc -std=c89 -pedantic -fsyntax-only`，
#       只要求无 error；warning 不阻断（现状大量占位，warning 属基线）。
# 不碰 QEMU、不构建 .ce、不链接。退出码: 0 全部无 error; 1 有 error; 2 缺 gcc。
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
HDR="$ROOT/include/cc_std"
mkdir -p "$ROOT/artifacts/cc-bootstrap/20261205"

GCC_BIN=""
for c in gcc cc; do
    if command -v "$c" >/dev/null 2>&1; then GCC_BIN="$c"; break; fi
done
if [ -z "$GCC_BIN" ]; then echo "FAIL: no host gcc"; exit 2; fi

fail=0
for h in float.h iso646.h limits.h stdalign.h stdarg.h stdbool.h \
         stddef.h stdint.h stdnoreturn.h; do
    if [ ! -f "$HDR/$h" ]; then
        echo "MISS  $h"; fail=1; continue
    fi
    # -x c: 把头当 C 翻译单元直接语法检查；-I 让头内相互引用可解析。
    if "$GCC_BIN" -std=c89 -pedantic -Wall -x c -I"$HDR" -fsyntax-only \
        "$HDR/$h" 2>"$ROOT/artifacts/cc-bootstrap/20261205/$h.err"; then
        echo "OK    $h"
    else
        echo "ERROR $h"; fail=1
    fi
done

if [ "$fail" -eq 0 ]; then
    echo "PASS: all 9 cc_std headers compile clean (no error) under gcc -std=c89 -pedantic"
    exit 0
else
    echo "FAIL: one or more headers have syntax errors (see *.h.err)"
    exit 1
fi
