# 刀3 variadic 034–036 — 阻塞评估（未落地，代码已回退，未 commit）

- **已拍板（2026-12-12 01:5x）：走 C，整批延后，不抬 OB_MAX。** 决策与理由已写入 §18.5 R19-刀3 行与余量墙，不只留在本 NOTE。增量复测见 `20261212-0200-variadic-presearch/variadic-budget-card.md`。
- 时间：2026-12-12 01:53 (+08:00)；工作树 `feat/cc-bootstrap2`，回退后回到 `bd76427`（刀2 代码）。
- 结论：**本批超出 code 池，按预算规则停下报取舍，未做穿、未提交。**

## 实测体积（临时抬 OB_MAX=262144 测量，真实池 OB_MAX=131072）

| 方案 | code | 对池余量 | 源码 B | tokens |
|---|---:|---:|---:|---:|
| 刀2 基线 | 130,862 B | 余 210 B | 150,193 | 30,353 |
| 全量（省略号形参 + `skip_paren()` + va_start/va_end/va_arg 占位分支） | **131,726 B** | **超 654 B** | 151,276 | 30,511 |
| 拆半：仅省略号形参（034） | 131,056 B | 余 **16 B**（过薄） | 150,324 | 30,386 |

## 阻塞点

1. **code 池先于 token 池触顶**：全量方案 +864 B code，超 OB_MAX 654 B；token 余 2,147 尚宽，但 code 池只有 210 B 余量。
2. **035/036 还缺 `va_list` 原生类型**：两例源码**没有** `#include <stdarg.h>`（对比 033 有 include），`va_list ap;` 报 `undeclared name [id 'va_list']`。即便内置函数分支落地，仍须把 `va_list` 进 `is_type_kw`/`parse_type` 作不透明指针占位——这部分 code 增量尚未计入 131,726。
3. 全量真实语义（va_start 栈帧锚定、va_arg 按类型取参、va_end）属 M1b；本批只做编译级占位，运行时值 NOT RUN。

## 待拍板取舍（三选一，未自行决定）

- **A 抬 code 池 OB_MAX**：容量变更，按 B1 审计须同步复核堆余量 + `--strict` + 14 门（本窗 NOT RUN）；不能在禁推窗口内闷头抬池。连带确认是否同步抬 TOK_MAX / USER_HEAP_MAX。
- **B 拆半先落 034**：只吞 `...` 形参，code 131,056（余 16 B，过薄，下一刀几乎无 code 余量）；035/036 延后。需父代理确认接受 16 B 余量。
- **C 整批延后**：034–036 全部留到抬池或砍出 code 余量后的窗口；本窗不动可变参数。

## 案例事实（供下批参考）

- 034 `int f(int x, ...) { return x; }` + `f(1)`：仅需省略号形参解析。
- 035 `va_list ap; va_start(ap, x);`：需 va_list 类型 + va_start 占位。
- 036 `int y = va_arg(ap, int);`：需 va_list 类型 + va_arg 占位（第二参是类型名，不是表达式）。
- 词法：无 `...` 标点，`...` 被 lexer 切成三个 `OP_DOT`。

## NOT RUN

guest 运行、内核重链、`--strict`、14 门；可变参数运行时取参未实现。
