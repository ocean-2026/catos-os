# 上游学习笔记（官方版 CatOS-Next）

> 我们的仓库是**发行版**，官方版是 `Nothing-Left2024/CatOS-Next`（`master`）。这里记录"上游怎么做、我们怎么对应、值不值得试"，供能力级借鉴；**不用于合并**。
> 每条格式：`[上游 sha][机制]要点 / 我们的对应或缺口 / 结论`。

## 2026-12-01 首批侦察（上游 `310e3ee`，Apache-2.0）

- `[310e3ee][块设备] AHCI 多控制器 + 每端口一盘 + 48 位 LBA + 4 MiB PRD + COMRESET 冷盘唤醒 + disk rescan 热插拔` / 我们是 ATA PIO、LBA28（128 GiB 上限），D4 AHCI 曾实测 `PxTFD=0x130 PxSIG=0x101 DMA 全零`、HBA 不响应而 deferred / **旧判断：暂不试；2026-12-01 二轮已改为“只读探测已完成、块层待做”，见文末二轮全量。**
- `[310e3ee][进程] fork + COW（共享只读页，#PF 复制私有副本，引用计数保证退出一致）` / 我们只有 spawn/wait + 任务级重定向，无 fork / **结论：记档**。要做需先解决页目录复制与引用计数，代价大；先观察上游 `forktest.ce` 的验证方式再评估。
- `[310e3ee][同步] spinlock/mutex/semaphore/waitqueue + kthread 统一调度 + lockdep 报 AB-BA` / 我们无 SMP、无内核线程抽象 / **结论：部分可借**——异步 IO（音频/网络）若需要等待队列，可先搬 waitqueue 的极简形态，不必整套 lockdep。
- `[310e3ee][文件] 每进程 fd 表（0/1/2 stdio，8 槽）+ 文件缓冲池 4 槽 + ipc_pipe 环 + dup2 + 信号` / 我们的管道是任务级重定向（已有事件驱动阻塞优化，34 MB/s）/ **结论：记档**。fd 抽象是"应用不再各自造 IO 语义"的关键，适合在组件契约之后评估。
- `[310e3ee][可靠性] 扇区级 undo journal（保留区存旧扇区，挂载时回滚未提交事务）+ fsck 只读检查/`-r` 回收泄漏簇 + `/var/log/state` 脏标志` / 我们已有脏扇区增量写 + 挂载自检，无 journal 回滚 / **结论：值得试**，代价是每次元数据写多一次旧扇区保存；先在小文件写入路径做开关式原型，别全盘铺开。
- `[310e3ee][可观测] 内核日志环 + 落盘 `/var/log/klog`，`dmesg` 看本次与上次启动（含上次 fault）` / 我们有 panic 元数据 + `faultinfo`，但"上次启动的崩溃"未持久化 / **结论：低成本高价值**，可复用现有 faultinfo 结构，开机读一次落盘记录。
- `[310e3ee][运行模式] 无盘 live-cd 自动 16 MiB RAM 盘并装 `/bin`；有已装盘则扫描分区进入，并比较 `/etc/version` 提示升级` / 我们的 ISO 是 live 形态，install（I1）尚无磁盘引导路径 / **结论：直接关联 I1 验收**——"扫描已安装分区 + 版本比较"可作为 install 完成后的自检口径。
- `[310e3ee][安装] 空盘自动建卷（仅无 0x55AA 的真空白盘）、`format` 逐写校验并回读、失败原因明说（NTFS/exFAT/无引导记录…）` / 我们的 `format`/`fat_mkfs` 有，但 install 尚未做 / **结论：照口径**：先打印计划 + 显式确认 + 写后回读，禁止静默截断 >128 GiB。
- `[310e3ee][输入] PS/2 鼠标 IRQ12 中断采集 + 轮询兜底，键鼠共享 8042 不互饿；软件光标最上层合成` / 我们已有软件光标与离屏缓冲合成 / **结论：可对照**我们的鼠标路径是否也有"中断 + 轮询"双保险。
- `[310e3ee][工程笔记] 每个坑一篇 notes：GCC 崩溃、SATA/SMP、FAT32 BPB、HDD 引导、limits/exec、鼠标 CE 版本、PCNET` / 我们对应 `docs/developer/92-经验与判例/history.md` + `docs/developer/92-经验与判例/CatOS-内核问题清单.md` / **结论：借结构**——我们的条目偏"结论"，上游偏"为什么这样修"，可在新增条目补一段推导。
- `[310e3ee][启动体验] 文本启动画面 + 块字母 logo + 逐阶段百分比进度（刻意放慢）` / 我们启动信息在串口与图形切换之间，无统一启动页 / **结论：品牌线的自然下一步**，但不得牺牲启动耗时指标（基线开机 792 ms/350 ms）。

