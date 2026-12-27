#!/bin/sh
# 门禁单一入口（P5 §4.2 落地，v2.88 起共 21 门）：先构建，把 kernel.pe 的 sha256 写进
# 每份门禁日志首行，收尾断言全部日志的 sha 与最终 kernel.pe 一致 —— 让"最终 ISO 是否
# 被门禁验证过"从人的记性变成文件的事实，杜绝"门禁跑在等价构建、最终 ISO 只复跑 pixel"。
#
# 21 门：ce e3 vprobe locktest pixel drag dedup kinds stack-{stack,region,flip,ztwo,window,
#        menu} link playwav playedge smp netproof animcontent bootlogin（playwav/playedge 音频、smp 多核、
#        netproof 网络各有独立门；playedge 专测 AC97 重采样与 WAV 截断判红路径；
#        animcontent = v2.87 内容动画门：stagger/ENTER/scroll/cap/zero/reenter + 3 条旧动画回归；
#        bootlogin = v2.88 开机动画 + 登录界面门：bootanim run/reduced、login 交互自检、
#        无参 gui 真登录进桌面、带参探针不被拦截）。
#
# 用法：
#   sh tools/gate_all.sh            # 构建 + 跑全部门禁
#   sh tools/gate_all.sh --no-build # 不构建，只跑门禁（用现有 kernel.pe）
#   PARALLEL=2 sh tools/gate_all.sh --no-build --subset "locktest kinds"
#                                   # 仅白名单无状态门后台并行；默认 PARALLEL=1 串行
#
# 产物：artifacts/gate/<YYYYmmdd-HHMMSS>/{sha.txt,e3.log,vprobe.log,pixel.log,drag.log,
#        stack-<group>.log,dedup.log,link.log,SUMMARY.txt}
# 退出码：0 = 全绿且 sha 一致；非 0 = 有门禁红、缺失或 sha 不一致。
#
# ---- 改动 → 门禁映射表（改哪类代码挑哪几门，子集一律 --no-build --subset 复用既有 ISO）----
# 子集门禁不许重复 `build.sh iso`：先用既有 kernel.pe/catos.iso/catos_disk.img 跑点名门；
# 只有全量整轮才在入口先构建。映射（21 门全集见上）：
#
#   改动面                        | 对应门
#   ------------------------------+--------------------------------------------------
#   CE 编译器 / e3 回归 / 基础探针 | ce e3 vprobe
#   内核锁 / 等待队列 / 任务栈     | locktest stack-stack stack-region stack-flip
#                                 | stack-ztwo stack-window stack-menu
#   GUI 内容 / 桌面 / 动画 / 登录  | pixel drag dedup kinds animcontent bootlogin
#   音频（WAV 闭环 / 截断重采样）  | playwav playedge
#   多核 AP 起核                   | smp
#   网络 / link 布局 / notify      | link netproof
#
# ---- 并行审计（v298-efficiency，保守默认串行）-------------------------------------
# PARALLEL=1（默认）：全部门禁串行，判决口径与历史完全一致。
# PARALLEL=2：仅下列无状态门可后台并行（只读 ISO、私有串口/monitor 口、不挂共享盘、
#             无音频/网络/多核占用）；其余门先 drain 回收后台门再串行。核数 <2 或可用
#             内存 <640 MiB 时自动回退 PARALLEL=1。逐探针只读/共享状态分类见
#             artifacts/review/v298-efficiency/REPORT.md §并行审计。
#   可并行白名单：link（宿主侧 PE 布局检查，不起客户机）locktest kinds dedup drag
#   保持串行：ce e3 vprobe pixel stack-* playwav playedge smp netproof animcontent bootlogin

set -u
REPO=$(cd "$(dirname "$0")/.." && pwd)
K=$REPO/kernel_v25
ISO=$K/catos.iso
PE=$K/build/kernel.pe
DISK=$K/catos_disk.img
PATH=/home/user/bin:$PATH
export PATH

DO_BUILD=1
FINALIZE=0
OUT_OVERRIDE=""
SUBSET=""
PARALLEL=${PARALLEL:-1}
while [ $# -gt 0 ]; do
    case "$1" in
        --no-build) DO_BUILD=0;;
        --finalize) FINALIZE=1; DO_BUILD=0;;
        --out) shift; OUT_OVERRIDE="${1:-}";;
        --subset) shift; SUBSET="${1:-}";;
        *) echo "unknown arg: $1"; exit 2;;
    esac
    shift
