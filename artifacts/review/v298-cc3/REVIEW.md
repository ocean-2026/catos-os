# v298-cc3 代码审查结论（只读审计）

- 审查时间：2026-12-27 10:51 (+08)
- 基线：main `3b5c3cc6`；分支 `feat/v298-cc3`；被审提交 `94cdd531`（feat(cc): v298-cc3 …）
- 被审改动（name-only diff，排除 artifacts/ 生成物）：
  - `kernel_v25/extapp/cc.c`
  - `tests/cc_conformance/gen_cases.py`
  - `tests/cc_conformance/results.md`
  - 新增 `tests/cc_conformance/cases/435…439-*.c`
- 审查方式：只读源码与用例文本；未跑全量门禁 / install-boot / QEMU，未编译被审文件，未修改任何被审源码；`sizeof` 核对在 `/tmp` 宿主探针完成，未落仓库。
- 对照证据（已由分支 REPORT.md 提供，本轮未复跑）：conformance 439/439、bootstrap CC2==CC3、Tier-0 rc=91、gate_all 21/21 + install-boot GREEN。

## 0. 硬红线核对

| 红线 | 结论 | 依据 |
|---|---|---|
| CE ABI append-only（不改 `src/`、`include/ce_abi.h`、syscall 槽位） | 合规 | `git diff main --name-only` 仅含 `cc.c` 与 `tests/`；无 `src/`、`ce_abi`、syscall 相关文件 |
| 不引入递归调用 | 合规 | 新增 `glob_struct_fill()`（cc.c:4679）为直线流程；仅调用既有 `st_member/cexpr_value/str_decode/name_eqn/err_set/at_op/accept_op/cur`，无自递归 |
| 不引入浮点 / SSE | 合规 | 新代码路径不触碰 `g_last_fp`/x87；标量折叠走整数 `cexpr_value` |
| freestanding 无 libc | 合规 | 未引入任何 libc 调用 |
| 不引入 GPL 代码 | 合规 | 无新增第三方代码 |
| 内核栈 / 大栈帧 | 合规 | `glob_struct_fill` 栈上局部仅若干 int/指针，未放大帧 |
| 堆保留预算余量为正 | 合规（见 §3.4） | 宿主探针 `sym_t=124`、`const_t=68`、`stdef_t=3116`，与头注释表一致；表内合计 2,795,424 B，余量 82,976 B |
| bootstrap 自举固定点 | 本轮未破坏（静态面） | 改动均在前端解析/元数据与数据段填充，未改 codegen 发射约定；固定点由 REPORT.md 实测 CC2==CC3 佐证 |

## 1. 缺口① 标识符长度放宽 — 核对

### 1.1 已放宽项

- 符号表名缓冲：`sym_t.name[NAME_MAX]`（cc.c:1444）；截断阈值 `len > NAME_MAX-1`（cc.c:1532）。
- 结构体成员名平面缓冲：`m_name[SMEM_MAX * MEM_NAME]`（cc.c:1554）；落盘两处阈值 `MEM_NAME-1`（cc.c:4527、4558）。
- 结构体标签：`TAG_MAX` 24→32（cc.c:81），`parse_struct_def` 落盘阈值同步（cc.c:4470）。
- enum 常量：`const_t.name[NAME_MAX]`（cc.c:1617），清零长度与截断阈值同步（cc.c:4652-4655）。
- 诊断缓冲 `tmp[64]`（cc.c:296）、全局类型报错 `q[NAME_MAX]`（cc.c:4791）随动。

### 1.2 stride 审计（无残留 `i*16`/`k*16`）

全部 `m_name` 寻址点已统一为 `MEM_NAME`：

- `st_member`：cc.c:1570
- 局部指定初始化：cc.c:3762
- 复合字面量：cc.c:3818
- `glob_struct_fill` 指定初始化器回查：cc.c:4696
- 成员落盘：cc.c:4528、4559

全仓 grep 未发现残留 16 B 成员 stride；其余 `*16` 命中均为十六进制换算/位运算（cc.c:379、696、980 等），与成员名缓冲无关。

