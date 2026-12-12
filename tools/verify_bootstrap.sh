#!/bin/sh
# verify_bootstrap.sh -- B2: cc -> cc2 -> cc3 fixed-point verifier (host side).
#
# 口径（见 docs/developer/90-待办/全局待办总表.md §18.1 B2、§18.3 第 5 条）:
#   stage 1: 阶段-1 编译器把 cc.c 编成 cc2.ce
#   stage 2: cc2.ce 再把同一份 cc.c 编成 cc3.ce
#   固定点成立  <=>  cc2.ce 与 cc3.ce 字节级一致（大小 + md5 + sha256 + 逐字节全一致）
#   只比 cc2 与 cc3；不拿历史产物（HOSTCC2_REF.CE / simout2/CC2.CE）当基准。
#
# 隔离硬边界:
#   * 本脚本默认走宿主 shim 链路（--host）：不起 QEMU、不依赖 ISO。
#   * 真实模式（无 --host）由 tests/cc_bootstrap_driver.py 编排一次性 QEMU 实例，
#     宿主侧只做产物大小/md5 比对；--dry-run 只打印将执行的命令。
#
# 退出码语义（宿主链路与判定通用）:
#   0  固定点成立（CC2 == CC3，size/md5/sha256/逐字节全一致）
#   1  两侧不一致 / 产物缺失 / 阶段未跑；不一致时附首个差异偏移与区段（ce_diff.py）
#   2  参数错误或宿主环境缺工具（gcc / python3 / 源码不可读 / 目录建不出来）
#
# 三条常用命令（--host 宿主链路）:
#   1) 单跑（默认产物目录 artifacts/cc-bootstrap/<YYYYMMDD>-fp/，不指定 --src/--out）:
#      sh tools/verify_bootstrap.sh --host
#   2) 指定源码 / 产物目录:
#      sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c \
#           --out artifacts/cc-bootstrap/20261212-fp
#   3) 只判定不重编：对已有 CC2.CE / CC3.CE 复判（跳过 gcc 构建与双段编译；
#      --judge 隐含宿主链路，可省略 --host）:
#      sh tools/verify_bootstrap.sh --judge --out artifacts/cc-bootstrap/20261212-fp
#
# 产物自持（默认目录内，不依赖 /tmp、不指向已删目录）:
#   CC2.CE / CC3.CE        两侧镜像（保留不剪，供复判与 P3 对照）
#   host-stage0-build.log  宿主 cc_host 构建日志
#   host-stage1.log        stage1 旧编译器 -> NEW2 日志
#   host-stage2.log         stage2 NEW2 -> NEW3 日志
#   host-fixedpoint.txt     固定点判定记录（大小/md5/sha256/verdict）
#   host/                   绑定目录（CC.C、cc_host、bin/ 下 CC2.CE/CC3.CE 工作副本）
#
# 其他参数（真实模式 / 诊断用）:
#   --port 5555 --iso catos-v2.83.iso --no-build --dry-run --determinism

set -u

SRC=""; OUT=""; PORT=""; ISO=""; NO_BUILD=0; DRY_RUN=0; DET=0; HOST=0; JUDGE=0

usage() {
    sed -n '2,40p' "$0"
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --src)       SRC="${2:-}"; shift 2 ;;
        --out)       OUT="${2:-}"; shift 2 ;;
        --port)      PORT="${2:-}"; shift 2 ;;
        --iso)       ISO="${2:-}"; shift 2 ;;
        --no-build)  NO_BUILD=1; shift ;;
        --dry-run)   DRY_RUN=1; shift ;;
        --host)      HOST=1; shift ;;
        --judge)     JUDGE=1; shift ;;
        --determinism) DET=1; shift ;;
        -h|--help)   usage ;;
        *) echo "verify_bootstrap: 未知参数 '$1'"; usage ;;
    esac
done

# --judge 只复判已持久化的两侧镜像，默认走宿主链路；一条命令出 PASS/FAIL + 退出码。
[ "$JUDGE" -eq 1 ] && HOST=1

REPO=$(cd "$(dirname "$0")/.." && pwd)
SRC_DEFAULT="$REPO/kernel_v25/extapp/cc.c"
SRC="${SRC:-$SRC_DEFAULT}"

# 默认产物目录：artifacts/cc-bootstrap/<YYYYMMDD>-fp（可被 --out 覆盖）
if [ -z "$OUT" ]; then
    OUT="$REPO/artifacts/cc-bootstrap/$(date +%Y%m%d)-fp"
