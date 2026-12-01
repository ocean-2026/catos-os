# 上游学习笔记（官方版 CatOS-Next）

> 我们的仓库是**发行版**，官方版是 `Nothing-Left2024/CatOS-Next`（`master`）。这里记录"上游怎么做、我们怎么对应、值不值得试"，供能力级借鉴；**不用于合并**。
> 每条格式：`[上游 sha][机制]要点 / 我们的对应或缺口 / 结论`。

## 2026-12-01 首批侦察（上游 `310e3ee`，Apache-2.0）

- `[310e3ee][块设备] AHCI 多控制器 + 每端口一盘 + 48 位 LBA + 4 MiB PRD + COMRESET 冷盘唤醒 + disk rescan 热插拔` / 我们是 ATA PIO、LBA28（128 GiB 上限），D4 AHCI 曾实测 `PxTFD=0x130 PxSIG=0x101 DMA 全零`、HBA 不响应而 deferred / **结论：暂不试**，但上游的探测与复位顺序可作将来启用 AHCI 的实施脚本。
- `[310e3ee][进程] fork + COW（共享只读页，#PF 复制私有副本，引用计数保证退出一致）` / 我们只有 spawn/wait + 任务级重定向，无 fork / **结论：记档**。要做需先解决页目录复制与引用计数，代价大；先观察上游 `forktest.ce` 的验证方式再评估。
- `[310e3ee][同步] spinlock/mutex/semaphore/waitqueue + kthread 统一调度 + lockdep 报 AB-BA` / 我们无 SMP、无内核线程抽象 / **结论：部分可借**——异步 IO（音频/网络）若需要等待队列，可先搬 waitqueue 的极简形态，不必整套 lockdep。
- `[310e3ee][文件] 每进程 fd 表（0/1/2 stdio，8 槽）+ 文件缓冲池 4 槽 + ipc_pipe 环 + dup2 + 信号` / 我们的管道是任务级重定向（已有事件驱动阻塞优化，34 MB/s）/ **结论：记档**。fd 抽象是"应用不再各自造 IO 语义"的关键，适合在组件契约之后评估。
- `[310e3ee][可靠性] 扇区级 undo journal（保留区存旧扇区，挂载时回滚未提交事务）+ fsck 只读检查/`-r` 回收泄漏簇 + `/var/log/state` 脏标志` / 我们已有脏扇区增量写 + 挂载自检，无 journal 回滚 / **结论：值得试**，代价是每次元数据写多一次旧扇区保存；先在小文件写入路径做开关式原型，别全盘铺开。
- `[310e3ee][可观测] 内核日志环 + 落盘 `/var/log/klog`，`dmesg` 看本次与上次启动（含上次 fault）` / 我们有 panic 元数据 + `faultinfo`，但"上次启动的崩溃"未持久化 / **结论：低成本高价值**，可复用现有 faultinfo 结构，开机读一次落盘记录。
- `[310e3ee][运行模式] 无盘 live-cd 自动 16 MiB RAM 盘并装 `/bin`；有已装盘则扫描分区进入，并比较 `/etc/version` 提示升级` / 我们的 ISO 是 live 形态，install（I1）尚无磁盘引导路径 / **结论：直接关联 I1 验收**——"扫描已安装分区 + 版本比较"可作为 install 完成后的自检口径。
- `[310e3ee][安装] 空盘自动建卷（仅无 0x55AA 的真空白盘）、`format` 逐写校验并回读、失败原因明说（NTFS/exFAT/无引导记录…）` / 我们的 `format`/`fat_mkfs` 有，但 install 尚未做 / **结论：照口径**：先打印计划 + 显式确认 + 写后回读，禁止静默截断 >128 GiB。
- `[310e3ee][输入] PS/2 鼠标 IRQ12 中断采集 + 轮询兜底，键鼠共享 8042 不互饿；软件光标最上层合成` / 我们已有软件光标与离屏缓冲合成 / **结论：可对照**我们的鼠标路径是否也有"中断 + 轮询"双保险。
- `[310e3ee][工程笔记] 每个坑一篇 notes：GCC 崩溃、SATA/SMP、FAT32 BPB、HDD 引导、limits/exec、鼠标 CE 版本、PCNET` / 我们对应 `docs/history.md` + `docs/CatOS-内核问题清单.md` / **结论：借结构**——我们的条目偏"结论"，上游偏"为什么这样修"，可在新增条目补一段推导。
- `[310e3ee][启动体验] 文本启动画面 + 块字母 logo + 逐阶段百分比进度（刻意放慢）` / 我们启动信息在串口与图形切换之间，无统一启动页 / **结论：品牌线的自然下一步**，但不得牺牲启动耗时指标（基线开机 792 ms/350 ms）。

## 复跑命令

```sh
git ls-remote https://github.com/Nothing-Left2024/CatOS-Next
git clone --depth 1 https://github.com/Nothing-Left2024/CatOS-Next /tmp/CatOS-Next
```

读完删除 `/tmp/CatOS-Next`，不要把上游源码带进本仓。
