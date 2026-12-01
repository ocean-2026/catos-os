# 官方版 CatOS-Next 全面学习报告

> 上游：`Nothing-Left2024/CatOS-Next`（`master`）@ `310e3ee517e7448c823f5042c2d1505da9cdc95e`，Apache-2.0，CDE 0.19 / 网络 v0.19。
> 本仓：发行版，基线 `c3be589`（上一轮全版本萃取的同一基线）。
> 方法：`--depth 1` 浅克隆全文（3.9 MB）+ 十份专题 notes + `src/` 关键实现逐段读；读完已删克隆，**未复制任何源码进本仓**。
> 定位：**读、学、试、记**。不是远端、不 merge、不 cherry-pick；任何借鉴都按我们的契约重写，并过全套门禁。

---

## 0. 结论先行

1. **上游是另一条血缘，不是我们的旧版本。** 它把力气花在"补 Unix 语义"：fork/COW、fd 表、信号、锁与等待队列、undo journal、多用户、AHCI/GPT/USB、用户态驱动。我们把力气花在"GUI 契约与工程门禁"：块树、声明式 ABI、800×600×24、14 道门禁与证据链。两者的"精华"不能互换，只能按能力级借鉴。
2. **最值钱的不是功能，是它把坑写成了判据。** 十份 notes 里每一条都给出"现象 → 根因 → 修法 → 实机验收"，这比新增一个驱动更有复用价值。
3. **工程层最该立刻拿的三样**：用户栈 guard page（我们目前溢出会静默踩堆）、上次启动崩溃落盘（我们只有本次 panic 现场）、AHCI 探测的寄存器/时序修正（直接对应 D4 墙）。
4. **设计层最该拿的是"完成度"而非"窗口系统"**：关窗后的焦点恢复、按下/拖拽锁存清理、任务栏每窗可达、右键上下文与 Rename/Save As 对话框。上游的 CDE 是窗口服务器 + 应用自绘，与我们的块树哲学冲突，**不采纳**。
5. **必须警惕它的"宣传 > 实现"**：README 写"4 条 TCP 并发"，代码是全局单例；README 写 API 2.15，路线图已到 2.21。它自己在 `MODERN_OS_ROADMAP.md §2.3` 列了勘误表——这份自我校准的纪律比结论更值得学。
6. **不引入 GPL/AGPL 的红线不变。** 上游是 Apache-2.0，但"照思路重写"仍是默认姿势；抄一行前先确认许可与 NOTICE。

---

## 1. 两条血缘的坐标系

| 维度 | 官方版 CatOS-Next `310e3ee` | 我们（发行版 `c3be589` / 工作树 `c991f1a`） | 判定 |
|---|---|---|---|
| 代码规模 | `src`+`include` 28,379 行；`extapp` 5,449 行 | `kernel_v25/src`+`include` 40,156 行 | 我们更大，复杂度在 GUI/契约 |
| 位数 / 引导 | i386，Multiboot 1；进保护模式后不回实模式 | i386，Multiboot 1 + 自研 stage1/2 | 同代 |
| 内核栈 | 启动 64 KiB；AP 16 KiB；进程内核栈按槽分配 | **8 KiB/task**（`task.c:124`） | 上游能跑深递归，我们不能——移植任何递归实现前先改栈 |
| 进程模型 | 32 进程槽 + 28 用户线程槽；fork/COW；每进程 4 MiB 私有窗口 | task/thread 分层；spawn/exec；4 MiB image + 512 KiB heap + 128 KiB stack + 4 MiB ext arena | 上游 Unix 语义完整，我们地址空间更大 |
| fd / IO | 每进程 8 fd（0/1/2 stdio）+ 4 槽文件缓冲池 + pipe + dup2 + 信号 | 8 槽文件缓存；`kpipe` + `&` 后台；信号在 `task.c` | 各有半边，语义未统一 |
| 同步 | spinlock/mutex/semaphore/waitqueue + lockdep + kthread | 无公共锁抽象；`netstack.c` 仍注释"内核不可抢占" | **我们的定时炸弹**：一旦开内核抢占，共享静态缓冲先炸 |
| 存储 | AHCI（4 控制器×8 端口、48 位 LBA）/ PIO ATA / RAM 盘 / USB BOT；MBR+EBR+GPT | ATA PIO、LBA28；MBR（把 0xEE 当扩展分区，未解析 GPT）；UHCI HID，无 BOT | 上游存储面明显更宽 |
| 文件系统 | FAT32 LFN + 扇区级 undo journal + fsck + 脏标志；`/cd` ISO9660 | FAT32 LFN + 每项 FAT 写日志（写回优化）+ fsck；无崩溃回滚 | 名词相同，语义不同 |
| 网络 | 4 款网卡 + 自写 ARP/IP/ICMP/UDP/DNS/DHCP/TCP；单连接（README 夸大） | e1000 + TCP + SSH；单连接客户端 + 一个被动连接 | 我们够用，不必铺 4 款 |
| 图形 | 320×200×8，双缓冲 + 脏矩形 + 窗口合成 | 800×600×24，块树 + damage + 软件光标 | 不同代 |
| 桌面 | CDE 0.19，`cde.c` 3,360 行；`desktop.ce` 六源文件 | 块树 GUI，无窗口服务器 | **哲学冲突，不合并** |
| 安全 | `/etc/passwd` FNV-1a 教学哈希；root 门控；32 条审计环；ACL-lite `/etc/perms` | 能力位 + ACL + 前台独占/看门狗 | 我们更工程化 |
| 驱动 | 内核驱动 + **用户可安装驱动**（绑进程、≤8 IO 口、退出撤销、IRQ claim/poll） | 驱动在内核；UHCI HID | 上游的驱动隔离值得研究 |
| 文档 | README + 10 份 notes + MODERN 路线图（含评分卡/勘误） | docs 多，但"结论多、推导少" | 借它的写法 |

