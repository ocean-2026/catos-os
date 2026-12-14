# H4 报告：`--judge` 一条命令复判 + 忽略规则收尾（2026-12-12 22:2x）

## 1. 改动（未新写脚本，仅在现有入口加分支）
- `tools/verify_bootstrap.sh`：参数解析后加 `[ "$JUDGE" -eq 1 ] && HOST=1`——`--judge` 隐含宿主链路，可省略 `--host`；一条命令输入产物目录即出 PASS/FAIL + 退出码。
- 判定分支沿用既有 `compare_pair`：大小 / md5 / sha256 / 逐字节一致；不一致调 `ce_diff.py` 打首差偏移与区段。
- 退出码语义（沿用脚本头注释）：0 固定点成立；1 不一致 / 产物缺失；2 参数非法或环境缺工具。
- `.gitignore`：cc-bootstrap 产物规则由单层 `*` 改为跨层 `**`，覆盖嵌套 `host/bin/*.CE` 与任意子目录 `.ce/.CE`；`*-fp*` 目录整体忽略不变。

## 2. `--judge` 四条自测（日志见本目录）

| 用例 | 输入 | 期望 | 实测 rc | 输出要点 |
|---|---|---|---|---|
| case1 一致 | `20261212-h5-fp`（CC2==CC3） | 0 / PASS | **0** | `PASS: CC2 == CC3`，md5 `4af9d8b3…` |
| case2 改一字节 | CC3 偏移 100 写 `0xff` | 1 + 首差偏移 | **1** | `first divergence: file offset 100 (0x64) -> data+80`；`RESULT: DIFFERENT` |
| case3 产物缺失 | 空目录 / 不存在目录 | 1 | **1** | `FAIL: --judge 缺少 CC2.CE` |
| case4 非法参数 | `--judge --bogus` | 2 | **2** | `未知参数 '--bogus'` + usage |

- case2 首差偏移定位到 data+80，字节数 1，size delta 0，符合口径。

## 3. 忽略规则复核
- 已忽略：`artifacts/cc-bootstrap/**/*.CE`、`**/*.ce`、`**/host/`、`artifacts/**/*-fp*/`。
- 历史已跟踪的 67 个旧 `.ce` 不受忽略规则影响（gitignore 不反跟踪）；H8 分支整理时再决定是否从索引移除。
- 工作树未跟踪项复核：仅剩证据 `host-fixedpoint.txt`（已随本块提交）与 nightshift 要点；无泄漏的 `.CE`/`.ce`/`host/` 工作副本。

## 4. code 池 / 门禁
- 本块只改脚本与忽略规则，**不动 cc.c**：真池 code **130,624**、余 **448 B**，无 Δcode；conformance **76/4**；固定点 md5 `4af9d8b39ea1…`（h5-fp，case1 复判 PASS）；未撞池。
- 提交：见块末 commit。
