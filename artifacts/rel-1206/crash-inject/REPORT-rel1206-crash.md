# rel-1206 写盘可靠性（掉电一致性）过坎报告 — 2026-12-07 01:45

分支 `rel-1206`，基线 HEAD `f7f1b29`；本线只做掉电注入，未触碰 `src/nvme.c`
（NVMe 已由 `feat/hw-1206@f6df6ff` 交付，不重做）。禁 push / merge / rebase，全部改动仅本地 commit。

## 一、结论

**未过坎。** 不满足"20 轮 fsck 全 0/0/0/0 且 md5 ∈ {OLD,NEW}、OLD ≥ 3"的硬判据；
降级口径"任何断点下不存在半截文件 + fsck 全 0"同样不成立：已判 15 轮中出现空文件与半截新文件。

- 已判轮次：15/20（r00–r14，seed 20261207）；r15–r19 因 QEMU 闸门排队/预算未跑完。
- 分布：**OLD = 0，NEW = 0，OTHER = 15**。
- fsck：11 轮 `lost=0 cross=0 bad=0 loop=0`；4 轮 `bad=1`（r06/r07/r08/r14）。
- 留证镜像：`round_NN.other.img`（非 OLD/NEW 的断点镜像离线解剖见第四节）。

## 二、注入生效三件事（验收口径，原始输出见证据文件）

证据目录：`artifacts/rel-1206/crash-inject/`，原始命令行与 blockstats 存
`calib.evidence.txt`；逐轮 0xE9 面包屑存 `round_NN.debugcon`。

### (a) 实际 QEMU 命令行：`cache=none`，无 writeback
校准轮 guest 命令行原文（摘自 `calib.evidence.txt`）：

```
qemu-system-i386 -L ... -m 256 -no-reboot -net none -cdrom .../catos.iso
 -boot order=d -display none -monitor tcp:127.0.0.1:4700,server,nowait -smp 1 -cpu qemu32
 -vga vmware -serial file:.../calib.serial
 -drive file:.../seed.img,format=raw,if=ide,cache=none
```

`-drive` 段为 `cache=none`；整条命令行无 `writeback`、无 `cache=writeback` 字样。✔

### (b) `info blockstats`：flush_operations 非零增量
校准写前/写后 `ide0-hd0` 原始统计（`calib.evidence.txt`）：

```
BEFORE: ide0-hd0: ... wr_bytes=600064 wr_operations=1172 flush_operations=29
AFTER : ide0-hd0: ... wr_bytes=648704 wr_operations=1267 flush_operations=32
```

`flush_operations` 29 → 32，**增量 = 3（非零）**；写字节增量 48640 = 95 扇区 × 512B，
与校准 M=95 扇区一致。✔

### (c) deadman 命中：面包屑计数恰好 = 阈值，之后无新面包屑
阈值 = boot_events(311) + N。逐轮解析 `round_NN.debugcon`，在 `CRASH:DEADMAN` 标记处切分：
- 标记前面包屑数 `crumbs_before == threshold`（绝对计数），标记后 `crumbs_after == 0`。
- 15 轮全部 `deadman=true`，无一轮在标记后再出现 `CRASH:wr`。

例：r00 阈值 316，`crumbs_before=316`、`crumbs_after=0`；r02 阈值 334，
`crumbs_before=334`、`crumbs_after=0`。逐轮计数见 `rounds.json` 的 `crumbs_before/crumbs_after` 字段。✔

## 三、LBA 冲突核对与处置

- WAL 记录位于分区偏移 `WAL_LBA_OFF=30`（`fat.c:292` `wal_write_raw`）；
  本镜像 `part_start=1`，即**磁盘 LBA 31**，记录头 4 字节是 `WAL_MAGIC`。
- 原 deadman 阈值也读写磁盘 LBA 31 的前 4 字节 —— 与 WAL 记录头**同扇区同字节**，
  WAL clear/pending 写会在 deadman 首次读取前后覆写阈值，存在互相覆盖风险。
- **处置**：阈值迁到未使用的保留扇区磁盘 **LBA 32**（分区偏移 31；DBR=0、FSInfo=1、
  备份引导=7、FAT#1=33 起、WAL=31 均不占用）。内核侧 `ata.c` `inj_load_deadman()`
  改读 LBA 32；探针侧 `crash_inject.py::write_deadman_threshold()` 写 LBA 32。
  改动全部在 `#ifdef CATOS_CRASH_INJECT` 内，发布编译不包含。

