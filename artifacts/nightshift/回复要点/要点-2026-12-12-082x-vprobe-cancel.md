# T-2026-12-12-04 回复要点（2026-12-12 08:2x）

- 起止：08:13 接手调试 → 08:31 收口；用时约 18 分钟（含两轮手工复刻 + 两门门禁）。
- 内容：修 wizard-first 向导 Esc 取消语义回归；instwiz 产品侧 + 测试次序微调（单列 commit）。
- 串口新序列（vprobe/e3 一致）：`IB:ui-open → IB:ui-confirm cancel → IB:ui-cancel to=shell`，无 `IB:install-begin` / `IB:install-ok`。
- 门禁：vprobe 10/10 GREEN（steps=10 ok=10 fail=0）；e3 2/2 GREEN（steps=2 ok=2 fail=0）；目录 `artifacts/gate/NIGHT-20261212c`。
- 提交：`93c96fa`（instwiz）、`870fde3`（测试次序，单列说明）、`1bde4a0`（台账+证据）；仅本地 commit，未 push。
- 载荷：`kernel.bin` sha256 前 16 位 `9de7219e29681ecf`；ISO `f3a46b6b083d2323`。
- guest 已释放：`pgrep qemu-system` 无进程。
- 特殊说明：根因两层——①浮层内 Esc 误回向导；②`force_text` 盲打先于 `reach_text_shell` 把向导推进成装盘，修好 instwiz 后实测仍需次序微调，故驱动改动单列 commit；`reach_text_shell` 的 `esc→ret→ret` 序列未改。未纳入 commit：`artifacts/render-1211/`、`artifacts/delivery/*.bundle`、`chrome.c` 他人 WIP 夹具、另一线 `artifacts/nightshift/玻璃线/` 待办 md。
