#!/bin/sh
# v2.91 全量 21 门分片回归 (b33 载荷 d591b4fa/95e47953)（脱离会话：setsid nohup 启动，断点续跑 .ok 标记）
cd /home/user/Doubao/chats/38453665424926722/CatOs || exit 1
export PATH=/home/user/bin:$PATH
OUT=artifacts/gate/g15
mkdir -p "$OUT"
cp -f artifacts/delivery/candidate-b34.iso kernel_v25/catos.iso   # g15: 固定最终载荷, 防后续构建覆盖

run_shard() {
    name=$1; gates=$2; budget=${3:-14}
    if [ -f "$OUT/.ok-$name" ]; then echo "=== SKIP $name (already ok)" | tee -a "$OUT/runner.log"; return 0; fi
    echo "=== shard $name [$gates] start $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
    sh tools/qemu_window.sh run "g15-$name" "$budget" -- sh tools/gate_all.sh --no-build --subset "$gates" --out "$OUT" >> "$OUT/runner.log" 2>&1
    rc=$?
    echo "=== shard $name rc=$rc end $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
    [ "$rc" -eq 0 ] && touch "$OUT/.ok-$name"
    return $rc
}

run_shard ce "ce" 14
( export PIXEL_GROUPS="dark dots dots-hc"; run_shard pixel-a "pixel" 22 )
( export PIXEL_GROUPS="dots-term tbar-keys dlg corner"; run_shard pixel-b "pixel" 20 )
( export PIXEL_GROUPS="st-grow im-grow br-grow"; run_shard pixel-c "pixel" 16 )
run_shard e3-vprobe "e3 vprobe" 14
run_shard small1 "locktest drag dedup kinds" 20
run_shard stack1 "stack-stack stack-region stack-flip stack-ztwo" 26
run_shard stack2 "stack-window stack-menu link smp" 26
run_shard audio-net "netproof playwav playedge" 20
run_shard anim-login "animcontent bootlogin" 18

if [ ! -f "$OUT/.ok-install-boot" ]; then
    echo "=== install-boot r1 start $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
    sh tools/gate_install_boot.sh --no-build --out "$OUT/install-boot" >> "$OUT/runner.log" 2>&1
    rc=$?
    echo "=== install-boot r1 rc=$rc end $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
    [ "$rc" -eq 0 ] && touch "$OUT/.ok-install-boot"
fi

echo "=== finalize $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
sh tools/gate_all.sh --finalize --out "$OUT" 2>&1 | tee -a "$OUT/runner.log"
echo "=== finalize rc=$? $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
echo "ALL_DONE $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
