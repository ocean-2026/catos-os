# 上游 CatOS-Next 启动 / 安装 / 硬盘引导维度分析

- 上游工作树：`/home/user/work/catos-next`，HEAD `fe617f2`（Apache-2.0，只读，未修改）
- 本仓工作树：`/home/user/work/catos-os`，HEAD `14255ee`，内核位于 `kernel_v25/src`
- 分析维度：两段式引导、安装流程、已装卷扫描与版本升级、卷标签、GPT 解析、live/installed 双模式、挂载失败文案
- 边界声明：本仓 v25 为 32 位 IA32、GRUB Multiboot 1 引导；**不**重开冻结项（SMP 调度、long mode、大内存、全量汉化、多盘 EBR）；不建议直接 merge/cherry-pick 上游；凡依赖 BIOS 实模式服务的结论均带【设备特定】标签。
- 14 件编号对照：1=K1 185槽差异台账 2=K2 L1直通验证 3=E12a 线程收口 4=J3 FAT全卷只读fsck 5=J7 mutex/waitqueue 6=K6 应用ABI注册表 7=D4/J2 AHCI块层读写 8=I2 配置持久化+Settings 9=B12 运行时语言切换 10=J8 CE负例套件 11=A7.2/A7.4/A7.5 GUI契约收口 12=K3 L2兼容表 13=D2b TLS真站点 14=I1 install文字版（阻塞在引导方案拍板）。

---

### A.1 MBR 第一段引导：stage1.s（INT13h AH=42h DAP 读 stage2）

- 上游证据：`boot/stage1.s:1-7`（定位与约束注释）、`boot/stage1.s:27`（保存 DL 启动盘符）、`boot/stage1.s:30-42`（DAP 装填 + `int $0x13` AH=42h 扩展读，4 扇区到 0x7E00）、`boot/stage1.s:45-46`（带 DL 跳转 stage2）、`boot/stage1.s:48-54`（读失败：打印 `S` 后 halt 死循环）、`boot/stage1.s:66-69`（分区表占位 64 字节 + `0xAA55` 签名）。
- 上游做法：BIOS 把 MBR 装到 0x7C00、DL=启动盘符；stage1 用扩展读（LBA 数据包 DAP）把 stage2 从 LBA 1 读到 0x7E00，再把 DL 原样传给第二段。分区表与签名由安装器保留（只覆盖 0..0x1BD 字节），代价是引导链完全绑定 BIOS 实模式 INT13h，且 DAP 必须用绝对地址寻址（DS=0 下裸标签会解析到错误偏移，见 `stage1.s:10-14`）。
- 本仓现状：无对应实现。`kernel_v25/boot/boot.s:1-13` 仅有 Multiboot 头 + 入口，由 GRUB 2.06 模板引导（`kernel_v25/build.sh:12,232-235`）；grep 关键词 `stage1`、`INT13`、`AH=42`、`DAP`、`0x7C00` 在本仓 `kernel_v25` 下无命中。
- 差异性质：**A 上游确实更优**（具备脱离 GRUB、从硬盘 MBR 自举的能力），但这是另一条引导路径，不是对我们 GRUB 方案的等价改进。
- 可移植性与风险：【设备特定·BIOS INT13】仅 BIOS 实模式可用，UEFI 无 INT13；LBA 用 32 位（DAP 高 32 位置 0，`stage1.s:36,62`），超 2 TiB 不可达；直接触碰启动路径，写错 MBR 会导致整机不可引导。
- 预估工作量：8–16 人时（仅 stage1 汇编 + 链路联调，不含 stage2 与安装器）。
- 对应 14 件：14（I1 install 文字版，阻塞在引导方案拍板）。
- 结论：**defer**。自研 MBR 引导链属于引导方案决策本身，v25 维持 GRUB Multiboot，待 I1 拍板后再评估。

### A.2 stage2 内核装载：INT13h 分块读 + INT15h AH=87h 抬升 + 内存探测 + 合成 Multiboot 信息

