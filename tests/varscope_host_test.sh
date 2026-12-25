#!/bin/sh
# varscope_host_test.sh -- 作用域变量解析纯函数宿主单测（不启 QEMU）。
# 用法：sh tests/varscope_host_test.sh；RC 0 全过，1 有用例失败。
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
K="$REPO/kernel_v25"
OUT=${TMPDIR:-/tmp}/catos_varscope_host_test.$$

CC=${CC:-cc}
$CC -std=c99 -Wall -Wextra -Werror -DCATOS_HOST_TEST \
    -I "$K/include" \
    "$K/src/gui/varscope.c" "$HERE/varscope_host_test.c" -o "$OUT" || {
    echo "BUILD FAILED"; exit 1;
}
"$OUT"; rc=$?
rm -f "$OUT"
exit $rc
