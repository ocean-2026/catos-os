#!/bin/sh
# run-fixedpoint.sh -- B1 固定点一键跑（零 QEMU 可 dry-run；真跑需窗口）
#
# 三个判据分三个模式，互不混淆：
#   G3 客人态确定性 : 同一 ISO 连跑两次 stage1，比两次 cc2（--mode det）
#   G5 cc2 能出 cc3 : 一次启动内 stage1 + stage2，看 cc3 是否产出（--mode fixed）
#   G6 cc2 == cc3   : 同上，比 cc2 与 cc3 字节（--mode fixed 里的 F4）
#
# 用法:
#   sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --dry-run        # 只打印，不起 QEMU
#   sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --mode all       # 真跑（需 QEMU 窗口）
#
# 退出码: 0 PASS / 1 FAIL / 2 NOT RUN / 3 环境不就绪（有 QEMU 在跑、ISO 缺失）
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)       # -> repo root (worktree)
OUT="$HERE/out"
ISO="$REPO/kernel_v25/catos.iso"
SRC="$REPO/kernel_v25/extapp/cc.c"
MODE=all
DRY=0
PORT1=4711
PORT2=4713

while [ $# -gt 0 ]; do
    case "$1" in
        --mode) MODE="${2:-all}"; shift 2 ;;
        --dry-run) DRY=1; shift ;;
        --out) OUT="${2:-$OUT}"; shift 2 ;;
        *) echo "unknown arg: $1"; exit 3 ;;
    esac
done

mkdir -p "$OUT"
echo "== fixedpoint: mode=$MODE out=$OUT =="
echo "   toolchain: $(gcc --version 2>/dev/null | head -1) | $(python3 -V 2>&1) | $(qemu-system-i386 --version 2>/dev/null | head -1)"

run_det() {
    # G3: 两次 stage1，比两次 cc2
    for i in 1 2; do
        port=$((PORT1 + i * 2))
        cmd="python3 $REPO/tests/cc_bootstrap_driver.py --iso $ISO --src $SRC --out $OUT/det$i --port $port --stage-wait 20"
        if [ "$DRY" -eq 1 ]; then echo "[dry] $cmd"; else sh -c "$cmd" > "$OUT/det$i.log" 2>&1 || echo "WARN: det$i 运行异常，见 $OUT/det$i.log"; fi
    done
    if [ "$DRY" -eq 1 ]; then
        echo "[dry] python3 $HERE/fp_judge.py --a $OUT/det1/cc2.ce --b $OUT/det2/cc2.ce --label 'G3 determinism (cc2 vs cc2)'"
        return 0
    fi
    python3 "$HERE/fp_judge.py" --a "$OUT/det1/cc2.ce" --b "$OUT/det2/cc2.ce" --label "G3 determinism (cc2 vs cc2)"
    return $?
}

run_fixed() {
    cmd="python3 $REPO/tests/cc_bootstrap_driver.py --iso $ISO --src $SRC --out $OUT/fixed --port $PORT1 --stage-wait 20"
    if [ "$DRY" -eq 1 ]; then
        echo "[dry] $cmd"
        echo "[dry] python3 $HERE/fp_judge.py --a $OUT/fixed/cc2.ce --b $OUT/fixed/cc3.ce --label 'G5/G6 cc2 vs cc3'"
        return 0
    fi
    sh -c "$cmd" > "$OUT/fixed.log" 2>&1 || echo "WARN: fixed 运行异常，见 $OUT/fixed.log"
    python3 "$HERE/fp_judge.py" --a "$OUT/fixed/cc2.ce" --b "$OUT/fixed/cc3.ce" --label "G5/G6 cc2 vs cc3"
    return $?
}

if [ "$DRY" -eq 0 ]; then
    if pgrep -f "[q]emu-system-i386" >/dev/null 2>&1; then
        echo "ABORT: 有 QEMU 在跑（窗口不在我方），不出手。"; exit 3
    fi
    [ -f "$ISO" ] || { echo "ABORT: 缺 ISO $ISO（先构建）"; exit 3; }
fi

rc=0
case "$MODE" in
    det)   run_det; rc=$? ;;
    fixed) run_fixed; rc=$? ;;
    all)
        run_det; r1=$?
        run_fixed; r2=$?
        echo "-- 汇总: G3 rc=$r1  G5/G6 rc=$r2（非 0 即未达成）--"
        if [ "$r1" -eq 2 ] || [ "$r2" -eq 2 ]; then rc=2
        elif [ "$r1" -eq 0 ] && [ "$r2" -eq 0 ]; then rc=0
        else rc=1; fi ;;
    *) echo "unknown mode: $MODE"; exit 3 ;;
esac
if [ "$DRY" -eq 1 ]; then
    echo "== [dry] 以上仅打印命令，未执行；rc=$rc 不代表判据结论 =="
    exit 0
fi
echo "== fixedpoint done rc=$rc =="
exit $rc