- 上游证据：`boot/stage2.s:8-19`（设计取舍注释）、`boot/stage2.s:24-25`（单块 ≤120 扇区，AH=42h 单次上限 127）、`boot/stage2.s:73-76`（A20 快速门）、`boot/stage2.s:79-82`（INT15h AH=88h 取 1MiB 以上扩展内存）、`boot/stage2.s:96-103`（按剩余扇区切块）、`boot/stage2.s:106-119`（INT13h AH=42h 读到 0x10000 bounce 缓冲）、`boot/stage2.s:121-135`（INT15h AH=87h 块移动抬升到 16MiB，CX 按字计）、`boot/stage2.s:162-170`（合成最小 MBI：mem_lower/upper、boot_device、loader 名）、`boot/stage2.s:172-200`（单向进保护模式，按头偏移 0x1C 取 entry_addr 跳转）、`boot/stage2.s:27-28,286-288`（安装器补丁位：0x600 内核 LBA、0x604 扇区数）、`boot/stage2.s:231-264`（GDT：前 6 描述符供 AH=87h，后 2 对供自身 PM 入口）。
- 上游做法：stage2 留在实模式，先 INT13h 把内核按 120 扇区块读到 1MiB 以下 bounce 缓冲，再用 INT15h AH=87h 把每块抬到 0x01000000；注释明确排除了两条弯路——保护模式下 ATA PIO 会绑死旧 IDE 端口（纯 AHCI 机器不暴露），而"进 PM 拷贝再回实模式读"会因替换 GDTR/IDTR 踩坏 SeaBIOS 的 32 位 thunk 而三fault。代价：整段是 BIOS 实模式 thunk，对中断/段寄存器/GDT 布局极敏感，注释里记录了多个经典坑（CX 单位是字、描述符必须 8 字节对齐写、AH=87h 需自带 BIOS CS/SS 描述符）。
- 本仓现状：无对应实现。内核由 GRUB 直接装载到 16MiB（`kernel_v25/boot/boot.s:10-13`），内核侧 `kernel_v25/src/kernel.c` 无 INT13/INT15 装载循环；grep 关键词 `INT15`、`AH=87`、`bounce`、`0x1000000` 装载循环无命中。
- 差异性质：**A 上游确实更优**（无 GRUB 也能从硬盘把大内核抬到 16MiB），但同样依附于 A.1 的自研引导链。
- 可移植性与风险：【设备特定·BIOS INT13/INT15】INT15h AH=87h 为 BIOS 服务，UEFI 不可用；LBA 32 位上限；触碰启动路径；AH=87h 依赖专用 GDT 描述符，移植时描述符布局错误会三fault。
- 预估工作量：16–24 人时（汇编装载循环 + GDT/MBI + 真机/QEMU 联调）。
- 对应 14 件：14。
- 结论：**defer**。与 A.1 同属引导方案拍板范围，v25 不另起实模式装载链。

### A.3 CD El Torito 无模拟引导扇区 bootsec.s

- 上游证据：`boot/bootsec.s:1-13`（El Torito no-emulation 定位注释）、`boot/bootsec.s:39-40`（INT15h AH=88h 内存探测）、`boot/bootsec.s:45-48`（INT13h AH=42h 从 CD 读 KERNEL.BIN 到 0x100000）、`boot/bootsec.s:80`（INT10h 文本输出）；补丁位由 `make_iso.py` 写死（扇区数 / CD 上 LBA，见注释 11-13）。
- 上游做法：CD 路径用独立的 512 字节引导扇区，一次性把内核读进内存、查内存、进保护模式、合成 MBI 跳转内核；与硬盘 stage1/stage2 是两套入口，共用同一内核镜像。代价：CD 上的内核位置由打包脚本静态补丁，换内核大小必须重打 ISO。
- 本仓现状：无自研 bootsec。本仓 ISO 复用已验证的 GRUB 模板（`kernel_v25/build.sh:12,232-235`，`patch_work_iso.py` 把 kernel.bin 追加进 GRUB 模板）；grep `bootsec`、`El Torito`、`KERNEL.BIN` 在 `kernel_v25` 下无命中。
- 差异性质：**B 只是另一种实现（我们等价或更靠前）**。本仓已用 GRUB 2.06 模板解决 CD 引导，上游裸扇区方案在可维护性上并不占优。
- 可移植性与风险：【设备特定·BIOS INT13/INT15】仅 BIOS；UEFI CD 引导不适用；不建议替换现有 GRUB 模板。
- 预估工作量：评估 2–4 人时；若重写则 12–16 人时。
- 对应 14 件：无。
- 结论：**reject**。现有 GRUB 模板已覆盖 CD 引导，重写裸 El Torito 扇区收益低、回归风险高。

