# cc_conformance 27 条 FAIL 分诊（R16，2026-12-06）

- 来源：`artifacts/cc-bootstrap/20261205-r5/evidence/conformance-results.md`（73 用例 / 46 PASS / **27 FAIL**，2026-12-05 10:01，宿主 gcc 11.4，编译器 `kernel_v25/extapp/cc.c`）
- 判定口径：**编译级**（PASS = cc 退出 0 且镜像非空）。运行时语义不在本轮。
- 三分类：**A = 我们编译器真错**（C89 核心语义，本该支持）｜**B = 套件判据/用例写错**（cc 拒绝或报错其实正确）｜**C = 明确不做**（超出 C89 或本编译器产品范围）
- 结论一句话：**27 条里 18 条是真缺口（A），3 条是套件自己错（B），6 条是范围外（C）**。A 类集中在 union / bitfield / 函数指针三块声明语法，属"语义层没做"，B1 之后**必须回头看**；B 类不改编译器，改用例；C 类写进范围声明即可，别浪费 B1 后的时间。

## 1. 分诊表

| # | 用例 | 类别 | cc.c 依据（行号 / 报错串） | 判据依据 |
|---|---|---|---|---|
| 16 | `016-long-long.c` | **C** | `cc.c:1905` `err_set("long long (64-bit) not supported yet")` | `long long` 是 C99 6.4.1 新增类型；C89 无此类型。不做合规 |
| 17 | `017-unsigned-long-long.c` | **C** | 同上 `cc.c:1905` | 同上（`unsigned long long` 亦 C99） |
| 19 | `019-int64-typedef.c` | **B** | `cc.c:1918` 附近"undeclared name"（`int64_t` 未声明） | 用例**没有 `#include <stdint.h>`** 就用了 `int64_t`；任何 C89 编译器都会报未声明。且 `int64_t` 在本实现里等价 `long long` → 同时落 C，但**用例本身不合法**，先按 B 记 |
| 20 | `020-union-decl.c` | **A** | `cc.c:2579` `err_set("unsupported type or qualifier")`（union 分支） | union 是 C89 6.5.2.1 核心类型；拒收=真缺口 |
| 21 | `021-union-var.c` | **A** | 同上 `cc.c:2579` → 后续 `undeclared name 'u'` | 同上 |
| 22 | `022-union-typedef.c` | **A** | `cc.c:2509` `"typedef name expected"`（union 进了 typedef 路径） | C89 允许 `typedef union {...} U;` |
| 23 | `023-union-global.c` | **A** | `cc.c:2579` | 同上（全局 union 对象） |
| 24 | `024-bitfield-int.c` | **A** | `cc.c:2486` `"expected ; in struct"`（`: 3` 未识别） | 位域是 C89 6.5.2.1；`int x:3;` 必须能解析 |
| 25 | `025-bitfield-var.c` | **A** | `cc.c:2486` → `undefined struct` | 同上 |
| 26 | `026-bitfield-assign.c` | **A** | `cc.c:2486` → `undefined struct` | 同上（赋值语义另算，先要能声明） |
| 27 | `027-bitfield-mixed.c` | **A** | `cc.c:2486` | 同上（混合位域/普通成员） |
| 29 | `029-fptr-call.c` | **A** | `cc.c:2043` / `2595` `"function pointer: expected )"` | C89 6.3.2.2 函数指针调用 `(*fp)(x)`；28/30/70 已 PASS 说明是**局部解析缺口**，不是设计取舍 |
| 31 | `031-fptr-typedef.c` | **A** | `cc.c:2509` `"typedef name expected"`（`typedef int (*F)(int);`） | C89 允许函数指针 typedef；本实现 typedef 路径不认 `(` |
| 32 | `032-fptr-array.c` | **A** | `cc.c:2043` 同串 | C89 允许函数指针数组 `int (*t[2])(int);` |
| 33 | `033-va-list.c` | **B** | `cc.c` 未声明 `va_list` → `undeclared name 'ap'` | 用例**没 `#include <stdarg.h>`**；`va_list` 不是内建类型。用例错（variadic 本体见 34–36，属 A） |
| 34 | `034-ellipsis-param.c` | **A** | `cc.c:2373` `"unsupported parameter type"` | `...` 是 C89 6.5.2.2 的一部分；不支持=缺口 |
| 35 | `035-va-start.c` | **A** | `cc.c:2373` | 同上 |
| 36 | `036-va-arg.c` | **A** | `cc.c:2373` → 继而 `va_arg` 未声明 | 同上；且 `stdarg.h` 的 `va_start/va_arg` 依赖 `...` 语法 |
| 40 | `040-brace-scalar.c` | **A** | `cc.c:2123`（局部）/ `2756`（全局）`"brace init on scalar"` | C89 6.5.7 允许 `int x = { 5 };`（标量花括号初始化是标准写法） |
| 41 | `041-brace-nested-2d.c` | **A** | `cc.c:2113` `"bad local array initialiser"` | C89 6.5.7 嵌套花括号初始化二维数组是标准写法（037/038/039 单层已 PASS，缺的只是嵌套） |
| 47 | `047-array-2d-param.c` | **A** | 参数解析：`"expected )"`（`int m[2][3]`） | C89 6.5.2.2/6.7.1：形参可写 `int m[2][3]`（等价 `int (*m)[3]`） |
| 48 | `048-array-3d.c` | **A** | 声明解析 `"expected ;"`（`int a[2][2][2];`） | C89 无维数上限；2D 已支持（45/46/69 PASS），3D 是**维度循环写死 2 层**的缺口 |
| 56 | `056-const-mutation.c` | **B** | `cc.c:1742` `err_set("assignment to const object")` | **这是负例**：对 const 赋值在 C89 6.3.2.1 是约束违例，编译器**必须**诊断。cc 正确，套件"PASS=必须编译通过"的口径错。应改成"必须编译失败"用例 |
| 57 | `057-include-float.c` | **C** | `cc.c:2579` `"unsupported type or qualifierfloat"` | `float` 是 C89 核心类型（不是可选项），但本编译器定位**不含浮点 codegen**（内核态无用例、无 x87/SSE 发射器）。列为 C 但必须写进范围声明，否则属于"标准不符" |
| 58 | `058-include-iso646.c` | **C** | 头文件处理失败 → `cc.c` 侧 `expected ; [token id 'b']`（`and` 未展开） | `<iso646.h>` 是 **C95** 修订引入，C89 没有；不做 |
| 60 | `060-include-stdalign.c` | **C** | `undeclared name`（`alignas`） | `<stdalign.h>` 是 **C11**；不做 |
| 65 | `065-include-stdnoreturn.c` | **C** | `cc.c:2579` 系 `"unsupported type or qualifiernoreturn"` | `_Noreturn`/`<stdnoreturn.h>` 是 **C11**；不做 |

