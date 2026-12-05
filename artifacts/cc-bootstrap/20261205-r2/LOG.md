# R2 日志 — cc-bootstrap 长期任务第 2 刀（宿主层）

- 工作树：`/home/user/work/catos-cc-boot`
- 分支：`feat/cc-bootstrap`（本地 commit，**未 push、未合 main**）
- 起点：2026-12-05 08:45:40 CST
- 终点：2026-12-05 08:57 CST（提交前）；实际用时约 **12 分钟**（90 分钟时间盒内收口）
- 编译器源码：`kernel_v25/extapp/cc.c`（extapp，R2 允许改）

## 0. 硬约束遵守核对

| 约束 | 结果 |
|------|------|
| 禁起 QEMU | ✅ 全程未启动；结束时 `ps -eo args \| grep qemu` 无 R2 新增实例（证据 `evidence/qemu-ps.txt`） |
| 禁跑 14 门 / `build.sh` | ✅ 未调用门禁脚本、未跑 `build.sh` |
| 禁碰 `kernel_v25/include/paging.h` | ✅ `git status` 该文件为空（B1 排队，等主线 ISO 出完、QEMU 空闲） |
| 禁改 `kernel_v25/src/**` | ✅ 未触碰 |
| 只做宿主层 | ✅ 仅 `gcc -DCC_HOST` 编译级验证，无目标机运行 |

## 1. 本轮改动文件

| 文件 | 改动 |
|------|------|
| `kernel_v25/extapp/cc.c` | +213 / −54（符号模型、发射函数、类型解析、const/noreturn 诊断、2-D 数组、函数指针链路） |
| `tests/cc_conformance/gen_cases.py` | 更新 6 例基线标签 + 新增 066–071 六例 |
| `tests/cc_conformance/README.md` | 矩阵 65→71，分类与现状说明同步 |
| `tests/cc_conformance/cases/015,018,028,029,030,045,046,056,065-*.c` | 生成产物（标签/正文随生成器更新） |
| `tests/cc_conformance/cases/066…071-*.c` | 新增 6 例 |
| `tests/cc_conformance/results.md` | 复跑生成的真实结果表 |
| `artifacts/cc-bootstrap/20261205-r2/evidence/` | opcode hex、构建输出、9 头自检、qemu 审计、results 副本 |

## 2. 先修正确性（R1 36 FAIL 中属编译器 bug 的部分）

### 2.1 字节加载符号性：`movsx` → 按类型选 `movzx`/`movsx`

- 根因：字节左值加载一律走 `movsx`（`0F BE`），符号性没有进入符号记录，只在表达式层临时判断。
- 改法：
  - `sym_t` 增加 `uns`（无符号）、`is_const`、`arr_inner`；`stdef_t` 成员表增加 `m_uns[]`。
  - 新增发射函数 `e_movzx_eax_ebp` / `e_ldzx_eax_ptr`（`0F B6`）。
  - `parse_type` 解析 `unsigned`/`signed` 并把符号性写入出参；`gen_local_decl`/全局声明/形参/struct 成员一路落到符号与成员记录。
  - `gen_load`、`gen_lvalue` 终载按 `obj_uns` 选零扩展或符号扩展；成员读取 `muns`。
- 断言（宿主层 opcode 级；运行时值断言留 QEMU 门）：
  - `unsigned char c = 200; int x = c;` → 066 例，镜像含 `0F B6 00`（movzx），**不含** `0F BE`（movsx）。证据 `evidence/066-unsigned-char-load.hex.txt`。
  - `signed char a = -1; int x = a;` → 067 例，镜像含 `0F BE 00`（movsx）。证据 `evidence/067-signed-char-load.hex.txt`。
  - 语义口径：200 经 movzx 得 200，不会被符号化成 -56；宿主不跑目标机，数值正确性由后续门禁/QEMU 用例复核。

### 2.2 `const`：符号记录 const，对 const 对象赋值报错（不再静默接受）

- 根因：`const` 在 `parse_type` 被接受后丢弃，赋值不查只读。
- 改法：`is_const` 落符号；`gen_assign_expr` 名字解析到 const 符号时 `err_set("assignment to const object")` 并中止。
- 证据：056 例 `const int z = 3; z = 4;` → 退出非零，诊断 `cc: line 8: assignment to const object`（results.md 第 56 行）。
- 已知未覆盖（登记为语义缺口，见 §5）：经指针穿透写 const 未检查；struct 成员 const 未跟踪；typedef 别名不携带 const。

### 2.3 `noreturn`（及未知说明符）：识别不到就明确报“不支持”，不许静默接受

- 根因：程序级声明遇到未知说明符（`noreturn`/`volatile`/`extern`/`register`/`inline` 等）被静默 `g_ti++; continue;` 跳过。
- 改法：`parse_type` 失败后若当前是未登记为类型/typedef 的 ID，报 `unsupported type or qualifier <tok>` 并中止；形参表同样不再静默回退 int。
- 证据：065 例 `noreturn void f(void)` → 退出非零，诊断 `cc: line 7: unsupported type or qualifiernoreturn`。
- 说明：`noreturn` 属性本身尚未落符号表；本轮目标是“不静默”，属性落地留后续批。

