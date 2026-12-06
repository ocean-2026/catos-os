#!/bin/sh
# 依次排队跑三套回归，每套单独取窗口（各自 ≤15 min）
cd /home/user/work/catos-os || exit 1
for t in qregress otregress uregress; do
  case $t in
    qregress) B=8;; otregress) B=8;; uregress) B=12;;
  esac
  echo "=== $t $(date +%H:%M) ===" >> artifacts/nightshift/todo-clear/chain.log
  sh tools/qemu_window.sh run todo-clear "$B" -- \
     sh artifacts/nightshift/todo-clear/window.sh "$t" >> artifacts/nightshift/todo-clear/chain.log 2>&1
  echo "=== $t rc=$? ===" >> artifacts/nightshift/todo-clear/chain.log
done
echo DONE >> artifacts/nightshift/todo-clear/chain.log
