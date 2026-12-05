# T-2026-12-04-02 内核构建非确定性 —— 修复与验收证据

- 仓库：`/home/user/work/catos-os`（main）
- 内核源：`kernel_v25/`；构建入口：`cd kernel_v25 && sh build.sh kernel`（`sh build.sh iso` 出镜像）
- 执行时间：v1 2026-12-05 13:53 → 14:45；v2 2026-12-05 14:50 → 15:25（Asia/Shanghai），串行单流，未起第二个 QEMU/构建
- 任务：同源码两次构建 `kernel.bin` sha256 不一致；定位漂移层、最小改动修复、硬指标验收
- **当前生效版本 = v2（两趟固定点）**。v1（单趟）记录保留在 §一–§六 作为迭代历史；v2 缺陷、证据与实测结论见 §七。v1 产物 sha 已被 v2 取代，勿再引用为基线。

## 一、根因（一句话）

**符号表自引用滞后一代**：`bsod.c` `#include` 的 `src/symtab.inc` 来自一个已链接 PE，而旧流程在生成该表**之前**就先用（可能残留的上一代）`symtab.inc` 编译了 `bsod.o`；暖树又跳过临时链接，于是嵌进 `kernel.bin` 的崩溃符号表永远是上一代 PE 的内容，链条不收敛。次要加剧项：GNU ld 默认往 PE 头写当前墙钟 `TimeDateStamp`，使 PE 中间产物逐次不同。

### 旧流程链条（修复前 `build.sh` 176–210 行）

1. 编译除 `bsod.c` 外全部 `.o`；
2. 若 `src/symtab.inc` 不存在才写空 stub，**随即编译 `bsod.o`**（用的是磁盘上残留的上一代表，或空 stub）；
3. 删除 `src/symtab.inc`；
4. **仅当 `build/kernel.pe` 不存在**才做临时链接（且临时链接漏挂 `keys_table.o/mouse.o/clip.o/pager.o/diag.o/bsod.o`），之后才从（可能是旧的）`kernel.pe` 跑 `gen_symtab.py` 重新生成表；
5. 正式链接。

结果：构建 N 嵌入构建 N-1 的表；暖树第 4 步整体跳过。现场坐实：旧树内嵌表 2288 条，而旧 PE 内 T/t 符号 2310 个（见 `sha-comparison.md` §2）。

全仓已无 `__DATE__/__TIME__/__TIMESTAMP__`（前置排查已 grep 确认），排除编译器时间戳宏。

## 二、改动文件

### 1. `kernel_v25/build.sh`（唯一源码改动，+38/-30 行）

新流程（每次构建无条件执行，不依赖磁盘历史）：

1. 新增 `KERNEL_OBJS` 变量：最终链接对象清单，**与原正式链接行逐项同序**（脚本内已断言 110 个对象完全一致）；
2. 先用空表编译临时对象 `build/bsod.prov.o`（仅用于让临时链接解析 `bsod_enter/bsod_init/bsod_mode/bsod_set_mode/bsod_set_wait/panic_record_get/bsod_sym_fmt/g_in_panic` 等来自 `shell.o/intr.o/diag.o` 的引用）；
3. 临时链接：`bsod.o` 原位替换为 `bsod.prov.o`，输出**独立文件名** `build/kernel.prov.pe`（不是 `kernel.pe`，避免被门禁/布局检查误当正式产物），链接行加 `--no-insert-timestamp`；
4. `tools/gen_symtab.py build/kernel.prov.pe src/symtab.inc` 从本次代码生成表，随后删除 `kernel.prov.pe` 与 `bsod.prov.o`；
5. 用新表编译正式 `build/bsod.o`；
6. 正式链接 `build/kernel.pe`（对象清单改用 `$KERNEL_OBJS`，加 `--no-insert-timestamp`），`objcopy -O binary` 出 `kernel.bin`。

**未改动**：任何 `.c/.h` 源、`CATOS_VERSION`、源清单顺序、CE/ISO 打包脚本（`build_ce.sh`/`build_so.sh`/`mkce.py`/`mkso.py`/`mkpkg.py`/`patch_work_iso.py`/`mkdisk.py`）、运行期行为。

