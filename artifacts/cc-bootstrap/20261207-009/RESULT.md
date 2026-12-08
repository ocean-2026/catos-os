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

## 结论
**（等窗口，未跑）**
