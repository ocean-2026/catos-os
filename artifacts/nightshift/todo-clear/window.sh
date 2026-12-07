#!/bin/sh
# window.sh -- todo-clear 线的窗口内四件事，全部走 tools/qemu_window.sh 排队。
#
#   sh artifacts/nightshift/todo-clear/window.sh build      # 重建 + 交付 + 校验（无 QEMU，只有构建）
#   sh artifacts/nightshift/todo-clear/window.sh qregress   # qemu_regress 12/12
#   sh artifacts/nightshift/todo-clear/window.sh otregress  # ot_regress 16/16
#   sh artifacts/nightshift/todo-clear/window.sh uregress   # user_regress + --dump-screen
#
# 一次调用只跑一件事：整轮 14 门/多套件 ≥11 分钟会被 VM 周期重启连坐。
set -u
K=kernel_v25
OUT=artifacts/nightshift/todo-clear
mkdir -p "$OUT"
case "${1:-}" in
build)
    set -e
    ( cd "$K" && sh build.sh iso ) 2>&1 | tee "$OUT/build.log"
    # 载荷事实链：ISO 里装的必须是刚编出来的这份 kernel.bin
    python3 tools/verify_iso_payload.py "$K/catos.iso" "$K/build/kernel.bin" \
        | tee "$OUT/verify-payload.txt"
    grep -q "RESULT=MATCH" "$OUT/verify-payload.txt"
    # fwprobe 进镜像：内嵌表命中 + CE 产物存在
    grep -q fwprobe "$K/src/builtin_apps.inc"
    test -s "$K/extapp/bin/fwprobe.ce"
    # 旧交付件归档，新件按 catos-v2.83.iso 落仓库根
    mkdir -p artifacts/delivery/prev
    if [ -f catos-v2.83.iso ]; then
        mv catos-v2.83.iso "artifacts/delivery/prev/catos-v2.83-prev-$(date +%Y%m%d-%H%M).iso"
    fi
    cp "$K/catos.iso" catos-v2.83.iso
    sha256sum catos-v2.83.iso "$K/build/kernel.bin" | tee "$OUT/sha256.txt"
    ls -l catos-v2.83.iso
    ;;
qregress)
    # `| tee` hands back tee's status, not the suite's: a red run was booked
    # green that way.  Run, keep the rc, then show the log.
    python3 tests/qemu_regress.py "$K/catos.iso" --port 4481 > "$OUT/qemu-regress.log" 2>&1
    RC=$?; cat "$OUT/qemu-regress.log"; exit $RC
    ;;
otregress)
    # ot_regress 不吃位置参数，端口/ISO 都在脚本内固定（kernel_v25/catos.iso）
    python3 tests/ot_regress.py --dump-screen "$OUT/ot-frames" > "$OUT/ot-regress.log" 2>&1
    RC=$?; cat "$OUT/ot-regress.log"; exit $RC
    ;;
uregress)
    python3 tests/user_regress.py "$K/catos.iso" --port 4483 \
        --dump-screen "$OUT/user-regress-frames" > "$OUT/user-regress.log" 2>&1
    RC=$?; cat "$OUT/user-regress.log"
    python3 tests/ppm2png.py "$OUT/user-regress-frames" 2>&1 | tee "$OUT/frames-index.txt"
    exit $RC
    ;;
serprobe)
    python3 tests/serial_probe.py "$K/catos.iso" --port 4487 > "$OUT/serial-probe.log" 2>&1
    RC=$?; cat "$OUT/serial-probe.log"; exit $RC
    ;;
*)
    echo "usage: $0 {build|qregress|otregress|uregress|serprobe}"; exit 2;;
esac
