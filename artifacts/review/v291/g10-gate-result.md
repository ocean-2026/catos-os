# g10 全量门禁结果（2026-12-20 05:55，载荷 48866934 / ISO 8bc8f4b1，source HEAD a8a91af2）
- `artifacts/gate/g10/SUMMARY.txt`: RESULT = GREEN；logs verified = 21/21；pixel groups = all groups PASS；install-boot = .ok-install-boot（stepA/B/C PASS，见 `artifacts/gate/g10/install-boot/`）。
- 运行中两次 runner 中断（stack2 起点、anim-login 起点）后经断点续跑补齐；stack-window 首两次 WINDOW_INK=ERROR（宿主抖动，单独跑 gui_stack_gate.py window 为 GREEN），第三次经 gate 夹具重跑 GREEN；其余分片一次通过。
- finalize 行 "install-boot = NOT_RUN" 是 gate_all --finalize 默认不把第15门计入 21/21 的显示口径，实际 .ok-install-boot 存在且日志 GREEN。