### 1.3 遗留的长度上限（未随本轮放宽，见 Findings M2/N1）

- goto 标签名仍为 24 B 平面缓冲、23 字符截断：cc.c:3319、3327、3330-3332。
- typedef 别名名仍为 `TAG_MAX`(32)/31 截断：cc.c:1585、1608。
- 预处理器宏名 `PP_NAME=32`：cc.c:813（REPORT §6 已登记，属既有限制）。

## 2. 缺口② 自引用结构体指针 — 核对

### 2.1 m_st 保留

- 单声明：`d->m_st[idx] = mst;`（cc.c:4536，原 `mptr ? -1 : mst`）。
- 多声明：`d->m_st[i2] = mst;`（cc.c:4567）。
- 成员链生成：指针成员分支 `obj_st = mst`（cc.c:2207，原为 -1）；非指针结构体成员分支同样 `obj_st = mst`（cc.c:2214，未改）。

### 2.2 非结构体指针未被误改

- `parse_type` 入口 `*stidx = -1`（cc.c:3435）；`int *`/`char *` 无类型解析，`mst` 保持 -1，`m_st` 落盘 -1，`gen_lvalue` 箭头链在 `obj_st < 0` 处报 `member access on non-struct`（cc.c:2195），与基线一致。
- 结构体指针：`parse_type` 在非匿名分支 `*stidx = (int)(d - g_st)`（cc.c:3488）；后续 `*` 循环只递增 `is_ptr`、不改 `stidx`（cc.c:3511-3517），故 pointee 索引得以带到成员定义。

### 2.3 自引用前向可见性

`parse_struct_def` 在解析成员体之前已把标签结构体登记进 `g_st`（cc.c:4468 新标签 / cc.c:4481 匿名，`g_nst++` 先于 cc.c:4484 消费 `{`）；成员体内 `struct Node *next` 经 `st_find` 可回查自身类型，无需额外前向声明。链路无悬空/越界：`m_st` 为 `g_st` 下标，`gen_lvalue` 每次取值前经 `obj_st < 0` 守卫。

### 2.4 二级指针注意点

`struct Node **p` 时 `stidx` 仍保留 pointee 结构体索引，第二级解引用后 `obj_st` 语义上不准（见 Findings M5）。该用法在本子集内罕见，基线亦未表达二级指针链，风险有限。

## 3. 缺口③ 花括号初始化 / 串字面量接结构体 — 核对

### 3.1 `glob_struct_fill()`（cc.c:4679-4738）

- 入口消费开括号 `{`（cc.c:4682）；对象分支（cc.c:4966）与数组元素分支（cc.c:4977-4986）调用前只判 `at_op(OP_LB)`，不重复消费，无双吃括号。
- 指定初始化器 `.m = v`：先 `st_member` 取成员元数据，再二次回查下标 `k`，`mi = k + 1` 作为后续位置兜底起点（cc.c:4691-4697），与基线旧内联代码语义一致；成员不存在走 `no such member` 错误路径。
- 位置兜底：`mi >= nmemb` 时报 `too many initialisers`（cc.c:4699）；成员元数据按声明顺序取（cc.c:4700-4703）。
- 指针成员接串字面量：容量校验 → 解码追加数据池 → 槽位写 4 B 串偏移 → 登记 `g_drel_at/g_drel_off`（cc.c:4706-4725）。该重定位路径与全局指针数组（cc.c:5014-5018）、`char *p = "str"`（cc.c:4957-4960）同一套 `DREL_MAX` 表；`fixup_code` 按 `g_data[a]` 绝对地址回填（cc.c:5152-5158），结构体槽位地址 `b = base + moff` 与普通全局槽位口径一致。
- 标量折叠：`cexpr_value()` 折叠整型常量；`msz == 1` 只写低字节，否则写 4 B（cc.c:4728-4735）。
- 收尾 `}` 由 `accept_op(OP_RB)` 吞掉（cc.c:4737）；元素间逗号由 `accept_op(OP_COMMA)` 吸收。

### 3.2 全局结构体数组元素分支（cc.c:4977-4986）

