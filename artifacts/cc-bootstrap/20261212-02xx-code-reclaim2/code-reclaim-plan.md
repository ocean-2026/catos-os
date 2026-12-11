# 第二波 code 池回收审计（R19，2026-12-12 02:xx）

> 口径：纯静态审计 + 宿主链实测，**不起 QEMU、不抬池落地**；唯一临时抬 `OB_MAX` 仅在 scratch 副本读数、已回退、不进 commit。主干工作树 `cc.c` / `repro.sh` / conformance 结果本轮**零改动**。
> 基线：HEAD `3eec83f`，代码 HEAD `f721138`；code **129,922 / 131,072（余 1,150 B）**；tokens 30,034 / 32,500（余 2,466）；data 89,316；conformance **75/5**；固定点 `c7ed5324…`/219,262 B；repro P1–P9 GREEN。

## 1. 目标与结论

- 目标：再扫一轮**无引用 / 传递孤儿**，code 回收 ≥300 B（底线 ≥109 B，刚好 109 只算能落、无回退余量），为 variadic 全量（+1,259 B，当前超池 109 B）腾出余量。
- **实测结论：第二波纯死代码 code 回收 = 0 B。** 第一波（刀7）已把全部定义-only static 函数与传递孤儿摘除；本轮静态复扫未发现任何还能摘出 code 体积的纯死函数。code 余量维持 **1,150 B 不变**，全量包仍超池 **109 B**。
- 唯一摘得动的是 3 个未被读取的 BSS 标量；实测 **code 0 B、data 12 B**，不解 code 墙，故本轮**未落**（详见 §2）。

## 2. 扫描方法与覆盖

| 方向 | 做法 | 结果 |
|---|---|---|
| static 函数定义-only | 正则提取全部 `static <ret> name(...)` 定义/原型，逐个统计标识符出现次数；117 个 static 函数最低引用次数 = 2（定义 + 1 个真实调用点），无 1 次引用者 | 0 个定义-only 残留（第一波 10 个已清） |
| 传递孤儿 | 对 2 引用函数逐一回查第二处文本：均为真实调用点（非注释/字符串/原型自指）；链上 pp_e_*、cexpr_*、e_* 优先级/发射助手各自有上游调用 | 无传递孤儿 |
| 未用 `#define` | 15 个宏逐个计数，除两条注释外全部 ≥2 次引用 | 0 个未用宏 |
| 未读全局 | 穷举 `g_*` 标识符，引用 ≤2 者逐个回查 | 3 个 BSS 标量孤儿（§3） |
| 永假宏分支 / 调试路径 | 全文件 `#if/#ifdef` 仅两处 `CC_HOST` 构建开关（cc.c:30–40、:3211–3213，按纪律保留）；无 `g_debug`/printf/fprintf 调试路径 | 0 个可摘分支 |
| 注释 | 注释不占 code，未计入回收 | — |

## 3. 候选组明细

### 3.1 纯死代码、行为零变化（本轮测量后**暂缓落地**：code 收益 0，只减 data）

| 组 | 文件:行 | 现状 | 实测释放 | 风险 | 验证方式 | 分类 |
|---|---|---|---:|---|---|---|
| D-2a | `kernel_v25/extapp/cc.c:2559` `static int g_api_slot = -1;` | 仅声明一处，全文件无读取/写入（`g_api_slot_addr_code` 是另一符号，勿混） | **code 0 B**；data 4 B | 极低：未被任何路径引用 | scratch 摘除后宿主自编译 code 仍 129,922；conformance/固定点/repro 应不变 | 纯死代码、行为零变化 |
| D-2b | `kernel_v25/extapp/cc.c:1908` `static int g_brk_base, g_cont_base;` | 仅声明一处，`g_brk`/`g_cont` 栈数组在用，这两个 base 标量无读取 | **code 0 B**；data 8 B | 极低 | 同上 | 纯死代码、行为零变化 |

- 合并摘除实测（scratch 副本 `cand1.c`）：code **129,922 B（不变）**；data 89,316 → **89,304（-12 B）**；源码 149,106 → 149,043；tokens 30,034 → 30,021。
- **为何不落**：code 墙（131,072）才是当前瓶颈，data 池余 41,756 B 宽裕；摘除对 variadic 全量超池 109 B 毫无帮助，反而要各跑一遍 conformance 两遍 + 固定点 + repro 占门。留作后续随手清理，不占本轮窗口。

### 3.2 等价改写 / 共用分支 / CC_HOST 专用块（**只出方案，本轮一律不落**）

