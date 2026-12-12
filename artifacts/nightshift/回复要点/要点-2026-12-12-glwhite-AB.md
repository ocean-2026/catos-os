# 要点 2026-12-12 08:1x 白底 A/B 玻璃取证（第三轮收尾）

## 判定（1280×1024×32，默认配置构建）
- 判据1 背景采样：**不通过（未接通）** — `GL:sample x=90 y=70 c0=0x1E1E26 c1=0x1E1E26 lum0=30 lum1=30 diff=0`
- 判据2a 可分离模糊：**不通过（未接通）** — `GL:blur raw0=0x1E1E26 blur0=0x1E1E26 raw1=0x1E1E26 blur1=0x1E1E26`
- 判据2b 边缘高光：**通过（有向性成立）** — `GL:hl side=l c=0x6C6C6E side=r c=0x838385`；hl-in 背景项恒 `bg=0x1E1E26 ndotl=64 band=1`
- 判据3 高对比背景取帧：**不通过** — `ab-frame1.png` 仅窗框线，填充未落帧
- 判据4 作用域：**通过** — `keep_center=0`；终端 PANEL/BG/BAR 全 `keep=1`

## 未接通 bug
- T-2026-12-12-03（发现 12-12，截止 12-14）：卡点链 glass.c:78/:86 → be_vbe24.c:682-691 → compose.c:642/:652-689/:727；影响面=所有窗口玻璃背景项恒底色。采样实现修复另走 14 门复核，本轮未改产品算法。

## 交付
- commit 1 `5232550` test(glass): gui glwhite 白底 A/B 取样探针
- commit 2 `3321121` test(glass): 白底 A/B 实测回填 + 生效状态口径
- kernel.bin sha256 前16：`6891402ca9689b82`
- 未 push；guest 已释放干净（NO-GUEST）。

## 口径
当前实际生效：边缘高光有向性 + 保留区作用域；未接通：背景采样 / 可分离模糊 / 折射位移。
