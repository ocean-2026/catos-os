#!/bin/sh
# 结构性门禁复跑：drag / dedup / kinds / stack-<组>。逐组起客人机，日志落本目录。
# 用法： sh run_gates.sh drag dedup kinds stack-menu
set -u
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
OUT="$REPO/artifacts/gui-night-1213/regression"
mkdir -p "$OUT"
ISO="$REPO/kernel_v25/catos.iso"
RC=0
for g in "$@"; do
    echo "=== gate=$g ==="
    LOG="$OUT/$g.log"
    : > "$LOG"
    case "$g" in
        drag)       python3 "$REPO/tests/gui_drag_probe.py" >> "$LOG" 2>&1
                    python3 "$REPO/tests/drag_invariant.py" --file "$LOG" >> "$LOG" 2>&1 ;;
        dedup)      python3 "$REPO/tests/gui_taskbar_dedup.py" "$ISO" >> "$LOG" 2>&1 ;;
        kinds)      python3 "$REPO/tests/gui_kinds_probe.py" "$ISO" >> "$LOG" 2>&1 ;;
        stack-*)    grp=${g#stack-}; python3 "$REPO/tests/gui_stack_gate.py" "$grp" --allow-skip >> "$LOG" 2>&1 ;;
        *) echo "unknown gate $g"; RC=1; continue ;;
    esac
    rc=$?
    if [ $rc -eq 0 ]; then echo "GREEN $g"; else echo "RED $g rc=$rc"; RC=1; fi
done
exit $RC