## 2026-12-01 全面学习（同一 sha `310e3ee`，代码级；并修正首批的优先级判断）

> 规模坐标：上游 `src`+`include` 28,379 行、`extapp` 5,449 行；我们 `kernel_v25` 40,156 行。上游内核栈 64 KiB / AP 16 KiB，我们 8 KiB/task；上游 32 进程槽 + 4 MiB 私有窗口，我们 4 MiB image + 512 KiB heap + 128 KiB stack + 4 MiB ext arena。
> 本轮读完十份 notes 与关键实现，**修正首批三条判断**：AHCI 由"暂不试"改为"先只读探测"；同步由"部分可借"改为"waitqueue+mutex P1"；fork 由"记档"明确为"等 fd 表/信号统一后的 P2"。

- `[310e3ee][AHCI 细节]` 寄存器正确偏移 `CAP=0x00/GHC=0x04/IS=0x08/PI=0x0C/VS=0x10`；`PxCMD.CR/FR` 是 **bit15/bit14**；FIS 必须在命令表 `CTBA`（`CFIS@0 / ACMD@0x40 / PRDT@0x80`），不能塞进 32 字节命令头；PRDT `DBC=字节数-1`，22 位上限 4 MiB，一次可读 128 扇区；QEMU 端口启动前 `PxSIG=0xFFFFFFFF`，须按 `SSTS.DET==3` 兜底。 / 我们 D4 实测 `PxTFD=0x130 PxSIG=0x101 DMA 全零`，症状与"端口未真正 start / 结构体放错"高度吻合。 / **结论：升级为 P0 只读探测**——只发 IDENTIFY，不接管启动盘；验收 `hwinfo` 打印控制器+型号/容量且 ATA 启动零回归。

- `[310e3ee][fork/COW]` 父进程共享页时自己也要清 `PAGE_RW`，双方 PTE 打软件位 `PAGE_COW=0x200`；写触发 #PF 后分配新页、拷贝、恢复可写、`invlpg`、旧页引用减一；子进程内核栈复制系统调用帧且 `eax=0`；单次 fork 约 12 页 vs 深拷贝 ~257 页，`PROC_MAX` 为 fork 扩到 32。 / 我们无 fork/COW/页引用计数，但已有 VMA 惰性页，缺页路径不是从零。 / **结论：P2**，先决是 fd 表与信号统一；只记"父失写 + 软件位 + 引用计数"三条设计要点。

- `[310e3ee][同步]` `mutex` 记 owner，抢不到就进 `waitqueue` 阻塞让出；`lockdep` 用 `wait_target[pid]` 维护等待图，沿链回到自己即报 AB-BA，**只报不自愈**；`synctest` 20 万次原子计数 + mutex 真争用。 / 我们无公共锁抽象，`netstack.c:623`、`ssh.c:135` 仍以"内核不可抢占"辩护共享静态缓冲。 / **结论：P1 先做 waitqueue+mutex 两件套**，lockdep 可选；否则一旦开内核抢占，网络静态缓冲是第一批炸点。

- `[310e3ee][journal]` 保留区 8..31：8 头（magic/state/count/seq）、9 索引（22 个 LBA）、10..31 旧扇区；`begin→write(先存旧再写真)→end(commit 清头)`；挂载时头仍 ACTIVE 就**倒序**回滚；超 22 槽分批提交，写失败标 degraded；replay 必须早于 FAT 缓存。头结构必须占满 512 字节（否则 `block_read` 越界写坏调用者栈，曾表现为 EIP=0x3 的 INVALID OPCODE）。 / 我们的 `fat_journal[]` 是"改哪些项、flush 只回写这些扇区"的写回优化，**不是崩溃回滚**。 / **结论：P1 开关式原型**，只覆盖 FAT 表项与目录项；验收：写入中 kill -9，重启自动回滚、fsck 干净、吞吐降 ≤5%。

- `[310e3ee][可观测]` 内核日志环 + 落盘 `/var/log/klog`，`dmesg` 本次、`dmesg -p` 上次（含上次 fault/panic）；`/var/log/state` 脏标志非正常关机告警；BSOD 打印 STOP/异常名/CR2/寄存器/`函数+偏移` 符号化 EIP 并镜像 COM1。 / 我们有 panic 现场、`faultinfo`、`symtab.inc`，缺"上次启动"的持久化；`serial_log.c` 只是串口。 / **结论：P0**，复用现有结构落一条固定记录 + 脏标志，开机读一次、打印一次、清一次。

