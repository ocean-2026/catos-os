# 夜间收束交接件（2026-12-13，d62 / L-1 v2 判死后终版）

## 0. 当前底数与固定点（HEAD `91f7f63`，主干实测）
- **冻结基线：HEAD `91f7f63`，code 130,180 B / data 89,309 B / image 219,513 B / 池 131,072 / 余 892 B / CC2 md5 `a88492d55324adc08574ee36367ff81b`（sha256 `3d031154c7e9a72706962e37f16b2d9874f3b5c2f746916775f043545561b3cf`）。**源码 `kernel_v25/extapp/cc.c` md5 `26adc31580301a9f87faa36460052bf6`（3,471 行 / 151,335 B，与 main 一致）。**06:00 合并以此为基线。
- conformance **78 PASS / 2 FAIL**（仅 035-va-start、036-va-arg），双跑一致。
- repro **P1–P9 GREEN**（P3 自举复现 a88492d5…）。
- 红线：029=**139** / 030=**0** / 070=**5**（ce_native32 实跑 rc，钉住不回归）；p32 探针 pa=3 / pb=7；差分 **63/68**。
- 上一预演底数（HEAD `8518982`）：code 130,057 / 余 1,015 / md5 `ba8b369179c94ce428e57b414707faf9`；d59 刀落地后 +123 B 到上表。
- **合并预演已过**（工作树 `/home/user/work/cc-merge-rehearsal`，分支 `rehearsal/merge-1213`，未 push 未合 main）：12 刀按序落地后 cc.c 与 `8518982` 逐字节相同，固定点 `--host` rc=0 PASS；报告 `../20261213-merge-rehearsal/rehearsal-report.md`。

> 隔离：纯宿主 shim，不起 QEMU、不依赖 ISO、不 push；撞 131,072 立即回退记 NOT RUN。

## 1. 代码刀按序合并清单（旧→新，依赖约束；经 2026-12-13 合并预演校验，12 刀全量）

> 预演结论：原 9 刀清单漏 3 个前置代码刀；在 main `61f54107` 上直接挑后 9 刀，第 2 刀 `9886673` 即在 cc.c 源码层冲突（缺 `0337b9b` 的 `...` 块）。补全下表 12 刀后，源码层冲突 **0**，合并产物与 `8518982` 逐字节对齐。详见 `../20261213-merge-rehearsal/rehearsal-report.md`。

| 序 | commit | 内容 | Δcode | 依赖 |
|---:|---|---|---:|---|
| 1 | `d149ff9` | p47：fptr 声明符登记形参数 `nparams`（形参名可选，无名形参兼容） | 基线内 | 基线 |
| 2 | `0337b9b` | **variadic A(034)**：接受 `...` 形参不登记槽（parse_func `...` 块） | +314 | d149ff9 后 |
| 3 | `9eacd96` | **H9**：复合赋值三处 switch 抽 `e_compound` 助手 | −442 | 0337b9b 后 |
| 4 | `56ffbfd` | R2 回收：lfind→gfind 六处抽 `sym_lookup` 助手 | −426 | H9 后 |
| 5 | `9886673` | R4 回收：抽 `peek_op(n,op)` lookahead 助手 | −412 | R2 后 |
| 6 | `b9f33ae` | **S1**：`long long`/`unsigned long long` 8 B 槽 + 低字存储 + `(int)` 截断 | +55 | 依赖 R4 后基线 |
| 7 | `34c7d85` | R5 回收：5 处变量下标扫描转 `peek_op` | −320 | S1 后 |
| 8 | `bb9f991` | **B-1**：间接调用结果出口清 `g_ex_psz` | +18 | R5 后 |
| 9 | `93eb740` | **p32 v3**：fptr 槽常量下标间接调用 `fa[0](1,2)` | +669 | 依赖 S1 后 HEAD |
| 10 | `8a4f9c0` | **B-2**：指针复合 `+=`/`-=` 按 pointee 尺寸缩放索引（d37）；复用 H9 `e_compound` | +200 | 依赖 p32 后 HEAD |
| 11 | `926cb48` | **B-3**：`&*p` 成对抵消取址/解引用（d45） | +127 | B-2 后 |
| 12 | `8518982` | **d62**：`&*` 多层抵消只删最外相邻一对（d62） | −36 | B-3 后 |

