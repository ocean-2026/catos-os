#!/bin/sh
# 跨夜监工常驻循环：每小时一次 nightwatch_hourly.sh，跑满到 2026-12-14 12:00。
# 幂等：已在跑则不再起第二个（PID 文件 + 存活检查）。
set -u
M=/home/user/work/catos-merge
PIDF=/tmp/catos-nightwatch.pid
if [ -f "$PIDF" ] && kill -0 "$(cat "$PIDF" 2>/dev/null)" 2>/dev/null; then
  echo "nightwatch already running pid=$(cat "$PIDF")"; exit 0
fi
echo $$ > "$PIDF"
cd "$M" || exit 1
end=$(date -d '2026-12-14 12:05:00' +%s 2>/dev/null || echo 0)
while :; do
  sh tools/nightwatch_hourly.sh >> /tmp/catos-nightwatch.log 2>&1
  [ "$(date +%s)" -ge "$end" ] && break
  sleep 3600
done
rm -f "$PIDF"
