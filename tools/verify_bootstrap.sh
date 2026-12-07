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
#
# 退出码: 0 = 固定点成立（cc2==cc3）; 1 = 比对失败/产物缺失/阶段未跑;
#         2 = 参数错误或宿主环境缺工具。

set -u

SRC=""; OUT=""; PORT=""; ISO=""; NO_BUILD=0; DRY_RUN=0; DET=0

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
