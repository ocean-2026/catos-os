# 合并后复核 — `71ff225`

- 验证工作树：`/home/user/work/merge-cc-verify`，临时分支 `merge-verify/71ff225`（detached `71ff225` 上建枝，未 push）
- 合并提交：`71ff225` `merge(feat/cc-bootstrap2): 自举线 C89 合规 R3–R19（conformance 75/5、固定点、差分自测）`
- 复核口径：纯宿主链，未起 QEMU；未改动任何代码，仅跑门禁与落证据。

## 四值对照（合并前 vs 合并后）

| 项 | 合并前（`07601a9`） | 合并后（`71ff225`） | 结论 |
|---|---|---|---|
| 自举固定点 | CC2==CC3，**219,307 B**，md5 `7a6bd0b3afd152fcfaa889432be4ec5c`，sha256 `11dfa39b50c002e18ecdef97cda952e720043466df904bb4fbf3421d252f9d8f` | CC2==CC3，**219,307 B**，md5 `7a6bd0b3afd152fcfaa889432be4ec5c`，sha256 `11dfa39b50c002e18ecdef97cda952e720043466df904bb4fbf3421d252f9d8f` | **一致，PASS** |
| conformance | **75 PASS / 5 FAIL**，两遍逐字节一致；FAIL = 016/017/034/035/036 | **75 PASS / 5 FAIL**，两遍剥离时间戳逐字节一致；FAIL = 016/017/034/035/036 | **一致** |
| repro | P1–P9 GREEN，P9 返回 3 | P1–P9 **GREEN**，P9 返回 **3**，P3 同源 PASS（md5 `7a6bd0b3…`） | **一致** |
| 容量池 | code 129,967 / data 89,316 / tokens 30,005 / 源码 149,817 | code **129,967** / data **89,316** / tokens **30,005** / 源码 **149,817** | **一致** |

## 差异说明

合并后固定点镜像与合并前**逐字节相同**（size/md5/sha256 全一致），conformance 通过率与 FAIL 集合不变，repro 九探针全绿。未见“合并丢分支侧改动”或“两侧语义缝合出新行为”的迹象。

## 证据文件（本目录内）

- `fp/host-fixedpoint.txt` — 固定点 verdict / size / md5 / sha256 / code-data-tokens-source
- `fp/host-stage0-build.log`、`host-stage1.log`、`host-stage2.log` — 三阶段构建/编译日志
- `logs/conformance-pass1.md`、`conformance-pass2.md` — 两遍 conformance 结果（`results.md` 已恢复提交态，未把时间戳漂移纳入证据）
- `repro/repro.log` — P1–P9 全量输出

## 边界声明

- 未 push、未碰远端；未编辑 `docs/developer/90-待办/全局待办总表.md`；未起 qemu；guest 侧（allocprobe 堆区间、客人态双段固定点、`--strict`、14 门、va_arg 取参、int64 运算、浮点真值、位域掩码）本轮仍 **NOT RUN**。
- 既有未实现面不变：016/017 int64、034–036 variadic；差分遗留 `T-2026-12-12-05`（p58 局部 char* 下标段错误）仍挂账，未在本复核中改动。
