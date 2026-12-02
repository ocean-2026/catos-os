# D 平台维度上游分析：驱动模型 / 网络协议栈 / CDE 与 GUI / 测试与诊断工程化

- 上游基线：`ocean-2026/catos-os` 对照的官方上游 `Nothing-Left2024/CatOS-Next`，本地只读副本 `/home/user/work/catos-next`，HEAD `fe617f23d3664d48cbecc8a6db3df89189c06312`（`fe617f2`），**全程只读，未修改**。
- 本仓对照根：`/home/user/work/catos-os`（v25 内核树 `kernel_v25/`）。
- 判级口径：**A 上游确实更优**（机制值得搬）；**B 只是另一种实现（我们更靠前）**；**C 不适用 v25 边界**（含代际/设备特定，不照搬）。
- 边界声明：CDE 320×200 桌面与我方块化 GUI 不是同一代，凡涉及 CDE 形态的条目一律判 B/C，**不建议移植 CDE**；网络只学重传/连接表，**不把其按序无窗口架构当规范**。
- 设备特定结论均带标签：【设备特定·QEMU HDA】【设备特定·VMware ES1371】【设备特定·QEMU/VMware PCnet】。

---

## 一、驱动模型

### D.1 内核驱动注册表：一进程一驱动 + IO 端口配额 + 孤儿条目收养

- 上游证据：`src/driver.c:1-7`（builtin + 用户可装驱动表）；`include/driver.h:24` `DRV_MAX 16`、`include/driver.h:31` `DRV_IO_MAX 64`；`src/driver.c:108` 端口数越界校验；`src/driver.c:114-118` “One driver per process keeps the port grant unambiguous”；`src/driver.c:84-103` 孤儿条目（owner_pid≤0）允许新实例收养；`src/driver.c:120-128` 端口基址/范围溢出校验。
- 上游做法：内核维护一张 `drv_ent_t` 表，区分 builtin 与用户态注册驱动；每条记录名字、类别（block/net/input/char/bus）、owner_pid、IO 端口区间与说明。注册时做名字合法性、表满、重名（builtin 不可占、活进程占用不可占）、一进程一驱动、端口区间不溢出五道校验；驱动进程退出后留下的条目不算占用，第二个实例可收养，避免“每启动一次只能装一次驱动”。
- 本仓现状：`kernel_v25/src/` 下 grep `drv_ent` / `driver_register` / `DRV_IO_MAX` / `owner_pid` 均**无命中**（无对应实现）。现有设备驱动全部内核内联：`kernel_v25/src/e1000.c`、`kernel_v25/src/es1371.c`、`kernel_v25/src/ahci.c`、`kernel_v25/src/ata.c` 等，没有用户态驱动注册/端口授权层。
- 差异性质：**A 上游确实更优**（在“允许用户态装驱动”这条路线上，注册表 + 配额 + 孤儿回收是必要骨架）；但对 v25 当前“驱动全部在内核”的路线属于增量能力，不是缺陷。
- 可移植性与风险：移植要同时动 devfs 挂载点、进程退出回收路径（`driver_dev_release_pid` 同族）和 CE ABI；端口授权若放开过宽，失控用户态程序可占满 IO 空间。风险中等，建议先只做表与校验，不开放裸端口授权。
- 预估工作量：8–12 人时（表 + 校验 + 退出回收 + 自检命令）。
- 对应 14 件：无。
- 结论：**defer**。v25 设备面已由内核驱动覆盖，注册表属于“未来开放用户态驱动”的前置件；待 D.3 的 CE 硬件原语落地、确有第二个用户态驱动需求时再采。

### D.2 `/dev` 内核侧数据通道 + IRQ 归属计数

