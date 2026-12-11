# int64 S1 完整原型测量（scratch-only，未落地）

> 轮次：R19 收尾第三件；基线 commit `4e63a80`（代码 HEAD `f721138`），基线实测
> **code 129,922 / 131,072（余 1,150 B）**，data 89,316，tokens 30,034，源码 149,106，
> conformance 75/5，固定点 `c7ed5324…`/219,262 B。
> 测量法：scratch 副本临时抬 `OB_MAX 131072→262144` 只读 code 体积；抬池副本不进 commit、
> 不进主干。本原型代码一律停在 `/home/user/work/r19s1/work/`，用完即弃。
> 口径：以下 Δcode 都是对基线 129,922 的实测差值，不是估算。

## 1. 分层叠加实测（每层单独测真实池 code）

| 层 | 内容 | code B | Δcode | data B | 源码 B | tokens |
|---|---|---:|---:|---:|---:|---:|
| 基线 | — | 129,922 | — | 89,316 | 149,106 | 30,034 |
| A 解析段 | `parse_type` 二次 `long` → `sz=8`，去掉 `long long` 拒绝 | 129,977 | **+55** | 89,279 | 149,123 | 30,046 |
| C 8 B load/store | 新增 3 个 edx 发射助手；`gen_load` 本地/全局 `sz==8` 分支；两处 store `sz==8` 分支 | 130,431 | **+509** | 89,279 | 149,640 | 30,196 |
| D 宽度通道 + 拒绝 | 新增 `g_val_sz`；load 回填值宽度；`gen_binary` 左/右操作数 `sz==8` 前置 `err_set` 拒绝 | 130,583 | **+661** | 89,355 | 149,855 | 30,234 |

分层增量：
- A→C：**+454 B**（edx 助手 3 个定义 + load/store 两个本地分支 + 两个全局分支 + 两处 store 分支）。
- C→D：**+152 B**（宽度全局 + 两处拒绝判断）。

## 2. 原型覆盖到什么、还缺什么

### 已做进原型（scratch）
- `long long` / `unsigned long long` 解析为 `sz=8`。
- 本地槽：`local_new` 既有 `sz>4?sz:4` 已给 8 B 槽位（无额外 code）。
- 8 B load：低 32 → eax，高 32 → edx（本地 `[ebp+off]` / 全局 `[eax]`）。
- 8 B store：低 32 → `[eax]`，高 32 → `[eax+4]`。
- 表达式值宽度通道 `g_val_sz`；binop 见 64 位操作数即报错拒绝（不伪装算对）。

### 原型未做（仍是 S1 缺口，未计入上表 +661 的硬成本）
- **8 B 帧对齐**：槽位按 4 B 递增，8 B 变量未做 8 字节对齐圆整；i386 下非严格必需，但是规范槽位。
- **全局 8 B 初始化/存根**：全局 `unsigned long long` 常量落 data 的 8 B 写路径未接。
- **有符号路径 016 仍报错**：`long long x = 1;` 在宿主原型上 rc=1（`type expected [token: id 'x']`）；
  `unsigned long long x = 1;`（017）rc=0 出 74 B 镜像。有符号声明/截半通道未通。
- 表达式到 `int` 的显式截断通道（`(int)x` 取低半）未单独校验。

### 宿主回归（host codegen 逐字节比对）
- 基线 host cc 与 s1d host cc 对 `001…017` 用例逐字节比 `.ce`：**17 例逐字节一致**，
  仅 016/017 不同（预期内：原本被拒绝，现在进入解析/存储路径）。既有用例无回退。
- 固定点（CC2==CC3）、conformance 全量、repro **NOT RUN**：原型停在 scratch，未走
  `verify_bootstrap.sh --host`，也未 guest 复核。

## 3. 完整 S1 的 Δcode 口径（替换 1.5–2.5 KiB 粗估）

- **实测下界：+661 B**（解析 + 槽 + 8 B load/store + binop 拒绝，见 §1 D 行）。
- 把 §2 缺口补成可交付 S1（对齐圆整、全局 8 B 存根、有符号声明/截断通道），按同类分支
  增量外推约 **+700 ~ +850 B code**；data 变动很小（原型 D 行 +39 B，主要是串/槽）。
- 旧粗估 1.5–2.5 KiB **废弃**；以本卡为准。token 非瓶颈（D 行 +200，余 2,266）。

### 落地门槛（判据稿回填）
- **code 余量 ≥ 约 850 B** 才值得开 S1（取外推上沿留回退余量）；当前余 1,150 B 虽数值上
  够下界，但 S1 属独立刀，须先过固定点 + conformance 无回退 + 14 门绿，不在本跨夜窗落地。
- 开 S1 前必须先落定 variadic 包或明确延后，避免两刀在同一 207 B / 余量墙上叠加。

## 4. S2 缺口分块与量级估计（未原型化，NOT RUN）

| 块 | 内容 | 估计 code | 备注 |
|---|---|---:|---|
| S2-a 64 位加减 | `edx:eax` 带进位 `add/adc`、`sub/sbb` | 120–180 B | 两条 binop 分支 + 进位发射 |
| S2-b 64 位乘除/取模 | 全 64 位 `mul/div`（edx:eax），当前 32 位 `imul/idiv` 路径 | 180–260 B | 风险最高，除法/余数高位 |
| S2-c 64 位比较 | `cmp` + `sbb/setcc` 高位参与 | 60–100 B | 比较链复用 setcc |
| S2-d 传参/返回 | 栈参数 8 B 偏移全表、`edx:eax` 返回约定 | 150–220 B | 改参数偏移全表，须与 vprobe/stack 组复跑 |
| S2-e guest 回读 | 大整数经 `.ce` 往返、宿主/guest 双段固定点 | 0 code（验证成本） | 挂 QEMU 门禁窗 |

- S2 合计估计 **约 510–760 B code**（不含验证）；前置条件：S1 固定点成立 + 14 门绿。
- S2 在客人态算对一个大整数回读之前，所有 64 位算术都保持前置拒绝，不许静默错码。

## 5. 本卡证据位置
- scratch 源（用完即弃）：`/home/user/work/r19s1/work/base.c / s1a.c / s1c.c / s1d.c`；
  测量脚本 `/home/user/work/r19s1/measure.sh`。
- 本目录：`int64-s1-measure.md`、`bitfield-m1b-measure.md`、`gate-window-todo-card.md`。