> 顺序硬约束：**0337b9b 在 9886673 之前**（R4 改写落在其 `...` 块上）；**9eacd96 在 8a4f9c0 之前**（B-2 复合路径复用 `e_compound`）；**S1 在 R4 之后**；**p32 在 S1 之后**；**B-2 / B-3 / d62 在 p32 之后的 HEAD**。回收刀与修复刀勿跳序 cherry-pick。
> 预演中所有冲突均为非源码：`results.md`（conformance 生成产物，合并后 `run.py` 重生成）、待办/预算/缺口清单 markdown；取 main 侧即可，cc.c 无一处手工合。

## 1.2 全量提交四态表（`b05009f..HEAD`，旧→新）

四态口径：**C**=conformance 双跑逐字节；**F**=固定点 CC2==CC3；**R**=repro P1–P9；**线**=红线 029/030/070 rc。文档/证据类标「无代码改动」，门禁沿用上一代码 commit；NOT RUN 项显式标注，**不写绿**。

| commit | 类型 | C | F | R | 线 | 备注 |
|---|---|---|---|---|---|---|
| `d149ff9` | 代码 cc.c | 75/5（基线记录） | 未本轮复跑 | 未本轮复跑 | 139/0/5 | p47：fptr 声明符登记 nparams；历史提交，早晨合并后在 HEAD 复跑三门禁 |
| `d49271e` | 证据文档 | 无代码改动 | — | — | — | p47-a 排查 + 签名登记门禁记录 |
| `3965429` | 仓库 ignore | 无代码改动 | — | — | — | 覆盖 `.CE/host/*-fp*` 构建产物 |
| `a09d074` | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | H1 瘦版 p32 破保留线整刀回退；未留代码 |
| `1385b9e` | 证据文档 | 75/5 | PASS `7eed7ba4` | GREEN | 139/0/5 | H3 纯死代码摘净（落 0 B）；基线门禁复跑记录 |
| `cd0012e` | 笔记 | 无代码改动 | — | — | — | H3 块末要点/卡点索引 |
| `a13d349` | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | H1b 常量下标直调撞池回退；隔离数留档 |
| `59669ea` | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | H1c 隔离对照；整刀回退余量回 762 |
| `0337b9b` | 代码 cc.c | 76/4 | PASS `4af9d8b3` | GREEN | 139/0/5 | variadic A(034)：接受 `...` 形参不登记槽；034 翻绿，035/036 仍红 |
| `b2883f2` | 证据文档 | 无代码改动 | — | — | — | 034 落地门禁记录（76/4 / 余 448） |
| `44ebe61` | 工具脚本 | 无编译器代码改动 | — | — | — | `verify_bootstrap.sh --judge` 隐含 host；gitignore 跨层覆盖；自测 0/1/1/2 |
| `85a5181` | 证据 NOT RUN | 无代码改动 | **guest 固定点 NOT RUN** | — | — | 缺 `catos.iso`、无 QEMU；rc=3；G3/G5/G6 未取得新证据 |
| `196b806` | 文档 | 无代码改动 | — | — | — | H8 预算缺口 + 夜间收束态清单 |
| `9eacd96` | 代码 cc.c | 76/4 | PASS `4ead60a8` | GREEN | 139/0/5 | H9 回收：复合赋值三处 switch 抽 `e_compound` 助手，−442 B |
| `1577414` | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | H10 p32 常量下标 +872 B 余 18 双破回退 |
| `56ffbfd` | 代码 cc.c | 76/4 | PASS `d6b03614` | GREEN | 139/0/5 | R2 回收 `sym_lookup`，−426 B |
| `7895746` | 证据文档 | 无代码改动 | — | — | — | R2 收尾 + R4 候选登记 |
| `7a977db` | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | H12 p32 v2 既有路径扩展回退，+791 破线 |
| `5b951b7` | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | H13 p32 待命包封存（未 apply）；R4 候选 |
| `46640ca` | 证据文档 | 无代码改动 | — | — | — | 预算文档登记 R4 候选与 p32 预期值 |
| `9886673` | 代码 cc.c | 76/4 | PASS `4a739803` | GREEN | 139/0/5 | R4 回收 `peek_op`，−412 B |
| `818c8fb` | 证据文档 | 无代码改动 | — | — | — | R4 底数 + S1 待命包（未 apply）记录 |
| `b9f33ae` | 代码 cc.c | 78/2 | PASS `c0bed596` | GREEN | 139/0/5 | S1：long long 8 B 槽；64 位算术 NOT RUN（无 adc/sbb） |
| `9226612` | 证据文档 | 无代码改动 | — | — | — | S1 底数 + p32 v3 复测三代判定不可达 |
| `34c7d85` | 代码 cc.c | 78/2 | PASS `61b611e8` | GREEN | 139/0/5 | R5 回收 `peek_op` 五处，−320 B |
| `9d11479` | 探针/文档 | 无代码改动 | — | — | — | H16 24 差分探针；登记 B-1、L-1 限制 |
| `bb9f991` | 代码 cc.c | 78/2 | PASS `cae09381` | GREEN | 139/0/5 | B-1：间接调用结果清 `g_ex_psz`，+18 B；d16/d25/d26 转绿 |
| `7406385` | 文档 | 无代码改动 | — | — | — | B-1 关闭 + R6 回收 0 B 记录 |
| `4b309e4` | 文档 | 无代码改动 | — | — | — | H16 回复要点补记 |
| `ffba401` | 证据 NOT RUN | **80/0 仅编译级占位，不计绿** | NOT RUN | NOT RUN | — | variadic 全量待命包 +749 B；`va_arg` 返占位 0 静默错值，禁落地 |
| `c99c230` | 文档 | 无代码改动 | — | — | — | 副产物出口复位隐患 + variadic 包底数登记 |
| `93eb740` | 代码 cc.c | 78/2 | PASS `3a9f88ef` | GREEN | 139/0/5 | p32 v3 常量下标间接调用，+669 B；pa=3/pb=7；差分 25/26 |
| `370590e` | 文档 | 无代码改动 | — | — | — | p32 底数回填 + 副产物状态清单 + variadic 禁落标注 |
| `e207611` | 文档 NOT RUN | 无代码改动 | NOT RUN | — | — | S2 int64 结构估算 + L-1 估算；均未落地 |
| `bfb85bf` | 文档 NOT RUN | 无代码改动 | NOT RUN | — | — | S2-pre 实测判死（+463/+672）；未落地 |
| `7bf69b8` | 探针/文档 | 无代码改动 | — | — | — | 波2 探针 d27–d51；登记 B-2/B-3；L-1 NOT RUN 留档 |
| `8a4f9c0` | 代码 cc.c | 78/2 | PASS | GREEN | 139/0/5 | B-2 指针复合步进，+200 B；d37 转绿 |
| `926cb48` | 代码 cc.c | 78/2 | PASS | GREEN | 139/0/5 | B-3 `&*p` 抵消，+127 B；d45 转绿 |
| `ed2ef18` | 探针/文档 | 无代码改动 | — | — | — | 波3 探针 d52–d68；登记 d62/d59 |
| `8518982` | 代码 cc.c | 78/2 | PASS `ba8b3691…` | GREEN | 139/0/5 | d62 多层抵消，−36 B；d62 转绿 |
| `474ec99` | 文档/交接件 | 无代码改动 | — | — | — | 本交接件；波3 报告 d62 标已闭 |
| `91f7f63` | 代码 cc.c | 78/2 | PASS `a88492d5` | GREEN | 139/0/5 | **T-05 / d59**：双解引用赋值目标 `**pp op= v`；查找串跳过内层 `*`（不停在首个深度0标点），内层 `*` 照常解引用一层。Δcode **+123**（130,057→130,180），余 **892 B**（≥400、自举余 ≥300）；d59 转绿，差分 **63/68** |
| （无 commit） | 证据 NOT RUN | 无代码改动 | NOT RUN | NOT RUN | — | **T-04 / d44** `(*pp)[1]=8`：括号解引用左值接下标链。窄路径补丁实测自举 **code 撞池溢出 ≥131,072 B（余 <0）**，Δcode **≥+892**，破 615/400/300 三门槛，**整刀回退未留半截**；cc.c 仍为 `91f7f63`，d44 保持红 |
| （guest 实测） | 客人态 QEMU | 沿用宿主 78/2 | **PASS** `a88492d5` | — | — | **2026-12-13 `.24` guest 固定点成立**：`run-fixedpoint.sh --mode all` 独占 QEMU 一轮；G3 det1/det2 cc2 一致、G5/G6 cc2==cc3，双 judge rc=0，汇总 rc=0。ISO `catos-v2.83.24.iso` 12,691,456 B（md5 `eaac29b3…`，**sha256 `c04024653110c0f46a20919cdecb506345fe1dfb6f1bb78cc1e6a496d0cbd4dc`**，路径 `/home/user/work/wt-shell-1212b/artifacts/delivery/catos-v2.83.24.iso`）；产物 size **219,513** / md5 `a88492d55324adc08574ee36367ff81b` / sha256 `3d031154…b3cf`，与宿主冻结基线逐字节对齐。证据 `../20261213-guest-fixture/run24b/` |