### 2.4 顺带修复的回归

- `unsigned u` / `signed int` / `short` / `long` 单独出现（省略 `int`）：初版只对 short/long 补了 int 省略，导致 007 `unsigned u = 10u;` 回归 FAIL。已改为 unsigned/signed/short/long 任一修饰词单独出现都按 int 省略处理，007 恢复 PASS。

## 3. B3 批①：类型与声明扩展

| 项 | 状态 | 证据 / 用例 |
|----|------|-------------|
| `short`（2 字节）/ `long`（ILP32 32 位）/ `signed` / `unsigned long` | ✅ 解析 + 符号记录 + 转换可编 | 015、018、068 |
| `unsigned char` / `signed char` 符号性加载 | ✅ | 066、067、071 |
| 函数指针声明 `ret (*fp)(params)` | ✅ 局部/全局声明骨架 | 028、070 |
| 函数名取地址（rvalue）+ 重定位 | ✅ 新增函数地址重定位表 `g_fnrel_*`，fixup 打绝对入口地址 | 030、070 |
| 经函数指针间接调用（`call eax`） | ✅ `FF D0`，push_args 后寄存器间接调用 | 070（`evidence/070-*.hex.txt` 含 `FF D0`） |
| 二维数组声明 / 下标缩放 / 写入回读 | ✅ 首维行跨度 = 内维 × 元素宽度；069 镜像 `69 C0 0C000000`（imul ×12 = 3×4） | 045、046、069 |
| `long long` / `unsigned long long`（64 位） | ◑ 半：解析后**明确报错**“long long (64-bit) not supported yet”，未生成 64 位算术 | 016、017（FAIL，诊断明确） |
| 函数指针：`(*fp)(...)` 前缀解引用调用 | ✗ 未实现 | 029 FAIL |
| `typedef` 函数指针 | ✗ 未实现 | 031 FAIL |
| 函数指针数组 | ✗ 未实现 | 032 FAIL |
| 二维数组形参 / 三维数组 | ✗ 未实现 | 047、048 FAIL |
| 全局函数指针初始化 `= func;` | ✗ 未实现（仅局部赋值链路通） | 未单列用例 |

## 4. 数字口径与用例翻转表

### 4.1 一行数字

- **R1 基线（§18.6）：65 / 29 / 36**
- **R2 复跑（`python3 tests/cc_conformance/run.py`）：71 / 39 / 32**
  （总数 71 = 原 65 + 新增 6；PASS 39；FAIL 32）

### 4.2 原 65 例翻转（基线实测 → R2 实测）

| 用例 ID | 基线 | R2 | 翻转原因 |
|---------|------|----|-----------|
| 015-long-type | FAIL | **PASS** | `long` 类型解析落地（ILP32 32 位） |
| 018-long-arith | FAIL | **PASS** | `long` 算术表达式可编 |
| 028-fptr-decl | FAIL | **PASS** | 函数指针声明符 `(*fp)(...)` 落地 |
| 030-fptr-assign | FAIL | **PASS** | 函数名取地址 + 赋值给指针 |
| 045-array-2d-decl | FAIL | **PASS** | 二维数组声明落地 |
| 046-array-2d-index | FAIL | **PASS** | 二维下标按内维行跨度缩放 |
| 056-const-mutation | SEMI | **FAIL** | 对 const 赋值改为报错（正确拒绝，非缺陷） |
| 065-include-stdnoreturn | SEMI | **FAIL** | `noreturn` 改为明确报不支持（正确拒绝，非缺陷） |

- 原 65 例净变化：PASS 29 + 6（转 PASS）− 2（转 FAIL）= **33 PASS**；FAIL 36 − 6 + 2 = **32 FAIL**。
- 新增 066–071：6 例全部 **PASS**，0 FAIL。
- 合计：33 + 6 = **39 PASS**；FAIL **32**。

### 4.3 新增用例（066–071）

| 用例 | 类别 | R2 实测 | 覆盖点 |
|------|------|---------|--------|
| 066-unsigned-char-load | char-signedness | PASS | unsigned char 零扩展 movzx |
| 067-signed-char-load | char-signedness | PASS | signed char 符号扩展 movsx |
| 068-int-widths | int-width | PASS | short/long/signed/unsigned long 声明转换 |
| 069-array-2d-write | multi-array | PASS | 二维写入与回读、行跨度缩放 |
| 070-fptr-indirect-call | func-pointer | PASS | 取址赋值 + `call eax` 间接调用 |
| 071-unsigned-char-const | char-signedness | PASS | unsigned char 参与算术 |

## 5. 剩余 32 个 FAIL 归因清单

分类口径：**A** 编译器正确拒绝（预期 FAIL，非缺陷）；**B** 标准允许但 cc 未实现（语言面缺口）；**C** 用例写错（应改用例，不为绿放宽断言）。

### A. 正确拒绝（2 例）

| ID | 诊断 | 说明 |
|----|------|------|
| 056-const-mutation | assignment to const object | const 只读检查已生效 |
| 065-include-stdnoreturn | unsupported type or qualifier noreturn | 未知说明符不再静默接受 |