- 上游证据：`src/driver.c:227-247`（`DRV_DEV_MAX 4`、`DRV_DEV_BUF 1024`，内核侧环形缓冲，驱动 push、`/dev/<name>` 双向读写）；`src/driver.c:256-267`（`irq_owner[16]` / `irq_count[16]`，中断上下文不回调用户态，只计数由驱动轮询）；`src/driver.c:433-452` `driver_dev_read/write/count/name`；`src/driver.c:464-468` `driver_dev_release_pid` 只清 owner、保留数据可读。
- 上游做法：端口驱动之外另给一条数据通道：每个通道是内核里的小环形缓冲，生产者（驱动）写入、消费者（打开 `/dev` 的程序）读出，两侧互不踩对方缓冲，也不需要调度花样。中断归属采用“内核仍持有 PIC/IDT，驱动只登记要听哪根线”：IRQ 处理里只 bump 计数，驱动自己读并清零，保持中断上下文无用户回调。进程退出时通道条目保留数据、仅把 owner 置 -1。
- 本仓现状：grep `devfs` / `driver_dev` / `irq_owner` 在 `kernel_v25/src/` **无命中**；设备数据目前走内核内函数/任务缓冲路径，没有面向程序的 `/dev/<name>` 字符通道抽象。
- 差异性质：**A 上游确实更优**（通道 + 中断计数的拆分是内/内核外驱动安全边界的下半截），但与 D.1 同属未开放路线。
- 可移植性与风险：环形缓冲本身简单；要注意通道数（4）与单通道容量（1024B）对真实帧流偏小，帧类设备需另定容量。中断计数模型可独立于用户态驱动先在内核内借用。
- 预估工作量：6–8 人时（通道环 + devfs 挂接 + IRQ 计数 + 退出保留）。
- 对应 14 件：无。
- 结论：**defer**，随 D.1 一起评估；其中“中断上下文只计数、驱动轮询清零”的安全半分法可作为未来驱动 IRQ 设计的既定思路记录。

### D.3 CE 用户态硬件原语：PCI 配置空间 / 不可缓存 MMIO 映射 / 物理连续 DMA 池

- 上游证据：`src/ce.c:643-647` `api_pci_conf_read/write`；`src/ce.c:649-655` `api_mmio_map`（页对齐、不可缓存用户映射）；`src/ce.c:657` `api_virt_to_phys`；`src/ce.c:658-681` `api_dma_alloc`，`CE_DMA_ARENA_SIZE 64 KiB` 静态 4096 对齐 arena，`paging_map_user_dma` 映射给用户态。
- 上游做法：CE（用户态程序）通过 ABI 拿到三类硬件原语：读写 PCI 配置空间；把一段物理地址映射成用户态不可缓存 MMIO 窗口；分配一块**物理连续**的 DMA 内存。后者特意不用逐页 `proc_user_alloc`（那种方式每页独立映射，物理上散碎，对只认单一基址的设备是致命的），而是在内核身份映射区放一个静态 arena，地址即物理地址、无需释放，重复运行重映射到同一用户 VA 不泄漏窗口。
- 本仓现状：`kernel_v25/src/ce.c` 中 grep `pci` 命中 0 次，`mmio` / `dma_alloc` / `virt_to_phys` **无命中**；CE ABI 未暴露 PCI 配置、MMIO 映射与 DMA 分配原语。现有 DMA 用法（如 `kernel_v25/src/es1371.c:170` `DMA_PHYS` 静态缓冲）全部在内核侧完成。
- 差异性质：**A 上游确实更优**。这是用户态能直接驱动设备的最低硬件面；我方当前无此需求，但 ABI 一旦要扩，这套原语的选型（尤其“静态连续 arena 代替散页分配”的理由）直接可借。
- 可移植性与风险：MMIO 映射要配套页表项的不可缓存属性与域切换；DMA arena 是全局单份、一次一个 CE 使用，多实例语义需在 ABI 里写死。开放后必须限制可映射的物理区间。
- 预估工作量：6–10 人时（三个原语 + 页表属性 + arena 生命周期 + 自检）。
- 对应 14 件：**12 = K3 L2 兼容表**（CE ABI 扩面属于 L2 兼容表登记项）。
- 结论：**defer**。列为 ABI 候选扩展，不随 v25 主干开放；先把“为什么需要物理连续、为什么用静态 arena”记入 92-经验与判例，避免日后重走散页分配的弯路。

### D.4 用户态声卡编排：HDA codec 路由（pin→connection list→converter）、BDL 对齐、tag 0/1、ES1371 回退