> **⚠️ 交接提醒（不许只记在脑子里）**：harness 对齐修复 commit **`9bed1b79`**（`tests/cc_bootstrap_driver.py` 前置 `reach_text_shell` 向导退壳，非 `cc.c`）目前只在 `p58/1212` 分支，**必须随下一次集成交付进 integrate/main**。否则主线跑 guest 门禁还会重犯 `.24` wizard-first 下的 `guest shell prompt never appeared` / 产物 missing。

## 2. 合并后必跑口径（三条，缺一不可；早晨在合并 HEAD 上跑）
1. **宿主自举固定点**：`sh tools/verify_bootstrap.sh --host --out <dir>`，再 `--judge --out <dir>`；必须 **CC2==CC3**（大小 / md5 / sha256 / 字节级全一致）。
2. **conformance 双跑**：`python3 tests/cc_conformance/run.py`；必须 **78/2**，两遍逐字节一致，035/036 维持 FAIL。
3. **repro + 红线**：`CC2=<绝对路径 CC2.CE> sh tests/cc_bootstrap_repro/repro.sh`，**P1–P9 GREEN**；红线 029=139 / 030=0 / 070=5；p32 探针 pa=3 / pb=7。

> **guest 固定点已于 2026-12-13 `.24` 实测关闭**（独占 QEMU 一轮 `--mode all`，双 judge rc=0，产物 `a88492d5…`，见四态表末行与 `../20261213-guest-fixture/run24b/`）；早期缺 ISO/NOT RUN 阶段见 h7 报告。