- `[310e3ee][栈]` 用户栈 32 KiB，栈底下方留一个不映射的 guard page，溢出触发 #PF 并识别为 STACK OVERFLOW，只杀进程；线程栈另在 slack 区每槽 16 KiB。 / 我们用户栈 128 KiB（`0x21e0000..0x2200000`），堆到 `0x2180000`，中间 384 KiB 空闲可写——溢出会先踩空闲区再踩堆；VMA 有下溢 guard，主栈没有。 / **结论：P0**，在 `0x21d0000..0x21e0000` 放一页不映射，页错误路径判 guard 区间；验收递归 CE 100 次均明确诊断、堆无破坏。

- `[310e3ee][分区]` MBR 4 主分区 + EBR 链；保护性 MBR（0xEE）改读 GPT 头与 128 字节项，EFI 系统分区作 FAT 候选、Windows 基本数据映射 0x07；`disk` 显示 `table: MBR/GPT`，`mount N` 运行时切卷。 / 我们 `part.c` 只把 0xEE 当扩展分区类型，未解析 GPT，遇 GPT 盘会误判。 / **结论：P1 只读 GPT 解析**，先列分区、能挂 FAT32 ESP，写路径不动。

- `[310e3ee][用户态驱动]` `drv_register` 绑定进程、授予 ≤8 个 IO 端口、退出撤销；`/etc/drivers.conf` + `drvinstall/drvuninstall/drvconf` 自启；`drv_attach/drv_push/drv_pull` 发布 `/dev/<name>` 通道；IRQ 用 `drv_irq_claim/poll/release`，`irq_dispatch` 在 EOI 后计数、驱动 poll 取走，中断上下文不碰用户态。 / 我们驱动在内核，capability 比"≤8 IO 口"更通用，但没有"驱动进程"这一层。 / **结论：P2 只做契约研究**，等 capability 总线稳定；现在动会撕开整个设备层。

- `[310e3ee][job]` 每窗口程序一进程 + 两管道；`job_t` 用固定数组（out 8 KiB、in 1 KiB 环），启动不因堆碎片失败；`start/shell` 立即返回，`read/state` 非阻塞，`write` 送 stdin；管道满丢弃并记 `dropped`；`JOB_MAX=4`。 / 我们有 `kpipe` 与 `&` 后台，无 per-window job 记录、退出码、丢弃计数。 / **结论：P1 在终端窗口落地**；验收慢命令运行时桌面 60 fps、关窗能回收进程与管道。

- `[310e3ee][网络勘误]` 上游 README 称"4 条 TCP 并发"，代码是全局 `tcp_state` 单例，`sock_*` 只是包装；其 `MODERN_OS_ROADMAP.md §2.3` 自己列了这条勘误。RTO 设计可借：未确认段 300 ms 起指数退避、5 次无 ACK 判死、RST/窗口更新。 / 我们 e1000+TCP+SSH 已通，单连接客户端 + 一个被动连接。 / **结论：只借 RTO 状态机与 socket 表结构**，不铺四款驱动；真做多连接先有 fd 表。

- `[310e3ee][FAT32 BPB]` 标准偏移唯一：`0x2C` root_cluster、`0x30` FSInfo、`0x32` backup boot、`0x42`=0x29、`0x47` label、`0x52`="FAT32"；`0x44` 的历史副本落在 volume id 中间，挂载必须先读 0x2C，簇号不合理才回退；format 写序：清 3..31 → 写 FSInfo(1)/备份(7) → 读回主 DBR 写 6（旧实现先写备份再清零，把备份抹了）；`bpb_repair` 可就地修旧卷；验证用 7-Zip 列**分区镜像**（不是整盘）。 / 我们未按此表逐字段审计 `fat_mkfs`。 / **结论：P0 审计 + 宿主侧验证脚本**，这是"别的系统能否读我们卷"的底线。

