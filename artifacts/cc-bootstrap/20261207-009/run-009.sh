#!/bin/sh
# run-009.sh -- 009 探针：pp_expand_line 首调用收到的 out/len/*o/cap（v2 补丁，已内置 cc 自检）
# 用法: sh artifacts/cc-bootstrap/20261207-009/run-009.sh [--dry-run]   # 真跑需 QEMU 窗口
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
OUT="$HERE/out"
DRY=0
[ "${1:-}" = "--dry-run" ] && DRY=1
if [ "$DRY" -eq 1 ]; then
    echo "[dry] git apply $HERE/009-expandentry-v2.patch"
    echo "[dry] ( cd kernel_v25 && sh build.sh )"
    echo "[dry] python3 tests/cc2_probe_small.py kernel_v25/catos.iso kernel_v25/extapp/cc.c $OUT/run"
    echo "[dry] python3 judge009.py --run $OUT/run"
    echo "[dry] git checkout -- kernel_v25/extapp/cc.c"
    exit 0
fi
rm -rf "$OUT"; mkdir -p "$OUT"
git apply "$HERE/009-expandentry-v2.patch" || { echo "ABORT: patch 打不上"; exit 3; }
( cd kernel_v25 && sh build.sh ) > "$OUT/build.log" 2>&1 || { echo "FAIL: build"; git checkout -- kernel_v25/extapp/cc.c; exit 1; }
python3 tests/cc2_probe_small.py kernel_v25/catos.iso kernel_v25/extapp/cc.c "$OUT/run" > "$OUT/probe.log" 2>&1
git checkout -- kernel_v25/extapp/cc.c
python3 "$HERE/judge009.py" --run "$OUT/run"
exit $?
