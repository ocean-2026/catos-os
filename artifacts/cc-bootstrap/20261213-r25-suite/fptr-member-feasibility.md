# R25 成员/箭头 fptr 调用与重赋值 postfix 链 —— scratch 可行性实测（NOT RUN，未落地）

- 起跑：2026-12-13 R25；分支 `p58/1212`；主 `cc.c` md5 `3dd2f0865e448b6b3540ddd2378d290c`（R24-刀3 后），**原型全程 confined 在 `/tmp/r25scratch/`，主树零污染**。
- 目标探针：d22-struct-fptr-member、d49-l1-member-call、d50-l1-member-assign-other、d51-l1-arrow-call。

## 1. 基线复现（base_host）

四条均在结构体成员声明处 parse 失败：`cc: member name expected [token: punct (]`，rc=1。
根因：`parse_struct_def`（cc.c:2737-2743）`parse_type` 之后直接取成员名；fptr 声明符 `int (*fp)(int,int)` 的 `(` 不是标识符，命中 2742 报错。这是 p47 类「结构体成员 fptr 声明符 + 签名元数据」缺口，不是单纯 postfix 尾 `(` 检测问题。

## 2. 原型改动（scratch `cand.c`，两处）

1. `parse_struct_def`：`parse_type` 后若当前为 `(`，按 `(*name)(params)` 解析：吞 `*`、取名、吞 `)`、按深度跳过形参表；置 `mptr=1`。
2. `gen_lvalue` 成员链尾：`obj_ptr && !obj_arr` 且尾随 `(` 时，`push_args` → `e_ld_eax_ptr` → `call eax` → 清栈，按间接调用发码。

## 3. 实测数字（抬池 scratch `cand_big.c`，OB_MAX 131072→262144 仅读数）

| 量 | 基线 | 原型 | Δ |
|---|---:|---:|---:|
| code | 130,437 | **131,348** | **+911 B** |
| data | 89,313 | 89,362 | +49 B |
| image | 219,774 | 220,734 | +960 B |

- 未抬池时原型自编译即 **code buffer overflow**（code 触 131,072 上限）。
- 落地余量：131,072 − 131,348 = **−276 B（溢出）**；当前 R25 单刀上限 **235 B**（落地余 ≥400），615 单刀硬上限同样超。
- 功能未达成：d22/d49/d50/d51 原型仍 parse 失败（声明符解析与形参表跳过未正确收尾，报 `expected ; instruct [token: id 'int']` / `[token: punct }]`）。

## 4. 判定与留档

- **NOT RUN（不落主干）**：Δcode +911 B 超 235 预算 / 615 上限，且功能未过；不 commit 半成品。
- 该簇属结构 postfix/声明符扩展，需专窗：① 正确的 `(*name)(params)` 声明符解析（含签名/元数据登记，对齐 `parse_fptr_local`）；② 成员 fptr 调用/重赋值链路；③ 全量 72 探针 + conformance 双跑 + 固定点 + P1–P9 + 红线回归门。
- 后续若要重做：先在 scratch 把声明符解析改对、d22/d49/d51 转 42 且 d48/d59/d62/d65 不回归，再抬池读 Δcode；Δ ≤ (新余 − 400) 才落。
- 否决备忘：不要重推 R24 已否决的「unary `*` 无条件字节加载」（回归 d48/d59/d62/d65）。

## 五、下一窗起手式（R26 补记）

1. **先改对声明符解析**（根因所在，别再从 postfix 尾 `(` 检测入手）：参照 `parse_fptr_local`（cc.c:2192–2230）登记签名/元数据；`parse_struct_def` 在 `parse_type` 之后识别当前 `(` → 吞 `*`、取成员名、吞 `)`、按括号深度跳过形参表，登记成员 fptr 标记与签名，不要在成员名处抛 `member name expected`。
2. **再补成员链调用/重赋值链路**：`gen_lvalue` 成员链尾遇尾随 `(` 时 `push_args` → `e_ld_eax_ptr` → `call eax` → 清栈；成员 fptr 重赋值（`= 其它 fptr` / `= 函数地址`）走对应载入与存值路径。
3. **回归门槛（全过才落）**：d22/d49/d50/d51（含 d44 `(*pp)[i]`）转 42；d48/d59/d62/d65 零回归；conformance 双跑不回退；固定点 CC2==CC3；repro P1–P9 GREEN；红线 139/0/5、pa3/pb7 不变。
4. **预算判定**：当前单刀上限 **235 B**（落地余 ≥400、自举余 ≥300）。先在 scratch 改对声明符、探针转绿后抬池读 Δcode；Δ ≤ (新余 − 400) 才整刀落。236–635 B 先做宿主层结构回收（S-a/S-b/S-c，逐个单独 commit、每组单独过全量回归门）；回收仍不足即回 B5 非池活，不硬落。
5. **已否决勿重推**：unary `*` 无条件字节加载（回归 d48/d59/d62/d65）。

## 六、R28 复核（2026-12-13）
- 回收窗复评：fptr 簇仍超预算。R25 原型实测 Δcode **+911 B**（130,437→131,348），远超单刀上限 **235 B**；声明符解析未收尾、探针未转绿。要转绿须同时打通声明符解析 + 成员链调用/重赋值，无法只做 parse 侧小额补丁。
- 决策：继续挂起 NOT RUN；待专窗按第五节起手式先改对 `(*name)(params)` 解析，探针 d22/d49/d50/d51（含 d44）转 42 且 d48/d59/d62/d65 不回归后抬池读 Δ，Δ ≤（新余−400）才落。
