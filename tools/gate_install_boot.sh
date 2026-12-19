#!/bin/sh
# T-33 第 15 门 install-boot —— 装盘 → 卸 ISO → 单盘启动 → 桌面可达 → 改设置 →
# 重启后设置仍在。默认不计入 14/14，单独报 install-boot = GREEN/RED/NOT_RUN；
# 连续两轮稳定绿之后才谈并入总数（脚本本身不改工具链的 EXPECT 计数）。
#
# 用法：
#   sh tools/gate_install_boot.sh [--no-build] [--selftest] [--out DIR]
#
# 产物（默认 artifacts/gate/<ts>-install-boot/）：
#   install-boot.log   首行 `SHA256 <payload>`；其后是四段串口打点（IB:）与判定
#   stepA-install.log  ISO + 空盘：install 全程（IB:install-*）
#   stepB-disk.log     只挂硬盘：BOOTDEV/桌面/设置改动
#   stepC-reboot.log   再重启：设置持久化
#   frames/*.png       每段证据帧
#
# 三类反例（--selftest 必须让本门变红，否则本门自己就是假的）：
#   a) 装盘成功但引导失败   —— 装完后抹掉 MBR 代码区，单盘启动必须失败
#   b) 引导成功但设置不持久 —— 改完设置后把落盘的 accent 改成别的值，重启必须回退
#   c) 卸 ISO 后仍从 ISO 启动 —— ISO 还挂着且 order=d，必须判成 iso-grub 而不是
#      disk-stage1（说明引导没真写盘）
set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
K=$REPO/kernel_v25
Q=$REPO/artifacts/t31/t31_qemu.py
BUILD=1
SELFTEST=0
OUT=""
ACCENT="#f85149"

# 单实例纪律：本门自己起 QEMU，必须走 qemu_window.sh 的 flock；未持锁时自 re-exec 一次。
# 必须在参数解析之前做，否则 "$@" 已被 while/shift 消费，--out 会丢。
# 已在闸门内（CATOS_QEMU_WINDOW=1）则直接跑，避免 flock 自我死锁。
if [ "${CATOS_QEMU_WINDOW:-}" != "1" ]; then
    export CATOS_QEMU_WINDOW=1
    exec sh "$REPO/tools/qemu_window.sh" run install-boot 12 -- \
        env CATOS_QEMU_WINDOW=1 sh "$0" "$@"
fi

while [ $# -gt 0 ]; do
    case "$1" in
        --no-build) BUILD=0;;
        --selftest) SELFTEST=1;;
        --out) shift; OUT="${1:-}";;
        *) echo "unknown arg: $1"; exit 2;;
    esac
    shift
done

[ -n "$OUT" ] || OUT=$REPO/artifacts/gate/$(date +%Y%m%d-%H%M%S)-install-boot
mkdir -p "$OUT/frames"

# payload = 真正被引导的那份扁平镜像（ISO 里装的就是它，安装器写盘的也是它）
if [ ! -f "$K/build/kernel.bin" ] || [ ! -f "$K/catos.iso" ]; then
    echo "NOT_RUN: missing build/kernel.bin or catos.iso" > "$OUT/install-boot.log"
    echo "install-boot = NOT_RUN"
    exit 3
fi
SHA=$(sha256sum "$K/build/kernel.bin" | awk '{print $1}')
LOG=$OUT/install-boot.log
printf 'SHA256 %s\n' "$SHA" > "$LOG"

if [ "$BUILD" = "1" ]; then
    ( cd "$K" && sh build.sh iso ) > "$OUT/build.log" 2>&1 || {
        echo "BUILD = FAIL (see build.log)" >> "$LOG"
        echo "install-boot = RED"
        exit 1
    }
    SHA=$(sha256sum "$K/build/kernel.bin" | awk '{print $1}')
    printf 'SHA256 %s\n' "$SHA" > "$LOG"
fi

FAILS=""

note() { echo "$*" | tee -a "$LOG" >/dev/null; }
ib_lines() {  # step tag, serial file
    grep -a 'IB:' "$2" 2>/dev/null | sed "s/^/[$1] /" >> "$LOG"
}

# ---- step runner -------------------------------------------------------
# run_steps <tag> <serial> <frames-prefix> <args...>
run_q() {
    tag=$1; serial=$2; fpref=$3; shift 3
    python3 "$Q" --serial "$serial" --frames "$OUT/frames" \
        --timeout "${T31_TIMEOUT:-180}" "$@" > "$OUT/.$tag.out" 2>&1
    rc=$?
    ib_lines "$tag" "$serial"
    if [ $rc -eq 0 ]; then
        note "[$tag] PASS"
    else
        note "[$tag] FAIL rc=$rc"
        FAILS="$FAILS $tag"
    fi
    return $rc
}