| 方向 | 说明 | code 增量 | 风险 | 处置 |
|---|---|---:|---|---|
| 重复短发射序列合并 | 若干 `e_*` 叶子助手与局部 push/mov 序列存在形近重复，可抽共用助手；属等价改写 | **NOT MEASURED**（需 scratch 逐组读数） | 中：改动 codegen 发射顺序，须 conformance 回归 + 固定点复核 | 另起一轮，逐组单独测释放字节，任一门红即回退该组 |
| 共用等价分支 | 解析/发射中重复的判定与落槽分支可合并 | NOT MEASURED | 中：须逐例比对 AST 槽位 | 同上，plan-only |
| `CC_HOST` 块 | cc.c:30–40、:3211–3213 宿主 shim 构建开关 | — | 落 guest 编译期被剔除，但宿主链依赖 | **保留，不摘** |

> 第二波要补回 ≥109 B 只能走 §3.2 等价改写路线；该路线本轮纪律禁止落地，且 code 收益尚未实测，不得按估算硬塞。

## 4. 本轮重测：variadic 两包（新基线复跑，基线 code 未变）

在 detached scratch worktree（基线 `3eec83f`）内重新应用两包并全量验证；主干零改动。数字与刀8 预研一致，复跑确认无漂移。

### 4.1 A 包（034-only，真实池可落）

- 应用 `variadic-034-only.patch`，真实池构建：code **130,236 / 131,072（余 836 B，+314）**；data 89,316；源码 149,389；tokens 30,085；image 219,576 B。
- conformance **76/4**（FAIL 016/017/035/036；034 翻绿），两遍剥离第 3 行时间戳后逐字节一致。
- 宿主固定点 CC2==CC3：**219,576 B**，md5 `b1a25a80afc78fcff89607a5aec867d0`，sha256 `1fcd822dc0255ed84cd1a86db6e933066034815caf2d3beda439fbf259fc02fd`。
- repro **P1–P9 GREEN**（P3 自举复现 `b1a25a80…`；P9 局部槽 fptr 返回 3，无回退）。
- 证据：`logs/A-conformance-run{1,2}.md`、`fp/A/host-fixedpoint.txt`、`repro/A.log`。

### 4.2 全量包（034–036，仍超池 109 B，禁止直接落地）

- 应用 `variadic-full-reference.patch`，**真实池**自编译：`code buffer overflow`（code 触顶 131,072，image 220,462 B 截断）。
- 临时抬 `OB_MAX 131072→262144` 的 scratch 副本读数：code **131,181 / 131,072（超池 109 B，Δcode +1,259）**；data 89,366；源码 150,490；tokens 30,263；image 220,571 B。抬池改动仅在副本，未 commit。
- conformance **78/2**（仅 016/017 FAIL；034/035/036 全翻绿），两遍逐字节一致。
- 宿主固定点 CC2==CC3（抬池 scratch）：**220,571 B**，md5 `6ffffc57c40619187dc4b2b6ddba6ce7`，sha256 `5f37732cb8c74d7746dc639f56e3ed1ced6aba36edbfe887826dfe16f93d8843`。
- repro **P1–P9 GREEN**（对齐抬池副本源码后 P3 自举复现 `6ffffc57…`；P9 无回退）。
- **锚点复核（防上一轮重复替换坑）**：内置占位分支在 `gen_postfix` 仅出现 1 次；`sym_t *s = lfind(t->sp, t->len);` 基线下有 2 处（:1530 gen_postfix、:1861 gen_assign_expr），补丁只命中 :1530 一处，:1861 未被改写；diff 5 个 hunk 行号/位置逐一核对，未只信 rc=0。
- 证据：`logs/full-conformance-run{1,2}.md`、`fp/full/host-fixedpoint.txt`、`repro/full.log`。

## 5. 状态判定

- 全量包：**仍差 109 B，真实池不可落**；余量 1,150 B < 全量需求 1,259 B。
- A 包：**可落**，落完余 836 B，作为兜底保留。
- 要让全量进池，缺口只能靠 §3.2 等价改写实测回收 ≥109 B（建议留 ≥300 B 扛回退），或另起容量变更走堆审计 + `--strict` + 14 门复核（本窗无 QEMU，否决）。

## 6. NOT RUN（本窗无 QEMU）

guest/QEMU 运行时值、内核重链、`check_link_layout.py --strict`、全量 14 门、cc 客人态双段固定点、allocprobe guest 堆区间复测。本轮结论基于静态分析 + 宿主门禁，guest 复核留门禁窗口。