- `[310e3ee][中断桩/工具链]` 桩先压 error 再压 vector，内存低→高是 `vector,err,eip`，`frame_t` 顺序写反会误报 #0；中断门选择子须用当前 CS `0x10`，用 `0x08` 会二次 #GP 永远进不了 ISR。工具链 `read_file()` 无条件剥尾 NUL 会截短二进制 `.o`，`ld` 报 `need=271`；`CTO1` 是对象文件魔数，`CE01` 才是可执行。 / 我们需对照 ISR 桩与 `frame_t`，并审计工具链二进制读路径。 / **结论：P1 自检**——故意 #DE/#PF/#GP 三向量位置正确；二进制读一律不剥 NUL。

- `[310e3ee][桌面判例]` 关窗必须清 `press_widget`/`scroll_drag` 等全部锁存器，否则在 MOUSE_DOWN 回调里关自己会在 release 分支拿已死控件而崩；关窗/最小化后要抽 `autofocus_edit()` 把焦点给可输入控件；任务栏按"剩余窗口数"分摊宽度会让靠前窗口无按钮，须等宽且下限 18 px；`gfx_hline/vline/fill_rect` 越左/上边界时裁剪量误写 `+=`（应 `-=`），窗口出屏才暴露、负 x 让宽度变大整屏涂黑。 / 我们的块树有等价风险：块在指针捕获期间销毁、焦点只恢复容器、用剩余数量做布局、damage/clip 负坐标未测。 / **结论：P0 测试**——块销毁清 capture/press/drag；焦点恢复选可输入块；布局保证每项可达；clip 喂负坐标。

- `[310e3ee][USB]` `usb.c` 712 行：UHCI 主机控制器 + USB 大容量存储 Bulk-Only Transport + SCSI，轮询无中断，每个 LUN 变成块设备，`format/ls/installer` 直接可用；EHCI/xHCI 只探测不驱动并明说。 / 我们已有 UHCI + HID 键盘（v2.26），无 BOT；底座可复用。 / **结论：P2 只读 BOT**，`usb` 列盘、`disk` 可见、只读 `cat` 成功；不碰启动盘。

- `[310e3ee][验证哲学]` SMP 做完了 AP 唤醒/独立栈/计数，但调度器仍 UP-only，因为单核环境无法验证多核调度，`cpu` 命令直接显示限制；文档与代码漂移（README 4 连接/API 2.15 vs 实际单例/2.21）被单列勘误表。 / 我们的证据文化同源，但 docs 缺"核对 commit/日期"。 / **结论：照做**——任何"能跑但无法验证"的并发/多核改动停在开关后；docs 关键页标核对基线，发版前跑"文档声称 vs 代码事实"清单。

## 2026-12-01 二轮全量（上游 `fe617f2`，以总报告为准）

> 本轮不再逐条抄源码，结论收口到 `docs/developer/91-上游学习/CatOS-上游Next-全部可学清单-2026-12-01.md`（450 行）与 `docs/developer/91-上游学习/CatOS-官方版Next-声卡与驱动模型-2026-12-01.md`。下面只记**对旧判断的修正**和**设备特定**，避免下轮拿旧口径开工。

- **AHCI 从“暂不试”改为“只读探测已完成”**：`feat/upstream-p0` `fd01e1e`/`eeb7287` 已 IDENTIFY 出型号/容量；修正 `GHC=0x04`、`AE→RST→AE`、`ST` 前 `FRE/FR`、FIS 放 `CTBA`、PRDT `DBC` 在 +12。**块层读写仍未接**，启动盘仍 ATA PIO；下一步是 `block` 抽象 + AHCI 后端。
- **线程模型升级为 P0**：上游进程/线程共用 `proc_t`、`tgid` 分组、独立内核栈/用户栈、栈顶留 64B 给 syscall 取参；线程退出回收栈/TLS。我们任务 #13 正在做 process/thread 分层 + TLS + 可抢占，别重复造。
- **journal/fsck 仍是我们缺口**：上游 `fsck` 是全卷位图（lost/cross-link/loop + `-r` 回收），我们是内存态 FAT 条目日志 + 目录树检查；**没有落盘回滚**。先只读全卷 fsck，再做开关式 undo journal。
- **TCP 只借 RTO，不借“4 连接”**：上游 README 说 4 条并发，代码是全局 `tcp_state` 单例，其 roadmap 自列勘误；RTO 300ms 起指数退避、5 次无 ACK 判死、RST/窗口更新可借。真多连接先有 fd 表。
- **GPT/bootselect/devfs 是 install 的前置参照**：保护性 MBR 0xEE→GPT 头/备份头、EFI 分区当 FAT 候选、`/dev` 虚拟节点、install 写后回读；我们 I1 仍缺磁盘引导路径，别先写安装器。
- **HDA/驱动模型**：先内核 HDA backend（CORB/RIRB、tag 0/1、pin→connection list→converter），再谈用户态驱动；上游 `drv_register` + ≤8 IO 口 + `/dev/<name>` + IRQ claim/poll/release 可学，但必须加 capability/IOMMU 边界，禁止无 capability 直接映射 MMIO/PCI。
- **明确不学**：固定 4 MiB/单 PDE COW；全局 fd + IRQ 里直接调用户信号 handler；AP 只跑 idle 的 SMP；无 capability 的用户驱动；CDE 320×200 桌面。理由与反例见总报告 §“不要学”。