一句话：**上游在补"操作系统语义"，我们在补"界面契约与交付纪律"。** 学习它，是拿它的语义地基来补我们的洞，不是把块树改成窗口服务器。

---

## 2. 机制深读

每条按"他们怎么做 / 代码证据 / 为什么有效 / 我们的缺口 / 代价与结论"。

### 2.1 fork + COW：一次 fork 只花 12 页，不是 257 页

**怎么做**：`proc_fork()` 复制父进程描述符 → 新建页目录 → 把父进程用户窗口里每个 present 页**只读共享**给子进程，并在 PTE 上打软件位 `PAGE_COW=0x200`；父进程自己也清掉 `PAGE_RW`；两边任一写入触发 #PF，`proc_handle_cow_fault()` 分配新页、拷贝 4 KiB、恢复可写、`invlpg`、把旧页引用计数减一。子进程的内核栈上复制一份系统调用帧，`eax=0` 作为 fork 的返回值。

**证据**：`src/proc.c:375`（fork）、`:399`（共享循环）、`:444`（COW fault）、`include/paging.h:25`（软件位）、`:103`（注释：12 页 vs 深拷贝 ~257 页）；`forktest.ce` 验证写隔离；`PROC_MAX=32` 是为 fork 子进程扩的槽。

**为什么有效**：fork 的语义是"逻辑上复制"，不是"物理上复制"。把复制推迟到写时，省掉整地址空间分配，也让 fork 在 4 MiB 窗口里可行。
**坑**：父进程也必须失去写权限，否则父写不会触发 #PF；引用计数必须覆盖"进程退出"和"COW 复制"两条路径；页表满/分配失败要能回退到"保持共享"而不是半复制。

**我们的缺口**：无 fork、无 COW、无页引用计数；但已有 VMA 惰性页（mmap anon 首次触达才映射），说明缺页路径不是从零。
**代价与结论**：L。fork 不是孤立特性——它要先有"进程地址空间可复制 / fd 可继承 / 信号可投递"这套语义。**P2：等 fd 表与信号统一之后再评估**；现在只把"COW 软件位 + 父失写 + 引用计数"记进设计库。

### 2.2 同步原语 + lockdep：先有"等"，才谈并发

**怎么做**：`atomic_cas` 之上做 `spinlock`；`mutex` 记录 owner，抢不到就 `wq_add` 进等待队列、`proc_block_current()` 让出、醒来 `wq_remove`；`semaphore` 用 mutex 保护计数；`waitqueue` 是 pid 数组 + wake_one。lockdep 用 `wait_target[pid]` 维护"谁在等谁的锁"，沿链走一圈发现回到自己就报 AB-BA，打印等待图；**只报不自愈**。`kthread_create` 让内核线程与进程同一调度器；`synctest` 跑 20 万次原子计数 + mutex 真争用 + 故意 AB-BA。

**证据**：`src/sync.c:32`（spin）、`:51`（wq）、`:88`（wait_cycle）、`:123`（mutex_lock）、`:159`（sem）、`:239`（selftest）；`include/proc.h:21`（时间片）、`:19`（32 槽）。

**为什么有效**：业余 OS 的并发 bug 多半不是"锁写错"，而是"根本没有等待队列，只能忙等/关中断"。waitqueue 把"睡/醒"变成调度器的第一等公民，后面的 pipe、job、驱动 IRQ 才有地方挂。
**我们的缺口**：没有公共 mutex/semaphore/waitqueue；`netstack.c:623` 明确用"kernel is non-preemptive"来辩护共享静态缓冲；`ssh.c:135` 也是单会话静态状态。这与"内核可抢占"的目标直接冲突。
**代价与结论**：M。**P1：先做 waitqueue + mutex 两件套**（各 ~100 行），lockdep 可选。验收：两线程争用计数器 100 万次精确；1000 轮唤醒无丢失；`netstack` 的共享缓冲改为持锁或改为 per-connection。不要一开始就搬整套 lockdep。

### 2.3 fd 表 + 文件缓冲池 + pipe + 信号：把"进程"变成可组合单元