- 上游证据：`extapp/playdrv/playdrv_ce.c:213-228` `route()` 递归沿 connection list 找 converter；`extapp/playdrv/playdrv_ce.c:234-261` `setup_codec()` 扫描 AFG/pin、`route(pin, 0)` 得 dac；`extapp/playdrv/playdrv_ce.c:283-307` `aligned_buf()` 页对齐 + 128B 子区对齐；`extapp/playdrv/playdrv_ce.c:350-355` BDL 表 `BDL_MAX_ENTRIES×16`、128B 对齐；`extapp/playdrv/playdrv_ce.c:346` `tag = ((vid>>16)==0x1af4u) ? 0 : 1`；`extapp/playdrv/playdrv_ce.c:639-674` ES1371 探测（`1274` Ensoniq/Creative）；`extapp/playdrv/playdrv_ce.c:1111-1121` 无 HDA 时回退 ES1371。
- 上游做法：【设备特定·QEMU HDA】用户态播放器先扫 codec 节点范围，找输出 pin，再从 pin 沿 connection list（verb `0xF02,i`）递归上溯到 converter（type 2/3/4），并在 pin 上选中到达 dac 的连接项；PCM 缓冲因 CE 逐页分配物理散碎，被拆成一页一段写进 BDL，靠 128B 对齐保证每个描述符地址满足 HDA 要求。tag 位按厂商 VID 区分：QEMU（0x1af4）tag 0，其余 tag 1。【设备特定·VMware ES1371】HDA 不存在时按 PCI class 0401 / `1274:1371` 回退到 ES1371 后端，单块 64 KiB 物理连续窗口切片使用；并检查 PCI 总线主位与 DMA 是否真正被接受，不可用时明确报错而不是静默无声。
- 本仓现状：`kernel_v25/src/es1371.c`（519 行）为**内核内联** ES1371 驱动，含 `PCI_COMMAND_MASTER` 置位（`es1371.c:125`）、静态 `dma_buf`（`es1371.c:170`）、`arm_dma/halt_dma`（`es1371.c:232-240`）；无 HDA codec 路由代码，也无用户态声卡 CE。grep `BDL` / `codec` / `connection` 在 `kernel_v25/src/` 无命中。
- 差异性质：**C 不适用 v25 边界**（声卡已由内核 ES1371 覆盖；用户态 codec 编排是另一条路线上的设备特定实现）。其中 codec 路由递归与“散碎缓冲拆 BDL + 对齐”的思路有参考价值，但不构成我方当前缺陷。
- 可移植性与风险：HDA 路由深度/节点数随 codec 变，`depth>5` 截断（`playdrv_ce.c:215`）是必要保护；tag 0/1 与厂商 VID 强绑定，属典型设备特定坑，照搬前必须在目标机型上实测。ES1371 后端还依赖总线主位与 VM 模型是否接受 ring（`playdrv_ce.c:775-792`）。
- 预估工作量：12–16 人时（若要在内核外复刻整套编排）；仅提炼路由/对齐思路入文档：1–2 人时。
- 对应 14 件：**12 = K3 L2 兼容表**（若未来开放用户态音频驱动，ABI 登记项）。
- 结论：**reject（移植）/ defer（建档）**。不移植用户态播放器；把“HDA pin→connection list→converter 递归、BDL 128B 对齐、QEMU 与非 QEMU tag 差异、ES1371 需查总线主位”作为设备特定判例记入 92-经验与判例，供将来接 HDA 时查阅。

---

## 二、网络协议栈

### D.5 多网卡分级探测链

- 上游证据：`src/net.c:2165-2177` `net_init()` 优先链 `e1000_init() → pcnet_init() → ne2k_init()`，全失败 `plog("no-nic")`；`src/net.c:37-42` 四个后端声明（e1000/pcnet/rtl8139/ne2k）；`src/net.c:1983` RTL8139 平面 RX ring 实现。
- 上游做法：启动时按固定优先级依次探测各 PCI 网卡，第一个初始化成功即定为活动后端，探测结果写进 `probe_buf` 供诊断命令查看；一套发送/轮询路径在后端间切换。
- 本仓现状：`kernel_v25/src/net.c:420-431` 优先 e1000（`e1000_probe/e1000_init`），失败再走 PCnet（`net.c:433+` `pci_find_pcnet`）；`kernel_v25/src/net.c:28` 引入 `e1000.h`。即双后端优先链，无 NE2000/RTL8139 回退。
- 差异性质：**B 只是另一种实现（我们更靠前）**。我方 e1000 轮询优先、无 IRQ 依赖，与上游路线一致；后端数量差异属于支持面宽窄，不是架构优劣。
- 可移植性与风险：补后端要各配一套寄存器布局与 ring 几何；当前 QEMU/VMware 目标机型 e1000+pcnet 已够。
- 预估工作量：1–2 人时/后端（仅在出现对应机型时）。
- 对应 14 件：无。
- 结论：**defer**。不为凑数量加后端；诊断里保留“当前后端 + 探测失败码”即可（我方已有 `NET_FAIL_*` 码）。

