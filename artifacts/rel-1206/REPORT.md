# rel-1206 写盘可靠性（掉电一致性）报告

- 工作树：`/home/user/work/catos-rel`，分支 `rel-1206`（从 `main=1f86add` 干净检出）
- 任务目标：写盘从"写完靠 fsck 事后查"升级为"掉电后只可能是旧完整版或新完整版，不存在半截"。
- 实施顺序：a) 元数据有序写（数据先落盘并 FLUSH，再更新目录项/FAT）；b) 目录项二阶段提交；c) 挂载时重放/收敛。
- 自检口径（未放宽）："过坎"的证据只能是 `tests/crash_inject.py` 一条命令跑完，每轮 fsck 四项全 0 且 md5 命中两个预期值之一；任何失败轮原样记录 N、fsck 行、md5、现象，不重跑掩盖。**"过了入口"不等于"过了坎"。**

> **结论先行**：本轮 10 轮注入在判据口径下全部 PASS（fsck 0/0/0/0，md5 命中新完整版），但**每轮实际都是写流跑完之后才被 kill（acc=M=95）**，尚未拿到真正"写到一半断电"的样本。因此有序写/二阶段/WAL 回滚的**崩溃时刻行为均属未验证**，见下"未验证 / 已知限制"。这不构成"过坎"结论。

## 改动清单（未 push / 未 merge，仅本地 commit）

| 文件 | 改动 |
|---|---|
| `kernel_v25/src/ata.h` | 声明 `ata_flush_cache(int d)`：显式写缓存 FLUSH 屏障。 |
| `kernel_v25/src/ata.c` | 实现 `ata_flush_cache`（CMD_FLUSH 0xE7，采样 ERR/DF）；`#ifdef CATOS_CRASH_INJECT` 下在每次真实 `ata_write` 完成后吐 `CRASH:wr lba=.. n=..` 串口面包屑，供注入脚本按真实写完成事件计数。 |
| `kernel_v25/src/fat.c` | (a) `fat_write_file` / `fat_append_file` 数据阶段结束后、FAT 链提交前插 FLUSH 屏障；(b) 目录项提交前写 pending 撤销记录，提交落盘后清日志；(c) 固定保留扇区的元数据撤销 WAL + 挂载时 `wal_recover()` 回滚半截目录项；镜像校验后执行。 |
| `kernel_v25/build.sh` | `CRASH_INJECT=1` 时加 `-DCATOS_CRASH_INJECT`；默认发布构建不带该开关，面包屑编译排除。 |
| `tests/crash_inject.py` | 掉电注入判据脚本（见下"复跑命令"）。 |

### 设计要点

- **有序写 (a)**：数据簇写完 → `ata_flush_cache` 等写缓存排空 → 再持久化 FAT 链链接/EOC → 最后写目录项。元数据不可能先于它描述的数据上盘。
- **二阶段目录项提交 (b)**：覆盖目录项前，先把旧 32 字节目录项与新 32 字节目录项写入 pending WAL；目录项扇区落盘并 FLUSH 后再清日志。磁盘任意时刻旧项要么完整可读，要么已被新项完整替换；pending 窗口内崩溃由挂载回滚兜底。
- **元数据 WAL (c)**：日志区固定在保留段 LBA `part_start+30`，只记目录项元数据（不复制文件数据），记录含 magic/state/parent/dclus/slot/old/new/校验和。挂载收敛顺序：FAT 镜像校验修复 → `wal_recover()` 回滚 pending 记录 → 清日志。WAL 的 ATA 失败一律软失败，不中断保存路径。
- **插桩隔离**：`CRASH:wr` 计数面包屑、`WAL:recovered` 提示只在 `-DCATOS_CRASH_INJECT` 构建出现；发布路径行为不变。计数观测真实 `ata_write` 完成事件，不用计时器/假计数器。

## 复跑命令

