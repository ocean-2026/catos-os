# 逐层 sha256 对照表（T-2026-12-04-02）

仓库：`/home/user/work/catos-os`（分支 main）。构建入口：`cd kernel_v25 && sh build.sh kernel`。

## 1. v2 修复后四次构建（热树 H1/H2，冷树 C1/C2）—— 当前生效

数据源：`repro/repro-table.txt`（由 `tools/build_repro_check.sh` 自动生成）。

| phase | build | kernel.bin sha256 | kernel.pe sha256 | symtab 条目 | .o 聚合(全 build/*.o) | .ce 聚合 | .so 聚合 |
|---|---|---|---|---|---|---|---|
| H | 1 | aac361a1473fa34b5c8470471645ebf12f5b5092df896809c67aacb3ee91732e | cfa9efcb2b40325d30c0196927ac1154ddb79c5df1bf28fc00e3bbb161ee6800 | 2287 | dc727c7b93042691ef18664d0aef07971b33ecfd4e35ecbf8e27f6581974deee | 0081451eab06de7da565576baaef447521443ddb7a9378a5f89fc4de95c0d8a7 | 5d9b53c82670e82e0fcb0d73ebaf543fc2b4ce9087fc1ca7b744ba79d9aa9024 |
| H | 2 | aac361a1…91732e | cfa9efcb…1ee6800 | 2287 | dc727c7b…4deee | 0081451e…c0d8a7 | 5d9b53c8…9aa9024 |
| C | 1 | aac361a1…91732e | cfa9efcb…1ee6800 | 2287 | dc727c7b…4deee | 0081451e…c0d8a7 | 5d9b53c8…9aa9024 |
| C | 2 | aac361a1…91732e | cfa9efcb…1ee6800 | 2287 | dc727c7b…4deee | 0081451e…c0d8a7 | 5d9b53c8…9aa9024 |

断言结果（脚本末尾自动核对，全部 MATCH）：

- 热树重复：H1.bin == H2.bin，H1.pe == H2.pe
- 冷树重复：C1.bin == C2.bin，C1.pe == C2.pe
- 冷树 vs 热树：C1.bin == H1.bin，C1.pe == H1.pe（无构建历史依赖）
- M5：`src/symtab.inc` 2287 条地址反查最终 PE，不一致 0 条（`repro/symtab-inc-check.log`）

### v2 层稳定性说明

- **.ce / .so 层**：四次聚合哈希一致 → CE 应用包与共享库构建确定。
- **.o 层**：四次全量 `build/*.o` 聚合一致（`dc727c7b…4deee`）；参与链接的对象集合与最终 PE/bin 一一对应。
- **PE / bin 层**：四次完全一致；PE `TimeDateStamp=0`。
- **符号表固定点**：Pass1 临时 PE → 表 v1 → L1；Pass2 从 L1 生成表 v2 → 重编 bsod.o(v2) → L2。`check_symtab_fixedpoint.py --convergence` 比对 L1/L2 共 3252 个符号地址相同；`--inc` 2287 条全部命中最终 PE。

## 1b. v1（单趟，历史快照 —— 已被 v2 取代，勿引用为基线）

> v1 虽确定性达标，但嵌入的是临时 PE 地址，符号解析错误（缺陷见 `LOG.md` §7.1）。下表仅作迭代留痕。

数据源：`repro/`（v1 运行记录，留存）。

| phase | build | kernel.bin sha256 | kernel.pe sha256 | symtab 条目 | .o 聚合(全 build/*.o) | .ce 聚合 | .so 聚合 |
|---|---|---|---|---|---|---|---|
| H | 1 | d6ddf7d7bb785c8f6b0ad6203faf62208d66000f8e6593c9a47350f7078efe8d | 1223eee9db03c35b5a175e4e3adf4e9c3eb0375b2b18228c35572339c6e23270 | 2287 | 4baf74d3b475a187cce01962866ed62109f7a9c6695140cad9706117343f09fb | 0081451eab06de7da565576baaef447521443ddb7a9378a5f89fc4de95c0d8a7 | 5d9b53c82670e82e0fcb0d73ebaf543fc2b4ce9087fc1ca7b744ba79d9aa9024 |
| H | 2 | d6ddf7d7…efe8d | 1223eee9…e23270 | 2287 | 4baf74d3…3f09fb | 0081451e…c0d8a7 | 5d9b53c8…9aa9024 |
| C | 1 | d6ddf7d7…efe8d | 1223eee9…e23270 | 2287 | ea9c3df5e956a128c47526fd76b90d16c617cf04c1369a02b29597890cea179c | 0081451e…c0d8a7 | 5d9b53c8…9aa9024 |
| C | 2 | d6ddf7d7…efe8d | 1223eee9…e23270 | 2287 | ea9c3df5…a179c | 0081451e…c0d8a7 | 5d9b53c8…9aa9024 |

断言结果（脚本末尾自动核对，全部 MATCH）：

- 热树重复：H1.bin == H2.bin，H1.pe == H2.pe
- 冷树重复：C1.bin == C2.bin，C1.pe == C2.pe
- 冷树 vs 热树：C1.bin == H1.bin，C1.pe == H1.pe（无构建历史依赖）

### 层稳定性说明

- **.ce 层**（`extapp/bin/*.ce` + `node/node.ce`）：四次聚合哈希一致 → CE 应用包构建确定。
- **.so 层**（`extapp/bin/*.so`）：四次聚合哈希一致 → 共享库确定。
- **.o 层**：H1==H2、C1==C2；H 与 C 的全量 `build/*.o` 聚合不同，是因为热树残留了两个**未参与链接的孤儿 .o**（`display.o`、`reg.o`，不在 `KERNEL_OBJS` 清单内，冷树 `rm -rf build` 后消失）。参与链接的对象集合与最终 PE/bin 一一对应；最终 PE/bin 在冷热树间哈希一致，即链接输入确定。
- **PE / bin 层**：四次完全一致；PE `TimeDateStamp=0`（见下）。

## 2. 修复前现场快照（2026-12-05 08:47 构建的旧树）

数据源：`snapshot-pre-layer.txt`。

| 产物 | sha256 / 数值 |
|---|---|
| build/kernel.bin | 78c2e98dec13d193b0117924e6949afaccffbf5e0f467de37fb7ea38e4394165 |
| build/kernel.pe | b38f013afb0cafce8d90325ae468879f275e398d2a9562318e01c055fbb13ef2 |
| src/symtab.inc | 6bac92af4e917a14a33f9efdf42ca946d5ad62f431905b4e607a06ad67ba0fdc |
| 内嵌符号表条目数 | 2288（`g_symtab_n`） |
| 旧 PE 内 T/t 符号数 | 2310（`nm build/kernel.pe`） |

**漂移判据**：嵌进内核的表（2288 条）来自上一代 PE，与当前 PE 的 2310 个 T/t 符号对不上 —— 即符号表自引用滞后一代。修复后表条目 2287（nm 去重/弱符号/重名剥离后的既有口径，与旧版 2288 同量级），且表内地址抽样 200 条与当前 PE `nm` 一致（仅 2 条为重名剥离冲突，属 `gen_symtab.py` 既有行为）。

## 3. PE 时间戳

- 修复前：`kernel.pe` 头 `TimeDateStamp = 1796431641`（2026-12-05 00:47:21 UTC，构建墙钟）。
- 修复后：`TimeDateStamp = 0`（链接行加 `--no-insert-timestamp`）。
- 注：`objcopy -O binary` 只导出加载段，PE 头不进 `kernel.bin`；时间戳固定是为了让 **PE 中间产物**本身也可复现，不改变运行期行为。
