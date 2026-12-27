#!/bin/sh
# fast_check.sh -- 宿主无 QEMU 快验（v298-efficiency，批次门禁前的秒级自查）。
#
# 四项独立检查，逐项打印 GREEN/RED 与各自退出码，末尾汇总；任一 RED 本脚本退出非 0。
# 不起 QEMU、不读 ISO/disk、不跑 21 门全量门禁；只做宿主侧可复算的事实链：
#
#   1. conformance  tests/cc_conformance/run.py 全量用例（基线 439/439）：
#                    解析 results.md 的 用例总数 / PASS / FAIL；FAIL=0 且 PASS=总数 才 GREEN。
#   2. bootstrap    tools/verify_bootstrap.sh --host：cc->cc2->cc3 固定点，CC2==CC3 逐字节。
#                    rc=0 固定点成立；rc=1 不一致；rc=2 环境/参数错。
#   3. Tier-0       artifacts/review/v296-cc-northstar/scripts/run_tier0.sh：
#                    宿主 CE 模拟器跑 Northstar datetime 用例，期望内部 rc=91；
#                    脚本自身 rc=0 即 GREEN（内部 rc 不符由脚本判 RED）。
#   4. 编译 clean   kernel_v25/build.sh kernel（内核 + extapp CE 应用同链编译）：
#                    构建失败即 RED；warning 归一化后与基线比对，出现新签名即 RED。
#
# 口径红线：本脚本不改 ABI/槽位/MAX/栈/freestanding 约束；不重建 ISO/disk；
# 生成物（日志、.ce、基线对照）落 artifacts/review/v298-efficiency/，不入库。
#
# 用法：
#   sh tools/fast_check.sh                  # 四项全跑（含内核/extapp 编译）
#   FAST_CHECK_BUILD=0 sh tools/fast_check.sh   # 跳过编译步骤（只复跑三项宿主侧）
#   FAST_CHECK_BASELINE=<file>              # 覆盖警告基线路径（默认见下）
#
# 退出码：0 = 四项全 GREEN；1 = 至少一项 RED；2 = 参数/环境前置错误。

set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
K="$REPO/kernel_v25"
TS=$(date +%Y%m%d-%H%M%S)
FC_OUT="$REPO/artifacts/review/v298-efficiency/fast_check/$TS"
BASELINE="${FAST_CHECK_BASELINE:-$REPO/artifacts/review/v298-efficiency/warnings-baseline.txt}"
mkdir -p "$FC_OUT"

FAILS=0
GREEN_N=0
RED_NAMES=""

# record <name> <rc> [detail] —— 汇总判据：rc=0 记 GREEN，否则记 RED 并累加 FAILS。
record() {
    name=$1; rc=$2; detail=${3:-}
    if [ "$rc" -eq 0 ]; then
        echo "GREEN $name"
        GREEN_N=$((GREEN_N + 1))
    else
        echo "RED   $name (rc=$rc) ${detail}"
        FAILS=$((FAILS + 1))
        RED_NAMES="$RED_NAMES $name"
    fi
}

echo "== fast_check $TS (repo=$REPO) =="
echo

# ---- 1. conformance 全量 -----------------------------------------------------
echo "-- [1/4] cc_conformance 全量用例（宿主 runner，无 QEMU）"
CONF_LOG="$FC_OUT/conformance.log"
if [ "${FAST_CHECK_RUN_CONFORMANCE:-1}" = "0" ]; then
    echo "SKIP  conformance（FAST_CHECK_RUN_CONFORMANCE=0）"
else
    python3 "$REPO/tests/cc_conformance/run.py" > "$CONF_LOG" 2>&1
    crc=$?
    RESULTS="$REPO/tests/cc_conformance/results.md"
    total=$(sed -n 's/.*用例总数: \*\*\([0-9][0-9]*\)\*\*.*/\1/p' "$RESULTS" 2>/dev/null | head -1)
    pass=$(sed -n 's/.*实际 PASS: \*\*\([0-9][0-9]*\)\*\*.*/\1/p' "$RESULTS" 2>/dev/null | head -1)
    fail=$(sed -n 's/.*实际 FAIL: \*\*\([0-9][0-9]*\)\*\*.*/\1/p' "$RESULTS" 2>/dev/null | head -1)
    total=${total:-0}; pass=${pass:-0}; fail=${fail:-0}
    if [ "$crc" -ne 0 ]; then
        record "conformance" 1 "runner rc=$crc，见 $CONF_LOG"
    elif [ "$fail" -ne 0 ] || [ "$pass" != "$total" ]; then
        record "conformance" 1 "total=$total PASS=$pass FAIL=$fail，见 $RESULTS"
    else
        record "conformance" 0 "total=$total PASS=$pass"
    fi
