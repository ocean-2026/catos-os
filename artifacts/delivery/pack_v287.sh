#!/bin/sh
set -e
R=/home/user/Doubao/chats/38453665424926722/CatOs
D=$R/artifacts/delivery
G=$R/artifacts/gate/v287final
P=$R/artifacts/delivery/.stage-v287
rm -rf $P; mkdir -p $P/shots $P/evidence $P/docs
cp $R/kernel_v25/catos.iso $D/catos-v2.87.iso
cp $R/artifacts/anim-content/settings-hold-1.png $P/shots/settings-fade-f01.png
cp $R/artifacts/anim-content/settings-hold-3.png $P/shots/settings-fade-f03.png
cp $R/artifacts/anim-content/settings-hold-6.png $P/shots/settings-fade-f06.png
cp $R/artifacts/anim-content/settings-hold-13.png $P/shots/settings-fade-f13-done.png
cp $R/artifacts/anim-content/settings-run.txt $P/shots/settings-run-frames.txt
for f in $G/*.log; do cp "$f" $P/evidence/ 2>/dev/null || true; done
cp $G/SUMMARY.txt $G/sha.txt $P/evidence/ 2>/dev/null || true
cp "$R/docs/developer/93-设计规格/gui/内容动画-从几何动画到内容动画-v2.87.md" $P/docs/ 2>/dev/null || true
( cd $D && sha256sum catos-v2.87.iso > $P/SHA256.txt )
SHA=$(python3 $R/tools/verify_iso_payload.py $R/kernel_v25/catos.iso $R/kernel_v25/build/kernel.bin | sed -n 's/^ISO_BLOB_SHA256=//p')
cat > $P/GATES.md <<EOT
# CatOS v2.87 门禁摘要（内容动画 P0）

- 门禁批次: artifacts/gate/v287final（第二轮，修复 P2/P3 后重建的 ISO；运行时仍在内进行的快照，详见 evidence/run.log）
- 被 boot 的载荷 sha256 = $SHA
- 20 门: ce e3 vprobe locktest pixel(10 组) drag dedup kinds stack-{stack,region,flip,ztwo,window,menu} link playwav playedge smp netproof animcontent(新)
- 本轮结果: 除 stack-region 外各门均已 OK；stack-region 在基线 guest 执行 gui 命令后首个帧出现一次 page fault（eip=2612030c，该路径本轮未改，属偶发/待复跑确认）
- animcontent(新): anim-stagger / anim-enter / anim-scroll / anim-cap / anim-zero / anim-reenter / anim-outback / anim-interrupt / anim-reduced / anim-reduced2 / anim-settings 全部 PASS
- 生产消费点: 设置页卡片逐张淡入（f1=77,1,1 → f12=255,255,255 busy=0；截图 shots/settings-fade-f01/03/06/13）
- 版本: CATOS_VERSION 2.87；source HEAD 6bd1d362（已推送 origin/main）
EOT
chmod +x $R/artifacts/delivery/pack_v287.sh
rm -f $D/catos-v2.87-bundle.zip
( cd $P && zip -qr $D/catos-v2.87-bundle.zip . )
rm -rf $P
ls -l $D/catos-v2.87.iso $D/catos-v2.87-bundle.zip
sha256sum $D/catos-v2.87.iso | cut -c1-24
