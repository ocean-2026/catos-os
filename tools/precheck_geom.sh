#!/bin/sh
# 几何/损伤类门禁的宿主前置检查（零 QEMU）：在跑 gate_all.sh 之前先跑，
# 能在 2 秒内把「脏位语义被改坏」「drag 判据被人为放宽」这两类问题挡在构建之前。
# 用法： sh tools/precheck_geom.sh
set -e
cd "$(dirname "$0")/.."
python3 tests/lint_geom_dirty.py
python3 tests/drag_invariant.py --selftest
echo "PRECHECK_GEOM = PASS"
