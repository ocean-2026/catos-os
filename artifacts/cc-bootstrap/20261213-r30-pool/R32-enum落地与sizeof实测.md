# R32 实测留档：enum 落地 + sizeof 表达式 scratch（2026-12-13，`p58/1212`，宿主链）

> 口径：Δcode 取自 stage1 编译日志 `code N B`；基线 cc.c（enum 前）code 130,437 / data 89,313。单刀上限 235 B（落地余 ≥400、自举余 ≥300）。guest/strict/14 门/payload NOT RUN。

## 一、enum（144/148）—— 已落地，commit `bdee147c`

**改动**：
- `parse_type` 增 `enum` 分支：吞关键字、可选 tag、可选匿名 `{ ... }` body，枚举按 4-B int 占位。
- `is_type_kw()` 增 `enum` 分派，使局部 `enum color c` 走 `gen_local_decl`。
- 抽出共享 `enum_body()`，全局 `parse_enum` 与局部 `parse_type` 复用；枚举常量仍写 `g_const`，经 `c_find`/`cexpr_primary`/`const_size` 解析。

**实测 Δcode = +209 B**（130,437 → 130,646）；data +10 B（89,313 → 89,323）；image 219,993 B。≤235 B 单刀上限；落池余 426 B（≥400）。

**四门（实跑证据）**：
| 门 | 结果 |
|---|---|
| 套件双跑 | 300 例 / **283 PASS** / 17 FAIL（144、148 由 FAIL 转 PASS，image 74 B） |
| 固定点 | CC2==CC3，219,993 B，md5 `84ff9aead563b9ccfc8591a040f97e14`，code 130,646 / data 89,323 |
| repro | P1–P9 **GREEN**（P3 自举字节一致 84ff9aead563…） |
| 差分 | 67 yes / 72；红 d22/d44/d49/d50/d51 仍 FAIL，零回退；d48/d59/d62/d65 绿 |

## 二、sizeof 表达式（252/253/257）—— NOT RUN

**scratch 改动**：把 `double`/`float` 加入 `is_type_kw_at()` 类型关键字长度表（先解 257 的类型分派）。

**实测**：stage1 code 顶到池满 **131,072 B**（= OB_MAX），相对 enum 基线 130,646 增量 ≥ +426 B；超 235 B 上限且耗尽余池，整刀回退、不落主干。

**探针实跑（scratch host cc）**：
- 257 `sizeof(double)`：编译绿（类型分派已通）；真实主干仍 FAIL，待与表达式路径同刀。
- 252 `sizeof(&a)`：`sizeof expects type [token: punct &]` —— 表达式起 `&` 未进 gen_expr。
- 253 `sizeof(a[0])`：`expected ) [token: punct []` —— 后置下标链未在 sizeof 内解析。

**未接通的机制**：sizeof 操作数走受限表达式解析（gen_expr），从 `g_lv_sz`（对象/元素尺寸）/ `g_ex_psz`（指针尺寸）取宽；类型/表达式按 lookahead 分派。该路径未实现，故 252/253 未过。
**差量口径**：截断在池满，未能读出池满前真实增量；不得按 +426 B 当作精确 Δ。

## 三、typedef 数组（149）—— NOT RUN，本轮未实现

- 触点 `parse_typedef` 2844–2848：名字后只循环认 `*`，缺 `[dim]` 后缀；`alias_t` 无维度字段，使用处 `arr3 a = {...}` 按数组布局分配/初始化未接。
- Δcode 未实测（未在 scratch 实现），待下窗先 scratch 量 Δ 再判额度。

## 四、fptr 链尾四段 —— 本轮未补测实测字节

| 段 | 状态 | 备注 |
|---|---|---|
| 解析登记（前置） | 0 B（已实测 R29/R30） | 免费前置，不占额度 |
| 成员链间接调用 | 未补测 | d49/d51；gen_lvalue 成员链尾未挂 `push_args → e_ld_eax_ptr → call eax → 清栈` |
| 成员链重赋值 | 未补测 | d50；依赖同一链尾与符号地址登记 |
| `->` 形式 | 未补测 | d51；arrow 解引用已有 `e_ld_eax_ptr` |
| `(*pp)[i]` 多级下标 | 未补测 | d44；二级指针下标尺寸/步进 |

> R25 原型全包 +911 B 为早期上界（功能未过、声明符未收尾），**不是**本轮实测段 Δ；链尾各段实测字节待下窗 scratch 拆量。

## 五、纪律与基线

- cc.c md5 `f01e20091070e161fbe6fb541d364c8a`（enum commit `bdee147c`）；tracked 改动仅 results.md（套件证据行）。
- B5 未 PASS 不写 PASS；17 缺口继续分表；guest/strict/14 门/payload NOT RUN；未碰 float 057、main/catos-merge、未 push；红线 native32 本轮 NOT RUN。
