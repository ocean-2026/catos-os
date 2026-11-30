# 交付索引（CatOS GUI 稳定性重构 v2.82）

- **当前成品镜像** `catos-v2.82.iso`：12,382,208B，sha256 `33c7cb8547eeddcb6d5f33fe33d70c01e00cb56cbcc944b5c7370e38a97e6099`；载荷 sha256 `bb3adf2298a8e3ba26ebff9b9feef495036678ebafe9fdab211bcad6385c26a0`（`OFFSET=10725376 SIZE=1654972`，`RESULT=MATCH`）；源码 commit `7ba78bf`（源码内容 = `cd858f8`）。
- 单次全量门禁 `artifacts/gate/20261130-161858`：`logs verified = 14/14`、`RESULT = GREEN`，脚本自带 stamp（无人工干预）。
- 旧版对照（整改前，非成品）：`171264e2…` / payload `f70025c7…`（gate 140059）；`caa48237…` / `7db7ea8c…`（gate 134249）。
- 门禁（同一载荷 4acef0d6）：分段跑 `145108`（现改名 `-aborted`，因沙箱 10 分钟硬杀后按组补跑）14 组全 PASS；`153053` 为本轮完整重跑（进行中/未收尾时点见其 SUMMARY）。
- 审查：`artifacts/review/functional-review.md`（0 阻塞）、`aesthetic-review-1.md`（REVISE→已整改）、`aesthetic-review-2.md`（REVISE→已整改）。第 3 轮评审待开。
- 运行截图：`artifacts/final-shots-r2/`（12 帧，15:20–15:27 重拍，对应 payload 4acef0d6）+ `artifacts/final-shots/`（早期帧，已作废）。

- 说明：`catos-gui-refactor-v2.82-bundle.zip` 是**源码 + 契约 + 门禁脚本 + 证据 + 双审报告**包，**不含 ISO**（镜像单独作为 `catos-v2.82.iso` 交付，避免 12MB 重复）。zip 里也没有 `artifacts/gate/*` 的原始串口日志（`.gitignore` 会吞 `*.log`），只带 `SUMMARY.txt`/`sha.txt`。
