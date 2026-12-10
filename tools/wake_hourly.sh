#!/bin/sh
# 每小时唤醒票：给“唤醒子代理继续推进”留一条可核对的落地记录。
# 本机没有平台级 create_cron_job 工具（2026-12-10 实测两次 tool_search 均无结果），
# 因此用系统 crontab 落地等效小时任务；平台定时任务仍需父代理创建。
#
# 安装：crontab -l | { cat; echo "0 * * * * /home/user/work/catos-merge/tools/wake_hourly.sh"; } | crontab -
set -u
REPO=/home/user/work/catos-merge
OUT=$REPO/artifacts/wake
mkdir -p "$OUT"
TS=$(date '+%Y-%m-%d %H:%M:%S')
BR=$(git -C "$REPO" branch --show-current 2>/dev/null || echo "?")
HEAD=$(git -C "$REPO" log --oneline -1 2>/dev/null || echo "?")
{
    echo "== $TS =="
    echo "wake: 唤醒子代理继续推进（CATOS 安装线 / 待办清零 / 门禁复跑）"
    echo "branch=$BR head=$HEAD"
    echo "next: sh tools/gate_install_boot.sh --no-build   # 第15门复跑"
    echo "next: 看 docs/developer/90-待办/全局待办总表.md 末尾收口节"
    echo
} >> "$OUT/wake.log"
tail -n 200 "$OUT/wake.log" > "$OUT/wake.log.tmp" && mv "$OUT/wake.log.tmp" "$OUT/wake.log"