done

if [ -n "$OUT_OVERRIDE" ]; then
    OUT=$OUT_OVERRIDE
    mkdir -p "$OUT"
    TS=$(basename "$OUT")
else
    TS=$(date +%Y%m%d-%H%M%S)
    OUT=$REPO/artifacts/gate/$TS
    mkdir -p "$OUT"
fi
DONE=0
trap '[ "$DONE" = "1" ] || echo "RESULT = ABORTED (未跑完，日志不构成通过结论)" >> "$OUT/SUMMARY.txt"' EXIT
trap 'exit 130' INT TERM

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

BIN=$K/build/kernel.bin
if [ ! -f "$PE" ] || [ ! -f "$BIN" ] || [ ! -f "$ISO" ]; then
    echo "FAIL: missing $PE / $BIN / $ISO" | tee "$OUT/SUMMARY.txt"
    exit 1
fi

# 事实链：kernel.pe --objcopy--> kernel.bin --append--> catos.iso。
# 只重编 PE 不重做 ISO 时，"PE sha 一致"照样成立，所以 stamp 必须用镜像里
# 实际装的那份载荷的 sha，且要先证"ISO 里就是这份 kernel.bin"。
# 箭头一：kernel.pe --objcopy--> kernel.bin。build.sh 若因暖树没重生成 bin，
# 下面的 bin->iso 比对会拿"旧 bin vs 旧 ISO"照样 MATCH，所以这条必须单独断言。
TMPBIN=/tmp/.gate_kbin.$$
if ! objcopy -O binary "$PE" "$TMPBIN" 2>/dev/null; then
    FAILS="$FAILS objcopy(pe->bin)"
elif ! cmp -s "$TMPBIN" "$BIN"; then
    FAILS="$FAILS bin-stale(build.sh 未随 PE 重生成 kernel.bin)"
fi
rm -f "$TMPBIN"

VERIFY=$(python3 "$REPO/tools/verify_iso_payload.py" "$ISO" "$BIN")
if ! printf '%s\n' "$VERIFY" | grep -q 'RESULT=MATCH'; then
    {
        echo "gate_all $TS"
        echo "FAIL: ISO 内载荷与 build/kernel.bin 不一致（镜像未随 PE 重建）"
        printf '%s\n' "$VERIFY"
    } > "$OUT/SUMMARY.txt"
    DONE=1
    cat "$OUT/SUMMARY.txt"
    exit 1
fi
SHA=$(printf '%s\n' "$VERIFY" | sed -n 's/^ISO_BLOB_SHA256=//p')
{
    echo "# 被 boot 的载荷（catos.iso 内的 kernel.bin）sha256 —— 门禁日志首行的就是它"
    echo "$SHA  $BIN"
    echo "# build 产物 PE sha256（objcopy 之前的中间产物，仅供追溯）"
    sha256sum "$PE"
    echo "# 整镜像 sha256"
    sha256sum "$ISO"
    printf '%s\n' "$VERIFY"
} > "$OUT/sha.txt"

# 每份日志首行写 sha：后续核对只看第一行
stamp() {
    printf 'SHA256 %s  %s  %s\n' "$SHA" "$1" "$(date +%H:%M:%S)" > "$OUT/$1.log"
}

FAILS=""
want() {  # want <gate>：本次只跑 --subset 点名的门禁；未给 subset 则全跑
    # 全集模式：FULLSET_RUN=1 时必须跑所有门；旧条件是 -z（反了），
    # 导致不带 --subset 时 14 门全部 return 1，SUMMARY 只报 missing。
    [ "$FULLSET_RUN" = "1" ] && return 0
    case " $SUBSET " in *" $1 "*) return 0;; esac
    return 1
}
# ---- 并行调度（v298-efficiency）：默认串行；PARALLEL=2 仅白名单无状态门后台并行 ----
# 资源不足回退：核数 <2 或可用内存 <640 MiB → CONC=1（全串行，与历史口径一致）。
CONC=$PARALLEL
if [ "$CONC" -gt 1 ]; then
    NP=$(nproc 2>/dev/null || echo 1)
    [ "$NP" -lt 2 ] && CONC=1
    AMEM=$(free -m 2>/dev/null | awk '/Mem:/{print $7}')
    [ -n "$AMEM" ] && [ "$AMEM" -lt 640 ] && CONC=1
