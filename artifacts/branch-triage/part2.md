# 旧特性分支只读定性分析（part2，5 支）

- 仓库：`/home/user/work/catos-merge`；基准 `origin/main = 5573f900ba181176940fbd64956eb4fd8a73b71f`（本地 main `61f54107` 为旧 ref，一律不作基准）。
- 分析时间：2026-12-13 09:46（Asia/Shanghai）；全程只读：未 checkout / 未 merge / 未 reset / 未 commit / 未 push / 未跑 QEMU，未触碰 `artifacts/delivery/` 与 `D:\CatOs`。
- 冲突检测方法：git 2.34.1 不支持 `git merge-tree --write-tree`，按任务回退口径使用旧格式 `git merge-tree <merge-base> origin/main <branch>`，按章节解析冲突标记（`<<<<<<< .our` / `>>>>>>> .their`）。
- 分类口径：`kernel_v25/` 内核；`tools/`+`tests/` 工具/夹具；`apps/` 或其它产品代码；`docs/` 文档；`artifacts/` 证据/记录单列，不计入上述四类。
- 所有文件数、增删行、ahead 数、merge-base、冲突清单均来自下列命令实跑输出：`git diff --stat/--numstat origin/main...<branch>`、`git rev-list --count`、`git merge-base`、`git merge-tree`、`git ls-tree -r`、`git cherry origin/main <branch>`。

---

## 1. `gui4-night`（`2da9ad09`）

### 是否含内核/产品代码改动

| 类别 | 文件数 | 增/删行 |
|---|---:|---|
| `kernel_v25/`（内核） | 5 | +157 / -12 |
| `tools/` + `tests/`（工具/夹具） | 0 | 0 / 0 |
| `apps/` 或其它产品代码 | 0 | 0 / 0 |
| `docs/`（文档） | 0 | 0 / 0 |
| `artifacts/`（单列） | 0 | 0 / 0 |

`git diff --stat origin/main...gui4-night`：

```
 kernel_v25/include/gui/gui.h |   2 +
 kernel_v25/src/gui/canvas.c  |  16 ++++++
 kernel_v25/src/gui/chrome.c  |   1 +
 kernel_v25/src/gui/notepad.c |  28 +++++++++-
 kernel_v25/src/gui/paint.c    | 122 +++++++++++++++++++++++++++++++++++++++----
 5 files changed, 157 insertions(+), 12 deletions(-)
```

关键文件：`kernel_v25/src/gui/paint.c`（圆角半径短边降档，+122/-?）、`kernel_v25/src/gui/notepad.c`（弹窗位置 clamp + 按钮 gap）、`kernel_v25/src/gui/canvas.c`（演示背景/缺帧驱动）；次要：`chrome.c`、`include/gui/gui.h`。

### 相对 `origin/main` 能否无冲突合并

- ahead 提交数：**3**；merge-base：`c1c1100d27811ff85e4b27f8cab0b8b2450ca94d`。
- 冲突检测：**有冲突**，9 个冲突块。
  - 冲突文件：`kernel_v25/src/gui/canvas.c`、`kernel_v25/src/gui/notepad.c`、`kernel_v25/src/gui/paint.c`。
  - 自动合并干净：`kernel_v25/include/gui/gui.h`、`kernel_v25/src/gui/chrome.c`。

### 涉及能力

三条 GUI 夜间修复：演示背景消失/方块缺帧驱动（T-2026-12-05-05）、记事本关闭弹窗位置 clamp + 立即合成 + 按钮 gap 8→6（T-2026-12-05-06）、圆角半径按短边降档消除块左右边中部缺口（T-2026-12-05-07）。

### 是否曾过 15 门

**无本分支门禁证据。** 分支树内 `artifacts/gate-last/INDEX.md` 与 `artifacts/gate/20261130-*` 为从旧基线继承的历史 GREEN 记录（2026-11-30 09:44–09:58，12 份日志，RESULT=GREEN），无任何 `sha.txt` 指向分支 tip `2da9ad09`；分支自身 diff 未新增任何门禁产物。

### 结论