## 3. 差分定性（终态 63/68）

| 探针 | 现象 | 定性 | 结论 / 登记 |
|---|---|---|---|
| `d22` struct fptr 成员调用 | cc 编译过，运行 rc=139 | **待修但本轮判死**：L-1 两版实测均破门槛（见 §4），**仍红**；根因：struct 局部 fptr 槽布局/成员链取址未跑通 | 不登记新 bug，随 L-1 判死留档 |
| `d49` fptr 成员调用（同义变体） | 同上 rc=139 | 同上，**仍红**，因为 L-1 未落地 | 随 d22 |
| `d50` fptr 成员二次赋值后调用 | 同上 rc=139 | 同上，**仍红**，因为 L-1 未落地 | 随 d22 |
| `d51` `->` 形式成员调用 | 同上 rc=139 | 同上，**仍红**，因为 L-1 未落地 | 随 d22 |
| `d44` `(*pp)[1]=8` | 修前 cc 报 `expected ; [`，gcc=42；补丁后编译/单探针 rc=42，但**自举撞池溢出** | **待修 bug（合法 C89，解析左值缺口）**：括号包裹的解引用指针左值未保留可继续下标链状态。本轮窄路径 Δcode ≥+892 破三门槛，**回退 NOT RUN**。登记 **T-2026-12-13-04** | 复现 `tests/cc_diff_probes/d44-double-star-idx.c` |
| `d59` `**pp -= 1` | 修前 cc 报 `expected ; -=`，gcc=42；**已修，rc=42** | **已关闭（T-2026-12-13-05，commit `91f7f63`）**：双解引用赋值目标识别 + 内层解引用一层；Δcode +123，余 892 | 探针 `tests/cc_diff_probes/d59-double-deref-minusasg.c` |