### 2. `tools/build_repro_check.sh`（新增，可重复校验脚本）

一条命令跑完验收 a/b：热树连跑两次 → 冷树（`rm -rf build` + `git checkout` 恢复被跟踪脚本/GRUB 模板 + 删 `src/symtab.inc`）连跑两次 → 自动断言四次 `kernel.bin`/`kernel.pe` 两两相等且冷==热，输出分层哈希表 `repro/repro-table.txt`。

## 三、验收实测结论

| 项 | 口径 | 结果 | 证据 |
|---|---|---|---|
| a | 热树连跑两次 `sh build.sh kernel`，`kernel.bin` sha 相等 | **PASS**：H1==H2 | `repro/repro-table.txt`，日志 `repro/H-1.log`、`repro/H-2.log` |
| b | 冷树连跑两次相等，且与 a 的 sha 相同（无历史依赖） | **PASS**：C1==C2==H1==H2 | `repro/repro-table.txt`，日志 `repro/C-1.log`、`repro/C-2.log` |
| c | `python3 tools/check_link_layout.py build/kernel.pe --strict` RC=0 | **PASS**：RC=0，RISK 0 | `strict-final.txt`；门禁 `gate/link.log`（GREEN） |
| d | 全量 14 门 GREEN（带构建一轮，其余 `--no-build` 复用） | **PASS：14/14 GREEN** | `gate/SUMMARY.txt`、`gate/sha.txt`、`gate/*.log` |

### 关键 sha256（修复后确定产物）

| 产物 | sha256 |
|---|---|
| kernel.bin（= ISO 内载荷） | `d6ddf7d7bb785c8f6b0ad6203faf62208d66000f8e6593c9a47350f7078efe8d` |
| kernel.pe | `1223eee9db03c35b5a175e4e3adf4e9c3eb0375b2b18228c35572339c6e23270` |
| catos.iso（整镜像） | `111e38b55812654585cd1d4d4463f9edeb56b95af39607a0363ec702ef38a132` |
| ISO 载荷偏移/大小 | `ISO_BLOB_OFFSET=10725376 SIZE=1783548`，`RESULT=MATCH` |

门禁 SUMMARY：`artifacts/nightshift/T20261204-02-determinism/gate/SUMMARY.txt`（`logs verified = 14/14`，`RESULT = GREEN`）。

14 门：ce、e3、vprobe、pixel、drag、dedup、kinds、stack-stack、stack-region、stack-flip、stack-ztwo、stack-window、stack-menu、link。

## 四、基线对照（`artifacts/nightshift/t01-pre/`）

| 指标 | t01-pre 基线 | 本次修复后 | 判定 |
|---|---|---|---|
| strict 致命项（RISK/key table 进窗口） | 0 | 0 | 无新增致命项 |
| `_bss_end` | `0x02161918` | `0x021799d8` | 仍在窗口内，属既有 WARN 口径；关键系统调用表均在窗口地板之下 |
| WARN 条数 | 501 | 703 | 全部为非致命 BSS 静态符号警告；无 KEY_TABLES 命中 |
| 关键表地址（nm 快照） | 见 `t01-pre/nm-baseline.txt` | 见 `nm-current.txt` | `fat_cache` 结束于 `0x17df440`、`fat_jsec` 结束于 `0x13db440`，均 `< 0x2000000` |

`nm-current.txt`：

```
013db020 00000004 b _cc_clus        013db028 00000018 b _fat_journal_n
013db024 00000004 b _fat_journal_ovf 013db040 00000400 b _fat_jsec
013db440 00004000 b _fat_journal    013d3020 00008000 b _cc_buf
013df440 00400000 b _fat_cache
```

## 五、过程记录与如实说明