### 设备特定（禁止一般化）

- **【设备特定·VMware ES1371】** VMware 模型丢弃 PCI bus-master 位，不能 DMA；QEMU ES1370 无此行为，不能断言真实 ES1371 不支持 DMA。
- **【设备特定·VMware AK4531】** ES1371 在 VMware 下无声的根因是 AK4531 codec 未解静音；QEMU 无此模型，必须 VMware 真机调。
- **【设备特定·QEMU ich9-ahci】** 端口启动前 `PxSIG` 可能 `0xFFFFFFFF`，选端口要允许 `SSTS.DET==3` 兜底。
- **【设备特定·VMware SATA `15ad:07e0`】** VMware 先清 `PxCI` 再写状态 FIS，CI 清零瞬间 `PxTFD` 可能读 `0xC0`；必须等 BSY 落下。
- **【设备特定·QEMU HDA】** QEMU codec stream tag 0；真实 codec/VMware 常用 tag 1。
- **【设备特定·BIOS INT13/INT15】** `INT13h AH=42h` 单次最多 127 扇区（实战 120）；`INT15h AH=87h` 的 `CX` 是字数；GDT 0x20/0x28 必须有效。仅 BIOS/CSM。



```sh
git ls-remote https://github.com/Nothing-Left2024/CatOS-Next
git clone --depth 1 https://github.com/Nothing-Left2024/CatOS-Next /tmp/CatOS-Next
```

读完删除 `/tmp/CatOS-Next`，不要把上游源码带进本仓。

## 双仓库关注记录

> 规则见 `AGENTS.md §0.1` 第 7 条：每轮开工/收尾至少核对一次；无变化就记“无变化”。

| 日期 | 我们 `ocean-2026/catos-os` main | 上游 `Nothing-Left2024/CatOS-Next` master | 结论 |
|---|---|---|---|
| 2026-12-01 | `89e7ab3` | `fe617f2` | 二轮全量基线 |
| 2026-12-01（三轮） | `98e68c9` | `a97096b` | 上游 Phase 18 安装分流/双 ISO；我方完成文档四类整理、Logo 入库、根目录旧构建归档 |
| 2026-12-02（四轮） | `14255ee` | `d6cc8d3` | 上游 5 提交：主题绘制原语（圆角/抖动渐变/棋盘阴影）、安装向导 5 步、Setup 菜单项、ATA 多盘 + `bootselect_probe_all`、PATH/env；我方交付桌面原型两版 `9eb7d29` |
| 2026-12-05（收束） | `1a53b89` | `c55c84b` | 上游 8 提交，集中在字体/TTF（`58106bf`/`9409fac`/`8820ff3`）与真彩 32bpp（`889bac8`/`c55c84b`），另有 `$?`+`&&`/`\|\|` 链式执行（`077fd14`）、桌面图标配置；我方判定见 [上游增量-c55c84b-2026-12-05.md](上游增量-c55c84b-2026-12-05.md)：现在只值得动 shell 链式执行与 bpp 双变量分离 |

## 2026-12-01 三轮增量（上游 `a97096b`：Phase 18 安装分流 / 双 ISO）

> 范围：`a97096b`（`Phase 18: 安装分流（开机安装向导 / 启动选择 / 双 ISO）`），10 文件 +418/-5。以下按“机制 / 我们的对应 / 结论”记，不复制源码。