```
# 判据脚本（一条命令复跑全部轮次，输出 PASS/FAIL 表）
python3 tests/crash_inject.py --rounds 20 --seed 20261206

# 分片排队（11 分钟窗口），--start/--rounds 可续跑，rounds.json 自动合并
python3 tests/crash_inject.py --rounds 5 --start 0  --seed 20261206
python3 tests/crash_inject.py --rounds 5 --start 5  --seed 20261206
```

- 种子盘：从引导磁盘离线构造 `/CRASH.TXT` 旧完整版；新完整版取盘上已有文件 `/BIN/GO.CE`（离线读得 md5）。
- 校准轮：干净覆盖一次，按真实 `CRASH:wr` 事件数得到总写扇区数 **M=95**。
- 每轮：复制种子盘 → 引导 → 发 `cp /BIN/GO.CE /CRASH.TXT` → 第 N 个扇区写完成后立即 `kill -9`（非干净关机）→ 重启同盘跑 `fsck` → 离线读回 `/CRASH.TXT` 算 md5。
- 单轮 PASS 条件：`lost=0 cross=0 bad=0 loop=0` 且 md5 ∈ {md5_old, md5_new}。
- 轮次明细落 `artifacts/rel-1206/crash-inject/rounds.json`。

### 本轮预期摘要

- `md5_old = 98214f7c8bb6b6bc067d3aa639755da3`（旧完整版，2999 字节 `CRASH-OLD-…O` 模式）
- `md5_new = e17c71481f82d0ebfa5572fd1d97970b`（新完整版，`/BIN/GO.CE` 22524 字节）
- 校准总写扇区 M=95；随机种子 20261206。

## 已验证

| 项 | 证据 |
|---|---|
| 生产构建（无插桩开关）编译/链接/出 ISO 干净 | `artifacts/rel-1206/build-prod.log`、`build-prod2.log`；重建后 `kernel.bin` sha256=`37f1756b…d62950a1861422b8f43e95ef99e2ddfc65d413c`，与门禁首行记录一致（确定性重建）。 |
| 插桩构建（`CRASH_INJECT=1`）编译干净，面包屑在镜像内 | `artifacts/rel-1206/build-inject.log`；`kernel.bin` 内含 `CRASH:wr lba=`、`WAL:recovered pending dirent` 字符串。 |
| `ce` 门禁 GREEN | `artifacts/gate/rel-1206-prod/ce.log`：A11 管道滥用 OK、A16 坏 PE 10 个头全部被拒；fsck 全卷回归 pass1/pass2 稳定（lost/cross/bad/loop 各 1，二轮稳定不增长）。 |
| `e3` 门禁 GREEN | `artifacts/gate/rel-1206-prod/e3.log`：badptr 等异常路径 PASS。 |
| `vprobe` 门禁 GREEN（10/10） | `artifacts/gate/rel-1206-prod/vprobe.log`：format + fr/cat/hw/str/strcpy/wr/fw/pw 全 PASS。 |
| `link` 门禁 GREEN（rc=0） | `kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict`，仅既有 arena 窗口告警，无布局错误。 |
| 注入脚本可一条命令跑通并产出判据表 | 10 轮全部产出 N、acc、fsck 四项、md5 分类、PASS/FAIL；`rounds.json` 落盘。 |
| 干净写路径上有序写屏障/WAL 代码被执行过 | 校准轮与每轮覆盖写均走 `fat_write_file → 屏障 FLUSH → FAT 持久化 → fat_update_entry(pending WAL → 目录项 → 清 WAL)` 路径，引导与覆盖写均正常起壳、无挂载失败。 |

## 未验证 / 已知限制

