#!/bin/sh
set -e
R=/home/user/Doubao/chats/38453665424926722/CatOs
D=$R/artifacts/delivery
G=$R/artifacts/gate/v288final
B=$R/artifacts/boot-login
P=$R/artifacts/delivery/.stage-v288
rm -rf $P; mkdir -p $P/shots $P/evidence $P/docs
cp $R/kernel_v25/catos.iso $D/catos-v2.88.iso
for s in boot-f12 boot-f40 boot-f83 login-idle login-typed login-err desktop-e2e; do
    [ -f $B/$s.png ] && cp $B/$s.png $P/shots/$s.png
done
cp $B/serial.log $P/evidence/boot-login-serial.log 2>/dev/null || true
for f in $G/*.log; do cp "$f" $P/evidence/ 2>/dev/null || true; done
cp $G/SUMMARY.txt $G/sha.txt $P/evidence/ 2>/dev/null || true
cp "$R/docs/developer/93-设计规格/gui/开机动画与登录界面-v2.88.md" $P/docs/ 2>/dev/null || true
( cd $D && sha256sum catos-v2.88.iso > $P/SHA256.txt )
SHA=$(python3 $R/tools/verify_iso_payload.py $R/kernel_v25/catos.iso $R/kernel_v25/build/kernel.bin | sed -n 's/^ISO_BLOB_SHA256=//p')
HEAD=$(cd $R && git rev-parse --short HEAD)
cat > $P/GATES.md <<EOT
# CatOS v2.88 门禁摘要（开机动画 + 登录界面）

- 门禁批次: artifacts/gate/v288final（21 门全量分片 + --finalize 核对）
- 被 boot 的载荷 sha256 = $SHA
- 21 门: ce e3 vprobe locktest pixel(10 组) drag dedup kinds stack-{stack,region,flip,ztwo,window,menu} link playwav playedge smp netproof animcontent bootlogin(新)
- bootlogin(新): bootanim-run / bootanim-reduced / login-run(6 例) / e2e-bare-gui / e2e-esc-console / probe-passthrough 全 PASS
- 适配门禁: stack-region / stack-window / install-boot 按新用户流补一次登录 Enter（等 GUI:login ready → ret → 等 GUI:desktop ready）
- 截图: shots/boot-f12.png（第 12 帧 5%）、boot-f40.png（第 40 帧 42%）、boot-f83.png（终态 100%）、login-idle.png、login-typed.png、login-err.png（错口令提示+shake 中段）、desktop-e2e.png（无参 gui → Enter → 桌面）
- 版本: CATOS_VERSION 2.88；source HEAD $HEAD（已推送 origin/main）
EOT
chmod +x $R/artifacts/delivery/pack_v288.sh
rm -f $D/catos-v2.88-bundle.zip
( cd $P && zip -qr $D/catos-v2.88-bundle.zip . )
rm -rf $P
ls -l $D/catos-v2.88.iso $D/catos-v2.88-bundle.zip
sha256sum $D/catos-v2.88.iso | cut -c1-24