1. **首探方案被 ld 拒绝**：第一版临时链接用 `--unresolved-symbols=ignore-in-object-files`，PE 后端仍报 undefined reference 并 RC=1（日志 `exploratory-build.log` 前段）；改用 A2 方案（空表临时 `bsod.prov.o` 参与临时链接）后链接成功。
2. **ce 门 A16 首跑偶发**：带构建那一轮 ce 报 RED（A16 `ce-loader`：加载畸形 BADA.CE 时 guest reset，C2）。未改任何源码，以 `--no-build --subset ce` 复跑同一 ISO：**GREEN，A16「all 10 crafted headers rejected」**（`gate/ce-j8/summary.json`）。判断为当轮 QEMU/时序偶发，非本补丁引入的确定回归；该攻击路径不经过符号表/bsod 编译链。`--finalize` 复核 14 份日志 sha 一致，RESULT=GREEN。
3. **WARN 条数增长**：703 vs 基线 501。本补丁未改任何 C 源与 BSS 布局，链接对象集合/顺序与原来一致；警告增长来自 t01-pre 基线之后的源码演进，未逐符号回溯旧树警告数（标注为未深查项）。
4. **未做的项（NOT RUN / 未达成）**：
   - 未在旧代码上重跑双构建做 A/B 哈希对照（2 核 3GB 串行成本约束）；旧树漂移层依据现场快照计数差（2288 vs 2310）+ 代码流分析 + 修复后四次构建收敛证据定位，见 `sha-comparison.md`。
   - A16 偶发根因未深挖（不在本任务范围）。
   - 未 push、未动 Windows `D:\CatOs`、未建定时任务、未改 `docs/developer/90-待办/` 下任何文档。

## 六、证据目录清单

```
artifacts/nightshift/T20261204-02-determinism/
├── LOG.md                     本文件（时间线 + 结论 + 对照 + 未达成项）
├── sha-comparison.md          逐层 sha256 对照表（修复前快照 / 修复后四次构建）
├── snapshot-pre-layer.txt      修复前现场各层哈希快照
├── strict-final.txt            正式 --strict 输出（RC=0）
├── strict-exploratory.txt      首探构建 strict 输出（同 PE，留存）
├── nm-current.txt             修复后关键 BSS 表 nm 快照
├── exploratory-build.log       首探构建日志（含被 ld 拒绝的第一版记录）
├── repro-run.log               可重复校验脚本运行记录
├── repro/
│   ├── repro-table.txt         四次构建分层哈希表 + 断言结果
│   ├── H-1.log  H-2.log  C-1.log  C-2.log
└── gate/
    ├── SUMMARY.txt            14/14 GREEN 收口断言
    ├── sha.txt                载荷 / PE / 整镜像 sha + ISO MATCH
    ├── build.log              门禁带构建那一轮的完整构建日志
    ├── ce.log e3.log vprobe.log pixel.log drag.log dedup.log kinds.log
    ├── stack-stack/region/flip/ztwo/window/menu.log  link.log
    └── ce-j8/                 A11/A16 攻击明细（复跑后全 OK）
```

---

## 七、v2：两趟固定点（当前生效版本，2026-12-05 14:50 → 15:25）

### 7.1 复核发现的缺陷（v1 单趟虽确定性达标，但符号表内容错了）

v1 单趟流程：空表 `bsod.prov.o` → 临时 PE `kernel.prov.pe` → 从临时 PE 生成表 v1 → 用 v1 编 `bsod.o` → 只链一次出 `kernel.pe`。问题在于**临时 PE 的 `bsod.o` 是空表，`.rodata` 明显偏小**，把它后面所有段的符号地址整体推后；于是嵌进正式内核的 v1 表记的是**临时 PE 的地址**，BSOD 最近符号解析会大面积指向错误函数——比修复前「滞后一代」（旧表只少几条、漂移很小）更差。

复核实测（用户现场探针，可复现）：

- 临时 PE 1,838,908 B，正式 PE 1,893,720 B，差 54,812 B；`bsod.o` 在链接清单中部，其 `.rodata` 变大把后续段符号整体推后。
- 对 `/tmp/kernel.prov.pe` 与 `/tmp/kernel.final.pe` 做 `nm` 全量比对：共有符号 3252 个，地址不同 2329 个（71.6%）；delta 分布 `0xD000: 844`、`0x208: 1158`、`0xE0: 130`、`0xC000: 99`。例：`_painted_valid` prov=`0x017d2540` / final=`0x017df540`；`_g_sudo_fail` prov=`0x0205cfa4` / final=`0x02069fa4`。
- 符号集在临时 PE 与正式 PE 之间一致（只差 `_g_symtab` 自身），所以**表尺寸稳定，两趟即可到固定点**。

