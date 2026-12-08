# 009 探针：pp_expand_line 收到的实参（line/len/out/*o/cap）

## v1（2026-12-08 19:15 真跑）：**无效**
`009-expandentry.patch` 在 `pp_expand_line` 体外新增 `static int g_dbg2;` 并在体内用嵌套 `{ {` + `catos_api_t *a = __ce_api;` 打印。
结果：stage1 直接编译失败 —— `cc: line 653: member access on non-struct [token: punct ;]` → `CC2.CE` 未生成 → s2 四格全 `unknown command: /BIN/CC2.CE`。
证据：`20261207-009/out/run/s1_cc.txt`、`s2_t1_noinclude.txt`。
根因：`catos_api_t` 在该编译路径下不是结构体（`cc.c:38 typedef void catos_api_t;`），`a->write` 触发解析错误；与"嵌套花括号"无关。
该补丁已删除。

## v2（`009-expandentry-v2.patch`，宿主自检已过，**未跑**）
做法：不在 callee 里碰 api —— 只在 `pp_expand_line` 入口把 4 个值存进 4 个独立 `static int`，回到 `main`（`pp_process` 调用之后，`api` 在作用域内）再打印 `P a= b= c= d=`（out / len / *o / cap）。

自检（宿主，已做）：
1. `git apply --check` → **clean-to-apply**
2. **用内置 cc 自己编译打补丁后的 cc.c**：`/tmp/cc_host2 kernel_v25/extapp/cc.c` → `134520 bytes, 28103 tokens / image 207658 bytes / OK` —— cc 的语法面能过（这是关键自检，`sh -n` 不能替代）。
3. `gcc -std=c89 -pedantic -fsyntax-only`：打补丁后 40 个 error，**pristine 同样 40** → 新增 0（该门基线本就不干净，仅作增量对比）。

## 判据（写死）
| 代号 | 判据 | 含义 |
|---|---|---|
| M1 | `cap` 收到 0 或负 | 入口守卫 `*o>=cap` 立即成立 → 全部 putc 静默早退（与 008 完全吻合） |
| M2 | `out` 与 008 打出的 35,822,120 不同 | 实参传递错位（写到了别的缓冲） |
| M3 | `*o` 非 0 | 进来时指针就不是 0（先前已被改写） |
三条全不成立 → 推翻，转查 `pp_process` 循环体内 `out` 那 3 次读取对应的语句。

## 结论（2026-12-09 01:15–01:20 真跑，RELEASED rc=1）

| 侧 | out | len | *o | cap |
|---|---|---|---|---|
| stage1（cc.ce 编 CC.C） | 35,822,120 | 2 | 0 | 139,264 |
| **stage2（CC2 编 T1.C）** | **35,822,120** | **33** | **0** | **139,264** |

逐条：
- **M1（cap 收到 0/负）→ 不成立**：CC2 侧 `cap=139,264`，与 stage1 完全一致。
- **M2（out 变了）→ 不成立**：两侧同为 35,822,120。
- **M3（*o 非 0）→ 不成立**：两侧 `*o=0`。

**判定：「cap 传错 ⇒ 入口守卫恒真」这条假设推翻。** `pp_expand_line` 拿到的是完全正确的 `line/len(33)/out/*o(0)/cap(139264)`，却仍然一字节不写、`*o` 不自增（008 的 out0=0 / o=0 已证），且 stage2 仍是 `0 tokens`。
结合 `STATIC-CALLSITES.md`（两处调用点实参全部正确）+ `pp_putc` 本体正确（0x20067e3 守卫 / 0x2006835 存储 / 0x200684f 自增），故障点在 **`pp_expand_line` 函数体内部路径**，不在传参。

## 下一个可检验落点（010/011）
循环第 1 次迭代的 `i / c / pp_ident(c)`，以及标识符分支里 `pp_mac_find` 的返回值与 `nl`：
- 若 `pp_ident(c)` 对任意字符都返回真 → 整行被当作一个标识符吞掉，走宏查表路径（`g_err` + `continue`）→ 零写入，正好等于观测（`0 tokens`、`out[0]=0`、`*o=0`）。
- 若 `pp_mac_find` 对未定义标识符返回非 NULL 且 `fn=1` → 同样整行丢弃。
010（已备，`010-draft-looptop.patch`）先测 `i/len/c/id`；若 `id=1`，再上 011 测 `pp_mac_find` 返回值与 `nl`。
