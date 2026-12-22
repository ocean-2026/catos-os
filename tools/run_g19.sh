#!/bin/sh
# v2.92.2 全量 21 门分片回归 g19 (catos-v2.92.2.iso 12,847,104 B sha256 1ccfe142… 载荷 072a9870…)
# 改进: 每片独立 setsid 会话 + 独立日志 + trap 记录退出码; 断点续跑(.ok 标记); 已死分片可重复执行本脚本续跑
cd /home/user/Doubao/chats/38453665424926722/CatOs || exit 1
export PATH=/home/user/bin:$PATH
OUT=artifacts/gate/g19
mkdir -p "$OUT"
cp -f artifacts/delivery/catos-v2.92.2.iso kernel_v25/catos.iso

run_shard() {
    name=$1; gates=$2; budget=${3:-14}
    if [ -f "$OUT/.ok-$name" ]; then echo "=== SKIP $name (already ok) $(date +%H:%M:%S)" >> "$OUT/runner.log"; return 0; fi
    echo "=== shard $name [$gates] start $(date +%H:%M:%S)" >> "$OUT/runner.log"
    cat > "$OUT/.shard-$name.sh" <<INNER
#!/bin/sh
cd /home/user/Doubao/chats/38453665424926722/CatOs
export PATH=/home/user/bin:\$PATH
trap 'echo "EXIT rc=\$? \$(date +%H:%M:%S)" >> "$OUT/shard-$name.log"' EXIT
set -e
INNER
    if [ -n "$4" ]; then
        echo "export PIXEL_GROUPS=\"$4\"" >> "$OUT/.shard-$name.sh"
    fi
    echo "sh tools/qemu_window.sh run \"g19-$name\" \"$budget\" -- sh tools/gate_all.sh --no-build --subset \"$gates\" --out \"$OUT\" >> \"$OUT/shard-$name.log\" 2>&1" >> "$OUT/.shard-$name.sh"
    echo "rc=\$?" >> "$OUT/.shard-$name.sh"
    # 独立会话运行, driver 等待该分片完成(轮询 pid)
    setsid sh "$OUT/.shard-$name.sh" >/dev/null 2>&1 < /dev/null &
    spid=$!
    wait $spid; rc=$?
    rc=1
    grep -q '^EXIT rc=0 ' "$OUT/shard-$name.log" 2>/dev/null && rc=0
    if [ "$gates" = "pixel" ]; then
        # pixel.log 可能被后一片覆写: 仅当本片日志(或共享 pixel.log)含全部本次组 PASS 才记 ok
        rc=0
        for g in $4; do
            awk -v g="--- pixel group=$g" 'BEGIN{f=0;ok=0} $0==g{f=1;next} /^--- pixel group=/{f=0} f&&/^RESULT=PASS/{ok=1} END{exit ok?0:1}' "$OUT/pixel.log" 2>/dev/null || rc=1
        done
    fi
    echo "=== shard $name rc=$rc end $(date +%H:%M:%S)" >> "$OUT/runner.log"
    [ "$rc" -eq 0 ] && touch "$OUT/.ok-$name"
    return $rc
}

run_shard ce "ce" 14
run_shard pixel-a "pixel" 22 "dark dots dots-hc"
run_shard pixel-b "pixel" 20 "dots-term tbar-keys dlg corner"
run_shard pixel-c "pixel" 16 "st-grow im-grow br-grow"
run_shard e3-vprobe "e3 vprobe" 14
run_shard small1 "locktest drag dedup kinds" 20
run_shard stack1 "stack-stack stack-region stack-flip stack-ztwo" 26
run_shard stack2 "stack-window stack-menu link smp" 26
run_shard audio-net "netproof playwav playedge" 20
run_shard anim-login "animcontent bootlogin" 18

if [ ! -f "$OUT/.ok-install-boot" ]; then
    echo "=== install-boot r1 start $(date +%H:%M:%S)" >> "$OUT/runner.log"
    cat > "$OUT/.shard-install-boot.sh" <<INNER
#!/bin/sh
cd /home/user/Doubao/chats/38453665424926722/CatOs
trap 'echo "EXIT rc=\$? \$(date +%H:%M:%S)" >> "$OUT/shard-install-boot.log"' EXIT
sh tools/gate_install_boot.sh --no-build --out "$OUT/install-boot" >> "$OUT/shard-install-boot.log" 2>&1
INNER
    setsid sh "$OUT/.shard-install-boot.sh" >/dev/null 2>&1 < /dev/null &
    spid=$!; wait $spid; rc=$?
    echo "=== install-boot r1 rc=$rc end $(date +%H:%M:%S)" >> "$OUT/runner.log"
    [ "$rc" -eq 0 ] && touch "$OUT/.ok-install-boot"
fi

echo "=== finalize $(date +%H:%M:%S)" >> "$OUT/runner.log"
sh tools/gate_all.sh --finalize --out "$OUT" >> "$OUT/runner.log" 2>&1
echo "=== finalize rc=$? $(date +%H:%M:%S)" >> "$OUT/runner.log"
echo "ALL_DONE $(date +%H:%M:%S)" >> "$OUT/runner.log"
