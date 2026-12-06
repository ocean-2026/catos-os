#!/bin/sh
# run-g1.sh -- G1 一条命令：apply 002 打点 -> build -> stage1-only -> 判读 -> 退打点(保 P0)
#
# 用法:  sh artifacts/cc-bootstrap/R16/run-g1.sh [--keep-trace] [--port 4731]
# 退出码: 0 PASS / 1 FAIL / 2 NOT RUN / 3 环境不就绪（QEMU 被占、补丁缺失）
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
OUT="$HERE/g1"
PORT=4731
KEEP=0
while [ $# -gt 0 ]; do
    case "$1" in
        --port) PORT="$2"; shift 2 ;;
        --keep-trace) KEEP=1; shift ;;
        *) echo "unknown arg: $1"; exit 3 ;;
    esac
done

echo "== G1 run @ $(date '+%F %H:%M:%S') =="

# 0) 窗口守卫：QEMU 单实例互斥
if pgrep -f "[q]emu-system-i386" >/dev/null 2>&1; then
    echo "ABORT: 有 QEMU 在跑（窗口不在我方），不出手。"
    exit 3
fi

PATCH="$HERE/patches/002-sys-file-write-trace.patch"
[ -f "$PATCH" ] || { echo "ABORT: 缺补丁 $PATCH"; exit 3; }

cd "$REPO" || exit 3
mkdir -p "$OUT"

# 1) apply 打点
if ! git apply --check "$PATCH" 2>/dev/null; then
    echo "ABORT: 002 应用检查失败（工作区可能已脏，先看 git status）"
    exit 3
fi
git apply "$PATCH" || { echo "ABORT: 002 apply 失败"; exit 3; }
echo "applied 002 (trace)"

restore() {
    if [ "$KEEP" -eq 0 ]; then
        git checkout -- kernel_v25/src/task.c 2>/dev/null
        echo "reverted 002 (P0 kept; task.c back to committed state)"
    else
        echo "KEEP-TRACE: 打点保留在工作区（记得手动 git checkout -- kernel_v25/src/task.c）"
    fi
}
trap 'restore' EXIT INT TERM

# 2) build
echo "-- build --"
( cd kernel_v25 && sh build.sh ) > "$OUT/build.log" 2>&1 || { echo "FAIL: build 失败，见 $OUT/build.log"; exit 1; }
sha256sum kernel_v25/build/kernel.bin | tee "$OUT/kernel.sha"

# 3) stage1-only + 串口
echo "-- stage1-only --"
python3 tests/r15_stage1_probe.py --iso kernel_v25/catos.iso \
        --src kernel_v25/extapp/cc.c --out "$OUT" --port "$PORT" 2>&1 | tail -20

# 4) 判读
echo "-- judge --"
python3 "$HERE/g1_judge.py" --serial "$OUT/serial.txt" --cc2 "$OUT/cc2.ce"
rc1=$?

# 5) G2 判据（落盘高度闭合）：sum(landed)==image_size + staged 回读==屏幕 image
echo "-- g2 judge --"
# --cc2: the probe's staged temp dir is cleaned up when it exits, so the
# staged_disk guard falls back to the image the probe itself read back
# (g2_judge prints a WARN and keeps going).  Without this flag the end-to-end
# run reported "staged-disk-missing" even on a perfect image.
python3 "$HERE/g2_judge.py" --serial "$OUT/serial.txt" --screen "$OUT/stage1-screen.txt" \
        --staged "$OUT/staged_disk.txt" --seed "$OUT/seed_disk.txt" --name CC2.CE \
        --cc2 "$OUT/cc2.ce"
rc2=$?

if [ "$rc1" -eq 2 ] || [ "$rc2" -eq 2 ]; then rc=2
elif [ "$rc1" -eq 0 ] && [ "$rc2" -eq 0 ]; then rc=0
else rc=1; fi
echo "== G1 done rc=$rc (g1=$rc1 g2=$rc2) =="
exit $rc