fi

# ---- 参数 / 环境校验 ----------------------------------------------------------

if [ "$JUDGE" -eq 1 ]; then
    # 只判定：不需要源码与编译器工具链，只看已有两侧镜像是否齐备；
    # 目录/镜像缺失归 exit 1（产物缺失），参数与环境错误才归 exit 2。
    :
else
    if [ ! -f "$SRC" ]; then echo "FAIL: 源码不存在: $SRC"; exit 2; fi
    if [ ! -r "$SRC" ]; then echo "FAIL: 源码不可读: $SRC"; exit 2; fi
fi

if [ -n "$PORT" ] && ! printf '%s' "$PORT" | grep -Eq '^[0-9]+$'; then
    echo "FAIL: --port 必须是数字（dry-run 仅用于打印命令）"; exit 2
fi
# --iso 仅在真实模式下参与 QEMU 编排；dry-run 只把它打印进命令行，不要求存在。
if [ "$DRY_RUN" -eq 0 ] && [ -n "$ISO" ] && [ ! -f "$ISO" ]; then
    echo "FAIL: --iso 指定的镜像不存在: $ISO"; exit 2
fi

# 宿主 gcc 版本（记录进证据；不参与判定）
GCC_BIN=""
for c in gcc cc; do
    if command -v "$c" >/dev/null 2>&1; then GCC_BIN="$c"; break; fi
done
if [ -n "$GCC_BIN" ]; then
    GCC_VER="$($GCC_BIN --version | head -1)"
else
    GCC_VER="(no host gcc found)"
fi

mkdir -p "$OUT" 2>/dev/null || { echo "FAIL: 无法创建产物目录: $OUT"; exit 2; }

CC2="$OUT/cc2.ce"
CC3="$OUT/cc3.ce"

# ---- 宿主比对公共函数：两侧 size/md5/sha256/逐字节 + 首差定位 ------------------

size_of()  { wc -c < "$1" | tr -d ' '; }
md5_of()   { md5sum "$1" | awk '{print $1}'; }
sha_of()   { sha256sum "$1" | awk '{print $1}'; }

compare_pair() {
    # $1=CC2 $2=CC3 $3=code2 $4=data2 $5=code3 $6=data3 $7=PY ; 写证据到 $OUT/host-fixedpoint.txt
    _H2="$1"; _H3="$2"; _co1="$3"; _da1="$4"; _co2="$5"; _da2="$6"; _PY="$7"
    EVID="$OUT/host-fixedpoint.txt"

    S2=$(size_of "$_H2"); M2=$(md5_of "$_H2"); H2S=$(sha_of "$_H2")
    S3=$(size_of "$_H3"); M3=$(md5_of "$_H3"); H3S=$(sha_of "$_H3")

    echo
    echo "== host fixed-point comparison =="
    echo "stage1 (NEW2): $_H2  size=$S2  md5=$M2  sha256=$H2S"
    echo "stage2 (NEW3): $_H3  size=$S3  md5=$M3  sha256=$H3S"
    [ -n "$_co1" ] && echo "source: code ${_co1:-?} / data ${_da1:-?} B"

    FAIL=0
    [ "$S2" = "$S3" ] || { echo "FAIL: 大小不一致 ($S2 != $S3)"; FAIL=1; }
    [ "$M2" = "$M3" ] || { echo "FAIL: md5 不一致 ($M2 != $M3)"; FAIL=1; }
    [ "$H2S" = "$H3S" ] || { echo "FAIL: sha256 不一致"; FAIL=1; }
    if ! cmp -s "$_H2" "$_H3"; then echo "FAIL: 字节级比对不一致"; FAIL=1; fi

    if [ "$FAIL" -ne 0 ]; then
        echo
        "$_PY" "$REPO/tools/ce_diff.py" "$_H2" "$_H3" \
            --code-a "${_co1:-0}" --code-b "${_co2:-0}" \
            | tee "$OUT/host-diff.txt"
        echo "FAIL: 宿主链路固定点不成立（CC2 != CC3，定位见 $OUT/host-diff.txt）"
        VERDICT="FAIL"
    else
        VERDICT="PASS"
        echo "PASS: CC2 == CC3（大小 / md5 / sha256 / 字节级全一致，宿主固定点成立）"
    fi

    {
        echo "timestamp: $(date -Is)"
        echo "mode: host shim chain (no QEMU, no ISO)${JUDGE:+; judge-only recheck}"
        echo "host gcc: $GCC_VER"
        echo "python: $($_PY -V 2>&1)"
        echo "source: $SRC"
        echo "stage1 log: $OUT/host-stage1.log"
        echo "stage2 log: $OUT/host-stage2.log"
        [ -n "$_co1" ] && echo "code/data: $_co1/$_da1 (stage2 $_co2/$_da2)"
        echo "CC2: $_H2"
        echo "  size=$S2 md5=$M2 sha256=$H2S"
        echo "CC3: $_H3"
        echo "  size=$S3 md5=$M3 sha256=$H3S"
        echo "verdict: $VERDICT"
    } >"$EVID"
    echo "evidence: $EVID"
    return "$FAIL"
}

