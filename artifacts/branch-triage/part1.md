# 旧特性分支只读定性分析 · Part 1（5 分支）

- 仓库：`/home/user/work/catos-merge`（已 fetch）
- 合并基准：`origin/main` = `5573f900ba181176940fbd64956eb4fd8a73b71f`（本地旧 `61f54107` 不采用）
- 分析方式：只读。未 checkout / merge / reset，未跑 QEMU，未触碰 `artifacts/delivery/`。
- 环境：git 2.34.1（`git merge-tree --write-tree` 不支持，已按降级方案用 legacy `git merge-tree <merge-base> origin/main <branch>`，冲突判定取输出中 `<<<<<<<` 冲突标记数）。
- 三类产品代码口径：仓库无 `apps/` 顶层目录；`kernel_v25/` 计内核；`tools/`+`tests/` 计工具/夹具；`docs/` 计文档；`artifacts/` 为证据/台账，单列不计入产品代码。
- 数字均来自实际命令输出；证据不足处标注"无证据/待补"。

---

## 1. `probe/cjkwrap-1207`（`f47c902c40b408d56858621405a2b62392878bb7`）

### 改动面（`git diff --stat origin/main...probe/cjkwrap-1207`）
合计 **18 文件，+872 / -4**。

| 类别 | 文件数 | 增/删 | 说明 |
|---|---|---|---|
| `kernel_v25/`（内核） | 4 | +62 / -3 | `include/render.h` +6、`include/render_be.h` +8、`src/be_text.c` 27 行改动、`src/render.c` 24 行改动 |
| `tools/` + `tests/`（工具/夹具） | 1 | +439 / -0 | `tests/conwrap_cjk_probe.py`（CJK 换行离线判据探针） |
| `apps/` 或其它产品代码 | 0 | 0 | 无 |
| `docs/`（文档） | 1 | +1 / -1 | `docs/developer/90-待办/全局待办总表.md` |
| `artifacts/`（证据/台账，单列） | 12 | +370 / -0 | `artifacts/conwrap-1207/`（REPORT/模型/截图/补丁/自检）、`artifacts/nightshift/` 台账与回复要点 |

最关键文件：
1. `kernel_v25/src/be_text.c` — note 行延迟到最外层 `con_write_n` 发射的核心修复
2. `kernel_v25/src/render.c` — 配套渲染侧改动
3. `kernel_v25/include/render_be.h` / `kernel_v25/include/render.h` — 接口/字段声明
4. `tests/conwrap_cjk_probe.py` — 953 B 长 CJK 行换行 + 滚动逐字节比对判据

### 合并可行性（只读）
- ahead 提交数：**9**；behind：497（`git rev-list --count`）
- merge-base：`d35880c03a2873b801ad25a48513d592c410d459`
- legacy merge-tree 冲突标记数：**0（无文本冲突）**
- 两侧均改动、需语义复核的文件：`artifacts/nightshift/任务时长台账.md`、`docs/developer/90-待办/全局待办总表.md`、`kernel_v25/src/render.c`
- 备注：`origin/main` 的 `be_text.c` 已含部分同类 note 标记（3 处 vs 分支 5 处），合并前需复核是否重复改动。

### 涉及能力
CJK 换行/重入修复：把 `text_note_cjk` 延迟到最外层 `con_write_n` 发射，消除绘制回调重入 `con_write()` 导致的屏幕逐字节错行；附离线模型自检与回放探针。

### 是否曾过 15 门
- **无 15 门证据**。分支未新增任何 gate/门禁 SUMMARY（`git diff --name-only` 中无 gate 路径）；分支树内现存 `artifacts/gate/...` 目录均已存在于 `origin/main`（属继承）。
- 仅有 `artifacts/conwrap-1207/offline-selfcheck.txt` 离线模型自检 PASS（9 锚点 / 25×80 / 无伪行首 `?` / ocean=96），非 15 门门禁记录。

### 结论
**需重跑门禁**。改动面小、文本可干净合并，但无门禁记录，且主线已有部分同类改动需去重核对。

### 合并成本估算
- 单轮 15 门耗时档：**小（<15 分钟）**（内核 4 文件 +62/-3，夹具 1 个）。
- 建议合并顺序：**第 1 位**（本组最小面、先合）。

