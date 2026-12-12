# 夜间收束交接件（2026-12-13，d62 落地后）

## 0. 当前底数与固定点（HEAD `8518982`）
- code **130,057 B** / data **89,309 B** / image **219,390 B** / 池 **131,072** / 余 **1,015 B**。
- 宿主固定点 CC2==CC3：md5 **`ba8b369179c94ce428e57b414707faf9`**（sha256 见 `.fp-d62m/CC2.CE`）。
- conformance **78 PASS / 2 FAIL**（仅 035-va-start、036-va-arg）；repro **P1–P9 GREEN**；红线 029=139 / 030=0 / 070=5；p32 探针 pa=3 / pb=7；差分 **62/68** 一致。

## 1. 合并清单（旧→新，代码刀按序；文档/证据 commit 随附不占序）

### 1.1 必须按序合并的代码 commit
| 序 | commit | 内容 | Δcode | 依赖 |
|---:|---|---|---:|---|
| 1 | `56ffbfd` | R2 回收：lfind→gfind 六处抽 `sym_lookup` 助手 | −426 | 基线 |
| 2 | `9886673` | R4 回收：抽 `peek_op(n,op)` lookahead 助手 | −412 | R2 后 |
| 3 | `b9f33ae` | **S1**：`long long`/`unsigned long long` 8 B 槽 + 低字存储 + `(int)` 截断 | +55 | 依赖 R4 后基线 |
| 4 | `34c7d85` | R5 回收：5 处变量下标扫描转 `peek_op` | −320 | S1 后 |
| 5 | `bb9f991` | **B-1**：间接调用结果出口清 `g_ex_psz`（修 fptr 作 +/- 左值被指针缩放） | +18 | R5 后 |
| 6 | `93eb740` | **p32 v3**：fptr 槽常量下标间接调用 `fa[0](1,2)` | +669 | 依赖 S1 后 HEAD |
| 7 | `8a4f9c0` | **B-2**：指针复合 `+=`/`-=` 按 pointee 尺寸缩放索引（d37） | +200 | 依赖 p32 后 HEAD |
| 8 | `926cb48` | **B-3**：`&*p` 成对抵消取址/解引用（d45） | +127 | B-2 后 |
| 9 | `8518982` | **d62**：`&*` 多层抵消只删最外相邻一对，余数正常求值（d62） | −36 | B-3 后 |

> 顺序约束：**S1 必须在 R4 之后**；**p32 必须在 S1 之后**；**B-2 / B-3 / d62 必须在 p32 之后的 HEAD** 上。回收刀（R2/R4/R5）与修复刀互不冲突，但代码基线以本表序为准，勿跳序 cherry-pick。

### 1.2 随附文档/证据 commit（不影响代码语义，可一并合入）
`46640ca`、`818c8fb`、`9226612`、`9d11479`、`7406385`、`4b309e4`、`ffba401`、`c99c230`、`370590e`、`e207611`、`bfb85bf`、`7bf69b8`、`ed2ef18`。

## 2. 合并后必跑口径（三条，缺一不可）
1. **宿主自举固定点**：`sh tools/verify_bootstrap.sh --host --out <dir>`，再 `--judge --out <dir>`；必须 **CC2==CC3**（大小 / md5 / sha256 / 字节级全一致）。
2. **conformance 双跑**：`python3 tests/cc_conformance/run.py`；必须 **78/2**，两遍逐字节一致，035/036 维持 FAIL。
3. **repro + 红线**：`CC2=<绝对路径 CC2.CE> sh tests/cc_bootstrap_repro/repro.sh`，**P1–P9 GREEN**；红线 029=139 / 030=0 / 070=5；p32 探针 pa=3 / pb=7。

> **guest 固定点 NOT RUN**：缺 ISO、不起 QEMU，等用户开口；本条不计入门禁通过项。

## 3. 未做成清单（一句结论 + 证据路径）

| 项 | 结论 | 证据 |
|---|---|---|
| **L-1** struct 内嵌 fptr 成员 | NOT RUN：scratch 自举 code 131,090（**Δcode +1,324 B**、image +2,171、破池余 −18），stage1 溢出无 CC2.CE；d22 运行 rc=139。三门槛全破，补丁留档禁落地。早先 250–450 B 估算偏乐观约 3 倍。 | `artifacts/cc-bootstrap/20261213-l1/l1-not-run-report.md`、`l1-struct-fptr-member.patch` |
| **int64 S2** 真 64 位算术 | **线判死**：前置一刀剥离版 **+463 B**、全量 **+672 B**（成对加载 +209），尚未写任何 `adc`/`sbb`/比较/扩展；eax/ecx 求值器压不到区间，不再投时间。 | `artifacts/cc-bootstrap/20261213-s2-l1-estimate/s2-pre-measurement.md`、`s2-int64-estimate.md` |
| **variadic 全量**（va_start/va_arg） | **占位语义禁落地**：scratch +749 B、编译级 78/2→80/0，但 `va_arg` 返占位 0 是静默错值；不计绿、不入合并清单。待真实 `va_list` 布局 + 按类型步进实现后再报。 | `artifacts/cc-bootstrap/20261212-h16-varfull/variadic-full-landing.md`、`.patch` |
| **d44** 解析方言 | `(*pp)[i]` 括号解引用后接下标，解析器拒 `[`（`expected ;`）；非状态残留 bug，属解析面扩展。 | `tests/cc_diff_probes/d44-double-star-idx.c`、`artifacts/cc-bootstrap/20261213-wave2/raw-table.txt` |
| **d59** 解析方言 | `**pp -=1` 双解引用复合赋值不识别（`expected ;` at `-=`）；单级 `(*p)-=1` 正常。 | `tests/cc_diff_probes/d59-double-deref-minusasg.c`、`wave3-report.md` |
| **char\* 普通指针算术** | 既存独立缺口：char\* `p=p+1` 也失败（与 B-2 指针复合步进不同根），非本轮修复范围。 | B-2 待办 T-2026-12-13-01 备注；对照探针 t_char_plain（scratch 留档） |

## 4. 已知关闭项
- B-1（fptr `+/-` 左值丢值）已闭 `bb9f991`。
- B-2（指针复合步进）已闭 `8a4f9c0`，T-2026-12-13-01。
- B-3（`&*p` 取址）已闭 `926cb48`，T-2026-12-13-02。
- d62（多层 `&**pp` 抵消）已闭 `8518982`，T-2026-12-13-03。
