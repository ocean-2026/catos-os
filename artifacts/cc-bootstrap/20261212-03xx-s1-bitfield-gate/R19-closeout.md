# R19 自举线跨夜收口稿（供 06:50 合成）

> 基线 HEAD `4e63a80`（代码 `f721138`）。本稿覆盖整夜 R19：各刀 commit + 证据、终值、余量墙、
> 延后项与门槛、明天第一刀预置条件。所有 guest/QEMU/门禁项标 **NOT RUN**；本窗未起 `qemu-system`、
> 未重链内核、未 push、未碰 `catos-merge`、凭证未入日志。

## 1. 主干终值（宿主链实测）

| 指标 | 终值 | 备注 |
|---|---|---|
| code（OB_MAX 131,072） | **129,922 B**（余 **1,150 B**） | 主干未落 variadic |
| tokens（32,500） | 30,034（余 2,466） | 非瓶颈 |
| 源码（172,032） | 149,106 B | — |
| data | 89,316 B | — |
| conformance | **75 PASS / 5 FAIL** | 016/017 int64、034/035/036 variadic |
| 宿主固定点 CC2==CC3 | **219,262 B** md5 `c7ed5324d2e727ec10dd129a5aa9763d` | sha256 `433c27ea…39d00` |
| repro | **P1–P9 GREEN**，P9 返回 3 | fptr 局部槽间接调用 |
| 树内状态 | 仅预存未跟踪 `sha256-prebuilt.txt` | 不纳入 commit |

## 2. 各刀 commit + 证据

| 刀 | commit | 内容 | 证据目录 |
|---|---|---|---|
| 刀1 headers | `935e07d` feat；`024b940`/`1282593`/`cdeb87c` 文档/证据/要点 | 057/058/060/065 headers 占位类型（iso and 别名、浮点字面量容错、float·double·noreturn·alignas 识别） | `artifacts/cc-bootstrap/` R19-刀1 |
| 刀2 bitfield 占位 | `bd76427` feat；`5401456`/`ed5edd1`/`6cebc53` 文档/证据/要点 | 024–027 声明吞 `:N` 宽度，槽位按完整宽度落位；真实打包归 M1b | R19-刀2 证据 |
| 刀3 variadic | `1e03961`/`51c4faf`/`1457e6a` | **用户拍板 C 整批延后**；不抬池；决策理由进 §18 | 预算卡/评估稿 |
| 刀4 fptr 局部槽 | `eb42b40` feat；`299639b`/`e8eed53` 文档/证据 | typedef fptr 经局部槽变量间接调用；repro P9 接入 | R19-刀4 |
| 刀5 allocprobe | `ff3e89d` fix；`fb796da` 文档 | 探针堆窗口镜像 `USER_HEAP_MAX 0x200000`；注释债标注未 guest 复测 | `20261212-0154-allocprobe/` |
| 刀7 回收一波 | `467d6fe` R1 / `467c4ab` R2 / `f721138` R3；`0361420`/`8f46868`/`fa4f294`/`30dabcc` | 三组纯死代码摘除，code 130,961→**129,922**（释放 **1,039 B**）；各过两遍 conformance + 固定点 + P1–P9 | `20261212-0210-code-reclaim/` |
| 刀8 variadic 就绪包 | `fdec27d`/`d0ea3b2`/`70a71ec`/`8b78ce1`/`25d5c7c`/`3eec83f` | A 省略号 +314（可落）；全量 +1,259（超 109，禁落） | `20261212-02xx-variadic-landing/` |
| 刀9 回收二波 | `a97abd6`/`cb8f36d`/`ce76d0f` | 纯死代码矿脉挖干净，**code 回收 0 B**；3 个 BSS 孤儿 data 12 B 暂缓 | `20261212-02xx-code-reclaim2/` |
| 刀10 variadic 减重 | `88558af`/`96f8c23`/`4e63a80` | 全量 +1,259→**slim +943**（余 207，真实池可落）；78/2、固定点 `ec2129a7…` | `20261212-03xx-variadic-slim/` |
| 刀11 S1/bitfield/门禁 | 本轮文档证据（未 commit 代码） | S1 实测 +661 下界；bitfield 账单；八项 NOT RUN 合并卡 | `20261212-03xx-s1-bitfield-gate/` |

> 刀7 三段固定点：R1 219,979 B `909b76f9…` / R2 219,606 B `831c1fd9…` / R3 219,262 B `c7ed5324…`；
> 逐段 CC2==CC3 通过。

## 3. variadic 落地包（停 scratch/artifacts，待用户拍板）

两包均已 `git apply --check` 过基线；代码未进主干。落地命令与预期四值：