### A.4 install.c 安装流程：选盘 / 格式化 / 资源标记 / 装内置应用 / 写引导链 / 回读校验

- 上游证据：`src/install.c:7-9`（安装器跑在内核态 GUI、不依赖 CDE/CE 进程，以便格式化正在运行的卷）、`src/install.c:71-82`（`has_volume` 探测首分区是否有 FAT BPB）、`src/install.c:262-316`（`boot_install`：校验 MBR 签名与分区起点 → 从内核 Multiboot 头取 load_addr/load_end 算内核扇区数 → 内核落在 FAT32 卷尾 → 写 stage1 保留分区表与 0xAA55 → 补丁 stage2 的 LBA/扇区数 → 分块写内核 → 回读校验 magic）、`src/install.c:286-289`（MBR 仅覆盖前 0x1BE 字节、置活动标志）、`src/install.c:292-296`（stage2 补丁 0x600/0x604）、`src/install.c:312-315`（回读首扇区核对 `0x1BADB002`）、`src/install.c:334-350`（格式化失败 / 无 FAT32 卷的分支文案）、`src/install.c:353-364`（先写引导链，标签随后再写，避免被 MBR 覆盖）、`src/install.c:366-376`（写资源标签）、`src/install.c:378-383`（装内置应用）、`src/install.c:392-400`（写 `/etc/version` 供选择器比对版本）、`src/install.c:401-426`（写 SYSTEM.TXT 与欢迎 README）、`src/install.c:513-516`（退出前恢复原卷与 cwd）。
- 上游做法：图形安装器把"格式化 → 写 MBR/stage2/内核 → 打资源标签 → 落内置应用与版本/说明文件"串成一条带进度条的流程，每步失败都有独立文案，且写完引导链后回读校验内核 magic，防止静默落盘失败。代价：安装器深度耦合自研引导链（stage1/stage2 blob、MBR 尾标签、Multiboot 头布局），离开这套引导链整体不成立。
- 本仓现状：无对应安装器。`kernel_v25/src/builtin_apps.c:158`（`ce_install_builtins`）、`:169`（installed/upgraded/kept/failed 计数）、`:177-186`（缺啥补啥、失败打印）、`:233-236`（静默成功 / 失败汇总）只把内核镜像内的内置应用补写到**当前已挂载卷**，无选盘、无格式化引导链、无写 MBR/stage2、无资源标签；grep `install_run`、`boot_install`、`fs_format_disk` 安装面板在本仓无命中。
- 差异性质：**A 上游确实更优**（端到端可把系统装到硬盘并自举），但完整能力以 A.1/A.2/A.6 为前提。
- 可移植性与风险：【设备特定·BIOS 引导链】写 MBR/stage2 属启动路径操作；LBA 32 位；安装器为 320×200 内核态 GUI，与本仓 G2 美学 GUI 契约（11）不同构，UI 不可直接搬。
- 预估工作量：40–60 人时（引导链写入 + 卷标签 + 应用落盘 + 校验 + 安装界面），其中引导链部分被 I1 阻塞。
- 对应 14 件：14（I1 install 文字版）；内置应用落盘部分与 6（K6 应用 ABI 注册表）相邻。
- 结论：**defer**。安装器整体卡在引导方案拍板；可先在文字版 shell 命令层面做"格式化 + 落内置应用"子集，MBR/stage2 写入待 I1 决策。

### A.5 bootselect.c 已装卷扫描与版本升级识别

