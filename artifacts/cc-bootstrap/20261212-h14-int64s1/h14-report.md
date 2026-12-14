# H14（R4 落地 + int64 S1 待命包）

隔离硬边界：纯宿主 shim，不起 QEMU、不依赖 ISO、不 push。R4 为规则内负增量已落主干；S1 包在 scratch 封存，未 apply。

## 1. R4 落地（已入主干 commit `9886673`）

- `peek_op(n,op)` lookahead 助手，转换 9 处定址重复链（变量下标扫描站点 la/li/k 5 处未纳入）。
- 实测（主干复跑）：code 129,756 → **129,344（−412 B）**；image 219,126 → **218,714（−412 B）**；**余 1,728 B**。
- 固定点 CC2==CC3，md5 `4a739803f9cede1da1daabbfe2fd09ef`；conformance 双跑逐字节一致 **76/4**（016/017/035/036）；repro P1–P9 GREEN，P3 自复现。
- 红线 029=139 / 030=0 / 070=5，无回归。

## 2. int64 S1 待命包（scratch `cc-p58-s1` @ `9886673`，未 apply）

- 产物（`artifacts/cc-bootstrap/20261212-h14-int64s1/`）：`int64-s1-landing.patch` + `int64-s1-landing.md`。
- 改动：仅 `parse_type` 两处——认第二个 `long`（`seen_long=2`）；`seen_long==2` → `sz=8`。声明/8 B 槽/低字初始化/`(int)` 截断复用既有通道。

### 实测（相对 R4 新底数）

| 指标 | R4 基线 | S1 | Δ |
|---|---|---|---|
| code | 129,344 | 129,399 | **+55 B** |
| image | 218,714 | 218,732 | **+18 B** |
| data | 89,346 | 89,309 | −37 B |
| 余 | 1,728 | **1,673 B** | −55 |
| conformance | 76/4 | **78/2** | 016/017 转 PASS，仅余 035/036 |
| 固定点 md5 | 4a739803… | `c0bed596770f355049a3f0498cdad479` | CC2==CC3 PASS |

- 门禁：双跑逐字节一致；repro P1–P9 GREEN，P3 自复现；红线 029=139 / 030=0 / 070=5；探针 016=1、017=1（低字截断）。
- 判定：Δcode **+55 ≤900**，未让既有 FAIL 增多 → **做成**。
- NOT RUN：高 32 位写入、`edx:eax` 64 位算术、8 B binop/一元运算、8 B 槽间高字搬运；S2 再做 64 位 codegen。

## 3. 待命包清单（谁批落谁，不批明早带包合并）

- p32：`artifacts/cc-bootstrap/20261212-h13-p32pkg/p32-landing.patch`（+791，破 350 线，待口径修订/例外）。
- int64 S1：`artifacts/cc-bootstrap/20261212-h14-int64s1/int64-s1-landing.patch`（+55，规则内，但本轮按上级要求只封包未 apply）。

## 4. 待拍板

- ≤350 单刀线口径修订；p32 是否例外；S1 是否落地；035/036 `va_list`/`va_start`/`va_arg`；R3 `pp_e_*` 通用化仍不做。