### D.6 TCP 4 槽连接表（每槽私有序列状态与接收缓冲）

- 上游证据：`src/net.c:201` `#define TCP_MAX_CONN 4`；`src/net.c:206-222` 连接结构（`seq/ack/rtx_time/rtx_tries/awaiting_ack/rtx_seq/rtx_len/rtx_data/rx_len`）；`src/net.c:224` `conns[TCP_MAX_CONN]`；`src/net.c:247` 每槽独立源端口 `0xE000+i`；`src/net.c:259-274` 槽位分配/释放；`src/net.c:195-199` 注释：每槽持有自己的序列状态与私有接收缓冲，发送缓冲仍共享。
- 上游做法：把单连接全局状态扩成固定 4 槽表，每槽独立 seq/ack/重传状态与私有 rxbuf，独立源端口；外部 API 以槽号（fd）寻址，收发前切换 `cur_conn`。
- 本仓现状：`kernel_v25/src/netstack.c:221-231` 为**单一** TCP 状态结构 `tcp`（`seq/rcv_next` + 单接收缓冲），`netstack.c:4` 注释明言“single simplified client connection”；grep `TCP_MAX_CONN` / `conns[` 无命中。
- 差异性质：**A 上游确实更优**（多连接并发是表驱动的直接收益）；但 v25 场景（单 HTTP/TLS 客户端一次性交换）单连接够用。
- 可移植性与风险：上连接表要同时改连接查找（按 `srcp` 匹配，`net.c:1772`）、发送缓冲共享约束与 fd 生命周期；4 槽是硬上限，超出需拒绝而不是覆盖。
- 预估工作量：6–8 人时（表 + 分配/释放 + 查找 + API 槽号化）。
- 对应 14 件：无。
- 结论：**defer**。待出现第二个并发连接需求（如浏览器多资源并发）再采；重传（D.7）先于多槽表落地。

### D.7 `net_tick()` 超时重传定时器（`30<<tries` 退避、5 次放弃）

- 上游证据：`src/net.c:2488-2518` `net_tick()`；`src/net.c:212-214` 注释：无重传时单丢包两端永久互等；`src/net.c:2499-2503` 超时 `30u << (rtx_tries>3 ? 3 : rtx_tries)`（300ms 起、封顶 2.4s）；`src/net.c:2505-2510` `rtx_tries>=5` 置 state 4（对端已走，失败 socket）；`src/net.c:2512-2516` 从原 `rtx_seq` 重发并恢复原 seq；`src/net.c:285-339` 自检：构造逾期段验证 1 次重传、5 轮后退役，无需真实对端。
- 上游做法：每次发送记录段内容、起始 seq、长度与标志位；有未确认段时，每个 tick 检查是否超过当前超时；超时则按退避间隔从原 seq 重发同一 slot 持有的段，重传计数 +1、刷新时间戳；连续 5 次未获 ACK 就把连接判死，不让调用方永久挂起。定时器逻辑自带离线自检（伪造逾期连接跑 `net_tick()`）。
- 本仓现状：`kernel_v25/src/netstack.c:6` 注释明言 “no retransmission - fine for the local slirp network in QEMU”；grep `awaiting_ack` / `rtx_tries` / `rtx_seq` / `net_tick` 在 `kernel_v25/src/` **无命中**。当前 TCP 发完即等 FIN/超时，丢包无重发。
- 差异性质：**A 上游确实更优**。这是本仓网络侧最明确的缺口：脱离 slirp 理想环境（真站点、弱网、丢包）后，单次丢包即可卡死下载。
- 可移植性与风险：重传缓冲需保留最后一段（上游共享发送缓冲 + 持一份 `rtx_data`）；退避上限与 5 次放弃阈值是经验值，可按我方超时基调调。必须配套“非 ESTABLISHED 状态不挂重传”的守卫（上游 `net.c:2500`）。
- 预估工作量：6–8 人时（发送留痕 + tick 扫描 + 退避/退役 + 自检桩）。
- 对应 14 件：**13 = D2b TLS 真站点**（真站点链路比 slirp 更容易丢包/握手重传，重传是 TLS 真站验收的前置稳定性项）。
- 结论：**adopt**。优先级高于多槽表；先在单连接上实现“留最后一段 + tick 重传 + 5 次判死”，自检用伪造逾期段离线验证。

