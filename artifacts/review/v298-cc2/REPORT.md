# v298-cc2 工程边际收口报告

- 分支：`feat/v298-cc2`，基线 `1ac961ce`（main，已含第一轮 cc 改动 + glib-lite v2 + 新标准头 + 浏览器 https）
- 范围：CatOS 自研 C 编译器 `kernel_v25/extapp/cc.c` 的硬上限放宽、错误诊断统一、边界用例补齐
- 日期：2026-12-26
- 边界约束：未改内核 `src/`、未改 `build.sh`、未起 QEMU、未 push（22:00–06:00 仅本地 commit）；改动仅限 `kernel_v25/extapp/cc.c`、`tests/cc_conformance/**`、本报告目录

## 1. 结论一览

| 门禁 | 结果 |
| --- | --- |
| `python3 tests/cc_conformance/run.py` | **cases=434 PASS=434 FAIL=0**（410 基线 + 21 边界 PASS + 3 compile-reject） |
| `sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh` | **TIER0 PASS: rc=91**（`steps=3987`，`d2=20813 ms=45045500`） |
| `sh tools/verify_bootstrap.sh --host` | **PASS: CC2 == CC3**（大小/md5/sha256/字节级一致，宿主固定点成立） |
| 镜像预算 | 自举镜像 **267924 B ≤ 320 KiB（327680 B）**，余量 59756 B（≈58.4 KiB） |
| 宿主 cc 重建 | `gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host` build=0（仅既有 discarded-qualifiers 告警） |

提交记录（一个能力一个 commit）：

| sha | 能力面 |
| --- | --- |
| `107870e1` | 放宽硬上限：typedef 24→64、宏表 48→128（堆后端）、头展开缓冲 16 KiB→64 KiB（按帧堆） |
| `7fa20672` | 统一错误诊断：`cc: <file>:<line>: <msg> [token: ...]` + 一行源码片段 |
| `447f04bc` | 边界用例 411–431（21 例）+ 拒绝用例 432–434（3 例），run.py 校验诊断关键字段 |
| `a3f38a74` | 堆预算表补入宏表 50,176 B，slack 166,336 B（≈162.4 KiB） |

## 2. 硬上限放宽（任务 1）

### 2.1 前后数值与内存来源

| 表 / 缓冲 | 基线（1ac961ce） | 本轮（HEAD） | 内存来源 | 说明 |
| --- | --- | --- | --- | --- |
| typedef 别名表 `TALIAS_MAX` | 24 | **64** | 静态 `.bss`（`static alias_t g_alias[TALIAS_MAX]`） | 表项小（`alias_t`），保留静态；随表上限增大 `.bss` 同步增长 |
| 宏表 `PP_MAC_MAX`（对象宏 + 函数式宏同一计数路径） | 48（`.bss` 静态 `g_mac[48]`） | **128** | **堆** `api->alloc`（`cc_alloc` 后端）；静态兜底 `PP_MAC_FALLBACK=16` 项留在 `.bss` | 函数式/对象宏共用 `pp_macro_t`（`fn`/`argc` 区分），`#undef` 压缩与查找在堆后端下行为不变 |
| 头展开缓冲 `PP_INC_BUF`（读入 `hbuf` + 展开 `hout`） | 16 KiB ×2，**栈帧局部** `char hbuf[16384]`/`hout[16384]` | **64 KiB ×2** | **按递归帧的堆**，处理完 `api->free` 释放；静态兜底 4096 B ×2 留在 `.bss` | 缓冲离栈（内核栈 8 KiB 硬限）；父级读缓冲在嵌套 include 期间保留 |

实测结构尺寸（宿主 gcc 实测）：`pp_macro_t = 392 B/项`。

### 2.2 堆占用与预算算术

- 宏表堆占用：`128 × 392 = 50,176 B`。
- 既有九组工作集合计 `2,661,888 B`；加入宏表后 retained heap 合计：
  `2,661,888 + 50,176 = 2,712,064 B ≤ 2,878,400 B`（arena 可用载荷），**slack 166,336 B ≈ 162.4 KiB**。
- 头展开缓冲为**瞬态**：每帧 `alloc`，头文件拷贝出父层后即 `free`，不计入 retained heap 表；峰值受 `PP_INC_DEPTH=8` 嵌套深度约束。
- 头文件去重：`g_inc_vis[]` 已对同一 TU 内的头文件做包含去重（展开一次），缓冲按需复用，不存在重复展开。
- 镜像侧：宏表由 `.bss` 移入堆后，`.bss` 不增反降；自举镜像 268060 B（基线）→ **267924 B（本轮）**，仍 ≤320 KiB。

### 2.3 回归证据（本轮改动引入并修复的问题）

首轮把头缓冲改为两个单例全局后，`cc_rt.h` 内部嵌套 `#include <stdarg.h>` 时父子层缓冲互相覆盖，出现 5 例新 FAIL（357/358/359/360/403，`lexer: bad character` / `no ce_main`）。修复：缓冲回到**按调用帧**分配（堆），隔离性与基线栈局部变量一致；修复后全套 410 → 434 全绿。

## 3. 错误诊断统一（任务 2）

### 3.1 诊断形状

解析期 / 类型期错误：

```
cc: <file>:<line>: <message> [token: <id '...' | punct '...' | kind N>]
  | <出错行源码片段，截断到一行、控宽 60 列>
```

预处理器 / 词法错误同样带文件名前缀：`cc: <file>: preprocess: <msg>` / `cc: <file>: lexer: <msg>`。

