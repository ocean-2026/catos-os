# CatOS 上游 `Nothing-Left2024/CatOS-Next` 全部可学清单

- 上游基线：`fe617f23d3664d48cbecc8a6db3df89189c06312`（Apache-2.0，约 4.9 MB / 25k 行 C）
- 增量：2026-12-01 上游已到 `a97096b`（Phase 18 安装分流/双 ISO），增量记录见 [`upstream-notes.md`](upstream-notes.md) 三轮段；本文其余判断仍以 `fe617f2` 全量清单为基线。
- 我方基线：`feat/upstream-p0` @ `3d9c91b`，工作树 `/home/user/work/gui-blocks`
- 定位：这不是又一份“上游功能导读”，而是**按我方价值排序的取舍表 + 代码级坑点 + 可验收的落地顺序**。声卡/驱动细节已单独成文，本文不重复展开。

---

## 0. 结论先行

上游最值钱的东西不是代码量，而是三样：

1. **失败记录**：AHCI、FAT32 BPB、硬盘引导、PCnet 的坑都写到了“现象 → 根因 → 修法 → 验收”级别；
2. **最小可运行实现**：每个子系统都小到可以一晚读完，适合拆机制，不适合整套搬；
3. **明确边界**：作者自己写了哪些没做、哪些是教学简化，比很多“全能 OS”项目诚实。

**建议优先学（P0/P1）**

| 顺序 | 学什么 | 为什么现在学 |
|---|---|---|
| 1 | 用户态线程模型（process/thread 分层、同 PD、独立栈、TLS） | 直接对齐当前进行中的多线程任务 |
| 2 | AHCI 从 IDENTIFY 走到可读写块设备 + `block` 抽象 | 我方已有只读探测，下一步就是块层 |
| 3 | FAT 全卷 fsck + 落盘 undo journal + 格式化回读 | 数据完整性是发行版底线 |
| 4 | TCP 重传定时器 + 多连接表 | 我方 `netstack.c` 明确写着“no retransmission” |
| 5 | GPT / 安装器 / bootselect / devfs（P1） | 发行版与多盘场景的拼图 |

**明确不学（只借思路）**

- 固定 4 MiB 用户窗口、只遍历一个 PDE 的 COW；
- 全局单例 fd/文件缓冲、PIT 中断里直接调用户信号 handler；
- AP 只跑 idle 的“SMP”；
- 无 capability、无 IOMMU 的用户态驱动模型；
- CDE 320×200 桌面与自带 CE 工具链（我方 GUI/工具链已更靠前）。

**一句话**：学它的“失败学”和“最小实现”，不要学它的“教学简化架构”。

---

## 1. 上游真实水位与文档偏差

上游是 **32 位 i386、8×25 文本控制台 + 320×200 图形、FAT32、CDE 桌面、4 网卡、4 TCP 连接槽**的教学 OS。README 写得很满，但代码和文档有明显偏差，读的时候必须以代码为准。

已确认的偏差例子：

| 文档说法 | 代码事实 |
|---|---|
| `MODERN_OS_ROADMAP.md` 评分卡写“8 进程槽、无 COW、无 fsck/journal” | `include/proc.h` 已是 `PROC_MAX 32`；`src/proc.c:375` 有 fork+COW；`src/fsck.c`、`src/journal.c` 已落地 |
| `MODERN_OS_ROADMAP.md` 写 `net_tick()` 是空函数、无重传 | `src/net.c:2492` 已有 300 ms 起指数退避、5 次放弃的重传 |
| README 早期写“TCP 4 条并发连接” | 实际是 4 个连接槽 + 每槽独立 seq/ack，仍只支持按序接收，不是完整 TCP |
| `CDE_NOTES.md` 的“当前轮”章节 | 很多描述停留在 v0.10–v0.19，不能当现状 |

**方法结论**：每一条学习笔记都必须带 `commit + 文件:行号`；移植前重新读代码，不能拿 roadmap 当规格。

---

## 2. 全量取舍总表

