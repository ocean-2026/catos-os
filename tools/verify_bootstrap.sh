#!/bin/sh
# verify_bootstrap.sh -- B2: cc -> cc2 -> cc3 fixed-point verifier (host side).
#
# 口径（见 docs/developer/90-待办/全局待办总表.md §18.1 B2、§18.3 第 5 条）:
#   stage 1: 阶段-1 编译器把 cc.c 编成 cc2.ce
#   stage 2: cc2.ce 再把同一份 cc.c 编成 cc3.ce
#   固定点成立  <=>  cc2.ce 与 cc3.ce 字节级一致（大小相等 且 md5 相等）
#   只比 cc2 与 cc3；不拿历史产物（HOSTCC2_REF.CE / simout2/CC2.CE）当基准。
#
# 隔离硬边界（本轮，2026-12-05 自举线第一刀）:
#   * 真实模式通过 tests/cc_bootstrap_driver.py 编排一次性、可清理的 QEMU 实例，
#     双段编译在 guest 内完成；宿主侧只做产物大小/md5 比对。
#   * --dry-run 只打印将执行的命令，不起 QEMU、不写产物。
#   * 本脚本不构建 .ce；ISO/PE 由 build.sh 或门禁流先行产出。
#
# 用法:
#   sh tools/verify_bootstrap.sh --src kernel_v25/extapp/cc.c --out artifacts/cc-bootstrap/stage \
#        [--port 5555] [--iso catos-v2.83.iso] [--no-build] [--dry-run]
#   宿主 shim 链路（不起 QEMU、不依赖 ISO；B2 2026-12-12）:
#   sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out <dir>
#     stage 1: 宿主 gcc 编出的 cc_host 把新源码编成 CC2.CE（旧编译器 -> NEW2）
#     stage 2: ce_native32 跑 CC2.CE 再编同一份源码 -> CC3.CE（NEW2 -> NEW3）
#     固定点成立 <=> CC2 与 CC3 大小 + md5 + sha256 + 字节级全一致；
#     不一致时 ce_diff.py 给出首个差异偏移与区段（header/api-slot/code/data）。
#
# 退出码: 0 = 固定点成立（cc2==cc3）; 1 = 比对失败/产物缺失/阶段未跑;
#         2 = 参数错误或宿主环境缺工具。

set -u

SRC=""; OUT=""; PORT=""; ISO=""; NO_BUILD=0; DRY_RUN=0; DET=0; HOST=0

usage() {
    sed -n '2,28p' "$0"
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
        --determinism) DET=1; shift ;;
        -h|--help)   usage ;;
        *) echo "verify_bootstrap: 未知参数 '$1'"; usage ;;
    esac
done

# ---- 宿主侧参数校验 ----------------------------------------------------------

if [ -z "$SRC" ]; then echo "FAIL: --src 未指定（编译器源码 cc.c）"; exit 2; fi
if [ -z "$OUT" ]; then echo "FAIL: --out 未指定（cc2.ce/cc3.ce 产物目录）"; exit 2; fi
if [ ! -f "$SRC" ]; then echo "FAIL: 源码不存在: $SRC"; exit 2; fi
if [ ! -r "$SRC" ]; then echo "FAIL: 源码不可读: $SRC"; exit 2; fi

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

# ---- host shim 链路（B2 2026-12-12）：host gcc -> cc_host -> CC2；ce_native32 -> CC3 ----
# 不起 QEMU、不读 ISO；stage1 = 旧编译器（宿主 gcc 编出的 cc_host）编新源码 NEW2，
# stage2 = NEW2 在 ce_native32 里再编同一份源码 NEW3。判据：两侧 size + md5 +
# sha256 + 字节级全一致；不一致交给 ce_diff.py 定位首个差异偏移与区段。
# 对照基线（2026-12-11-2128-union 轮，源码变更后必然不同，只作记录不参与判据）:
REF_MD5="7fa0e08f00041f60d869ba71499a8009"
REF_SIZE="217350"

