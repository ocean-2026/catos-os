# R39 fptr 链尾四段 —— scratch 实测（NOT RUN，未落地）

- 起跑：2026-12-13 22:0x；分支 `p58/1212`；主树 `cc.c` 零改动（git status 仅 foreign 未跟踪件）。
- 原型 confined：`cand.c`（A+B）、`aonly.c`（仅 A），随本目录留存；`.ce` 产物 gitignored。
- 基线（R38 落地后实数）：code **133,150** / data **89,477**；code slack **6,114 B**（OB_MAX 139,264）。

## 1. 五探针基线诊断（改前）

| 探针 | 段 | 改前诊断 |
|---|---|---|
| d22-struct-fptr-member | ① 成员 fptr 调用 | `member name expected [` `(` `]` |
| d49-l1-member-call | ① 成员 fptr 调用 | 同上 |
| d50-l1-member-assign-other | ② 成员 fptr 重赋值 | 同上 |
| d51-l1-arrow-call | ③ `->` 调用 | 同上 |
| d44-double-star-idx | ④ 双指针下标 | `expected ; [` `[` `]` |

根因（①②③共同前置）：`parse_struct_def` 在 `parse_type` 后直取成员名；fptr 声明符
`int (*fp)(int,int)` 的 `(` 不是标识符，命中 `member name expected`。这是声明符解析缺口，
不是单纯 postfix 尾 `(` 检测问题。

## 2. scratch 原型两处改动

- **Patch A（声明符解析，①②③共享前置）**：`parse_struct_def` 识别 `(*name)(params)`：
  吞 `*`、取名、吞 `)`、按括号深度跳过形参表；登记 4-B 指针槽（mptr=1, msz=4）。
- **Patch B（成员/箭头尾调用发码）**：`gen_postfix` 末尾 `gen_lvalue(s,1)` 后遇尾随 `(`，
  `push_args` → `call eax` 间接调用（①③）。

## 3. 实测 Δcode（宿主固定点链，CC2==CC3）

| 原型 | code | data | Δcode | Δdata | 固定点 |
|---|---:|---:|---:|---:|---|
| 基线（main cc.c） | 133,150 | 89,477 | — | — | PASS |
| A-only（仅声明符） | 133,807 | 89,529 | **+657** | **+52** | PASS |
| A+B（声明符+尾调用） | 133,988 | 89,529 | **+838** | **+52** | PASS |

- B 段尾调用钩子在 A 之上的 on-top Δcode = 133,988 − 133,807 = **+181 B**，Δdata 0。
- A+B 固定点 md5 `af84714282750085c3255f6b8460fcf4`，image 223,541 B，CC2==CC3 字节一致。
- 分段归属（诚实口径）：
  - **① 成员 fptr 调用**（d22/d49）：依赖 A 前置 + B 钩子；B on-top +181 B。
  - **② 成员 fptr 重赋值**（d50）：复用既有成员赋值/存值路径，无新增发码；on-top Δcode ≈ 0。
  - **③ `->` 调用**（d51）：与 ① 共用 B 钩子；on-top +181 B。
  - **④ 双指针下标**（d44）：未打补丁，Δcode 0；缺口仍开。

## 4. 运行态结果（ce_native32 native32）

- d22/d49/d50/d51：**parse-clean**（无 `cc:` 诊断），但 native32 **rc=139（SIGSEGV）**，
  间接调用跳到垃圾目标。
- d44：仍 parse 失败 `[`，rc=1。

### 未闭环根因（下一刀先解）

成员尾调用钩子在 `push_args` **之前**用 `gen_lvalue(s,1)` 把 fptr 目标载入 eax；而
`push_args` 逐参生成实参表达式，**会 clobber eax**（`gen_assign_expr` + `e_push_eax`），
目标被销毁，`call eax` 落进垃圾地址 → 段错误。

正确顺序应仿既有局部 fptr 调用（1644–1663）与成员赋值路径（1888–1894）：
成员链走到槽地址后，**先把槽地址压栈保存**，`push_args` 求值实参，再弹回槽地址、
`e_ld_eax_ptr` 取 fptr、`call eax`。栈上保存/恢复的槽位要与实参槽位严格对齐平衡。
另需复核：结构局部 `b` 的栈帧按 `struct size` 预留是否到位（`local_new` 1151–1154）。

## 5. 判定与预算

- **NOT RUN（不落主干、不 commit 代码半成品）**：四探针未转 42；①③ 段错误未闭环。
- 预算：A+B 原型 Δcode +838 B < 4,280 B（70% 余量闸）；落完 code 余 6,114 − 838 = **5,276 B**（≥400）。
  但因未绿，本轮不落地。后续 sizeof ≈+426、typedef 250–450 额度仍须预留。
- 回归门（落地前必须全过）：d22/d49/d50/d51 转 42；d48/d59/d62/d65 零回归；
  conformance 双跑不回退；固定点 CC2==CC3；repro P1–P9 GREEN；红线 139/0/5、pa3/pb7 不变。
- 段④ d44 与 fptr 调用是不同缺口（`(*pp)[i]` 括号解引用后尾随下标未接线），留档下一轮。

## 6. 下一窗起手式

1. 解 §4 槽地址跨实参求值的保存/恢复 ABI（栈平衡），先让 d22/d49/d51 native32 rc=42。
2. 复核结构局部栈帧预留；d50 重赋值 `b.fp=mul` 存值路径走通。
3. 绿后再抬池读最终 Δcode，按 A/B/C 段门禁分账（A 宿主静态+strict、B 客态固定点、C 全量 14 门+payload）。
4. 红线：不重推 R24 已否决的 unary `*` 无条件字节加载（回归 d48/d59/d62/d65）；未碰 float 057、main。