**怎么做**：每进程 8 个 fd，0/1/2 为 stdio；文件缓冲池 4 槽（多个编辑器不再互相踩数据）；`ipc_pipe` 环形管道、`dup2`、`kill`/`signal` 基础信号；CE ABI 2.16 在**尾部追加** fd/pipe/signal 槽，旧槽位不动。`iptest` 11/11、`iptest_ce.ce` ring3 侧 7/7。

**证据**：README 特性段；`MODERN_OS_ROADMAP.md` Phase 2 ✅；`src/ipc.c` 321 行。

**为什么有效**：fd 是"应用不再各自造 IO 语义"的收敛点；尾部追加是 ABI 兼容的正确姿势（与我们 CE ABI append-only 同源）。
**我们的缺口**：有 8 槽文件缓存与 `kpipe`，但没有"每任务 fd 表"这一层，重定向/管道仍靠任务级约定。
**代价与结论**：L（触及所有文件 API 与 CE ABI）。**P2：等组件契约稳定后做**；先学它的"尾部追加 + 旧槽不变 + ring3 自检"三件套。

### 2.4 扇区级 undo journal：把"半更新"变成"旧状态"

**怎么做**：卷保留区 sector 8..31 划给 journal：8 头（magic/state/count/seq）、9 索引（22 个 LBA）、10..31 旧扇区镜像。元数据写前先 `journal_begin()` 把 state 置 ACTIVE，`journal_write()` 先存旧扇区再写真实扇区，`journal_end(1)` 清头；挂载时若头仍 ACTIVE，就**倒序**回滚（同一扇区后写的旧镜像先恢复）。事务超过 22 槽就分批提交；journal 写失败标记 degraded，写继续但 fsck 仍可用。`fat_mount_at()` 里 **replay 必须在 FAT 缓存之前**。

**证据**：`include/journal.h`（布局与状态机）、`src/journal.c`（rollback 倒序、degraded）、`src/fat.c:1149`（先 replay 再 cache）、`src/fat.c:1212`（format 会清 journal，必须 unmount）。

**为什么有效**：FAT32 的一次元数据更新会同时改 FAT 表和目录项，掉电就可能"簇已分配但目录项没写"。undo journal 把多扇区更新收敛成"要么全做，要么回到旧状态"，fsck 只需处理旧状态。
**坑**：头结构必须占满 512 字节（否则 `block_read` 会越界写坏调用者栈——他们真踩过，表现为 EIP=0x3 的 INVALID OPCODE）；journal 区域自身不能被 journal；format 前必须 unmount。

**我们的缺口**：`fat.c` 有 `fat_journal[]`，但那是"记录改了哪些 FAT 项、flush 时只回写这些扇区"的**写回优化**，不是崩溃一致性；没有"旧扇区镜像 + 挂载回滚"。
**代价与结论**：M。**P1：做开关式原型**，只覆盖 FAT 表项与目录项两条路径，22 槽、超限降级；验收：QEMU 写入中途 `kill -9`，重启挂载自动回滚，`fsck` 干净；小文件写吞吐下降 ≤5%。注意我们 8 KiB 内核栈，回滚循环别写递归。

### 2.5 AHCI：D4 墙的钥匙在"寄存器偏移 + 启动时序"

**怎么做**：`pci_find_class(0x01,0x06,0x01)` → 置 MEM+MASTER → BAR5 必须 `paging_map_mmio()`（否则第一次读寄存器就页错误）→ `GHC.AE=1` → `GHC.RST=1` → 等 RST 清零 → 再 `AE=1` → 读 `PI`，逐端口看 `PxSSTS/PxSIG`，选 `PxSIG==0x0101`，没有就退回 `SSTS.DET==3` → 分配 1 KiB 对齐命令列表、256 B 对齐 FIS 接收区、每槽 256 B 命令表 → `PxCMD.ST=0` 等 `CR=0` → 写 CLB/FB → 清 `PxIS` → `FRE=1` 等 `FR=1` → `ST=1` 等 `CR=1` → `IDENTIFY(0xEC)` 读 words 100..103 取 48 位容量。

**证据**：`SATA_SMP_NOTES.md §1.2–1.4`。关键坑表：
- 寄存器偏移：正确是 `CAP=0x00 / GHC=0x04 / IS=0x08 / PI=0x0C / VS=0x10`；写成 `GHC=0x00/PI=0x04...` 会得到 `pi=0x80000000`、明明 6 口却报"端口 0 不存在"。
- `PxCMD.CR/FR` 是 **bit15/bit14**，不是 bit5/bit6。
- **FIS 不在 32 字节命令头里**：命令表布局 `CFIS(64B)@0 / ACMD(16B)@0x40 / PRDT@0x80`；塞进命令头会永远不完成或数据错乱。
- PRDT 的 `DBC` 是**字节数减一**，22 位上上限 4 MiB → 一次可读 128 扇区（64 KiB）；把上限设成 16 扇区会导致"一读 FAT 就报 No FAT32 volume"。
- QEMU `ich9-ahci` 在端口启动前 `PxSIG=0xFFFFFFFF`，必须按 `SSTS.DET==3` 兜底选口。
- 坏盘连续 4 条命令出错标记不可用，`disk rescan` 重激活；避免每条命令等 1 s 超时 + 软复位。

