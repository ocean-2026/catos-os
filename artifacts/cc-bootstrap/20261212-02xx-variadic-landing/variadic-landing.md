# variadic 034–036 落地就绪包（R19，2026-12-12 02:xx）

> 口径：刀3 variadic 仍按用户拍板 **C 延后**，本包只在一次性 scratch worktree 内实现并验证，**主干工作树未改任何一行**；`/tmp`/scratch 用完即弃。本包产物只进本证据目录。

## 1. 基线

- 基线 commit `30dabcc`（代码 HEAD `f721138`，回收刀7 后）。
- 基线实测（真实池 OB_MAX=131072）：**code 129,922 / 131,072（余 1,150 B）**；tokens 30,034 / 32,500（余 2,466）；源码 149,106 / 172,032；data 89,316；conformance **75/5**；固定点 `c7ed5324…`/219,262 B；repro P1–P9 GREEN。
- 测量法：scratch 副本临时抬 `OB_MAX 131072→262144` 只读真实 code 体积；落地补丁**不含** OB_MAX 改动，仓库常量全程 131072。

## 2. 三个变体实测（抬池读数，对基线 129,922）

| 变体 | 改动 | code B | Δcode | data B | 源码 B | tokens | 真实池能否落 | conformance（抬池 scratch） |
|---|---|---:|---:|---:|---:|---:|---|---|
| 基线 | — | 129,922 | — | 89,316 | 149,106 | 30,034 | 余 1,150 B | 75/5 |
| **A** 仅省略号形参 | 只 `parse_func` 吞 `...` | 130,236 | **+314** | 89,316 | 149,389 | 30,085 | **能落，余 836 B** | **76/4**（仅 034 翻绿；035/036 仍 FAIL） |
| A+B 加 `va_list` 类型 | A + `is_type_kw`/`parse_type` 识别 | 130,351 | +429 | 89,332 | 149,187 | 30,059 | 能落，余 721 B | 无内置分支，035/036 仍 FAIL（中间态，不成包） |
| **全量** A+B+C | A+B + va_start/va_end/va_arg 内置占位 | **131,181** | **+1,259** | 89,366 | 150,490 | 30,263 | **不能落：超池 109 B** | **78/2**（034/035/036 翻绿，仅 016/017 FAIL） |

- token 全程不绑：全量 +229，余 2,466；先触顶的仍是 code 池。
- 全量 Δcode +1,259 B，超出当前 1,150 B 余量 **109 B**；真实池自编译报 `code buffer overflow`。**不抬池、不做容量变更**，故全量本轮不可落地。

## 3. 补丁清单

| 文件 | 用途 | 状态 |
|---|---|---|
| `variadic-034-only.patch` | **唯一可机械落地**的包：只吞省略号形参（034） | 已 `git apply --check` 通过基线 |
| `variadic-full-reference.patch` | 全量参考实现（034–036），**当前超池 109 B，禁止直接落地** | 已 `git apply --check` 通过；仅作下一刀参考 |

### 3.1 `variadic-034-only.patch` 改动点

- `kernel_v25/extapp/cc.c` `parse_func` 参数循环内（基线 cc.c:2573 附近）：`parse_type` 之前识别三个连续 `OP_DOT`，`g_ti += 3` 跳过、不登记形参槽位、`break` 出参数列表。
- 不新增函数、不动 `is_type_kw`、不动 `parse_type`。

### 3.2 `variadic-full-reference.patch` 改动点（5 处，基线行号）

1. **`skip_paren()` 助手**（cc.c:295 `iso_alias_op` 之后）：深度计数吞平衡 `( ... )`，供 va_arg 第二参类型名跳过。
2. **内置占位分支**（`gen_postfix`，cc.c:1513 附近，`lfind` 之前）：`va_start`/`va_end`/`va_arg` 命中且后跟 `(` → 吞平衡实参表、`e_mov_eax(0)` 占位返回；不生成真实栈取参。
3. **`is_type_kw`**（cc.c:1980 附近）：入列 `va_list`。
4. **`parse_type`**（cc.c:2040 附近）：`accept_kw("va_list")` → `*sz=4; *is_ptr=1;` 不透明指针占位。
5. **`parse_func` 省略号**（同 A 包）。

## 4. 预期落地值（scratch 实测）

### A 包（可落，真实池验证）

