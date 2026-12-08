# run-008.sh -- 008 探针：pp_expand_line 收到的 out / o / out[0] / 行长
#
# 判据（写死，只认这三条之一；见 judge008.py）：
#   K1 out 越界      : CC2 侧 out 不在 [0x2000000,0x2800000]   -> 3 号实参传错
#   K2 首字节仍为 0  : len > 0 但 out[0] == 0                   -> 调用了但没落到缓冲区
#   K3 指针写回丢失  : len > 0 但 *o == 0                       -> 与 wb.c 相反，需单独解释
#   三条都不成立      -> 判"假设推翻"（rc=1），不许写成通过
#
# 前置：无（脚本自带 apply patch -> build -> 探针 -> 还原 cc.c）
# 用法: sh artifacts/cc-bootstrap/20261207-008/run-008.sh        # 需 QEMU 窗口（≈3-5 min）
#       sh artifacts/cc-bootstrap/20261207-008/run-008.sh --dry-run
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
