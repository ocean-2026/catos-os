# 合并预演报告（dry-run，2026-12-13 03:1x）

## 0. 预演环境
- 独立工作树：`/home/user/work/cc-merge-rehearsal`
- 分支：`rehearsal/merge-1213`（**本地，未 push，未 merge 进 main**；工作树保留供 06:00 复用）
- 基底：`61f54107`（`main` 顶端，`catos-cc-boot` 主线；非 `p58/1212`）
- 隔离：纯宿主 shim，不起 QEMU、不依赖 ISO；`tests/ce_native32` 符号链接到主树绝对路径。
- 复核对象主干：`p58/1212` 顶端 `8518982`（code 130,057 / 余 1,015 / image 219,390 / md5 `ba8b369179c94ce428e57b414707faf9`）。

## 1. 关键发现：原 9 刀清单漏 3 个前置代码提交
`61f54107` 与 p58 顶端的 merge-base 就是 `61f54107`，cc.c 全部改动由 12 个代码提交线性叠出。原清单只列了后 9 刀，**漏了 3 个前置代码刀**；直接在 main 上挑后 9 刀，第 2 刀即在源码层冲突（依赖前置提交里才有的代码）。

| 漏列前置刀 | 内容 | 被谁依赖 |
|---|---|---|
| `d149ff9` | p47：fptr 声明符登记形参数 `nparams` | 后续 fptr/签名路径 |
| `0337b9b` | variadic A(034)：接受 `...` 形参不登记槽（parse_func 里的 `...` 块） | `9886673` R4 的 `peek_op` 改写就落在这个块上 |
| `9eacd96` | H9：复合赋值三处 switch 抽 `e_compound` 助手 | `8a4f9c0` B-2 复合赋值路径复用该助手 |

### 1.1 严格按原 9 刀挑：停在第 2 刀（源码冲突）
- 刀1 `56ffbfd`：仅 `tests/cc_conformance/results.md`（生成产物）冲突，取 main 侧后干净。
- **刀2 `9886673`：`kernel_v25/extapp/cc.c` 源码冲突**（`parse_func` 参数表循环）。
  - 冲突片段（cc.c ~2607）：
    ```
    <<<<<<< HEAD
    =======
                if (at_op(OP_DOT) && peek_op(1, OP_DOT) &&
                    peek_op(2, OP_DOT)) {
                    g_ti += 3;                       /* `...` varargs: no slot registered */
                    break;
                }
    >>>>>>> 9886673
    ```
  - 根因：这段 `...` 变参块是 `0337b9b` 引入的，`9886673` 只把块内 `peek(...)` 改成 `peek_op(...)`；main 上根本没有这个块，改写无落点。**属依赖缺失**，不是 R4 本身冲突。
  - 建议：先补 `0337b9b`（及 `d149ff9`、`9eacd96`），再按序挑 R4；不要在 main 上手工补这个变参块。

## 2. 补全 12 刀后的逐条状态（旧→新，rehearsal 实测）

| 序 | commit | 类型 | 落地状态 | 冲突文件 | 处置 |
|---:|---|---|---|---|---|
| 1 | `d149ff9` | 代码 cc.c | ✓ 干净 | 无 | — |
| 2 | `0337b9b` | 代码 cc.c | ✓ 干净 | 无 | — |
| 3 | `9eacd96` | 代码 cc.c | ✓ 干净 | 预算/缺口清单 md + `results.md`（文档/产物） | 取 main 侧；cc.c 无冲突 |
| 4 | `56ffbfd` | 代码 cc.c | ✓ 干净 | `results.md`（产物） | 取 main 侧 |
| 5 | `9886673` | 代码 cc.c | ✓ 干净 | 无（前置补齐后） | — |
| 6 | `b9f33ae` | 代码 cc.c | ✓ 干净 | `results.md`（产物） | 取 main 侧 |
| 7 | `34c7d85` | 代码 cc.c | ✓ 干净 | `results.md`（产物） | 取 main 侧 |
| 8 | `bb9f991` | 代码 cc.c | ✓ 干净 | `results.md`（产物）+ 新增 d25/d26 探针 | 取 main 侧 |
| 9 | `93eb740` | 代码 cc.c | ✓ 干净 | `results.md`（产物） | 取 main 侧 |
| 10 | `8a4f9c0` | 代码 cc.c | ✓ 干净 | `全局待办总表.md`（文档） | 取 main 侧 |
| 11 | `926cb48` | 代码 cc.c | ✓ 干净 | `全局待办总表.md`（文档） | 取 main 侧 |
| 12 | `8518982` | 代码 cc.c | ✓ 干净 | `全局待办总表.md` + 预算缺口 md（文档） | 取 main 侧 |

- **源码层冲突：0 处**（前置补齐后，12 刀 cc.c 全部自动合并）。
- 其余冲突全在：`results.md`（conformance 生成产物，合并后由 `run.py` 重生成）、待办总表/预算/缺口清单 markdown（文档，main 与分支文案分叉）。均取 main 侧，不影响编译器产物。
- 探针新文件（d15–d26、d27–d51、d52–d68）随对应提交落地，无冲突。

## 3. 合并后底数对账（与 `8518982` 逐一比对）