- 条件 `!ptr && st >= 0 && at_op(OP_LB)`；元素槽位 `eslot = g->addr + idx * unit`，`unit = sz`（结构体尺寸），行主序；`glob_struct_fill` 整元素填充后 `idx++` 并 `continue`，跳过标量分支末尾的 `idx++`（cc.c:5051），无重复递增、无漏填。
- 指定数组设计符 `[k] = { … }`：先回写 `idx = k`（cc.c:4992），再进结构体元素分支，口径一致。

### 3.3 已知不支持项（REPORT §6 已登记，本轮不视为回退）

- 嵌套结构体成员的内层花括号（`struct Outer { struct Inner in; … }` 整体 `{ {1,2}, 5 }`）未递归回填。
- 结构体成员为数组、或二维字符数组接多个串字面量，仍走标量路径报错。
- 结构体浮点成员经本填充路径只写低 4 B，高半未初始化（继承基线全局标量写法，见 Findings N3）。

### 3.4 堆预算复核（宿主 gcc `-m32` 口径探针，`/tmp/probe.c`）

| 项 | 实测 sizeof | 头注释表口径 | 核对 |
|---|---|---|---|
| `sym_t` | 124 B | 124 B（cc.c:51、59-60） | 一致 |
| `stdef_t` | 3,116 B | 3,116 B（cc.c:51、61-62） | 一致 |
| `const_t` | 68 B | 未单列（见 Findings M4） | 偏差见下 |

表内九项合计 2,795,424 B，arena 负载上限 2,878,400 B，表内余量 82,976 B（≈81.0 KiB），与 REPORT §4 一致。

## 4. 用例与 runner 核对

| 用例 | 覆盖缺口 | 运行时回读 | 评估 |
|---|---|---|---|
| 435-long-identifier-40.c | 全局函数名 63 字符 + 局部变量名 59 字符，符号表回填 | 返回值 42 | 真实覆盖符号表截断；无 64 字符截断负例（N1） |
| 436-self-ref-struct-list.c | 自引用指针成员 `next`，两层箭头穿透 `n1.next->next->value` | 返回值 3 | 真实覆盖 m_st 链；附加探针（parent/first_child/next_sibling 式兄弟树）未入库 |
| 437-global-struct-string-init.c | 对象花括号 `char*` 成员接串，重定位后 `name[0]` 可读 | 返回值 3 | 真实覆盖对象路径重定位 |
| 438-global-struct-array-string.c | 数组逐元素花括号接串 | **仅回读 `num` 整型，未回读串成员** | 覆盖偏弱（M1）：数组元素槽位重定位若落错槽，本用例仍绿 |
| 439-nested-brace-3d.c | 三维 `{ { {…} } }` 行主序初始化 + 下标访问 | 返回值 9 | 回归锁成立，基线即可编译，本轮锁留 |

- `gen_cases.py` 中 435-439 定义文本与入库 `.c` 一致；`run.py` 未发现针对新用例的硬编码绕过、特判 skip 或 expect 改写；`results.md` 中 435-439 均为 `PASS`，rc 与 expect 匹配。
- `results.md` 同步刷新了历史 reject 用例的诊断路径（`/home/user/wt/cc` → `/home/user/work/catos-os`），属路径文本再生，非编译校验绕过。

## 5. Findings

