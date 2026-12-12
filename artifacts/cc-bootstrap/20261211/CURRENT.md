# 自举线 C89 合规 · 本轮现场（2026-12-11 00:07–00:1x，宿主层，未起 QEMU）

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`，起手 tip `3224d1c`（#58 指针步长缩放）
- 范围：待办总表 §18 的 B1 / B2 / B5 + #52 / #55 读码定性（B3/B4 本轮不动）
- 硬约束执行：未起 `qemu-system`；未跑 `verify_bootstrap.sh` / `run-fixedpoint.sh` 真跑模式；只 commit 未 push；未用 PAT；未同步 `D:\CatOs`。未跑的项一律记 NOT RUN，未写成通过。
- 主线门禁工作树 `/home/user/work/catos-merge` 未触碰。

## 1. B1 扩容（已在宿主树落常量，guest 真跑留窗口）

### 1.1 基线（本轮起手实测，未重复判断既有排除项）

| 容器 | 已用 | 旧上限 | 旧余量 |
|---|---|---|---|
| 源码 `SRC_MAX`（cc.c 体积） | 137,893 B | 139,264 B（136 KiB） | **1,371 B** |
| token `TOK_HEAP`（峰值） | 28,412 | 28,500 | **88 个** |

### 1.2 目标值与推导

| 项 | 旧值 | 新值 | 推导 |
|---|---|---|---|
| `SRC_MAX` | 139,264（136 KiB） | **172,032（168 KiB）** | 当前源 137,893 B + ≥32 KiB 增长余量；本轮改后 cc.c 138,018 B，余量 34,014 B（≈24.6%） |
| `TOK_MAX` / `TOK_HEAP` | 28,500 | **32,500** | 峰值 28,412 + 4,088（≈14.4%）token 余量；`TOK_MAX` 为编译期天花板，随 `TOK_HEAP` 同步抬 |
| `USER_HEAP_MAX` | `0x150000`（1.3125 MiB） | **`0x200000`（2 MiB）** | 九项工作集扩容后堆内放不下（见下表），必须随之上抬 |

九项工作集预算（i386 尺寸：`token_t` 24 B、`sym_t` 76 B、`stdef_t` 1,952 B；口径沿用 cc.c 枚举注释表）：

| 工作集 | 字节 |
|---|---:|
| `OB_MAX` | 131,072 |
| `SRC_MAX`（g_src） | 172,032 |
| `g_pp` scratch（`SRC_MAX`，第二份拷贝） | 172,032 |
| `TOK_HEAP` × 24 = 32,500 × 24 | 780,000 |
| `DATA_MAX` | 131,072 |
| `SYM_MAX` × 76 | 77,824 |
| `STRUCT_MAX` × 1,952 | 31,232 |
| `2×REL_MAX` × 4 | 12,288 |
| `2×CALLMAX` × 4 | 12,288 |
| **合计** | **1,519,840** |

- 堆可用 payload 按 cc.c 口径 = `USER_HEAP_MAX − 5,152`（堆头/初始偏移预留，`task.c:1277` 首分配扣 `sizeof(heap_hdr_t)`）= **2,092,000 B**；**slack 572,160 B**。
- 扩容堆账：ΔSRC_MAX = 32,768 B，源/pp 两份 = 65,536 B；ΔTOK = 4,000 × 24 = 96,000 B；合计 +161,536 B。旧 slack 仅 12,800 B，**不上抬 `USER_HEAP_MAX` 就放不下**（上一轮备忘把 SRC 只计一份，少算 32,768 B，本轮已按两份拷贝核正）。

### 1.3 arena 地板 / 栈 VMA 几何核对（关键常量 文件:行号）

| 常量 | 值 | 位置 |
|---|---|---|
| `USER_HEAP_BASE` | `0x2100000` | `kernel_v25/include/paging.h:92` |
| `USER_HEAP_MAX` | `0x200000u`（本轮改） | `kernel_v25/include/paging.h:104` |
| `USER_STACK_TOP` | `0x2350000` | `kernel_v25/include/paging.h:105` |
| `USER_STACK_SZ` | `0x20000u`（128 KiB） | `kernel_v25/include/paging.h:108` |
| `USER_ARENA_END` | `0x2400000` | `kernel_v25/include/paging.h:113` |
| PDE 8 用户窗口 | `0x2000000..0x2400000` | `kernel_v25/include/paging.h:30` |
| 堆 VMA 建立 | `vma_new(USER_HEAP_BASE, +USER_HEAP_MAX, ...)` | `kernel_v25/src/task.c:1263` |
| brk 上限 | 宏驱动 `USER_HEAP_BASE+USER_HEAP_MAX` | `kernel_v25/src/task.c:1277,1277,2328,2333` |

几何：

- 堆尾 = `0x2100000 + 0x200000 = 0x2300000`；栈底 = `0x2350000 − 0x20000 = 0x2330000`；**guard gap = `0x30000` = 192 KiB**，不相交。
- 栈顶 `0x2350000` 距 arena 地板 `0x2400000` 仍有 704 KiB；堆、栈都在 PDE 8 内，不进 PDE 9 扩展 arena。
- 天花板复核：`0x220000` 时堆尾 `0x2320000`，距栈底只剩 64 KiB，不可取；**2 MiB 是这条线的上限**。
- 不碰 `_bss_end`：堆在用户 VA `0x2100000` 起，与内核镜像低地址不同片；`check_link_layout --strict` 结论不因本常量变化（沿上一轮 B1 备忘结论）。

### 1.4 已落代码与宿主验证

改动文件（仅本轮两处 + 注释同步）：

- `kernel_v25/extapp/cc.c`
  - `:43` `SRC_MAX = 172032`；`:44` `TOK_MAX = 32500`；`:69` `TOK_HEAP = 32500`
  - `:231` `#define SRC_MAX (168 * 1024)`
  - 预算表注释 `:47–67`、工作集注释 `:179–184`、堆申请注释 `:3021–3029` 同步为九项 / 2 MiB 口径
