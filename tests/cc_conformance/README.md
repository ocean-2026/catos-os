# tests/cc_conformance — cc 一致性用例套件（B5 / M1b）

对应待办 §18.3 第 4 条：freestanding C89 一致性用例，**宿主层运行**，
不碰 QEMU、不重打 ISO、不跑 14 门。本轮是骨架 + 基线实测；M1b 阶段已扩到 **342 例**（301–342 为
float/double/stdnoreturn 专项），并补运行时值断言（`* exit: N` 经宿主 CE/x87 模拟器校验 ce_main 返回值）。

## 目录

```
tests/cc_conformance/
├── run.py            # 宿主 runner：gcc 编 host_shim.c + cc.c，逐例喂 cc，写 results.md
├── gen_cases.py      # 用例生成器（重新生成 cases/ 下全部 .c）
├── cases/            # 342 个 .c 用例（生成产物，可重新生成）
├── results.md        # 真实跑出来的逐例 PASS/FAIL 表（勿手工美化）
└── README.md
```

## 怎么跑

```sh
python3 tests/cc_conformance/run.py
# 产物: tests/cc_conformance/results.md
```

- 宿主编译器：`gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include`，
  链接 `tests/host_shim.c`（真实文件 I/O 的 shim）+ `kernel_v25/extapp/cc.c`。
- 每个用例编译成一次宿主 cc 调用：`cc_host SRC.C OUT.CE`。
- `build/cc_host` 是缓存的宿主可执行，可删后重建。

## 用例格式

每个 `.c` 文件头注释带四个字段，runner 据此归类：

```c
/* case: 001-arith-add.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 整数加法 int+int
 */
```

| 字段 | 含义 |
|------|------|
| `category` | 覆盖域（见下表） |
| `baseline` | **预期**基线标签，见下；不是实测结论 |
| `feature` | 本用例考的语言点 |
| `expect` | 可选 `reject`：编译必须被拒绝（负向用例） |
| `exit` | 可选整数：编译后用 `tests/ce_sim.py` 运行，ce_main 返回值必须等于它 |

## 判分口径（编译级，本轮）

- **PASS**：宿主 cc 退出码 0，且写出非空输出镜像（`.ce`）；
  带 `* exit: N` 的用例还须 `ce_sim.py` 运行返回 N 且退出时 x87 栈平衡；
  带 `* expect: reject` 的负向用例须干净拒绝（exit=1 且带 `cc:` 诊断，崩溃不计通过）。
- **FAIL**：退出码非零，或无镜像 / 空镜像；诊断列记录首条 `cc:` 行。
- **SEMI**：编译被接受，但被测的**语义属性** cc 既不检查也不保证。
  R2 起 `const` 赋值、`noreturn` 已改为显式诊断（FAIL），不再静默接受；
  其余语义级缺口（指针穿透写 const、unsigned 算术转换等）在 B3 后续批补。

> 本轮**不**校验运行时值、内存布局、位域/union 布局正确性——那些要在
> 门禁放行、QEMU 单实例独占的环境里跑，属后续轮次。

### baseline 标签

| 标签 | 含义 |
|------|------|
| `PASS` | 现状 cc 子集内应能编译通过 |
| `FAIL` | 考的是 B3 尚未实现的特性，现状应当编不过 |
| `SEMI` | 编译接受、语义未强制（同上） |

`results.md` 里「基线」与「实际」两列分开记；两者不一致时以**实际**为准，
并在差距文档里登记原因，不许改结果凑基线。

## 覆盖矩阵（M1a 71 例 + M1b 301–342）

| 类别 | 用例 | 对应 §18.3 第 2 条语言点 |
|------|------|--------------------------|
| arith-promotion | 001–014 | 整型提升与常规算术转换、算术/位运算/移位/比较/逻辑 |
| int64 | 015–019 | long（ILP32 32 位）可编；long long/unsigned long long 显式报错；int64_t 未实现 |
| union | 020–023 | union（缺口，FAIL） |
| bitfield | 024–027 | 位域（缺口，FAIL） |
| func-pointer | 028–032, 070 | 声明/取址赋值/`call eax` 间接调用 PASS；`(*fp)` 前缀、typedef、指针数组 FAIL |
| variadic | 033–036 | 可变参数 / va_list（缺口，FAIL） |
| init-list | 037–044 | 初始化列表（一维数组/字符串可编；标量/嵌套 FAIL） |
| multi-array | 045–048, 069 | 二维声明/下标/写入回读 PASS；二维形参、三维 FAIL |
| array-decay | 049–052 | 数组到指针退化、下标、sizeof |
| const-semantics | 053–056 | const 声明接受；对 const 对象赋值 R2 起报错 |
| char-signedness | 066, 067, 071 | 字节加载按符号性选 movzx/movsx |
| int-width | 068 | short/long/signed/unsigned long 声明与转换（ILP32） |
| headers | 057–065 | 9 个必需头基本可用性（`#include` 与头内类型均未接入；noreturn 明确报错） |

## 已知限制（本轮基线事实）

1. **`#include` 尚未实现**：词法器把 `#` 开头的行当文本跳过（只支持极简
   `#ifdef/#else/#endif` 分支），所以头用例 FAIL 的根因是“头未被摄入 +
   头内类型/宏不可见”，两层耦合在一起；B3 第二批预处理落地后再拆开判。
2. 诊断只取首条 `cc:` 行；后续行在宿主 cc 输出里，未逐条入库。
3. 用例只要求 `ce_main` 入口；不含 libc 调用（cc 无标准库，只有自有 API 表）。
4. 数量口径：本轮 71 例；§18.3 第 4 条的 ≥300 例是 M1b 目标，不在本轮。

## M1b 增量（301–342，42 例）

| 用例 | 覆盖点 |
|------|--------|
| 301–305 | float/double 字面量、四则、一元负、f 后缀/scientific |
| 306–310 | int↔float↔double 提升、六种比较、混合比较、双向强转 |
| 311–313 | 浮点形参/返回值 ABI、全局 double |
| 314–317 | 浮点数组/指针算术、结构体 float/double 成员（值/箭头） |
| 318–323 | 复合赋值、自增自减、三元、逻辑运算、强转链、sizeof |
| 324–330 | 科学计数、<float.h>、混合交替形参、递归、<stdnoreturn.h> |
| 331–333 | 负向：裸 noreturn 未包含头、double `%`、double 位运算（须 reject） |
| 334–337 | float 舍入、5 参数栈偏移、float/double 局部数组初始化 |
| 338–342 | 全局 float/double 标量/数组整型常量初始化（P1 整改，fp_int_bits） |

> 浮点运行时断言基于 `tests/ce_sim.py` 的 x87 子集解释器（宿主验证用，
> 不替代 QEMU 客态门禁）；x87 以 80 位内部精度求值（FLT_EVAL_METHOD=2），
> NaN 比较不做 unordered 精确处理，属已知缺口。