---

## 2. `gui4-patches`（`206480143c939683823a6787d4862360a58c7f8c`）

### 改动面（`git diff --stat origin/main...gui4-patches`）
合计 **14 文件，+377 / -22**，全部落在 `kernel_v25/`。

| 类别 | 文件数 | 增/删 | 说明 |
|---|---|---|---|
| `kernel_v25/`（内核） | 14 | +377 / -22 | 见下方关键文件 |
| `tools/` + `tests/`（工具/夹具） | 0 | 0 | 无独立测试夹具（插桩在 `canvas.c`/`gui_int.h`/`paint.c` 内） |
| `apps/` 或其它产品代码 | 0 | 0 | 无 |
| `docs/`（文档） | 0 | 0 | 无 |
| `artifacts/`（证据/台账） | 0 | 0 | 无 |

最关键文件：
1. `kernel_v25/src/gui/notepad.c` — +138 行：关闭弹窗延迟、出屏裁剪、4px 宽度预算、回车抢键修复
2. `kernel_v25/src/gui/paint.c` — +100 行：块边框左右边中部凹矩形（圆角半径吃直边）修复
3. `kernel_v25/src/gui/layout.c` — +49 行：COLUMN 消费 anchor + 主轴 grow（窗口拉高后底部贴底）
4. `kernel_v25/src/gui/canvas.c` — +66 行：演示背景消失 / 方块缺帧驱动，fill/dirty/blit 对账插桩
5. `kernel_v25/src/fs.c`（+5 行）— 记事本二次保存写错文件/静默失败修复；`src/ata.c` +8 行

### 合并可行性（只读）
- ahead 提交数：**8**；behind：676
- merge-base：`561e5d7e234b9773cb3c5420b17e9dd17bd411c9`
- legacy merge-tree 冲突标记数：**0（无文本冲突）**
- 两侧均改动、需语义复核的文件（13 个）：`include/gui/block.h`、`include/gui/gui.h`、`src/ata.c`、`src/fs.c`、`src/gui/canvas.c`、`src/gui/chrome.c`、`src/gui/desc.c`、`src/gui/filemgr.c`、`src/gui/gui_int.h`、`src/gui/input.c`、`src/gui/layout.c`、`src/gui/notepad.c`、`src/gui/paint.c`、`src/gui/term.c` —— 文本层无冲突，但主线这些 GUI 文件已演进，需复核 hunk 语义。

### 涉及能力
12-05 GUI 补丁包：布局锚点/主轴拉伸、记事本交互与保存、画布重绘驱动、边框圆角凹矩形等一批桌面端界面缺陷修复。

### 是否曾过 15 门
- **无证据**。分支未新增 gate/门禁 SUMMARY；树内现存 `artifacts/gate/20261130-*`、`20261204-*` 等目录均已存在于 `origin/main`（继承，最新 `20261204-210128`），非本分支门禁记录。

### 结论
**需重跑门禁**。纯内核 GUI 改动 14 文件，无测试夹具、无分支自身门禁记录，且与主线 GUI 文件两侧重叠较多。

### 合并成本估算
- 单轮 15 门耗时档：**中（15–40 分钟）**（14 个内核文件、+377/-22，集中在 GUI 子系统）。
- 建议合并顺序：**第 2 位**（probe 之后、hw 之前）。

---

## 3. `feat/smp`（`9c1d1ecb1b02a52846e37de89a77c32f546877fa`）

### 改动面（`git diff --stat origin/main...feat/smp`）
合计 **17 文件，+1055 / -18**。

| 类别 | 文件数 | 增/删 | 说明 |
|---|---|---|---|
| `kernel_v25/`（内核） | 15 | +983 / -16 | 见下方关键文件 |
| `tools/` + `tests/`（工具/夹具） | 0 | 0 | 无 |
| `apps/` 或其它产品代码 | 0 | 0 | 无 |
| `docs/`（文档） | 2 | +72 / -2 | `docs/PROGRESS.md` +69、`docs/全局待办总表.md` 5 行改动 |
| `artifacts/`（证据/台账） | 0 | 0 | 无 |

