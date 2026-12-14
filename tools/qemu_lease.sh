#!/bin/sh
# qemu_lease.sh —— CatOS 多代理 QEMU 单实例使用权租约（MainAgent 是所有权的仲裁者）
#
# 为什么需要：本机 QEMU 只有一个可用核/一套 BIOS/一块共享 LFB，多个代理同时
# 启 QEMU 会互相拖到 8~15 fps、串口日志互相覆盖、monitor 端口互相抢占，进而
# 产出"假红/假绿"。门禁脚本自身不排队，所以排队必须落在租约这一层。
#
# 用法：
#   sh tools/qemu_lease.sh acquire <owner> <minutes>   # 阻塞直到拿到（默认最多等 20 分钟）
#   sh tools/qemu_lease.sh release <owner>             # 只允许属主自己释放
#   sh tools/qemu_lease.sh status
#   sh tools/qemu_lease.sh force <owner> <minutes>     # 仲裁者强制接管（MainAgent 专用）
#
# 约定：
#   - 租约目录 /tmp/catos_qemu.lease，内含 owner / until（epoch 秒）/ since。
#   - 到期自动失效：任何 acquire 发现 until 已过即回收，不需要属主在场。
#   - 拿不到就等，**不要**绕过租约直接启 QEMU；绕过会让所有人的门禁结论失效。
#   - 每轮 QEMU 动作结束后立刻 release，即使失败也要 release（否则挡住 20 分钟）。
#
# 退出码：0 拿到/成功；1 参数错；2 等待超时；3 release 时属主不符。

set -u
LEASE=/tmp/catos_qemu.lease
MAX_WAIT=${MAX_WAIT:-1200}

now() { date +%s; }

read_field() { cat "$LEASE/$1" 2>/dev/null; }

expire_check() {
    [ -d "$LEASE" ] || return 0
    u=$(read_field until)
    [ -n "${u:-}" ] || return 0
    if [ "$(now)" -ge "$u" 2>/dev/null; then
        o=$(read_field owner)
        rm -rf "$LEASE"
        echo "lease: 回收过期租约（owner=${o:-?}）" >&2
    fi
}

case "${1:-}" in
acquire)
    owner=${2:-}; mins=${3:-20}
    [ -n "$owner" ] || { echo "lease: acquire 需要 owner" >&2; exit 1; }
    end=$(( $(now) + MAX_WAIT ))
    while :; do
        expire_check
        if mkdir "$LEASE" 2>/dev/null; then
            echo "$owner" > "$LEASE/owner"
            echo "$(now)" > "$LEASE/since"
            echo $(( $(now) + mins * 60 )) > "$LEASE/until"
            echo "lease: GRANTED to $owner for ${mins}min"
            exit 0
        fi
        cur=$(read_field owner)
        if [ "$cur" = "$owner" ]; then
            echo $(( $(now) + mins * 60 )) > "$LEASE/until"
            echo "lease: RENEWED for $owner"
            exit 0
        fi
        [ "$(now)" -ge "$end" ] && { echo "lease: TIMEOUT，当前属主 ${cur:-?}" >&2; exit 2; }
        sleep 10
    done
    ;;
release)
    owner=${2:-}
    [ -d "$LEASE" ] || { echo "lease: 无租约"; exit 0; }
    cur=$(read_field owner)
    if [ -n "$owner" ] && [ "$owner" != "$cur" ]; then
        echo "lease: 属主不符（当前 ${cur:-?}，请求 $owner）" >&2; exit 3
    fi
    rm -rf "$LEASE"
    echo "lease: RELEASED (${cur:-?})"
    ;;
force)
    owner=${2:-}; mins=${3:-20}
    rm -rf "$LEASE"
    mkdir -p "$LEASE"
    echo "$owner" > "$LEASE/owner"
    echo "$(now)" > "$LEASE/since"
    echo $(( $(now) + mins * 60 )) > "$LEASE/until"
    echo "lease: FORCED to $owner for ${mins}min"
    ;;
status)
    expire_check
    if [ -d "$LEASE" ]; then
        o=$(read_field owner); u=$(read_field until)
        left=$(( ${u:-0} - $(now) ))
        echo "lease: HELD by ${o:-?}，剩余 ${left}s"
    else
        echo "lease: FREE"
    fi
    ;;
*)
    echo "usage: qemu_lease.sh acquire|release|status|force [owner] [minutes]" >&2
    exit 1
    ;;
esac