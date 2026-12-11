# int64（016/017）修法草案 —— 未应用，判据 NOT RUN

## 1. 现状（读码，2026-12-12 对 HEAD `e8eed53` 刷新行号）

- 类型入口 `parse_type()`（`cc.c:2032`）只产出 `sz`（字节数）+ `is_ptr`；
- `long` 固定 4 字节（`cc.c:2093` `else if (seen_long) *sz = 4;`，i386 ILP32）；
  `long long` 直接拒绝：`cc.c:2041  err_set("long long (64-bit) not supported yet"); return 0;`
  （`accept_kw("long")` 二次命中分支，`cc.c:2040-2042`）
- 没有任何表达式类型表：`grep -n "g_expr_sz\|expr_sz\|g_lsz"` **零命中**；
- 宽度只有两档：`sz==1` 走 8 位，其余一律 32 位，没有 8 字节 load/store 序列。

所以“接受 long long”不是改一个常量，而是给编译器补一套 64 位表示。

## 2. 分阶段方案

**S1 存储与截断（让 016/017 过）** 约 180–260 行
1. `parse_type`：`seen_llong` 标志，末端 `*sz = 8`（`cc.c:1993` 附近，注意 `seen_long` 分支）；
2. 局部变量分配：8 字节槽 + 8 字节对齐；`sym_t.sz` 已存在，只需 frame 计算按 8 对齐；
3. `gen_lvalue` 的 load / store 增加 8 字节路径：`mov eax,[p]` + `mov edx,[p+4]`，存回同理；
4. 截断转换 `(int)v`：只取 eax（现有 32 位路径天然如此，需显式断言 sz==8 时不清 edx）；
5. **拒绝策略**：`gen_binop` 若任一操作数 sz==8 → `err_set("int64 arithmetic not supported yet")`。
   宁可显式红，绝不生成“只算低 32 位”的错码。

**S2 运算与调用** 约 +250 行，风险最高
- 加减 `add/adc`、比较 `cmp+sbb`、乘 `mul`（32×32→64）、除取模调 `__divdi3` 风格例程；
- 位移按 cl 分支；有符号右移 `sar`/`shr` 两条路径；
- 函数传参/返回：i386 返回 `edx:eax`，栈传参 8 字节且参数偏移全表要重算。

## 3. 风险点

| 风险 | 说明 |
|---|---|
| 静默错码 | 只放松解析会得到“高 32 位是垃圾”的结果，比报错危险得多；S1 的算术前置拒绝是硬约束 |
| 结构体布局 | `st_member` 的 offset/对齐若按 4 算，`long long` 成员会错位，影响所有 struct 用例 |
| 参数偏移 | 一旦有 8 字节实参，`g_arg` 偏移链整体变化，ce/vprobe 会连带红 |
| 门禁 | 任何 codegen 改动都必须单独一轮 14 门 + QEMU 固定点，不能与几何/预算改动混跑 |

## 4. 建议：别先做 int64

按“改动面 / 风险”排序，更合适的最小类是：

- **init-list（040/041）**：`brace init on scalar` / `bad local array initialiser`，只动
  `gen_stmt` 的初始化分支与 `const_size()`，不碰类型系统，约 40–70 行；
- **multi-array（047/048）**：`expected ) [token: punct []`，参数声明里的多维数组降级为指针，
  只动 `parse_type` 的 `[` 处理，约 30–50 行。

两者都能在宿主层用 `repro.sh` 同款 pin 验证（编译通过 + cc2/cc3 字节一致），
不需要 64 位表示，也不会触碰 14 门里的内存布局判据。

## 5. 本轮判据

int64 行为 **NOT RUN**：没有任何 64 位代码被生成或验证。关闭 016/017 需要：
S1 落地 + 宿主编译通过 + cc2/cc3 字节一致 + QEMU 内实际算对一个大整数回读。

## 6. 2026-12-12 刷新：预算口径与可执行判据（未实现）

**预算墙（HEAD `e8eed53` 实测）**：code 130,961/131,072（余 **111 B**）；tokens 30,367/32,500（余 2,133）；源码 150,383/172,032。S1 估算 180–260 行，code 增量必然远超 111 B 余量——**int64 不能在当前 code 池内落地**，须先抬池（连带 B1 堆审计 + `--strict` + 14 门复核）或砍出对应死代码。token 不是瓶颈。

**S1 可执行判据（逐条可勾）**：
1. `parse_type`：二次 `long` 命中置 `seen_llong=1`，末端 `*sz=8`；不进现有 `seen_long` 4 B 分支。
2. 局部槽分配：8 字节槽 + 8 字节对齐；`sym_t.sz` 沿用，frame 偏移按 8 对齐。
3. `gen_lvalue` load/store 增 8 B 路径：`mov eax,[p]` + `mov edx,[p+4]`；存回 `mov [p],eax` + `mov [p+4],edx`。
4. 截断 `(int)v`：sz==8 时只取 eax，显式不清/不依赖 edx。
5. **硬约束**：`gen_binop` 任一操作数 sz==8 → `err_set("int64 arithmetic not supported yet")`；禁止生成“只算低 32 位”的静默错码。
6. 验收：016/017 宿主编译 rc=0 非空镜像；两遍 conformance 仅这两例翻绿、无回退；`verify_bootstrap.sh --host` CC2==CC3；S1 下算术仍显式红，不得伪装成算对。
7. NOT RUN：64 位加减/乘除/比较、函数传参返回 `edx:eax`、guest 大整数回读——属 S2，门禁窗口内补。

**S2 前置条件**：S1 固定点成立 + 14 门绿；栈传参 8 字节会改参数偏移全表，须与 vprobe/stack 组一起复跑。

### 6.1 2026-12-12 深夜 scratch 实测替换粗估（HEAD `4e63a80`，余 1,150 B）

> 详见 `../20261212-03xx-s1-bitfield-gate/int64-s1-measure.md`。以下为抬池副本实测 code 差值，
> 原型停 scratch，未落地；固定点/全量 conformance/guest 回读 NOT RUN。

- **S1 实测下界 +661 B**（分层：解析 +55；8 B load/store + 3 edx 助手 +454；宽度通道 + binop 拒绝 +152）。
- 补完对齐圆整、全局 8 B 存根、有符号声明/截断通道后，可交付 S1 外推 **约 +700 ~ +850 B code**；
  旧 1.5–2.5 KiB 粗估**废弃**。data 变动很小（原型 +39 B）；token 非瓶颈。
- **落地门槛：code 余量 ≥ 约 850 B** 才开 S1；开 S1 前须先定 variadic 包去向，避免两刀叠加在同一余量墙上。
- S2 分块估计：64 位加减 120–180、乘除/取模 180–260、比较 60–100、传参/返回 150–220 B；合计约 **510–760 B code**（不含验证）。
- 原型现状：017 `unsigned long long` rc=0 出镜像；016 `long long` 仍 `type expected`（有符号通道未通）；
  其余 17 例宿主 `.ce` 逐字节一致，无既有回退。
