# 013 FIX 后仍崩：第二处 codegen 错误（`f()->member` 多解一层）

纯宿主分析（读码 + 反汇编 + 最小用例），**未占 QEMU、未改 `kernel_v25/extapp/cc.c`**。
证据源：`/home/user/work/catos-merge/artifacts/cc-bootstrap/20261209-FIX/cc2.ce`（207,373 B，md5 `736d9485…`，即 main `43ea030` 的产物）。

## 1. 崩溃点定位（0x02018ec7）
`cr2=0x00000001`，故障指令 `0x2018ec7 mov (%eax),%eax`。所在函数 0x2018ea5 起，尾部调用 `accept_kw("enum")/parse_typedef/parse_enum…` 与 `expected }`/`expected ;`/`too many enum constants` 同址 ⇒ 是 **`parse_program()`**，故障语句就是它循环的第一句：

```c
while (cur()->kind != TK_EOF && !g_err) {      /* cc.c: ~2564 */
```
汇编对照（`host/dis-crash-site.asm`）：
```
2018ec0: call 0x2001932        ; cur()  → eax = &g_tok[g_ti]（已是 token_t*）
2018ec5: mov (%eax),%eax       ; ← 多余的一次解引用（把 kind 当指针）
2018ec7: mov (%eax),%eax       ; ← 真正要取的 kind；kind=1(TK_ID) ⇒ cr2=1
```
旧 CC2 报 `0x02018eaf`、新报 `0x02018ec7`，差 24 B —— **同一条语句**，只是 #53 修法让代码长度变了。所以"故障点搬家"不是新问题。

## 2. 根因：`->` 作用在"函数调用结果"上时无条件多解一层
`cc.c:1460-1480`（`gen_postfix` 的 "postfix ->member on a call result" 分支）：

```c
e_ld_eax_ptr();                   /* deref the struct pointer */   ← 错
if (moff) { add eax, moff; }
if (!mptr) e_ld_eax_ptr();        /* load the member value */
```
调用后 `eax` **本身就是结构体指针**（`token_t *cur()` 的返回值），这里再 `e_ld_eax_ptr()` 就把 `kind` 的值当地址用了。
变量写法 `p->kind` 走的是 `gen_lvalue`，那里 `e_ld` 是必要的（`&slot → 指针值`），两种基线不同，这段代码把两者混为一谈。

**影响面量化**（扫描"`call` 之后紧跟两条 `mov (%eax),%eax`"）：
| 镜像 | 双解引用站点 |
|---|---|
| main `43ea030` 编译出的 cc2 | **28** |
| 本补丁编译出的 cc2 | **0** |
`cc.c` 里 `cur()->…` 共 **33 处**（`grep -c "()->"`），其中 28 处落在该分支上，全parser 都在用（`cur()->kind`/`cur()->sp`/`cur()->len`/`cur()->num`）。

## 3. 顺带发现的第二个缺陷（同一分支）：指针成员在"链尾"不取值
`cur()->sp`（`sp` 是 `char*`）编成 `call; add $4; push` —— 拿到的是**成员槽地址**，不是 `sp` 的值；`if (cur()->sp != 0)` 于是恒真。原分支 `if (!mptr) e_ld_eax_ptr();` 只在非指针成员时取值，指针成员把地址留下了（本意是给后续 `->` 用，但链到头就漏了）。

## 4. 同类"一次性/残留状态"审计（用户要求的那一项）
| 全局 | 结论 |
|---|---|
| `g_star_no_load` | 已由 `43ea030` 修好（#53） |
| `g_lv_sz` (`cc.c:996`) | 只在 `gen_lvalue` 里写，读到它的地方（`1383/1408/1745/1835`）都在**同一条路径**上紧跟 `gen_lvalue` ⇒ 无跨语句残留 |
| `g_lv_step` (`cc.c:997`) | 同上（`1263/1265/1367` 写，`1836` 读） |
| `g_cond_skip/g_cond_depth` | 预处理器专用，靠 depth 配对，与 codegen 无关 |

⇒ **没有第二处 one-shot 泄漏**。013 这个是"无条件动作做多了"（extra deref），与 #53 的"一次性标志没复位"不同类。

## 5. 修法候选（`proposal/fix-arrow-after-call.diff`，基于 main 43ea030）
```c
+        int first_arrow = 1;
         for (;;) {
             if (at_op(OP_ARROW) && s->stidx >= 0) {
                 ...
-                e_ld_eax_ptr();                   /* deref the struct pointer */
+                /* 调用结果已是结构体指针；按值返回结构体才需要 */
+                if (!first_arrow || !s->is_ptr) e_ld_eax_ptr();
                 if (moff) { ob8(0x81); ob8(0xC0); ob32((uint32_t)moff); }
-                if (!mptr) e_ld_eax_ptr();        /* load the member value */
+                if (!mptr || !at_op(OP_ARROW)) e_ld_eax_ptr();   /* 链尾取成员值 */
+                first_arrow = 0;
                 continue;
```
- 首跳且函数返回指针 ⇒ 跳过前置解引用；多跳时 `eax` 是成员槽地址 ⇒ 仍要解一次（原逻辑保留）。
- 链尾：指针成员也要取值；后面还有 `->` 时保留地址给下一跳。

## 6. 验证（`check_arrow.py`，本次实跑）
```
before m7.c  call 后序列: mov | mov | push          ← 2 层（坏）
after  m7.c  call 后序列: mov | push | ...          ← 1 层（好）
before m9.c  call 后序列: mov | add $4 | push       ← 地址（坏）
after  m9.c  call 后序列: add $4 | mov | push       ← 值（好）
cc.c 用 before 编译器: buildOK=True  双解引用站点=28
cc.c 用 after  编译器: buildOK=True  双解引用站点=0
VERDICT: 修法有效（before>0, after==0 且 m7/m9 单层）
```
镜像尺寸：main（仅 #53）host 编出 207,355 B → 加本补丁 **207,225 B**（-130 B，28 处 `8b 00` 消失 + 少量链尾取值）。

## 7. 未做 / 已知边界
- **未改仓库 `cc.c`**（等你放行），未 build ISO、未跑 `--strict`、未跑 14 门、未跑 B2。
- `fa()->b->k`（跨结构体链式）仍报 `no such member`：该分支只按**函数返回的那个结构**查成员名，多跳不支持 —— 这是独立限制，不是 codegen 错。
- 修复后 CC2 尺寸会变（预计 ~207,2xx），B1 的堆/strict 账要在窗口里重算。