# ---- 四步本体 ----------------------------------------------------------
step_a() {  # $1 = blank disk path
    rm -f "$1"; truncate -s 64M "$1"
    # install-firstboot-1211 wizard-first 路径：ISO full 且未安装时开机自动进桌面并
    # 弹出向导（IB:ui-open），无需人敲 `install`。原断言（iso-grub / installed=no /
    # install-stage1|2|kernel|ok）全部保留；向导四步由键盘 Enter 推进。反例（未弹向导、
    # 装盘任一段失败）仍会让对应 wait 超时 → 本门变红。
    # 启动期里程碑用 wait: 轮询等产出，不用 need: 即时判定：installed=no /
    # boot-branch=wizard-first 紧随 iso-grub 之后异步打点，5.0 s 内可能尚未落盘，
    # need: 会在该行产出前误判 MISSING（2026-12-14 IB300 单段 RC=0 复现竞态）。
    # v2.91.1: wizard-first 首启免密 system 自动登录直入桌面并自动弹安装向导，无登录卡片。
    run_q stepA "$OUT/stepA-install.log" a \
        --iso "$K/catos.iso" --disk "$1" \
        --step "wait:IB:boot=iso-grub magic=0x2badb002" \
        --step "wait:IB:installed=no" \
        --step "wait:IB:boot-branch=wizard-first" \
        --step "wait:IB:desktop-up mode=vbe24" \
        --step "wait:IB:ui-open" \
        --step "wait:IB:ui-step=lang" \
        --step "keyraw:ret" \
        --step "wait:IB:ui-step=disk" \
        --step "keyraw:ret" \
        --step "wait:IB:ui-step=confirm" \
        --step "keyraw:ret" \
        --step "wait:IB:install-stage1 ok" \
        --step "wait:IB:install-stage2 ok" \
        --step "wait:IB:install-kernel ok" \
        --step "wait:IB:install-ok" \
        --step "shot:A1-install-iso"
}

step_b() {  # $1 = installed disk (in place; readback is what counts)
    # v2.91.1: 已安装盘冷启动/重启直接免密进桌面（BOOT:autostart desktop + GUI:login auto），
    # 不再停文本 shell 手敲 gui，也不再停登录卡片。
    run_q stepB "$OUT/stepB-disk.log" b \
        --disk "$1" \
        --step "forbid:BOOTDEV:iso-grub" \
        --step "need:BOOTDEV:disk-stage1 magic=0x43415431 stage1_param=ok" \
        --step "wait:IB:installed=yes" \
        --step "wait:IB:boot-branch=installed-shell" \
        --step "wait:BOOT:autostart desktop" \
        --step "wait:IB:desktop-up mode=vbe24" \
        --step "wait:GUI:login auto" \
        --step "wait:GUI:desktop ready" \
        --step "shot:B1-disk-desktop" \
        --step "shot:B2-desktop" \
        --step "keyraw:esc" \
        --step "sleep:3" \
        --step "key:gui setpanel-accent 3" \
        --step "wait:CFG:set key=accent val=$ACCENT" \
        --step "wait:rgb=#F85149" \
        --step "shot:B3-accent-set"
}

step_c() {  # $1 = disk carrying the persisted setting
    run_q stepC "$OUT/stepC-reboot.log" c \
        --disk "$1" \
        --step "need:BOOTDEV:disk-stage1 magic=0x43415431" \
        --step "wait:IB:installed=yes" \
        --step "wait:IB:boot-branch=installed-shell" \
        --step "wait:IB:cfg accent=$ACCENT" \
        --step "wait:BOOT:autostart desktop" \
        --step "wait:GUI:login auto" \
        --step "wait:GUI:desktop ready" \
        --step "shot:C1-reboot-persisted"
}

verdict() {
    # 反假绿：三段日志任一缺失/为空即判 RED，绝不因 FAILS 为空就报 GREEN。
    # （2026-12-14 02:54 曾因 step_a 续行被注释打断 → stepB/C 根本没跑，仍打 GREEN）
    MISS=""
    for f in stepA-install.log stepB-disk.log stepC-reboot.log; do
        [ -s "$OUT/$f" ] || MISS="$MISS $f"
    done
    if [ -n "$MISS" ]; then
        note "RESULT = RED:missing$MISS"
        note "install-boot = RED"
        return
    fi
    if [ -z "$FAILS" ]; then
        note "RESULT = GREEN"
        note "install-boot = GREEN"
    else
        note "RESULT = RED:$FAILS"
        note "install-boot = RED"
    fi
}