**为什么有效**：AHCI 的失败大多不是"协议不懂"，而是"偏移/位号/结构体放错位置"这类静默错误；把正确表和症状对照写下来，等于给下一次调试装了路标。
**我们的缺口**：ATA PIO、LBA28；此前实测 `PxTFD=0x130 PxSIG=0x101 DMA 全零`、HBA 不响应，已 deferred。对照上游，症状很像"端口没真正 start / FIS 放错 / 命令表未对齐"。
**代价与结论**：M。**P0：先做只读探测**——按上表修正寄存器与 `ST/FRE/CR/FR` 时序，只发 IDENTIFY，不接管启动盘、不写盘；验收：QEMU `-device ahci` 下 `hwinfo` 打印控制器与盘型号/容量，ATA 启动路径零回归。成功后再谈读写与 48 位 LBA。

### 2.6 MBR + EBR + GPT：别再只认 0xEE

**怎么做**：解析 4 个主分区与 EBR 链；遇到保护性 MBR（0xEE）改读 GPT 头与 128 字节分区项；EFI 系统分区作为 FAT 候选，Windows 基本数据映射 0x07；每个分区暴露 `/dev/ahciNpM`，`disk` 显示 `table: MBR/GPT`，`mount N` 运行时切卷。

**证据**：`src/part.c` 337 行；README"MBR + GPT 分区"段。
**我们的缺口**：`part.c` 只把 `0xEE` 当扩展分区类型，没有 GPT 头/项解析 → 遇到 GPT 盘会误判。
**代价与结论**：M。**P1：只读 GPT 解析**（头 + 128 项 + 类型 GUID 映射），先把分区列出来、能挂 FAT32 ESP；验收：GPT 格式 U 盘镜像 `disk` 显示 `table: GPT` 且能 `mount` 到 ESP。写路径不动。

### 2.7 网络：四驱动是广度，RTO 与 socket 表是深度

**怎么做**：探测顺序 e1000 → rtl8139 → pcnet → ne2000；e1000 MMIO+DMA 环、RTL8139 8 KiB CBR/CAPR、PCnet 32 位描述符 style 2、NE2000 远程 DMA。协议栈自写 ARP/IPv4/ICMP/UDP/DNS/DHCP/TCP；DHCP 广播目标地址不被丢；TCP 4 连接槽、未确认段 300 ms 起指数退避、5 次无 ACK 判死、RST/窗口更新；`sock_*` 按 fd 索引；`curl` 对 200/301/404 都返正文。

**证据**：`src/net.c` 2,586 行；README 网络段。
**必须打的折扣**：`MODERN_OS_ROADMAP.md §2.3` 自己勘误——README 说"4 条并发连接"，代码是全局 `tcp_state` 单例，`sock_*` 只是包装。**别把宣传当实现。**
**我们的缺口**：e1000 + TCP + SSH 已通；单连接客户端 + 一个被动连接（`ssh.c:135` 明说单会话）。
**代价与结论**：M（4 驱动）但收益低——我们只需要 e1000/VMXNET3 与一个 fallback。**P2：只借 RTO 状态机与 socket 表结构**；不铺四款驱动。真要做多连接，先有 fd 表。

### 2.8 用户态驱动：把"驱动崩溃"关进进程

**怎么做**：`driver_register_builtin` 内置表 + `drv_register` 用户注册；驱动绑定一个进程，授予 **≤8 个 IO 端口**，进程退出即撤销；`/etc/drivers.conf` + `drvinstall/drvuninstall/drvconf` 做开关机自启；`drv_attach/drv_push/drv_pull` 让驱动发布 `/dev/<name>` 数据通道；IRQ 用 `drv_irq_claim/poll/release`，`irq_dispatch` 在 EOI 后计数、驱动 poll 取走，**中断上下文不碰用户态**；`irqtest/irqstat` 自检。

**证据**：`src/driver.c` 535 行；Phase 9/9b/9c/9d 全绿（`t_phase9*.py`）。
**为什么有效**：把"驱动"从"内核里一段不可信代码"变成"有 IO 权限边界的进程"，崩溃只死驱动，不蓝屏；IRQ 的"EOI 后计数 + 轮询取走"避开了在中断上下文里做用户态唤醒。
**我们的缺口**：驱动在内核；我们的能力模型（capability）其实比它的"≤8 个 IO 口"更通用，但还没有"驱动进程"这一层。
**代价与结论**：XL。**P2：只做设计研究**——把"驱动进程 + IO 口授予 + 退出撤销 + IRQ 计数转发"四件事写成契约草案，等 capability 总线稳定再评估。现在动会撕开整个设备层。

### 2.9 后台作业 job：慢命令不冻结桌面

**怎么做**：每个被窗口启动的程序配一个进程 + 两条管道；`job_t` 里是**固定数组**（out 8 KiB、in 1 KiB 环），启动不会因堆碎片失败；`cde_job_start/shell` 立即返回，`cde_job_read/state` 在 GUI 事件循环里非阻塞收输出与退出码，`cde_job_write` 送 stdin；管道满则丢弃并记 `dropped`，不阻塞 UI。终端里 `run calc.ce` 可交互，`ps/ping/format` 走 `/bin/sh.ce` 后台跑。