### D.8 纯 ACK 释放重传槽

- 上游证据：`src/net.c:1803-1810` 纯 ACK（`flags&0x10 && dlen==0`）分支：若 ACK 号覆盖 `rtx_seq + rtx_len`，则 `awaiting_ack=0`、`rtx_tries=0`，释放重传槽。
- 上游做法：收到不带数据的 ACK 时，对照已持段的末序确认对端确实收到；覆盖到了就清掉“等待 ACK”标记与重传计数，下一段可正常进入等待；没覆盖到则不动重传状态。
- 本仓现状：`kernel_v25/src/netstack.c` 无重传槽概念，ACK 仅推进 `ack`/`rcv_next`（`netstack.c:353-402`）；无 `awaiting_ack` 释放逻辑（grep 无命中）。
- 差异性质：**A 上游确实更优**，但它是 D.7 的配套半边，不独立存在。
- 可移植性与风险：ACK 覆盖判定要按有符号差值比较回绕（上游 `(int32_t)(ackno - ...) >= 0`）；防止重复 ACK 把计数误清。
- 预估工作量：1–2 人时（随 D.7 一并落地）。
- 对应 14 件：**13 = D2b TLS 真站点**。
- 结论：**adopt**，与 D.7 同批合入；没有它，重传槽会在正常 ACK 后仍空转退避。

### D.9 按序接收、无乱序重组、无滑动窗口（边界项，不学当规范）

- 上游证据：`src/net.c:1813-1820` 数据段仅在 `seq == tcp_ack` 时入 rxbuf，否则丢弃；无乱序缓冲/重排；`src/net.c:1736` 窗口字段固定写 `16384`；`src/net.c:195-199` 每槽私有 rxbuf，长度受 `TCP_RX_MAX` 截断。
- 上游做法：接收严格按序，期望序之外的段不缓存、不重排；通告窗口是常量，不是按空闲缓冲计算的滑动窗口。这是微型栈的简化取舍，不是可移植的网络规范。
- 本仓现状：`kernel_v25/src/netstack.c:231` `TCP_WIN_ADV 32768`；`netstack.c:263-266` 注释：固定非零窗口（真实空闲窗口曾让 slirp 停在零窗口）；`netstack.c:376-400` 对乱序段按 `dseq != rcv_next` 计算偏移，跳过已收前缀、只存新数据并按实存量 ACK。我方已有间隙跳过逻辑与固定非零窗口，接收处理比上游这条路径更靠前。
- 差异性质：**C 不适用 v25 边界**（明确不作为规范借鉴）。上游“按序无窗口”是其简化约束；我方保留“固定非零窗口 + 前缀跳过”的现状即可，不回退到无间隙处理。
- 可移植性与风险：若未来上真滑动窗口，需另做空闲量计算与窗口更新；当前不必动。
- 预估工作量：0（不移植）。
- 对应 14 件：无。
- 结论：**reject**。仅在判例里注明“上游按序接收是微型栈取舍，勿当作 TCP 接收模型参照”。

---

## 三、CDE 与 GUI

### D.10 CDE 内核态桌面核心 + CE 事件 API（320×200，代际对照，不移植）

