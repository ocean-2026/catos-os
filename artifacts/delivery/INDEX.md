# 交付物索引（CatOS GUI 稳定性重构 v2.82）

| 文件 | 内容 |
|---|---|
| `catos-v2.82.iso` | 最终可引导镜像，12,382,208B，sha256 `5413bf3916215c50653f6f6d9783951f6c68908a608b98ec11c1bb7a6f388f1c`；载荷 sha256 `346355e5…`（offset 10725376 / size 1654992） |
| `catos-gui-refactor-v2.82-bundle.zip` | 源码 + 契约文档 + 门禁脚本 + 证据（1664 项，13.2MB 压缩后）；含 `INDEX.md` |
| 源码基线 | commit `08fd5dc`（origin/main 已同步） |
| 门禁结论 | `artifacts/gate/20261130-124013/SUMMARY.txt`：`logs verified = 14/14`、`RESULT = GREEN` |
| 运行截图 | `artifacts/final-shots/`（01–09 + serial.log，逐张判据见其 INDEX.md） |
| 审查报告 | `artifacts/review/functional-review.md`（功能审）、`artifacts/review/aesthetic-review-*.md`（审美审） |