### 3.1 推荐：全量 slim（034–036）
```sh
cd /home/user/work/catos-cc-boot
git apply artifacts/cc-bootstrap/20261212-02xx-variadic-landing/variadic-full-slim.patch
```
| 预期 | 值 |
|---|---|
| code | 130,865 B（**Δ +943**，落完余 **207 B**） |
| conformance | **78 PASS / 2 FAIL**（仅剩 016/017） |
| 固定点 | 220,221 B md5 `ec2129a749f434784ae20ac2033de36a` |
| repro | P1–P9 GREEN，P9=3 |

### 3.2 兜底：A 仅 034（省略号形参）
```sh
git apply artifacts/cc-bootstrap/20261212-02xx-variadic-landing/variadic-034-only.patch
```
| 预期 | 值 |
|---|---|
| code | 130,236 B（**Δ +314**，落完余 **836 B**） |
| conformance | **76 PASS / 4 FAIL**（016/017/035/036） |
| 固定点 | 219,576 B md5 `b1a25a80afc78fcff89607a5aec867d0` |
| repro | GREEN |

### 3.3 一条式验收链（落地后一遍跑完，打印 conformance 数 / 固定点 md5 / 余量 / repro）
见 `variadic-landing.md §5.3`。任一门红回滚：`git checkout -- kernel_v25/extapp/cc.c`（未 commit 前）；已 commit 则 `git revert <commit>`。

### 3.4 若用户不同意全量、只落 A
- 仅吞省略号形参；035/036 的 `va_list` 类型与 `va_start/va_arg` 内置占位不进；
- 余 836 B，留更大回退空间；035/036 仍 FAIL，真实栈取参延后。
- overpool 全量（+1,259，超 109）已归档 `variadic-full-overpool.patch`，**勿落**。

## 4. 延后项与触发门槛

| 延后项 | 现状 | 实测/估计 Δcode | 触发门槛 |
|---|---|---:|---|
| variadic 真实栈取参（035/036） | 包内仅占位返回 0 | slim 全量 +943（已可落）；真实取参未计 | 包先落地过固定点/14 门；guest 运行时复核 |
| int64 S1（016/017 存储/截断） | scratch 原型，017 rc=0、016 有符号通道未通 | **下界 +661**；可交付外推 **+700~850 B** | **code 余量 ≥ 约 850 B**；先定 variadic 去向；固定点 + conformance 无回退 |
| int64 S2（64 位运算/传参返回/回读） | 未做 | 估 **510–760 B code** | S1 固定点 + 14 门绿；8 B 偏移全表与 vprobe/stack 组复跑 |
| bitfield M1b 真实位打包 | 024–027 占位 | 估 **550–700 B code** + **~1.5 KiB data** | 按 B1→B2→B3/B4 分步；每步实测 Δcode；`--strict` 复核静态表 |
| 浮点真值 | 字面量占位 | 未估 | 独立刀，不挡 int64/bitfield |

详细分层账单：`int64-s1-measure.md`、`bitfield-m1b-measure.md`；门禁待办：`gate-window-todo-card.md`。

## 5. 明天第一刀预置条件

- **若 06:50 用户点头落全量**：直接执行 §3.1 命令，验收按 §3.3；落完 code 余 **207 B**、78/2、固定点 `ec2129a7…`/220,221 B、repro GREEN。
- **若只落 A**：执行 §3.2；落完余 **836 B**、76/4、`b1a25a80…`/219,576 B。
- variadic 落地后，下一候选按余量排序：S1 需余 ≥850 B（全量落完只剩 207 B，不够；A 落完 836 B 仍紧）；bitfield 需 550–700 B + data 1.5 KiB。**code 池是先触顶的墙，token 不是瓶颈。**

## 6. NOT RUN（本窗无 QEMU，留门禁窗口）

allocprobe guest 堆区间复测；cc 客人态双段固定点（G5）；`check_link_layout.py --strict`；全量 14 门；
035/036 `va_arg` 真实栈取参；int64 64 位运算与 guest 回读；浮点真值；位域掩码接线。
卡点条件、可复制命令、判据、占窗方见 `gate-window-todo-card.md`。

## 7. 本轮待提交（文档/证据，无代码）

- 修改：`int64-fix-draft.md §6.1`、`variadic-landing.md §6`、任务台账 D-057、全局待办总表 §18.5 刀11 行 + 余量墙。
- 新增：`20261212-03xx-s1-bitfield-gate/` 三件套 + 本稿；回复要点 `20261212-02xx-…-要点.md`。
- `cc.c` / `repro.sh` / conformance 结果零改动；OB_MAX 131,072 完好；抬池测量副本在 scratch 已弃，不进 commit。
