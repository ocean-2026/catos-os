#!/bin/sh
# CatOS 跨夜监工：每小时快照 + 停滞判定 + 台账追加。只读/只追加，不改代码。
set -u
M=/home/user/work/catos-merge
OUT="$M/artifacts/nightshift/监工"
PTS=/home/user/Doubao/chats/38460170834745090/artifacts/nightshift/回复要点
mkdir -p "$OUT" "$PTS" 2>/dev/null || true
now=$(date '+%F %H:%M')
hh=$(date '+%H%M')
rep="$OUT/巡检-$(date +%F)-$hh.md"
dl=$(date -d '2026-12-14 12:00:00' +%s 2>/dev/null || echo 0)
left=$(( (dl - $(date +%s)) / 60 ))
epoch=$(date +%s)

qemu=$( cd "$M" 2>/dev/null && sh tools/qemu_window.sh status 2>&1 | head -3 )

lines=""
stall=""
for t in catos-merge cc-p58 wt-pf-ctrl gui-night-1213 verify-night-1213; do
  d=/home/user/work/$t
  if [ ! -e "$d/.git" ]; then
    lines="$lines
- $t: (工作树未建立)"
    continue
  fi
  br=$(git -C "$d" rev-parse --abbrev-ref HEAD 2>/dev/null)
  lc=$(git -C "$d" log -1 --format='%h %ad %s' --date=format:'%m-%d %H:%M' 2>/dev/null | cut -c1-90)
  ct=$(git -C "$d" log -1 --format='%ct' 2>/dev/null || echo 0)
  mins=$(( (epoch - ${ct:-0}) / 60 ))
  fresh=$(find "$d/artifacts" -maxdepth 4 -type f -newermt '-70 minutes' 2>/dev/null | head -5 | wc -l | tr -d ' ')
  flag=""
  if [ "$mins" -gt 70 ] && [ "$fresh" -eq 0 ]; then flag=" **[疑似停滞]**"; stall="$stall $t"; fi
  lines="$lines
- $t [$br] 新证据70min=$fresh 最近提交=${mins}分钟前 $lc$flag"
done

{
  echo "# 监工巡检 $now（距 12:00 还有 ${left} 分钟）"
  echo
  echo "## QEMU 闸门（锁 /tmp/catos-qemu.lock 为全局唯一）"
  echo '```'
  echo "$qemu"
  echo '```'
  echo
  echo "## 各线状态"
  echo "$lines"
  echo
  echo "## 停滞判定"
  if [ -n "$stall" ]; then echo "疑似停滞:$stall —— 父代理需唤醒或改派。"; else echo "无（各线 70 分钟内均有提交或新证据）。"; fi
} > "$rep"

{
  echo ""
  echo "## $now 监工巡检（自动 nightwatch）"
  echo "- QEMU: $(echo "$qemu" | head -1)"
  echo "- 停滞: ${stall:-无}"
  echo "- 报告: $rep"
} >> "$M/artifacts/nightshift/STATUS.md"

{
  echo "# 要点 $now（自动监工）"
  echo
  echo "- 距 12:00 剩余 ${left} 分钟"
  echo "$lines"
  echo "- QEMU: $(echo "$qemu" | head -1)"
  echo "- 停滞: ${stall:-无}"
  echo "- 明细: $rep"
} > "$PTS/要点-$(date +%F)-${hh}-监工.md"

echo "$now heartbeat ok -> $rep"