| 子系统 | 上游可学机制（证据） | 我方本分支现状 | 结论 | 优先级 |
|---|---|---|---|---|
| AHCI / 块层 | `src/ahci.c`、`src/block.c`：多控制器、每端口一盘、48 位 LBA、DMA EXT、PRDT 4 MiB、错误软复位重试、4 次失败短路、COMRESET、`disk rescan` | `src/ahci.c` 只做 IDENTIFY 只读探测，不注册块设备；启动盘仍走 ATA PIO | **学，且是下一步重点** | P0 |
| FAT32 一致性 | `src/fsck.c` 全卷位图；`src/journal.c` 保留区 undo journal；`recovery.c` dirty 标记；`fat.c` 写后回读 | 有 FAT 镜像修复、目录树扫描；有内存态 FAT 条目日志；**无落盘 undo、无全卷 lost-cluster 回收** | **学 fsck 位图 + 落盘 journal** | P0 |
| 分区 / 安装 / 启动选择 | `src/part.c` MBR+EBR+GPT；`src/install.c` 图形安装；`src/bootselect.c` 扫最高版本已装卷；`src/vol.c` MBR 0x1A0 卷标签 | 仅有 MBR/EBR；无 GPT、无 install/bootselect/vol | **学 GPT、bootselect、卷标签；安装器按发行版需要再做** | P1 |
| VFS / devfs | `src/devfs.c`：`/dev` 是真 FAT 目录，节点由内核虚拟；磁盘/分区/驱动通道节点 | 无 `/dev`；设备靠 shell 命令 | **学最小 devfs** | P1 |
| 进程 / fork / COW | `src/proc.c:375` fork，`:444` COW fault，`:495` 线程；固定 4 MiB 窗口 | 有进程/任务/信号/job control；无 fork/COW；用户态线程未落地 | **学线程模型；fork/COW 只借机制，不搬单 PDE 实现** | P0 |
| 同步原语 | `src/sync.c` spinlock/mutex/semaphore/waitqueue/lockdep 等待图 | 以任务状态和协作让出为主，未见通用 mutex/sem | **学 lockdep 思路；不要照抄其丢失唤醒实现** | P1 |
| fd / pipe / 信号 | `src/ipc.c` 每进程 8 fd、pipe 环、dup2、信号 pending | 有 `out_pipe/in_pipe/out_file` 最小重定向；无通用 fd 表 | **学“有界资源表”形态；语义要按 POSIX 重做** | P1 |
| 用户态驱动 | `src/driver.c` 驱动表、`DRV_IO_MAX=64`、一进程一驱动、`/dev` 通道；`src/ce.c` MMIO/PCI/DMA 原语 | 内核态 SB16/ES1371，无 HDA，无用户驱动 ABI | **学分层与生命周期；安全模型必须重做** | P1 |
| 音频 | `extapp/playdrv/playdrv_ce.c`：用户态 HDA/ES1371 驱动 | 内核 SB16 + ES1371；无 HDA | **学 HDA 初始化/路由；先做内核后端** | P1/P2 |
| 网络 / TCP | `src/net.c` 四网卡探测、TCP 4 槽、重传定时器、纯 ACK 释放 | `netstack.c` 单连接、按序、**无重传**；网卡 e1000/pcnet | **学重传 + 连接表；窗口/乱序再说** | P1 |
| SMP / ACPI | `src/smp.c` AP trampoline，AP 只 idle 计数；ACPI 未做 | 无 SMP；`src/power.c` 已有 ACPI S5/VMware 修复 | **不学 AP idle；ACPI 我方已领先** | 暂缓 |
| 桌面 / job | `src/cde.c`、`src/job.c`：作业=进程+两条固定缓冲管道，桌面轮询 | 我方 GUI 与多会话终端更靠前；已有 job/信号基础 | **只借“非阻塞作业”思路，不搬 CDE** | 不学 |
| CE / exec / 工具链 | `src/ce.c`、`LIMITS_AND_EXEC_NOTES.md`：嵌套 exec 镜像/堆/argv 快照 | 我方 CE/动态链接/工具链路线不同 | **借嵌套 exec 的状态保存清单** | 参考 |
| 构建 / 测试 / 发布 | `build/qrun.py`、`QRUN_EXTRA/QRUN_DRIVE`、无头截图、ISO kernel.bin 校验 | 我方 14 道门禁未在云主机 worktree 跑通 | **学“构建产物自检”** | P0（流程） |

---

## 3. P0-1：用户态线程模型（对齐当前多线程任务）

### 3.1 上游怎么做

`src/proc.c:495` 的 `proc_thread_create()`：

- 线程与进程共用 `proc_t` 表，但用 `user_thread=1`、`tgid` 标出“属于哪个进程”；
- **子线程复用 leader 的页目录**，不复制地址空间；
- `child->npages = 0`，所有用户页记在 leader 名下，线程退出不释放进程页；
- 每个线程有自己的内核栈（`kstacks[slot]`）和用户栈切片；
- 用户栈顶预留 **64 字节**，因为 `syscall_dispatch()` 固定从调用者栈上取 8 个 cdecl 参数，栈顶正好贴着 `top` 会读到映射区外，触发 ring0 #PF（`cr2 == slot_top`）；
- `[esp]` 放 `USER_EXIT_STUB`，`[esp+4]` 放 `arg`，用 `build_user_frame()` 造初始帧；
- 线程槽受 `USER_MAX_THREAD_SLOT` 限制，`free_slot()` 仍从整张进程表找空位。

### 3.2 可直接用的经验