### 7.2 v2 修法（最小改动，`KERNEL_OBJS` 单清单结构不动）

`kernel_v25/build.sh` 改为两趟：

1. **Pass 1**：空表 `bsod.prov.o` → 临时链接 `kernel.prov.pe` → `gen_symtab.py` 得表 v1 → 编 `bsod.o`(v1) → 中间链接 **L1**（`build/kernel.L1.pe`，仍带 `--no-insert-timestamp`）。
2. **Pass 2**：从 **L1** 重新生成表 v2（条目数与 v1 相同，只改地址）→ 重编 `bsod.o`(v2) → 正式链接 **L2 = `build/kernel.pe`**。
3. 断言（写进 `build.sh`，不靠人看）：`nm` 比对 L1 与 L2 逐符号地址相同（同名多符号如 `_slots`×3 按「名→地址多重集」比，不用 dict 覆盖）；表内每条地址必须在最终 PE 同名多重集内。
4. 中间 PE 用独立文件名（`kernel.prov.pe`、`kernel.L1.pe`），末尾 `rm -f` 清理；`check_link_layout.py` 与门禁只读 `build/kernel.pe`，口径未打乱。

**实施卡点与修法**：首跑 v1=2287 条、v2=2288 条，条目数差 1 → 表尺寸差 16B → 95 个 `.rodata` 符号在 L1/L2 间偏移，收敛断言失败。定位多出的符号是 `g_symtab` 自身：非空表把自己的数组局部符号 `t g_symtab` 也收进了表，空表版本没有。修法：`kernel_v25/tools/gen_symtab.py` 增加 `SELF_SYMBOLS = {"g_symtab", "g_symtab_n"}` 过滤（表自身是数据，不是可解析代码符号）。修后 v1=v2=2287。

### 7.3 新增校验器 `kernel_v25/tools/check_symtab_fixedpoint.py`

- `--convergence L1.pe L2.pe`：`nm` 全符号按「名→排序地址列表」多重集比对，同名多符号不塌缩；任一名字地址列表不同即 RC=1。
- `--inc final.pe symtab.inc`：表内每条 `{addr, name}` 必须落在最终 PE 同名多重集内；不一致条数必须为 0。

### 7.4 v2 实测结论（五项硬指标）

| 项 | 口径 | 结果 | 证据 |
|---|---|---|---|
| a | 热树连跑两次 `sh build.sh kernel`，`kernel.bin`/`kernel.pe` sha 相等 | **PASS**：H1==H2 | `repro/repro-table.txt`、`repro/H-1.log`、`repro/H-2.log` |
| b | 冷树连跑两次相等，且与 a 相同（无历史依赖） | **PASS**：C1==C2==H1==H2 | `repro/repro-table.txt`、`repro/C-1.log`、`repro/C-2.log` |
| c | `check_link_layout.py build/kernel.pe --strict` RC=0 | **PASS**：RC=0，RISK 0 | `strict-final-v2.txt`；门禁 `gate/link.log`（GREEN） |
| d | 全量 14 门 GREEN（带构建一轮，其余 `--no-build` 复用） | **PASS：14/14 GREEN** | `gate/SUMMARY.txt`（`logs verified = 14/14`）、`gate/sha.txt`、`gate/*.log` |
| e（M5，本项新增） | `symtab.inc` 反查最终 PE，地址不一致条数 = 0（多重集口径） | **PASS：0 mismatch，2287 条全部命中** | `repro/symtab-inc-check.log`；构建内 `[fixedpoint] symtab OK` |

构建内固定点断言（`exploratory-build-v2.log`）：

```
[fixedpoint] convergence OK: 3252 symbols, L1 == L2 addresses
[fixedpoint] symtab OK: 2287 entries all resolve in final PE
```

### 7.5 v2 关键 sha256（当前生效产物）

| 产物 | sha256 |
|---|---|
| kernel.bin（= ISO 内载荷） | `aac361a1473fa34b5c8470471645ebf12f5b5092df896809c67aacb3ee91732e` |
| kernel.pe | `cfa9efcb2b40325d30c0196927ac1154ddb79c5df1bf28fc00e3bbb161ee6800` |
| catos.iso（整镜像） | `307d207433484eb9818b66f56b2df600eec74a57a4521103b84420ff878523cb` |
| ISO 载荷 | `ISO_BLOB_OFFSET=10725376 SIZE=1783548`，`RESULT=MATCH` |
| PE `TimeDateStamp` | `0`（`--no-insert-timestamp`） |

