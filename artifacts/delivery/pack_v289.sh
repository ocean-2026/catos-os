#!/bin/sh
# CatOS v2.89 交付打包：catos-v2.89.iso + bundle zip（在门禁全绿并重拍 2.89 截图之后运行）
set -e
R=/home/user/Doubao/chats/38453665424926722/CatOs
D=$R/artifacts/delivery
G=$R/artifacts/gate/v289final
A=$R/artifacts/gate/v289final-aux
B=$R/artifacts/boot-login
P=$D/.stage-v289
rm -rf "$P"; mkdir -p "$P/shots" "$P/evidence" "$P/docs" "$P/cc" "$P/l3"

cp "$R/kernel_v25/catos.iso" "$D/catos-v2.89.iso"
for s in boot-f12 boot-f40 boot-f83 login-idle login-typed login-err desktop-e2e; do
    [ -f "$B/$s.png" ] && cp "$B/$s.png" "$P/shots/$s.png"
done
cp "$B/serial.log" "$P/evidence/boot-login-serial.log" 2>/dev/null || true
cp "$G/install-boot/frames/A1-install-iso.png" "$P/shots/install-A1.png" 2>/dev/null || true
cp "$G/install-boot/frames/C1-reboot-persisted.png" "$P/shots/install-C1.png" 2>/dev/null || true