if [ "$HOST" -eq 1 ]; then
    REPO=$(cd "$(dirname "$0")/.." && pwd)
    SHIM="$REPO/tests/host_shim.c"
    RUNNER="$REPO/tests/ce_native32"
    EXTINC="$REPO/kernel_v25/extapp"
    KINC="$REPO/kernel_v25/include"
    BIND="$OUT/host"
    mkdir -p "$BIND/bin" || { echo "FAIL: 无法创建产物目录: $BIND"; exit 2; }

    [ -f "$SHIM" ] || { echo "FAIL: 宿主 shim 缺失: $SHIM"; exit 2; }
    if [ ! -x "$RUNNER" ]; then
        sh "$REPO/tests/build_ce_native32.sh" >"$OUT/host-runner-build.log" 2>&1 \
            || { echo "FAIL: ce_native32 构建失败（见 $OUT/host-runner-build.log）"; exit 2; }
    fi
    PY=""
    for c in python3 py python; do
        if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
    done
    [ -n "$PY" ] || { echo "FAIL: 宿主缺少 python3（ce_diff 需要）"; exit 2; }

    HOSTCC="$BIND/cc_host"
    EVID="$OUT/host-fixedpoint.txt"
    echo "== host shim 固定点链（不起 QEMU、不依赖 ISO）=="
    echo "host gcc : $GCC_VER"
    echo "python   : $($PY -V 2>&1)"
    echo "src      : $SRC"

    # stage 0: 宿主 gcc 把 cc.c 编成宿主版编译器（阶段-0）
    gcc -DCC_HOST -I "$EXTINC" -I "$KINC" "$SHIM" "$SRC" \
        -Wl,--allow-multiple-definition -o "$HOSTCC" \
        >"$OUT/host-stage0-build.log" 2>&1 \
        || { echo "FAIL: host cc 构建失败（见 $OUT/host-stage0-build.log）"; exit 2; }

    cp "$SRC" "$BIND/CC.C" || { echo "FAIL: 拷贝源码到 bind 目录失败"; exit 2; }

    # stage 1: 旧编译器编新源码 -> NEW2
    H2="$BIND/bin/CC2.CE"
    "$HOSTCC" "$BIND/CC.C" "$H2" >"$OUT/host-stage1.log" 2>&1
    s1rc=$?
    if [ "$s1rc" -ne 0 ] || [ ! -s "$H2" ]; then
        echo "FAIL: stage1 未产出 CC2.CE（rc=$s1rc，见 $OUT/host-stage1.log）"; exit 1
    fi

    # stage 2: NEW2 再编同一份源码 -> NEW3（ce_native32，客人态 32 位镜像）
    H3="$BIND/bin/CC3.CE"
    "$RUNNER" --root "$BIND" "$H2" /CC.C /BIN/CC3.CE >"$OUT/host-stage2.log" 2>&1
    s2rc=$?
    if [ "$s2rc" -ne 0 ] || [ ! -s "$H3" ]; then
        echo "FAIL: stage2 未产出 CC3.CE（rc=$s2rc，见 $OUT/host-stage2.log）"; exit 1
    fi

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

    size_of()  { wc -c < "$1" | tr -d ' '; }
    md5_of()   { md5sum "$1" | awk '{print $1}'; }
    sha_of()   { sha256sum "$1" | awk '{print $1}'; }
    S2=$(size_of "$H2"); M2=$(md5_of "$H2"); H2S=$(sha_of "$H2")
    S3=$(size_of "$H3"); M3=$(md5_of "$H3"); H3S=$(sha_of "$H3")

    echo
    echo "== host fixed-point comparison =="
    echo "stage1 (NEW2): $H2  size=$S2  md5=$M2  sha256=$H2S"
    echo "stage2 (NEW3): $H3  size=$S3  md5=$M3  sha256=$H3S"
    echo "source: ${sb1:-?} B / ${tk1:-?} tokens; code ${co1:-?} / data ${da1:-?} B"

    FAIL=0
    [ "$S2" = "$S3" ] || { echo "FAIL: 大小不一致 ($S2 != $S3)"; FAIL=1; }
    [ "$M2" = "$M3" ] || { echo "FAIL: md5 不一致 ($M2 != $M3)"; FAIL=1; }
    [ "$H2S" = "$H3S" ] || { echo "FAIL: sha256 不一致"; FAIL=1; }
    if ! cmp -s "$H2" "$H3"; then echo "FAIL: 字节级比对不一致"; FAIL=1; fi

    if [ "$FAIL" -ne 0 ]; then
        echo
        "$PY" "$REPO/tools/ce_diff.py" "$H2" "$H3" \
            --code-a "${co1:-0}" --code-b "${co2:-0}" \
            | tee "$OUT/host-diff.txt"
        echo "FAIL: 宿主链路固定点不成立（CC2 != CC3，定位见 $OUT/host-diff.txt）"
        VERDICT="FAIL"
    else
        VERDICT="PASS"
        echo "PASS: CC2 == CC3（大小 / md5 / sha256 / 字节级全一致，宿主固定点成立）"
    fi

    {
        echo "timestamp: $(date -Is)"
        echo "mode: host shim chain (no QEMU, no ISO)"
        echo "host gcc: $GCC_VER"
        echo "python: $($PY -V 2>&1)"
        echo "source: $SRC"
        echo "stage1 log: $OUT/host-stage1.log"
        echo "stage2 log: $OUT/host-stage2.log"
        echo "source bytes: $sb1 (stage2 $sb2)"
        echo "tokens: $tk1 (stage2 $tk2)"
        echo "code/data: $co1/$da1 (stage2 $co2/$da2)"
        echo "CC2: $H2"
        echo "  size=$S2 md5=$M2 sha256=$H2S"
        echo "CC3: $H3"
        echo "  size=$S3 md5=$M3 sha256=$H3S"
        echo "verdict: $VERDICT"
        echo "reference baseline (2026-12-11-2128-union, 仅对照不判据):"
        echo "  md5=$REF_MD5 size=$REF_SIZE"
    } >"$EVID"
    echo "evidence: $EVID"

    [ "$FAIL" -eq 0 ] && exit 0
    exit 1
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
        echo "        -serial telnet:127.0.0.1:$QPORT,server,nowait"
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
    REPO=$(cd "$(dirname "$0")/.." && pwd)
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

REPO=$(cd "$(dirname "$0")/.." && pwd)
SRC="${SRC:-$REPO/kernel_v25/extapp/cc.c}"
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

size_of() { wc -c < "$1" | tr -d ' '; }
md5_of() {
    if [ "$MD5_BIN" = "md5sum" ]; then
        md5sum "$1" | awk '{print $1}'
    else
        md5 -q "$1"
    fi
}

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
