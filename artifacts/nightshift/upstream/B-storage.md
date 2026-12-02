# B · AHCI/块层 + FAT32 崩溃一致性 —— 上游 CatOS-Next 只读分析

- 上游基线：`/home/user/work/catos-next`，HEAD `fe617f2`（只读，未做任何修改）
- 对照本仓：`/home/user/work/catos-os/kernel_v25`
- 分析维度：块设备抽象与后端调度、AHCI 驱动（探测/复位/命令/错误恢复/热插拔）、FAT32 BPB 兼容性、mkfs 写后校验、全卷一致性检查（fsck）、扇区级 undo journal、崩溃 dirty 标记
- 差异性质判定口径：
  - **A 上游确实更优**：上游解决了 v25 未覆盖的真实能力缺口，或在同一问题上有可验证的健壮性差距；
  - **B 只是另一种实现**：两侧目标相同、能力等价，只是数据结构/流程不同，上游仅有注释或错误传播层面的小优；
  - **C 不适用 v25 边界**：上游机制服务的场景（多后端、热插拔、大容量 DMA 等）不在 v25 当前冻结边界内。
- 设备特定标签：【设备特定·QEMU ich9-ahci】【设备特定·VMware SATA 15ad:07e0】
- 约束：本文不建议重开任何 v25 冻结项；所有 adopt 结论均指进入下一版本移植候选，不在 v25 冻结线内开工。

---

### B.1 统一块设备抽象表与后端优先级调度

- 上游证据：`src/block.c:29-37`（`bdev_t` 表，kind/hw/sectors/kind_name）；`src/block.c:104-107`（`block_add_disk`）；`src/block.c:115-133`（`block_init`：先 AHCI 枚举，无盘才回退 legacy PIO ATA）；`src/block.c:150-182`（按 kind 分发到 ahci/ata/ram/usb 的 `block_read_disk`/`block_write_disk`）；`src/block.c:184-189`（上层无参 `block_read`/`block_write` 走当前盘）；`include/block.h:7`（`BLOCK_MAX_DISKS = 8`）
- 上游做法：所有存储后端登记进同一张小表，上层（分区解析、FAT）只面对参数无关的 `block_read/write`；后端优先级为 AHCI → ATA（PIO 回退）→ USB MSC → RAM disk，分区扫描可逐盘 peek MBR 而不扰动已挂载卷。代价是多一层间接与一张 8 槽位表，代码量明显高于直调驱动。
- 本仓现状：无对应抽象层（grep `block_add_disk`/`block_read_disk`/`block_write_disk` 无命中；`kernel_v25/src/` 下无 `block.c`）。FAT 路径直接调 ATA 驱动：`kernel_v25/src/fat.c:76`（`cur_drive = V()->d_drive`）、`fat.c:163`/`173`/`212`/`222`/`294`/`304`（`ata_read`/`ata_write` 直连）；多盘枚举仅见 `kernel_v25/src/part.c:28`（`ata_drive_count()`）。
- 差异性质：**A 上游确实更优**（在多后端目标下：统一分发、可替换后端、上层与驱动解耦）；但其中"USB/RAM 后端"部分对 v25 当前单盘 PIO 边界属 **C 不适用 v25 边界**。
- 可移植性与风险：纯软件抽象，不直接写盘；移植时需先把现有 `ata_read/ata_write` 挂成一个后端，再让 FAT 改走 `block_*`。风险点在第二阶段（FAT 调用点替换），需 disposable 镜像做挂载/读写回归；QEMU 与 VMware 上同一套抽象无设备差异。
- 预估工作量：8–12 人时（建表 + 分发 + 挂接现有 ATA 后端 + FAT 调用点切换 + 回归）。
- 对应 14 件：无。
- 结论：defer。设计更优，但 v25 单盘 PIO 边界不被阻塞；抽象层随 D4/J2 块层读写改造一并落地更合算，单独先抽一层收益有限。

### B.2 多盘选择、命名与按身份查找