- 上游证据：`src/bootselect.c:19-38`（`volume_version`：以 `/bin/sh.ce` 判定是否 CatOS 安装，存在则读 `/etc/version` 解析整数版本）、`src/bootselect.c:40-109`（`bootselect_probe`：遍历所有盘 → `part_scan_disk` → 逐分区 `fat_mount_at` → 识别已装卷 → 取版本最高者）、`src/bootselect.c:48-49,95-100`（探测前保存当前盘/卷，遍历后恢复，避免 FAT 层停在最后扫到的卷）、`src/bootselect.c:61-70`（两处历史坑注释：分区表返回值是数量不是错误码；CatOS 卷起点 LBA 1 必须放行）、`src/shell.c:2559-2580`（选中已装卷并打印版本对比：未知 / 更旧提示升级 / 与当前介质版本比较）。
- 上游做法：启动时在所有可读盘上找已装 CatOS，优先挂载版本最新的那份；`/etc/version` 让旧安装不会静默遮蔽更新的 CD。扫描过程会临时切盘，结束后还原原挂载点，避免把用户留在最后扫到的卷上。代价：依赖 FAT 目录项读取与块层选盘，识别标志（`/bin/sh.ce`）是约定而非强校验。
- 本仓现状：无对应实现。grep 关键词 `bootselect`、`sh.ce`、`/etc/version`、`volume_version` 在 `kernel_v25/src` 下无命中；本仓启动流程无"遍历各盘找已装系统"环节。
- 差异性质：**A 上游确实更优**（多盘场景下自动选最新已装卷，并给出新旧提示）；卷扫描本身不写盘、不碰 BIOS 引导路径。
- 可移植性与风险：纯内核态块层 + FAT 目录查询，可在 7（D4/J2 AHCI 块层读写）就绪后移植；不依赖 INT13/INT15；版本比较为整数解析，遇非数字版本号返回 0（`bootselect.c:11-15`），需注意格式兼容。
- 预估工作量：12–16 人时（多盘遍历 + 卷识别 + 原挂载点恢复 + 版本文案）。
- 对应 14 件：14（依附已装卷形态）；底层遍历依赖 7。
- 结论：**defer**。在引导方案与"是否保留已装卷"形态拍板前不落地；块层稳定后可先移植只读扫描骨架。

### A.6 vol.c MBR 尾卷标签（资源盘标记 + superfloppy 保护 + 回读校验）

- 上游证据：`src/vol.c:18-23`（标签偏移 0x1A0、长度 24、版本 1、magic `CATOSRSC`）、`src/vol.c:33-38`（`is_superfloppy`：首字节 EB/E9 且每扇区 512 视为裸 FAT，0x1A0 落在 BPB/引导区，禁止写标签）、`src/vol.c:40-58`（读标签：签名 + 版本校验，去尾空格）、`src/vol.c:60-96`（写标签：magic/版本/标志/卷起点 LBA/8 字符空格填充标签）、`src/vol.c:90-95`（写后回读核对 magic 与版本，静默丢写的盘不能被标记）、`src/vol.c:107-113`（`vol_find_resource` 遍历返回首个带标签盘）；磁盘布局见 `include/vol.h:11-31`。
- 上游做法：把"系统资源盘"标记放在 MBR 引导代码尾部（fat_mkfs 会清零该区，故格式化后再写），启动时按标签而非盘序号选系统盘，使装在 hd1 的系统下次启动无需改固件启动顺序。代价：标签区与自研 MBR 引导链共享前 0x1A0 布局；裸 superfloppy 盘没有该空间，必须跳过；标签是 24 字节私有约定，其他 OS 不识别。
- 本仓现状：无对应实现。grep `vol_tag`、`CATOSRSC`、`resource disk`、`0x1A0` 在 `kernel_v25/src` 下无命中；本仓无资源盘概念，卷选择跟随块层当前盘。
- 差异性质：**A 上游确实更优**（多盘下按语义标记选系统盘，而非固定盘 0）；但存储位置绑定上游 MBR 尾布局。
- 可移植性与风险：标签读写是普通块层扇区读写，不依赖 BIOS 服务；但写 MBR 属启动路径操作，误写 BPB 会毁卷（上游用 superfloppy 检测规避）；LBA 32 位。
- 预估工作量：6–8 人时（标签结构 + 读写 + 回读校验 + superfloppy 保护），与 A.4 安装器复用。
- 对应 14 件：14；选盘语义可挂 7。
- 结论：**defer**。标签位置需与最终引导方案的 MBR 布局一起定，v25 暂不引入私有盘标。

### A.7 part.c GPT 只读解析（保护性 MBR 0xEE / 主备头 / GUID 类型映射 / 64 位 LBA 钳制）

