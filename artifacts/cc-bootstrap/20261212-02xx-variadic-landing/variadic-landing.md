# variadic 034–036 落地就绪包（R19，2026-12-12 03:xx 更新）

> 口径：刀3 variadic 曾按用户拍板 **C 延后**；本轮在一次性 scratch worktree 内把全量包减重并验证，**主干工作树至今未改任何一行 variadic 代码**；scratch 用完即弃，产物只进本证据目录。

## 1. 基线

- 基线 commit `ce76d0f`（代码 HEAD `f721138`）。
- 基线实测（真实池 OB_MAX=131072）：**code 129,922 / 131,072（余 1,150 B）**；tokens 30,034 / 32,500（余 2,466）；源码 149,106 / 172,032；data 89,316；conformance **75/5**；固定点 `c7ed5324…`/219,262 B；repro P1–P9 GREEN。
- 测量法：scratch 副本临时抬 `OB_MAX 131072→262144` 只读 code 体积；落地补丁**不含** OB_MAX 改动，仓库常量全程 131072。

## 2. 变体实测（对基线 129,922）

| 变体 | 改动 | code B | Δcode | data B | 源码 B | tokens | 真实池能否落 | conformance |
|---|---|---:|---:|---:|---:|---:|---|---|
| 基线 | — | 129,922 | — | 89,316 | 149,106 | 30,034 | 余 1,150 B | 75/5 |
| **A** 仅省略号形参 | 只 `parse_func` 吞 `...` | 130,236 | **+314** | 89,316 | 149,389 | 30,085 | **能落，余 836 B** | **76/4**（仅 034 翻绿） |
| **全量 slim** A+B+C | 省略号 + `va_list` 类型 + 内置占位（减重版） | **130,865** | **+943** | 89,332 | 150,082 | 30,186 | **能落，余 207 B** | **78/2**（仅 016/017） |
| 全量 overpool（归档） | 原始参考实现，含独立 `skip_paren` 函数 + 三次全串比较 + 深度计数 | 131,181 | +1,259 | 89,366 | 150,490 | 30,263 | **不可落：超池 109 B** | 78/2（抬池 scratch） |

- token 不绑：slim +152，余 2,314；先触顶的仍是 code 池。
- 减重明细、逐版 Δcode 与组件账单见 `../20261212-03xx-variadic-slim/slim-audit.md`。

## 3. 补丁清单

| 文件 | 用途 | 状态 |
|---|---|---|
| `variadic-full-slim.patch` | **推荐落地**的全量包（034–036），减重后真实池可落 | 已 `git apply --check` 通过基线 |
| `variadic-034-only.patch` | **兜底包**：只吞省略号形参（034） | 已 `git apply --check` 通过基线 |
| `variadic-full-overpool.patch` | 原始全量参考实现，**超池 109 B，仅留档勿落** | 已归档，不覆盖 |

### 3.1 `variadic-full-slim.patch` 改动点（4 处，不新增函数）

1. **内置占位分支**（`gen_postfix`，`lfind` 之前）：表达式主名是 `va_` 前缀且后跟 `(` → 吞实参表（token 平扫到右括号）、`e_mov_eax(0)` 占位返回；不生成真实栈取参。无独立助手函数，循环内联。
2. **`is_type_kw`**：入列 `va_list`。
3. **`parse_type`**：`accept_kw("va_list")` → `*sz=4; *is_ptr=1;` 不透明指针占位。
4. **`parse_func` 省略号**：参数循环内三连 `OP_DOT`，`g_ti += 3` 跳过、不登记槽位、`break`。

> 与 overpool 版差异：去掉 `skip_paren` 新函数（内联）、三次 `name_eqn` 改 `va_` 前缀字符比较、括号扫描去掉深度计数、省略号/peek 去掉冗余 `kind` 判断。锚点复核：内置分支仅入 `gen_postfix` 一处，第二处 `lfind`（`gen_assign_expr`）未被改写。

### 3.2 `variadic-034-only.patch` 改动点

- 仅 §3.1 第 4 条（省略号）；不动 `is_type_kw`、`parse_type`、内置分支。

## 4. 预期落地值（scratch 实测，真实池）

### 全量 slim 包（推荐，真实池验证）

- 落完 code **130,865 / 131,072，余 207 B**；tokens 30,186；源码 150,082；data 89,332。
- conformance **78 PASS / 2 FAIL**（仅 016/017）；两遍剥离时间戳逐字节一致；对基线仅 034/035/036 FAIL→PASS，**无 PASS 回退**。
- 宿主固定点 CC2==CC3：**220,221 B**，md5 `ec2129a749f434784ae20ac2033de36a`，sha256 `9cd45182f9c5729c95436d41b15fc2ea6635c16962a01aa5ec9f7e0dba7a6c49`。
- repro **P1–P9 GREEN**（P9 局部槽 fptr 返回 3，P3 自举复现 `ec2129a7…`，无回退）。
- 证据：`../20261212-03xx-variadic-slim/logs/slim-conformance-run{1,2}.md`、`fp/host-fixedpoint.txt`、`repro/slim.log`。

### A 兜底包（只落 034）

