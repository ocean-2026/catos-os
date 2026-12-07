#!/bin/sh
# run-007.sh -- 007 探针：pp_putc 到底看到了什么（&o / *o / cap）
#
# 判据（写死，只认这三条之一）：
#   H1 cap 丢失      : CC2 侧实测 cap == 0                -> 5+ 参数调用传参错
#   H2 指针被改写    : CC2 侧实测 &o 与 stage1 不在同一区间/明显异常
#                     （判据：stage1 与 CC2 的 &o 都应在各自镜像数据区，
#                      即 0x2000000~0x2400000；越界即 H2）
#   H3 *o 读到垃圾   : CC2 侧 *o != 0（调用前 o 必为 0）   -> 解引用错位
#   三条都不成立      -> 假设不成立，如实写"未复现"，不许凑结论
#
# 用法: sh artifacts/cc-bootstrap/20261207-008/run-007.sh        # 需要 QEMU 窗口
#       sh artifacts/cc-bootstrap/20261207-008/run-007.sh --dry-run
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
OUT="$HERE/out"
DRY=0
[ "${1:-}" = "--dry-run" ] && DRY=1

cd "$REPO" || exit 3
mkdir -p "$OUT"

if [ "$DRY" -eq 1 ]; then
    echo "[dry] git apply $HERE/008-out-ptr-probe.patch"
    echo "[dry] ( cd kernel_v25 && sh build.sh )"
    echo "[dry] python3 tests/cc2_probe_small.py kernel_v25/catos.iso kernel_v25/extapp/cc.c $OUT"
    echo "[dry] python3 $HERE/judge008.py --run $OUT"
    echo "[dry] git checkout -- kernel_v25/extapp/cc.c"
    exit 0
fi

if pgrep -f "[q]emu-system-" >/dev/null 2>&1; then
    echo "ABORT: 有 QEMU 在跑（窗口不在我方）"; exit 3
fi

git apply "$HERE/008-out-ptr-probe.patch" || { echo "ABORT: patch 打不上"; exit 3; }
trap 'git checkout -- kernel_v25/extapp/cc.c' EXIT INT TERM

( cd kernel_v25 && sh build.sh ) > "$OUT/build.log" 2>&1 || { echo "FAIL: build"; exit 1; }
python3 tests/cc2_probe_small.py kernel_v25/catos.iso kernel_v25/extapp/cc.c "$OUT/run" 2>&1 | tail -20
python3 "$HERE/judge008.py" --run "$OUT/run"
