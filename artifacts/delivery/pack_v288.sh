#!/bin/sh
set -e
R=/home/user/Doubao/chats/38453665424926722/CatOs
D=$R/artifacts/delivery
G=$R/artifacts/gate/v288fix
B=$R/artifacts/boot-login
P=$R/artifacts/delivery/.stage-v288
rm -rf $P; mkdir -p $P/shots $P/evidence $P/docs
cp $R/kernel_v25/catos.iso $D/catos-v2.88.iso
for s in boot-f12 boot-f40 boot-f83 login-idle login-typed login-err desktop-e2e; do
    [ -f $B/$s.png ] && cp $B/$s.png $P/shots/$s.png
done
cp $B/serial.log $P/evidence/boot-login-serial.log 2>/dev/null || true
cp $G/install-boot/frames/A1-install-iso.png $P/shots/install-A1.png 2>/dev/null || true
cp $G/install-boot/frames/C1-reboot-persisted.png $P/shots/install-C1.png 2>/dev/null || true
for f in install-boot/install-boot.log install-boot/stepA-install.log install-boot/stepB-disk.log install-boot/stepC-reboot.log install-boot-r2/install-boot.log; do cp "$G/$f" "$P/evidence/$(basename $(dirname $f))-$(basename $f)" 2>/dev/null || true; done
for f in $G/*.log; do cp "$f" $P/evidence/ 2>/dev/null || true; done
cp $G/SUMMARY.txt $G/sha.txt $P/evidence/ 2>/dev/null || true
cp "$R/docs/developer/93-设计规格/gui/开机动画与登录界面-v2.88.md" $P/docs/ 2>/dev/null || true
( cd $D && sha256sum catos-v2.88.iso > $P/SHA256.txt )
SHA=$(python3 $R/tools/verify_iso_payload.py $R/kernel_v25/catos.iso $R/kernel_v25/build/kernel.bin | sed -n 's/^ISO_BLOB_SHA256=//p')
HEAD=$(cd $R && git rev-parse --short HEAD)
cat > $P/GATES.md <<EOT
# CatOS v2.88 门禁摘要（开机动画 + 登录界面，含 wizard-first 残影修复）

- 门禁批次: artifacts/gate/v288fix（21 门全量分片 + --finalize 核对）
- 被 boot 的载荷 sha256 = $SHA
- 21 门: ce e3 vprobe locktest pixel(10 组) drag dedup kinds stack-{stack,region,flip,ztwo,window,menu} link playwav playedge smp netproof animcontent bootlogin(新) —— 21/21 日志校验通过、log content OK、RESULT = GREEN
- bootlogin(新): bootanim-run / bootanim-reduced / login-run(6 例) / login-reduced / e2e-bare-gui / e2e-esc-console / probe-passthrough 全 PASS
- install-boot(第 15 门，不计入 21): 修复版载荷两轮连续 GREEN（evidence/install-boot-install-boot.log、install-boot-r2-install-boot.log）：装盘 → 卸 ISO 单盘启动 → 进桌面改 accent=#f85149 → 重启保持
- 遗留修复: wizard-first 首屏残影（安装向导背后的开机动画/登录界面像素，v2.87 同场景干净）—— chrome.c 的 wizard_first 分支补 LAYER_BG 全出血底色块 + gui_mark_dirty()；A1 帧底色 (30,30,38) 与 v2.87 一致（shots/install-A1.png）
- 适配门禁: stack-region / stack-window / install-boot 按新用户流补一次登录 Enter（等 GUI:login ready → ret → 等 GUI:desktop ready）
- 截图: shots/boot-f12.png（第 12 帧 5%）、boot-f40.png（第 40 帧 42%）、boot-f83.png（终态 100%）、login-idle.png、login-typed.png、login-err.png（错口令提示+shake 中段）、desktop-e2e.png（无参 gui → Enter → 桌面）、install-A1.png（修复后 wizard-first 首屏）、install-C1.png（装盘重启后设置保持）
- 版本: CATOS_VERSION 2.88；source HEAD $HEAD（已推送 origin/main；门禁跑在 ad147b54 + 同一份 chrome.c 修复上）
EOT
chmod +x $R/artifacts/delivery/pack_v288.sh
rm -f $D/catos-v2.88-bundle.zip
( cd $P && zip -qr $D/catos-v2.88-bundle.zip . )
rm -rf $P
ls -l $D/catos-v2.88.iso $D/catos-v2.88-bundle.zip
sha256sum $D/catos-v2.88.iso | cut -c1-24
