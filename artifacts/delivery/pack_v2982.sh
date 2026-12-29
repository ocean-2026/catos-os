#!/bin/sh
# CatOS v2.98.2 交付打包：catos-v2.98.2.iso + bundle zip（批次4 门禁全绿、版本 bump 重建后）
set -e
R=/home/user/wt/main-merge
B=/home/user/wt/batch4
D=$R/artifacts/delivery
G=$B/artifacts/gate/v298-batch4/final
A=$B/artifacts/review/v298-batch4
P=$D/.stage-v2982

rm -rf "$P"; mkdir -p "$P/shots" "$P/evidence/install-boot" "$P/review"

# 交付 ISO（main 树 2.98.2 重建产物）
cp "$R/kernel_v25/catos.iso" "$D/catos-v2.98.2.iso"

# 运行实跑截图：install-boot 三段帧（A1 安装 / B1 盘内桌面 / B2 桌面 / B3 强调色 / C1 重启持久化）
cp "$G/install-boot/frames/"*.png "$P/shots/"

# 门禁证据：21 门日志 + SUMMARY + sha 台账 + install-boot 全目录
for f in "$G"/*.log "$G"/*.txt "$G"/*.stdout; do [ -f "$f" ] && cp "$f" "$P/evidence/"; done
cp -r "$G/install-boot/." "$P/evidence/install-boot/"

# 批次4 门禁报告 + 独立审查报告
cp "$A/REPORT.md" "$A/REVIEW.md" "$P/review/"

# 内核构建产物（追溯用）
cp "$R/kernel_v25/build/kernel.bin" "$P/evidence/kernel.bin"
cp "$R/kernel_v25/build/kernel.pe" "$P/evidence/kernel.pe" 2>/dev/null || true

SHA_ISO=$(sha256sum "$D/catos-v2.98.2.iso" | cut -d' ' -f1)
SHA_KER=$(sha256sum "$R/kernel_v25/build/kernel.bin" | cut -d' ' -f1)
{
  echo "$SHA_ISO  catos-v2.98.2.iso"
  echo "$SHA_KER  kernel.bin"
} > "$P/SHA256.txt"

rm -f "$D/catos-v2.98.2-bundle.zip"
( cd "$P" && zip -qr "$D/catos-v2.98.2-bundle.zip" . )
rm -rf "$P"
ls -l "$D/catos-v2.98.2.iso" "$D/catos-v2.98.2-bundle.zip"
echo "ISO_SHA256=$SHA_ISO"
echo "KERNEL_SHA256=$SHA_KER"