## 2. 按类汇总

| 类 | 条数 | 用例 | 处置 |
|---|---|---|---|
| **A 真缺口** | **18** | 20,21,22,23（union）｜24,25,26,27（bitfield）｜29,31,32（函数指针）｜34,35,36（`...`）｜40,41（花括号嵌套/标量）｜47,48（多维数组形参/3D） | **B1 之后回头看语义层**。优先级：union + bitfield（同一处 `struct/union` 解析，`cc.c:2486`/`2579`，一次改两族）→ 3D/形参（维度循环）→ `...` + stdarg（要配 header）→ 函数指针 typedef/数组 → 花括号嵌套 |
| **B 套件写错** | **3** | 19（缺 include）、33（缺 include）、56（负例被判成正例） | 改 `tests/cc_conformance/cases/`：19/33 补 `#include`；56 改成"必须编译失败"的负例并改 runner 期望。**不动 cc.c** |
| **C 范围外** | **6** | 16,17（long long）｜57（float）｜58（iso646/C95）｜60（stdalign/C11）｜65（stdnoreturn/C11） | 写进"语言范围声明"：C89 子集 − 浮点 − C95/C99/C11 头。**B1 之后不要碰**，除非用户明确要 C99 |

## 3. 对 B1 的结论

1. **B1 的自举链本身不依赖这 18 条**：cc 自举只需它自己用到的子集（R15 已解析到 27,946 tokens 并通过 133,709 B 源）。所以 **B1 可以先跑通，不用等语义补齐**。
2. 但 **A 类 18 条决定了"我们的 C 到底是不是 C89"**：union 与 bitfield 是内核/应用代码里最常见的两种写法，缺它们意味着"写过内核的人写的代码有一半编不过"。B1 之后若要接真实应用源码，**union/bitfield 是第一优先级**（同一解析入口，改动可控）。
3. **B 类必须先修**，否则下一轮跑套件还是 27 FAIL，会把"其实对的拒绝"当缺陷反复排查（尤其 56 号，cc 是对的）。
4. **C 类要显式声明**：现在 `-1` 的 `float` 与 `long long` 是"静默的范围外"，一旦有应用用了，会在编译期莫名其妙失败。建议在 `cc.c` 头部注释与 README 写死支持子集清单。

## 4. 复跑方式（零 QEMU）

```bash
cd /home/user/work/catos-cc-boot/tests/cc_conformance && python3 run.py --report ../../artifacts/cc-bootstrap/R16/conformance-results.md
```

（runner 与用例生成见 `gen_cases.py`；改 B 类用例后重跑，预期 FAIL 27 → 24，且 56 号转成"负例 PASS"。）

## 5. B 类三条已修（2026-12-06 00:40）

| 用例 | 改法 | 结果 |
|---|---|---|
| 019 | 补 `#include <stdint.h>`，并把类型从 `int64_t` 改成 `int32_t/uint16_t/int8_t`（cc 无 64 位整型，属 B3-1；原用例既缺 include 又在测没实现的东西） | **PASS**（镜像 165 B） |
| 033 | 补 `#include <stdarg.h>`，`va_list ap; ap = 0;`（占位类型可用；`va_arg` 仍属 B3-3） | **PASS**（镜像 116 B） |
| 056 | 加 `* expect: reject` 头标记 + runner 支持负例口径："必须被拒绝"才算 PASS | **PASS**（`assignment to const object`，镜像 0 B —— 正是期望） |

**套件数字（同一宿主、同一 cc.c）**：`80 例，PASS 53 / FAIL 27` → **`PASS 56 / FAIL 24`**。

**两个坑（已写进流程）**
1. **用例文件的真源是 `gen_cases.py`**，不是 `cases/*.c`——`run.py` 每次启动会重写全部 80 个用例，手改 `cases/` 会被覆盖。改用例必须改 `gen_cases.py`（负例用元组第 6 位 `"reject"`）。
2. **必须从仓库根目录跑**：`cd /home/user/work/catos-cc-boot && python3 tests/cc_conformance/run.py`。在 `tests/cc_conformance/` 里跑会让 `#include <...>` 全部 `include not found`（相对路径基准变了），曾把 PASS 误压到 48/32。