- 上游证据：`src/block.c:204`（`block_disk_count`）；`src/block.c:206-212`（`block_select_disk`，AHCI 端口随选口重选）；`src/block.c:221-232`（`hdN` 命名）；`src/block.c:234-263`（`block_find_disk`：支持裸数字、`hdN`、`<kind><hw>` 三种写法）；`src/block.c:216-219`（按索引取容量）
- 上游做法：命令行/上层可用盘号或后端名定位盘，选中时对 AHCI 端口做 `ahci_select_port`；盘表保留每盘的后端私有索引，便于跨 rescan 按身份找回当前盘。代价是命名解析要兼容三种输入形式。
- 本仓现状：部分对应（IDE 槽位多盘），但无统一命名/查找层。`kernel_v25/src/ata.c:202`（`ata_drive_count`）、`ata.c:203`（`ata_drive_sectors`）；`kernel_v25/src/part.c:28` 遍历槽位；shell 侧挂载用 `hd<d>p<e>` 规格（`kernel_v25/src/shell.c:6916-6929`），未见到通用 `block_find_disk` 等价物（grep `find_disk` 无命中）。
- 差异性质：**B 只是另一种实现**。v25 以 IDE 通道/设备槽位枚举多盘，上游以通用 bdev 表枚举；对 v25 的 IDE 多盘场景能力等价。上游额外提供的 `<kind><hw>` 命名是通用性收益，不构成能力缺口。
- 可移植性与风险：低风险；若未来随 B.1 引入块层表，命名/查找是顺带产物，无需单独移植。
- 预估工作量：3–5 人时（依附 B.1）。
- 对应 14 件：无。
- 结论：reject（独立移植）。等价实现，无独立收益；随 B.1 defer 项附带即可。

### B.3 `disk rescan` 热插拔与死端口恢复

- 上游证据：`src/block.c:265-302`（`block_rescan`：记住当前盘身份，重建 AHCI 表项，保留 USB/RAM，按身份回选当前盘）；`src/ahci.c:503-512`（`ahci_rescan`：只重试尚未 `usable` 的槽位，`rebuild_enum` 重建枚举）；`src/ahci.c:449`（`errs = 0`，rescan 清死端口计数）；命令入口 `src/shell.c:374-401`（`disk rescan`）
- 上游做法：轮询式重新探测端口，新插入磁盘可在不重启情况下入表；已经失败的端口被复位重探，连续失败被短路的端口也能借 rescan 复活。代价是每次 rescan 要遍历全部槽位并重复 bring-up 流程。
- 本仓现状：无对应实现（grep `rescan` 在 `kernel_v25/src/` 与 shell 命令表无命中；AHCI 侧 `probe_port` 为一次性探测，`kernel_v25/src/ahci.c:227-295`）。
- 差异性质：**A 上游确实更优**（具备热插拔/死盘恢复能力）；但热插拔场景在 v25 的固定 VM 磁盘边界内属 **C 不适用 v25 边界**。
- 可移植性与风险：需要先有 B.1 块层表与 AHCI 读写路径；rescan 会触发端口重新 COMRESET/IDENTIFY，必须在 disposable 镜像上验证，避免对已有挂载卷误重建。【设备特定·QEMU ich9-ahci】热插拔磁盘在端口 DET/SIG 上的表现与真实硬件不同；【设备特定·VMware SATA 15ad:07e0】磁盘快照冻结时 rescan 应只标记不可用，不可重试写路径。
- 预估工作量：4–6 人时（依附 B.1/B.7）。
- 对应 14 件：无。
- 结论：defer。能力真实存在，但 v25 边界无热插拔需求；列入后续版本 AHCI 驱动完善项。

### B.4 PCI 探测：放宽 prog-if 过滤、多控制器枚举与 CAP/VS 校验

- 上游证据：`src/ahci.c:551-557`（按 class `01:06` 枚举 SATA，prog-if 传 `0xFF` 不过滤——IDE 模拟模式 0x00/legacy 0x80 的控制器只要暴露有效 ABAR/CAP/VS 也按 AHCI 驱动）；`src/ahci.c:515-544`（`ctrl_bring_up`：开内存/总线主控，校验 `CAP != 0xFFFFFFFF/0` 且 `VS != 0xFFFFFFFF`，AE→RST→AE 控制器复位，回读 PI）；`src/ahci.c:562-571`（BAR5 读取与 MMIO 映射）；`src/ahci.c:539`（复位后重读 PI）
- 上游做法：兼容固件把控制器留在 IDE 兼容模式但 AHCI 引擎仍可用的情况；多控制器（芯片组 SATA + 附加卡）逐个枚举；控制器复位超时或寄存器值为垃圾值时拒绝接管，避免把非 AHCI 硬件当 AHCI 跑。代价是探测路径更重，COM1 诊断输出更多。
- 本仓现状：部分对应，但探测更窄。`kernel_v25/src/ahci.c:235`（`cls != 0x010601u` 直接跳过，即只认 prog-if=1 的 AHCI 1.0）；`ahci.c:240-247`（BAR5 映射）；`ahci.c:260-268`（AE→RST→AE，复位后重读 PI）；未见 CAP/VS 垃圾值校验（grep `VS` 仅 `ahci.c:250` 读取后打印，未做合法性拒绝）。
- 差异性质：**A 上游确实更优**。prog-if 放宽扩大了可接管控制器范围；CAP/VS 校验是防止误接管的必要护栏。对 v25 纯探测性质的 AHCI 代码，探测范围收窄的代价有限，但护栏缺失是真实差距。
- 可移植性与风险：只读探测改动，不写盘；低风险。必须在【设备特定·QEMU ich9-ahci】与【设备特定·VMware SATA 15ad:07e0】上各跑一次探测对比，确认放宽 prog-if 不会把 IDE 设备误判为 AHCI。
- 预估工作量：1–2 人时。
- 对应 14 件：无。
- 结论：defer。AHCI 在 v25 仅为只读探测，探测放宽随 B.7 驱动读写改造一起做更稳妥；CAP/VS 校验可作为小加固提前备选。

