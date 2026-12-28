#!/bin/sh
# host_gpt_test.sh -- GPT/MBR 分区解析器宿主侧 KAT（不启 QEMU）。
# 编译真实 src/part.c + stub ATA 层，跑 MBR 双分区回归 / GPT 合法枚举 /
# 坏头 CRC / 坏项 CRC / 坏签名拒绝用例。
# 用法：sh tests/host_gpt_test.sh；RC 0 全过，1 有用例失败。
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
K="$REPO/kernel_v25"
OUT=${TMPDIR:-/tmp}/catos_gpt_host_test.$$

CC=${CC:-cc}
$CC -std=c99 -Wall -Wextra -Werror -fno-builtin -DCATOS_HOST_TEST \
    -I "$K/include" \
    "$K/src/part.c" "$HERE/host/host_gpt_test.c" -o "$OUT" || {
    echo "BUILD FAILED"; exit 1;
}
"$OUT"; rc=$?
rm -f "$OUT"
exit $rc