- 上游证据：`src/part.c:156`（主 MBR 条目类型 0xEE 标记保护性 MBR，切到 GPT 读取器）、`src/part.c:159-167`（主头 LBA 1 解析；主头为空时回退备份头 `last-1`；GPT 不可读再落回 MBR 条目）、`src/part.c:78-85`（ESP / Windows 基本数据数据分区 GUID，小端混合序字节模式）、`src/part.c:129-131`（GUID → 内部 8 位类型码映射：ESP→0x0C、基本数据→0x07，其余归 0x83）、`src/part.c:97-102`（64 位首/末 LBA，高 32 位非零即钳成 `0xFFFFFFFF`，>2TiB 不纳入）、`src/part.c:111-116`（条目 LBA / 条目数 / 条目大小校验，条目数截到 `PART_MAX`）。
- 上游做法：同一套 `part_ent_t` 列表同时承载 MBR 与 GPT，`/dev/hdNpM` 与 FAT 挂载在两种分区表上行为一致；GPT 主头损坏可读备份头兜底，类型 GUID 只把能容纳 FAT 的两类映射成 FAT 类型码，其余标 0x83 仅展示。代价：只读解析，不写 GPT；GUID 比较靠硬编码字节序模式；>2TiB 因块层 32 位 LBA 被钳掉。
- 本仓现状：`kernel_v25/src/part.c:24-60` 仅遍历各盘 MBR 前 4 个主条目（ATA 层 `ata_read`），`part.c:11-13` 把 0x05/0x0F/0x85/0xEE/0xC5 归为扩展类型但**未**走 EBR 链；无 GPT 签名 `EFI PART`、无主/备头解析、无 GUID 类型映射、无 64 位 LBA 处理（grep `GPT`、`EFI PART`、`guid`、`0xEE` 解析在本仓 part.c 仅命中类型判断一行）。
- 差异性质：**A 上游确实更优**（可读 GPT 盘上的 FAT 卷并挂载）；本仓 MBR 主分区解析路径与上游等价。
- 可移植性与风险：只读解析不改盘、不碰 BIOS 引导路径，可独立移植；【块层 LBA 32 位上限】>2TiB 分区被钳除；UEFI 装机盘常为 GPT，只读识别对兼容性有价值。**注意：上游 `part.c:52-71` 的 EBR 扩展分区走读属于 v25 冻结项（多盘 EBR），本分析不建议重开。**
- 预估工作量：12–16 人时（GPT 头 + 条目解析 + GUID 映射 + 主备头兜底 + 用例验证）。
- 对应 14 件：12（K3 L2 兼容表）；解析依赖 7（D4/J2 AHCI 块层读写）。
- 结论：**adopt（只读解析子集，排期在块层之后）**。GPT 只读识别提升兼容面且不触碰启动路径；EBR 走读保持冻结、不纳入。

### A.8 live / installed 双模式：无盘 RAM 盘兜底 vs 已装盘，资源盘优先，空盘即时 mkfs

- 上游证据：`src/kernel.c:267-278`（有盘时资源标签盘优先于盘 0，无需改固件启动顺序）、`src/kernel.c:282-290`（无任何盘时按 16→8→4 MiB 递减尝试建 RAM 盘并 `fat_mkfs` 成 MBR+FAT32）、`src/kernel.c:294-295`（RAM 盘模式打印"live session，重启后改动丢失"）、`src/shell.c:2581-2582`（无已装 CatOS 时明确跑 live）、`src/shell.c:2584` 起（全新空盘无引导记录时就地建卷，避免死在空提示符；资源盘卷被擦时回退盘 0）。
- 上游做法：同一套 FAT32/应用路径既能跑在已装硬盘上，也能在无盘/空盘环境退化为内存盘，CD 演示与桌面应用不依赖硬盘存在；启动先按资源标签选系统盘，找不到已装卷再回退 live。代价：RAM 盘内容易失、容量受内存约束；空盘自动 mkfs 是隐式写行为，需向用户明示。
- 本仓现状：无对应实现。grep `ramdisk`、`ram_disk`、`live session`、`changes are lost` 在 `kernel_v25/src` 下无命中；`kernel_v25/src/fat.c:1445`（`fat_mkfs`）要求 `ata_identify` 有真实盘且 `vol_total > 1`，无盘时直接返回 -1，不具备内存盘兜底。
- 差异性质：**A 上游确实更优**（无盘可引导跑通桌面/应用，演示与容错更好）；本仓必须有可识别盘才能起文件系统。
- 可移植性与风险：纯内核态块层 + FAT mkfs，不依赖 BIOS 引导路径；内存盘占用低内存区，需评估与本仓内存预算（大内存为冻结项，按现有 256/1024/3840 降档口径，不扩内存假设）。
- 预估工作量：16–24 人时（RAM 盘块设备 + 容量递减兜底 + mkfs 接线 + live 文案）。
- 对应 14 件：无直接对应；底层依赖 7（块层读写）。
- 结论：**defer**。属于产品形态选择，先补块层与文件系统容错；无盘 live 兜底可作为后续体验项，不抢 v25 冻结边界内的资源。