- 落完 code **130,236 / 131,072，余 836 B**；tokens 30,085；源码 149,389；data 89,316。
- conformance **76 PASS / 4 FAIL**（016/017/035/036）；两遍剥离时间戳逐字节一致；对基线仅 034 FAIL→PASS，**无 PASS 回退**。
- 宿主固定点 CC2==CC3：**219,576 B**，md5 `b1a25a80afc78fcff89607a5aec867d0`，sha256 `1fcd822dc0255ed84cd1a86db6e933066034815caf2d3beda439fbf259fc02fd`。
- repro **P1–P9 GREEN**（P9 fptr 局部槽间接调用返回 3，无回退）。
- 证据：`logs/A-conformance-run{1,2}.md`、`fixedpoint/A/host-fixedpoint.txt`、`repro/A.log`。

### 全量包（参考，超池不可落；抬池 scratch 验证）

- 落完 code **131,181 / 131,072（超 109 B）**；tokens 30,263；源码 150,490；data 89,366。
- conformance **78 PASS / 2 FAIL**（仅 016/017）；两遍逐字节一致；对基线仅 034/035/036 FAIL→PASS，无回退。
- 宿主固定点 CC2==CC3（抬池 scratch）：**220,571 B**，md5 `6ffffc57c40619187dc4b2b6ddba6ce7`，sha256 `5f37732cb8c74d7746dc639f56e3ed1ced6aba36edbfe887826dfe16f93d8843`。
- repro **P1–P9 GREEN**（P9 无回退）。
- 证据：`logs/full-conformance-run{1,2}.md`、`fixedpoint/full/host-fixedpoint.txt`、`repro/full.log`。
- 注：全量的 conformance/固定点/repro 均在**抬池 scratch** 跑出；真实池 code 溢出，未在真实池复核。

## 4.3 第二波回收后复核（2026-12-12 02:xx，基线未变）

- 第二波纯死代码复扫：code 回收 **0 B**（定义-only 函数/传递孤儿/未用宏/调试路径均已清尽；仅 3 个 BSS 标量孤儿，code 0 / data 12 B，未落地）。基线 code 仍 **129,922 / 131,072，余 1,150 B**。
- 两包在 detached scratch 用新基线重跑，数字与 §2 表一致、无漂移：
  - **A 包可落**：code 130,236（余 836），76/4，固定点 219,576 B `b1a25a80…`，repro GREEN。
  - **全量包仍不可落**：code 131,181，**超池 109 B**；抬池 scratch 78/2，固定点 220,571 B `6ffffc57…`，repro GREEN。
- 锚点复核：内置分支仅入 `gen_postfix` 一处；第二处 `lfind`（`gen_assign_expr`）未被改写。
- 审计明细见 `../20261212-02xx-code-reclaim2/code-reclaim-plan.md`。

## 5. 落地与回滚步骤（A 包）

前置：确认无自起 qemu-system；主干工作树 `git status` 干净（除预存未跟踪 `sha256-prebuilt.txt`）。

1. 应用补丁：
   ```sh
   cd /home/user/work/catos-cc-boot
   git apply artifacts/cc-bootstrap/20261212-02xx-variadic-landing/variadic-034-only.patch
   ```
2. 宿主构建：
   ```sh
   gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
       kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host
   /tmp/cc_host kernel_v25/extapp/cc.c /tmp/self.ce   # 期望 code 130,236 B，无 overflow
   ```
3. 门禁（任一项红即回退该刀）：
   - `python3 tests/cc_conformance/run.py` 连跑两遍，剥离第 3 行时间戳后 `cmp` 逐字节相同；期望 **76/4**，仅 034 翻绿。
   - `sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out <dir>`：CC2==CC3，期望 219,576 B / `b1a25a80…`。
   - `CC2=<CC2.CE> sh tests/cc_bootstrap_repro/repro.sh`：期望 **GREEN P1–P9**。
4. 回滚（任一红）：
   ```sh
   git checkout -- kernel_v25/extapp/cc.c
   ```
   补丁未 commit 前只此一条即可还原；若已 commit，`git revert <commit>`。
5. 纪律：代码/文档/证据分开 commit；不 push；不碰 `catos-merge`；不起 qemu-system；测量类抬池改动不进 commit。

### 5.1 一条式验收链（落地后一遍跑完，直接打印 conformance 数 / 固定点 md5 / code 余量 / repro）