1. **未拿到真正"写到一半断电"的样本**：10 轮 `acc` 全部 = M=95，即 kill 落到写流结束之后。当前观测到的是"写完整完成 → abrupt cut"，不是中途掉电。早期 N（如轮 1 N=9）也没能在第 9 个扇区后即时切断——主机侧串口文件轮询滞后于客内 PIO 突发，阈值触发时写流已跑完。**中间态目录项/半截文件是否出现，未被观测到。**
2. **WAL pending 回滚路径未在崩溃样本上验证**：`wal_recover()` 代码在位、编译通过，但本轮没有一轮留下 pending 记录供挂载回滚；"崩溃后旧项被还原"这一核心承诺没有证据。
3. **旧完整版幸存路径未验证**：10 轮 md5 全部判为 NEW，没有一轮命中 OLD；"掉电后退回旧完整版"未被覆盖。
4. **GUI 回归门禁已跑完且 GREEN**：14 门 finalize 14/14、sha 一致（见下"门禁"表）；这只证明 GUI/异常路径无回归，**不**构成掉电一致性证据。
5. **写放大已审计（第三轮）**：**数据路径不存在 4 B 切段**（见上"第三轮 写放大审计"表，`shell.c:5370`、`fat.c:1362-1376`、`fat.c:1816-1830`）；重复写来自 FAT 双镜像 / FSInfo / WAL 元数据扇区在两个 append 块结尾被反复刷新（`fat.c:236-237`、`207/243`、`292/300/333`）。旧校准日志 336 事件的 LBA 频次已列第三轮。
6. **几何/负载覆盖窄**：仅 64 MiB、spc=8、单文件 22524 字节（6 簇）；更大文件、多簇目录、跨目录链、第二分区均未注入。
7. **二阶段提交的"切换槽位"仍是原地覆盖 + WAL 撤销**：没有实现独立临时项/别名槽位的改名切换；当前方案依赖 WAL 回滚兜底，不是纯槽位原子切换。
8. **WAL 只覆盖既有目录项的更新路径**（`fat_update_entry` 命中分支）；新建文件/新建目录的全新槽位写入（`fat_mkfile_nt` / `fat_mkdir_nt`）尚未走 pending 记录，崩溃时新槽位可能留下半截目录项，依赖 fsck 收编。

## 轮次记录（10 轮，种子 20261206，M=95）

判据：fsck `lost/cross/bad/loop` 全 0 且 md5 ∈ {md5_old, md5_new}。`acc` = 主机实际观测到的已完成写扇区数（累计，跨串口尾片累加）。

| 轮 | N（目标扇区） | acc（实测累计） | fsck 输出 | md5（前12） | 分类 | 判定 | 现象 / 备注 |
|---|---|---|---|---|---|---|---|
| 0 | 77 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后才切断；非中途掉电 |
| 1 | 9 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | N=9 早期点仍未中途切断；acc=M |
| 2 | 35 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |
| 3 | 84 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |
| 4 | 41 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |
| 5 | 70 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |
| 6 | 45 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |
| 7 | 50 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |
| 8 | 95 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | 末扇区点；acc=M |
| 9 | 32 | 95 | lost=0 cross=0 bad=0 loop=0 | e17c71481f82 | NEW | PASS | acc=M，写完成后切断 |

汇总：**PASS 10/10**（按判据口径）；但 10 轮均未观测到中途断电，无 OLD 命中、无 fsck 计数非零、无失败现象样本。串口/屏显原始件在 `artifacts/rel-1206/crash-inject/round_*.serial`。

## 门禁（14 门，`--no-build`）

| 门禁 | 状态 | 日志 |
|---|---|---|
| ce | GREEN | `gate/rel-1206-prod/ce.log` |
| e3 | GREEN | `gate/rel-1206-prod/e3.log` |
| vprobe | GREEN | `gate/rel-1206-prod/vprobe.log` |
| link | GREEN（rc=0） | `check_link_layout.py --strict` |
| pixel | GREEN | `gate/rel-1206-prod/pixel.log` |
| drag | GREEN | `gate/rel-1206-prod/drag.log` |
| dedup | GREEN | `gate/rel-1206-prod/dedup.log` |
| kinds | GREEN | `gate/rel-1206-prod/kinds.log` |
| stack-stack | GREEN（STACK_BUTTON=GREEN） | `gate/rel-1206-prod/stack-stack.log` |
| stack-region | GREEN（REGION_CLOSE=GREEN） | `gate/rel-1206-prod/stack-region.log` |
| stack-flip | GREEN（RAISE_FLIP=GREEN） | `gate/rel-1206-prod/stack-flip.log` |
| stack-ztwo | GREEN（ZORDER_TERM=GREEN） | `gate/rel-1206-prod/stack-ztwo.log` |
| stack-window | GREEN（WINDOW_INK=GREEN） | `gate/rel-1206-prod/stack-window.log` |
| stack-menu | GREEN（MENU_SEL_ROW=GREEN） | `gate/rel-1206-prod/stack-menu.log` |