**【已废弃】** 三条修复的等价提交已在 `origin/main`：`4b30f902`（T-05 canvas）、`aa1eff9a`（T-06 notepad）、`dbbd7efa`（T-07 paint）；`git cherry origin/main gui4-night` 三个提交均为 `-`（等价补丁已入主干）。分支是旧基线残留，剩余冲突为旧实现与 main 新实现的漂移，无增量价值。

### 合并成本估算

- 预计单轮 15 门耗时：**小 <15 分钟**（实际无需跑门；仅核对等价提交是否覆盖）。
- 建议合并顺序：**不进合并序列**，直接关闭/删除分支即可；若需归档，保留 ref 不合并。

---

## 2. `feat/k6-abi-reg`（`488e77b0`）

### 是否含内核/产品代码改动

| 类别 | 文件数 | 增/删行 |
|---|---:|---|
| `kernel_v25/`（内核，含 `extapp/` 产品程序） | 12 | +1075 / -6 |
| `tools/` + `tests/`（工具/夹具） | 1 | +179 / -0 |
| `apps/` 或其它产品代码 | 0 | 0 / 0 |
| `docs/`（文档） | 0 | 0 / 0 |
| `artifacts/`（单列） | 1 | +128 / -0 |

`git diff --stat origin/main...feat/k6-abi-reg`：

```
 artifacts/nightshift/K6-20261204.md | 128 ++++++++++++++
 kernel_v25/build.sh                  |   6 +-
 kernel_v25/build/apps.list           |   2 +
 kernel_v25/extapp/abi_client.h       | 116 +++++++++++++
 kernel_v25/extapp/k6cli.c           | 116 +++++++++++++
 kernel_v25/extapp/k6prov.c          |  58 +++++++
 kernel_v25/include/abi_reg.h         | 147 ++++++++++++++++
 kernel_v25/include/ce.h              |   9 +
 kernel_v25/include/ce_abi.h          |  14 +-
 kernel_v25/include/task.h           |   1 +
 kernel_v25/src/abi_call.c            | 220 ++++++++++++++++++++++++
 kernel_v25/src/abi_reg.c             | 333 ++++++++++++++++++++++++++++++++++++
 kernel_v25/src/task.c                |  59 ++++++-
 tests/k6_abi_reg_probe.py            | 179 +++++++++++++++++++
 14 files changed, 1382 insertions(+), 6 deletions(-)
```

关键文件：`kernel_v25/src/abi_reg.c`（注册表静态小表 + register/unregister/lookup/info/cleanup，333 行）、`kernel_v25/src/abi_call.c`（同步 RPC 中转：校验/可见性/深度闸/bounce/帧切换/返回陷阱，220 行）、`kernel_v25/src/task.c`（SYS 枚举 100..107、分发 case、cleanup 钩子、`task_rpc_enter`）、`kernel_v25/extapp/k6prov.c` + `k6cli.c`（常驻提供者/消费者负向用例）、`tests/k6_abi_reg_probe.py`（QEMU 探针夹具）。

### 相对 `origin/main` 能否无冲突合并

- ahead 提交数：**2**；merge-base：`506f4be25e697c6c60ec9c589071008f091f429f`。
- 冲突检测：**有冲突**，8 个冲突块。
  - 冲突文件：`kernel_v25/build.sh`、`kernel_v25/build/apps.list`、`kernel_v25/include/ce.h`、`kernel_v25/include/ce_abi.h`、`kernel_v25/src/task.c`。
  - 自动合并干净：`kernel_v25/src/abi_reg.c`、`kernel_v25/src/abi_call.c`、`kernel_v25/include/abi_reg.h`、`kernel_v25/include/task.h`、`kernel_v25/extapp/abi_client.h`、`kernel_v25/extapp/k6cli.c`、`kernel_v25/extapp/k6prov.c`、`tests/k6_abi_reg_probe.py`、`artifacts/nightshift/K6-20261204.md`。

### 涉及能力

应用态 ABI 注册表（槽 100..104，容量 16×32，64 KiB bounce）+ 同步 RPC 中转 + 常驻提供者 `demo.echo`（add/重入自测）与消费者 CLI（storm/esrch/full/perm 四模式），外加 QEMU 探针。

### 是否曾过 15 门