fi

# parallel_ok <gate>：只读 ISO、私有串口/monitor 口、无共享盘/音频/网络/多核占用。
parallel_ok() {
    case "$1" in
        link|locktest|kinds|dedup|drag) return 0 ;;
        *) return 1 ;;
    esac
}

RUNNING=0
JOBS="$OUT/.jobs"
: > "$JOBS"

record() {  # record <name> <rc>：GREEN/RED 汇总，RED 写日志自带失败标记
    # 私有变量 rec_name/rec_rc：不得复用全局 name/rc，否则 drain 回收时会污染
    # 后续串行分支读到的门名（v298-batch 并行串门缺陷，见 evidence-1st-parallel/）。
    rec_name=$1; rec_rc=$2
    if [ "$rec_rc" -eq 0 ]; then
        echo "GREEN $rec_name"
    else
        # 2026-12-10 合并轮：把失败写进日志本身。旧逻辑只把 RED 打到 stdout，
        # ce 这类"脚本内部打印 PASS 片段 + 退出码 1"的门（A11 pipe-abuse C5）
        # 在 --finalize 的内容校验里看不见 → 假绿。日志必须自带失败标记。
        { echo "RESULT=FAIL"; echo "gate $rec_name rc=$rec_rc"; } >> "$OUT/$rec_name.log"
        echo "RED   $rec_name (rc=$rec_rc)"
        FAILS="$FAILS $rec_name"
    fi
}

run() {  # run <logname> <secs> <cmd...>：串行执行 + 即时汇总
    run_name=$1; run_secs=$2; shift 2
    stamp "$run_name"
    timeout -k 5 "$run_secs" "$@" >> "$OUT/$run_name.log" 2>&1
    record "$run_name" $?
}

run_async() {  # run_async <logname> <secs> <cmd...>：后台执行，rc 落独立 rc 文件
    async_name=$1; async_secs=$2; shift 2
    stamp "$async_name"
    async_rcfile="$OUT/.rc-$async_name"
    : > "$async_rcfile"
    ( timeout -k 5 "$async_secs" "$@" >> "$OUT/$async_name.log" 2>&1
      echo $? > "$async_rcfile" ) &
    echo "$async_name $async_rcfile" >> "$JOBS"
    RUNNING=$((RUNNING + 1))
}

drain() {  # 回收全部后台门，按作业登记序逐条 record（首行 sha / SUMMARY / logcheck 口径不变）
    if [ "$RUNNING" -gt 0 ]; then
        wait
        while read -r dr_jname dr_jrc; do
            [ -n "$dr_jname" ] || continue
            dr_jrcv=$(cat "$dr_jrc" 2>/dev/null || echo 1)
            record "$dr_jname" "$dr_jrcv"
        done < "$JOBS"
        : > "$JOBS"
        RUNNING=0
    fi
}

gate_simple() {  # gate_simple <name> <secs> <cmd...>：白名单且并发未满 → 后台；否则 drain 串行
    gs_name=$1; gs_secs=$2; shift 2
    if [ "$CONC" -gt 1 ] && parallel_ok "$gs_name" && [ "$RUNNING" -lt "$CONC" ]; then
        run_async "$gs_name" "$gs_secs" "$@"
    else
        drain
        run "$gs_name" "$gs_secs" "$@"
    fi
}

cd "$REPO" || exit 1

# 产物前置检查（2026-12-26）：--no-build 不替你构建，缺 catos_disk.img 时过去是在
# tests/crash_attack.py 里抛 FileNotFoundError（裸 traceback），CI 里不可读、也看不出
# 该补什么。这里在跑任何门之前先点名缺哪个产物，退出码 2（区别于门禁自身 rc=1）。
# --finalize 只做日志核对，不重跑门禁，故不参与本检查。
if [ "$FINALIZE" != "1" ]; then
    MISSING=""
    [ -f "$ISO" ] || MISSING="$MISSING $ISO"
    [ -f "$DISK" ] || MISSING="$MISSING $DISK"
    if [ -n "$MISSING" ]; then
        echo "RED   preflight：缺少产物$MISSING"
        echo "      --no-build 只跑门禁、不构建；先执行 sh build.sh kernel|iso|disk"
        exit 2
    fi
