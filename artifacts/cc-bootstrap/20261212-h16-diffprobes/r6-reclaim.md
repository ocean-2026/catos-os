# R6 回收记录（类 2 / 类 3）

- 基线 commit：`bb9f991`（B-1 修复后）。
- 基线底数：code **129,097** / data 89,309 / image **218,430** / 池 131,072 / 余 **1,975 B**；固定点 md5 `cae093813c801f668c8263e5e46c22dd`；conformance 78/2。

## 结论：净回收 **0 B**，无代码提交

目标是类 2（`nparams`/签名重复读取）与类 3（`sz==1/2/4/8` 宽度分支抽 `load_width`/`store_width` 助手）。两类复核后均未形成正收益。

### 类 2：参数个数 / 签名读取
- `sym_t.nparams` 仅在 `parse_fptr_local`（cc.c:2195）写入，**全程无读取**；删除字段不影响 guest code 池（结构体型字段不占 emitted 代码）。
- `parse_fptr_local`（2159–2196）与 `parse_func`（2599–2643）两段参数循环看似同构，实际语义分叉：
  - `parse_func`：登记局部槽、数组首维退化、`...` 可变参、参数名必须存在；
  - `parse_fptr_local`：参数名可选、跳数组维、不登记槽。
  - 二者是宿主端解析逻辑的重复，不在 guest emitted image 里形成可调用的同构代码块；抽宿主助手只减源码行数，不减 128 KiB 池口径的 code/image。**无可量 guest 收益，不动。**

### 类 3：宽度分支助手
- 候选站点（指针已在 EAX 的 `es==1` 有符号加载）：compound 旧值加载（原 1865）与 `do_incdec` 旧值加载（原 1935），两处字面同构：
  ```c
  if (es == 1) e_ldsx_eax_ptr(); else e_ld_eax_ptr();
  ```
- 试抽宿主助手 `e_ldsx_sz(int sz)` 替换两处（scratch `cc-p58-r6`）。固定点实测：
  - code 129,097 → **129,109（+12 B）**，image 218,430 → **218,442（+12 B）**。
  - 负收益，按规则**立即撤回**，scratch 改动已 `git checkout`，worktree 已删除。
- 其余宽度站点（local/global 的 `sz==1` 符号/零扩展、store 的 `e_store_sz`）寻址方式或符号性不一致（ebp 偏移 / 间接指针 / unsigned / signed），且助手仍是宿主端发射封装；不再扩大试面。

## 门禁状态
- R6 未改主干代码，主干停在 `bb9f991`；上一轮 B-1 门禁保持：conformance 双跑 78/2 逐字节一致、固定点 CC2==CC3、repro P1–P9 GREEN、红线 029=139 / 030=0 / 070=5。
- 未挖到 ≥200 B，按规则不凑数、不留负收益改动。
