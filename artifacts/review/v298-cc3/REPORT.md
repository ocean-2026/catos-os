# v298-cc3 — cc.c 三处语言缺口修复（标识符长度 / 自引用结构体指针 / 结构体花括号接串字面量）

- 基线 main：`3b5c3cc6`；分支 `feat/v298-cc3`（从 main 切出，**未合 main、未 push**）。
- 对象：`kernel_v25/extapp/cc.c`（自托管编译器，bootstrap ring：cc→cc2→cc3 固定点）。
- 上游遗留：`artifacts/review/v298-cc2/REPORT.md` §6 三条未放宽项，本轮逐条闭环。
- 宿主校验口径：`tests/cc_conformance/run.py`（宿主 runner，无 QEMU）、`tools/verify_bootstrap.sh --host`（CC2==CC3 逐字节）、`artifacts/review/v296-cc-northstar/scripts/run_tier0.sh`（Tier-0 rc=91）。

## 0. 结论一览

| 项 | 结果 |
|---|---|
| conformance 用例 | 439 例，**PASS 439 / FAIL 0**（基线 434 + 新增 5） |
| bootstrap 固定点 | **PASS**：CC2 == CC3（size 277226 B，md5/sha256/逐字节全一致） |
| Tier-0 | **PASS** rc=91（`tier0 ns_datetime OK`） |
| 全量门禁 gate_all | 见 §5（21 门逐门 GREEN/RED） |
| install-boot | 见 §5 |
| 新增编译警告 | 无（仅保留 cc.c 既有 `dimprod` 丢弃 const 限定符一条告警，基线同款） |
| 堆余量 | 见 §4（按保留堆预算表测算，余量约 81 KiB，未顶爆自托管 arena） |

---

## 1. 缺口① 标识符长度上限（>31 字符不再截断）

### 现状
符号表名缓冲 `sym_t.name[28]`、结构体成员名平面缓冲每成员 16 B、结构体标签/typedef/enum 名 24 B，`sym_new` 等入口在 27/15/23 字符处截断。>31 字符的标识符在符号表按截断名回填，第二次引用报 `undeclared name`（截断后的短名）。

### 改动点（`kernel_v25/extapp/cc.c`）
- 枚举新增 `NAME_MAX = 64`（符号/typedef/enum/诊断缓冲名长）、`MEM_NAME = 32`（结构体成员名平面缓冲每成员）；`TAG_MAX` 24 → 32。
- `sym_t.name` 28 → `NAME_MAX`；`sym_new` 截断阈值 `len > NAME_MAX-1`。
- `stdef_t.m_name` 由 `SMEM_MAX*16` 改为 `SMEM_MAX*MEM_NAME`；成员名落盘两处（单声明/多声明）阈值改 `MEM_NAME-1`，所有按成员名寻址的 `i*16`/`k*16`  stride 改 `MEM_NAME`。
- `const_t.name` 24 → `NAME_MAX`；enum 常量落盘阈值/清零长度同步。
- 诊断输出缓冲 `tmp[32]` → 64（仅显示层，不影响语义）。
- 未改动：预处理器宏名 `PP_NAME=32`（宏名截断仍在旧限内，见 §6 遗留）。

### 用例
- `435-long-identifier-40.c`（boundary，exit 42）：63 字符函数名 + 59 字符局部变量名，调用并回填。

### 先 FAIL 后 PASS 证据
- 基线 `/tmp/cc_base`（HEAD `3b5c3cc6`）：
  `cc: 435-long-identifier-40.c:12: undeclared name [token: id 'an_extremely_long_identifier_n']`（28 字符截断，exit=1）。
- 改后 `/tmp/cc_host`：编译通过，ce_sim `rc=42 expect=42`，PASS。

### 堆余量
- `sym_t` 88 B → 124 B（+36 B/符号 × SYM_MAX 1800 = +64,800 B）；见 §4。

---

## 2. 缺口② 自引用结构体指针（`struct Node { struct Node *next; }`）

### 现状
成员解析时指针成员的「成员自身结构体索引」`m_st` 被强制清成 -1（`d->m_st[idx] = mptr ? -1 : mst`），于是 `next->value` 这类沿指针成员继续解引用成员链时，基类型落到「非结构体」，报 `member access on non-struct`。链表 / 父子兄弟树（对照 `kernel_v25/include/gui/block.h` 的 `struct block *parent / *first_child / *next_sibling`）无法表达。

### 改动点（`kernel_v25/extapp/cc.c`）
- 成员解析：指针成员也保留 pointee 结构体索引——`d->m_st[idx] = mst`（单声明与多声明两处），不再因 `mptr` 清 -1。
- `gen_lvalue` 成员/箭头链：指针成员分支 `obj_st = mst`（原为 -1），使 `ptr->member` 能按 pointee 结构体继续查成员；非结构体指针（`int *`、`char *`）`mst = -1`，行为与基线一致。
- 自引用解析在 `parse_struct_def` 内先把标签结构体登记进 `g_st` 再解析成员体，`parse_type` 非匿名分支 `st_find` 可在成员体里回查到自身类型，无需额外前向登记。