## 四、15 轮逐轮记录（seed 20261207，M=95 扇区，E=25 事件）

| 轮 | N(相对) | 事件 | 窗口 | fsck l/c/b/p | 判定 | md5(前12) |
|--:|--:|--:|--|--|--|--|
|  0 |  5 |  5 | MID | 0/0/0/0 | OTHER | d41d8cd98f00 |
|  1 |  4 |  4 | MID | 0/0/0/0 | OTHER | 73d989e85708 |
|  2 | 23 | 23 | MID | 0/0/0/0 | OTHER | e3efdd82cb86 |
|  3 |  5 |  5 | MID | 0/0/0/0 | OTHER | d41d8cd98f00 |
|  4 |  5 |  5 | MID | 0/0/0/0 | OTHER | d41d8cd98f00 |
|  5 | 21 | 21 | MID | 0/0/0/0 | OTHER | e3efdd82cb86 |
|  6 | 11 | 11 | MID | 0/0/1/0 | OTHER | d41d8cd98f00 |
|  7 | 10 | 10 | MID | 0/0/1/0 | OTHER | d41d8cd98f00 |
|  8 | 10 | 10 | MID | 0/0/1/0 | OTHER | d41d8cd98f00 |
|  9 |  3 |  3 | MID | 0/0/0/0 | OTHER | 73d989e85708 |
| 10 |  1 |  1 | MID | 0/0/0/0 | OTHER | 73d989e85708 |
| 11 |  3 |  3 | MID | 0/0/0/0 | OTHER | 73d989e85708 |
| 12 | 20 | 20 | MID | 0/0/0/0 | OTHER | e3efdd82cb86 |
| 13 | 19 | 19 | MID | 0/0/0/0 | OTHER | e3efdd82cb86 |
| 14 | 11 | 11 | MID | 0/0/1/0 | OTHER | d41d8cd98f00 |

离线解剖留证镜像（`read_named_file` 读 `/CRASH.TXT`）：

| 镜像 | 目录项簇 | 目录项 size | 形态 |
|--|--:|--:|--|
| round_02 / round_05 / round_12 / round_13 | 119 | 16384 | 半截新文件：首块 16384B 已提交，次块 6140B 未写 |
| round_03/04/06/07/08/14 | 119 | 0 | 空文件：truncate 已提交，append 未提交 |
| 其余 OTHER | — | — | 目录项/链部分一致，内容既非 OLD 完整版也非 NEW 完整版 |

OLD 完整 md5 `98214f7c8bb6b6bc067d3aa639755da3`（2999B 填充）；
NEW 完整 md5 `e17c71481f82d0ebfa5572fd1d97970b`（GO.CE 22524B）。15 轮无一命中二者。

## 五、写放大定量审计

### 5.1 粒度结论：**不是 4 字节切段**
全内核路径没有按 4B FAT 条目发独立写命令的做法。证据：

- **数据/目录簇写**：`fat_write_cluster()` 一次 `ata_write` 写整簇
  （`fat.c:433`，扇区数 `spc=8` = 4KiB/簇），不是逐扇区、更不是逐 4B。
- **FAT 条目改脏**：`fat_flush_sector()` 先整扇区读回，在 RAM 内改 4B 条目，
  再整扇区写回（`fat.c:212–224`）；一次 `ata_write` 对应一个脏 FAT 扇区，
  调用点 `fat.c:236`（FAT#1）、`fat.c:237`（FAT#2 镜像）。
- `ce.c`、`fs.c` 内**无直接 `ata_write`/`ata_flush_cache` 调用**；所有落盘都经
  `fat.c` → `ata.c`。
- FAT 批量重写 `write_fat_region()`（`fat.c:165`）按 ≤128 扇区分块，亦非 4B。

### 5.2 重复写的真因（校准窗口 + 全启动面包屑统计，`write_amp.json`）

校准 cp 窗口（E=25 事件 / M=95 扇区）LBA 直方图：

| 类别 | LBA | 次数 | 内核调用点 | 命令粒度 |
|--|--|--:|--|--|
| 数据/目录簇 | 289（根目录簇） | 3 | `fat.c:433` `fat_write_cluster` | 整簇 8 扇区 |
| 数据簇 | 1225×2、1505/1513/1521/1529/1537 各 1 | 7 | `fat.c:433` | 整簇 8 扇区 |
| FAT#1 | 33×1、34×2 | 3 | `fat.c:236`→`224` | 整扇区 RMW |
| FAT#2 | 161×1、162×2 | 3 | `fat.c:237`→`224` | 整扇区镜像 RMW |
| FSInfo | 2 | 3 | `fat.c:207` `fsinfo_update` | 整扇区 |
| WAL | 31 | 6 | `fat.c:292` `wal_write_raw`（pending/clear） | 整扇区 |

