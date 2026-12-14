# H13（00:0x–00:40）p32 待命落地包 + R4 度量

隔离硬边界：纯宿主 shim，不起 QEMU、不依赖 ISO、不 push、不碰主干代码。两件事均未把改动 apply 到主干。

## 1. p32 待命落地包

- scratch worktree：`/home/user/work/cc-p58-p32pkg`（detached HEAD `7a977db`）
- 封存产物（本目录）：
  - `p32-landing.patch` — 基线 `7a977db` vs 落改后 `cc.c`，两处 hunk（帧窄化 1253 / 既有路径扩展 1578–1602）。
  - `p32-landing.md` — 基线 commit、改动点 file:line、Δcode/Δimage、预期落完四项值、验收命令、回滚命令、已验记录。

### scratch 内全套门禁实测（与 H12 双改树一致）

| 门禁 | 结果 |
|---|---|
| 固定点 | CC2==CC3，image 219,917 B，md5 `9afaa94db5b63f73093c1c3b0dfc9b39`，PASS |
| conformance | 双跑剥离时间戳逐字节一致，**76 PASS / 4 FAIL**（016/017/035/036，同名同基线） |
| repro | P1–P9 GREEN；P3 自举复现同一 md5 |
| 红线运行值 | 029 rc=139（未初始化指针，基线行为保留）；030 rc=0；070 rc=5；P9=3 |
| 目标探针 | pa `fa[0](1,2)` rc=**3**；pb `fa[0]()` rc=**7** |

### 增量与合规状态

- code 129,756 → **130,547（+791 B）**；image 219,126 → **219,917（+791 B）**；余 **525 B**。
- 拆分：帧窄化 +129 B，扩展本体 +662 B。
- **破现行「单刀 ≤350 B」线**（+791）；余量 525 过 ≥400 线。包封存待命，是否 apply 待口径修订/例外批准，本侧不自行落地。

## 2. R4 度量：`peek_op(n, op)` lookahead 助手

- scratch worktree：`/home/user/work/cc-p58-r4`（detached HEAD `7a977db`）
- 候选补丁：`r4-peekop-candidate.patch`（未 apply 主干）
- 做法：新增 `static int peek_op(int n, int op)`（置于 `peek` 声明之后；首次放在 `peek` 前致隐式声明冲突，已修正）；转换 **9 处**定址重复链 `peek(k)->kind==TK_PUNCT && peek(k)->op==…`。变量下标扫描站点（`la`/`li`/`k`，1829/1830/2854/2861/2862）属另一类，本轮未纳入。

### 实测净变化

| 指标 | 基线 | R4 落改 | Δ |
|---|---|---|---|
| code | 129,756 | 129,344 | **−412 B** |
| image | 219,126 | 218,714 | **−412 B** |
| 固定点 md5 | d6b03614… | `4a739803f9cede1da1daabbfe2fd09ef` | CC2==CC3 PASS |
| conformance | 76/4 | 76/4 | 无回归 |
| repro | GREEN | GREEN（P3 自复现） | 无回归 |

**结论：净值为正（−412 B），记入「可落候选」。** 本轮不落码；后续回收块可在单刀线内优先考虑此候选（−412，远低于 350 释放线以下的纳入门槛口径，见上级判定「单处 ≤350 B 释放为正才留」——本候选释放 412 B，达标）。

## 3. 未做 / 待决

- R3 `pp_e_*` 优先级链通用化：自举方言风险高，本轮不做，仅留清单。
- p32 包与 R4 候选均未进主干 commit；主干 `7a977db` 工作树干净。
- 待上级/用户拍板：≤350 单刀线口径是否修订；p32 例外申请；int64 S1 是否先做。