# ---- host shim 链路：host gcc -> cc_host -> CC2；ce_native32 -> CC3 ----
# 不起 QEMU、不读 ISO；stage1 = 旧编译器（宿主 gcc 编出的 cc_host）编新源码 NEW2，
# stage2 = NEW2 在 ce_native32 里再编同一份源码 NEW3。判据：两侧 size + md5 +
# sha256 + 字节级全一致；不一致交给 ce_diff.py 定位首个差异偏移与区段。

if [ "$HOST" -eq 1 ]; then
    SHIM="$REPO/tests/host_shim.c"
    RUNNER="$REPO/tests/ce_native32"
    EXTINC="$REPO/kernel_v25/extapp"
    KINC="$REPO/kernel_v25/include"
    BIND="$OUT/host"
    mkdir -p "$BIND/bin" || { echo "FAIL: 无法创建产物目录: $BIND"; exit 2; }

    PY=""
    for c in python3 py python; do
        if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
    done
    [ -n "$PY" ] || { echo "FAIL: 宿主缺少 python3（ce_diff 需要）"; exit 2; }

    H2="$OUT/CC2.CE"
    H3="$OUT/CC3.CE"

    # judge-only：跳过构建与双段编译，直接复判目录内已持久化的两侧镜像。
    if [ "$JUDGE" -eq 1 ]; then
        [ -s "$H2" ] || { echo "FAIL: --judge 缺少 CC2.CE: $H2"; exit 1; }
        [ -s "$H3" ] || { echo "FAIL: --judge 缺少 CC3.CE: $H3"; exit 1; }
        compare_pair "$H2" "$H3" "" "" "" "" "$PY"
        exit "$?"
    fi

    HOSTCC="$BIND/cc_host"

    [ -f "$SHIM" ] || { echo "FAIL: 宿主 shim 缺失: $SHIM"; exit 2; }
    if [ ! -x "$RUNNER" ]; then
        sh "$REPO/tests/build_ce_native32.sh" >"$OUT/host-runner-build.log" 2>&1 \
            || { echo "FAIL: ce_native32 构建失败（见 $OUT/host-runner-build.log）"; exit 2; }
    fi

    echo "== host shim 固定点链（不起 QEMU、不依赖 ISO）=="
    echo "host gcc : $GCC_VER"
    echo "python   : $($PY -V 2>&1)"
    echo "src      : $SRC"
    echo "out      : $OUT"

    # stage 0: 宿主 gcc 把 cc.c 编成宿主版编译器（阶段-0）
    gcc -DCC_HOST -I "$EXTINC" -I "$KINC" "$SHIM" "$SRC" \
        -Wl,--allow-multiple-definition -o "$HOSTCC" \
        >"$OUT/host-stage0-build.log" 2>&1 \
        || { echo "FAIL: host cc 构建失败（见 $OUT/host-stage0-build.log）"; exit 2; }

    cp "$SRC" "$BIND/CC.C" || { echo "FAIL: 拷贝源码到 bind 目录失败"; exit 2; }

    # stage 1: 旧编译器编新源码 -> NEW2（工作副本落 BIND/bin，持久副本落 OUT 根）
    H2W="$BIND/bin/CC2.CE"
    "$HOSTCC" "$BIND/CC.C" "$H2W" >"$OUT/host-stage1.log" 2>&1
    s1rc=$?
    if [ "$s1rc" -ne 0 ] || [ ! -s "$H2W" ]; then
        echo "FAIL: stage1 未产出 CC2.CE（rc=$s1rc，见 $OUT/host-stage1.log）"; exit 1
    fi
    cp "$H2W" "$H2"

    # stage 2: NEW2 再编同一份源码 -> NEW3（ce_native32，客人态 32 位镜像）
    H3W="$BIND/bin/CC3.CE"
    "$RUNNER" --root "$BIND" "$H2W" /CC.C /BIN/CC3.CE >"$OUT/host-stage2.log" 2>&1
    s2rc=$?
    if [ "$s2rc" -ne 0 ] || [ ! -s "$H3W" ]; then
        echo "FAIL: stage2 未产出 CC3.CE（rc=$s2rc，见 $OUT/host-stage2.log）"; exit 1
    fi
    cp "$H3W" "$H3"

    # 日志解析：源码字节 / tokens / code / data（两侧各一份）
    log_field() { awk -v pat="$2" -v f="$3" '$0 ~ pat {print $f}' "$1" | head -1; }
    sb1=$(log_field "$OUT/host-stage1.log" "bytes," 1)
    tk1=$(log_field "$OUT/host-stage1.log" "bytes," 3)
    co1=$(log_field "$OUT/host-stage1.log" "code .* B, data" 2)
    da1=$(log_field "$OUT/host-stage1.log" "code .* B, data" 5)
    sb2=$(log_field "$OUT/host-stage2.log" "bytes," 1)
    tk2=$(log_field "$OUT/host-stage2.log" "bytes," 3)
    co2=$(log_field "$OUT/host-stage2.log" "code .* B, data" 2)
    da2=$(log_field "$OUT/host-stage2.log" "code .* B, data" 5)

    compare_pair "$H2" "$H3" "$co1" "$da1" "$co2" "$da2" "$PY"
    rc=$?
    echo "source: ${sb1:-?} B / ${tk1:-?} tokens; code ${co1:-?} / data ${da1:-?} B"
    exit "$rc"
