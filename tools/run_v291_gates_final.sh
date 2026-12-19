#!/bin/sh
# v2.91 全量 21 门分片回归（脱离会话：setsid nohup 启动，断点续跑 .ok 标记）
cd /home/user/Doubao/chats/38453665424926722/CatOs || exit 1
export PATH=/home/user/bin:$PATH
OUT=artifacts/gate/v291final5
mkdir -p "$OUT"

run_shard() {
    name=$1; gates=$2
    if [ -f "$OUT/.ok-$name" ]; then echo "=== SKIP $name (already ok)" | tee -a "$OUT/runner.log"; return 0; fi
    echo "=== shard $name [$gates] start $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
    sh tools/qemu_window.sh run "v291-$name" 14 -- sh tools/gate_all.sh --no-build --subset "$gates" --out "$OUT" >> "$OUT/runner.log" 2>&1
    rc=$?
    echo "=== shard $name rc=$rc end $(date +%H:%M:%S)" | tee -a "$OUT/runner.log"
    [ "$rc" -eq 0 ] && touch "$OUT/.ok-$name"
    return $rc
}

run_shard ce "ce"
run_shard pixel "pixel"
run_shard e3-vprobe "e3 vprobe"
run_shard small1 "locktest drag dedup kinds"
run_shard stack1 "stack-stack stack-region stack-flip stack-ztwo"
run_shard stack2 "stack-window stack-menu link smp"
run_shard audio-net "netproof playwav playedge"
run_shard anim-login "animcontent bootlogin"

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
