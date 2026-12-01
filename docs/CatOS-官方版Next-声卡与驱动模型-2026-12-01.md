# 官方版 CatOS-Next 声卡与驱动模型学习（2026-12-01）

学习对象：`Nothing-Left2024/CatOS-Next` @ `fe617f23d3664d48cbecc8a6db3df89189c06312`
（Apache-2.0，浅克隆 4.9 MB）。只读代码与笔记，未拷入本仓。

---

## 0. 一句话结论

**官方版没有内核声卡驱动。** 音频是一个自带驱动的用户态程序 `play.ce`：
它自己扫 PCI、映射 MMIO、申请连续 DMA 缓冲、驱动 Intel HDA 或 ES1371，
自己解 WAV/MP3；内核只提供 PCI 配置空间、MMIO 映射、物理地址、连续 DMA、
流式读文件这几组通用原语。

它的“驱动模型”也不是 Linux 式 probe/bind，而是一张 **builtin + user 驱动表**：
用户驱动是一个普通 `.ce`，运行时 `drv_register()` 绑定进程并领取一段 IO 端口，
退出即撤销；MMIO 和 PCI 配置空间不做归属仲裁，靠“用户驱动自己拥有设备”的信任模型。

---

## 1. 音频代码位置与产物

| 内容 | 位置 |
|---|---|
| 自包含播放器 | `extapp/playdrv/playdrv_ce.c` |
| 定点 MP3 解码 | `extapp/playdrv/mp3/minimp3.c` + `mp3_tables.inc`（630 KB，入库） |
| 构建 | `extapp/playdrv/build.sh` → `extapp/bin/play.ce` |
| 设计/踩坑 | `PLAYDRV_NOTES.md` |
| 打包 | `build/gen_builtin.py:ensure_play_ce()` 发现 `play.ce` 缺失就现场编译 |

`play.ce` 不是“调用内核声卡 API 的播放器”，而是**设备驱动 + 解码器 + 播放器三合一**。
内核里搜不到 `snd_`/`audio` 驱动，只有 CE API 的通用硬件原语。

---

## 2. 它依赖的五组内核原语

| ABI | 原语 | 谁在用 |
|---|---|---|
| 2.23 | `pci_conf_read/write` | 扫 PCI、开 MEM/IO + bus master、取 BAR |
| 2.23 | `mmio_map(phys,size)` | 把 HDA BAR 映射进 CE 地址空间（UC） |
| 2.23 | `virt_to_phys(ptr)` | 把 CORB/RIRB/BDL/用户缓冲的 VA 换成设备可用的 PA |
| 2.24 | `stream_open/size/read/close` | 顺序读任意大小 MP3/WAV（绕开 128 KB 编辑器视图） |
| 2.25 | `dma_alloc(size)` | 拿物理连续的 PCM 环（ES1371 只有一个基址寄存器） |

`dma_alloc` 的实现很值得注意：不是一个通用 DMA 分配器，而是**一块 64 KiB 静态内核数组**
`ce_dma_arena`（恒等映射，数组地址就是物理地址），映射到固定的用户窗口
`0x2390000..0x23E0000`；重复调用重映射同一批页，不泄漏、不 free，一次只服务一个 CE。
MMIO 另有固定 scratch `0x23E0000..0x23F0000`，和主线程栈、用户线程栈、syscall stub 页错开。

---

## 3. Intel HDA 路径（用户态）

### 3.1 控制器复位与命令环

1. `GHC` 在 BAR+0x08：写 0 → 等 2ms → 写 1，轮询 `GHC.RST` 清零，再等 20ms。
2. CORB/RIRB 各 512 B，物理地址写 `CORBLBASE/RIRBLBASE`，大小寄存器置 1。
3. `CORBCTL/RIRBCTL` 开 DMA；`RIRBSTS` 清中断；`CORBSIZE/RIRBSIZE` 设 2/3。
4. 命令字：`codec<<28 | nid<<20 | verb<<8 | payload`；写 CORB 后敲 `CORBWP`，
   轮询 `RIRBWP` 变化，从 RIRB 第二 dword 取响应。