### 用例
- `436-self-ref-struct-list.c`（struct-member，exit 3）：三节点链表 `n1→n2→n3`，`n1.next->next->value` 穿透两层箭头。

### 先 FAIL 后 PASS 证据
- 基线：`cc: 436-self-ref-struct-list.c:13: member access on non-struct [token: id 'next']`（exit=1）。
- 改后：编译通过，ce_sim `rc=3 expect=3`，PASS。
- 附加探针（未入库）：`struct block` 式 parent/first_child/next_sibling 兄弟树 `root.first_child->next_sibling->id + kid1.parent->id` 取值正确；`int *`/`char *` 普通指针未受影响。

### 堆余量
- 纯元数据字段复用，未新增堆表；`m_st` 索引本身已在 `stdef_t` 内。

---

## 3. 缺口③ 嵌套花括号初始化 + 结构体初始器接字符串字面量

### 现状
- 全局结构体对象花括号初始器逐成员走 `cexpr_value()`，遇到字符串字面量（TK_STR）即 `bad constant expression kind 3`；全局结构体数组逐元素花括号同样不接串字面量。
- 多层 `{ { {..} } }` 数组初始化在深度记账下已可按行主序填充（三维回归锁定于 439）。

### 改动点（`kernel_v25/extapp/cc.c`）
- 新增静态辅助 `glob_struct_fill(int st, uint32_t base)`：解析位于光标处的 `{ ... }`，按声明顺序（`.member = v` 指定回填优先，位置兜底）把成员写入 `g_data[base + moff]`；
  - 指针成员遇 TK_STR：把串解码追加进数据池，槽位存串偏移并登记 `g_drel_at/g_drel_off` 数据重定位（与全局指针数组/`char *p = "str"` 同一套路径）；
  - 标量成员折叠整数常量表达式；吞掉收尾 `}`。
- 全局结构体对象分支：`struct S g = { ... }` 改调 `glob_struct_fill(st, g->addr)`。
- 全局结构体数组分支：元素为结构体且遇 `{` 时，整元素调 `glob_struct_fill(st, 元素槽位)`，串成员同样重定位。
- 局部结构体花括号路径（`init_struct_design` / `init_elem`）基线已支持串字面量，本轮未改。

### 用例
- `437-global-struct-string-init.c`（initializer，exit 3）：全局结构体对象 `{ "alpha", 3 }`，校验 `num` 与串首字符重定位可读。
- `438-global-struct-array-string.c`（initializer，exit 10）：全局结构体数组 `{ {"alpha", 3}, {"beta", 7} }`，逐元素串 + 整数。
- `439-nested-brace-3d.c`（initializer，exit 9）：三维数组多层花括号 `{ { {1,2}, {3,4} }, { {5,6}, {7,8} } }` 下标访问回归。

### 先 FAIL 后 PASS 证据
- 基线：
  - 437：`bad constant expression [token: kind 3]`（exit=1）。
  - 438：`bad constant expression [token: kind 3]`（exit=1）。
  - 439：基线即可编译通过（既有能力，作为回归锁），`rc=9 expect=9`。
- 改后：437 `rc=3`、438 `rc=10`、439 `rc=9`，全部 PASS；附加探针校验重定位串内容（`"alpha"[0] + "beta"[1]` = 97+101 = 198）取值正确。

### 堆余量
- 复用既有数据池 `g_data` 与重定位表 `g_drel_*`（DREL_MAX 64），未新增堆表；串仍在既有 DATA_MAX 内。

---

## 4. 堆预算与警告

### 保留堆测算（对齐 cc.c 头注释预算表）
- arena 可用负载 `USER_HEAP_MAX - 保留 = 2,878,400 B`。
- 本轮结构体尺寸（宿主 gcc `sizeof` 实测）：
  - `sym_t` 124 B（基线 88 B）；`SYM_MAX=1800` → 223,200 B（基线表 158,400 B）。
  - `stdef_t` 3,116 B（基线表 1,956 B 口径；成员名平面缓冲 16→32 B/成员）；`STRUCT_MAX=16` → 49,856 B（基线表 31,296 B）。
- 保留堆表合计约 **2,795,424 B**，余量约 **82,976 B（≈81.0 KiB）**（基线表口径 2,712,064 B / ≈162 KiB）。
- 头注释预算表已同步更新为新尺寸/合计/余量；未改 `USER_HEAP_MAX`、未提高任何 MAX 上限。