### B.5 端口选通：PxSIG/DET 判端口、跳过 ATAPI/PM、COMRESET 冷盘唤醒

- 上游证据：`src/ahci.c:451-455`（先读 SSTS.DET，非 PRESENT 则 `port_comreset` 后再判）；`src/ahci.c:358-367`（`port_comreset`：SCTL DET=1 发 COMRESET，2ms 后 DET=0，轮询 DET=3 最长约 400ms）；`src/ahci.c:469-479`（PxSIG 判 ATAPI `EB14`/端口倍增器 `C33C` 并跳过，不作块盘）；`src/ahci.c:482-488`（IDENTIFY 成功才置 `usable`）
- 上游做法：链路未起时主动复位链路训练，避免冷盘/固件遗留状态下端口被误判为空；按签名排除光学设备与 PM，只把 SATA 数据盘入块层。代价是冷启动每端口最多多等 400ms。
- 本仓现状：部分对应，无 COMRESET、无 ATAPI/PM 签名排除。`kernel_v25/src/ahci.c:118-127`（读 SSTS/SIG，`det != 3` 直接返回）；`ahci.c:275-283`（选口条件 `det==3` 且 sig ∈ {0x101, 0, 0xFFFFFFFF}）；grep `SCTL`/`COMRESET` 无命中；未见 `EB14`/`C33C` 签名分支。
- 差异性质：**A 上游确实更优**。COMRESET 解决冷盘/遗留链路状态漏检；签名排除避免把 ATAPI 当盘枚举。v25 探测在【设备特定·QEMU ich9-ahci】上 DET 通常已是 3、问题不显现；【设备特定·VMware SATA 15ad:07e0】与冷启动真实硬件上漏检风险更高。
- 可移植性与风险：端口复位属于硬件状态改动，不写盘；但 COMRESET 等待窗口会影响启动时序，需 disposable 镜像 + 串口日志核对 DET 轨迹。
- 预估工作量：3–4 人时。
- 对应 14 件：无。
- 结论：defer。依附 AHCI 驱动完善（B.7），v25 探测阶段不阻塞。

### B.6 端口停止/启动顺序：ST→CR→FRE→FR 与 FRE→FR→ST→CR

- 上游证据：`src/ahci.c:317-332`（`port_stop`：先清 PxCMD.ST 等 CR 落 0，再清 FRE 等 FR 落 0；注释引用 AHCI 1.3.1 §10.1.1，并记录 VMware 上"FR 仍置位时改 PxFB"导致端口永不完成命令的故障现象）；`src/ahci.c:334-353`（`port_start`：先 stop 静默命令/FIS 引擎，再挂 CLB/FB，置 FRE 等 FR，置 ST 等 CR）；超时返回值全部参与判断（`329`/`331`/`348`/`350`）
- 上游做法：严格按规范顺序关闭再重启端口引擎，保证重写命令列表/FIS 缓冲时两个引擎都已静止；每一步等待失败显式返回 0 并经 COM1 上报。代价是停止流程多两轮等待。
- 本仓现状：顺序等价，等待返回值被丢弃。`kernel_v25/src/ahci.c:129-137`（先清 ST 等 CR，再清 FRE 等 FR）；`ahci.c:153-161`（置 FRE 等 FR，置 ST 等 CR）；但 `134`/`137`/`155`/`161` 的 `wait_bits` 返回值均以 `(void)` 忽略，超时只打印一次消息后继续。
- 差异性质：**B 只是另一种实现**。两侧顺序一致（ST 先、FRE 后；启动 FRE 先、ST 后），核心正确性等价；上游仅在超时失败的显式传播与 VMware 故障注释上小优。
- 可移植性与风险：低风险，属驱动内部时序；若补齐返回值检查，需在两台设备上确认不再误报超时。【设备特定·VMware SATA 15ad:07e0】对 FR 置位期间改 FB 最敏感，是验证重点。
- 预估工作量：1–2 人时。
- 对应 14 件：无。
- 结论：defer（可作 AHCI 驱动加固的顺手小修）。不改变实现路线，无需独立移植。