**证据**：`src/job.c`；`include/job.h`（`JOB_MAX=4`）；`DESKTOP_SHELL_NOTES.md §6`。
**为什么有效**：GUI 线程最怕同步等待子进程。把"启动/读/写/状态"拆成四个非阻塞动作，事件循环永远不被子进程拖住。
**我们的缺口**：已有 `kpipe` 与 `&` 后台，但没有"每窗口 job 记录 + 退出码 + 丢弃计数 + 非阻塞状态机"。
**代价与结论**：M。**P1：在终端窗口做 per-window job**；验收：`ping`/`format` 在终端跑时桌面仍 60 fps，输出超限显示"已丢弃 N 字节"，关窗能回收进程与管道。

### 2.10 用户栈 guard page：溢出要"报错"，不要"踩堆"

**怎么做**：用户栈 32 KiB，栈顶 `0x2388000`，栈底下方留**一个不映射页** `USER_GUARD_PAGE`；栈溢出触发 #PF，异常处理识别为 `STACK OVERFLOW` 并只杀进程。线程栈另在 `0x2388000..0x23FF000` 的 slack 里每槽 16 KiB，互不重叠。

**证据**：`include/paging.h:45-60`；Phase 3a `t_phase3.py` 5/5。
**我们的缺口**：用户栈 128 KiB（`0x21e0000..0x2200000`），堆到 `0x2180000`，中间 384 KiB **全是空闲可写**；溢出不会立刻 fault，会先踩空闲区、再踩堆。VMA 有"下溢 guard page"，但主栈没有。
**代价与结论**：S。**P0：在 `0x21d0000..0x21e0000` 放一个不映射页**（不动现有栈/堆布局），页错误路径加 `cr2` 落在 guard 区间 → 打印 `STACK OVERFLOW`、杀任务、shell 存活。验收：递归 CE 程序 100 次，每次都是明确诊断、无堆破坏、无二次 fault。

### 2.11 BSOD 符号化与 klog：崩溃现场要能"跨重启"

**怎么做**：0–31 向量全分发；内核异常全屏蓝屏，显示 STOP 码、异常名、CR2、寄存器、`函数+偏移` 符号化 EIP（`build/gen_ksym.py` 生成表），并镜像 COM1；用户态异常只杀进程。内核日志环 + 落盘 `/var/log/klog`：`dmesg` 看本次，`dmesg -p` 看上次（含上次 fault/panic）；`/var/log/state` 脏标志在非正常关机后告警。

**证据**：`src/bsod.c`、`src/ksym.c`、`src/klog.c`；Phase 5a `t_phase5.py` 15/15。
**我们的现状**：有 panic 现场、`faultinfo`、`symtab.inc`（符号化能力已在），但**没有"上次启动的崩溃"持久化**；`serial_log.c` 只是串口日志。
**代价与结论**：S。**P0：复用现有 faultinfo 结构，落一条固定记录 + 脏标志**；开机读一次、打印一次、清标志；验收：人为 panic → 重启 → 横幅显示上次 fault 的 vec/eip/函数+偏移，且只显示一次；正常关机不告警。

### 2.12 启动选择 / live-installed / 空盘建卷 / 写后回读

**怎么做**：开机扫描所有分区，找 `/bin/sh.ce` 判定"已安装"，读 `/etc/version` 与内核版本比较，旧安装提示升级；找不到盘就 16 MiB RAM 盘 + FAT32 + 装 `/bin` 进 live；只有"LBA0 没有 0x55AA"的真空白盘才自动 format；`format` 每个写入检查返回值并回读 DBR/FAT 首扇区，失败输出 `format: FAILED - <原因>`；挂载惰性 `fs_ensure_mounted()`；`/bin` 用 FNV-1a 清单，版本未变不重写，文件名不一致就删掉重建成 LFN。

**证据**：README；`src/bootselect.c`；`src/builtin_apps.c`；`FAT32_BPB_NOTES.md`。
**为什么有效**：把"安装/升级/首次启动"从"文档步骤"变成"系统自检"，用户不会因为旧 ISO 配新 `/bin` 而崩。
**我们的缺口**：ISO 是 live 形态；install 的磁盘引导路径尚在推进（I1）；`format`/`fat_mkfs` 有，但"失败原因枚举 + 写后回读 + 版本比较"未成套。
**代价与结论**：S–M。**P0/P1：把"扫描已装分区 + 版本比较 + 写后回读 + 失败原因"做成 install 的自检口径**；不要照搬"7 秒刻意放慢"的启动页（我们有启动耗时指标）。

---

## 3. 设计层：CDE 与块树，学完成度不学架构

### 3.1 上游 CDE 的完成度清单（可逐项对照我们的 GUI）

