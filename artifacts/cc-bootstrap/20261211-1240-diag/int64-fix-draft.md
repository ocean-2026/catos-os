# int64（016/017）修法草案 —— 未应用，判据 NOT RUN

## 1. 现状（读码）

- 类型入口 `parse_type()`（`cc.c:1953`）只产出 `sz`（字节数）+ `is_ptr`；
- `long` 固定 4 字节（`cc.c:1993`），`long long` 直接拒绝：
  `cc.c:1966  err_set("long long (64-bit) not supported yet"); return 0;`
- 没有任何表达式类型表：`grep -n "g_expr_sz\|expr_sz\|g_lsz"` **零命中**；
- 宽度只有两档：`sz==1` 走 8 位，其余一律 32 位
  （`cc.c:1124/1132/1305/1414/1439/2191`），没有 8 字节的 load/store 序列。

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
