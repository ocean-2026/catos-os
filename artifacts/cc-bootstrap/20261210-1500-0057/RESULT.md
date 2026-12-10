# #57：switch 的空 case 体被编成「恒不命中」（2026-12-10 14:4x–15:2x，纯宿主，未占 QEMU）

## 一、怎么发现的

#56 修好后，CC2 对 `cc.c` 的第一次失败从「第 1 行 expected ;」推进到 **line 126**；再一缩就落到一条 `static void memzero(char *p, int n)` 的 for 循环上。继续缩成一行：

```c
int ce_main(void){int i;int n; i = i < n; return 0;}
```

binary operator 全矩阵实测（同一个 CC2 镜像）：

| 运算符 | 结果 | 运算符 | 结果 |
|---|---|---|---|
| `+` | **expected ;** | `-` | OK |
| `*` | **expected ;** | `%` | OK |
| `/` | **expected ;** | `&` `\|` `^` | OK |
| `<<` | **expected ;** | `>>` | OK |
| `<` `>` `<=` | **expected ;** | `>=` | OK |
| `==` | **expected ;** | `!=` `&&` `\|\|` | OK |

失败集合 = `+ * / << < > <= ==`；成功集合 = `- % & | ^ >> >= != && ||`。
对照 `binop_prec()` 的源码，规律立刻出来：**多标签 case 组里只有最后一个标签是活的**。

```c
case OP_EQ: case OP_NE: return 7;                                  /* NE 活，EQ 死 */
case OP_LT: case OP_GT: case OP_LE: case OP_GE: return 8;          /* GE 活，前三个死 */
case OP_SHL: case OP_SHR: return 9;                                /* SHR 活，SHL 死 */
case OP_PLUS: case OP_MINUS: return 10;                            /* MINUS 活，PLUS 死 */
case OP_STAR: case OP_SLASH: case OP_PERCENT: return 11;           /* PERCENT 活，前两个死 */
```

## 二、根因（cc.c 的 switch 代码生成，不是 CC2 特有）

`cc.c` 的 `case` 分支（原 `parse/emit switch` 段）：

```c
ob8(0x8B); ob8(0x04); ob8(0x24);    /* mov eax,[esp] */
ob8(0x3D); ob32((uint32_t)v);        /* cmp eax,imm32 */
int jne = e_jnz_fwd();               /* jne after_body */
<body 语句...>
e_patch_here(jne);                   /* 打补丁到 body 之后 = 下一个 case 的 test */
```

它靠 `jne after_body` + 「body 非空」来区分命中/未命中。**当 body 为空**（`case A:` 后面紧接 `case B:`），`after_body` 恰好等于下一条 case 的 `mov eax,[esp]`，于是：
- 命中 A ⇒ 不跳，直接落进 B 的 test ⇒ B 的值不等于 A ⇒ 又被 `jne` 跳过 ⇒ **A 永不命中**；
- 未命中 A ⇒ 跳到同一处 ⇒ 行为与命中完全相同。

生成码硬证据（`cases/SW-unfixed.asm`，`switch(x){case 1: case 2: return 10; ...}`）：

```
200002d: cmp $0x1,%eax
2000032: jne 0x2000038      ; rel32=0 ⇒ 目标就是下一条 = case 2 的 cmp ⇒ case 1 死
2000038: mov (%esp),%eax
200003b: cmp $0x2,%eax
2000040: jne 0x200004f      ; 这次才是真跳
2000046: mov $0xa,%eax      ; 共享 body
```

## 三、影响面（严重）

1. **所有**由 cc 编出的 .ce 里，凡「多标签 case 组」都只有最后一个标签生效——包括 cc 自己。所以这一条同时解释了 **#55 之前那些"CC2 什么都编不过"的表象**：`binop_prec` 把半个 C 的二元运算符判成"不是运算符"，表达式解析随即在第一个操作数后就收尾。
2. 与 #53/#54/#56 不同层：#53/#54 是 codegen 少一次/多一次解引用，#56 是符号表重定位，#57 是 **switch 标签控制流**。三者叠加才造成 CC2 不可用。
3. 静默：不报错、不崩，只是走错分支（`binop_prec` 返回 -1 → 上层报 `expected ;`，看起来像语法错误）。

## 四、修法（`proposal/fix-57-switch-empty-case.diff`，+~30 行，宿主已验证）

单趟扫描里维护两组待回填的跳转：

- `sw_je[]`：`case` 的 `je body` 槽。遇到该组第一个真正的语句时才回填（所以「一串空 case」的 `je` 会一直挂到下一个有体的组，全部落到同一个 body）；
- `sw_jn[]`：`case` 的 `jmp next` 槽（跳过本组 body，避免未命中掉进 body）。在下一条 `case`/`default` 的 test 位置回填；`default` 体开始处、`}` 处也要回填。

生成的形态变成 `cmp; je body; jmp next; body:`，空 body 时 `je` 与 `jmp` 都指向「下一个有体的 body」，命中与未命中的路径**不同**。

## 五、宿主验证（实测）

用例 `cases/SW.c`：

```c
static int pick(int x) {
    switch (x) {
    case 1: case 2: return 10;
    case 3: return 20;
    case 4: case 5: case 6: return 30;
    }
    return 99;
}
int ce_main(void) { return pick(1)+pick(2)+pick(3)+pick(4)+pick(6)+pick(9); }
```

| 编译器 | 编出的 .ce 在 32 位原生产运行器上的返回值 |
|---|---|
| 未修（只有 #53/#54/#56） | `357`（低 8 位 101）＝99+10+20+**99**+30+99 ⇒ case1、case4 死 |
| **修 #57** | **`199`** ＝10+10+20+30+30+99 ⇒ 全对 |

（返回值经 `eax` 传出；原 `ce_native32` 恒 exit(0)，验证时用了一份只改 `back_to_host` 打印 eax 的本地副本，未入库。）

修后镜像：`CC2_58.ce` 208,790 B（相比 #56 版 207,558 B）。

## 六、修后 CC2 的新失败点（下一条线索，**未判定**）

修 #57 后，CC2 编译 `cc.c` 从 **line 126 推进到 line 437**：

```
  135936 bytes, 28246 tokens
cc: line 437: no such member [token: punct &]
```

- 加了成员名探针后，报出的是**空成员名**（`member?`），即 `mn->len` 或 `mn->sp` 指向的内容不可靠，而不是"某个成员确实不存在"。
- 已排除的最小形态（这些都能过）：`f()->a`、`f()->a && f()->b`、`p->a && p->b`。
- 结论：**未判定**。下一刀要查 line 437 到底对应哪条语句（#define 跳过行与前导块的条件编译可能让物理行号与 token 行号错位），以及 `member access on non-struct` 分支里 `obj_st` 的来源。

## 七、纪律

- **未改仓库 `kernel_v25/extapp/cc.c`**；本次只提交证据与 diff，等窗口拍板是否与 #56 一起过门禁。
- 全部宿主（gcc + 32 位原生产运行器），未起 QEMU。

## 产物

- `proposal/fix-57-switch-empty-case.diff`
- `cases/SW.c`、`cases/SW-unfixed.asm`、`cases/SW-fixed.asm`（各含 .bin）