最关键文件：
1. `kernel_v25/src/ahci.c` — +384 行：AHCI 枚举/MMIO/命令下发骨架（提交自述 IDENTIFY/DMA 未打通，🔶 部分）
2. `kernel_v25/src/acpi.c` — +277 行：只读 ACPI 表遍历（RSDP/RSDT/XSDT/FADT/MADT）+ `acpi` 诊断命令
3. `kernel_v25/src/smp.c` — +113 行：只读 SMP 拓扑观测 + `smp` 诊断命令（AP/多核调度 deferred）
4. `kernel_v25/include/acpi.h` / `include/ahci.h` / `include/smp.h`；`src/power.c` PM1_CNT 关机偏移/守卫修复

### 合并可行性（只读）
- ahead 提交数：**5**；behind：1273（本组最旧基线）
- merge-base：`76d0f646013124b200dcc7dce9ebc18f9b57a979`
- legacy merge-tree 冲突标记数：**0（无文本冲突）**
- 两侧均改动、需语义复核的文件（16 个，几乎全量）：`docs/全局待办总表.md`、`build.sh`、`include/acpi.h`、`include/ahci.h`、`include/ata.h`、`include/paging.h`、`include/power.h`、`include/smp.h`、`src/acpi.c`、`src/ahci.c`、`src/ata.c`、`src/kernel.c`、`src/paging.c`、`src/power.c`、`src/shell.c`、`src/smp.c`。
- 主线重叠核查：`origin/main` 已含 `src/smp.c`、`src/acpi.c`，且与分支版本一致（`git diff origin/main feat/smp` 仅 `src/ahci.c` 分歧：+342/-323，为陈旧独立骨架）。

### 涉及能力
只读 SMP 拓扑观测与诊断、只读 ACPI 表遍历与诊断、AHCI 驱动骨架（未打通）、ACPI PM1_CNT 关机修复；AP 启动/IOAPIC 重编程/调度改动均明确 deferred。

### 是否曾过 15 门
- **无证据**。分支树内不存在任何 gate/门禁 SUMMARY 或门禁目录（`git ls-tree -r` 无 `gate/` 命中）。

### 结论
**不进 main**。SMP/ACPI 能力已进入主线且与本分支一致；唯一分歧的 `ahci.c` 是陈旧早期骨架（IDENTIFY/DMA 未打通），合入会回退主线较新的 AHCI 实现；AP/多核调度本就未做。

### 合并成本估算
- 单轮 15 门耗时档：不适用（不进）；若未来在新基线上重启该方向，预估 **大（>40 分钟）**（+983 行内核、涉及 acpi/ahci/smp/power/paging）。
- 建议合并顺序：**不参与合并**。

---

## 4. `feat/hw-1206`（`f6df6ffaa348cee184faa030315c51bc4bca0a0b`）

### 改动面（`git diff --stat origin/main...feat/hw-1206`）
合计 **21 文件，+1148 / -2**。

| 类别 | 文件数 | 增/删 | 说明 |
|---|---|---|---|
| `kernel_v25/`（内核） | 11 | +588 / -2 | 见下方关键文件 |
| `tools/` + `tests/`（工具/夹具） | 3 | +291 / -0 | `tests/hw_nvme_probe.py` +108、`tests/hw_devreg_probe.py` +92、`tests/hw_hwprobe_run.py` +91 |
| `apps/` 或其它产品代码 | 0 | 0 | 无 |
| `docs/`（文档） | 1 | +86 / -0 | `docs/developer/93-设计规格/kernel/真机适配清单.md`（must/should/optional） |
| `artifacts/`（证据/台账） | 6 | +183 / -0 | `artifacts/hw-20261206/`：devreg/hwprobe/nvme 串口日志与 QEMU 命令 |

最关键文件：
1. `kernel_v25/src/nvme.c` — +297 行（新增）：只读 NVMe 驱动，admin/IO 队列、Identify、LBA0 读
2. `kernel_v25/src/devreg.c` — +102 行（新增）：统一驱动注册表 + `devlist` 命令
3. `kernel_v25/src/hwprobe.c` — +126 行（新增）：机器自描述（PCI / ACPI / E820）
4. `include/nvme.h` / `include/devreg.h` / `include/hwprobe.h`；`src/ahci.c` +2、`include/ahci.h` +1；`build.sh` / `src/kernel.c` / `src/shell.c` 挂载点

