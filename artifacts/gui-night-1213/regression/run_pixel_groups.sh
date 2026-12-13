#!/bin/sh
# T-06-03/04/05 + T-02 相关像素/几何门禁复跑。逐组起客人机，日志落本目录。
# 注意：gui_pixel_regress.py 的 --ppm 是“只验已有帧”开关，传了就跳过 capture；
# 实时抓拍走默认 ART/m0-desktop.{ppm,png}，跑完再改名留存。
# 用法： sh run_pixel_groups.sh <group1> [group2 ...]
# 组： menu im-grow br-grow st-grow
set -u
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
OUT="$REPO/artifacts/gui-night-1213/regression"
ART="$REPO/artifacts/gui-blocks"
mkdir -p "$OUT"
ISO="$REPO/kernel_v25/catos.iso"
RC=0
for g in "$@"; do
    echo "=== pixel group=$g ==="
    LOG="$OUT/pixel-$g.log"
    : > "$LOG"
    rm -f "$ART/m0-desktop.ppm" "$ART/m0-desktop.png" "$ART/pixel-serial.log"
    python3 "$REPO/tests/gui_pixel_regress.py" "$ISO" --group "$g" --port 4741 >> "$LOG" 2>&1
    rc=$?
    [ -f "$ART/m0-desktop.ppm" ] && cp "$ART/m0-desktop.ppm" "$OUT/pixel-$g.ppm"
    [ -f "$ART/m0-desktop.png" ] && cp "$ART/m0-desktop.png" "$OUT/pixel-$g.png"
    [ -f "$ART/pixel-serial.log" ] && cp "$ART/pixel-serial.log" "$OUT/pixel-$g.serial.log"
    if [ $rc -eq 0 ]; then echo "GREEN $g"; else echo "RED $g rc=$rc"; RC=1; fi
done
exit $RC