- 蓝绿壁纸、四图标、四色旗 Start + 弹出菜单（↑↓/Enter/Esc）、每窗口任务栏按钮、时钟。
- 窗口标题栏/最小化/最大化/关闭/缩放/拖动/置顶；双击标题栏最大化/还原；最大化禁止拖动/缩放；还原失败保持最大化（原子性）。
- 菜单 `&` 加速键、Alt+字母、方向键；8×12 紧凑字库 + 12 px 度量；长文本 `..` 截断。
- My Computer：File/Go 菜单、路径规范化、可进 `/dev`；Terminal：GUI 命令 + shell 转发 + `run/edit/reboot/shutdown` + 历史 + `>`/`>>`；Editor：Ctrl+S、新文件 Save As 对话框；文件管理器 Rename… + 右键上下文菜单。
- 双击 `.ce`：控制台程序分配终端窗口（它就是 stdin/stdout）；图形程序由内核托管到窗口（独立进程、崩溃不拖垮桌面、画面按窗口缩放）。

**该拿的**：Rename/Save As/右键菜单/双击标题栏/任务栏每窗可达/关窗后焦点恢复——这些是"完成度"，与窗口服务器无关。
**不该拿的**：应用直接调用 `cde_*` 图元自绘、窗口服务器合成、guest 表面缩放。我们的块树要求"应用不画像素、只描述块"，这套会直接破坏契约与 14 道门禁。

### 3.2 三个真 bug 的判例（可直接映射到块树）

1. **关窗空指针**：`cde_win_close()` 清了 `drag_win`/`focus_widget`，漏了 `press_widget`/`scroll_drag`；如果程序在 `MOUSE_DOWN` 回调里关掉自己，松开鼠标时 release 分支拿到已死控件 → 内核崩溃。修法：关窗清全部锁存器 + release 分支双重防御。
   → 我们的等价风险：**块在指针捕获期间被销毁**（例如按钮点击后立即切换页面）。所有 capture/press/drag 状态必须在块销毁时统一清理，并在事件分发处校验目标块仍存活。
2. **关窗/最小化后打字丢失**：`focus_topmost()` 只置 `focused`，没把 edit 控件设为焦点；关掉当前窗口后下一个窗口高亮但打字没反应。修法：抽 `autofocus_edit()` 共用。
   → 我们的等价风险：**焦点恢复只恢复容器、不恢复可输入块**。关闭/隐藏后应选下一个"可聚焦"块（输入框优先），而不是第一个块。
3. **任务栏按钮倒挂**：按"剩余窗口数"分摊宽度 + `if (bw<24) continue`，靠后的窗口分到宽按钮，靠前的（含最小化）没有按钮，无法恢复。修法：等宽、下限 18 px，保证每窗可达。
   → 我们的等价风险：**用"剩余数量"做布局分配**。任何"剩余/逐次递减"的分配都要保证每个条目 ≥ 可点击下限，且有兜底可达路径。

另有一个纯图形判例：`gfx_hline/vline/fill_rect` 在坐标越过左/上边界时把裁剪量写成 `w += clip_x0 - x`（应为 `-=`）。窗口完全在屏内时永不触发，允许窗口出屏后才暴露：负 x 让宽度**变大**，整条屏被涂黑。→ 我们的 damage/clip 代码需要**负坐标模糊测试**（窗口拖出屏、块部分越界），不能只测屏内。

### 3.3 "有意不做"清单的方法论

上游 0.19 明确列了三件"高风险、本轮不碰"：Alt+Tab 全局切换（guest 与桌面共享状态，输入归属刚修好）、Esc 语义（唯一键盘关机途径）、以及某些焦点路由改动。这不是偷懒，是**把风险写进交付**：知道哪里会回归，就不在收尾轮动它。
→ 我们的版本收尾也应有一节"本轮明确不做 + 原因 + 何时再做"，比"待办列表"更能防止返工。

---

## 4. 工程判例：七个可以直接查我们自己的坑

### 4.1 FAT32 BPB：标准偏移只有一个版本

上游曾把整个扩展 BPB 写到 `+0x18`，CatOS 自己读写自洽，但 7-Zip/Windows/Linux/GRUB 全部拒绝挂载；更糟的是 `0x40..0x4B` 不是空位（drive number / boot signature / volume id / label），写"兼容副本"会把标准字段覆盖成垃圾。

正确偏移：`0x0B` bytes/sector、`0x0D` sectors/cluster、`0x0E` reserved、`0x10` FATs、`0x11` root entries=0、`0x15` media、`0x1C` hidden、`0x20` total32、`0x24` fatsz32、`0x2C` **root_cluster**、`0x30` FSInfo、`0x32` backup boot、`0x40` drive number、`0x42` **0x29**、`0x47` label、`0x52` **"FAT32"**。
挂载必须先读 `0x2C`，簇号不合理才回退历史副本 `0x44`；反过来会把 Windows/Linux 卷读错（`0x44` 落在 volume id 中间，很容易被当成"看起来合法"的簇号）。format 写序：清 3..31 → 写 FSInfo(1) 与备份(7) → 读回主 DBR 写到 6（旧实现先写备份再清零，把备份抹了）。`bpb_repair` 可在挂载后就地修旧卷，不用重装。
验证：**用 7-Zip 列分区镜像**（不是整盘镜像，7-Zip 不会下钻 MBR）。