1. **进程 = 地址空间 + 资源；线程 = 执行流 + 栈 + TLS**。不要把一个线程当成“轻量进程”再复制一份 VMA/PD。
2. **线程栈顶必须留 syscall 参数余量**。不管入口汇编怎么写，只要内核从用户栈取参，就要么留 headroom，要么在入口先切换到安全栈；这是最容易被忽略的 ring0 崩溃点。
3. **页归属要只有一个 owner**。线程分配的新页记到进程，线程退出只回收自己的栈/TLS，不碰进程页。
4. **线程槽不要和进程槽硬绑死**。上游 `PROC_MAX=32` 同时装进程和线程，线程一多就挤掉进程；我方 `MAX_TASKS=16` 更紧，应该单独 thread 表，或至少进程/线程分区。
5. **多线程进程不能安全 fork**。上游 fork 只处理单线程调用者；如果父进程还有别的线程在跑，子进程只复制调用线程，其他线程的锁/堆状态会成幽灵。要么禁止，要么按 POSIX 只允许 async-signal-safe 操作。

### 3.3 不要照抄

- `proc_fork()` 只遍历 `USER_BASE >> 22` 这一个 PDE，因为上游用户窗口恰好 4 MiB = 一个页表；我方地址空间更大或转 64 位后必须逐级遍历。
- `free_slot()` 先拿任意空槽，再判断 `slot > USER_MAX_THREAD_SLOT` 就失败；只剩高槽时会“明明有空位却创建失败”。应先筛合法区间。
- `proc_thread_count()` 只数 `user_thread`，不含 leader；对外语义要明确“线程数是否含主线程”。

### 3.4 验收

- 4 线程并发累加共享计数器，结果精确；
- 每线程 `__thread` 变量地址不同、值不串；
- 线程内发起文件/网络 syscall 正常，栈不越界；
- `kill` 进程杀全部线程；单线程崩溃只杀整个进程，不拖垮 shell；
- 线程 join 后栈页、TLS 页、内核栈全部回收，重复 1000 次不泄漏。

---

## 4. P0-2：AHCI 从只读探测到可读写块设备

### 4.1 上游怎么做

`src/ahci.c` + `src/block.c` 的分层：

- `block.c` 统一 `block_read/write/total_sectors`，后端优先级 AHCI → legacy ATA → RAM 盘；
- 每个 AHCI 端口一块盘，`/dev/ahci0p1` 这种稳定命名；
- 命令用 `READ/WRITE DMA EXT (0x25/0x35)`，完整 48 位 LBA（高 32 位目前写 0）；
- PRDT 单条最多 4 MiB，`DBC = 字节数 - 1`；
- 命令出错（TFD.ERR/BUSY 或超时）软复位端口并重试一次；
- 连续 4 条命令失败就把端口短路，后续 I/O 立即返回 -1，`disk rescan` 恢复；
- 冷盘先 `COMRESET`（`PxSCTL=0x301` → `0x300`，轮询 DET==3）；
- `PxIE=0` 纯轮询，启动前清 `PxSERR`。

### 4.2 代码级坑（按优先级）

> 下表是上游笔记里的**历史坑**；其中 BSY 位、CI/TFD 等待、ST/FRE 顺序在当前 `fe617f2` 已修。列出来是因为移植时最容易重新踩一遍，读代码时以现状为准。

| # | 坑 | 正确做法 |
|---|---|---|
| 1 | `TFD_BUSY` 曾定义成 bit7 | AHCI 的 BSY 是 **bit6**；bit7 是 DRDY。把 DRDY 当 busy 会让每条完成命令都被判错 |
| 2 | VMware 先清 `PxCI` 再写状态 FIS，驱动在 CI 清零瞬间读 `PxTFD` 得到 `0xC0` | 先等 `PxCI==0`，再轮询到 **BSY 落下**，最后只看 ERR/DF |
| 3 | `port_stop()` 只清 `ST` 不清 `FRE` | 先清 `ST` 等 `CR=0`，再清 `FRE` 等 `FR=0`；否则下次在 `FR=1` 时改 `PxFB`，VMware 直接报规范违规 |
| 4 | 把 FIS 放进 32 字节命令头 | FIS 必须在命令表 `CTBA` 的 `CFIS@0`；`PRDT@0x80`；命令头只放 `CTBA/PRDTL/CFL` |
| 5 | PRDT 的 `DBC` 写到 +8 | `DBC` 在 PRDT 项 **+12**，值是字节数减一；+8 是保留 |
| 6 | QEMU ich9 在端口启动前 `PxSIG=0xFFFFFFFF` | 不能只看 SIG；`SSTS.DET==3` 时也作为候选端口 |
| 7 | 对齐要求 | `PxCLB` 1 KiB、`PxFB` 256 B、每个命令表 256 B；不对齐会随机挂 |
| 8 | 只支持 32 位 LBA | 先用 48 位命令但高 32 位写 0；将来大盘再补高字 |

### 4.3 我方落地顺序

