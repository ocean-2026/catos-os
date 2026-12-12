# variadic 占位包 — **M1b 脚手架，禁止落地**

> **⚠️ 禁止落地（用户拍板 2026-12-13）**：本包只在 scratch 验证过编译级通过，**不得 apply 主干、不得写进 conformance 绿、不得列入合并清单当通过项**。conformance 口径保持 **78/2**，035/036 维持 FAIL。
>
> 否决理由（语义，不是池子）：`va_start`/`va_arg` 返回占位 0，会把"今天编译不过的程序"变成"编译过、跑出错值"——**静默错值比不支持更糟**。待 `va_list` 真实帧布局 + `va_arg` 按类型步进实现后，再一起报 80/0。
>
> 状态：证据留档；detached scratch 已弃用。补丁仅存本目录，**未 apply 主干**。
> 用途：035/036 编译级占位的历史测量记录（`va_start`/`va_arg`/`va_end` 吞实参表并返回 0，真实栈参数游走属 M1b，未做）。

## 1. 基线

- 基线 commit：**`4b309e4`**（B-1 修复 + R6 文档回填后 HEAD；代码基线同 `bb9f991`）。
- 基线底数（真实池 OB_MAX=131,072）：
  - code **129,097** / data 89,309 / image **218,430 B**；
  - 余 **1,975 B**；
  - 固定点 md5 `cae093813c801f668c8263e5e46c22dd`；
  - conformance **78/2**（仅 035-va-start、036-va-arg）；repro P1–P9 GREEN。

## 2. 实测（scratch `cc-p58-var`，真实池）

| 指标 | 基线 | 落地后 | Δ |
|---|---:|---:|---:|
| code | 129,097 | **129,846** | **+749 B** |
| image | 218,430 | **219,195** | **+765 B** |
| data | 89,309 | 89,325 | +16 B |
| 余量（131,072 − code） | 1,975 | **1,226 B** | −749 B |
| conformance | 78/2 | **80/0** | 035/036 翻绿 |

- **判定线**：Δcode 749 ≪ 1,500；落完余 **1,226 B ≥ 400**；conformance **真到 80/0**。三项均达标。
- 对照旧记录：旧 slim 包在 219,349 时代估 +943；当前基线经 R19 抽取/R4/R5 回收后，同实现实测 **+749 B**。

## 3. 补丁改动点（`kernel_v25/extapp/cc.c`，3 处，不新增函数）

补丁：`variadic-full-landing.patch`（`git apply --check` 已在基线通过，18 行新增）。

1. **内置占位分支**（`gen_postfix`，约 1526 行，`sym_lookup` 之前）：主名是 `va_` 前缀且后跟 `(` → 吞实参表（token 平扫到右括号）、`e_mov_eax(0)` 占位返回；不生成真实栈取参。`va_arg(ap, int)` 的第二个参数是类型名，一并跳过不当表达式解析。
2. **`is_type_kw`**（约 1955 行）：入列 `va_list`。
3. **`parse_type`**（约 2015 行）：`accept_kw("va_list")` → `*sz=4; *is_ptr=1;` 不透明指针占位。

> 省略号形参（`...`）处理已在 HEAD（`parse_func` 三连 `OP_DOT` 跳过、不登记槽位），本包不重复。

## 4. 门禁结果（scratch 全量跑过）

- **conformance 双跑**：**80 PASS / 0 FAIL**；两遍剥离时间戳后逐字节一致。
- **固定点**：CC2 == CC3（大小 / md5 / sha256 / 字节级全一致）；
  - image **219,195 B**；
  - md5 `67ed90dec3ac432707a6422a29f3dc88`；
  - sha256 `ba69a9f1224e8094091444134e5f7b43521ff22a9d102ff6327282aa87f5eb2a`。
- **repro**：P1–P9 **GREEN**（P3 自举复现 `67ed90de…`）。
- **红线运行值**：029=**139**（未初始化 fptr 段错误保持）、030=**0**、070=**5**，无回退。
- **差分套件**：26 探针 **25 一致**，仅剩 d22（L-1 struct fptr 成员声明符，方言限制），无新增不一致。

## 5. scratch 测量记录（⚠️ 禁止照此落地）

> 以下数字仅为 scratch 历史测量，**不是落地预期**。本包禁止 apply；不得把 80/0 记为通过项。

| 项 | scratch 测量 |
|---|---|
| code | **129,846**（池 131,072） |
| 余量 | **1,226 B** |
| conformance | **80/0**（80 PASS / 0 FAIL） |
| 固定点 md5 | `67ed90dec3ac432707a6422a29f3dc88`（image 219,195 B） |

## 6. 命令（⚠️ 当前禁止执行；仅留档备查）

```sh
cd /home/user/work/cc-p58
git apply artifacts/cc-bootstrap/20261212-h16-varfull/variadic-full-landing.patch

# 固定点
sh tools/verify_bootstrap.sh --host --out .fp-varfull
# 期望：CC2==CC3，image 219,195，md5 67ed90de…

# conformance 双跑逐字节一致
python3 tests/cc_conformance/run.py
cp tests/cc_conformance/results.md /tmp/var-r1.md
python3 tests/cc_conformance/run.py
# 期望：80/0；R1==R2

# 自举复现
CC2=$PWD/.fp-varfull/CC2.CE sh tests/cc_bootstrap_repro/repro.sh
# 期望：P1–P9 GREEN

# 差分不退化
sh tests/cc_diff_probes/diff.sh
# 期望：仅 d22 NO，其余 25 yes
```

## 7. 回滚命令

```sh
cd /home/user/work/cc-p58
git apply -R artifacts/cc-bootstrap/20261212-h16-varfull/variadic-full-landing.patch
# 或：git checkout -- kernel_v25/extapp/cc.c
```

回滚后底数回到 code 129,097 / image 218,430 / 余 1,975 / 78/2 / md5 `cae09381…`。

## 8. 已知限制（非本包范围）

- `va_arg` 运行时不取真实栈参，返回占位 0；真实 `va_list` 帧布局与 `va_arg` 类型宽读属 M1b，待后续。
- `...` 可变参函数实参压栈已能编译，但被调方按标准从帧内取参的通道未通。
- 本包不抬池、不 push、不起 QEMU；纯宿主 shim 验证。