fi

# ---- dry-run: 只打印将执行的命令，不产生任何副作用、不调 qemu ----------------

if [ "$DRY_RUN" -eq 1 ]; then
    echo "== verify_bootstrap dry-run（不执行任何编译/QEMU/写产物操作）=="
    echo "host gcc : $GCC_VER"
    echo "src      : $SRC"
    echo "out dir  : $OUT"
    echo
    echo "[stage 1] 阶段-1 编译器编译源码 -> cc2.ce（系统内 /bin/cc.ce）:"
    echo "    /bin/cc.ce /SRC/CC.C $CC2"
    echo "[stage 2] cc2.ce 再编译同一份源码 -> cc3.ce:"
    echo "    $CC2 /SRC/CC.C $CC3"
    if [ -n "$ISO" ]; then
        QPORT="${PORT:-5555}"
        echo
        echo "[qemu] 门禁放行环境下才允许启动（本轮隔离，绝不真调）:"
        echo "    qemu-system-i386 -m 256 -cdrom \"$ISO\" \\"
        echo "        -serial telnet:127.0.0.1:$QPORT"
    fi
    echo
    echo "[compare] 宿主侧比对 cc2.ce 与 cc3.ce 的大小 + md5:"
    echo "    wc -c $CC2 $CC3 ; md5sum $CC2 $CC3"
    echo "== dry-run 结束，退出 0 =="
    exit 0
fi

# ---- 确定性复跑模式（--determinism）：同一输入连跑两次 stage1，比两次 cc2 ----
# B1 的前置判据：如果同一份源码两次编出的 cc2 都不同，cc2==cc3 不可能成立。
if [ "$DET" -eq 1 ]; then
    ISO="${ISO:-$REPO/kernel_v25/catos.iso}"
    DRIVER="$REPO/tests/cc_bootstrap_driver.py"
    PY=""
    for c in python3 py python; do
        if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
    done
    [ -n "$PY" ] || { echo "FAIL: 宿主缺少 python3"; exit 2; }
    [ -f "$DRIVER" ] || { echo "FAIL: 驱动缺失: $DRIVER"; exit 1; }
    [ -f "$ISO" ] || { echo "FAIL: 镜像不存在: $ISO"; exit 1; }
    BASE_PORT="${PORT:-5600}"
    echo "== determinism: 同一源码连跑两次 stage1（out=$OUT/det1, $OUT/det2）=="
    r=1
    while [ "$r" -le 2 ]; do
        RDIR="$OUT/det$r"
        mkdir -p "$RDIR"
        RP=$((BASE_PORT + r - 1))
        "$PY" "$DRIVER" --iso "$ISO" --src "$SRC" --out "$RDIR" --port "$RP" \
            > "$RDIR/driver.log" 2>&1
        rc=$?
        echo "run$r: driver rc=$rc  (log: $RDIR/driver.log)"
        if [ ! -f "$RDIR/cc2.ce" ]; then
            echo "FAIL: run$r 没有产出 cc2.ce —— 先修 stage1，再谈确定性"
            exit 1
        fi
        r=$((r + 1))
    done
    "$PY" "$REPO/tools/ce_diff.py" "$OUT/det1/cc2.ce" "$OUT/det2/cc2.ce" \
        | tee "$OUT/determinism-diff.txt"
    rc=$?
    if [ "$rc" -eq 0 ]; then
        echo "PASS: 同一输入两次 stage1 产物字节级一致（确定性成立）"
        exit 0
    fi
    echo "FAIL: cc 输出不确定 —— cc2==cc3 不可能成立，先修不确定性"
    exit 1