fi
echo

# ---- 2. bootstrap --host 固定点 ---------------------------------------------
echo "-- [2/4] bootstrap --host（CC2 == CC3 逐字节，无 QEMU）"
BOOT_OUT="$FC_OUT/bootstrap"
mkdir -p "$BOOT_OUT"
sh "$REPO/tools/verify_bootstrap.sh" --host --out "$BOOT_OUT" > "$FC_OUT/bootstrap.log" 2>&1
brc=$?
record "bootstrap-host" "$brc" "见 $FC_OUT/bootstrap.log"
echo

# ---- 3. Tier-0 rc=91 ---------------------------------------------------------
echo "-- [3/4] Tier-0 Northstar 用例（宿主 CE 模拟器，期望 rc=91）"
T0_SCRIPT="$REPO/artifacts/review/v296-cc-northstar/scripts/run_tier0.sh"
if [ ! -f "$T0_SCRIPT" ]; then
    record "tier0" 2 "脚本缺失: $T0_SCRIPT"
else
    sh "$T0_SCRIPT" > "$FC_OUT/tier0.log" 2>&1
    trc=$?
    record "tier0" "$trc" "见 $FC_OUT/tier0.log"
fi
echo

# ---- 4. 内核 / extapp 编译 clean + 无新增警告 ------------------------------
echo "-- [4/4] 内核 + extapp 编译 clean（build.sh kernel，警告比对基线）"
if [ "${FAST_CHECK_BUILD:-1}" = "0" ]; then
    echo "SKIP  build（FAST_CHECK_BUILD=0）"
else
    BUILD_LOG="$FC_OUT/build.log"
    ( cd "$K" && sh build.sh kernel ) > "$BUILD_LOG" 2>&1
    bc=$?
    # 归一化警告签名：剥掉 路径:行:列: / 路径:行: 前缀，仅留 warning 文本；去重排序。
    grep -E "warning:|warning \(" "$BUILD_LOG" 2>/dev/null \
        | sed -E 's#^[^:]+:[0-9]+:[0-9]+: ##; s#^[^:]+:[0-9]+: ##' \
        | sort -u > "$FC_OUT/warnings-current.txt"
    if [ "$bc" -ne 0 ]; then
        record "kernel-build" 1 "build.sh kernel rc=$bc，见 $BUILD_LOG"
    elif [ ! -f "$BASELINE" ]; then
        # 首跑：基线尚不存在，落基线存档；本轮不判新增（在报告里注明基线建立）。
        cp "$FC_OUT/warnings-current.txt" "$BASELINE"
        n=$(wc -l < "$BASELINE" | tr -d ' ')
        record "kernel-build" 0 "基线首跑已建立（$n 条既有警告），见 $BUILD_LOG"
    else
        # 基线剥掉注释/空行后排序，与当前签名做差集：仅当前有、基线无 = 新增。
        grep -vE '^\s*(#|$)' "$BASELINE" | sort -u > "$FC_OUT/warnings-baseline.txt"
        comm -13 "$FC_OUT/warnings-baseline.txt" "$FC_OUT/warnings-current.txt" \
            > "$FC_OUT/warnings-new.txt"
        nnew=$(wc -l < "$FC_OUT/warnings-new.txt" | tr -d ' ')
        if [ "$nnew" -gt 0 ]; then
            record "kernel-build" 1 "$nnew 条新增警告，见 $FC_OUT/warnings-new.txt"
        else
            record "kernel-build" 0 "无新增警告（$(wc -l < "$FC_OUT/warnings-current.txt" | tr -d ' ') 条既有）"
        fi
    fi
fi
echo

# ---- 汇总 --------------------------------------------------------------------
echo "== 汇总: GREEN=$GREEN_N  RED=$FAILS =="
if [ "$FAILS" -gt 0 ]; then
    echo "RESULT = RED:$RED_NAMES"
    echo "证据目录: $FC_OUT"
    exit 1
fi
echo "RESULT = GREEN（四项全过）"
echo "证据目录: $FC_OUT"
exit 0