重复写来源：
1. **FAT 双镜像**：每个脏 FAT 扇区写两遍（FAT#1 + FAT#2），故 33/161、34/162 成对出现。
2. **WAL 两阶段**：每次目录项提交先 pending 写一条、提交后 clear 清一条，LBA31 写两遍/提交。
3. **FSInfo 重写**：每次 `fat_flush()` 末尾 `fsinfo_update()` 重写 LBA2。
4. **cp 分块提交**：`cp` 先 truncate 建项，再分两块 append（≤16384B/块），
   每块都走 FAT flush + 目录项更新；目标簇/目录扇区跨块被重写。

> 说明：全启动 `debugcon` 共 336 条面包屑 / 1267 扇区，其中 311 条是启动期内置命令
> 安装写，真正 cp 写流只有 25 条。"336 次重复写"是全启动事件计数，不是同一 LBA 被写 336 次；
> 重复集中在 FAT 镜像、WAL 两阶段、FSInfo 与跨块重写，而非 4B 切段。

## 六、根因分析（为什么切不到提交前的 OLD 样本）

写路径时序（`fs.c` 写文件 → `fat.c`）：

1. `fat_write_file()`：逐簇写新数据（`fat.c:433`），`ata_flush_cache`，截断旧链，
   `fat_flush()` 落 FAT 双镜像 + FSInfo。
2. `fat_update_entry()`：`wal_pending()` 写 WAL → 写目录项簇（发布新簇号/新 size）→
   `wal_clear()` 清 WAL。

问题：
- **原地覆盖**：truncate/create 先把旧簇体覆盖为新内容，目录项仍指向旧链；
  此时掉电，旧完整版已不可读，读回的是被覆盖/截断后的簇体。
- **分块可见性**：目录项 size 随每个 append 块递增提交；块间掉电留下 0B 或 16384B 的半截文件。
- **WAL 只保护元数据**：WAL 记录的是目录项旧值用于回滚，不回滚已覆写的数据簇；
  因此提交前断点无法恢复 OLD 完整副本。

提交点扇区 / deadman 落点区间：
- 数据发布点 = 目录项簇写（LBA289，`fat.c:433`）；其前的断点目录项仍指旧链，
  但其簇体已被新数据覆盖；其后的断点指向新链但次块可能未写完。
- 本次 N ∈ [1,25] 相对事件，落点覆盖数据簇写、FAT flush、WAL/目录项提交各阶段；
  早期 N（1–5）落在 truncate/首块前，晚期 N（19–23）落在首块提交后、次块完成前。

### 可证伪判定方法
- 若实现为"先写新临时簇 + 日志提交后再原子替换目录项"，则提交前断点应稳定读回 OLD 完整版；
  复跑本探针：任一早期 N 轮次 md5 应 == `98214f7c…`。
- 若数据不再原地覆写，truncate 阶段不应改动旧簇体；离线解剖断点镜像应见旧簇体保持 OLD 填充。
- 反例：本次 15 轮出现 0B / 16384B 半截镜像，且无一轮读回 OLD，即证明当前实现不满足
  提交前一致性。

## 七、未跑完 / 限制

- r15–r19（预期 N = 21, 5, 18, 18, 21）未执行：本线 QEMU 优先级第 3，排队等待时间
  挤占了闸门预算；现有 15 轮样本已足以判定不满足硬判据，但 20 轮全量表未闭合。
- 4 轮 `bad=1` 的具体链/目录损坏类型未在本轮深入定位（预算内未做二次解剖），
  留证镜像已保留可离线复查。
- 本报告所有插桩/死循环均在 `#ifdef CATOS_CRASH_INJECT` 内；发布内核不含。

## 八、收尾核对

- 生产内核已重建（无 `CRASH_INJECT`）：`kernel_v25/build/kernel.bin`
  sha256 = `37f1756baf8974631fdc06655d62950a1861422b8f43e95ef99e2ddfc65d413c`，
  与门禁载荷一致 ✔。
- 构建日志：`/tmp/build-prod-final.log`；inject 构建产物不进入发布镜像。