### B. 标准允许但未实现（30 例）

| 分组 | ID | 缺口 |
|------|----|------|
| 64 位整型 | 016, 017, 019 | long long / unsigned long long 仅解析报错；int64_t 定宽类型与头宏不可见 |
| union | 020, 021, 022, 023 | union 类型、变量、成员访问、typedef 均未实现 |
| 位域 | 024, 025, 026, 027 | struct 内 `a:3` 位域声明与访问未实现 |
| 函数指针残余 | 029, 031, 032 | `(*fp)` 前缀解引用调用、typedef 函数指针、指针数组 |
| 可变参数 | 033, 034, 035, 036 | va_list、`...` 形参、va_start/va_arg 未实现 |
| 初始化列表 | 040, 041 | 标量花括号初始化；二维嵌套花括号初始化 |
| 多维数组残余 | 047, 048 | 二维数组形参；三维数组 |
| 头/宏/类型 | 057, 058, 059, 060, 061, 062, 063, 064 | `#include` 预处理未接入，头内类型/宏（float/and/INT_MAX/alignas/va_list/bool/size_t/int32_t）不可见 |

### C. 用例写错

- 本轮**未发现**需要通过改用例消除的错误断言；未为了绿而放宽任何断言。
- 备注：047 调用 `f(0)` 把 int 传给二维数组形参，写法本身也不规范，但根因是二维形参未实现（B 类），本轮不改用例，留待 2-D 形参落地后一并校正。

### 5.1 未进入 FAIL 表、但已登记的语义半缺口

1. unsigned 算术转换与 unsigned 右移：右移现状仍走 `sar`（算术右移），未按无符号选 `shr`；007 编译 PASS 但运行语义未保证。
2. const 经指针穿透写入未检查；struct 成员 const 未跟踪。
3. typedef 别名不携带 unsigned/const 限定。
4. 全局函数指针初始化未支持；函数指针参数 arity 未校验。
5. 局部数组嵌套花括号（041）只支持平铺一维列表。

## 6. 证据绝对路径

- 结果表：`/home/user/work/catos-cc-boot/tests/cc_conformance/results.md`
- 证据目录：`/home/user/work/catos-cc-boot/artifacts/cc-bootstrap/20261205-r2/evidence/`
  - `results.md`（71/39/32 副本）
  - `066-unsigned-char-load.hex.txt`（movzx `0F B6 00`，无 movsx）
  - `067-signed-char-load.hex.txt`（movsx `0F BE 00`）
  - `069-array-2d-write.hex.txt`（行跨度 `imul eax,12`）
  - `070-fptr-indirect-call.hex.txt`（`call eax` `FF D0`）
  - `check_cc_std.txt`（9 头 c89 自检 9/9）
  - `qemu-ps.txt`（无 R2 新增 QEMU 实例）
  - 各例 `*.build.txt`（首条诊断与镜像尺寸）

## 7. 验收复核口径（供主线实跑）

- `python3 tests/cc_conformance/run.py` → 末行 `cases=71 PASS=39 FAIL=32`，与本日志一致。
- `git show --stat HEAD` 含 `cc.c` 真实改动；066 例 opcode 可证 movzx（`0F B6`）、不含 movsx（`0F BE`）。
- `bash tools/check_cc_std.sh` → 9/9 OK。
- `ps -eo args | grep qemu` 无 R2 新增实例。

## 8. 踩的坑

1. **类型省略 int 的回归**：初版 parse_type 只给 short/long 补了 int 省略，漏掉 unsigned/signed，导致原本 PASS 的 007 回归。教训：修饰词组要统一走“有无基类型 token”判断，不能逐词特判。
2. **旧签名调用点**：`parse_type` 从 3 参扩到 5 参后，4 处旧调用（形参/struct 成员/typedef/程序级声明）必须同步，否则宿主编译直接报错；本轮逐个补齐并把符号性一路落到成员表。
3. **函数地址不能直接当立即数**：直接 `mov eax, func` 需要一条独立的绝对重定位（区别于 call 的 rel32 补丁），否则存进指针槽的是未填占位；新增 `g_fnrel_*` 表在 fixup 阶段打 `base + func->addr`。
4. **runner 只做编译级判定**：SEMI 标签只是头注释，实际 verdict 只有 PASS/FAIL；const/noreturn 改成拒绝后会自然从 SEMI/PASS 落到 FAIL，这是预期，不是退步。

## 9. 下一刀建议（R3 候选，按优先级）

1. **预处理 / `#include` 接入**（解 057–064 八例 + 头内类型可见性）：先做头文件文本摄入与极简宏替换，再谈定宽类型。
2. **unsigned 语义闭环**：unsigned 算术转换、unsigned 右移 `shr`、`unsigned long` 比较；补运行级 opcode 用例。
3. **函数指针残余**：`(*fp)` 前缀解引用、typedef 函数指针、指针数组、参数 arity 校验。
4. **2-D 初始化列表 + 二维形参**（解 041、047）。
5. B1（`paging.h`）等主线 ISO 出完、QEMU 空闲后再排，不占宿主层时间盒。