| # | 文件:行号 | Severity | 现象 | 依据 / 建议 |
|---|---|---|---|---|
| M1 | `tests/cc_conformance/cases/438-global-struct-array-string.c:8-10` | minor | 数组元素结构体的 `char *name` 串成员在初始器中填入，但 `ce_main` 只校验 `table[0].num + table[1].num`，未回读串内容；数组元素槽位 `eslot` 与对应 `g_drel_at` 若算错槽位，本用例无法暴露。 | 建议补一行串首字符回读（如 `table[0].name[0] + table[1].name[1]` 纳入返回值断言），把数组元素重定位路径也锁进运行时证据。代码路径本身与 437 同源，未发现实现错误。 |
| M2 | `kernel_v25/extapp/cc.c:3319-3332`；`cc.c:1585,1608` | minor | 缺口①名义为“标识符长度上限放宽”，但 goto 标签名仍限 23/24 B，typedef 别名名仍限 31 B；超长标签/类型名仍会被截断，二次引用可能报未声明。 | 本轮范围（符号/成员/标签 enum/结构体标签）已闭环；标签与 typedef 别名缓冲可在后续缺口一并放宽，建议在 backlog 登记。 |
| M3 | `kernel_v25/extapp/cc.c:4708-4725, 4729` | minor | `glob_struct_fill` 在 `data section full`、`too many data relocs`、`cexpr_value` 报错时直接 `return`：剩余初始器令牌未消费，`g_dlen`（乃至部分池内容）可能已推进；错误态下令牌流与堆水位存在残留。 | `g_err` 一旦置位编译即中止、不发射产物，不会形成坏镜像；与基线其他错误路径风格一致。建议后续在 fill 入口/出口统一 `g_err` 守卫，避免错误恢复场景下残留。 |
| M4 | `kernel_v25/extapp/cc.c:1617-1618`；头注释表 cc.c:53-67 | minor | 保留堆预算表未单列 `const_t`（`CONST_MAX=96`）与 `alias_t`（`TALIAS_MAX=64`）。本轮 `const_t.name` 24→64（+40 B/项，约 +3,840 B）、`alias_t.name` 24→32（+8 B/项，约 +512 B）未计入表内合计；表内余量 82,976 B 扣除这两项约 4,352 B 后，剩余约 78,624 B（≈76.8 KiB），余量为正。 | 建议在下轮预算表补登 `const_t`/`alias_t` 两行，使表内数字与实际 sizeof 完全闭合；当前不构成溢出风险。 |
| M5 | `kernel_v25/extapp/cc.c:2207, 3511-3517` | minor | 二级指针成员（`struct Node **p`）在 `gen_lvalue` 指针分支仍把 `obj_st` 设为 pointee 结构体索引；第二级解引用后该结构体索引语义上已不准。 | 子集内无二级指针链用例，基线亦未支持；建议后续在 `mptr >= 2` 时把 `obj_st` 清 -1，或登记为已知限制。 |
| N1 | `tests/cc_conformance/cases/435-long-identifier-40.c` | nit | 最长用例名 63 字符，恰在 `NAME_MAX-1` 边界；无 ≥64 字符被正确截断/诊断的负例。 | 可选补一个超长标识符边界 reject/截断对照例。 |
| N2 | `kernel_v25/extapp/cc.c:4977-4986` | nit | 结构体数组花括号元素与平铺标量混用、或多维结构体数组时，`idx * unit` 行主序为近似口径；既有标量数组路径同此近似。 | 建议在分支注释标注该近似，后续多维结构体数组落地时再校正。 |
| N3 | `kernel_v25/extapp/cc.c:4731-4735` | nit | 标量折叠对 `msz != 1` 一律写 4 B：`short`(2 B) 成员会越界写 2 B 到下一成员槽；结构体 `float/double` 成员经本路径只写低 4 B。该写法继承自基线全局标量初始器，非本轮新引入。 | 登记为既有限制；后续补齐 2 B/8 B 成员与浮点成员的全局初始器宽度处理。 |

## 6. 判决

**MERGE-READY。**

- 未发现 blocker；未发现必须返修的 major。
- 三条缺口的实现与既有 ABI、bootstrap 固定点、freestanding 约束相容；stride 全量审计无残留旧 16 B 口径；重定位路径与既有全局指针/串字面量同套；新增用例真实覆盖三条主路径（438 串成员回读偏弱，见 M1，不阻断合并）。
- 合并前门禁口径不变：以 `gate_all.sh` 全量 + install-boot GREEN 为唯一验收；本静态审查不替代门禁实跑。
- Minor/nit 项建议回写 `全部待办.md` 后续跟进：M1 补 438 串回读、M2 标签/typedef 名放宽、M4 预算表补登、M5 二级指针 obj_st、N1-N3 边界与宽度遗留。