### 警告
- 宿主构建（`gcc -DCC_HOST ...`）仅一条基线既有告警：`add_alias` 把 `const int*` 传给 `dimprod(int*)` 丢弃 const 限定符（cc.c:1611，与基线同源）。本轮未新增告警；单 TU clean、无未声明/未使用新增。

### 说明
- 头注释旧表中 `stdef_t 1956 B` 系早期口径；本轮按当前字段集合实测 3,116 B 并在表内更正，旧表与实测的差值属于历史口径漂移，不在本轮功能改动范围内。

---

## 5. 门禁结果

> 详见同目录日志与 `tests/cc_conformance/results.md`、`artifacts/cc-bootstrap/20261227-fp/host-fixedpoint.txt`。

### 5.1 宿主快速校验（已过）
- conformance：**439 PASS / 0 FAIL**。
- bootstrap：**CC2 == CC3**，size 277,226 B，
  md5 `621a0bb2fa044e39fc2df5f81d4ca859`，
  sha256 `2672c3cf7000820a6ecc7fe9a8d3d2f3a31042c221cf86ca10d9848d416cc384`（CC2/CC3 一致）。
- Tier-0：**rc=91**，`tier0 ns_datetime OK`，RESULT.DAT `d2=20813 ms=45045500`。

### 5.2 全量 gate_all（21 门）
- OUT：`artifacts/gate/v298-cc3-full/`
- 总结论：**RESULT = GREEN**，logs verified **21/21**，log content OK，pixel all groups PASS。
- 被 boot 载荷 sha256：`ddefa5043c485cbe6999f83671e3f3f03f1c7763954bebc2cc1f13d7965593a2`
  （kernel.bin，SIZE 3,249,448 B，ISO_BLOB_OFFSET 10,725,376，`RESULT=MATCH`）；
  PE sha256 `f8fc2ae056108e3a14bc0d7faee97b390934eb653b427db006c9fb14d9c22ffa`；
  整镜像 catos.iso sha256 `0ad8f050d1ebf463327c9a8f86b71dea17144f1a6c9b6087b250105921f465ee`。

| # | 门 | 判决 |
|---|---|---|
| 1 | ce | GREEN |
| 2 | e3 | GREEN |
| 3 | vprobe | GREEN |
| 4 | locktest | GREEN |
| 5 | pixel | GREEN（all groups PASS） |
| 6 | drag | GREEN |
| 7 | dedup | GREEN |
| 8 | kinds | GREEN |
| 9 | stack-stack | GREEN |
| 10 | stack-region | GREEN |
| 11 | stack-flip | GREEN |
| 12 | stack-ztwo | GREEN |
| 13 | stack-window | GREEN |
| 14 | stack-menu | GREEN |
| 15 | link | GREEN |
| 16 | playwav | GREEN |
| 17 | playedge | GREEN |
| 18 | smp | GREEN |
| 19 | netproof | GREEN |
| 20 | animcontent | GREEN |
| 21 | bootlogin | GREEN |

（另：`logcheck-selftest` GREEN，属日志自检内务，不计入 21 门。）

### 5.3 install-boot
- 命令：`sh tools/gate_install_boot.sh --no-build`；OUT `artifacts/gate/20261227-104620-install-boot/`。
- 判决：**install-boot = GREEN**，stepA / stepB / stepC 三段全 PASS：
  - stepA 装盘 install-ok、ui-done code=0；
  - stepB 卸 ISO 单盘启动 `boot=disk-stage1 magic=0x43415431`、桌面可达；
  - stepC 重启后设置持久化（`cfg accent=#f85149`），桌面可达。

### 5.4 独立审查
- 只读审计：`artifacts/review/v298-cc3/REVIEW.md`，判决 **MERGE-READY**（无 blocker、无必须返修 major）；minor/nit 回写 `全部待办.md` §9。合并 main 后干净重建 `build.sh iso` rc=0，kernel.bin sha 仍 `ddefa504…5593a2`，与门禁一致。

## 6. 未闭环 / 风险

- **嵌套结构体成员花括号**：`struct Outer { struct Inner in; int z; }; struct Outer o = { {1,2}, 5 };` 内层嵌套结构体成员的花括号仍未递归回填（本轮仅覆盖对象/数组逐成员与标量、串字面量）。
- **二维字符数组接多个串字面量**：`char tbl[2][4] = { "abc", "de" }` 仍走标量折叠路径，报 `bad constant expression`；`char *arr[]` 指针数组已支持。
- **预处理器宏名长度**：宏名仍限 `PP_NAME=32`，本轮未放宽。
- **数组维数**：`MAXDIM=3` 硬限，四维及以上数组不支持（既有约束，非本轮回归）。
- 上述均为既有限制，未在本轮 conformance 基线 434 例内造成回退；留作后续缺口。
