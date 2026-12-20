# g10 全量门禁结果（2026-12-20 05:55，载荷 48866934 / ISO 8bc8f4b1，source HEAD a8a91af2）
- `artifacts/gate/g10/SUMMARY.txt`: RESULT = GREEN；logs verified = 21/21；pixel groups = all groups PASS；install-boot = .ok-install-boot（stepA/B/C PASS，见 `artifacts/gate/g10/install-boot/`）。
- 运行中两次 runner 中断（stack2 起点、anim-login 起点）后经断点续跑补齐；stack-window 首两次 WINDOW_INK=ERROR（宿主抖动，单独跑 gui_stack_gate.py window 为 GREEN），第三次经 gate 夹具重跑 GREEN；其余分片一次通过。
- finalize 行 "install-boot = NOT_RUN" 是 gate_all --finalize 默认不把第15门计入 21/21 的显示口径，实际 .ok-install-boot 存在且日志 GREEN。

## 09:30 补充
- 独立功能验收静态审查报告：`artifacts/review/v291/independent-acceptance.md`（291 行，分级表+缺陷/风险 R-6/R-8 等）。
- #243 安全阀构建（payload e7b72261 / ISO 1bec8ae7，`kernel_v25/src/gui/popover.c` pop_key 回调范围校验）：6 轮 pf_repro 中 run1/2/3 均 CRASH（eip=0x2612240c frames=151、0x2612010c frames=2731、0x2612250c frames=3271），串口无 `POP:bad-cb` → 安全阀未触发，崩溃不经 pop_key 回调；该构建**未过门禁**，delivery 仍为 g10 验证载荷 48866934/8bc8f4b1。

## 09:40 b26（独立验收 R-6 修复）
- `gui/settings.c::st_reset_click`：重置不再回写已下线的 9 个摆设键（experimental/devmode/startlog/notif/banner/sound/telemetry/personalize/tint），只写回 theme/anim/fontsize/iconsize 后重应用主题。
- 载荷：kernel.bin sha256 `c0da4d80f9297ee2754c01ef355460c015eb4f0d2842fa0c5f3c4b0c5244cdf7`；catos.iso sha256 `9babe8b9f16326399fb0ff089627a1da34d5d59f76e73d1250161a841159078a`（含 b25 安全阀 + R-6）。**尚未过门禁、未替换 delivery ISO**（delivery 仍为 g10 验证载荷 48866934/8bc8f4b1）。
