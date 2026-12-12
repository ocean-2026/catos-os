# H16-A 回收第五轮（R5）

- 基线（S1 落地后）：code 129,399 / image 218,732 / 余 1,673 / 固定点 `c0bed596…` / 78/2。
- 落点 commit **`34c7d85`**。

## 实测回收

| 项 | 基线 | R5 后 | Δ |
|---|---|---|---|
| code | 129,399 | **129,079** | **−320 B** |
| image | 218,732 | **218,412** | **−320 B** |
| 余 | 1,673 | **1,993 B** | +320 |
| 固定点 md5 | c0bed596… | `61b611e87bfd2514ddaef2e3a17a72cc` | CC2==CC3 PASS |

## 抽取内容（仅类 1）

- 5 处变量下标扫描站点（`la`/`li`/`k`）的重复 `peek(n)->kind==TK_PUNCT && peek(n)->op==…` 字段链，改走 R4 已落的 `peek_op(n,op)` 助手：
  - `gen_assign_expr` 数组下标深度扫描：`peek_op(la, OP_LSB/RSB)`
  - `parse_program` struct/union 体匹配：`peek_op(li, OP_LB)`、`peek_op(k, OP_LB/RB)`
- 纯等价替换，未改 codegen 行为。

## 门禁

- 固定点 CC2==CC3 PASS；conformance 双跑逐字节一致 **78/2**（仅 035/036）；repro P1–P9 GREEN，P3 自复现 `61b611e8…`；红线 029=139 / 030=0 / 070=5。

## 未做（达标停手，未凑数）

- 类 2（`nparams`/签名读取重复）：未量。
- 类 3（`load_width`/`store_width` 宽度分支助手）：涉及代码生成本体，未动。
- 目标 ≥200 B 已达（−320），按规则停手。
