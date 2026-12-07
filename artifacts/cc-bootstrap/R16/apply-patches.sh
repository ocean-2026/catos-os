#!/bin/sh
# apply-patches.sh -- R16 一键上补丁（零 QEMU，可反复跑）
#
#   002 打点        : 待 apply（[E] 入口 a2/sz/m，[X] 出口 rc/landed/t）
#   003 cc 侧全套   : 已落地 -> 只做反向校验（证明工作树 == 基线+003）
#   001 P0          : 已落地 -> 同上反向校验
#   004 P2          : 不在这里 apply（返回值语义变更，需 14 门拍板）
#
# 用法: sh artifacts/cc-bootstrap/R16/apply-patches.sh [apply|check|revert]
# 退出码: 0 ok / 3 环境/补丁问题
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
P="$HERE/patches"
cd "$REPO" || exit 3
MODE=${1:-check}

chk_fwd() { git apply --check "$1" 2>/dev/null; }
chk_rev() { git apply --check -R "$1" 2>/dev/null; }

case "$MODE" in
check)
    for f in 001-p0-sizeof-wbuf 002-sys-file-write-trace 003-cc-save-image-and-budget 004-p2-return-landed-bytes; do
        p="$P/$f.patch"
        [ -f "$p" ] || { echo "MISSING $p"; continue; }
        if chk_rev "$p"; then echo "$f: IN-TREE (reverse-check ok)"
        elif chk_fwd "$p"; then echo "$f: clean-to-apply"
        else echo "$f: CONFLICT"; fi
    done
    ;;
apply)
    p="$P/002-sys-file-write-trace.patch"
    if chk_rev "$p"; then echo "002 already applied"; exit 0; fi
    chk_fwd "$p" || { echo "ABORT: 002 不能干净打（工作区脏？）"; exit 3; }
    git apply "$p" || { echo "ABORT: apply 失败"; exit 3; }
    echo "applied 002 (trace). 退回: sh $0 revert"
    ;;
revert)
    git checkout -- kernel_v25/src/task.c && echo "reverted task.c (P0 在提交里，不受影响)"
    ;;
*) echo "usage: $0 [apply|check|revert]"; exit 3 ;;
esac
