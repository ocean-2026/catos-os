# int64 S1 待命落地包（`long long` / `unsigned long long` 存储与截断通道）

> **状态：待命，未落地主干。** 在 detached scratch worktree 内跑通全套门禁后封存 `int64-s1-landing.patch`，**只进 artifacts，不进主干 commit**。
>
> **S1 边界（NOT RUN）**：本包只打通**声明、8 B 槽分配、低字初始化存储、向 `int` 的截断转换**。**未实现**：高 32 位写入、`edx:eax` 64 位算术、8 B binop / 一元运算、8 B 槽间赋值的高字搬运。涉及 long long 的算术在本包内属未支持路径，不在 conformance 编译级判据内；后续 S2 再做 64 位 codegen。

## 1. 基线（R4 落地后）

- 仓库：`/home/user/work/cc-p58`，分支 `p58/1212`
- 基线 commit：`9886673`（R4 `peek_op` 落地后 HEAD）
- 基线实测：code **129,344** B / 池 131,072 / 余 **1,728** B；data 89,346 B；image **218,714** B；固定点 md5 `4a739803f9cede1da1daabbfe2fd09ef`；conformance **76 PASS / 4 FAIL**（016/017/035/036）；repro P1–P9 GREEN。

## 2. 改动点（`kernel_v25/extapp/cc.c`，均在 `parse_type`）

| # | 位置（基线行号） | 改动 |
|---|---|---|
| A | `cc.c:2003–2006` | 识别第二个 `long`：`accept_kw("long")` 后再 `accept_kw("long")` 命中置 `seen_long = 2`，否则 `seen_long = 1`；删除原 `err_set("long long ... not supported")` 早退。 |
| B | `cc.c:2056` | 尺寸映射：`seen_long == 2` → `*sz = 8`（`long long` / `unsigned long long`）；`seen_long == 1` 仍为 4 B（ILP32 `long`）。 |

下游复用既有通道，未改 codegen：
- 槽分配：`local_new` 对 `sz > 4` 已按 `sz` 计帧（8 B），本地 `off = -g_frame`，不重叠相邻 4 B 槽。
- 初始化存储：标量初值走 `e_st_eax_ptr` 存**低字**（高字未写，S1 不承诺）。
- 截断转换：`(int)ll` 经 `gen_load` 低字加载到 eax（`sz != 1` → `e_mov_eax_ebp(off)`），即取低 32 位。
- `unsigned` 标志经既有 `*uns` 通道登记，本包不做无符号高位扩展。

### 已知三条坑的处置

- **8 B 槽对齐**：帧按 4 B 步进，8 B 槽占两个连续 4 B 字；未做 8 B 对齐收紧（i386 下非必需）。
- **`edx:eax`**：本包不发射任何 `edx:eax` 配对；64 位值不跨寄存器。
- **8 B binop**：S1 未接入 binop；不得把 8 B 操作数静默喂给现有 32 位 `e_compound`/`gen_binary`。若后续 S2 触及，须走明确 8 B 分支或显式 `err_set` 拒绝，不留静默错值。

## 3. 实测增量（scratch 树，复现一致）

| 指标 | 基线（R4） | S1 落改 | Δ |
|---|---|---|---|
| code | 129,344 | **129,399** | **+55 B** |
| image | 218,714 | **218,732** | **+18 B** |
| data | 89,346 | 89,309 | −37 B |
| 余（131,072 − code） | 1,728 | **1,673 B** | −55 |

远低于 900 B 上界；既有 FAIL 未增多（仍只 035/036）。

## 4. 预期落完四项值

| 项 | 预期值 |
|---|---|
| code | **129,399 B** |
| 余量 | **1,673 B**（池 131,072） |
| conformance | **78 PASS / 2 FAIL**（仅 035-va-start、036-va-arg） |
| 固定点 md5 | **`c0bed596770f355049a3f0498cdad479`**（image 218,732 B；sha256 `4f35eb2eb036e102a4c27fb72ba311804326eb0bb3adff0d6cb99116f54d8a85`） |

## 5. 验收命令（apply 后逐条跑）

```bash
# 0) 应用补丁（仅限批准落地后执行）
git apply artifacts/cc-bootstrap/20261212-h14-int64s1/int64-s1-landing.patch

# 1) 宿主固定点：CC2 == CC3 逐字节一致
sh tools/verify_bootstrap.sh --host --out /tmp/s1-land-fp
sh tools/verify_bootstrap.sh --judge --out /tmp/s1-land-fp

# 2) conformance 双跑，剥离时间戳逐字节一致；应为 78/2（仅 035/036）
python3 tests/cc_conformance/run.py
cp tests/cc_conformance/results.md /tmp/s1-r1.md
python3 tests/cc_conformance/run.py
diff /tmp/s1-r1.md tests/cc_conformance/results.md

# 3) repro P1–P9
CC2=/tmp/s1-land-fp/CC2.CE sh tests/cc_bootstrap_repro/repro.sh

# 4) 编译级 + 低字截断运行值：016 rc=1，017 rc=1
#    红线：029 rc=139（未初始化基线行为）；030 rc=0；070 rc=5
```

探针（已在 scratch 实跑）：

- 016：`long long x = 1; return (int)x;` → rc **1**
- 017：`unsigned long long x = 1; return (int)x;` → rc **1**

## 6. 回滚命令

```bash
git apply -R artifacts/cc-bootstrap/20261212-h14-int64s1/int64-s1-landing.patch
# 或
git checkout 9886673 -- kernel_v25/extapp/cc.c
```

回退后复现 R4 基线：code 129,344 / image 218,714 / md5 `4a739803…`。

## 7. scratch 内已验记录

- 固定点：CC2==CC3，image 218,732，md5 `c0bed596…`，PASS。
- conformance：双跑逐字节一致，**78/2**；016/017 由 FAIL 转 PASS（镜像各 74 B），035/036 仍 FAIL，无新增失败。
- repro：P1–P9 GREEN，P3 自举复现同一 md5。
- 红线运行值：029 rc=139、030 rc=0、070 rc=5，与基线一致。
- 探针运行值：016=1、017=1。