```sh
cd /home/user/work/catos-cc-boot
set -e
# 构建宿主 cc 并自编译，读 code 余量
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host
/tmp/cc_host kernel_v25/extapp/cc.c /tmp/self.ce 2>&1 | tee /tmp/self.log
CODE=$(awk '/^  code/{gsub(" B","",$2); print $2}' /tmp/self.log)
echo "CODE_USED=${CODE}  FREE_CODE=$((131072-CODE)) B"
# conformance 两遍，剥离第 3 行时间戳逐字节比对
python3 tests/cc_conformance/run.py >/dev/null 2>&1 && cp tests/cc_conformance/results.md /tmp/cf1.md
python3 tests/cc_conformance/run.py >/dev/null 2>&1 && cp tests/cc_conformance/results.md /tmp/cf2.md
awk 'NR>3' /tmp/cf1.md | cmp - <(awk 'NR>3' /tmp/cf2.md) && echo "conformance byte-identical"
grep -oE "实际 PASS: \*\*[0-9]+\*\*；实际 FAIL: \*\*[0-9]+\*\*" /tmp/cf2.md
# 宿主固定点 CC2==CC3
sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out /tmp/fp_landing
grep -E "CC2:|verdict" /tmp/fp_landing/host-fixedpoint.txt
# repro P1–P9
CC2=/tmp/fp_landing/host/bin/CC2.CE sh tests/cc_bootstrap_repro/repro.sh | tee /tmp/repro.log | grep -E "RESULT|P3"
```

- **A 包预期**：`CODE_USED=130236 FREE_CODE=836 B`；conformance `76 PASS / 4 FAIL`；固定点 `size=219576 md5=b1a25a80afc78fcff89607a5aec867d0`、`verdict: PASS`；repro `RESULT = GREEN`。
- 任一门红：`git checkout -- kernel_v25/extapp/cc.c` 回退；已 commit 则 `git revert <commit>`。

### 5.2 全量包落地命令（**当前禁止执行**：超池 109 B）

```sh
git apply artifacts/cc-bootstrap/20261212-02xx-variadic-landing/variadic-full-reference.patch
```

- 解锁前提：纯死代码 / 等价改写在 scratch 实测回收 **≥109 B**（建议 ≥300 B 留回退余量），使真实池 code ≤131,072；回收须先过 §5.1 链条门。
- 解锁后预期：`CODE_USED=131181 FREE_CODE=-(109)→回收后余量`；conformance **78/2**（仅 016/017）；固定点 220,571 B `6ffffc57c40619187dc4b2b6ddba6ce7`；repro GREEN。
- 全量在真实池自编译当前必报 `code buffer overflow`；其 conformance/固定点/repro 均在**抬池 scratch** 跑出，未在真实池复核。回滚同 A：`git checkout -- kernel_v25/extapp/cc.c`。

## 6. int64（016/017）S1 余量折算（同一 code B 口径）

- 草案：`artifacts/cc-bootstrap/20261211-1240-diag/int64-fix-draft.md` §6；S1 约 180–260 行（`long long` 识别、8 B 槽与对齐、8 B load/store 路径、截断、`gen_binop` sz==8 显式拒绝）。
- **S1 code 增量尚未在 scratch 实测**（NOT MEASURED）。对照本轮实测密度：A 省略号 5 行 +314 B；全量 ~40 行 +1,259 B。粗估 S1 code 增量在 **1.5–2.5 KiB 量级（量级估计，非门禁数）**；当前 code 余量 1,150 B **不足以覆盖**。
- 落地门槛：先在临时 worktree 原型 S1 并读出真实 Δcode；code 余量 ≥ 实测 Δcode 才动，否则继续延后或先砍死代码。token 余量 2,466 非瓶颈。S2（64 位算术/传参返回 `edx:eax`/guest 回读）须固定点 + 14 门绿后另起。

## 7. NOT RUN（本窗无 QEMU）

guest/QEMU 运行时值、va_arg 真实栈取参、内核重链、`check_link_layout.py --strict`、全量 14 门、cc 客人态双段固定点、allocprobe guest 堆区间复测；浮点真值、int64 运算、位域掩码未实现。本包零变化/占位结论基于静态分析 + 宿主门禁，guest 复核留门禁窗口。