### A.9 挂载失败错误文案与用户可读边界（非 FAT32 分类 + 保留首个真实错误）

- 上游证据：`src/fat.c:1082`（无引导记录："no boot record (blank volume?)"）、`src/fat.c:1087`（"NTFS volume (only FAT32 is supported)"）、`src/fat.c:1089`（"exFAT volume (only FAT32 is supported)"）、`src/fat.c:1089` 起（FAT12/16 按簇规模拒绝）、`src/fs.c:143-152`（`keep_error`：多个分区连续失败时保留第一条**真实**错误，而不是被结尾的泛化"无 FAT32 分区"覆盖）、`src/install.c:152,322,345,361,372`（安装面板各失败点的人类可读文案 + 子说明）。
- 上游做法：挂载前先识别常见非 FAT32 布局（NTFS/exFAT/无引导记录/FAT12/16），给出区分度高的失败原因；文件系统层在多分区扫描时保留首个有效错误，避免"所有分区都试过、最后只报一句泛化结论"。代价：错误串硬编码在 FAT/FS 层，新增文件系统类型需同步补分支。
- 本仓现状：`kernel_v25/src/fat.c:1310-1337`（`probe_volume`）各类失败（读错、签名不符、每扇区非 512、簇/容量越界、FAT 镜像不一致等）一律 `return -1`；`fat_mount_partition`（`fat.c:1393-1405`）探测失败即释放槽位并回退槽 0，无 NTFS/exFAT/空白卷分类文案（grep `NTFS`、`exFAT`、`no boot record` 在本仓 fat.c 无命中）；用户侧只能看到挂载失败，看不到原因类别。
- 差异性质：**A 上游确实更优**（错误可诊断、可指导用户换盘/格式化）；本仓文件系统结构与上游不同，文案层可独立借鉴。
- 可移植性与风险：纯 FAT 探测分支与字符串，不触碰启动路径；分类依据 BPB OEM 名 / FAT16 字段，与我们现有 `probe_volume` 校验位可对照叠加；不涉及冻结项。
- 预估工作量：4–6 人时（探测分支补错误码 + 文案 + 保留首个错误 + 负例用例）。
- 对应 14 件：4（J3 FAT 全卷只读 fsck 相邻）；负例覆盖可挂 10（J8 CE 负例套件）。
- 结论：**adopt（低风险先行）**。只读错误分类与现有 FAT 校验兼容、收益直接，可在 J3/J8 落地时顺带补齐。

---

## 汇总

| 编号 | 机制 | 差异性质 | 结论 | 对应 14 件 |
|------|------|----------|------|------------|
| A.1 | MBR stage1（INT13h DAP） | A | defer | 14 |
| A.2 | stage2 装载（INT13h+INT15h，MBI 合成） | A | defer | 14 |
| A.3 | CD El Torito 裸扇区 | B | reject | 无 |
| A.4 | install.c 端到端安装流程 | A | defer | 14 / 6 |
| A.5 | bootselect 已装卷扫描与版本识别 | A | defer | 14 / 7 |
| A.6 | vol.c MBR 尾资源标签 | A | defer | 14 / 7 |
| A.7 | part.c GPT 只读解析 | A | adopt（子集） | 12 / 7 |
| A.8 | live/installed 双模式（RAM 盘兜底） | A | defer | 7 |
| A.9 | 挂载失败分类文案与错误保留 | A | adopt | 4 / 10 |

冻结边界复核：本文件未建议重开 SMP 调度、long mode、大内存、全量汉化、多盘 EBR；上游 EBR 走读（`part.c:52-71`）已明确标为冻结、不纳入移植；未建议直接 merge/cherry-pick 上游代码；所有 BIOS 实模式结论均带【设备特定】标签。

一句话摘要：上游在"自研 BIOS 引导链 + 硬盘安装器 + 资源盘标签 + 多盘版本选择"上明显领先，但这一整串都卡在引导方案拍板（#14）；v25 近期只宜先摘不碰启动路径的两项——GPT 只读解析（A.7）与 FAT 挂载失败分类文案（A.9），其余随 I1 决策再议。