### 合并可行性（只读）
- ahead 提交数：**5**；behind：621
- merge-base：`1f86add640e892ad048744591e49e16eff2e920a`
- legacy merge-tree 冲突标记数：**0（无文本冲突）**
- 两侧均改动、需语义复核的文件（3 个）：`kernel_v25/build.sh`、`kernel_v25/src/kernel.c`、`kernel_v25/src/shell.c`。这三个文件主线已大幅演进（`git diff origin/main feat/hw-1206` 中 `shell.c` 主线侧多出数百行），合并只应取分支挂载 hunk，需人工复核防回退。
- 主线重叠核查：`src/nvme.c`、`src/devreg.c`、`src/hwprobe.c` 在 `origin/main` 均**不存在**，属本分支新增。

### 涉及能力
真机适配底座：统一驱动注册表、hwprobe 机器自描述、只读 NVMe 驱动（admin/IO 队列、Identify、LBA0 读）；QEMU 512MB 复测记录 GREEN（`nvme-serial-512.log`：controller ready、`model=QEMU ns=256`、io queues ready、LBA0 读出 `CatOSNVMe-LBA0-20261206`、MBR 签名 55aa）。

### 是否曾过 15 门
- **无 15 门证据**。分支未新增 gate/门禁 SUMMARY；`artifacts/hw-20261206/` 为串口探针日志，非门禁 SUMMARY；继承的 `artifacts/gate/20261130-*`、`20261204-*` 均已存在于 `origin/main`。

### 结论
**需重跑门禁**。新增驱动 + 3 个夹具，未过 15 门；旧基线的 `shell.c`/`kernel.c`/`build.sh` 存在陈旧 hunk 回退风险，合并前需复核。

### 合并成本估算
- 单轮 15 门耗时档：**大（>40 分钟）**（内核 +588 行含 3 个新增源文件，夹具 +291 行，涉及新存储路径）。
- 建议合并顺序：**第 3 位**（gui4 之后、integration 之前）。

---

## 5. `integration/1210-night`（`8ec24edf3d06a3917c12f52681927c14577b0bae`）

### 改动面（`git diff --stat origin/main...integration/1210-night`）
合计 **28 文件，+1675 / -46**（注：多 merge-base 警告，`git diff` 取 `9d1ea58f` 为基准）。

| 类别 | 文件数 | 增/删 | 说明 |
|---|---|---|---|
| `kernel_v25/`（内核） | 6 | +405 / -18 | `src/gui/calc.c` +356（新增计算器）、`src/gui/chrome.c` 18 行、`src/gui/filemgr.c` +4、`src/gui/textlayout.c` 36 行、`include/gui/gui.h` +5、`build.sh` 4 行 |
| `tools/` + `tests/`（工具/夹具） | 8 | +816 / -20 | tests 7 个：`h1_disk_state_audit.py` +162、`h1_diskboot_frame_probe.py` +141、`h1_slot3_frame_audit.py` +190、`h1_slot3_frame_probe.py` +118、`host/host_slot3_text_test.c` +124、`gui_stack_gate.py` 63 行、`qemu_driver.py` 16 行；tools 1 个：`tools/wake_hourly.sh` +22 |
| `apps/` 或其它产品代码 | 0 | 0 | 无 |
| `docs/`（文档） | 2 | +94 / -8 | `docs/developer/90-待办/全局待办总表.md` 56 行、`docs/developer/90-待办/夜班作战表-20261210.md` +46 |
| `artifacts/`（证据/台账） | 12 | +360 / -0 | `artifacts/gui-overnight/20261210/`（RESULT-calc.md、drive_calc.py、7 张计算器/状态栏截图）、nightshift 台账与回复要点 |

最关键文件：
1. `kernel_v25/src/gui/calc.c` — +356 行（新增内置计算器）
2. `kernel_v25/src/gui/chrome.c` / `filemgr.c` / `textlayout.c` — 状态栏 `?` 泄漏修复、文本布局与行修复
3. `tests/h1_slot3_frame_audit.py` / `h1_disk_state_audit.py` / `host/host_slot3_text_test.c` — h1/slot3 磁盘帧审计探针
4. `tools/wake_hourly.sh` — 每小时唤醒票脚本；`build.sh` 取安装线清单并补 calc