### 3.2 Codec 路由：不是“取第一个 DAC”

`setup_codec()` 的顺序是：

- 读根节点 `0xF00/0x04` 拿子节点范围，找 `0xF00/0x05 == 1` 的 Audio Function Group；
- 在 AFG 下找 widget type 0（DAC）和 type 4（Pin Complex）；
- 选 Pin 时优先 `cap & (1<<4)`（存在）且 `config device == 1`（内置扬声器/线路输出）；
- 从 Pin 出发，读 `0xF00/0x0E` 连接列表长度、`0xF02/i` 连接项，递归找到 DAC；
- 对 Pin/Converter 逐级写 `0x701`（SET_CONNECTION_SELECT）把通路接通。

这印证了 `PLAYDRV_NOTES` 的话：真实 codec 不能直接拿 AFG 里第一个 DAC，
必须走 **pin → connection list → converter**，否则 QEMU 能响、VMware 静音。

### 3.3 流描述符与 BDL

- 输出流基址：`0x80 + ISS*0x20`，ISS 取自 `GCAP` 的 bit8..11。
- `SD_CTL`（+0x00）：`SRST=1` 复位，`RUN=2` 启动；stream tag/number 通过 +0x02
  字节写（32 位寄存器的 bit16..23）。
- `SD_CBL=整环字节数`，`SD_LVI=最后描述符索引`，`SD_BDPL=BDL 物理地址`。
- BDL 条目 16 B：`addr lo / addr hi / length / flags`；**地址必须 128 B 对齐**，
  长度第三 dword **不要置 IOC**（`IOC<<31 | length` 会把最后一条写成 ~2 GB，
  VMware 校验 `sum(length)==CBL` 失败，报 DESE、清 RUN、LPIB 不动）。
- 因为 CE 的 `alloc()` 逐页映射、物理不连续，播放器把每个 4 KiB 页拆成一条 BDL，
  6 段 × 96 KB，整环一次启动，靠 LPIB 增量累计判断播放位置，不依赖中断。

### 3.4 HDA 三个“只在真实 codec 上暴露”的坑

1. `SET_CONVERTER_STREAM_CHANNEL(0x706)` 的 payload 是 **`(tag<<4) | channel`**；
   只写 tag 会落进 channel 位，DMA 照跑、寄存器全对、就是没声。
2. BDL 地址必须 128 B 对齐。
3. BDL 长度不要带 IOC 位；用 LPIB 轮询判完成。

另外：QEMU 的 HDA（vendor `0x1af4`）用 stream tag 0，真实 codec/VMware 用 tag 1；
tag 0 表示“未分配”。

---

## 4. ES1371 / AC'97 路径（用户态）

### 4.1 设备与端口

- PCI：`1274:1371/1373/5880/5000`，class `0401`，BAR0 必须是 IO 空间。
- 写 PCI command `|= 0x05`（IO decode + bus master），返回 `BAR0 & 0xFFFE`。
- `drv_register("play-ce", DRV_KIND_CHAR, io_base, 64)` 领取 0x40 字节端口窗口，
  之后所有寄存器都走 `drv_in/drv_out(port,32)`。

### 4.2 初始化顺序（顺序是承重的）

1. `STATUS bit5=1` 软复位，等自清。
2. `CONTROL/SERIAL/LEGACY=0`。
3. **AC'97 warm reset**：`CONTROL bit14=1`，读回，等 20ms，清 0；不起 AC-link
   位时钟，后面所有 codec 访问都会超时、混音器停在 mute。
4. SRC：置 bit22，清 0x00..0x7F 的 SRC RAM，写 DAC1/DAC2 truncation/integer、
   DAC 音量 1.0，再清 bit22；然后 `es_set_rate(44100)`。
5. codec 复位 `0x00=0`，等 300ms，轮询 `0x7C` 直到非 0/非 0xFFFF；
   写 `0x02`（master）、`0x18`（PCM out）为 0x0000（0 dB，非 mute），`0x0A=0` 关 beep。

### 4.3 播放环