- 落完 code **130,236 / 131,072，余 836 B**；tokens 30,085；源码 149,389；data 89,316。
- conformance **76 PASS / 4 FAIL**（016/017/035/036）；两遍逐字节一致；仅 034 翻绿。
- 宿主固定点 CC2==CC3：**219,576 B**，md5 `b1a25a80afc78fcff89607a5aec867d0`，sha256 `1fcd822dc0255ed84cd1a86db6e933066034815caf2d3beda439fbf259fc02fd`。
- repro **P1–P9 GREEN**。证据：`logs/A-conformance-run{1,2}.md`、`fixedpoint/A/host-fixedpoint.txt`、`repro/A.log`。

## 5. 落地与回滚步骤

前置：确认无自起 qemu-system；主干 `git status` 干净（除预存未跟踪 `sha256-prebuilt.txt`）。

### 5.1 推荐：全量 slim

```sh
cd /home/user/work/catos-cc-boot
git apply artifacts/cc-bootstrap/20261212-02xx-variadic-landing/variadic-full-slim.patch
```

预期：code 130,865（余 207 B）；78/2；固定点 220,221 B `ec2129a7…`；repro GREEN。

### 5.2 兜底：A 只落 034

```sh
cd /home/user/work/catos-cc-boot
git apply artifacts/cc-bootstrap/20261212-02xx-variadic-landing/variadic-034-only.patch
```

预期：code 130,236（余 836 B）；76/4；固定点 219,576 B `b1a25a80…`；repro GREEN。

### 5.3 一条式验收链（落地后一遍跑完，直接打印 conformance 数 / 固定点 md5 / code 余量 / repro）

```sh
cd /home/user/work/catos-cc-boot
set -e
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host
/tmp/cc_host kernel_v25/extapp/cc.c /tmp/self.ce 2>&1 | tee /tmp/self.log
CODE=$(awk '/^  code/{gsub(" B","",$2); print $2}' /tmp/self.log)
echo "CODE_USED=${CODE}  FREE_CODE=$((131072-CODE)) B"
python3 tests/cc_conformance/run.py >/dev/null 2>&1 && cp tests/cc_conformance/results.md /tmp/cf1.md
python3 tests/cc_conformance/run.py >/dev/null 2>&1 && cp tests/cc_conformance/results.md /tmp/cf2.md
awk 'NR>3' /tmp/cf1.md | cmp - <(awk 'NR>3' /tmp/cf2.md) && echo "conformance byte-identical"
grep -oE "实际 PASS: \*\*[0-9]+\*\*；实际 FAIL: \*\*[0-9]+\*\*" /tmp/cf2.md
sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out /tmp/fp_landing
grep -E "CC2:|verdict" /tmp/fp_landing/host-fixedpoint.txt
CC2=/tmp/fp_landing/host/bin/CC2.CE sh tests/cc_bootstrap_repro/repro.sh | tee /tmp/repro.log | grep -E "RESULT|P3"
```

- 全量 slim 预期：`CODE_USED=130865 FREE_CODE=207 B`；`78 PASS / 2 FAIL`；`size=220221 md5=ec2129a749f434784ae20ac2033de36a`、`verdict: PASS`；`RESULT = GREEN`。
- A 兜底预期：`CODE_USED=130236 FREE_CODE=836 B`；`76 PASS / 4 FAIL`；`size=219576 md5=b1a25a80afc78fcff89607a5aec867d0`；`RESULT = GREEN`。

### 5.4 回滚（任一门红）

```sh
git checkout -- kernel_v25/extapp/cc.c
```

补丁未 commit 前只此一条还原；已 commit 则 `git revert <commit>`。纪律：代码/文档/证据分开 commit；不 push；不碰 `catos-merge`；不起 qemu-system；测量抬池改动不进 commit。

## 6. int64（016/017）S1 实测口径（同一 code B 口径）

- 草案：`artifacts/cc-bootstrap/20261211-1240-diag/int64-fix-draft.md` §6。
- **本轮只做了解析段最小原型**：`parse_type` 二次 `long` → `sz=8`，去掉 `long long` 拒绝。实测 code **129,977（Δ +55 B）**；data 89,279；源码 149,123；tokens 30,046。
- **2026-12-12 深夜补测（替换 +55 下界）**：完整 S1 分层原型在 scratch 实测 **code 下界 +661 B**（解析 +55 / 8 B load/store + edx 助手 +454 / 宽度通道 + binop 拒绝 +152）；补完对齐/全局存根/有符号截断后外推 **约 +700 ~ +850 B**。旧 1.5–2.5 KiB 粗估废弃。详见 `../20261212-03xx-s1-bitfield-gate/int64-s1-measure.md` 与判据稿 §6.1。
- 落地门槛：code 余量 **≥ 约 850 B** 才动 S1；开 S1 前须先定 variadic 包去向。token 非瓶颈。S2（64 位算术 / 传参返回 `edx:eax` / guest 回读）估 510–760 B，须固定点 + 14 门绿后另起。

## 7. NOT RUN（本窗无 QEMU）

guest/QEMU 运行时值、va_arg 真实栈取参、64 位运算、内核重链、`check_link_layout.py --strict`、全量 14 门、客人态双段固定点、allocprobe guest 堆区间复测；浮点真值、位域掩码未实现。本包零变化/占位结论基于静态分析 + 宿主门禁，guest 复核留门禁窗口。