### 合并可行性（只读）
- ahead 提交数：**4**；behind：318
- merge-base：`9d1ea58f9383ab80d39e08a37230423e289c07bf`（命令报告 multiple merge bases，已取首个）
- legacy merge-tree 冲突标记数：**0（无文本冲突）**
- 两侧均改动、需语义复核的文件（27 个）：8 张/个 `artifacts/gui-overnight/20261210/` 截图与 `drive_calc.py`、`RESULT-calc.md`、2 个 nightshift 台账文件、2 个 docs 待办文件、内核 6 文件、tests 7 文件、`tools/wake_hourly.sh` —— 文本层无冲突，但语义复核面为本组最大。
- 主线重叠核查：`src/gui/calc.c` 与 `origin/main` 版本一致（`git diff origin/main integration/1210-night -- kernel_v25/src/gui/calc.c` 为空），计算器能力已部分进入主线。

### 涉及能力
12-10 夜班集成分支：内置计算器、filemgr 状态栏泄漏修复、安装线清单补 calc、GUI 行修复、h1/slot3 磁盘帧审计探针矩阵、每小时唤醒票脚本。

### 是否曾过 15 门
- **有分支新增门禁证据**（main 中均不存在）：
  - `artifacts/gate/CLOSE-20261210/SUMMARY.txt` — RESULT = **GREEN**，logs verified 14/14，log content OK，pixel groups all PASS，work tree CLEAN，source HEAD `954950e2`
  - `artifacts/gate/MERGE-20261210/SUMMARY.txt` — RESULT = **GREEN**，14/14，pixel all PASS，**work tree DIRTY（1 个未提交条目 `artifacts/gui-p2/stack-btn-crop.png`）**，source HEAD `b159e076`
  - `artifacts/gate/TZ-20261210/SUMMARY.txt` — RESULT = **GREEN**，14/14，pixel all PASS，work tree CLEAN，source HEAD `6e980a67`
  - 三个 source HEAD 均为 `integration/1210-night` 祖先（`git merge-base --is-ancestor` 验证 yes）。
- 注意：证据来自旧快照 HEAD，**非分支 tip `8ec24edf`**；tip 本身无门禁记录。

### 结论
**需重跑门禁**。虽有三份旧快照 GREEN 记录，但 tip 未过门、主线已演进约 3 天、两侧重叠改动面最大，且 `calc.c` 已部分进主线；合并前须复核回退风险并在 tip 上重跑 15 门。

### 合并成本估算
- 单轮 15 门耗时档：**大（>40 分钟）**（内核 +405 行含新增 `calc.c`，夹具 +816 行，集成分支复核面最大）。
- 建议合并顺序：**第 4 位（最后）**。

---

## 本组小结

- **可合**：无。其余 4 个分支均需先在 tip 上重跑门禁；`integration/1210-night` 虽有旧快照 GREEN 记录，但 tip 需复验。
- **需重跑门禁**：
  - `probe/cjkwrap-1207` — 小面（内核 +62/-3，夹具 +439），无门禁证据，需去重核对主线同类改动。
  - `gui4-patches` — 中面（14 内核文件 +377/-22），无门禁证据，GUI 两侧重叠较多。
  - `feat/hw-1206` — 大面（新增 nvme/devreg/hwprobe 三源 + 3 夹具），无门禁证据，警惕旧基线 shell/kernel/build.sh 回退。
  - `integration/1210-night` — 大面（集成分支，内核 +405、夹具 +816），旧快照 GREEN 但 tip 未验，复核面最大。
- **不进 main**：`feat/smp` — SMP/ACPI 已在主线，分歧的陈旧 AHCI 骨架合入会回退主线实现。
- **建议合并顺序**：`probe/cjkwrap-1207` → `gui4-patches` → `feat/hw-1206` → `integration/1210-night`；`feat/smp` 不参与。
- **待补/遗留**：
  - 四个"需重跑门禁"分支的 tip 15 门结果均待跑（本次为只读分析，未执行门禁）。
  - `gui4-patches` 无独立测试夹具，门禁中需补 GUI 像素/日志对账覆盖。
  - `integration/1210-night` 的 MERGE-20261210 运行时工作树 DIRTY，需确认该未提交条目是否已纳入后续提交。