> d44/d59 是 C89 里也合法、只是实现没做，**不算方言限制**；d59 已闭，d44 仍在 §17 bug 表（2 天 SLA，截止 2026-12-15）。

## 4. 未做成清单（一句结论 + 证据路径）

| 项 | 结论 | 证据 |
|---|---|---|
| **L-1** struct 内嵌 fptr 成员 | **两版均判死，不再试第三版**。v1 Δcode **+1,324**、data +847、image +2,171、自举溢出 18 B、d22 rc=139；v2 复用 p32 路径重试 Δcode **+957**、data +50、image +1,007、池余 **58 B**（固定点挤进但三门槛全破），探针仍 rc=139。 | `artifacts/cc-bootstrap/20261213-l1/l1-not-run-report.md`、`l1-struct-fptr-member.patch`、`l1-retry-report.md`、`l1-retry-p32-reuse.patch` |
| **int64 S2** 真 64 位算术 | **线判死，本轮不做**；前置 +463 / 全量 +672，未写 adc/sbb；起手条件与缺口见预算文档 §6。 | `artifacts/cc-bootstrap/20261213-s2-l1-estimate/s2-pre-measurement.md`、`s2-int64-estimate.md`；预算文档 `docs/developer/93-设计规格/cc/自举编译器预算与缺口-2026-12-12.md` §6 |
| **variadic 全量**（va_start/va_arg） | **占位语义禁落地**：scratch +749 B、编译级 78/2→80/0，但 `va_arg` 返占位 0 静默错值；不计绿、不入合并清单。 | `artifacts/cc-bootstrap/20261212-h16-varfull/variadic-full-landing.md`、`.patch` |
| **d44** 括号解引用下标链 | **本轮回退 NOT RUN**：窄路径补丁单探针可过，但自举 code 撞池溢出（≥131,072、余 <0），Δcode ≥+892 破 615/400/300 三门槛；整刀回退，cc.c 无残留。留待独立窗口做 postfix 链复用重构。 | 探针 `tests/cc_diff_probes/d44-double-star-idx.c`；回退前 stage1 日志 `code buffer overflow` |
| **char\* 普通指针算术** | 既存独立缺口：char\* `p=p+1` 也失败（与 B-2 复合步进不同根），非本轮范围。 | B-2 待办 T-2026-12-13-01 备注 |
| **guest 固定点** | ✅ **已关闭·实测成立**（2026-12-13 `.24`）：独占 QEMU 一轮 `--mode all`，G3 + G5/G6 双 judge rc=0，产物 219,513 B / md5 `a88492d5…`；早期 NOT RUN 记录见 `artifacts/cc-bootstrap/20261212-h7-guest/h7-report.md`。 | 证据 `artifacts/cc-bootstrap/20261213-guest-fixture/run24b/` |

## 5. 已关闭项
- B-1 `bb9f991`；B-2 `8a4f9c0`；B-3 `926cb48`；d62 `8518982`；**T-05 / d59 `91f7f63`**；**guest 内双段自举 `.24` 实测成立**（2026-12-13，judge rc=0）。待办 §17 T-2026-12-13-01/02/03/05 已标 🟢；T-04（d44）仍开。