1. **先加 `block.c` 抽象，不换启动盘**：ATA 仍是默认后端，AHCI 只作为可选的第二后端；
2. AHCI 先实现 `read/write` + `IDENTIFY` 容量 + 单端口，跑通 disposable 磁盘的 `format`/建文件/读回；
3. 再加多端口、多控制器、COMRESET、错误重试/短路；
4. 最后才把启动盘切到 AHCI；切换前必须用“写后回读 + SHA256”证明不丢数据；
5. 保留 ATA 回退，避免老机器/IDE 模式无法启动。

**不要**在 AHCI 只读探测刚通过时就注册块设备——一旦 FAT 选错后端，可能把启动盘写坏。这是上游 0.18.2 用真实教训换来的边界。

### 4.4 验收

- QEMU `-device ahci,id=ahci` + `-device ide-hd,bus=ahci.0`：`disk` 识别型号/容量，`format` 后 `touch/ls/cat` 正常，重启自动挂载；
- VMware SATA（`15ad:07e0`）：`format` 不报 read-only，全程无 `[ahci] cmd err`；
- 两块盘/两个控制器：`/dev/ahci0p1`、`/dev/ahci1p1` 不串；
- `blkdebug` 注入 EIO：4 次失败后命令秒回，不出现 20 秒“假死”；
- 空盘：只有 LBA0 没有 `0x55AA` 才自动建卷；有分区表/文件系统的盘绝不自动格式化。

---

## 5. P0-3：FAT 崩溃一致性

### 5.1 上游的三层机制

1. **dirty 标记**：`/var/log/state` 写 `dirty`/`clean`；非正常关机后下次启动告警并提示 `fsck -r`。
2. **全卷 fsck**：`src/fsck.c` 用位图标记已见簇，沿目录树显式队列遍历；统计并可选修复：
   - `lost_clusters`：FAT 已分配但目录树不可达；
   - `cross_links`：同一簇被两个入口引用；
   - `bad_chains`：链指向空闲簇/卷外；
   - `loops`：链成环。
3. **扇区级 undo journal**：卷保留区 sector 8..31，22 个数据槽 + 头/索引；写 FAT/目录项前先保存旧扇区，挂载时发现 header `ACTIVE` 就回滚。

### 5.2 代码级坑

| # | 坑 | 正确做法 |
|---|---|---|
| 1 | journal 头结构体只定义 16 字节 | `block_read()` 永远读 512 字节，16 字节结构会被写坏 496 字节，甚至覆盖返回地址（上游出现过 `EIP=0x3` 的 INVALID OPCODE） |
| 2 | journal 只覆盖元数据 | 文件数据不进去；崩溃后可能出现“目录项回滚了、数据簇还在”的孤儿，必须靠 fsck 回收 |
| 3 | 22 槽不是无限事务 | 批量大于 22 时会 `commit_and_restart()`，一个长操作被拆成多个事务；不要对外宣称“整个操作原子” |
| 4 | fsck 递归调用 `fat_iterate()` | `fat_iterate()` 用单静态簇缓冲，不可重入；上游第一版递归导致只扫到一个目录。必须用显式队列，保证同时只有一个遍历 |
| 5 | FAT32 BPB 扩展字段写错偏移 | 标准偏移：`root_cluster 0x2C`、`FSInfo 0x30`、`backup 0x32`、`drive 0x40`、`boot sig 0x42`、`label 0x47`、`fs type 0x52`；写到 +0x18 只有自己认得 |
| 6 | `format` 不检查写入返回值 | 每个 `block_write` 都要判错；写完 MBR/BPB 回读 DBR，写完 FAT 回读首扇区；失败必须报 `format: FAILED - ...` |
| 7 | 挂载失败信息被占位串覆盖 | `fat_last_error()` 要区分“真有错误”和“unknown error”占位；保留第一条具体原因（NTFS/FAT16/exFAT/只读/容量不符） |

### 5.3 我方建议顺序

1. **先做全卷 fsck 位图**（只读），补上 lost/cross-link/loop 统计；这一步不改写盘，风险最低；
2. 再做 `fsck -r` 回收 lost clusters；
3. 然后把现有“内存态 FAT 条目日志”升级为“落盘 undo journal”，只包 FAT/目录元数据；
4. 加 dirty 标记与启动告警；
5. 加“写后回读”与外部工具互操作测试（7-Zip / Linux `mount -t vfat`）。

### 5.4 验收

- 在 FAT 写事务中 `kill -9` QEMU，重启后 journal 回滚，`fsck` 报 0 error；
- 在目录项写完、FAT 未写完时断电，`fsck -r` 能回收孤儿簇；
- 格式化出的分区能被 7-Zip 直接列出 `BIN/`、`HOME/USER/`；
- NTFS/FAT16/exFAT 分区给出具体拒绝原因，不是“unknown error”。

---

## 6. P1-1：GPT / 安装器 / bootselect / devfs

### 6.1 GPT

