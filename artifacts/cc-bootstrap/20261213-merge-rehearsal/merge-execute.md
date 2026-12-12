# 06:00 合并执行单（feat/integrate-1212 ← p58/1212 代码刀）

> 两种人都能照跑：自己人（有仓库权限）与用户本人。**纯宿主、不起 QEMU、不 push。**
> 代码基线：p58/1212 代码末刀 `91f7f63`；本单只搬 **13 个代码/探针刀**，不含交接文档 commit（`474ec99`、`87ed6a3` 等）。

## 0. 禁止事项（先读）
- **不许 `git push`**；合并只在本地分支完成，推送归用户拍板。
- **不许改 version 号 / ISO 命名**；不许碰本地 `D:\CatOs`。
- **不许起 QEMU / guest 固定点**；本单门禁全是宿主 shim 与 `ce_native32`。
- 撞 131,072 code 池或任一门禁不绿：**整刀回退**，不留半截，停下来报差。

## 1. 确认起始 HEAD（不等于预期就停）
```
git checkout feat/integrate-1212
git rev-parse HEAD
```
- 预期起始 HEAD：**`8b4a3d34bf721d570659f3fd7178765c1461f50e`**（`8b4a3d3` docs(todo) 12-13 清零轮）。
- 若 `git rev-parse HEAD` 不是上面这串：**停下**，先核对分支是否切错、有没有未提交改动；不要在错误基底上 cherry-pick。
- 工作区必须干净：`git status --short` 除忽略文件外应为空；有改动先 stash 或提交，别带着脏树挑。

## 2. 按序 cherry-pick（13 刀，旧→新，逐条一行）
顺序硬约束：`0337b9b` 必须在 `9886673` 前；`9eacd96` 必须在 `8a4f9c0` 前；`b9f33ae`(S1) 在 `93eb740`(p32) 前；B-2/B-3/d62/d59 在 p32 之后。**不要跳序、不要并行。**

```
git cherry-pick d149ff9
git cherry-pick 0337b9b
git cherry-pick 9eacd96
git cherry-pick 56ffbfd
git cherry-pick 9886673
git cherry-pick b9f33ae
git cherry-pick 34c7d85
git cherry-pick bb9f991
git cherry-pick 93eb740
git cherry-pick 8a4f9c0
git cherry-pick 926cb48
git cherry-pick 8518982
git cherry-pick 91f7f63
```

> 探针/文档类 commit（`9d11479`、`ed2ef18` 等）只加差分探针与登记文档，不影响编译器 image；若需补探针可在代码刀之后单独挑，**不阻塞本单底数对账**。

## 3. 冲突处理（两条规则，写死，不用现场想）

cherry-pick 进行中，`ours` = 当前 integrate（main 侧），`theirs` = 被挑进来的 cc 侧提交。

| 文件类别 | 取哪边 | 命令 |
|---|---|---|
| **产物 / 文档**：`tests/cc_conformance/results.md`、`全局待办总表.md`、预算/缺口清单 `*.md` | **main 侧（ours）** | `git checkout --ours <file> && git add <file>` |
| **源码 / 探针**：`kernel_v25/extapp/cc.c`、`tests/cc_diff_probes/*.c` | **cc 侧（theirs）** | `git checkout --theirs <file> && git add <file>` |

兜底（checkout 取边仍乱时，直接从被挑提交覆盖单文件）：
```
git show <sha>:kernel_v25/extapp/cc.c > kernel_v25/extapp/cc.c
git add kernel_v25/extapp/cc.c
```
- 解完一条：`git status` 确认无未合并条目（`UU`/`AA`），再 `GIT_EDITOR=true git cherry-pick --continue`。
- 要回退当前这一刀：`git cherry-pick --abort`，回到挑之前状态。
- **cc.c 不允许手工合**；预演结论是 12+1 刀源码层冲突 0，若 cc.c 真报冲突，先停下查漏提交，不要手改。

## 4. 落完必跑三条门禁（缺一不可）

### 4.1 宿主自举固定点
```
sh tools/verify_bootstrap.sh --host --out <artifacts/cc-bootstrap/<YYYYMMDD>-fp>
sh tools/verify_bootstrap.sh --host --judge --out <同上目录>
```
- 期望：退出码 **rc=0**；CC2==CC3，md5 **`a88492d55324adc08574ee36367ff81b`**，sha256 `3d031154c7e9a72706962e37f16b2d9874f3b5c2f746916775f043545561b3cf`，size 219,513。
- 坑：`--judge` 必须带 `--host`；裸跑会误落真实模式去找 `kernel_v25/catos.iso`（rc=1）。

### 4.2 conformance 双跑
```
python3 tests/cc_conformance/run.py
python3 tests/cc_conformance/run.py
```
- 期望：**80 例 / 78 PASS / 2 FAIL**（仅 035-va-start、036-va-arg）；两遍判定一致（results.md 仅时间戳行不同属正常）。

### 4.3 repro + 红线
```
CC2=<绝对路径>/CC2.CE sh tests/cc_bootstrap_repro/repro.sh
```
- 期望：**P1–P9 GREEN**，P3 自举复现 `a88492d5…`。
- 红线 runtime rc（`ce_native32` 跑 conformance 029/030/070）：**029=139 / 030=0 / 070=5**；p32 探针 pa=3 / pb=7，不许回归。

## 5. 对账表（期望底数，对不上按下面顺序排查）

| 项 | 期望值 |
|---|---:|
| code | **130,180 B** |
| data | 89,309 B |
| image | **219,513 B** |
| 池 | 131,072 B |
| 余量 | **892 B**（131,072 − 130,180） |
| CC2/CC3 md5 | **`a88492d55324adc08574ee36367ff81b`** |
| sha256 | `3d031154c7e9a72706962e37f16b2d9874f3b5c2f746916775f043545561b3cf` |
| conformance | 78/2 |
| 差分 | 63/68（仍红 d22/d49/d50/d51 L-1、d44 T-04） |

**不一致排查顺序：**
1. **查漏提交**：先数 cherry-pick 是否 13 刀齐全；`git log --oneline <基底>..HEAD` 逐一对 §2 清单，缺哪刀补挑（尤其 3 个前置刀 `d149ff9`/`0337b9b`/`9eacd96` 易漏）。
2. **冲突取边错**：code/md5 偏了就查 `cc.c` 是否错取了 ours（应 theirs）；文档是否错取了 theirs（应 ours）。
3. **产物文档污染**：`results.md` 等生成产物被带进源码比对；删掉重跑 `run.py` 再生，不要手改产物。

## 6. 收尾
- 三门禁全绿、对账一致后，分支留在本地；**是否合并/推送由用户拍板**，本单不执行 merge/push。
- 留痕：把门禁输出（fp 目录、results.md、repro 结果）按既有 `artifacts/cc-bootstrap/<日期>-*/` 目录归档。
