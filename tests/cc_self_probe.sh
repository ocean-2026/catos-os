#!/bin/sh
# cc_self_probe.sh -- host-only self-parse probe for the CatOS cc source.
#
# B1 下一次自举刀的前置判据：把 cc.c 喂给宿主版 cc，报告它解析到第几行、
# 下一处失败在哪一行、什么原因。纯宿主侧，不起 QEMU、不构建 .ce 门禁。
#
# 用法:
#   sh tests/cc_self_probe.sh [source.c]
# 默认源: kernel_v25/extapp/cc.c
#
# 退出码: 0 = 宿主 cc 完整解析通过; 1 = 解析期失败（诊断见输出）; 2 = 构建失败。
set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
CC_SRC="$REPO/kernel_v25/extapp/cc.c"
SHIM="$REPO/tests/host_shim.c"
EXTINC="$REPO/kernel_v25/extapp"
KINC="$REPO/kernel_v25/include"
BIN="$REPO/tests/cc_conformance/build/cc_host"
SRC="${1:-$CC_SRC}"

mkdir -p "$(dirname "$BIN")"

echo "== building host cc =="
gcc -DCC_HOST -I "$EXTINC" -I "$KINC" "$SHIM" "$CC_SRC" \
    -Wl,--allow-multiple-definition -o "$BIN" || {
    echo "BUILD FAIL: host cc did not compile"; exit 2;
}

echo "== self-parse probe: $SRC =="
"$BIN" "$SRC" "$BIN.out.ce"
rc=$?

echo "probe_rc=$rc"
if [ "$rc" -eq 0 ]; then
    echo "VERDICT: host cc parsed the source to completion."
else
    echo "VERDICT: host cc stopped during parse (see cc: line / diagnostic above)."
fi
exit $rc
