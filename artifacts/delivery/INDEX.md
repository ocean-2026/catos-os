# 交付索引（CatOS GUI 稳定性重构 v2.82）

- **当前成品镜像** `catos-v2.82.iso`：12,382,208B，sha256 `e65ebca2b4fa4de7a0d1ce43f93fca7e532652430e2fb6dbe41d63cc7d7331b5`；载荷 sha256 `4acef0d6e4f0819330687088e57d2724589dae299ef110499865c4e208f888b0`（`OFFSET=10725376 SIZE=1654972`，`RESULT=MATCH`）；源码 commit `cd858f8`。
- 旧版对照（整改前，非成品）：`171264e2…` / payload `f70025c7…`（gate 140059）；`caa48237…` / `7db7ea8c…`（gate 134249）。
- 门禁（同一载荷 4acef0d6）：分段跑 `145108`（现改名 `-aborted`，因沙箱 10 分钟硬杀后按组补跑）14 组全 PASS；`153053` 为本轮完整重跑（进行中/未收尾时点见其 SUMMARY）。
- 审查：`artifacts/review/functional-review.md`（0 阻塞）、`aesthetic-review-1.md`（REVISE→已整改）、`aesthetic-review-2.md`（REVISE→已整改）。第 3 轮评审待开。
- 运行截图：`artifacts/final-shots-r2/`（12 帧，15:20–15:27 重拍，对应 payload 4acef0d6）+ `artifacts/final-shots/`（早期帧，已作废）。

- 说明：`catos-gui-refactor-v2.82-bundle.zip` 是**源码 + 契约 + 门禁脚本 + 证据 + 双审报告**包，**不含 ISO**（镜像单独作为 `catos-v2.82.iso` 交付，避免 12MB 重复）。zip 里也没有 `artifacts/gate/*` 的原始串口日志（`.gitignore` 会吞 `*.log`），只带 `SUMMARY.txt`/`sha.txt`。