- `[a97096b][启动模式]` 从 multiboot cmdline 解析 `catos_mode=auto|setup|boot|live`：`auto` 未装→安装向导、已装→启动选择；`setup` 直进安装；`boot` 硬盘 stage1/stage2 一行提示直进系统；`live` 直进 shell（开发/救援）。解析在 `kernel_main` 早期，cmdline 位无效/未知值回退 `AUTO`；`bootmode_parse()` 末尾打 `klog_add("BOOT", ...)`。
- `[a97096b][安装向导]` 文本面板复用 `install_run()`；`ENTER` 开始安装、`ESC` 不安装继续 live；安装完成/取消/无显示三态都回 shell，**任何取消都有可恢复退路**。安装完成提示“重启后硬盘直进 CatOS，live 仍可用”。
- `[a97096b][启动选择]` `BOOTSEL_MAX=4` 但当前只显示 `bootselect_probe()` 返回的最新卷（注释明说“不改进 contract 就做不到多卷”）；`ENTER` 启动、`ESC` 回 live；硬盘 boot 模式不弹菜单，避免“开机再选一次”。
- `[a97096b][双 ISO]` `build/patch_grub_mode.py` 对 ISO 内 `grub.cfg` 做**等长字节替换**：`catos.iso=auto`（发布）、`dev.iso=live`（开发/回归），不碰 ISO 目录记录；`qrun.py` 默认 `dev.iso`，21 个回归不受影响。
- `[a97096b][坑]` `kernel.bin` 自身含 `catos_mode=` 导致补丁误判“已打”；新 cfg 比旧长 1 字节；`klog` 在 `klog_init` 前调用会丢；`kb_getkey()` 的 Enter 是 `'\n'(10)` 不是 13；`dmesg` 只写屏幕不写串口；QEMU 到菜单约 60 s，按键要轮询等菜单。
- `[a97096b][验证]` `t_phase18.py` 9/9；回归 21/21、0 FAIL。

**对我们的结论**：这是 **I1（安装/磁盘引导）** 的直接参照，不是现在就能抄的代码。可借三条：(1) 启动模式用 cmdline 显式分流，默认 `auto`，未知值回退；(2) 安装向导/启动菜单都保留 `ESC → live` 退路；(3) 发布 ISO 与开发 ISO 用同一镜像、只改引导参数。**先决条件**仍是我们缺的 `bootselect`/GPT/devfs/install 写后回读；在 I1 拍板前只登记 J13，不动内核启动路径。

## 2026-12-02 四轮增量（上游 `d6cc8d3`：主题绘制 / 安装向导 / 多盘 / PATH）

> 上游 5 个新提交（`a97096b..d6cc8d3`，18 文件 +1453/-138）。以下只记"机制 / 我们的对应 / 值不值得试"。

### 一、`[26f4afe][无 alpha 的近似绘制]` —— 与本轮 G2 原型直接对位

- 三个新原语在 `src/gfx.c:912-1000`（`include/gfx.h:67-75`）：
  - `gfx_fill_round_rect(x,y,w,h,r,c)` / `gfx_round_rect`：**不用逐像素距离场**，只对 4 个角按行算 `dx = r - isqrt(r²-dy²)` 的内缩量，再画 `w-2*dx` 长的水平带；`r` 先夹到 `min(w,h)/2`，`r<=0` 直接回落方角。
  - `gfx_vgradient(x,y,w,h,top,bot)`：16 色没有混合，按行算 `lvl = j*8/(h-1)`，前两行纯 `top`、后两行纯 `bot`、中间用 `((i/2)%4) < lvl-1` 的 2px 交替段做抖动；`gfx_vgradient_round` 复用同一套 `dx`，让标题栏上圆角与窗体一致。
  - `gfx_shadow(x,y,w,h)`：窗口外沿 2px 棋盘格填黑（`i = (j&1); i += 2`），靠视觉补全成柔和投影。
- 主题结构在 `src/cde.c:246-251`：`cde_theme_t { 半径, 标题上色, 标题下色, 非激活色, 渐变开关, 阴影开关 }`，`classic(0 直角) / modern(3 圆角+蓝→青) / dark`；`paint_win_frame` 全走主题，`classic` 分支保留原逻辑保证不回归。`shell` 的 `theme [name]` 可列出/切换，内核态主题被 CE 进程共享。
- **我们的对应**：我们 24bpp 帧缓冲其实能真混色，但合成路径是整块 blit、没有逐像素原子，所以"抖动/棋盘"不是唯一解而是**降级解**。真正值钱的是它的三点工程判断：(1) 圆角用 isqrt 内缩，成本 O(r·w)，不建遮罩位图；(2) 半径夹取与 `r<=0` 回落，避免小控件上圆角把内容吃光；(3) 主题化只换参数、保留原分支，切换不回归。
- **结论**：值得试，但**不要抄抖动**。我们要做的是给 `compose.c` 的画布通道补"圆角命中 + 单色预混"两条能力，再让 `tokens.c` 的 `corner_radius` 有消费点（现在 App custom 档无消费点，只有 calm 走 SQ5）。登记 J14。