- `kernel_v25/include/paging.h`
  - `:104` `USER_HEAP_MAX 0x150000u → 0x200000u`
  - 布局注释 `:93–103`、栈底注释 `:106–107` 同步新堆尾 `0x2300000` / 192 KiB gap

宿主验证（允许范围内）：

1. 宿主 shim 构建（沿 #58 轮命令）：
   ```
   gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include \
       tests/host_shim.c kernel_v25/extapp/cc.c \
       -Wl,--allow-multiple-definition -o /tmp/cc_b1_host
   ```
   **RC=0**，产物 90,176 B（改前基线 `/tmp/cc_baseline_host` 同为 90,176 B）。
2. 内核 TU 语法检查（`kernel_v25/build.sh` 的 CFLAGS，`-fsyntax-only`）：
   ```
   gcc -m32 -ffreestanding ... -std=c99 -Iinclude -DuECC_WORD_SIZE=4 \
       -fsyntax-only src/task.c
   ```
   **RC=0**；仅一条既有告警 `task.c:1464 perf_now 隐式声明`，与本改动无关。

NOT RUN（留 QEMU / 门禁窗口）：`kernel.pe` 重链 + `check_link_layout.py --strict`；全量 14 门；guest 内 2 MiB 堆 VMA 实际映射与栈 guard 命中；cc.ce 自举双段。

### 1.5 遗留注释债（本轮未动，避免带未验证 guest 改动）

- `kernel_v25/extapp/allocprobe.c:29-30`：`PROBE_HEAP_MAX 0x00080000u`（512 KiB）与"P0-3 常量"注释仍过期。探针当前只 alloc 64 B / 8 KiB，不会误判；下轮门禁前应同步到 `0x200000` 并复核。
- `kernel_v25/extapp/cc_self.c` 是旧镜像冻结副本，常量/注释未同步，不在本轮范围。

## 2. B2 固定点脚本口径复核（--dry-run，未起 QEMU）

### 2.1 `tools/verify_bootstrap.sh --dry-run`

命令：
```
sh tools/verify_bootstrap.sh --src kernel_v25/extapp/cc.c \
    --out artifacts/cc-bootstrap/stage --dry-run
```
**RC=0**。实际打印要点：

- `[stage 1] /bin/cc.ce /SRC/CC.C artifacts/cc-bootstrap/stage/cc2.ce`
- `[stage 2] artifacts/cc-bootstrap/stage/cc2.ce /SRC/CC.C artifacts/cc-bootstrap/stage/cc3.ce`
- `[compare] wc -c <cc2.ce> <cc3.ce> ; md5sum <cc2.ce> <cc3.ce>`

口径结论：**仍是只比 cc2 与 cc3**（大小 + md5），不引用历史产物 `HOSTCC2_REF.CE`；该名字只出现在头注释里，代码路径不使用。

### 2.2 `artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --dry-run`

命令：`sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --dry-run`
**RC=0**。实际打印要点：

