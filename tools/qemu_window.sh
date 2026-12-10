#!/bin/sh
# CatOS QEMU 单实例调度闸门（父代理统一管理，所有线必须走这里）
# 用法：
#   sh tools/qemu_window.sh run <线名> <预估分钟> -- <命令...>
#   sh tools/qemu_window.sh status
# 规则：同一时刻只允许一条线持有；单次持有上限 15 分钟，超时自行分片（--subset）重新排队。
set -u
LOCK=/tmp/catos-qemu.lock
Q=artifacts/gate/QUEUE.md
cmd=$1; shift 2>/dev/null || true
case "$cmd" in
  status)
    # 本机 QEMU 以绝对路径启动（/home/user/qemu-local/root/usr/bin/qemu-system-i386），
    # 旧正则 '^qemu-system-' 锚在行首，永远匹配不到 → 有 guest 在跑也报 FREE。
    if pgrep -f 'qemu-system-(i386|x86_64)' >/dev/null 2>&1; then
      echo "QEMU: BUSY (pid $(pgrep -f 'qemu-system-(i386|x86_64)' | tr '\n' ' '))"
    else echo "QEMU: FREE"; fi
    [ -f "$LOCK" ] && echo "lock owner: $(cat $LOCK 2>/dev/null)"
    echo "last queue line: $(grep '^---' "$Q" 2>/dev/null | tail -1)"
    tail -5 "$Q" 2>/dev/null
    ;;
  run)
    line=$1; mins=$2; shift 3 2>/dev/null; [ "${1:-}" = "--" ] && shift
    [ $# -ge 1 ] || { echo "usage: run <line> <mins> -- <cmd...>"; exit 2; }
    mkdir -p artifacts/gate
    exec 9>"$LOCK"
    if ! flock -w 1800 9; then echo "ACQUIRE_TIMEOUT"; exit 3; fi
    printf '%s\n' "$line pid=$$ start=$(date +%H:%M) budget=${mins}min" > "$Q.tmp" && cat "$Q" >> "$Q.tmp" 2>/dev/null && mv "$Q.tmp" "$Q"
    echo "--- $(date '+%m-%d %H:%M') $line ACQUIRED (budget ${mins}min)" | tee -a "$Q"
    timeout $((mins*60+60)) "$@"; rc=$?
    echo "--- $(date '+%m-%d %H:%M') $line RELEASED rc=$rc" | tee -a "$Q"
    exit $rc
    ;;
  *) echo "usage: sh tools/qemu_window.sh {run <line> <mins> -- <cmd...> | status}"; exit 2;;
esac