- DAC1 只有**一个**物理基址寄存器，所以 PCM 环必须物理连续 → `dma_alloc`。
- 环最大 **48 KiB**（3×16 KiB）；64 KiB 会让帧计数器停在末值、引擎不再取数。
- `D1_DEF` 单位是 **DWORD 数减一**；`D1_FRAMES` 高 16 位是 **AC'97 帧计数器**
  （一帧每声道一个采样），不是字节数、也不是 16 位字数。
- 写 `SERIAL bit7` 置 1 再清 0，强制计数器重装；不敲这一下引擎一个字节都不取。
- 启动后等 ~120ms，帧计数器仍不动就快速失败；VMware 的 ES1371 模型会丢弃
  PCI bus-master 位（写 `cmd|0x05` 读回 `0x00`），没有总线主控就不可能 DMA。

### 4.4 一个上游小 bug（读代码发现）

`es_pci_cmd` 声明后**从未赋值**（`es_probe()` 读完 `cmd` 只写回 PCI，没有存进
`es_pci_cmd`），所以失败分支永远打印 `PCI cmd=00`，即使实际 bus master 已开。
只影响错误提示，不影响播放路径；我们若移植这段，应把写回后的 `cmd` 存下来再判断。

---

## 5. 驱动模型：表 + 端口租约，不是内核驱动框架

### 5.1 两类驱动

`include/driver.h` / `src/driver.c`：

- **builtin**：编进内核，启动时登记（`ata-pio`、`ahci`、`atapi`、`pcnet`、`e1000`、
  `vga-text`、`ps2-kbd`、`ps2-mouse`、`pci`），只用于展示和占名。
- **user**：普通 `.ce` 运行时 `drv_register(name, kind, io_base, io_count)`：
  - 绑定当前进程，一个进程只能拥有一个驱动；
  - 端口范围 ≤ `DRV_IO_MAX=64`（从 8 放宽，就是为了 ES1371 的 0x40 窗口）；
  - 表满 16 条；重名但原 owner 已死则“认领”旧条目；
  - 进程退出 `owner_pid=-1`、`io_count=0`，条目保留供 `drivers` 查看。

### 5.2 访问控制只覆盖 IO 端口

`drv_in/drv_out` 检查调用者是否在租约范围内；**MMIO、PCI 配置空间不检查归属**：
任何 CE 都能 `pci_conf_write`、`mmio_map` 任意物理页。这是“用户态驱动拥有设备”的
信任模型，不是多用户安全模型；没有 IOMMU，也没有设备仲裁。

### 5.3 数据面与中断

- `drv_attach(name)` 发布 `/dev/<name>`，内核侧 1 KiB 环形缓冲（4 个通道），
  `drv_push`/`drv_pull` 双向传数据；适合传感器、状态行，不适合大块 PCM。
- `drv_irq_claim(irq)` 只登记“这条 IRQ 归哪个 pid”，IRQ 处理里只 `count++`；
  驱动用 `drv_irq_poll(irq)` 取走计数。中断上下文不回调用户态，避免重入/栈问题。
- `drvload -d` 让驱动常驻后台，`sleep_ticks()` 以 10ms  tick 休眠；`irqtest/irqstat` 验证。

### 5.4 持久化与自动加载

`/etc/drivers.conf` 一行 `path|name`；`drvinstall FILE.ce` 先运行一次，只有真的
`drv_register` 成功才写入配置；`drvuninstall` 删除；开机 `driver_autoload()` 逐个
`ce_run_nested()`，坏驱动只能失败自己。没有可加载内核模块（LKM），内核始终单二进制。

---

## 6. 与我们的 CatOS v2.82 对比