→ 行动：拿这张表逐字段审计我们的 `fat_mkfs`/mount；加一个宿主侧验证脚本（7-Zip 或 Linux `mount -t vfat` 读分区镜像）。这是"能不能被别的系统读"的底线，优先级高于任何新特性。

### 4.2 中断桩：压栈顺序与段选择子

上游遇到两个真 bug：桩先压 error 再压 vector，内存低→高是 `vector, err, eip...`，而 `frame_t` 把 `err` 放前面，导致处理器读到 vector=0、误报 #0；以及中断门用 `0x08` 而不是当前 CS `0x10`，跳转时二次 #GP，永远进不了 ISR。
→ 行动：对照我们的 ISR 桩与 `frame_t` 定义，写一个"故意 #DE / #PF / #GP"的自检，确认向量号、err、eip 三者位置正确；门描述符的选择子与 GDT 当前 CS 一致。

### 4.3 工具链：剥尾 NUL 会毁掉二进制

`read_file()` 为文本编辑剥掉尾随 NUL，结果把 `.o` 的 code 末尾 0 字节也剥了，`ld` 的边界校验立刻失败（`need=271`，文件正好 271 字节）。修法：`read_file(path,size,binary)`，源码传 0、`.o` 传 1。
另一个认知坑：`CTO1` 是**对象文件**魔数，`CE01` 才是可执行；nasm 输出必须再过 ld。
→ 行动：审计我们的工具链读文件路径，凡二进制一律不剥 NUL；在文档里写清 `CTO1`/`CE01` 的区别，避免下次把 `.o` 当 `.ce` 调试。

### 4.4 AHCI 症状对照表

| 现象 | 根因 |
|---|---|
| `pi=0x80000000`、6 口却报端口 0 不存在 | 寄存器偏移整体错位（CAP/GHC/IS/PI/VS） |
| `port_start` 一直失败 | `CMD_CR/FR` 用了 bit5/bit6，实际 bit15/bit14 |
| 端口起来但读盘失败 | FIS/PRDT 塞进 32 字节命令头，没放命令表 |
| 一读 FAT 就 "No FAT32 volume" | 单次读 128 扇区，驱动上限错设 16 |
| `PxSIG=0xFFFFFFFF` 但 `SSTS.DET=3` | QEMU 端口启动前不填 SIG，需按 DET 兜底 |

→ 行动：把这张表贴进 `docs/`，下次 D4 复现时逐行排除，不要从头猜。

### 4.5 图形裁剪的符号错误

`w += clip_x0 - x` 应为 `w -= ...`；屏内永不触发，出屏才炸。→ 我们的 damage/裁剪测试必须包含负坐标与部分越界；单元测试直接对 `clip` 函数喂 `x=-100`。

### 4.6 文档漂移要自己勘误

上游 README 说"TCP 4 连接"，代码单例；README 说 API 2.15，路线图已 2.21；ROADMAP 说 `netstack.c`，文件不存在。他们在 `MODERN_OS_ROADMAP.md §2.3` 列了"文档说法 / 代码事实"对照表，并把 ROADMAP 降级为历史摘要。
→ 行动：我们的 docs 每个关键页加"核对 commit / 日期"，发版前跑一遍"文档声称 vs 代码事实"清单；发现漂移就写进勘误节，而不是悄悄改。

### 4.7 "无法验证的改动不启用"

上游 SMP 做完了 AP 唤醒、独立栈、计数，但**调度器仍 UP-only**，因为单核测试环境无法验证多核调度；`cpu` 命令直接显示这一限制。这与我们的证据文化同源：**能跑不等于能验证，不能验证就不上线**。
→ 行动：任何"看起来能跑"的并发/多核改动，先定义可重复的验证场景；没有场景就停在开关后面。

---

## 5. 采纳矩阵