`src/part.c` 的做法：

- 先看 MBR 有没有 `0xEE` 保护分区；有就 `gpt_scan(1)`；
- 读 GPT 头 `EFI PART`，取 `PartitionEntryLBA@0x48`、`NumberOfPartitionEntries@0x50`、`SizeOfPartitionEntry@0x54`；
- 每条 128 字节，首/末 LBA 换算成内部 `part_ent_t`；
- 类型映射：EFI 系统分区 → `0x0C`，Windows 基本数据 → `0x07`，其他 → `0x83`；
- 主头失败读备份头（最后一条 LBA）。

**坑**：

- `part_scan_disk()` 返回的是分区数量，不是 0/-1；把非零当失败会跳过所有真有分区的盘（上游 bootselect 踩过）。
- CatOS 卷可以从 LBA 1 开始，合法性判断不能写 `start_lba < 2`。
- 块层 LBA 是 32 位，GPT 超过 2 TiB 的分区会被跳过；要么扩展 64 位 LBA，要么明确报错。
- bootselect 探测会切盘/切卷，结束必须恢复“调用前的 disk + 已挂载卷”，否则 shell 会突然指向最后扫到的分区。

### 6.2 安装器与卷标签

- `src/vol.c` 把 `CATOSRSC` 标签写在 MBR 偏移 `0x1A0`，用来标记“系统资源盘”；
- 标签不能写在 superfloppy（LBA0 就是 BPB）上，否则会砸掉 BPB；
- `boot_install()` 必须**先写 stage1，再写 vol tag**，因为 tag 落在 stage1 覆盖范围内；
- 内核放分区之后的保留区（`KERNEL_RESERVE_SECS` 24 MiB），否则会被 FAT 分配覆盖；
- `bootselect` 扫所有盘/分区，按 `/etc/version` 选最高版本；旧安装提示升级。

**我方取舍**：如果继续以 ISO/虚拟机交付为主，安装器优先级可以降到 P2；但 **GPT 解析 + 稳定分区命名 + 卷标签**值得先做，成本低、对多盘/双系统场景价值高。

### 6.3 devfs

上游把 `/dev` 做成“真 FAT 目录 + 内核虚拟节点”：

- `null/zero/random/full/console/tty0/version/hostname/uptime/meminfo/cpuinfo`；
- 每个磁盘/分区一个节点；
- `fs.c` 在碰 FAT 之前先问 `devfs_in()`，所以 shell、CDE、CE 程序用同一套 `cat/save/ls` 就能读设备；
- 所有文本输出必须**有边界**：`ls /dev` 会用 160 字节缓冲去 `devfs_size()`，无界 `strcpy` 会踩栈（上游在多核 `cpuinfo` 上真踩过）。

**我方建议**：先做最小集 `null/zero/random/console/version/uptime/meminfo`，再做块设备节点；不要复制“`cd /dev/hdN` 即切卷”的隐式语义，应该走显式 mount 表。

---

## 7. P1-2：TCP 重传与多连接

### 7.1 上游怎么做

`src/net.c`：

- `tcp_conn_t conns[TCP_MAX_CONN]`，每槽独立 `srcp/dstp/seq/ack/state/rxbuf`；
- 每次发送记录 `rtx_seq/rtx_len/rtx_flags/rtx_data/rtx_time/rtx_tries`；
- `net_tick()` 每轮检查未 ACK 段：超时则从原序列号重发；
- 超时 `30 << tries`（30 个 10 ms tick = 300 ms 起），最多 5 次，之后 `state=4` 判死链，避免调用者永久挂起；
- 收到纯 ACK 且 `ackno >= rtx_seq + rtx_len` 时释放重传槽。

### 7.2 边界（不要误判为完整 TCP）

- 只接受 `seq == tcp_ack` 的按序数据；乱序直接丢，没有重组队列；
- 没有滑动窗口/拥塞控制，窗口固定 16384；
- 没有 RST 处理、没有 TIME_WAIT、没有服务端 `listen/accept`；
- 4 个连接槽是硬上限，`sock_*` 用 fd 直接索引；
- 重传只针对“已发送未 ACK”，不解决“对端不回 ACK 但连接还活着”的所有场景。

### 7.3 我方落地

我方 `netstack.c` 是单连接、按序、无重传，头部注释明确写 “no retransmission - fine for the local slirp network”。建议：

1. 先抽 `tcp_conn_t` 表，支持 4–8 槽；
2. 加发送记录 + `net_tick()` 重传；
3. 加 ACK 释放与 5 次放弃；
4. 再加乱序缓存/窗口；
5. 网卡先保持 e1000/pcnet，确有硬件需求再加 rtl8139/ne2000。

**验收**：主机侧 `tc netem loss 10%` 或丢包代理下，HTTP 下载仍能完成；4 个并发 socket 互不串；重传次数/放弃次数可统计；断网后调用在有限时间返回错误而不是永久阻塞。