### 二、`[0099668 + d9a11cc][安装向导步骤化 + Setup 入口]`

- `src/install.c` 把原来的单面板拆成 5 步：Welcome → License → Disk → Options → Confirm，再走进度与完成页；每步独立按键处理，`build/png_small.py` 负责把截图缩成小图做证据。
- `src/bootmode.c` 在启动菜单里加 `CatOS Setup`（重装/修复入口），与"启动已装系统"并列。
- **我们的对应**：I1 现在只有"文字问答 + 写盘"的计划，没有分步状态机；上游这套"步骤化 + 每步可回退 + Setup 与 Boot 并列"正好是 I1 的形态参照。**但**它依赖 `bootmode`/`bootselect` 那套已装分区扫描，我们的阻塞点（磁盘引导路径）不变。
- **结论**：形态可借，代码不可借；J13 里补一句"向导按 5 步状态机切分，每步 ESC 回退到上一步而不是直接退出"。

### 三、`[1f354b0][ATA 多设备 + 多卷 bootselect]`

- `src/ata.c` 从"只认主盘"扩到多设备枚举（`include/ata.h` 加设备表）；`src/bootselect.c:45-65` 新增 `bootselect_probe_all()`，自行保存/恢复 `block_cur_disk()`，逐盘 `part_scan_disk()` 再取分区。
- 注释里记了两个真坑，跟我们问题清单同构：**"两块盘都装了 CatOS 时旧实现永远只显示第二块"**（探测只返回最新卷），以及 **`part_scan_disk()` 返回的是分区数量、不是 0/-1**（当成布尔判失败会把每块有效盘都跳过）。
- **我们的对应**：`ata.c` 是单设备 + LBA28；多盘枚举对我们价值在 install 选盘（I1 要先能列出候选盘）。第二个坑我们已记过同类（判 0/-1），可直接引用为判例。
- **结论**：等 I1 时一起做；现在只把"探测函数必须返回数量而非布尔、必须保存/恢复当前盘游标"两条写进 I1 的验收项。登记 J15。

### 四、`[d6cc8d3][PATH / 环境变量 / /etc/profile]`

- `src/shell.c:149` 起加 `export N=V`，命令查找走 PATH 而非硬编码 `/bin`；启动时读 `/etc/profile`；`src/install.c` 顺带在装完后写一份默认 profile。
- 注释口径是"类 Unix 环境"，与上游一贯的 shell 能力路线一致。
- **我们的对应**：我们 shell 命令表是编译期静态表（`cmdtab`），没有 PATH 概念，CE 程序靠 `apps.list` + `/bin` 直取。做 PATH 的前提是**有环境变量存储**（进程级 env），我们连 `env` 都没有。
- **结论**：优先级低。真要做，应先有"进程环境块 + `/etc/profile` 解析 + 失败回退默认"，否则只是把硬编码换个地方。登记 J16，P3。

**四轮总体**：最有价值的是 26f4afe 的三条绘制判断（圆角内缩 / 半径夹取 / 主题参数化 + 保留原分支），它直接决定我们"G2 提案能不能在不引入 alpha 管线的前提下落地"；其余三条都挂在 I1 与 shell 能力线上，不改变当前批次顺序。

## 五轮（2026-12-14，上游 master `c55c84b`，自 `310e3ee` 以来 15+ 提交）

- [`889bac8`/`c55c84b`] **真彩 32bpp 打通**：先把遍历-写像素路径改成"内核算颜色、出口按 bpp 落字节"，再切 VBE 32bpp；qrun 用 VMware SVGA 才出真彩，默认仍 8bpp 兼容旧机。
  - 我们的对应：已是 32bpp `gfx24`/`bochs`，但**出口只有画布通道**、调色板/量化在 `paint.c`；可借的是"同一绘制内核、多 bpp 出口"的抽象，防止以后接 VBE 时再抄一套绘制。
  - 结论：架构上我们更干净，不必学其两套路径；但其 `c55c84b` 的**逐 bpp 落字节函数表**可作 `cvchan` 出口扩展参考。P3。
