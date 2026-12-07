# R9 下一卡点（固定点未成立）

## 复现（客人，`stage/bootstrap-screen.txt`；宿主 `self-probe.txt` 一致）

```
heap: code 131072 src 131072 tok 28000 data 131072 sym 1024 st 16
source: /SRC/CC.C  131071 bytes, 27517 tokens
cc: line 1912: expression expected [token: punct /]
  data 85973/131072 B
[task 1 'cc' exit(1)]
```

- **cc2 / cc3**：均 MISSING（stage1 未产出 CC2.CE，stage2 `unknown command: /BIN/CC2.CE`）。
- **固定点 `cc2==cc3`**：**不成立**（产物缺失，无法比对 md5）。

## 卡点定位

| 项 | 值 |
|---|---|
| 行号 | 1912（诊断行号；pp 展开后映射，源物理行与 token 行号有偏移） |
| 原文 | `expression expected [token: punct /]` |
| 归类 | **语言面 / 表达式解析**（非 DATA、非 token、非 sym、非布局） |
| 报错点 | `cc.c:1398` `if (t->kind != TK_ID) err_set("expression expected")` |

## 已有能力（R10 修复线索）

- 优先级表 `binop_prec()` 已含 `OP_SLASH`（`:1568`，与 `OP_STAR/OP_PERCENT` 同优先级 11）。
- 代码生成 `gen_binary()` 已含 `OP_SLASH`（`:1610`，`idiv` 序列）。
- 常量表达式 `cexpr_mul()` 也支持 `/`（`:1974`）。
- **源码侧事实**：`cc.c` 运行时代码里几乎没有除法 `/`（仅词法/pp/常量表达式内出现），
  因此客人/宿主撞见的 `punct /` 更可能是：(a) 含 `/` 的字符串字面量（如 `"include/cc_std/"`、
  `"/SRC/"`）被词法切开，或注释边界误词法；或 (b) 某解析入口未递归进 `gen_binary`，把除号
  留在当前 token。两种都归 **语言面/解析**。
- **探针备注**：R9 尝试在 `:1398` 临时 dump 出错 token 拼写，宿主段错误（该 punct token 的
  `sp` 可能为 NULL，解引用即崩）。R10 先给 token dump 加 `sp` 非空守卫，再定位具体构造
  （数组下标 `a[x/y]`、实参、初始化项、字面量切分）。

## 已排除

- DATA 容量：85,973 / 131,072 B，余量充足，非数据段到顶。
- token 池：27,517 / 28,000，非 token 到顶。
- 堆/栈布局：strict RC=0，VMA overlap=False，无 #PF。