| 维度 | 官方 CatOS-Next | 我们（v2.82） |
|---|---|---|
| 声卡架构 | 无内核声卡；`play.ce` 用户态自带驱动 | 内核 `src/snd.c`：SB16 ISA + ES1370/1371 PCI |
| HDA | 用户态完整支持（QEMU/VMware） | 不支持 |
| ES1371 | 用户态支持；VMware 模型快速失败 | 内核支持，已有 `sndinfo` 诊断 |
| 解码 | 用户态 WAV + 定点 MP3 | 以内核/命令路径为主，未做用户态 MP3 |
| PCI/MMIO | CE 直接读写 PCI 配置、映射 MMIO | 驱动在内核内部做 |
| 连续 DMA | 64 KiB 静态 arena + 固定 VA，单 CE | 内核静态缓冲 |
| 驱动模型 | builtin + user 表、IO 端口租约、IRQ 计数、`/dev` 通道、`/etc/drivers.conf` | 无通用用户驱动模型；驱动编进内核 |
| 安全边界 | 单用户信任模型，MMIO/PCI 不仲裁 | 有多用户/ACL，若开放用户驱动必须加 capability |

---

## 7. 可借鉴与不建议照搬

**值得借鉴**

1. HDA 的完整初始化/路由/BDL 序列，可作为我们内核 `snd.c` 的第三个 backend
   （`SND_BACKEND_HDA`），直接补上 VMware/QEMU HDA 兼容。
2. `SET_CONVERTER_STREAM_CHANNEL=(tag<<4)|channel`、BDL 128B 对齐、长度不带 IOC、
   LPIB 轮询这四条硬约束，能避免“寄存器全对但没声”。
3. ES1371 的 48 KiB 上限、`D1_DEF` DWORD-1、`D1_FRAMES` 帧计数、`SERIAL bit7`
   重装，可用来核对我们的 `es1371.c` 是否踩了同一批坑。
4. 用户态驱动的“原语最小集”思路：PCI 配置、MMIO、PA、连续 DMA、流式文件；
   如果未来要把音频移出内核，这五组原语就是最小 ABI。

**不建议直接照搬**

1. 把任意 MMIO/PCI 配置开放给所有 CE：我们是多用户 + ACL 系统，必须先有
   “设备能力（capability）/设备归属”门控，否则普通用户程序可改任意 PCI 设备。
2. 单一 64 KiB DMA arena + 固定 VA：只够一个播放器，无法支持并发音频/多驱动；
   要产品化至少要做 per-device 分配与回收。
3. 把 HDA 逻辑塞进 `play.ce` 而不做内核 backend：会失去内核对设备的统一电源/
   热插拔/多用户仲裁；我们当前 `snd.c` 架构下，先加内核 HDA backend 更合身。

---

## 8. 复现与验证（官方仓库）

```sh
git clone --depth 1 https://github.com/Nothing-Left2024/CatOS-Next.git
cd CatOS-Next
sh extapp/playdrv/build.sh          # 产出 extapp/bin/play.ce
sh build.sh iso                    # 干净克隆也可，自动补 play.ce
```

QEMU HDA 抓音：`python tools/hosttest/qemu_playdrv_capture.py 12`
（判据：PCM peak > 100、有声窗口占比高；全 0 的 bigtest.mp3 不能证明解码正确）。
VMware：`.vmx` 必须 `sound.virtualDev = "hdaudio"`，`"hda"` 会被静默改成 SB16；
ES1371 模型没有 bus master，不要用。

## 9. 代码索引

- `PLAYDRV_NOTES.md`：设计、API 版本、实测矩阵、HDA/ES1371 坑表
- `extapp/playdrv/playdrv_ce.c`：HDA `hda_init/setup_codec/cyclic_start`，
  ES1371 `es_probe/es_init/es_start`，WAV/MP3 解码与环形 refill
- `include/driver.h` / `src/driver.c`：驱动表、端口租约、`/dev` 通道、IRQ 计数、`/etc/drivers.conf`
- `include/ce.h` §API 2.23–2.25：PCI/MMIO/PA、stream、dma_alloc
- `src/ce.c`：`api_mmio_map`、`api_virt_to_phys`、`api_dma_alloc`、`api_stream_*`
- `src/paging.c`：`USER_DMA_SCRATCH=0x2390000`、`USER_MMIO_SCRATCH=0x23E0000`
- `src/pci.c`：共享 PCI 配置空间与 class 枚举
- `MODERN_OS_ROADMAP.md`：Phase 9/9b/9c/9d 驱动模型落地记录