### B.7 READ/WRITE DMA EXT、48 位 LBA 与 PRDT/DBC 命令路径

- 上游证据：`src/ahci.c:76-77`（`CMD_READ_DMA_EXT 0x25` / `CMD_WRITE_DMA_EXT 0x35`）；`src/ahci.c:609-685`（`ahci_cmd`：选空闲槽位，填命令头 opts/prdtl/PRDBC/CTBA）；`src/ahci.c:634-648`（H2D FIS 六字节 48 位 LBA，`ATA_DEV_LBA48`，高两字节显式置 0 避免 32 位移位越界）；`src/ahci.c:650-653`（PRDT 基址/`base_hi=0`/DBC=字节数−1）；`src/ahci.c:687-692`（`ahci_read_sectors`/`ahci_write_sectors`）
- 上游做法：AHCI 端口走 DMA EXT 命令，单命令单 PRD 项、整扇区缓冲；48 位 LBA 布局为未来 >128 GiB 容量留口（当前块层 LBA 仍 32 位，高字节显式零）。代价是命令表/PRD 表要按端口常驻分配，DMA 缓冲需满足对齐与可寻址要求。
- 本仓现状：无 AHCI 读写命令路径。`kernel_v25/src/ahci.c:1-11`（头注释明确"read-only AHCI probe…Block I/O stays on ATA"）；grep `0x25`/`0x35`/`DMA_EXT` 无命中；实际块 I/O 走 PIO ATA：`kernel_v25/src/ata.c:16-17`（`CMD_READ 0x20`/`CMD_WRITE 0x30`）、`ata.c:213`（`ata_read`）、`ata.c:238`（`ata_write`）、`ata.c:262-266`（无参扇区读写封装）。
- 差异性质：**A 上游确实更优**。DMA 相对 PIO 吞吐与 CPU 占用优势明确；48 位 LBA 是容量扩展前提。v25 当前以 PIO LBA28 服务小镜像，短期可用，但 AHCI 块层读写是明确能力缺口（D4/J2 件主体）。
- 可移植性与风险：高改动量、直接写盘。必须 disposable 镜像；先在只读读路径跑通 IDENTIFY→读扇区→校验内容，再放写路径。【设备特定·QEMU ich9-ahci】PRD 缓冲可在低内存直接寻址；【设备特定·VMware SATA 15ad:07e0】需核对写缓存落盘行为与 DBC 边界。
- 预估工作量：12–20 人时（命令路径 + 端口表常驻分配 + 对齐缓冲 + 读写回归）。
- 对应 14 件：7（D4/J2 AHCI 块层读写）。
- 结论：defer 至 D4/J2 排期。这是 AHCI 从探测走向可用的主体工程，不在 v25 冻结线内开工；移植时以 B.1 抽象层为挂载点。

### B.8 命令完成等待、错误软复位重试一次与连续失败短路

- 上游证据：`src/ahci.c:386-399`（`cmd_wait`：先等 PxCI 清零，再单独等 BSY 释放后才读最终 TFD；注释记录 VMware 在 CI 清零后先落状态 FIS、瞬间仍是 BSY|DRDY 的现象）；`src/ahci.c:660-682`（命令失败后端口软复位：停端口→清 IS/SERR/CI→重启端口→原槽位重试恰好一次）；`src/ahci.c:134`（`errs` 连续失败计数）；`src/ahci.c:612-616`（`errs >= 4` 立即返回 -1，fail-fast）；`src/ahci.c:661`/`679`（失败累加）；`src/ahci.c:683`（成功清零）
- 上游做法：区分"命令槽完成"与"设备释放 BSY"两个等待阶段，避免把瞬间 BSY 误判为失败；单次命令错误允许一次软复位自愈；同一端口连续 4 次失败后不再每次卡满超时，直接短路，交 rescan 复活。代价是错误路径多一次端口重启与诊断串口输出。
- 本仓现状：有超时错误返回，无软复位重试、无连续失败计数短路。`kernel_v25/src/ata.c:57-62`（等 DRQ，ERR 位返回 -1）；`ata.c:227`（DRQ 超时/错误必须中止读并上报 -1，注释 #123）；grep `errs`/`soft reset`/`retry` 在 ahci.c 无命中。
- 差异性质：**A 上游确实更优**。软复位一次重试覆盖瞬时链路/设备抖动；fail-fast 防止死盘（或写满的 VM 镜像）把每个读命令都拖满两轮超时。v25 ATA 路径只做单次超时返回，抖动与死盘场景下表现更差。
- 可移植性与风险：错误恢复路径会重置端口状态，需 disposable 镜像注入错误（只读镜像/满盘）验证；软复位重试不可无限循环。【设备特定·VMware SATA 15ad:07e0】BSY 保持窗口与 QEMU 不同，等待阈值需分别标定。
- 预估工作量：3–5 人时（依附 B.7 命令路径）。
- 对应 14 件：无（错误恢复配套，非读写命令主体）。
- 结论：defer。随 B.7 一并落地；fail-fast 计数逻辑可在 PIO ATA 路径先行借鉴。