fi

# ---- 真实模式：QEMU 双段编译由 cc_bootstrap_driver.py 编排，宿主侧只做比对 ----

ISO="${ISO:-$REPO/kernel_v25/catos.iso}"
DRIVER="$REPO/tests/cc_bootstrap_driver.py"

if [ ! -f "$CC2" ] || [ ! -f "$CC3" ]; then
    if [ ! -f "$DRIVER" ]; then
        echo "FAIL: 驱动缺失: $DRIVER"; exit 1
    fi
    if [ ! -f "$ISO" ]; then
        echo "FAIL: 镜像不存在（真实模式需要已构建的 ISO）: $ISO"; exit 1
    fi
    PY=""
    for c in python3 py python; do
        if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
    done
    if [ -z "$PY" ]; then echo "FAIL: 宿主缺少 python3"; exit 2; fi
    echo "== 启动 QEMU 双段自举（driver: $DRIVER）=="
    "$PY" "$DRIVER" --iso "$ISO" --src "$SRC" --out "$OUT" \
        ${PORT:+--port "$PORT"}
    if [ $? -ne 0 ]; then
        echo "FAIL: 双段编译驱动未成功完成（见上方 guest 屏幕日志）。"
        exit 1
    fi
fi

# ---- 大小 + md5 比对 ---------------------------------------------------------

if [ ! -f "$CC2" ] || [ ! -f "$CC3" ]; then
    echo "== bootstrap fixed-point comparison =="
    [ -f "$CC2" ] || echo "MISSING: $CC2"
    [ -f "$CC3" ] || echo "MISSING: $CC3"
    echo "FAIL: 产物缺失，固定点无法成立（双段编译未成功完成，见 driver/guest 日志）。"
    exit 1
fi

MD5_BIN=""
for c in md5sum md5; do
    if command -v "$c" >/dev/null 2>&1; then MD5_BIN="$c"; break; fi
done
if [ -z "$MD5_BIN" ]; then echo "FAIL: 宿主缺少 md5sum/md5"; exit 2; fi

S2=$(size_of "$CC2"); S3=$(size_of "$CC3")
M2=$(md5_of "$CC2");  M3=$(md5_of "$CC3")

echo "== bootstrap fixed-point comparison =="
echo "host gcc : $GCC_VER"
echo "stage1   : $CC2  size=$S2  md5=$M2"
echo "stage2   : $CC3  size=$S3  md5=$M3"

FAIL=0
if [ "$S2" != "$S3" ]; then echo "FAIL: 大小不一致 ($S2 != $S3)"; FAIL=1; fi
if [ "$M2" != "$M3" ]; then echo "FAIL: md5 不一致 ($M2 != $M3)"; FAIL=1; fi

# 不一致时必须定位到偏移/区段，不许只报一句 FAIL（口径见 tools/ce_diff.py 头注释）
if [ "$FAIL" -ne 0 ] && [ -f "$REPO/tools/ce_diff.py" ]; then
    PY=""
    for c in python3 py python; do
        if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
    done
    if [ -n "$PY" ]; then
        echo
        "$PY" "$REPO/tools/ce_diff.py" "$CC2" "$CC3" | tee "$OUT/cc-diff.txt"
    fi
fi

if [ "$FAIL" -eq 0 ]; then
    echo "PASS: cc2 == cc3（大小与 md5 均一致，固定点成立）"
    exit 0
else
    echo "FAIL: 固定点不成立（cc2 != cc3）"
    exit 1
fi