# ---- selftest：三类反例必须被抓出 --------------------------------------
selftest_case() {  # $1 = a|b|c, returns 0 when the gate correctly turned RED
    case "$1" in
    a)  # 装盘成功但引导失败：抹掉 MBR 代码区（保留分区表 + 55AA）
        python3 - "$OUT/diskA.img" <<'PY'
import sys
p = sys.argv[1]
d = bytearray(open(p, "rb").read())
for i in range(0, 446):
    d[i] = 0
open(p, "wb").write(d)
PY
        T31_TIMEOUT=45 step_b "$OUT/diskA.img" && { echo "[selftest-a] gate stayed GREEN (BUG)"; return 1; }
        echo "[selftest-a] detected: install ok but boot failed";;
    b)  # 引导成功但设置不持久：抹掉 /etc/cde.conf 后重启
        # 把落盘的 accent 改成另一个合法值：等价于“这条设置没保住”。
        # 直接改数据区里的 accent=#RRGGBB（cfg 原子写会留一份 .bak，一起改）。
        python3 - "$OUT/diskB.img" <<'PYX'
import sys
p = sys.argv[1]
d = bytearray(open(p, "rb").read())
old, new = b"accent=#f85149", b"accent=#123456"
n = d.count(old)
d = d.replace(old, new)
open(p, "wb").write(d)
print("rewrote %d persisted accent value(s)" % n)
PYX
        T31_TIMEOUT=45 step_c "$OUT/diskB.img" && { echo "[selftest-b] gate stayed GREEN (BUG)"; return 1; }
        echo "[selftest-b] detected: boot ok but setting not persisted";;
    c)  # 卸 ISO 后仍从 ISO 启动：ISO 还挂着且 order=d
        T31_TIMEOUT=45 run_q stepC "$OUT/.selftestC.log" c \
            --iso "$K/catos.iso" --disk "$OUT/diskC.img" \
            --step "wait:S9 shell prompt ready" \
            --step "need:BOOTDEV:disk-stage1 magic=0x43415431" >/dev/null 2>&1 \
            && { echo "[selftest-c] gate stayed GREEN (BUG)"; return 1; }
        echo "[selftest-c] detected: booted from ISO after 'install'";;
    esac
    return 0
}

if [ "$SELFTEST" = "1" ]; then
    FAILS=""
    step_a "$OUT/diskA.img" || { verdict; exit 1; }
    cp "$OUT/readback-diskA.img" "$OUT/diskA.img" 2>/dev/null || true
    cp "$OUT/diskA.img" "$OUT/diskB.img"
    cp "$OUT/diskA.img" "$OUT/diskC.img"
    step_b "$OUT/diskB.img" || { verdict; exit 1; }
    cp "$OUT/readback-diskB.img" "$OUT/diskB.img" 2>/dev/null || true
    cp "$OUT/diskB.img" "$OUT/diskC.img"
    FAILS=""
    BADC=0
    selftest_case a || BADC=1
    selftest_case b || BADC=1
    selftest_case c || BADC=1
    FAILS=""   # 上面三次 FAIL 是本门期望的“抓出反例”，不计入本轮判定
    if [ "$BADC" = "0" ]; then
        note "install-boot-selftest = GREEN (3/3 counterexamples caught)"
    else
        note "install-boot-selftest = RED"
        FAILS=" selftest"
    fi
    verdict
    [ "$BADC" = "0" ] || exit 1
    exit 0
fi

# ---- 正常一轮 ----------------------------------------------------------
rm -f "$OUT/disk.img" "$OUT/readback-disk.img"
step_a "$OUT/disk.img" || { verdict; exit 1; }
# t31_qemu 把 QEMU 真正改过的盘回读成 readback-<name>.img，后续步骤必须用它
[ -f "$OUT/readback-disk.img" ] && mv "$OUT/readback-disk.img" "$OUT/disk.img"
step_b "$OUT/disk.img" || { verdict; exit 1; }
[ -f "$OUT/readback-disk.img" ] && mv "$OUT/readback-disk.img" "$OUT/disk.img"
step_c "$OUT/disk.img" || { verdict; exit 1; }

verdict
[ -z "$FAILS" ] || exit 1
exit 0