### B.9 轮询式无中断 + IDENTIFY 容量/型号解析

- 上游证据：`src/ahci.c:16-17`（无中断，轮询 PxCI/PxTFD）；`src/ahci.c:402-439`（`port_identify`：槽位 0 一次性 IDENTIFY；解析 LBA28 与 LBA48 hi/lo，`hi != 0` 时容量记 `0xFFFFFFFF`；剥离 27..46 词型号串）；`src/ahci.c:428-435`（容量回退顺序：LBA48 lo/hi → LBA28）
- 上游做法：整驱动用轮询而非中断，省去中断线/中断路由初始化，适合早期启动阶段；IDENTIFY 同时取容量、签名、型号，LBA48 高位非零时不回退到截断的 28 位值。代价是轮询占用忙等待 CPU。
- 本仓现状：等价轮询；IDENTIFY 解析略简。`kernel_v25/src/ahci.c:96-104`（无 PIT 的轮询等待）；`ahci.c:177`（`0xEC` IDENTIFY）；`ahci.c:207-210`（解析 LBA28 与 48 位 lo/hi，但 `hi == 0` 才取 `lo`，`hi != 0` 时 `sectors = 0` 且未按 48 位合并）；`ahci.c:106-114`（型号串剥离）。
- 差异性质：**B 只是另一种实现**。两侧均轮询、均读 IDENTIFY；上游在 48 位容量合并与回退顺序上更完整，属小优，不构成路线分歧。
- 可移植性与风险：只读探测，低风险。
- 预估工作量：1 人时（补 48 位容量合并）。
- 对应 14 件：无。
- 结论：defer。随 AHCI 探测完善顺手补全即可。

### B.10 BPB 偏移规范化：标准偏移优先、旧自布局回退读取、原地修复扩展 BPB

- 上游证据：`src/fat.c:1123-1138`（mount 先读标准 0x2C 根簇；不可信（<2 或越界）时回退 0x44 旧偏移第二份拷贝）；`src/fat.c:1015-1068`（`bpb_repair`：检出缺 0x29 签名/类型串/根簇偏移即原地重写扩展 BPB 字段、定位 FSInfo 扇区、补备份引导扇区；失败忽略，只读卷仍可挂载）；`src/fat.c:1317-1331`（mkfs 注释：只在标准偏移写一份，避免历史上整体上移 0x18 导致外部驱动不可见）
- 上游做法：对历史上被 CatOS 写错偏移的旧卷做"读得进来 + 修得出去"——mount 兼容旧布局，再原地把标准偏移字段补齐，使已装磁盘不经重格式化即可被 Windows/Linux/GRUB/7-Zip 识别。代价是挂载路径多一次 BPB 校验与一次可能的原地写。
- 本仓现状：仅标准偏移读取，无回退、无原地修复。`kernel_v25/src/fat.c:1336-1341`（根簇只从 0x2C 读，`< 2` 直接失败）；grep `bpb`/`0x44` 回退解析无命中（`fat.c:1524` 的 0x44 是卷序列号字节，非 BPB 回退）；mkfs 侧字段已写标准偏移（`fat.c:1519-1528`），新卷不重蹈旧布局问题。
- 差异性质：**A 上游确实更优**。回退读取与 `bpb_repair` 解决旧卷兼容/外部可见性问题；v25 新卷格式本身已标准，缺口主要在存量旧卷迁移场景。
- 可移植性与风险：回退读取是纯只读；`bpb_repair` 是原地写引导扇区，必须 disposable 镜像验证，且保持只读卷失败忽略语义。BPB 字段写入与设备无关，QEMU/VMware 无差异。
- 预估工作量：3–5 人时。
- 对应 14 件：无。
- 结论：adopt（低风险兼容加固）。建议作为下一轮 FAT 兼容性候选：先合入 0x2C→0x44 只读回退；原地修复在有旧卷样本后再开。不触碰 v25 冻结格式路径。

