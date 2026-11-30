# 交付索引（CatOS GUI 稳定性重构 v2.82）

- 镜像 `catos-v2.82.iso`：12,382,208B，sha256 `caa48237c666041c10a8c7da1961957e1ece860d6edd2c0afe8c4f8cc769fdb2`；载荷 sha256 `7db7ea8c40df7bee35af427ef97f50270c464d96ff21bf818c2c5361a2d1fa63`（offset 10,725,376 / size 1,654,980，`RESULT=MATCH`）。
- `catos-gui-refactor-v2.82-bundle.zip`：源码 + 契约 + 门禁 + 证据 + 双审报告。
- 门禁：`artifacts/gate/20261130-134249`（14/14 GREEN）、独立复跑 `20261130-130753`（14/14）、`20261130-124013`（14/14）。
- 审查：`artifacts/review/functional-review.md`（0 阻塞）、`artifacts/review/aesthetic-review-1.md`（REVISE，4 条 P1 已在 `b06e262` 整改）。
- 运行截图：`artifacts/final-shots/`（整改前）、`artifacts/final-shots-r2/`（整改后）。
- 源码基线：`b06e262`（origin/main 已同步）。