- G3（`det`）：两次 `tests/cc_bootstrap_driver.py ... --out .../det{1,2}` → `fp_judge.py --a det1/cc2.ce --b det2/cc2.ce`（cc2 vs cc2，确定性）
- G5/G6（`fixed`）：一次 driver → `fp_judge.py --a fixed/cc2.ce --b fixed/cc3.ce`（cc2 vs cc3）
- 末尾：`-- 汇总: G3 rc=0 G5/G6 rc=0（非 0 即未达成）--`，脚本明示 dry-run 的 rc 不代表判据结论。

口径未变。已知小瑕疵（沿记，不影响判据）：verify dry-run 的 stage-2 提示用宿主相对路径 `artifacts/.../cc2.ce`，guest 内实际路径是 `/BIN/CC2.CE`，仅提示文本问题。

真跑模式本轮 NOT RUN（QEMU 单实例归主线门禁）。工具链版本 dry-run 记录：gcc 11.4.0 (Ubuntu 11.4.0-1ubuntu1~22.04.3)、Python 3.12.11、QEMU 6.2.0 (Debian 1:6.2+dfsg-2ubuntu6)，与 §18.0 基线一致。

## 3. B5 宿主 conformance 实跑

命令：`python3 tests/cc_conformance/run.py`（host_shim 链路，不起 QEMU / .ce / ISO）

结果：**cases=80，PASS=56，FAIL=24**（`tests/cc_conformance/results.md`，运行时间 2026-12-11 00:07:07）。
对比上一轮记录 **80 / 56 / 24**：**总数与 PASS/FAIL 均持平，无回归、无翻转**（results.md 由脚本整表重写，本轮仅时间戳行差异；逐例级 diff 未单独留档）。

### 3.1 24 例 FAIL 归类（按 `results.md` 实际判定列）

| 类别 | 数量 | 用例 | 首要诊断 |
|---|---:|---|---|
| int64 | 2 | 016 `long-long`、017 `unsigned-long-long` | `long long (64-bit) not supported yet` |
| union | 4 | 020、021、022、023 | `unsupported type or qualifier union` / `typedef type expected` |
| bitfield | 4 | 024、025、026、027 | `expected ; in struct [token: punct :]` / `undefined struct` |
| func-pointer | 3 | 029、031、032 | `expected ;` / `typedef name expected` / `function pointer: expected )` |
| variadic | 3 | 034、035、036 | `unsupported parameter type [token: punct .]` |
| init-list | 2 | 040、041 | `brace init on scalar` / `bad local array initialiser` |
| multi-array | 2 | 047、048 | `expected ) [token: punct []` / `expected ;` |
| headers | 4 | 057 `include-float`、058 `include-iso646`、060 `include-stdalign`、065 `include-stdnoreturn` | `unsupported ... float` / `expected ;` / `undeclared name` / `unsupported ... noreturn` |

头文件侧现状：059 limits、061 stdarg、062 stdbool、063 stddef、064 stdint 五例 PASS；仍缺 float/iso646/stdalign/stdnoreturn 对应类型与宏。判定口径仍是编译级（退出 0 + 非空镜像），运行时值与内存布局不在本轮校验范围。

## 4. #52 / #55 读码定性

### 4.1 #52（cc2→cc3 字节级固定点）—— 待验证，guest 链 NOT RUN

- **宿主侧证据（上一轮 #58 后，仅 host_shim 链路，不等于 guest 链）**：cc2 = 209,651 B / md5 `1d69c0967facb77a707497b70f70a5d5`；CC3 同 size / 同 md5，`cmp` 字节级一致；CC3 编 `pt.c` 得 22（镜像可用，不是"一致但死"）。
- **guest 链现状**：G5 仍红、G6 因缺 cc3 记 **NOT RUN**（不是 FAIL）。本轮未跑任何 QEMU 双段编译。
- 代码依据：比对只认 cc2 vs cc3 —— `tools/verify_bootstrap.sh` 大小/md5 段；`run-fixedpoint.sh` `run_fixed()`；`fp_judge.py` F1 存在性 / F2 头合法性 / F3 完整镜像 / F4 sha256 相等 / F5 差异定位。
- **关闭 #52 所缺证据（§18.21 四条，本轮均未取得）**：
  1. CC2 对 67 B 源输出 `pp_len>0`（复现 `python3 tests/cc2_probe_small.py`，guest 内）；
  2. `--mode det` 两次 cc2 sha256 相等（G3）；
  3. `--mode fixed` 出 CC3 且 `fp_judge` PASS（G5+G6）；
  4. 把两侧 size/md5/sha 与 ISO payload sha 回写 §18。工具链基线 gcc 11.4.0 / Python 3.12.11 / QEMU 6.2.0，任一变更需重测 G3。

