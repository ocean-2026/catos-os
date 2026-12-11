# 诊断文本为什么指错 token —— 读码证据链

## 现象

`CC2` 自编 `cc.c` 时报过 `SRC_MAX [token: id 'typedef']`。看起来像“解析器停在 typedef 上”，
实际上方括号里的 token 与失败无关。

## 三处代码

| 位置 | 代码 | 含义 |
|---|---|---|
| `kernel_v25/extapp/cc.c:2644-2647`（改前） | `err_set("unsupported type or qualifier"); sncpy(g_msg+slen(g_msg), q, ...); g_ti++; return;` | 先把当前 token 名字拼进消息，**然后**把游标推进一格 |
| `cc.c:3139-3146`（改前） | `api->write("cc: line "); print_int(g_tok[g_ti].line); ... g_tok[g_ti].kind ...` | 打印用 `g_ti`，此时已指向**下一个** token |
| `cc.c:161-165`（改前） | `err_set` 只记录消息，不记录 token 位置 | 没有任何“出错时游标”的快照 |

推论：`g_msg` 尾部的 `SRC_MAX` 才是真凶，`[token: id 'typedef']` 只是它后面那个 token。
对 `SRC_MAX y;` 这种输入，改前会印 `[token: id 'y']` —— 同一个 bug 的最小形态。

## 修法

1. `err_set()` 里快照 `g_err_ti = g_ti;`（`g_ti` 的声明因此上移到 `err_set` 之前）；
2. 新增 `err_tok()`：`g_err_ti` 落在 `[0, g_ntok]` 就用它，否则回落 `g_ti`；
3. 打印块全部改走 `err_tok()`，保证“行号 / kind / 符号”来自同一个 token。

`err_set` 的第一处调用即生效（`if (g_err) return;` 之前不覆盖），所以多级调用
（例如 `parse_type` 内部失败后外层再报）仍指向最初那次失败的位置。

## A/B 证据（`tests/cc_bootstrap_repro/repro.sh` P4 固定）

```
改前: cc: line 1: unsupported type or qualifierSRC_MAX [token: id 'y']
改后: cc: line 1: unsupported type or qualifierSRC_MAX [token: id 'SRC_MAX']
改前: cc: line 1: expected ; [token: id 'S']        (int a = 1 struct S s;)
改后: cc: line 1: expected ; [token: id 'struct']
```

## 与 B5 其他 FAIL 的关系

这条只修**诊断可读性**，不改任何语义。B5 的 24 例 FAIL 是 8 类能力缺口，
其中 headers 5 例（059/061/062/063/064）已转 PASS，其余仍在。