fi

# 校验器自测（Bug A 的反向自测）：喂"中间 FAIL、末尾 PASS"的假日志必须判红。
# 这条自己红了 = 日志校验器坏了 → 门禁整体不可信，直接记红，不再往下判绿。
if ! python3 tests/gate_logcheck_selftest.py > "$OUT/logcheck-selftest.log" 2>&1; then
    echo "RED   logcheck-selftest（校验器自测失败，见 logcheck-selftest.log）"
    FAILS="$FAILS logcheck-selftest"
else
    echo "GREEN logcheck-selftest"
fi

# 分片跑：VM 有周期性重启（~10 分钟），整轮 11 分钟跑不完会被连坐清掉。
# --subset 只跑点名门禁，日志写进 --out 指定的同一目录；最后由 --finalize 统一断言。
# --finalize 只做核对：不能再把所有门禁跑一遍（旧逻辑会因 SUBSET 为空
# 把 FULLSET_RUN 置 1，finalize 变成第二次全量跑，VM 重启时直接 143）。
FULLSET_RUN=0
if [ "$FINALIZE" != "1" ] && [ -z "$SUBSET" ]; then FULLSET_RUN=1; fi

# ce 门 = 单源检查 + J8 N2/N4(A11 管道 24s + A16 坏 PE 124s)
#         + J8 N5(坏 FAT 链全卷 fsck，约 100s)
want ce      && gate_simple ce     600  python3 tests/ce_gate.py "$ISO" "$OUT/ce-j8"
# v2.83.19：ISO 默认条目改成安装向导后，文本门禁要先等 IB:ui-open 再 Esc+Enter
# 退出向导回 shell（约 +35 s 墙钟），120 s 会把正常流程判成超时，故放宽到 260 s。
want e3 && gate_simple e3      260 python3 tests/e3_regress.py "$ISO"
# v2.83 R16 P1：1024x768 下引导+format+10 例比 800x600 更慢，240s 会误报超时；
# 实测手动 10/10 用时 >240s，故放宽到 420s（判据不变，只放宽墙钟）。
want vprobe && gate_simple vprobe  420 python3 tests/vprobe_regress.py "$ISO"
# J7: mutex/waitqueue 探针（四条判据 LK: 行，kernel 内置命令 locktest）
want locktest && gate_simple locktest 300 python3 tests/locktest_probe.py "$ISO"
# pixel 门 = 桌面 golden 断言（dark 组）+ 标题条三色圆点采样断言（dots / dots-hc）。
# dots 用像素量几何（直径 16±1、圆心距 20±1、右缘留白 8..10、三色落点），不靠 golden；
# dots-hc 断言 HC 下"中心空 + 描边在 + 圆/方/菱三形状"。任一红则 pixel 门红。
drain  # pixel 为有状态门（共享 scratch 样本盘 + 断点续跑态），先回收后台门
if want pixel; then
    # v2.91.1: 断点续跑——已在本 OUT 的 pixel.log 里 RESULT=PASS 的组跳过（断言不变），
    # 适配宿主环境周期性清理长进程、单分片无法连续跑满 15 分钟的现状。
    if [ -s "$OUT/pixel.log" ] && head -1 "$OUT/pixel.log" | grep -q "^SHA256 $SHA "; then
        :   # 续跑：保留已累积的组结果，不截断
    else
        stamp pixel
    fi
    touch "$OUT/.pixel-resume"
    pixel_rc=0
    # v2.91.1: 允许用 PIXEL_GROUPS 把 pixel 拆成更短分片（默认仍跑全组）
    for pg in ${PIXEL_GROUPS:-dark dots dots-hc dots-term tbar-keys dlg corner st-grow im-grow br-grow}; do
        echo "--- pixel group=$pg start $(date +%H:%M:%S)" >> "$OUT/pixel.log"
        if grep -q "^--- pixel group=$pg" "$OUT/pixel.log" 2>/dev/null && \
           awk -v g="--- pixel group=$pg" '$0==g{f=1;next} /^--- pixel group=/{f=0} f&&/^RESULT=PASS/{ok=1} END{exit ok?0:1}' "$OUT/pixel.log"; then
            echo "--- pixel group=$pg (resume: already PASS, skipped)" >> "$OUT/pixel.log"
            continue
        fi
        echo "--- pixel group=$pg" >> "$OUT/pixel.log"
        timeout -k 5 ${PIXEL_GROUP_TIMEOUT:-260} python3 tests/gui_pixel_regress.py "$ISO" --group "$pg" >> "$OUT/pixel.log" 2>&1 || pixel_rc=1
        echo "--- pixel group=$pg end rc=$? $(date +%H:%M:%S)" >> "$OUT/pixel.log"
    done
    if [ "$pixel_rc" -eq 0 ]; then echo "GREEN pixel"; else
        echo "RED   pixel"; FAILS="$FAILS pixel"; fi
    # 二道：不看退出码，直接扫 pixel.log 全部 RESULT 行。
    # 分组跑者只认最后一段是假绿的根因，中间某组 FAIL 必须点名。
    if ! python3 tools/gate_logcheck.py "$OUT" --quiet > "$OUT/.logcheck" 2>&1; then
        bad=$(head -6 "$OUT/.logcheck" | tr '\n' ' ')
        echo "RED   pixel(内容) $bad"
        FAILS="$FAILS pixel-content"
    fi