- 上游证据：`src/cde.c:1-28` 头注：CDE 核心持有桌面/窗口/控件/菜单/鼠标光标/事件队列，GUI CE 程序不碰帧缓冲与 8042，只经 `cde_*` 调用建 UI、`cde_poll_event()` 读事件；`src/cde.c:28` 显示 `320x200 indexed`；`src/cde.c:16-25` 窗口框架、控件集、键盘焦点、下拉菜单、任务栏；`CDE_NOTES.md:4-32` 判例结构；`DESKTOP_SHELL_NOTES.md:4-42` 窗口管理器审查与有意不做清单。
- 上游做法：桌面环境内核化，用户程序通过一套结构化控件 API 描述界面，事件由内核排队回读；320×200 索引色、IRQ12 鼠标 + 轮询键盘。NOTES 里另记了“有意不做（高风险，避免引入 bug）”的边界清单。
- 本仓现状：我方为块化 GUI 代际：`kernel_v25/src/gui/compose.c:1-7` 帧调度/damage 合并/统计打点（100Hz 节拍、damage 矩形上限 16、只合成脏区）；`gui/` 下 `chrome.c / layout.c / term.c / settings.c / browser.c / popover.c / shadows.c` 等一套自有块模型与 24 位渲染后端（`be_vbe24.c` 等）。代际、分辨率、渲染管线、控件模型均不同。
- 差异性质：**B 只是另一种实现（我们更靠前）**，且含 **C 不适用 v25 边界**：320×200 索引色 CDE 与我方 24 位块化桌面不是同一代，**禁止建议“移植 CDE”**。
- 可移植性与风险：可借的只有思路层：①“客户端不直接碰帧缓冲/输入硬件，经 API + 事件队列”的隔离原则；②NOTES 里“有意不做”的边界清单写法。控件外观、窗口几何、任务栏形态一律不搬。
- 预估工作量：0（不移植）；思路提炼入文档 1 人时。
- 对应 14 件：无。
- 结论：**reject（移植 CDE）/ adopt（两条思路）**：保持我方块化 GUI；把“UI 客户端与帧缓冲/输入硬件隔离”“维护一份‘有意不做’边界清单”记入 GUI 设计规约。

### D.11 job 层：进程 + 两条固定管道 + 非阻塞轮询 + 丢字节计数

- 上游证据：`src/job.c:11-12` `JOB_OUT_CAP 8192` / `JOB_IN_CAP 1024`；`src/job.c:14-27` 作业记录（pid、退出码、closed、dropped、out 缓冲、in 环形队列）；`src/job.c:82-104` `job_spawn_two` / `job_spawn`；`src/job.c:108-124` `job_write_out` 满则记 `dropped`；`src/job.c:137-156` `job_push_in` 环满即止；`src/job.c:160-173` `job_read_line` 轮询间隙 `hlt` 睡眠而非自旋；`src/job.c:176-185` `job_state` 经 `proc_peek` 看僵尸/退出码。
- 上游做法：一个后台作业 = 一个进程 + 两条固定容量缓冲（输出 8 KiB、输入 1 KiB），缓冲内嵌在记录里，启动不会因堆碎片失败、未回收只占一个槽。写满时不阻塞调用方，溢出字节计入 `dropped`；读输入是轮询 + `hlt` 让出，不空转；作业状态通过 peek 进程僵尸态与退出码判断，关闭时杀进程并回收。
- 本仓现状：`kernel_v25/src/shell.c:119-164` 有重定向/管道/后台（`parse_redir` / `redir_arm` / `pipe_to`），走任务 ring/pipe 路径；`kernel_v25/src/task.c` 为每任务 8 KiB 内核栈（`task.c:142-143`）。grep `job_t` / `job_spawn` / `dropped` 在 `kernel_v25/src/` **无命中**：没有独立的“作业”抽象层，也没有管道满时的丢字节计数与非阻塞轮询让位约定。
- 差异性质：**A 上游确实更优**（作业封装、固定容量、丢字节可观测、轮询不让出 CPU 这几点是可直接借鉴的工程做法）；但与我方现有 task/pipe 路径是两种组织方式。
- 可移植性与风险：固定容量对长输出命令偏紧，`dropped` 计数必须可见（诊断/日志）才不是静默丢数据；`hlt` 轮询依赖桌面/对端在另一任务喂队列，语义要写清。
- 预估工作量：4–6 人时（作业记录 + 双缓冲 + dropped 计数 + 非阻塞读 + 状态/回收）。
- 对应 14 件：无。
- 结论：**adopt（局部思路）/ defer（整层）**：先补两项低成本改进——管道/缓冲满时记溢出计数、轮询读输入时空隙 `hlt` 让出；整层 job 抽象待后台任务增多再评估。

---

## 四、测试与诊断工程化

### D.12 `qrun.py` 无头运行器：环境变量注入（`QRUN_EXTRA/QRUN_DRIVE/QRUN_ISO/QRUN_MEM`）+ monitor 截图