### B.11 mkfs 逐写校验：DBR/FAT 写后回读比对与分级失败文案

- 上游证据：`src/fat.c:1204-1209`（`mwrite`：任何扇区写失败即 `mfail` 并给出区分性文案）；`src/fat.c:1351-1370`（DBR 写后立即回读：比对 0x55AA、spc、fatsz 低字节、根簇、0x29 签名、`FAT32` 类型串；不符分别报"cannot read back the new boot sector"/"disk does not store what was written (read-only?)"/"boot sector is not a standard FAT32 BPB"）；`src/fat.c:1406-1412`（FAT 表写后回读比对介质描述符/根簇 EOC）；`src/fat.c:1225-1226`/`1206-1207`（容量不足、只读盘/谎报几何的前置文案）
- 上游做法：格式化阶段把"静默丢写（冻结快照、几何谎报、写缓存不落盘）"在当次就暴露，而不是下次启动才发现卷挂不上；回读比对区分"读不回来"与"写了但内容不沾"与"扩展字段未落盘"三类故障。代价是 mkfs 多两轮扇区回读。
- 本仓现状：无回读校验，写返回值被忽略。`kernel_v25/src/fat.c:1492`（MBR）、`1530-1531`（主/备 DBR）、`1538`（FSInfo）、`1543`（保留区清零）、`1566`（根目录簇）、`1623`（FSInfo 更新）均直接调 `ata_write_sectors`，未接收/检查返回值；grep `read back`/`does not store`/`stick` 无命中；失败路径只有通用 -1（`fat.c:1624`）。
- 差异性质：**A 上游确实更优**。这是格式化健壮性的真实缺口：只读盘/几何谎报/缓存不落盘在 v25 会产出"看起来格式化成功、下次挂不上"的卷，且无诊断线索。
- 可移植性与风险：改动集中在 mkfs 格式化路径，必须 disposable 镜像；可构造只读镜像/小容量镜像验证失败文案触发。与设备无关，QEMU/VMware 行为一致。
- 预估工作量：3–4 人时。
- 对应 14 件：无。
- 结论：adopt（格式化路径加固，低风险高收益）。下一轮优先补 DBR 与 FAT 两处回读比对，文案沿用上游分级措辞。

### B.12 全卷位图 fsck：lost / cross-link / bad-chain / loop 分类 + 显式队列非递归遍历

- 上游证据：`src/fsck.c:1-9`（头注释：`fat_iterate` 用静态目录缓冲、不可重入；首版在回调内递归冲掉外层目录数据，本版改显式队列，保证同一时刻只有一个 `fat_iterate` 活跃）；`src/fsck.c:16-23`（上下文：每簇一位 `seen` 位图 + 目录队列 `queue[64]` + 溢出计数）；`src/fsck.c:39-59`（`mark_chain`：已见→cross-link；指向空闲→bad-chain；步数超总簇数→loop；越界→bad-chain）；`src/fsck.c:62-81`（回调登记文件/目录，子目录入队）；`src/fsck.c:106-113`（根目录起，队列式逐层遍历）；`src/fsck.c:117-127`（全卷扫描：FAT 已分配但无目录项可达 = lost cluster；repair 模式 `fat_release` 归零并 `fat_sync`）；`include/fsck.h`（统计字段 files/dirs/used/lost/cross/bad/loops/repaired/errors）
- 上游做法：以全卷位图交叉核对目录可达性与 FAT 链，四类损坏分别计数；目录遍历用显式队列替代递归，规避共享静态缓冲的重入破坏；只读检查为默认，`-r` 仅回收丢失簇、不触碰已可达簇。代价是一张与卷簇数等大的位图（`kzalloc`）与一次全卷 FAT 扫描。
- 本仓现状：目录树递归扫描，无全卷位图、无四类链损坏分类。`kernel_v25/src/fat.c:1724-1844`（`fat_fsck_scan`/`fsck_walk_dir`：按目录项查坏簇号/坏 8.3 名/孤儿 LFN，7 层栈缓冲规避递归缓冲覆盖）；`fat.c:1278-1306`（`fat_verify_mirror`：仅比对两份 FAT 镜像一致性并从 #1 修 #2）；grep `cross_link`/`lost_cluster`/`loop`/`seen` 位图无命中；未见丢失簇回收或链环/交叉链接判定。
- 差异性质：**A 上游确实更优**。v25 fsck 面向目录项合法性与镜像一致性；上游面向全卷链完整性，覆盖 lost/cross-link/bad-chain/loop 四类 v25 不检测的损坏。遍历策略上两者都解决了缓冲重入问题：v25 用多层栈缓冲递归，上游用显式队列；队列方案在目录深度受限时更稳，属等价取舍中的上游略优。
- 可移植性与风险：只读扫描风险低；repair 模式会写 FAT，需 disposable 镜像 + 断电/损坏注入样本。位图大小随卷簇数，需核对 `kzalloc` 上限；与设备无关。
- 预估工作量：8–12 人时（位图 + 链遍历 + 四类计数 + 队列目录遍历 + repair 回收 + shell 命令接线）。
- 对应 14 件：4（J3 FAT 全卷只读 fsck）。
- 结论：defer 至 J3 排期。只读扫描部分与上游对齐优先；repair 回收在只读检查稳定后再开。