- 文件名取自 `argv[1]`，存入 `g_fname`；行号取自出错 token 的 `line`。
- 源码片段从 token 的源指针回退到行首、前进到行尾，宽度截断 60 列。
- “期望什么/见到什么”：语法/类型错误沿用既有文案（`expected ;`、`undeclared name`、`type expected` 等），`token:` 段给出见到的标识符或 punct。

### 3.2 新增 compile-reject 用例（432–434）

`run.py` 对 reject 用例的判定：退出码 1、诊断以 `cc:` 开头，且诊断文本须含头注释 `diag:` 关键字段。

| 用例 | 触发场景 | 实测诊断 | 关键字段 |
| --- | --- | --- | --- |
| `432-reject-missing-semi.c` | 声明末尾缺分号 | `cc: ...432-reject-missing-semi.c:10: expected ; [token: id 'return']` | `expected ;` |
| `433-reject-unknown-type.c` | 未声明类型名 | `cc: ...433-reject-unknown-type.c:9: undeclared name [token: id 'bogus_type_t']` | `undeclared name` |
| `434-reject-unmatched-rbrace.c` | 多余右花括号 | `cc: ...434-reject-unmatched-rbrace.c:11: type expected [token: punct }]` | `type expected` |

三例均 `compile-reject`（退出码 1、诊断含关键字段），未计入 PASS 编译列。

## 4. 边界用例（任务 3，411–434）

### 4.1 编译通过边界用例（411–431，21 例，全部 PASS）

| # | 用例 | 覆盖点 |
| --- | --- | --- |
| 411 | `411-deep-nested-paren.c` | 深层嵌套括号与数组下标表达式 |
| 412 | `412-array-3d-flat.c` | 三维数组扁平初始化与下标 |
| 413 | `413-long-id-string-escape.c` | 长标识符（≤31 字符既有上限）与混合转义串 |
| 414 | `414-big-switch.c` | 十分支大 switch |
| 415 | `415-deep-struct-chain.c` | 三层嵌套结构体成员链穿透 |
| 416 | `416-struct-in-union.c` | union 内嵌结构体成员访问 |
| 417 | `417-typedef-chain.c` | 三层 typedef 别名链 |
| 418 | `418-bitfield-boundary.c` | 1/3/1 位域边界读写 |
| 419 | `419-unsigned-wrap-shift.c` | 无符号回绕 `0u-1u` 与 `1u<<31` 移位边界 |
| 420 | `420-fptr-table.c` | 三入口函数指针表下标调用 |
| 421 | `421-macro-nested-if.c` | 对象宏/函数式宏与嵌套 `#if`/`#ifdef` |
| 422 | `422-union-array.c` | union 数组初始化与下标 |
| 423 | `423-nested-call-expr.c` | 表达式内深层嵌套函数调用 |
| 424 | `424-nested-block-shadow.c` | 嵌套块与内层变量遮蔽外层 |
| 425 | `425-pointer-array.c` | 指向局部变量的指针数组 |
| 426 | `426-struct-array-init.c` | 结构体数组初始化列表 |
| 427 | `427-union-struct-member.c` | union 内嵌 struct 二级成员访问 |
| 428 | `428-macro-cube.c` | 宏嵌套：平方宏内嵌于立方宏 |
| 429 | `429-string-escapes.c` | 字符串多转义序列混合 |
| 430 | `430-typedef-struct-tag.c` | typedef 结构体标签与类型同名 |
| 431 | `431-char-array-escape-init.c` | 字符数组按转义字符常量列表初始化 |

### 4.2 计数

- 用例总数：410 → **434**；PASS **434/434**，FAIL 0。
- 其中编译通过边界用例 21（411–431），compile-reject 3（432–434）；另有既有 reject 8 例（56/331/332/333/350/351/352/402）保持拒绝。

## 5. 门禁复跑记录

日志：`artifacts/review/v298-cc2/logs/`

- `conformance.log`：`cases=434 PASS=434 FAIL=0`
- `bootstrap.log`：CC2/CC3 均 `size=267924`，md5/sha256 一致，`PASS: CC2 == CC3`
- `tier0.log`：`[ce_sim] steps=3987 rc=91`，`RESULT.DAT: d2=20813 ms=45045500`，`TIER0 PASS: rc=91`

## 6. 遗留风险与未放宽项

- **标识符长度既有上限 31 字符**：本轮未放宽（不在任务 1 清单内）。探针中 >31 字符的标识符会被截断并报 `undeclared name`；413 用例据此控制在 25 字符。若真实项目头文件出现更长标识符，需另立任务评估 token 名称缓冲与符号表长度。
- **自引用结构体指针**（`struct Node { struct Node *next; }`）探针未通过（`member access on non-struct`），未纳入用例；链表类真实结构暂不支持。
- **三维数组多层花括号初始化**（`{ { {..} } }`）报 `bad constant expression`，412 采用扁平初始化通过；嵌套花括号初始化器解析仍是缺口。
- 宏表在真实 CE 堆上的余量按本轮算术为 ≈162 KiB；若后续真实头文件引入上百个宏且同时存在大 token 流，需复测堆顶。
- 本轮未触及：内联函数、结构体自引用指针、嵌套花括号初始化、变长数组等语言缺口（沿用基线现状）。

## 7. 改动文件清单

- `kernel_v25/extapp/cc.c`：上限放宽、诊断统一、堆预算注释
- `tests/cc_conformance/gen_cases.py`：411–434 用例定义 + `diag:` 字段
- `tests/cc_conformance/run.py`：reject 用例关键字段校验、`diag:` 头解析
- `tests/cc_conformance/cases/411..434-*.c`：24 个新用例
- `tests/cc_conformance/results.md`：本轮复跑结果（时间戳刷新）
- `artifacts/review/v298-cc2/logs/`：三门禁日志
