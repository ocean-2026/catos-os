# H16-B 差分探针扩容（cc vs gcc，host-only，未改 cc.c）

- 探针目录：`tests/cc_diff_probes/`（24 个 `d*.c` + `diff.sh`）
- 方法：`cc_host` 编出 `.ce` → `ce_native32 --exitval` 取 cc rc；gcc 编原生二进制取 gcc rc；探针自身判对返回 42，错误码 1/2…。`FAIL` = 该侧未产出镜像。
- 基准：R5 回收后底数 code 129,079 / image 218,412 / 固定点 `61b611e8…`。
- 原始对照表：`raw-table.txt`。

## 结论速览

- **24 探针，22 一致，2 不一致。**
- 不一致 1 条判为 **cc 候选 bug**（B-1）；1 条判为 **方言限制**（L-1），不计 bug。

## 不一致清单

### B-1（候选 bug）fptr 间接调用作加法/减法左操作数，返回值被冲掉

- 探针：`d16-fptr-result-arith.c`；cc rc=**1**，gcc rc=**42**。
- 最小用例：
  ```c
  int mul(int a, int b) { return a * b; }
  int ce_main(int argc, char **argv) {
      int (*fp)(int, int);
      fp = mul;
      int r = fp(3, 4) + 2;     /* 期望 14，cc 得到非 14 */
      if (r != 14) return 1;
      return 42;
  }
  ```
- 隔离矩阵（同一 host cc）：

  | 形态 | 结果 |
  |---|---|
  | `r = fp(3,4);`（直接赋值） | ✅ 42 |
  | `r = mul(3,4) + 2;`（普通函数调用左值） | ✅ 42 |
  | `r = 2 + fp(3,4);`（fptr 在**右**操作数） | ✅ 42 |
  | `r = fp(3,4) * 2;`（乘法左值） | ✅ 42 |
  | `if (fp(2,3) != 5)`（比较左值，d15） | ✅ 42 |
  | `r = fp(3,4) + 2;`（**加法**左值） | ❌ 1 |
  | `r = fp(3,4) - 2;`（**减法**左值） | ❌ 1 |

- 判定：**cc bug**，不是方言缺口——fptr 槽赋值、间接调用、比较取值、普通调用进加法都已支持；仅「间接调用结果作为 `+`/`-` 左操作数」时，调用返回的 eax 在右侧操作数求值/压栈过程中被覆盖，未先 spill。乘法路径与右操作数路径不受影响。
- 影响面：局部 fptr 槽经 `call eax` 后接入加法/减法表达式；不影响独立调用、比较、乘法、右操作数。
- 待办：归入 cc bug 台账（非本轮修复）。

### L-1（方言限制）结构体内嵌函数指针成员声明符不支持

- 探针：`d22-struct-fptr-member.c`；cc `FAIL`（无镜像），gcc rc=42。
- cc 诊断：`cc: line 1: member name expected [token: punct (]`。
- 最小用例：
  ```c
  struct box { int (*fp)(int, int); int v; };
  int add(int a, int b) { return a + b; }
  int ce_main(int argc, char **argv) {
      struct box b;
      b.fp = add;
      if (b.fp(1, 2) != 3) return 1;
      return 42;
  }
  ```
- 判定：**方言限制**——结构体成员解析器只收普通标识符声明符，未收 `(*fp)(...)` 函数指针声明符。普通 struct 成员读写、成员复合赋值均正常（d14/d23 42）。非运行时错值，属未实现的声明形态，记入语言面缺口，不算回归 bug。

## 一致探针inventory（22，均 42/42）

| 类别 | 探针 |
|---|---|
| 算术/复合赋值/三元 | d01 链复合赋值、d02 嵌套三元、d03 分支内复合、d04 混合位运算 |
| 多维数组/形参退化 | d05 二维形参写回、d06 三维往返、d07 一维形参求和、d08 数组元素复合、d24 二维形参按下标取 |
| 字符串/字符 | d09 字符串下标、d10 字符数组赋值、d11 字符算术 |
| union | d12 int/char 别名、d13 数组成员 |
| struct | d14 成员读写、d23 成员复合赋值 |
| 函数指针 | d15 槽调用、d17 三元选函数、d18 括号解引用复合、d19 指针指数组元素 |
| 宽度/符号 | d20 无符号 char 加载、d21 有符号 char 负值 |

## 备注

- d03 初版探针自身算错（`b+=a` 应为 5，误写期望 10），cc 与 gcc 当时同为 rc=1；已更正期望为 5，复跑 42/42。
- 探针只用 int/char/数组/union/struct/fptr，不依赖指针宽度（避开 32/64 位假阳性）。
- 本轮未修改 `kernel_v25/extapp/cc.c`。
