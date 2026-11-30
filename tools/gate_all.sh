#!/bin/sh
# 六门禁单一入口（P5 §4.2 落地）：先构建，把 kernel.pe 的 sha256 写进每份门禁日志首行，
# 收尾断言六份日志的 sha 与最终 kernel.pe 一致 —— 让"最终 ISO 是否被门禁验证过"
# 从人的记性变成文件的事实，杜绝"门禁跑在等价构建、最终 ISO 只复跑 pixel"。
#
# 用法：
#   sh tools/gate_all.sh            # 构建 + 跑全部门禁
#   sh tools/gate_all.sh --no-build # 不构建，只跑门禁（用现有 kernel.pe）
#
# 产物：artifacts/gate/<YYYYmmdd-HHMMSS>/{sha.txt,e3.log,vprobe.log,pixel.log,drag.log,
#        stack-<group>.log,dedup.log,link.log,SUMMARY.txt}
# 退出码：0 = 全绿且 sha 一致；非 0 = 有门禁红、缺失或 sha 不一致。

set -u
REPO=$(cd "$(dirname "$0")/.." && pwd)
K=$REPO/kernel_v25
ISO=$K/catos.iso
PE=$K/build/kernel.pe
PATH=/home/user/bin:$PATH
export PATH

DO_BUILD=1
[ "${1:-}" = "--no-build" ] && DO_BUILD=0

TS=$(date +%Y%m%d-%H%M%S)
OUT=$REPO/artifacts/gate/$TS
mkdir -p "$OUT"

if [ "$DO_BUILD" = "1" ]; then
    # 暖树陷阱：清掉 0 字节 ce_app.o / 旧 exe，否则 ce_main not at image offset 0
    rm -f "$REPO"/extapp/build/*.o "$REPO"/extapp/build/*.exe \
          "$REPO"/extapp/build/*.bin "$REPO"/extapp/build/*.nobss.exe \
          "$REPO"/extapp/bin/demo.ce 2>/dev/null
    ( cd "$K" && sh build.sh iso ) > "$OUT/build.log" 2>&1
    if [ $? -ne 0 ]; then
        echo "FAIL: build" | tee "$OUT/SUMMARY.txt"
        exit 1
    fi
fi

if [ ! -f "$PE" ]; then
    echo "FAIL: missing $PE" | tee "$OUT/SUMMARY.txt"
    exit 1
fi
SHA=$(sha256sum "$PE" | cut -d' ' -f1)
echo "$SHA  $PE" > "$OUT/sha.txt"
echo "$SHA  $ISO" >> "$OUT/sha.txt"
sha256sum "$ISO" >> "$OUT/sha.txt" 2>/dev/null

# 每份日志首行写 sha：后续核对只看第一行
stamp() {
    printf 'SHA256 %s  %s  %s\n' "$SHA" "$1" "$(date +%H:%M:%S)" > "$OUT/$1.log"
}

FAILS=""
run() {  # run <logname> <cmd...>
    name=$1; shift
    stamp "$name"
    "$@" >> "$OUT/$name.log" 2>&1
    rc=$?
    if [ "$rc" -eq 0 ]; then
        echo "GREEN $name"
    else
        echo "RED   $name (rc=$rc)"
        FAILS="$FAILS $name"
    fi
}

cd "$REPO" || exit 1

run e3      python3 tests/e3_regress.py "$ISO"
run vprobe  python3 tests/vprobe_regress.py "$ISO"
run pixel   python3 tests/gui_pixel_regress.py "$ISO"
run drag    python3 tests/gui_drag_probe.py
run dedup   python3 tests/gui_taskbar_dedup.py "$ISO"
# stack 必须分组跑：整篇 all 容易超过单命令上限；分组时其余组是 SKIP（rc=2），
# 故加 --allow-skip 放行，再单独断言本组摘要必须是 GREEN —— 两道都要过。
for g in stack region flip ztwo window menu; do
    stamp "stack-$g"
    ( cd "$REPO" && python3 tests/gui_stack_gate.py "$g" --allow-skip ) >> "$OUT/stack-$g.log" 2>&1
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "RED   stack-$g (rc=$rc)"
        FAILS="$FAILS stack-$g"
    else
        # 该组的 SUMMARY 里：本组必须 GREEN，其余组应为 SKIP，且不许出现 RED
        sum=$(grep -m1 '== SUMMARY:' "$OUT/stack-$g.log")
        case "$sum" in
            *"=RED"*)   echo "RED   stack-$g (摘要含 RED)"; FAILS="$FAILS stack-$g-red";;
            *"=GREEN"*) echo "GREEN stack-$g";;
            *)          echo "RED   stack-$g (无 GREEN 摘要)"; FAILS="$FAILS stack-$g-nogreen";;
        esac
    fi
done
run link    python3 "$K/tools/check_link_layout.py" "$PE" --strict

# 收尾断言：每份门禁日志首行 sha 必须与最终 kernel.pe 一致
NLOG=0
for f in "$OUT"/*.log; do
    case "$f" in */build.log) continue;; esac
    first=$(head -1 "$f")
    case "$first" in
        "SHA256 $SHA "*) NLOG=$((NLOG + 1));;
        *) echo "STALE $(basename "$f"): $first"; FAILS="$FAILS stale:$(basename "$f")";;
    esac
done

{
    echo "gate_all $TS"
    echo "kernel.pe sha256 = $SHA"
    echo "logs verified   = $NLOG"
    if [ -z "$FAILS" ]; then echo "RESULT = GREEN"; else echo "RESULT = RED:$FAILS"; fi
} | tee "$OUT/SUMMARY.txt"

[ -z "$FAILS" ] || exit 1
exit 0