> 门禁载荷 sha256 见 `gate/rel-1206-prod/sha.txt`；`gate_all.sh --finalize` 已核对：**logs verified = 14/14**，首行 sha 与镜像载荷 `37f1756b…` 一致，`RESULT = GREEN`。门禁覆盖的是 GUI/异常路径回归，**不等于**掉电一致性过坎。

## 第二轮：打通"写中途"窗口的尝试（2026-12-06 19:33–19:40）

> 目标：把 kill 打进写中途，拿到 OLD/NEW 双命中。**结果：窗口未打通。** 3 轮均判 MID（增量扇区 < M），但读回仍是完整 NEW，无 OLD、无半截。

### 判据脚本改动（只动注入路径，发布代码不变）

- 面包屑通道：COM1 串口 → QEMU 调试端口 `0xE9`（内核 `outb(0xE9, ch)`；QEMU `-debugcon file:<f> -global isa-debugcon.iobase=0xE9`）。仍是"真实 `ata_write` 完成后"打点，非计时器。
- 介质限速：`-drive …,throttling.bps-write=40000`，只放慢介质、不改写语义，kill -9 仍是真掉电。
- kill 前取证：先发 HMP `info blockstats`，记 `wr_operations/wr_bytes`；按硬盘 `ide0-hd0` 行解析（cdrom 排在首行且 `wr_bytes=0`，不能取首条匹配），并扣掉 cp 前开机基线，得增量扇区 `bs_sectors`。
- 窗口判定：`bs_sectors < M` → MID（切在中途）；`≥ M` → LATE（写完后才切）。

### 探针核实（临时 `tests/probe_blockstats.py`，不入库）

- `info blockstats` 字段标签确认为 `wr_bytes` / `wr_operations` / `flush_operations`；硬盘 `ide0-hd0` 基线开机写 `wr_bytes=600064`。
- 校准轮基线增量 `delta_bytes=48640 = 95 扇区`，与面包屑 M=95 一致，增量口径自洽。

### 本轮 3 轮实测（seed 20261206，start 0，M=95）

| round | N | acc（面包屑扇区） | bs_sec（blockstats 增量扇区） | window | fsck(l/c/b/p) | md5 | 判定 |
|---|---|---|---|---|---|---|---|
| 0 | 77 | 83 | 83 | MID | (0,0,0,0) | e17c714… NEW | PASS |
| 1 | 9 | 27 | 33 | MID | (0,0,0,0) | e17c714… NEW | PASS |
| 2 | 35 | 35 | 37 | MID | (0,0,0,0) | e17c714… NEW | PASS |

分布：**OLD=0 NEW=3 OTHER=0**；窗口 **MID=3 LATE=0**。离线解剖早杀镜像（r01）：目录项簇 `119`、`size=22524`、链内容完整 NEW，未见 OLD 回退或半截。

### 未打通的待查根因（未下结论，禁止记为已解决）

1. **host 写回/页缓存**：已下发给 QEMU 的写可能已落入宿主镜像文件，`kill -9` 未真正撕裂介质块；需在 guest 内观察介质落盘边界，或用直写/无缓存盘 + 强制同步验证。
2. **限速是否绑定未证实**：legacy `-drive` 下 `throttling.bps-write` 是否生效未核实；校准 `observed≈4512 B/s` 被安静等待时间摊薄，不能证明限速真正拉开了写窗口。
3. **计数/提交时机**：校准有 336 个写事件重复写同一批 LBA（写放大），需核对 `ce/file_write` 是否仍按 4 字节切段放大写次数，以及目录项/FAT 在 `fat_update_entry` 之前是否已有提交。
4. 早杀后目录项簇号与尺寸已变为新值，需核对目录项/FAT 提交相对数据簇写入的先后次序。