### B.13 扇区级 undo journal：保留区 22 槽、512 字节头、只包元数据、ACTIVE 启动回放

- 上游证据：`src/journal.c:1-20`（头注释与 `jhead_t`：magic/state/count/seq + 填充到整 512 字节——注释记录 16 字节结构被 `block_read` 越界写 496 字节踩掉返回地址的真实故障）；`include/journal.h:1-26`（保留区布局：扇区 8 头、9 索引、10..31 数据，CatOS 卷上 22 个数据槽）；`include/journal.h:32-35`（magic `CJRN`、HEAD=8、INDEX=9、DATA=10）；`src/journal.c:50-62`（`journal_mount`：容量=保留扇区−10，上限 64、下限 2）；`src/journal.c:98-107`（`rollback_current`：倒序回滚，同扇区旧镜像先生效）；`src/journal.c:109-127`（`journal_recover`：头 magic 正确且 state=ACTIVE 才回放，完成后置 CLEAN 并递增 seq）；`src/journal.c:130-146`/`168-185`（begin/idempotent、end 提交或回滚）；`src/journal.c:187-231`（`journal_write`：先存原扇区镜像→记索引→翻头→再写真写；超槽位 `commit_and_restart` 分批；记账失败转 degraded 直写并交 fsck 兜底）；挂载回放先于 FAT 缓存：`src/fat.c:1152-1153`；元数据写挂接点：`src/fat.c:163`（FAT 刷新）、`src/fat.c:187-190`（flush 事务）、`src/fat.c:817-819`（目录项写）
- 上游做法：把 FAT/目录项等元数据写做成"先留旧扇区镜像、再写真写"的批事务；崩溃时头仍为 ACTIVE，下次 mount 回放旧镜像把半更新元数据还原成旧状态，再交 fsck 廉价检查。journal 只覆盖元数据区（数据簇不记），记账失败降级为直写而非阻塞写入。代价是每个元数据扇区写放大为先读旧镜像+索引/头多次扇区写，且占用保留区 22 扇区。
- 本仓现状：内存态 FAT 条目日志，不是落盘 undo journal。`kernel_v25/src/fat.c:79-92`（`fat_journal[]` 4096 条目 + 脏扇区位图，注释 #48：记录被改动的 FAT 条目，刷新时按条目 RMW 补丁，避免整扇区覆盖宿主注入条目）；`fat.c:138-156`（`fat_set` 登记改动条目）；`fat.c:208-242`（`fat_flush_sector`/`fat_flush`：读盘扇区→补丁已登记条目→双 FAT 写回，溢出降级整表重写）。
- 差异性质：**A 上游确实更优（能力差距，不是取舍差异）**。两者名字都叫 journal，但解决的问题不同：v25 内存日志解决"刷新精度/并发注入条目保护"，是写路径优化；上游落盘 journal 解决"中途断电后的元数据回滚"，是崩溃一致性。v25 的内存日志在崩溃时随内存消失，不具备回放能力；二者不能互相替代，上游覆盖的是 v25 真实缺失的一层。
- 可移植性与风险：直接改元数据写路径，写盘风险高；必须 disposable 镜像做断电注入（写 FAT 中途掉电、写目录项中途掉电）验证 ACTIVE 回放与 CLEAN 提交。保留区布局需与 mkfs 预留扇区对齐；【设备特定·VMware SATA 15ad:07e0】写回缓存行为与 QEMU 不同，回放有效性需分别核对。降级路径（degraded 直写 + fsck 兜底）必须先于主路径就位。
- 预估工作量：12–18 人时（头/索引/数据槽布局 + begin/write/end + mount 回放 + 降级 + 元数据挂接 + 断电回归）。
- 对应 14 件：无（14 件表内未单列 journal 件；与 J3 fsck 配套但不等同）。
- 结论：defer。崩溃一致性是下一阶段存储可靠性主线，但改动面与测试成本高，需在 B.11 回读校验、B.12 只读 fsck 就位后再上；v25 冻结线内不开。