| 项 | 目标（8518982） | rehearsal 实测 | 一致 |
|---|---:|---:|:---:|
| code | 130,057 B | **130,057 B** | ✓ |
| data | 89,309 B | **89,309 B** | ✓ |
| image | 219,390 B | **219,390 B** | ✓ |
| 池余量 | 1,015 B | **1,015 B**（131,072 − 130,057） | ✓ |
| CC2 md5 | `ba8b369179c94ce428e57b414707faf9` | **`ba8b369179c94ce428e57b414707faf9`** | ✓ |
| cc.c 文本 | — | 与主树 `p58/1212` 顶端 **逐字节相同**（`diff` 无输出） | ✓ |

> 对账结论：**一致**。12 刀按序落地后，编译器产物与 `8518982` 完全对齐；原 9 刀清单若漏 3 前置刀，无法得到这个底数。

## 4. 门禁实测（rehearsal 工作树）
- **宿主固定点**：`sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out .fp-rehearsal`
  - 退出码 **0**；`--host --judge` 复判 rc **0**，verdict **PASS**（CC2==CC3，size/md5/sha256/逐字节全一致）。
  - 注意：**裸跑 `--judge` 不带 `--host` 会落到真实模式并去找 `kernel_v25/catos.iso`**（rc=1，报"镜像不存在"）；宿主复判必须带 `--host`。
- **conformance**：`python3 tests/cc_conformance/run.py` → **80 例 / 78 PASS / 2 FAIL**（035、036），双跑口径一致。
- **repro**：`CC2=.fp-rehearsal/CC2.CE sh tests/cc_bootstrap_repro/repro.sh` → **RESULT = GREEN（P1–P9）**；P3 复现 md5 `ba8b3691…`。
- 红线 / p32：cc.c 与主干逐字节相同，沿用主干钉住值 **029=139 / 030=0 / 070=5**、pa=3 / pb=7（未在本工作树单跑，随 cc.c 同构）。
- guest 固定点：**NOT RUN**（无 ISO、不起 QEMU）。

## 5. 建议执行顺序（已回写 merge-manifest）
合并到 main 时按 12 刀线性顺序，前置 3 刀在前：
`d149ff9 → 0337b9b → 9eacd96 → 56ffbfd → 9886673 → b9f33ae → 34c7d85 → bb9f991 → 93eb740 → 8a4f9c0 → 926cb48 → 8518982`。
文档/产物冲突（results.md、待办/预算 md）合并后重跑 conformance 与门禁即可，不必逐行人工合。

## 6. 留痕
- 工作树保留：`/home/user/work/cc-merge-rehearsal`（分支 `rehearsal/merge-1213`），未 push、未合 main。
- 固定点产物：`.fp-rehearsal/`（CC2.CE / CC3.CE / host-fixedpoint.txt）。

## 7. 13 刀追平（2026-12-13 04:2x，补 T-05 d59）

### 7.1 动作与命令
- 基底：`61f54107`（main 顶端）；前 12 刀已在 §2 落地（工作树内重挑 hash `c8c6a15…734d05d`）。
- 补挑代码末刀 `91f7f63`（T-05 / d59）：
  ```
  git cherry-pick 91f7f63
  # 冲突：tests/cc_conformance/results.md（产物文档）→ 取 ours（main 侧）
  git checkout --ours tests/cc_conformance/results.md
  git add tests/cc_conformance/results.md
  GIT_EDITOR=true git cherry-pick --continue
  ```
- 落地新 hash：`e061b86`（rehearsal 内，非主干）；`cc.c` 与主树 p58 末刀 `91f7f63` **逐字节相同**（`diff` 无输出）。
- 冲突仅 `results.md`（生成产物）；源码 `cc.c` 自动合并，无一处手工合。

### 7.2 13 刀顺序（旧→新，追平后完整清单）
`d149ff9 → 0337b9b → 9eacd96 → 56ffbfd → 9886673 → b9f33ae → 34c7d85 → bb9f991 → 93eb740 → 8a4f9c0 → 926cb48 → 8518982 → 91f7f63`。

### 7.3 门禁实测（rehearsal 工作树）
- **宿主固定点**：`sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out .fp-rehearsal13` → **退出码 0，PASS**。
- **conformance**：`python3 tests/cc_conformance/run.py` → **80 例 / 78 PASS / 2 FAIL**（035、036）。
- **repro**：`CC2=.fp-rehearsal13/CC2.CE sh tests/cc_bootstrap_repro/repro.sh` → **GREEN（P1–P9）**，P3 自举复现 `a88492d5…`。
- 红线：cc.c 与主干 `91f7f63` 逐字节相同，沿用主干钉住值 **029=139 / 030=0 / 070=5**、pa=3 / pb=7（未在本工作树单跑）。
- guest 固定点：**NOT RUN**（无 ISO、不起 QEMU）。

### 7.4 底数对账（追平后 vs 目标 `91f7f63`）

| 项 | 目标（91f7f63） | rehearsal 实测 | 一致 |
|---|---:|---:|:---:|
| code | 130,180 B | **130,180 B** | ✓ |
| data | 89,309 B | **89,309 B** | ✓ |
| image | 219,513 B | **219,513 B** | ✓ |
| 池余量 | 892 B | **892 B**（131,072 − 130,180） | ✓ |
| CC2 md5 | `a88492d55324adc08574ee36367ff81b` | **`a88492d55324adc08574ee36367ff81b`** | ✓ |
| sha256 | `3d031154c7e9a72706962e37f16b2d9874f3b5c2f746916775f043545561b3cf` | **同左** | ✓ |
| cc.c 文本 | — | 与主树 `91f7f63` 逐字节相同 | ✓ |

> 对账结论：**一致，13 刀清单完整**。T-04 / d44 未落地（窄补丁自举撞池回退，见交接件 §3/§4），不在本清单内。