---

## 8. P1-3：驱动模型与 HDA（只列结论，细节见专项报告）

已有专项：`docs/developer/91-上游学习/CatOS-官方版Next-声卡与驱动模型-2026-12-01.md`。这里只保留对“全部学习”有用的判断：

- 上游**没有内核声卡驱动**；音频是用户态 `play.ce` 自带 HDA/ES1371 驱动，自己扫 PCI、映射 MMIO、申请连续 DMA、解 WAV/MP3。
- 内核只提供五组原语：PCI 配置读写、MMIO 映射、VA→PA、stream 文件读、64 KiB 连续 DMA。
- 用户驱动模型是“一进程一驱动 + ≤64 字节 IO 端口 + `/dev` 1 KiB 环形通道 + IRQ 计数轮询”，生命周期能看，但**没有 MMIO/PCI 归属检查，DMA 只有一块共享 arena**，是单用户信任模型。
- HDA 关键坑：GHC 在 BAR+0x08；CORB/RIRB；codec 必须 `pin → connection list → converter` 并写 `SET_CONNECTION_SELECT`；`SET_CONVERTER_STREAM_CHANNEL(0x706)` payload 是 `(tag<<4)|channel`；BDL 128 B 对齐；长度 dword 不置 IOC；LPIB 轮询；QEMU HDA 用 tag 0，真实 codec/VMware 用 tag 1。
- ES1371 关键坑：AC'97 warm reset 起 AC-link 位时钟；SRC RAM 清空、双 DAC 编程后才使能 SRC；codec 写要卡 SRC 安全窗口；DAC1 单基址必须物理连续；环上限 48 KiB；`D1_DEF` 是 DWORD-1；`D1_FRAMES` 高 16 位是 AC'97 帧计数；`SERIAL bit7` 置 1 再清 0 强制重装；VMware 的 ES1371 模型丢弃 PCI bus-master 位，不能 DMA。
- 上游小 bug：`es_pci_cmd` 声明后从未赋值，失败日志永远打印 `PCI cmd=00`，即使 bus master 已开。

**我方建议**：先加内核 HDA backend（复用现有 `snd.c` 的 PCM 接口），不要一上来开放用户态 MMIO/PCI；用户驱动 ABI 必须带 device ownership/capability，DMA 用每设备 bounce buffer 或 IOMMU，不能共享 64 KiB arena。

---

## 9. 只借思路、不搬实现的几个点

### 9.1 fork/COW

值得借：

- 父子共享只读页，写时复制；
- 每物理页引用计数，退出时正确 `page_put`；
- 子进程复制内核栈上的 syscall frame，`eax=0` 作为 fork 返回值。

不要搬：

- 只遍历一个 PDE（依赖 4 MiB 用户窗口）；
- 直接改父进程 PTE 而不锁其他 CPU；
- 多线程进程 fork 的安全语义没有处理。

### 9.2 fd/pipe/信号

值得借：

- 每进程有界 fd 表，0/1/2 固定 stdio；
- `dup2` 的“先关目标再复制”顺序；
- 信号 pending 位图 + 由调度路径统一投递，而不是在任意上下文直接调 handler。

不要搬：

- `ipc_close()` 对 pipe 同时递减 `readers` 和 `writers`，关闭读端也会减写端引用，EOF 语义直接坏；
- `ipc_read()` 文件 fd 永远从文件头读，没有 offset；`ipc_write()` 文件 fd 直接返回 -1；
- `ipc_poll_signals()` 在 PIT 中断里直接调用全局 `sig_handlers[sig]`，handler 是用户函数指针；这等于在 ring0/IRQ 上下文执行用户代码，必须改成“标记 pending + 返回用户态 trampoline”；
- `ipc_kill()` 不做 uid/capability 检查，任何进程能杀任何进程。

### 9.3 同步原语

上游 `src/sync.c` 的 mutex/semaphore 有一个**经典丢失唤醒窗口**：

- `mutex_lock()` CAS 失败后读 `owner`，再 `wq_add()`，再 `proc_block_current()`；
- 如果 owner 在 CAS 失败之后、`wq_add()` 之前 `mutex_unlock()`，unlock 看到等待队列为空，不唤醒；
-  waiter 随后把自己设为 `BLOCKED` 并 `hlt`，永远醒不来。

`sem_wait()` 同样：在 `mutex_unlock(&s->m)` 之后、`proc_block_current()` 之前，`sem_post()` 可能已经 `wq_wake_one()`；wake 发生在 block 之前，`proc_block_current()` 仍无条件睡眠。

**正确做法**：入队、条件复查、睡眠要在同一个临界区（关中断或同一锁）里完成；或者用“wake 计数器/序号”，睡眠前发现 `wake_seq` 已变就直接返回。不要只加 `wq_add` 就睡。