- 上游证据：`build/qrun.py:31-41` `_disk_args()`：`QRUN_NO_DISK` / `QRUN_DRIVE` 整体替换盘参数；`build/qrun.py:45` `QRUN_EXTRA` 额外 QEMU 参数；`build/qrun.py:46-53` `QRUN_ISO` / `QRUN_MEM`；`build/qrun.py:57-66` `-display none` + 串口落盘 + HMP monitor；`build/qrun.py:111-135` `read_screen()` 经 monitor `xp /400bx 0xB8000` 分批 dump 文本帧缓冲；`build/qrun.py:105-108` `sendkey` 逐键键入；`build/qrun.py:142-144` `--screen` 一次性截图。
- 上游做法：一个脚本完成“起无头 QEMU → 等提示符 → 键入命令 → 回收串口尾 + 屏幕文本”，盘/镜像/内存/额外参数全走环境变量覆盖，便于门禁脚本换盘（AHCI 挂法等）而不改脚本。
- 本仓现状：`tests/qemu_driver.py:129-140` 无头启动（`-display none` + 每驱动独立 monitor 端口，PID 安全）；`qemu_driver.py:187` `sendkey`、`:208` `type_text`、`:212` 起经 monitor 读 VGA 文本帧缓冲；`tools/gate_all.sh:1-18` 六门禁单一入口 + sha 戳日志。我方驱动在端口分配/进程安全上比上游更靠前；但 grep `QRUN_EXTRA` / `QRUN_DRIVE` / `QRUN_MEM` 在 `tools/ tests/` 无命中：盘参数与额外 QEMU 参数没有环境变量覆盖层。
- 差异性质：**B 只是另一种实现（我们更靠前）**。无头 monitor 驱动我方已具备且更安全；缺的只是参数注入的环境变量口子。
- 可移植性与风险：环境变量覆盖要留默认值与校验；`sendkey` 节奏（0.12–0.22s）沿用我方现有取值即可。
- 预估工作量：2–3 人时（盘/镜像/额外参数 env 覆盖 + 一个一次性截图入口）。
- 对应 14 件：无。
- 结论：**adopt（小改）**：给 `qemu_driver`/门禁封装加 `QEMU_EXTRA` / `QEMU_DRIVE` / `QEMU_MEM` 覆盖口子；其余保持我方 PID 安全驱动不动。

### D.13 `patch_work_iso.py`：ISO 内 `kernel.bin` 记录/extent 校验

- 上游证据：`build/patch_work_iso.py:53-57` 注释：模板里已有旧 `kernel.bin` 记录，追加第二条会被 GRUB 取**同名首条**，新内核闲置；`build/patch_work_iso.py:58-69` 改为**修补既有记录**的 LBA/大小；`build/patch_work_iso.py:70-71` 命中多条 `kernel.bin` 直接报错退出；`build/patch_work_iso.py:80-81` 根目录溢出检查；`build/patch_work_iso.py:90` `assert len(out) == newvol*B` extent 长度断言。
- 上游做法：往 GRUB 模板 ISO 末尾追加新内核前，先解析根目录记录：同名记录存在就原地改它的 extent（LBA/大小），不存在才追加；同名记录多于一条视为模板损坏报错；最后断言镜像总扇区数与 PVD 新卷一致。坑点本质：ISO9660 同名首条优先，静默追加会一直启动旧内核。
- 本仓现状：`kernel_v25/build/patch_work_iso.py:16-37` `assert_kernel_fresh()` 源文件新鲜度守卫；`:44` grub.cfg 引导模式唯一性断言；`:112` extent 长度断言；另设独立载荷校验 `tools/verify_iso_payload.py:1-18`：从 ISO 内载荷中段锚点定位偏移、取等长切片做 sha256，断言“镜像里就是这份 kernel.bin”（事实链 ①PE→bin ②bin→ISO ③ISO 内 bin 段 sha==bin sha）；`tools/gate_all.sh:81` 调用该脚本把载荷 sha 戳进门禁日志。我方在“载荷是不是当前构建产物”上比上游更严格（sha 切片比对 vs extent 修补）。
- 差异性质：**B 只是另一种实现（我们更靠前）**。我方已有新鲜度守卫、grub 模式断言、extent 断言与载荷 sha 比对；上游独有的一条经验是“同名记录首条优先 → 必须原地修补且禁止多条”。
- 可移植性与风险：需核对我方 `patch_work_iso.py:64-103` 根目录重建是否同样原地修补既有 `kernel.bin` 记录、是否对“多条同名”报错；若当前是“解析后追加”，存在同类静默旧内核风险。
- 预估工作量：1–2 人时（补同名记录修补 + 多条报错守卫；sha 比对已具备）。
- 对应 14 件：无。
- 结论：**adopt（核对补洞）**：检查我方 ISO 打包脚本的同名记录处理，缺哪条守卫补哪条；载荷 sha 校验维持现状。