- [`58106bf`/`9409fac`/`8820ff3`] **TTF 字体管线**：自写 TTF 解析（去掉 512 KiB 上限，2.4 MB 现代字体可载）、`scale 16.6` 定点归零、轮廓展开状态机修字形错位、`/etc/font.cfg` + `fontview.ce`/`fontset.ce` 预览与切换。
  - 我们的对应：`render_font.c` 只有 8×16 ASCII + 汉字位图，字号四档（8/16/24/32）。**这是最有价值的一条**：我们要的"好看"目前卡在字库，位图放大必糊。
  - 代价：TTF 解析要吃 ~2 MB 堆 + 轮廓光栅化（贝塞尔采样 + 扫描线填充）要进 `.text` 几 KB、渲染一字符几十 µs；我们 8 KiB 栈 + 大数组不进 `.bss` 的红线意味着必须**流式解析 + 逐字形缓存**，不能整字体载入内存。
  - 结论：登记 J17，P2（排在 P5 收口后）：先做只读 `font.cfg` + 单字号 TTF 字形缓存，验收看 pixel 门字形组与帧耗时。**不要**抄其"整文件载入"。
- [`d6cc8d3`] 类 Unix 环境 PATH/`/etc/profile` 见上节四轮条目（J16）。
- [`1f354b0`/`d9a11cc`/`0099668`/`a97096b`] **安装向导 + 多盘检测 + 启动菜单 Setup 项**：Welcome/License/Disk/Options/Confirm 五步 + 进度 + 完成页；ATA 多设备枚举后启动菜单列出所有 CatOS 盘；双 ISO 分流。
  - 我们的对应：§11.2 说"ISO 只作安装介质"，但我们**还没有安装器**（MBR 只有分区表）。上游这四步是我们 T-2026-12-10-30..33 的现成形态参考，尤其"仅对无 0x55AA 的真空白盘自动建卷、`format` 逐写回读校验"。
  - 结论：形态可借、代码不抄（其 bootloader 是自写两段式，我们走 GRUB）。登记 I 线，优先级高于 TTF。


## 六轮（2026-12-14 21:20）：同源断代确认 + 三条真短板

### 一、同源结论（推翻此前"无共同祖先"的说法）

- 上游 `Nothing-Left2024/CatOS-Next` 于 **2026-11-29 建仓**，全部 30 个提交都在 11-29 之后，首个提交已是 `Phase 7 状态明示`——不可能是一个从零开始的起点。
- 我们 **2026-10-30** 的首个提交 `ae0ee2d2`（CatOS v2.5: track sources, add cc.ce compiler）中，以下六份文件与上游 `master` **同路径、同 blob 哈希（逐字节相同）**：
  `extapp/hello.c`、`extapp/calc.c`、`extapp/demo.c`、`extapp/netinfo.c`、`extapp/sysinfo.c`、`include/rtc.h`
- 六份文件在两边**都已各自演化**（当前字节数不同），符合"同一祖先、双线分叉"。
- **口径修正**：commit 图无交点 = 祖先未公开，不代表代码无关联。台账与汇报中禁止再用"无共同祖先"表述。

### 二、规模与重心

| 维度 | 我们 | 上游 |
|---|---|---|
| C/H 代码 | 119,955 行 / 311 文件 | 42,522 行 / 154 文件 |
| 提交 | 1,865 | 30 |
| 重心 | GUI 应用层、自举工具链、门禁工程化 | 硬件驱动纵深、安装器形态 |

十域实现密度对照（grep 命中，衡量实现面非质量）：我们 8 组领先，上游 2 组领先（SMP、网络），2 组接近（USB、存储）。

### 三、三条真短板（上游有、我们缺或弱）

1. **SMP 起核基础设施**。上游有 `boot/smp_tramp.s`、`boot/smp_tramp_blob.s`、`boot/smp_tramp.ld`，AP 能被拉起跑 idle；其文档亦明示"调度器 UP-only"。我方 `smp_|apic_|ap_start|lapic` 73 处/10 文件，但**起核路径是否可达未证**。
2. **网络实测**。上游自述已实测 `curl` 通 baidu.com，驱动栈 537 处；我方 415 处、36 文件更分散，**缺本轮实测证据**。
3. **音频解码**。我方 `ac97|hda|es1371` 829 处（驱动厚），但 `mp3|wave_out` 仅 3 处——**驱动有、解码没有**；上游有 HDA/ES1371 + MP3/WAV 播放。

### 四、处置

- 三条短板各开一线：`smp-uplift` / `audio-codec` / `net-proof`（排队）。
- 上游 `boot/smp_tramp.s` 与 AHCI 那 16 个文件按"**对照读、不抄袭**"处理：读形态省时间，代码仍自写。
- 我方领先面（浏览器/Canvas/PNG、单文件 `cc.ce` 三级自举）继续加固，不在本轮动。