### 4.2 #54 修完后暴露的第三层现象（未定位，登记待 guest 探针）

- 现象：CC2 自编 cc.c 停在第 31 行附近，报 `SRC_MAX [token: id 'typedef']`，疑似 **enum 体解析提前收尾**，`}` 之后的 `typedef` 被错位当成枚举体后续。
- 候选代码位置（宿主读码，未复现）：
  - `parse_enum()` `kernel_v25/extapp/cc.c:2579–2599`：`{ ... }` 体消费、`OP_COMMA` 续行、`OP_RB` 接受；
  - 顶层分发 `cc.c:2621` `at_kw("enum") → parse_enum()`；
  - `parse_type()` 对枚举常量名回退为类型的路径 `cc.c:1998–2026`。
- 为什么宿主层定不了性：该现象只出现在 **CC2 生成码**里；宿主 gcc 编 cc.c 正常，host_shim 链路复现不到。**缺证据**：guest 内 CC2 对最小用例 `enum { A = 1, B = 2 }; typedef int u32;` 的逐 token `g_ti` 消费打点，才能判定是 enum 体没收 `}`、还是顶层分发回退到了普通声明解析。

### 4.3 #55（CC2 顶层声明/类型解析整体失效）—— 根因 = #56，修法已在树，待门禁验证

- 现象（问题清单 §三十二）：`int f(void){return 1;}`、`int x;`、`typedef unsigned int u32;` 一律第 1 行 `expected ;`；打点 `parse_type` 返回成功但 `g_ti` 不消费 token。
- 根因（已定位，不再重开）：同一函数原型与定义各登记一个 `SY_FUNC`，原型 `addr` 是 `ob_at()` 占位垃圾值；`gfind()` 首次命中即返回，先原型后定义的调用全跳到错误函数。
- 修法已在当前树核实：`cc.c:2718–2719` 定义分支 `gfind(nm->sp, nm->len)` 复用原型符号并回填真 `addr`，不命中才 `sym_new`；对应提交 `c842602`，已核实是 HEAD 祖先。
- 宿主侧既往证据：7 例回归 6/7 从第 1 行语法错翻转为 `no ce_main`（剩余为既有语言面缺口，非 #55）。
- **关闭 #55 所缺证据**：guest 内 CC2 编 cc.c 越过顶层声明段；7 例在 guest 的表现留档；构建 + `check_link_layout --strict` + 全量 14 门通过。

## 5. 需要主线 QEMU / 门禁窗口验证的清单

1. 新堆 2 MiB：`build.sh iso` → `python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict` → 全量 14 门（含 pixel / vprobe 类，堆 VMA 上抬后复核）。
2. `run-fixedpoint.sh --mode all`（或 `verify_bootstrap.sh` 真跑）：G3 两次 cc2 sha256 相等；G5 产出 cc3；G6 `fp_judge` PASS。
3. `tests/cc2_probe_small.py`：确认 CC2 对小源 `pp_len>0`（#52 条件①）。
4. 第三层 enum/typedef 探针：guest 最小用例逐 token 打点，定位 `parse_enum` 体收尾缺陷（#54 之后新暴露）。
5. `allocprobe.c` 上界 `PROBE_HEAP_MAX` 同步到 `0x200000` 后，随探针复测堆窗口地址区间。

## 6. 本轮未关闭项一览

| 项 | 状态 | 卡点 |
|---|---|---|
| B1 常量扩容 | 代码已落，宿主构建/语法 RC=0 | 未过 kernel 重链 / strict / 14 门 / guest 映射 |
| B2 脚本口径 | 复核通过，dry-run RC=0 | 真跑比对 NOT RUN（缺 QEMU 窗口） |
| B5 套件 | 80/56/24，与上轮持平 | 24 例 FAIL 全是 B3 语言面缺口（见 §3.1） |
| #52 | 待验证 | §4.1 四条证据全缺；guest 链 NOT RUN |
| #55 | 待验证 | #56 修法在树，待 guest + 门禁证据 |
| 第三层 enum/typedef | 未定位 | 需 guest 探针打点（§4.2） |
| allocprobe 上界 | 注释债 | 待下轮同步常量 |