**无通过本分支 tip 的全量门禁证据（证据不全 + 未复跑）。**
- 分支内报告 `artifacts/nightshift/K6-20261204.md` §5 记载：14 份门（`ce e3 vprobe pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link`）`--finalize` 断言 14/14、RESULT=GREEN，同一载荷 SHA256 `81f5b7d1f97fbfafdcd2f2e3775f41122a66bb865bb9f2ab019f1c2496d05e84`；但：
  1. 引用的证据目录 `artifacts/gate/k6-20261204/` **不在分支 ref 树内**（`git ls-tree` 无该路径）；
  2. 该 14 门跑在守卫前置/tid 双口径调整**之前**的旧构建；之后 `abi_call.c` 两处调整仅过 `build.sh iso` RC=0 与 strict 链接 RC=0，**未重跑门**；
  3. 门数为 14，非 15。
- `origin/main` 台账 `docs/developer/90-待办/全局待办总表.md` K6 行记录：**D1 未闭环**——消费者结果未回传（仍读 rc=0）、消费者退出后 `#PF vector=0xe eip=0280f007 cr2=85817000`；D2/D3 未取证，14 门未在新载荷（`kernel.pe d1fc6544…`）复跑，结论标注"**不合并**"。

### 结论

**【不进 main】** 能力未闭环（已知 EFAULT/#PF 缺陷、返回通道未通），新载荷未复跑门禁，证据目录未随 ref 落库，且与 main 在 `task.c`/`ce.h`/`ce_abi.h`/`build.sh`/`apps.list` 五处冲突。需 D2/D3 闭环、新载荷重跑全量门并补齐证据后，另立干净分支再评。

### 合并成本估算

- 预计单轮 15 门耗时：**大 >40 分钟**（内核 ABI 新设施 + QEMU 探针 + 5 文件手工解冲突 + 全量门回归）。
- 建议合并顺序：**不进入本批合并序列**；待缺陷闭环、证据补齐后排在其余内核修复之后。

---

## 3. `feat/blkpreview`（`258e2bc9`）

### 是否含内核/产品代码改动

| 类别 | 文件数 | 增/删行 |
|---|---:|---|
| `kernel_v25/`（内核） | 0 | 0 / 0 |
| `tools/` + `tests/`（工具/夹具） | 23 | +2069 / -0 |
| `apps/` 或其它产品代码 | 0 | 0 / 0 |
| `docs/`（文档） | 0 | 0 / 0 |
| `artifacts/`（单列） | 0 | 0 / 0 |

`git diff --stat origin/main...feat/blkpreview`：23 个文件全部位于 `tools/blkpreview/`（含 `README.md`、`schema.json`、`specs/*.json`、`tests/bad-*.json` 与脚本），合计 +2069 / -0，无任何删除行。

关键文件：`tools/blkpreview/core.py`（块树核心，394 行）、`tools/blkpreview/blkpreview.py`（离线 HTML 预览生成，297 行）、`tools/blkpreview/schema.json`（规格单一真源，301 行）、`tools/blkpreview/check_spec.py`（规格校验器，201 行）、`tools/blkpreview/specs/`（notepad / settings / settings-nav-radio / startmenu / startmenu-overlay / startmenu-overlay-tall / taskbar 七份样例）与 8 份 `tests/bad-*.json` 负例夹具。

### 相对 `origin/main` 能否无冲突合并

- ahead 提交数：**2**；merge-base：`89584c4ca89b0a571ba25e507c78358aeec731b2`。
- 冲突检测：**无冲突**，0 个冲突块；分支侧 23 个改动文件与 main 侧改动集合**零重叠**，merge-tree 全部自动合并干净。

### 涉及能力

离线块树 HTML 预览工具 + GUI 规格单一真源（schema）校验器，先行落地一批块化 GUI 规格样例与负例夹具，供后续 GUI 块开发对照校验；不编进内核镜像。

### 是否曾过 15 门

**无证据。** 分支自身 diff 未新增任何门禁产物；树内 `artifacts/perf-2026-11-23/gate-*.txt`、`artifacts/perf-render/text-gate.json`、`bench/gate_text.py` 为继承自基线的历史文件，非本分支产出。该分支为工具/夹具目录，不在 15 门内核回归范围内；自带校验入口为 `check_spec.py`。

