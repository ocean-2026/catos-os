#!/bin/sh
# 012 宿主侧复现与验证（不占 QEMU）。在仓库根执行：sh artifacts/cc-bootstrap/20261209-012/repro.sh
set -e
D=artifacts/cc-bootstrap/20261209-012
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition -o .cc_host
python3 "$D/check_guard.py" "$D"