| # | 项 | 价值 | 代价 | 风险 | 优先级 | 验收口径 |
|---|---|---|---|---|---|---|
| 1 | 用户栈 guard page + STACK OVERFLOW 诊断 | 高（防静默踩堆） | S | 低 | **P0** | 递归 CE 100 次均明确诊断，shell 存活，堆无破坏 |
| 2 | 上次启动崩溃落盘（klog/脏标志） | 高（跨重启可诊断） | S | 低 | **P0** | panic→重启显示一次上次 fault；正常关机不告警 |
| 3 | AHCI 只读探测（寄存器/时序修正） | 高（D4 墙） | M | 中 | **P0** | QEMU AHCI 下打印控制器+盘型号/容量，ATA 启动零回归 |
| 4 | FAT32 BPB 标准偏移审计 + 宿主侧验证 | 高（互操作底线） | S | 低 | **P0** | 7-Zip / Linux 能列我们 format 出的分区 |
| 5 | 扇区级 undo journal（开关式） | 高（崩溃一致性） | M | 中 | P1 | 写入中 kill -9，重启自动回滚，fsck 干净，吞吐降 ≤5% |
| 6 | GPT 只读解析 | 中高（新盘兼容） | M | 低 | P1 | GPT 镜像 `disk` 显示 GPT 并挂 ESP |
| 7 | 终端 per-window job（非阻塞 + 丢弃计数） | 中高（GUI 不冻结） | M | 中 | P1 | 慢命令运行时桌面 60 fps，关窗回收 |
| 8 | waitqueue + mutex 最小集 | 高（为抢占铺路） | M | 中 | P1 | 100 万次计数精确；1000 轮无丢唤醒 |
| 9 | 中断桩/选择子自检 | 中（防二次 fault） | S | 低 | P1 | #DE/#PF/#GP 三向量位置正确 |
| 10 | USB BOT 大容量存储（复用现有 UHCI） | 中（U 盘安装/取数） | L | 中 | P2 | `usb` 列盘、`disk` 可见、只读 `cat` 成功 |
| 11 | fork + COW | 高（Unix 语义） | L | 高 | P2 | 先决：fd 表 + 信号统一；forktest 写隔离 |
| 12 | 用户态驱动模型 | 高（隔离） | XL | 高 | P2 | 先出契约草案，不动设备层 |
| 13 | 四网卡驱动 | 低（我们只需 e1000/fallback） | M | 低 | 不做 | — |
| 14 | CDE 窗口服务器 / 应用自绘 | 负（破坏块树契约） | — | — | **不做** | — |
| 15 | FNV-1a 口令 / 8 进程槽 / 单例 TCP 冒充并发 | 负（教学妥协） | — | — | **不做** | — |

---

## 6. 如果只做三件

1. **栈 guard page**（半天）：把"溢出"从"随机踩堆"变成"明确诊断"，投入最小、收益最直接。
2. **上次启动崩溃落盘**（半天到一天）：我们已经有现场结构，只差"写一次、读一次、清一次"。
3. **AHCI 只读探测**（一到两天）：D4 是路线图上最硬的墙，上游把偏移、位号、结构体位置、兜底条件都写成了表；先只读 IDENTIFY，风险可控。

**两个"等前提"**：
- fork/COW 等 **fd 表 + 信号**统一（否则 fork 出来的子进程没有可继承的 IO 语义）。
- 用户态驱动等 **capability 总线**稳定（否则 IO 口授予与撤销没有统一裁决点）。

---

## 7. 未完成与边界（如实）

- 未逐行读完 `cde.c`（3,360 行）、`shell.c`（2,864 行）、`net.c`（2,586 行）；只读了结构与关键路径，GUI 细节以 notes 的判例为主。
- **未实机跑上游 ISO**：本报告的所有上游行为来自源码 + notes，不是运行观测；AHCI 结论需在我们自己的 QEMU 上复验。
- fork/COW、journal、GPT、USB BOT 均**未做原型**；代价是估算，不是实测工时。
- 未审计我们的 `fat_mkfs` 是否逐字段符合 4.1 的表；未跑 7-Zip 验证。这是下一步第一件要补的证据。
- 上游 `310e3ee` 之后可能已有新提交；本轮以该 sha 为准，未追 master 漂移。

---

## 8. 证据索引

| 主题 | 上游文件/位置 |
|---|---|
| fork/COW | `src/proc.c:375,399,444`；`include/paging.h:25,45` |
| 同步/lockdep | `src/sync.c:32,51,88,123,159,239`；`include/proc.h:19,21` |
| fd/pipe/信号 | `src/ipc.c`；`MODERN_OS_ROADMAP.md` Phase 2 |
| journal | `include/journal.h`；`src/journal.c`；`src/fat.c:1149,1212` |
| AHCI | `SATA_SMP_NOTES.md §1`；`src/ahci.c` 702 行 |
| GPT/分区 | `src/part.c` 337 行 |
| 网络 | `src/net.c` 2,586 行；`MODERN_OS_ROADMAP.md §2.3`（勘误） |
| 用户态驱动 | `src/driver.c` 535 行；Phase 9/9b/9c/9d |
| job | `src/job.c`；`include/job.h`；`DESKTOP_SHELL_NOTES.md §6` |
| 栈 guard | `include/paging.h:45-60`；Phase 3a |
| BSOD/klog | `src/bsod.c`；`src/ksym.c`；`src/klog.c`；Phase 5a |
| 启动选择 | `src/bootselect.c`；`src/builtin_apps.c` |
| BPB | `FAT32_BPB_NOTES.md` |
| 中断桩 | `GCC_CRASH_FIX_NOTES.md` |
| 工具链 | `GCC_CRASH_FIX_NOTES.md §9` |
| 桌面判例 | `DESKTOP_SHELL_NOTES.md §11`；`CDE_NOTES.md §18` |

复跑（读完即删，不入仓）：

```sh
git clone --depth 1 https://github.com/Nothing-Left2024/CatOS-Next /tmp/CatOS-Next
git -C /tmp/CatOS-Next rev-parse HEAD   # 310e3ee...
rm -rf /tmp/CatOS-Next
```
