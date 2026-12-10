#!/bin/sh
# 013 宿主验证（不占 QEMU）。仓库根执行：sh artifacts/cc-bootstrap/20261209-013/run.sh
set -e
python3 artifacts/cc-bootstrap/20261209-013/check_arrow.py artifacts/cc-bootstrap/20261209-013