### 仍未验证（延续上轮）

WAL pending 回滚、旧完整版幸存、半截目录项检测，均未在真实崩溃启动上观测到；窗口未打通，**不算过坎**。

## 第三轮：客内 deadman 断点 + cache=none（2026-12-06 20:20–20:35，零 QEMU 阶段）

> 前两轮的根因：主机侧看面包屑再杀，永远慢半拍（PIO 突发快于主机轮询），kill 总落在写流之后。本轮把"断点判定"搬进客内：写完成计数到第 N 次即 `cli; hlt` 死循环，镜像状态 = 断点状态，消除主机轮询模糊窗口。**21:40 前 QEMU 窗口让给 GUI 线，本轮注入轮次尚未跑；下列为代码/编译/审计结论，运行结果待 21:40 后窗口补。**

### 方法改动（只动注入路径，发布代码不变）

1. **客内 deadman（`kernel_v25/src/ata.c`，`#ifdef CATOS_CRASH_INJECT`）**
   - 每次真实 `ata_write` 完成后仍向调试端口 `0xE9` 打一个 `CRASH:wr lba=.. n=..` 面包屑；计数 `g_inj_wr++`。
   - 阈值 N 从保留扇区 LBA 31 前 4 字节（u32 LE）一次性加载（`inj_load_deadman()`，0 = 关闭）；计数 `>= N` 后先打 `CRASH:DEADMAN wr=` 标记，再 `cli` + 无限 `hlt` 死循环，不再返回主机 OS。
   - 死循环/阈值加载/面包屑全部在 `CATOS_CRASH_INJECT` 开关内；发布构建排除，行为不变。
2. **启动盘无写回缓存（`tests/crash_inject.py` → `Guest.boot`）**
   - 实际 QEMU `-drive` 命令行原文：
     ```
     -drive file=<stage>/round_XX.img,format=raw,if=ide,cache=none
     ```
     `cache=none` 绕过宿主写回页缓存，SIGKILL 后镜像只含客内真正推到介质的块，无"已在宿主缓存"的模糊窗口。调试端口仍为 `-debugcon file:… -global isa-debugcon.iobase=0xE9`。
   - 限速 `throttling.bps-write` 默认关闭（`--throttle-bps-write 0`）；deadman 已把断点锁在客内，不再依赖拉宽介质窗口。
3. **宿主侧规则**：引导后取 `info blockstats` 基线 → 发 `cp` → 轮询 debugcon；命中 `CRASH:DEADMAN` 或 **20 s 无新面包屑**即 `kill -9`；kill 前再取一次 `info blockstats` 快照，记 `wr_bytes/wr_operations/flush_operations`，扣基线得增量扇区 `bs_sectors`。
4. **FLUSH 下发取证**：校准轮用 `flush_operations` 前后差值证明 CMD_FLUSH 真下发到块层（`ata_flush_cache` → CMD_FLUSH 0xE7）。**该项数字待 21:40 后校准轮补录。**
5. **判据与降级分支**：
   - 保留：fsck `lost/cross/bad/loop` 全 0 且 md5 ∈ {md5_old, md5_new}；**至少 3 次 OLD** 才算断点落在提交前。
   - 降级（窗口不可达）：若 N 轮全 NEW、无 OLD，不许硬凑；脚本输出 `status=UNREACHABLE`，结论降级为"任何断点下不存在半截文件 + fsck 全 0"，报告标注"部分过坎（缺 OLD 样本）"，并列出每轮 N/事件数/断点区间/窗口。

### 编译记录（零 QEMU，仅编译/出 ISO）

- 插桩构建：`CRASH_INJECT=1 sh build.sh iso`，rc=0（`artifacts/rel-1206/build-inject3.log`）。
  - `build/kernel.bin` sha256 = `ddcc6aca14a6b1218d83471067e03f37458f03eb2c127e276732f25d2ac3df93`
  - `catos.iso` 12,564,480 B，sha256 = `0dabfafa35767cf1788c84ca23569b9715706053b564cd15066e7a59720332a0`（插桩镜像，非发布件）。