### 9.4 CE 嵌套 exec

值得借 `LIMITS_AND_EXEC_NOTES.md` 的保存/恢复清单：

- 调用者镜像 + BSS；
- 堆空闲链表头 + bump 水位；
- argv/argc 缓冲；
- 内核 ESP / 返回点；
- 镜像缓冲按嵌套层级轮转，不能单层静态缓冲（两层嵌套会互相覆盖，外层恢复时把内存恢复成内层镜像）。

如果我们的 CE 加载器有 `exec` 嵌套，照这张清单逐项核对；没有就不引入。

---

## 10. 代码级坑点总表（移植前必读）

> 这是“历史坑 + 设计缺陷”总表，不表示 `fe617f2` 每一行仍然有 bug；标了位置的条目请先读当前代码再判断。

| # | 位置 | 坑 | 正确做法 |
|---|---|---|---|
| 1 | `src/ahci.c` | `TFD_BUSY=1<<7` | BSY 是 `1<<6`，bit7 是 DRDY |
| 2 | `src/ahci.c` | CI 清零即读 TFD，VMware 返回 0xC0 | 等 CI=0，再等 BSY 落下，只看 ERR/DF |
| 3 | `src/ahci.c` | `port_stop()` 只清 ST | 先 ST→CR=0，再 FRE→FR=0 |
| 4 | `src/ahci.c` | FIS 放命令头 | FIS 在命令表 `CTBA`，PRDT 在 +0x80 |
| 5 | `src/ahci.c` | PRDT DBC 写 +8 | DBC 在 +12，值=字节数-1 |
| 6 | `src/ahci.c` | 只看 PxSIG 选端口 | QEMU 启动前 SIG 无效，DET==3 也候选 |
| 7 | `src/part.c` | `part_scan_disk()` 返回值当 0/-1 | 返回的是分区数量；>0 是成功 |
| 8 | `src/bootselect.c` | 卷从 LBA 1 开始被 `<2` 拒绝 | 合法性允许 LBA 1 |
| 9 | `src/bootselect.c` | 探测后不恢复原盘/原卷 | 保存 `block_cur_disk()` + `fat_part_start()`，结束恢复 |
| 10 | `src/journal.c` | 头结构体 16 字节 | 必须 512 字节整扇区，否则 `block_read` 越界写 |
| 11 | `src/journal.c` | 22 槽当无限事务 | 大批量会 commit/restart，长操作不是原子 |
| 12 | `src/fsck.c` | 递归调用 `fat_iterate()` | 单静态缓冲不可重入，用显式队列 |
| 13 | `src/fat.c` | BPB 扩展字段写 +0x18 | 标准偏移 0x2C/0x30/0x32/0x40/0x42/0x47/0x52 |
| 14 | `src/fat.c` | `format` 丢弃写返回值 | 每笔写判错 + 回读 DBR/FAT 首扇区 |
| 15 | `src/proc.c:375` | fork COW 只走一个 PDE | 地址空间大于 4 MiB/64 位时必须逐级遍历 |
| 16 | `src/proc.c:495` | 线程栈顶贴 `top` | 预留 64 B 给 syscall 取参，否则 ring0 #PF |
| 17 | `src/proc.c:495` | 线程槽与进程槽混用 | 单独 thread 表或预留区间，先筛合法槽 |
| 18 | `src/sync.c:123` | mutex 丢失唤醒 | 入队+复查+睡眠同临界区，或 wake 序号 |
| 19 | `src/sync.c:163` | sem 丢失唤醒 | 同上 |
| 20 | `src/ipc.c:93` | pipe close 同时减 readers/writers | 按 fd 端分别减引用，维护 EOF |
| 21 | `src/ipc.c:225` | IRQ 上下文直接调用户 handler | 只置 pending，用户态 trampoline 投递 |
| 22 | `src/ipc.c:109` | 文件 fd 无 offset | 每 fd 存 offset/权限/打开模式 |
| 23 | `src/ce.c:649` | `mmio_map` 任意物理地址 | 按设备 BAR 白名单 + capability，最好 IOMMU |
| 24 | `src/ce.c:675` | DMA 64 KiB 共享 arena | 每设备独立 bounce buffer/IOMMU，不能共享 |
| 25 | `src/driver.c:69` | 只限 IO 端口，不限 MMIO/PCI | 设备归属表 + 配置空间写白名单 |
| 26 | `src/net.c:2492` | 只支持按序、无窗口 | 先补重传/连接表，再谈窗口/乱序 |
| 27 | `boot/stage2.s` | INT13h AH=42h 一次 128 扇区 | BIOS 上限 127，实战用 120 |
| 28 | `boot/stage2.s` | INT15h AH=87h `CX` 当字节 | `CX` 是字数，字节数/2 |
| 29 | `boot/stage2.s` | GDT 0x20/0x28 留空 | 必须填有效 flat CS/SS 描述符，否则 triple fault |
| 30 | `build/patch_work_iso.py` | ISO 里已有旧 `kernel.bin` 记录 | GRUB 取第一条；就地改写现有记录并断言唯一 |
| 31 | `extapp/playdrv/playdrv_ce.c` | `es_pci_cmd` 从未赋值 | 读回 `PCI_COMMAND` 再打印，别用未初始化变量 |
| 32 | `src/cde.c` | 图形原语裁剪符号错误导致左出屏黑带 | 裁剪矩形先规范化 `x0<x1/y0<y1`，再算宽高 |