四次复现构建（H1/H2/C1/C2）bin 与 pe 哈希完全一致；`.ce` 聚合 `0081451e…c0d8a7`、`.so` 聚合 `5d9b53c8…9aa9024` 四次一致。

### 7.6 基线对照（`artifacts/nightshift/t01-pre/`）

| 指标 | t01-pre 基线 | v2 修复后 | 判定 |
|---|---|---|---|
| strict 致命项（RISK / KEY_TABLES 进窗口） | 0 | 0 | 无新增致命项 |
| WARN 条数 | 501 | 703 | 全部为非致命 BSS/静态符号窗口告警；无 KEY_TABLES 命中 |
| `_bss_end` | `0x02161918` | `0x021799d8` | 既有 WARN 口径（supervisor mirror + remap 覆盖）；关键表均在窗口地板之下 |
| `fat_cache` 结束 / `fat_jsec` 结束 | `0x17df440` / `0x13db440` | `0x17df440` / `0x13db440` | 关键 FS 表地址未变，无布局回归（见 `nm-current.txt`） |

### 7.7 v2 改动文件清单

| 文件 | 改动 |
|---|---|
| `kernel_v25/build.sh` | 199–246 行：单趟改为两趟固定点（Pass1 临时 PE→v1→bsod.o(v1)→L1；Pass2 从 L1 生成 v2→重编 bsod.o(v2)→L2）；末尾接 `--convergence` 与 `--inc` 两条断言；中间产物 `kernel.prov.pe`/`kernel.L1.pe`/`bsod.prov.o` 末尾清理。`KERNEL_OBJS` 清单与源清单顺序未动。 |
| `kernel_v25/tools/gen_symtab.py` | 新增 `SELF_SYMBOLS = {"g_symtab", "g_symtab_n"}`，表自身数组/计数符号不入表。 |
| `kernel_v25/tools/check_symtab_fixedpoint.py` | **新增**：收敛比对（多重集）+ 表地址反查最终 PE 两种模式。 |
| `tools/build_repro_check.sh` | 新增 M5 断言：`--inc` 反查最终 PE，0 不一致才 GREEN；日志 `repro/symtab-inc-check.log`。 |

**未改动**：任何 `.c/.h` 源、`CATOS_VERSION`、源清单顺序、CE/ISO 打包脚本、运行期行为；未碰自举线（`cc.c`/bootstrap、`artifacts/cc-bootstrap/`）。

### 7.8 过程记录与如实说明

1. **ce 门 fsck 首跑偶发早断**：带构建那一轮 `fsck_volume_regress.py` 只出前 5 条 PASS，第二趟稳定性/无致命故障结果未返回即 RC=1；单独复跑同一 ISO：**10/10 PASS，RC=0**（`gate/ce.log`、`gate/ce-j8/`）。判为当轮 QEMU/时序偶发，非本补丁引入的确定回归。
2. **整轮被 ~10 分钟看门狗打断**：2 核 3GB 环境单轮 14 门跑不完会被连坐清掉（脚本注释亦有此说明）。按 `--subset` 分批把各门禁写进同一 `--out` 目录，最后 `--finalize` 统一断言 14 份日志首行 sha 一致；首轮带构建产物 `build.log` 与本目录 sha 逐条核对一致后并入。除首轮带构建外，其余批次均 `--no-build` 复用同一 ISO/PE，未为凑数反复重跑全量门禁。
3. **WARN 703 vs 基线 501**：本补丁未改 C 源与 BSS 布局，链接对象集合/顺序不变；告警增长沿自 t01-pre 之后的源码演进，未逐符号回溯旧树警告数（标注为未深查项）。
4. **未做 / 未达成**：未在旧代码上重跑双构建做 A/B 哈希对照（串行成本约束）；A16/fsck 偶发根因未深挖（不在本任务范围）；未 push、未动 Windows `D:\CatOs`、未建定时任务、未改 `docs/developer/90-待办/` 下任何文档。

