# H16-B 差分探针扩容（cc vs gcc，host-only，未改 cc.c）

- 探针目录：`tests/cc_diff_probes/`（24 个 `d*.c` + `diff.sh`）
- 方法：`cc_host` 编出 `.ce` → `ce_native32 --exitval` 取 cc rc；gcc 编原生二进制取 gcc rc；探针自身判对返回 42，错误码 1/2…。`FAIL` = 该侧未产出镜像。
- 基准：R5 回收后底数 code 129,079 / image 218,412 / 固定点 `61b611e8…`。
- 原始对照表：`raw-table.txt`。

## 结论速览

- **26 探针，25 一致，1 不一致。**
- B-1 fptr 加法/减法左值缩放 bug **已修复**（见下）；剩 1 条判为 **方言限制**（L-1），不计 bug。

## 不一致清单

### B-1（已修复，commit `bb9f991`）fptr 间接调用作加法/减法左操作数被误当指针缩放

- 原探针：`d16-fptr-result-arith.c`；修复前 cc rc=1，gcc rc=42。
- 根因：间接 `call eax` 返回后未清 `g_ex_psz`，fptr 槽经 `gen_lvalue` 发布的指针 pointee 尺寸残留到二元运算；加法/减法路径据此把整数 rhs 按 pointee 尺寸缩放（`fp(3,4)+2` 被算成 12+2×4=20）。乘法/右操作数路径不走该缩放，故当时正常。
- 修复：间接调用分支 `e_add_esp(n*4)` 后补 `g_ex_psz = 0`（调用结果是标量，不是指针）。仅动该分支，未改 `*`、比较、赋值路径。
- 回归探针：`d16`（`fp(3,4)+2`）、`d25-fptr-rhs-add`（`2+fp(3,4)`）、`d26-fptr-lhs-sub`（`fp(3,4)-1`）全部 42/42。
- 修复后增量：code 129,079→**129,097（+18 B）**，image 218,412→**218,430（+18 B）**；固定点 `cae09381…`，78/2，repro GREEN。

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