---

## 11. 建议的落地顺序（按依赖，不按上游章节）

| 阶段 | 内容 | 依赖 | 预估 |
|---|---|---|---|
| 1 | 线程模型：process/thread 分层、TLS、栈/TLS 回收、线程 syscall | 无 | M |
| 2 | `block` 抽象 + AHCI 读写 + 错误/短路/多端口 | 1 可选；块层独立 | M |
| 3 | FAT 全卷 fsck（只读→`-r`）+ 格式化回读 + dirty 标记 | 2（可先用 ATA） | M |
| 4 | 落盘 undo journal + 崩溃注入测试 | 3 | M |
| 5 | TCP 连接表 + 重传 + ACK 释放 | 无 | S/M |
| 6 | GPT + 稳定分区命名 + 最小 devfs | 2 | S/M |
| 7 | bootselect/安装器/卷标签 | 2、6 | M |
| 8 | HDA 内核 backend；用户驱动 ABI + capability | 音频/驱动专项 | L |
| 9 | SMP per-CPU 调度/锁 | 1、3、8 之后 | L/XL，暂缓 |

**如果只能做三件**：线程模型、AHCI 块层、FAT fsck+journal。这三件分别卡住“并发”“存储”“可靠性”，也是上游笔记里坑最多、最能少走弯路的部分。

---

## 12. 测试与发布纪律

上游值得学的工程习惯：

- `build/qrun.py` 支持 `QRUN_EXTRA` / `QRUN_DRIVE`，同一套脚本跑 IDE/AHCI/SMP 不同组合；
- 无头 QEMU + `screendump` 做 GUI 回归；
- ISO 构建后解析 PVD → 根目录 → `kernel.bin` 的 extent，和 `build/kernel.bin` 做 md5 比对，防止“ISO 里是旧内核”；
- 每个大版本都写“现象 → 根因 → 修法 → 验收”的 NOTES，而不是只写“已支持”。

我方要补的：

- 云主机 worktree 目前没有 `tools/gate_all.sh`，14 道门禁未跑；任何“已通过”只能写“build + 定向 QEMU 探针通过”，不能写“全门禁通过”；
- 新增 AHCI/FAT/线程改动必须有**可重复的 disposable 镜像测试**，不能拿日常启动盘做写测试；
- 发布 ISO 仍按 `D:\CatOs\catos-vX.XX.iso` 命名，SHA256 与构建产物一起记录；ISO 不入库。

---

## 13. 附：上游源码索引

| 主题 | 文件 |
|---|---|
| AHCI / 块层 | `src/ahci.c`、`src/block.c`、`src/ata.c` |
| 分区 / 安装 / 启动选择 | `src/part.c`、`src/install.c`、`src/bootselect.c`、`src/vol.c`、`boot/stage1.s`、`boot/stage2.s` |
| FAT32 / fsck / journal | `src/fat.c`、`src/fsck.c`、`src/journal.c`、`src/recovery.c`、`FAT32_BPB_NOTES.md` |
| 进程 / fork / 线程 | `src/proc.c`、`src/sync.c`、`include/proc.h` |
| fd / pipe / 信号 | `src/ipc.c`、`include/ipc.h` |
| 驱动 / 音频 | `src/driver.c`、`include/driver.h`、`src/ce.c`、`extapp/playdrv/playdrv_ce.c`、`PLAYDRV_NOTES.md` |
| 网络 | `src/net.c`、`PCNET_FIX_NOTES.md` |
| 桌面 / job | `src/cde.c`、`src/job.c`、`CDE_NOTES.md`、`DESKTOP_SHELL_NOTES.md` |
| 构建 / 测试 | `build/qrun.py`、`build/patch_work_iso.py`、`SATA_SMP_NOTES.md` |

---

## 14. 最终判断

上游是一个**诚实但有明显教学简化**的 32 位 OS：它的 AHCI/FAT/引导笔记质量很高，进程/IPC/驱动/安全模型则是“能演示”级别。对我方最有价值的不是“它做了什么”，而是“它在哪些地方踩过坑、哪些边界它自己承认没做”。

按本文 P0 三项推进，能直接补上我方在**并发执行流、块设备、崩溃一致性**上的短板；其余按 P1 逐步吸收，不追求“功能对齐”，只追求“机制正确、验收可重复”。
