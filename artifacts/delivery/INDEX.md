# 交付索引（CatOS GUI 稳定性重构 v2.82）

- 镜像 `catos-v2.82.iso`（**当前成品**）：12,382,208B，sha256 `171264e23059cc9a3e03da42368ff71bc4abca4f71704ed4ee628d933b28afae`；载荷 sha256 `f70025c7433cb37fe6044f7904dd1131ef94475177705b0ae941f2471808486b`（offset 10,725,376 / size 1,654,984，`RESULT=MATCH`）；对应门禁 `artifacts/gate/20261130-140059`（14/14 GREEN）。
- 旧版对照（**整改前，仅供对照，不是成品**）：sha256 `caa48237…` / payload `7db7ea8c…`，对应 `artifacts/gate/20261130-134249`。
- `catos-gui-refactor-v2.82-bundle.zip`：源码 + 契约 + 门禁 + 证据 + 双审报告。
- 门禁：`20261130-140059`（当前成品，14/14 GREEN）、`20261130-130753`（功能审独立复跑，14/14）、`20261130-134249`（整改前，14/14）、`20261130-124013`（P5 收口，14/14）。
- 审查：`artifacts/review/functional-review.md`（0 阻塞）、`artifacts/review/aesthetic-review-1.md`（REVISE，4 条 P1 已在 `b06e262` 整改）。
- 运行截图：`artifacts/final-shots/`（整改前）、`artifacts/final-shots-r2/`（整改后）。
- 源码基线：见最新提交（origin/main）。