### 结论

**【可合】** 纯工具/夹具新增目录，零内核改动、零合并冲突；合入后跑一次 `check_spec.py` 规格自测与负例夹具即可，不阻塞内核门禁。

### 合并成本估算

- 预计单轮 15 门耗时：**小 <15 分钟**（无内核编译/全量门需求，仅工具自测）。
- 建议合并顺序：**第一优先**，本批最先合。

---

## 4. `feat/gui-evidence`（`43e536cf`）

### 是否含内核/产品代码改动

| 类别 | 文件数 | 增/删行 |
|---|---:|---|
| `kernel_v25/`（内核） | 2 | +31 / -1 |
| `tools/` + `tests/`（工具/夹具） | 0 | 0 / 0 |
| `apps/` 或其它产品代码 | 0 | 0 / 0 |
| `docs/`（文档） | 1 | +1 / -0 |
| `artifacts/`（单列） | 0 | 0 / 0 |

`git diff --stat origin/main...feat/gui-evidence`：

```
 docs/块化GUI-进度.md   |  1 +
 kernel_v25/include/mouse.h |  6 ++++++
 kernel_v25/src/mouse.c     | 26 +++++++++++++++++++++++++-
 3 files changed, 32 insertions(+), 1 deletion(-)
```

关键文件：`kernel_v25/src/mouse.c`（PS/2 半帧停滞 30ms 看门狗 + 残缺包丢弃重同步）、`kernel_v25/include/mouse.h`（`mouse_state_reset()` 会话态复位接口导出）、`docs/块化GUI-进度.md`（P0 鼠标归因结论回填一行）。

### 相对 `origin/main` 能否无冲突合并

- ahead 提交数：**2**；merge-base：`89584c4ca89b0a571ba25e507c78358aeec731b2`。
- 冲突检测：**有冲突**，1 个冲突块。
  - 冲突文件：`kernel_v25/src/mouse.c`。
  - 自动合并干净：`kernel_v25/include/mouse.h`、`docs/块化GUI-进度.md`。

### 涉及能力

PS/2 鼠标中断流半帧停滞看门狗（超过 `PS2_PKT_GAP_MS=30ms` 丢弃残缺包回 byte0 重同步）与会话态复位接口；配套 P0 鼠标归因（E1/E2/E3/E4）取证结论回填到进度文档。

### 是否曾过 15 门

**无 15 门全量门禁证据。** 文档行记载"修后 E1 复测 24/24 PASS 无回归"，属鼠标探针采样复测，非 15 门全量套件；行内引用的 `evidence-fix/p0-attribution.md` **不在分支 ref 树内**（`git ls-tree` 无该路径），main 树内同样缺失。

### 结论

**【不进 main】** 内核修复提交 `b1faf948` 等价补丁已入 `origin/main`（`d61265fe fix(mouse): 半帧停滞看门狗与会话态复位接口`；`git cherry` 该提交为 `-`）。分支仅剩一行文档回填，且其引用的证据文件缺失；`mouse.c` 与 main 存在 1 处冲突、无合并收益。文档行如确有保留价值，应先补齐 `p0-attribution.md` 证据，再作为独立文档提交摘取，不按整支合并。

### 合并成本估算

- 预计单轮 15 门耗时：**小 <15 分钟**（内核部分已在 main；若只摘文档行不跑门）。
- 建议合并顺序：**不并入本批**；文档行待证据补齐后随文档批单独处理。

---

## 5. `feat/threads-e12`（`80f497cf`）

### 是否含内核/产品代码改动

| 类别 | 文件数 | 增/删行 |
|---|---:|---|
| `kernel_v25/`（内核） | 0 | 0 / 0 |
| `tools/` + `tests/`（工具/夹具） | 0 | 0 / 0 |
| `apps/` 或其它产品代码 | 0 | 0 / 0 |
| `docs/`（文档） | 1 | +1 / -1 |
| `artifacts/`（单列） | 4 | +244 / -0 |

`git diff --stat origin/main...feat/threads-e12`：