fi
want drag && gate_simple drag    240 python3 tests/gui_drag_probe.py
want dedup && gate_simple dedup   240 python3 tests/gui_taskbar_dedup.py "$ISO"
want kinds && gate_simple kinds   240 python3 tests/gui_kinds_probe.py "$ISO"
# stack 必须分组跑：整篇 all 容易超过单命令上限；分组时其余组是 SKIP（rc=2），
# 故加 --allow-skip 放行，再单独断言本组摘要必须是 GREEN —— 两道都要过。
drain  # stack-* 端口族 4701-4709 跨组共享，整组串行
for g in stack region flip ztwo window menu; do
    want "stack-$g" || continue
    stamp "stack-$g"
    # 单组硬超时：某组挂死变成 RED 而不是把整轮拖到没有结论
    ( cd "$REPO" && timeout -k 5 300 python3 tests/gui_stack_gate.py "$g" --allow-skip ) >> "$OUT/stack-$g.log" 2>&1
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
want link && gate_simple link     90 python3 "$K/tools/check_link_layout.py" "$PE" --strict
# v2.86/v2.87 新增三门：音频 WAV 闭环 / SMP AP 起核 / net-proof 实测
want playwav  && gate_simple playwav  300 python3 tests/play_wav_gate.py
want playedge && gate_simple playedge 300 python3 tests/play_wav_edge_gate.py
want smp      && gate_simple smp      200 python3 tests/smp_gate.py
want netproof && gate_simple netproof 200 python3 tests/net_proof_gate.py
# v2.87：内容动画门（逐子 stagger / ENTER 起点 / OVF_SCROLL 偏移 / 槽上限 / 零开销 / 幂等）
want animcontent && gate_simple animcontent 320 python3 tests/anim_content_gate.py
# v2.88：开机动画 + 登录界面门（逐帧 pct/alpha、reduced 降级、登录交互自检、
# 无参 gui 真登录进桌面、带参探针不拦截）
want bootlogin && gate_simple bootlogin 260 python3 tests/boot_login_gate.py
drain  # 收尾回收全部后台门，再进 PARTIAL/finalize 判决

# 分片模式：在收尾断言之前退出——PARTIAL 永不构成通过结论，也不做 14 门点名
if [ "$FINALIZE" != "1" ] && [ "$FULLSET_RUN" != "1" ]; then
    DONE=1
    echo "PARTIAL gate_all $TS gates=[$SUBSET]"
    if [ -z "$FAILS" ]; then echo "PARTIAL = GREEN(本片)"; exit 0; fi
    echo "PARTIAL = RED:$FAILS"; exit 1
fi

