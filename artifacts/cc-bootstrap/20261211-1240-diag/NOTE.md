# 自举线 12:00 午间补位轮（宿主层，零 QEMU）

- 起始 tip `7281c8f`（feat/cc-bootstrap2）
- 本轮只做宿主：未起 qemu-system、未 push、未使用凭证、未动主树代码

## 1) 诊断误导已修（本轮唯一落地的代码改动）

`parse_program()` 的 “unsupported type or qualifier” 分支先 `err_set()` 再 `g_ti++`，
而打印处用的是 `g_tok[g_ti]`，于是方括号里印的是**出错 token 的下一个**。

修法（`kernel_v25/extapp/cc.c`）：

- 新增 `static int g_err_ti`，在 `err_set()` 里快照当时的 `g_ti`（单点覆盖所有报错路径）；
- 新增 `err_tok()`：`g_err_ti` 合法就返回它，否则回落 `g_ti`；
- 打印块改用 `err_tok()`（行号、kind、符号都取同一 token）。

A/B 实测（同一份源码，分别用改前/改后 cc 编 `case-bad-token.c`）：

| 输入 | 改前 | 改后 |
|---|---|---|
| `SRC_MAX y;` | `unsupported type or qualifierSRC_MAX [token: id 'y']` ← 印的是下一个 | `... [token: id 'SRC_MAX']` |
| `int a = 1 struct S s;` | `expected ; [token: id 'S']` | `expected ; [token: id 'struct']` |

## 2) 判据：字节级固定点（宿主独立复现）

改后源码 138,679 B / 28,447 tokens（SRC_MAX 172,032、TOK_HEAP 32,500，余 4,053）。

```
旧 cc2 编新 cc.c  -> NEW2 209,733 B  md5 f566c095bb8d98cca1a047fdd4a33ab6
NEW2   编新 cc.c  -> NEW3 209,733 B  md5 f566c095bb8d98cca1a047fdd4a33ab6   ← 字节一致
```

即改动后自举环仍是固定点，且比 B1 版（209,651 B / 0d917c9d…）+82 B。

`tests/cc_bootstrap_repro/repro.sh` 四条 pin 全绿：

```
P1 PASS 宿主 cc 解析 enum 体 + typedef
P2 PASS CC2 解析同一文件
P3 PASS CC2 自编 cc.c 字节一致（f566c095bb8d）
P4 PASS 诊断指向真出错 token（SRC_MAX 而不是 y）
N1 PASS 旧代 CC2 仍然失败（探针不瞎）
```

## 3) int64 这一类：只出草案，未改代码

结论先行：**int64 不是 8 类里最小的一类**。`cc.c` 没有任何表达式类型跟踪（`g_expr_sz` /
`expr_sz` / `g_lsz` 全无命中），宽度处理只有 `sz==1` 与 `else 4` 两档（`cc.c:1124/1132/1305/1414/2191`）。
详见 `int64-fix-draft.md`。因此本轮**不动** int64 生产代码，行为仍是显式报错
`cc.c:1966 "long long (64-bit) not supported yet"`，判据记 **NOT RUN**（没有任何 64 位行为被验证）。

建议改挑 `init-list`（040/041）或 `multi-array`（047/048）作为下一批“最小类”，理由见草案第 3 节。