```
 artifacts/nightshift/E12a-根因.md                | 182 +++++++++++++++++++++
 .../2026-12-10-1418-threads-e12-首轮.md          |  30 ++++
 ...-12-10-1430-threads-e12-第二轮零VM前置.md |  15 ++
 ...26-12-10-1440-threads-e12-三轮静态证明.md |  17 ++
 docs/developer/90-待办/全局待办总表.md     |   2 +-
 5 files changed, 245 insertions(+), 1 deletion(-)
```

关键文件：`artifacts/nightshift/E12a-根因.md`（§8 三探针判据/编入核对 + 3B 最小三步字段级对照、§9 探针符号在编证明 + 读写点清单 + `task_t` 布局偏移现状，续接到 438 行）、三份 `artifacts/nightshift/回复要点/2026-12-10-14xx-threads-e12-*.md`（首轮复核 / 第二轮零 VM 前置 / 三轮静态证明）、`docs/developer/90-待办/全局待办总表.md`（E12a 行状态追加）。

### 相对 `origin/main` 能否无冲突合并

- ahead 提交数：**3**；merge-base：`bada984b764e4fea98c5451487bd0ad36090b4fe`。
- 冲突检测：**无冲突**，0 个冲突块。唯一双侧改动文件 `docs/developer/90-待办/全局待办总表.md` 自动合并干净；其余 4 个 `artifacts/` 文件为分支新增。

### 涉及能力

E12a 线程/抢占/共享堆问题的只读根因审计续节：threads/preempt/heaptest 三探针通过判据原文与编入核对、3B 最小三步字段级对照、探针符号在编证明与读写点清单；明确标注"零 VM 前置"，未改源码、未构建。

### 是否曾过 15 门

**无证据。** 文档明示本轮"零 VM、未跑真机、未改源码"；"基线六探针 + 14 门全绿留档"是作为后续 3B 迁移的前置条件被引用，并非本分支产出的门禁记录。分支 diff 未新增任何 `artifacts/gate/` 产物。

### 结论

**【可合】** 纯文档/证据续节，零内核与工具代码改动，merge-tree 无冲突；合入前需与 main 已有的 `artifacts/nightshift/E12a-根因.md`（256 行）核对 §8/§9 追加节无重复/无冲突覆盖（分支版 438 行为 main 版的追加延续）。

### 合并成本估算

- 预计单轮 15 门耗时：**小 <15 分钟**（文档型，不跑全量门）。
- 建议合并顺序：**靠前**，与文档批同批，排在 blkpreview 之后。

---

## 本组小结

**可合（2 支）**
- `feat/blkpreview`：纯工具/夹具新增目录，零冲突、零内核改动；第一优先合，合后跑 `check_spec.py` 自测。
- `feat/threads-e12`：纯文档/证据续节，零冲突；合前核对 main 同名根因文档的追加节。

**不进 main（2 支）**
- `feat/k6-abi-reg`：D1 未闭环（消费者结果未回传、`#PF vector=0xe eip=0280f007`），新载荷未复跑门、证据目录未随 ref 落库，5 个内核文件冲突；待 D2/D3 闭环 + 全量门复跑 + 证据补齐后另立分支再评。
- `feat/gui-evidence`：内核看门狗修复已等价入 main（`d61265fe`）；仅剩一行引用缺失证据文件的文档回填，`mouse.c` 冲突无收益；不按整支合并，文档行待补证据后摘取。

**已废弃（1 支）**
- `gui4-night`：三条 GUI 修复等价提交均已入 main（`4b30f902` / `aa1eff9a` / `dbbd7efa`），分支为旧基线残留，建议关闭不并。

**建议合并顺序**：① `feat/blkpreview`（工具，小）→ ② `feat/threads-e12`（文档，小）→ 文档批中视证据补齐情况摘取 `feat/gui-evidence` 的文档行；`gui4-night` 归档关闭；`feat/k6-abi-reg` 退出本批序列，待闭环后重评。

**成本分档汇总**：小 <15 分钟 —— blkpreview、threads-e12、gui-evidence（摘文档行）、gui4-night（废弃核对）；大 >40 分钟 —— k6-abi-reg（若未来重启）。中 15–40 分钟档：本组无。