# 收尾断言（整轮或 --finalize 才做）：每份门禁日志首行 sha 必须与"镜像里实际被 boot 的载荷"sha 一致
# 点名核对（不是只数个数）：每个门禁日志必须存在，且首行 sha 与本次载荷一致。
# 只数总数会放过"e3.log 被换成别的日志"这类偷换。
GATES="ce e3 vprobe locktest pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link playwav playedge smp netproof animcontent bootlogin"
# 份数由 GATES 列表长度推出：加/删门禁只改 GATES 一处，不再手写 EXPECT
# build.log 不算门禁日志，单独判存在
EXPECT=$(echo "$GATES" | wc -w)
NLOG=0
for g in $GATES; do
    f="$OUT/$g.log"
    if [ ! -f "$f" ]; then
        echo "MISSING $g"
        FAILS="$FAILS missing:$g"
        continue
    fi
    if head -1 "$f" | grep -q "SHA256 $SHA "; then
        NLOG=$((NLOG + 1))
    else
        echo "STALE $g: $(head -1 "$f")"
        FAILS="$FAILS stale:$g"
    fi
done
[ "$NLOG" -eq "$EXPECT" ] || FAILS="$FAILS missing-log($NLOG/$EXPECT)"

# 内容校验（Bug A 的根修）：份数和首行 sha 只证明"跑过"，不证明"跑绿"。
# 分片跑时某一片红、之后 --finalize 只数文件 → 假绿。这里扫全部 RESULT 行。
LCERRS=""
if ! python3 tools/gate_logcheck.py "$OUT" --quiet > "$OUT/.logcheck" 2>&1; then
    LCERRS=$(head -12 "$OUT/.logcheck" | tr '\n' ' ')
    FAILS="$FAILS logcontent:[$LCERRS]"
else
    LCERRS="OK"
fi
# 构建产物单独判：别把"构建有没有跑"混进门禁日志的计数里
if [ "$DO_BUILD" = "1" ]; then
    [ -s "$OUT/build.log" ] || FAILS="$FAILS missing:build"
elif [ "$FINALIZE" = "1" ]; then
    [ -s "$OUT/build.log" ] || FAILS="$FAILS missing:build"
fi

# T-33 第 15 门 install-boot：只在整轮全量里跑；不计入 14/14，单独报
# GREEN/RED/NOT_RUN。连续两轮稳定绿之后才谈并入总数（此处刻意不改 EXPECT）。
IB_RESULT="NOT_RUN"
if [ "$FULLSET_RUN" = "1" ]; then
    sh "$REPO/tools/gate_install_boot.sh" --no-build --out "$OUT/install-boot" \
        > "$OUT/install-boot.run.log" 2>&1
    if [ -f "$OUT/install-boot/install-boot.log" ]; then
        IB_RESULT=$(grep -m1 '^install-boot = ' "$OUT/install-boot/install-boot.log" \
                    | sed 's/^install-boot = //')
        [ -n "$IB_RESULT" ] || IB_RESULT="NOT_RUN"
    fi
fi

DONE=1
# L5: 记录本门禁跑在哪棵树上——HEAD 提交 + 工作树脏/净摘要，便于事后自证
# 门禁构建的就是这棵工作树的源码。
GIT_HEAD=$(git rev-parse HEAD 2>/dev/null || echo "unknown")
GIT_PORCELAIN=$(git status --porcelain 2>/dev/null)
GIT_DIRTY=$(printf '%s' "$GIT_PORCELAIN" | grep -c . || true)
{
    echo "gate_all $TS"
    echo "booted payload sha256 = $SHA"
    echo "logs verified   = $NLOG/$EXPECT"
    echo "log content     = $LCERRS"
    PIXSUM="all groups PASS"
    case "$LCERRS" in *pixel:*) PIXSUM="RED（点名见 logcontent）";; esac
    echo "pixel groups    = $PIXSUM"
    echo "install-boot    = $IB_RESULT  (第15门，默认不计入 $NLOG/$EXPECT；连续两轮稳定绿后再议并入)"
    echo "source HEAD     = $GIT_HEAD"
    if [ "$GIT_DIRTY" -gt 0 ]; then
        echo "work tree       = DIRTY ($GIT_DIRTY uncommitted entry/entries)"
        printf '%s\n' "$GIT_PORCELAIN" | sed 's/^/  | /'
    else
        echo "work tree       = CLEAN"
    fi
    if [ -z "$FAILS" ]; then echo "RESULT = GREEN"; else echo "RESULT = RED:$FAILS"; fi
} | tee "$OUT/SUMMARY.txt"

[ -z "$FAILS" ] || exit 1
exit 0
