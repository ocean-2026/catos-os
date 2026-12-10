# 012 触发条件（纯宿主，2026-12-09 12:5x–13:1x，未占 QEMU）

结论：**G5 的"守卫漏解引用"不是随机、不是 typedef/花括号上下文，而是 `g_star_no_load` 一次性标志泄漏**。

## 1. 机制（cc.c 三处引用，全部读原文核对）
- `cc.c:998`  `static int g_star_no_load;  /* one-shot */`
- `cc.c:1677` 赋值目标以 `*` 开头时置位，手动吃掉外层 `*`，再 `gen_unary()` 求地址：
  ```c
  g_star_no_load = 1;
  g_ti++;            /* consume '*' */
  gen_unary();       /* eax = target address */
  ```
- `cc.c:1554` `gen_unary()` 的 `*` 分支据此**跳过解引用**：
  ```c
  if (o == OP_STAR) { g_ti++; gen_unary();
      if (g_star_no_load) g_star_no_load = 0;   /* keep address */
      else e_ld_eax_ptr();
  }
  ```
**缺陷**：目标若是**单星**（`*p = v`），吃掉 `*` 后 `gen_unary()` 里再没有 `*`，标志没人清 ⇒ **泄漏到翻译单元里下一个 `*` 取值表达式**，把它的 `e_ld_eax_ptr()` 吞掉一层。

## 2. 最小复现（宿主，`host/m4.c` `m5.c` `m6.c`，同一个 `.cc_host` 编）
| 用例 | 内容 | 守卫 cmp 前的解引用 | 判 |
|---|---|---|---|
| m4 | `A: *p='x';` 然后 `B: if(*q>=cap)` | `lea 0x10; mov; push` = **1 层** | **坏（复现）** |
| m5 | 去掉 A，只有 B | `lea 0x10; mov; mov; push` = 2 层 | 好 |
| m6 | A + 中间插一个 `C: return *p;` 再 B | 2 层 | 好（标志被 C 吃掉） |

⇒ 一次性标志只毒害**紧随其后的第一个** `*` 读取；中间夹任何 `*` 读取就自动解毒。

## 3. tracer 证据（`host/trace-base.log`，在 `gen_unary`/`gen_assign_expr` 插 fprintf）
```
STAR line 135 flag 0
SET  line 199          ← *cap = n;        (cc_alloc)
SET  line 200          ← *cap = fallback_cap;
STAR line 643 flag 1   ← 被吞掉解引用的那个 *（就是 pp_putc 的 if (*o >= cap)）
STAR line 644 flag 0
```
行号是**预处理后**的计数（`cc.c` 655 行的守卫 → 643）。`SET 199/200` 对应源码 `cc.c:205` `if (p) { *cap = n; return p; }` 与 `cc.c:206` `*cap = fallback_cap;`——**泄漏源就是 `cc_alloc` 这两句**。

全文件 `flag 1` 的 `*` 只有 3 处：643（pp_putc 守卫＝受害者）、1905/1924（`**` 赋值目标链，标志本意，合法）。也就是说 **cc.c 自身只有这一处被毒害**，正好是 G5。

## 4. 修法（一行，未改仓库 cc.c）
`gen_assign_expr` 里求完目标地址后强制复位：
```diff
             g_star_no_load = 1;
             g_ti++;                          /* consume '*' */
             gen_unary();                     /* eax = target address */
+            g_star_no_load = 0;   /* one-shot must not leak into the next '*' */
             e_push_eax();
```
`**p = v` 的既有行为不变（内层 `*` 仍会消费标志），只是把"没人消费"的情形清零。

## 5. 验证（`check_guard.py`，本次实跑）
```
buggy compiler  buildOK=True  guard_deref=1  坏(漏解引用=CC2 G5)
fixed compiler  buildOK=True  guard_deref=2  好
VERDICT: REPRODUCED+FIX VERIFIED
```
镜像对照：pristine `25b5164d54ca8798a0a21ae91a53f93e` / 207,349 B；修后 `211db358eacb5f23e0d4c8da5894acbb` / 207,355 B（**+6 B = 恢复 3 处被吞掉的 `8b 00`**）。

### 方法教训（重要，已写进判例文档）
**泄漏发生在编译器自身**。所以"把源码里的 `g_star_no_load = 0;` 加上、再用旧的 `.cc_host` 去编 `cc.c`"验证不出任何效果（旧编译器自己还在泄漏，`SET 199/200` 照样发生）。正确验证姿势：**用修过的源码重新 gcc 构建内置 cc，再让它去编原样的 `cc.c`**——这也是自举链的真实路径（内置 cc 一旦修好，CC2 就跟着正确）。

## 6. 复现命令（仓库根，纯宿主）
```
sh artifacts/cc-bootstrap/20261209-012/repro.sh
# 或：python3 artifacts/cc-bootstrap/20261209-012/check_guard.py artifacts/cc-bootstrap/20261209-012
```

## 7. 未做（需主线排窗口，本轮不动内核）
- 改 `cc.c` 一行 → build + `check_link_layout.py --strict` RC=0 + **全量 14 门**（不许 `--subset`）；
- 重跑 B2 真实模式：预期 stage2 不再是 `0 tokens`，而是能出 `cc3.ce`（正常要跑 10 min+，需确认窗口）；
- B1 固定点（`cc2==cc3`）。