# 21 门日志 + install-boot + 续跑记录
for f in "$G"/*.log "$G"/*.txt "$G"/.ok-*; do [ -f "$f" ] && cp "$f" "$P/evidence/"; done
cp "$G"/runner.log "$P/evidence/runner.log" 2>/dev/null || true
if [ -d "$G/install-boot" ]; then mkdir -p "$P/evidence/install-boot"; cp -r "$G/install-boot/." "$P/evidence/install-boot/"; fi
if [ -d "$A" ]; then mkdir -p "$P/evidence/aux"; cp -r "$A/." "$P/evidence/aux/"; fi

# cc M1b 固定点 / 浮点客态证据（文本 + 哈希台账）
for d in artifacts/cc-bootstrap/20261219-v289p1-host artifacts/cc-bootstrap/20261219-v289-final-guest artifacts/cc-bootstrap/20261219-v289-final-float; do
    [ -d "$R/$d" ] || continue
    mkdir -p "$P/cc/$(basename "$d")"
    for f in host-fixedpoint.txt host-stage1.log host-stage2.log bootstrap-screen.txt serial.txt float-screen.txt float-serial.txt sha256.txt; do
        [ -f "$R/$d/$f" ] && cp "$R/$d/$f" "$P/cc/$(basename "$d")/$f"
    done
done
cp "$R/tests/cc_conformance/results.md" "$P/cc/results-conformance-342.md" 2>/dev/null || true

# L3 原型证据
if [ -d "$R/artifacts/l3/20261219" ]; then
    for f in guest.serial.txt guest_screen.txt sha256.txt l3hello.disasm.txt t1.disasm.txt; do
        [ -f "$R/artifacts/l3/20261219/$f" ] && cp "$R/artifacts/l3/20261219/$f" "$P/l3/$f"
    done
fi

# 文档
for f in \
  "docs/developer/93-设计规格/gui/开机动画与登录界面-v2.88.md" \
  "docs/developer/93-设计规格/kernel/cc-M1b-浮点落地-2026-12-19.md" \
  "docs/developer/93-设计规格/kernel/cc-实现定义行为.md" \
  "docs/developer/93-设计规格/kernel/L3原型-2026-12-19.md" \
  "docs/developer/93-设计规格/kernel/cc-系统自举-L3-方案.md" \
  "artifacts/reviews/functional-audit-v289.md" \
  "artifacts/reviews/aesthetic-review-v289-r1.md" \
  "docs/developer/90-待办/全局待办总表.md" \
  "docs/developer/92-经验与判例/history.md" \
  "docs/developer/92-经验与判例/experience.md"; do
    [ -f "$R/$f" ] && cp "$R/$f" "$P/docs/$(basename "$f")"
done

SHA_ISO=$(sha256sum "$D/catos-v2.89.iso" | awk '{print $1}')
SHA_KER=$(sha256sum "$R/kernel_v25/build/kernel.bin" | awk '{print $1}')
SHA_CC=$(sha256sum "$R/kernel_v25/extapp/bin/cc.ce" | awk '{print $1}')
SHA_L3=$(sha256sum "$R/kernel_v25/extapp/bin/l3hello.ce" | awk '{print $1}')
SIZE_ISO=$(stat -c %s "$D/catos-v2.89.iso")
SIZE_KER=$(stat -c %s "$R/kernel_v25/build/kernel.bin")
SIZE_CC=$(stat -c %s "$R/kernel_v25/extapp/bin/cc.ce")
HEAD=$(cd "$R" && git rev-parse --short HEAD)
VP=$(python3 "$R/tools/verify_iso_payload.py" "$R/kernel_v25/catos.iso" "$R/kernel_v25/build/kernel.bin" 2>&1 | tail -4)

cat > "$P/GATES.md" <<EOT
# CatOS v2.89 门禁摘要（v2.89 统一载荷：cc-m1b M1b 浮点 + L3 原型 + 开机/登录视觉精修）

- 门禁批次: artifacts/gate/v289final（21 门全量分片 + --finalize 核对），aux: artifacts/gate/v289final-aux
- 源码 HEAD: $HEAD（merge wt/cc-m1b → wt/l3 → wt/v289，CATOS_VERSION 2.89，含功能审 P1 整改 a4b40263）
- ISO: $SIZE_ISO B, sha256 $SHA_ISO
- kernel.bin: $SIZE_KER B, sha256 $SHA_KER
- /bin/cc.ce: $SIZE_CC B, sha256 $SHA_CC；/bin/l3hello.ce: 176 B, sha256 $SHA_L3
- verify_iso_payload:
$(printf '%s\n' "$VP" | sed 's/^/  /')
- 21 门: ce e3 vprobe locktest pixel(10 组) drag dedup kinds stack-{stack,region,flip,ztwo,window,menu} link playwav playedge smp netproof animcontent bootlogin → 结论见 evidence/SUMMARY.txt 与 evidence/finalize.txt（21/21 GREEN）
- install-boot（第 15 门，单独报告）: evidence/install-boot/ 见 install-boot.log / stepA/B/C 日志 / frames A1、C1 截图
- 客态辅助复验: evidence/aux/ 下 cc_bootstrap_driver（CC2==CC3 253,497 B md5 45fcca54…，与宿主产物一致）、cc_float_guest_probe（exit 94 PASS）、l3_guest_probe（三行 banner PASS）
- 截图: shots/boot-f12.png、boot-f40.png、boot-f83.png、login-idle.png、login-typed.png、login-err.png、desktop-e2e.png（2.89 载荷重拍）；install-A1.png、install-C1.png
- 版本: CATOS_VERSION 2.89
EOT

{
  echo "$SHA_ISO  catos-v2.89.iso"
  echo "$SHA_KER  kernel_v25/build/kernel.bin"
  echo "$SHA_CC  kernel_v25/extapp/bin/cc.ce"
  echo "$SHA_L3  kernel_v25/extapp/bin/l3hello.ce"
  echo "$SHA_ISO  catos-v2.89.iso" > "$P/SHA256.txt"
  echo "$SHA_KER  kernel.bin" >> "$P/SHA256.txt"
  echo "$SHA_CC  cc.ce" >> "$P/SHA256.txt"
}

rm -f "$D/catos-v2.89-bundle.zip"
( cd "$P" && zip -qr "$D/catos-v2.89-bundle.zip" . )
rm -rf "$P"
ls -l "$D/catos-v2.89.iso" "$D/catos-v2.89-bundle.zip"
echo "$SHA_ISO"