- **收尾必须重建生产内核**，恢复发布 `kernel.bin` sha256 = `37f1756baf8974631fdc06655d62950a1861422b8f43e95ef99e2ddfc65d413c`；当前工作树内 kernel.bin 仍是插桩件，未提交。

### 写放大审计（读码结论：**不是 4 字节切段**）

针对"336 次重复写"来源，逐路径核对：

| 候选放大源 | 结论 | 证据（文件:行号） |
|---|---|---|
| `ce/file_write` / cp 是否按 4 B 切段 | **不是**。cp 壳缓冲为 16 KiB，按 ≤16 KiB 读一段、追加一段；无 4 字节循环。 | `shell.c:5370` `static char chunk[16384]`；`shell.c:5377-5385` 循环 `fs_read_at` → `fs_write_raw_mode(…,1)` |
| `fat_write_file` 是否整簇重复写 | **不是**。每簇组一次 4096 B 缓冲、一次 `fat_write_cluster`；簇内不回写多次。 | `fat.c:1362-1366` 按簇 `memz/memcpy`；`fat.c:1376` 单簇单写；`fat.c:430-433` `fat_write_cluster` 一次 `ata_write(…, spc, …)` |
| `fat_append_file` 是否回写已有簇 | **不是**。只对末尾部分簇做读-改-写，新簇顺序追加，不回写先前簇。 | `fat.c:1800-1808` 尾部 RMW；`fat.c:1816-1830` 新簇追加 |

**重复写的真实来源（元数据扇区在一次 cp 内重复落盘）：**

- FAT 双镜像：每个脏 FAT 扇区先写 FAT#1 再写 FAT#2，成对出现。`fat.c:236-237`（`fat_flush_sector` ×2）。
- FSInfo：每次 `fat_flush()` 调 `fsinfo_update()` 写 LBA2。`fat.c:207`（`ata_write(part_start+1,…)`）、`fat.c:243`。
- WAL 撤销记录：pending/clear 写保留扇区 LBA31。`fat.c:292`（`wal_write_raw`）、`fat.c:300`（`wal_clear`）、`fat.c:333`（`wal_pending`）。
- cp 把 22524 B 拆成 2 个 append 块（16384 + 6140），每块结尾 `fat_flush()` + 目录项提交，元数据扇区因此在单轮 cp 内被重复刷多次。
- 旧校准日志（`calib.debugcon`，336 事件）LBA 频次：LBA31(WAL)=64、LBA2(FSInfo)=64、LBA313=44、LBA34/LBA162(FAT 镜像)=28、LBA305=12、LBA33/LBA161=9；数据簇 289/1489/1233 各 2–5 次。**数据路径无 4 B 切段；重复集中在元数据双镜像/FSInfo/WAL 的反复刷新。**

### 待 21:40 后窗口补录

- 校准轮 `flush_operations` 差值、总写事件数 E、总写扇区 M；20 轮（或跑多少记多少 x/20）每轮 N/事件数/deadman 标志/`bs_sectors`/窗口/fsck/md5/OLD-NEW 分布。
- 若全 NEW：按降级分支写"断点窗口不可达"，列提交点扇区与 deadman 落点区间，标"部分过坎（缺 OLD 样本）"。
- 补跑 14 门门禁收口（先门禁后注入）；收尾重建生产内核并复核 sha。

## 禁止项遵守情况

- 未改版本串；未动 `catos-v2.83` ISO；未把 ISO 放仓库根目录。
- 调试插桩（`CRASH:wr` 面包屑、`WAL:recovered` 提示）由 `CATOS_CRASH_INJECT` 编译开关隔离，发布构建排除；可靠性屏障/WAL 为常驻代码，不依赖插桩开关。
- 仅在本工作树改动；未碰 `catos-os` 主树及 `catos-qa` / `catos-cc-boot` / `gui-browser-v2`。
- 未 push / 未 merge / 未 rebase；凭证未入日志或文件。