### D.14 “每个坑一篇 NOTES”：现象 → 根因 → 修法 → 验收 的判例结构

- 上游证据：`CDE_NOTES.md:4-32`（18.1 现象 / 18.2 根因 / 18.3 修复 / 18.4 验收）；`CDE_NOTES.md:117-139` 表格化“现象｜根因｜修复”；`DESKTOP_SHELL_NOTES.md:9-26` 本轮三个真 bug + 修法；上游共 10 篇 `*NOTES.md`（CDE / DESKTOP_SHELL / FAT32_BPB / GCC_CRASH_FIX / HDD_BOOT / LIMITS_AND_EXEC / MOUSE_API_CEVER / PCNET_FIX / PLAYDRV / SATA_SMP）。
- 上游做法：每踩一个设备/工具链/图形坑，单独立一篇笔记，固定四段：现象（在哪个模拟器/什么输入下看到什么）→ 根因（寄存器/缓冲区/裁剪符号/协议语义层面为什么）→ 修法（改了哪处、怎么改）→ 验收（怎么复跑确认修好，含无头截图/自检命令）。部分篇目另列“已知边界 / 有意不做”。
- 本仓现状：`docs/developer/92-经验与判例/` 现有 4 份：`CatOS-内核问题清单.md`（分类编号追加条目，含确认值/影响/规避/发现版本）、`experience.md`、`history.md`、`README.md`。结构同构（都是踩坑沉淀），但形态是**汇总清单**：一条目内记影响与规避，未按“现象→根因→修法→验收”四段成文，也少见可复跑的验收步骤。
- 差异性质：**A 上游确实更优**（判例的可复跑验收段是我方清单偏弱处）；但整体思路同构，不是空白。
- 可移植性与风险：不需要为每个小问题单开文件；可在现有清单条目模板里补“根因 / 验收（复跑命令或自检桩）”两段。注意验收必须写可执行步骤（无头命令、自检、截图路径），不写“已修好”结论。
- 预估工作量：模板改造 2 人时；存量判例回填按坑滚动补，约 0.5–1 人时/篇。
- 对应 14 件：无。
- 结论：**adopt（补两段）**：在 92-经验与判例 的条目模板里固化“现象 / 根因 / 修法 / 验收”四段，验收必须带可复跑命令；优先回填网络重传、ISO 打包、声卡总线主位这几类已踩坑。

---

## 附：结论速览

| 编号 | 机制 | 判级 | 结论 |
|---|---|---|---|
| D.1 | 驱动注册表（一进程一驱动/端口配额/孤儿收养） | A | defer |
| D.2 | `/dev` 内核侧通道 + IRQ 归属计数 | A | defer |
| D.3 | CE PCI/MMIO/物理连续 DMA 原语 | A | defer（记 ABI 候选） |
| D.4 | 用户态 HDA/ES1371 编排（路由/BDL/tag） | C | reject 移植 / defer 建档 |
| D.5 | 多网卡分级探测链 | B | defer |
| D.6 | TCP 4 槽连接表 | A | defer |
| D.7 | `net_tick()` 超时重传（退避/5 次判死） | A | **adopt** |
| D.8 | 纯 ACK 释放重传槽 | A | **adopt**（随 D.7） |
| D.9 | 按序接收无窗口架构 | C | reject（不当规范） |
| D.10 | CDE 内核桌面 + 事件 API | B/C | reject 移植 / adopt 两条隔离与边界思路 |
| D.11 | job 层（双固定缓冲/非阻塞轮询/dropped 计数） | A | adopt 局部思路 / defer 整层 |
| D.12 | qrun 无头运行器 env 注入 + 截图 | B | adopt 小改（env 覆盖口子） |
| D.13 | ISO 内 kernel.bin 记录/extent 校验 | B | adopt 核对补洞 |
| D.14 | 每坑一篇 NOTES 四段判例结构 | A | adopt（补根因/验收两段） |

一句话摘要：上游真正值得搬的是 TCP 重传定时器与 ACK 释放槽（D.7/D.8，服务 D2b 真站点），其次是 job 层的丢字节计数与让位轮询、ISO 同名记录守卫和四段式判例；驱动注册表/CE 硬件原语属未来开放路线先建档，CDE 桌面与按序无窗口网络架构一律不照搬。