### B.14 卷 dirty/clean 标记与启动未干净关机告警

- 上游证据：`src/recovery.c:6-12`（`write_state`：经 `/var` 按需创建写 `RECOVERY_STATE_PATH`）；`src/recovery.c:14-17`（`recovery_mark_dirty`：写 `dirty` 并记 klog）；`src/recovery.c:19-21`（`recovery_mark_clean`）；`src/recovery.c:23-30`（`recovery_was_dirty`：无标记视为首启动不算崩溃）；`include/recovery.h:17`（状态路径 `/var/log/state`）；启动告警 `src/shell.c:2642-2646`（标记仍 dirty 则提示"previous shutdown was UNCLEAN - run fsck -r"，随后置 dirty）；正常卸载/fsck 后清 clean：`src/shell.c:1139`/`1168`
- 上游做法：挂载即置 dirty，干净卸载（或 fsck 修复）后才置 clean；下次启动读到 dirty 即判定上次未正常卸载，主动告警并引导只读 fsck。无标记按首启动处理，不误报。代价是挂载/卸载各一次小文件写。
- 本仓现状：有启动崩溃 bootlog 的 clean/dirty 状态位，但语义不同，不构成卷一致性标记。`kernel_v25/src/diag.c:65-79`（panic 记录 BOOTLOG_DIRTY + intno/eip/cr2 直写 bootlog 扇区）；`diag.c:81-88`（`bootlog_mark_clean` 写 CLEAN）；`diag.c:90-109`（启动打印上次未干净及崩溃现场）；grep `/var/log/state`/`mark_clean`/`mark_dirty`/`was_dirty` 作为卷标记无命中；`shell.c:759`/`820` 的 `hive_dirty` 是主题/配置持久化提示，与卷一致性无关。
- 差异性质：**B 只是另一种实现（部分重叠）+ A 上游在卷一致性语义上更优**。v25 bootlog 回答"上次是否 panic、崩溃现场是什么"，上游标记回答"上次是否干净卸载卷、是否需要 fsck"；两者可共存。v25 缺少面向卷卸载状态的标记与启动 fsck 引导，属语义缺口。
- 可移植性与风险：低风险，单个小文件写；依赖 `/var` 目录已可写。注意与现有 bootlog 状态位分工，不要混用。与设备无关。
- 预估工作量：2–3 人时。
- 对应 14 件：无。
- 结论：adopt（低风险监控项）。下一轮在卷挂载/卸载路径补 dirty/clean 标记与启动告警；bootlog 崩溃记录保持原样不动。

---

## 汇总判断

- **能力差距（A）**：B.1 块层抽象、B.4 探测放宽与护栏、B.5 COMRESET/签名排除、B.7 AHCI DMA 读写、B.8 错误重试与 fail-fast、B.10 BPB 兼容修复、B.11 mkfs 回读校验、B.12 全卷 fsck、B.13 落盘 undo journal、B.14 卷 dirty 标记（语义缺口部分）。
- **等价实现（B）**：B.2 多盘枚举、B.6 停启端口顺序、B.9 轮询/IDENTIFY 解析；B.14 与 v25 bootlog 部分重叠。
- **边界不适用（C）**：B.1 中 USB/RAM 后端、B.3 热插拔在 v25 固定 VM 磁盘边界内无需求。
- **关键定性**：v25 内存态 `fat_journal[]`（条目级 RMW 刷新优化）与上游落盘扇区级 undo journal 是**不同层的东西**，前者不能充当后者的取舍替代；崩溃一致性一层 v25 整体缺失。
- **14 件对应**：B.12 → 4（J3 FAT 全卷只读 fsck）；B.7 → 7（D4/J2 AHCI 块层读写）；其余各条均无对应件。

**一句话摘要**：上游在块层抽象、AHCI DMA 读写与错误恢复、全卷 fsck、落盘 undo journal 和卷崩溃标记上整体领先 v25，其中 DMA 读写与全卷 fsck 分别挂 D4/J2 与 J3 件，undo journal 属真实能力缺口而非取舍差异，低风险的 BPB 回退与 mkfs 回读校验建议优先进入下一轮移植。
