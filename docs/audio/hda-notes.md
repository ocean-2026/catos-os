# CatOS Intel HDA 播放驱动 — 实现笔记（feat/audio-hda）

> 范围：仅播放（playback）。控制器探测、CORB/RIRB verb 收发、codec/widget
> 枚举、一个 Audio Output Converter（widget type 0）、48 kHz / 16 bit / 立体声、
> 双 16 KiB 缓冲 + 2 条 BDL、IOC 中断判完成。采集、pin 路由协商、混音器枚举、
> 多 codec、position buffer 模式均不在本版本内。
>
> 源码：`kernel_v25/src/hda.c`、`kernel_v25/include/hda.h`；宿主自测：
> `tests/hda_pack_selftest.c`。

## 1. 核对依据（QEMU v6.2.0 源码，tag `v6.2.0`）

下列结论直接来自 QEMU 源码，不是通用 HDA 传闻：

| 文件 | 用途 |
|---|---|
| `hw/audio/intel-hda.c` | 控制器仿真、寄存器表 `regtab[]`、流/DMA/中断行为 |
| `hw/audio/intel-hda-defs.h` | 寄存器偏移、位定义、verb / 参数 ID、widget 类型 |
| `hw/audio/hda-codec.c` | codec verb 分发、格式解析 `hda_codec_parse_fmt()`、增益/静音 |
| `hw/audio/hda-codec-common.h` | `hda-duplex` 节点表、widget cap、连接列表 |

设备 ID（`intel-hda.c` class_init）：vendor `0x8086`，device `0x2668`
（`intel-hda` / ich6）或 `0x293E`（`ich9-intel-hda`）。BAR0 是 **memory BAR**，
区域 `0x4000` 字节（16 KiB + `0x2000` alias）。

## 2. 控制器寄存器偏移（BAR0 内偏移）

| 偏移 | 名 | 宽度 | 说明 |
|---|---|---|---|
| `0x00` | GCAP | u16 | RO。bit0 64bit；bits1-2 NSDO；bits3-7 BSS；bits8-11 ISS；bits12-15 OSS |
| `0x02` | VMIN | u8 | 主版本次号 |
| `0x03` | VMAJ | u8 | 主版本号 |
| `0x08` | GCTL | u32 | bit0 RESET，bit1 FCNTRL，bit8 UNSOL |
| `0x0C` | WAKEEN | u16 | |
| `0x0E` | STATESTS | u16 | codec 存在位（bit per cad），W1C |
| `0x20` | INTCTL | u32 | bit31 全局使能，bit30 控制器使能，bits7:0 流使能 |
| `0x24` | INTSTS | u32 | 同上位图，W1C；bit30 控制器，bits7:0 流 |
| `0x40` | CORBLBASE | u32 | 命令环物理地址低 32 位（低 7 位保留） |
| `0x44` | CORBUBASE | u32 | 高 32 位（本驱动恒 0） |
| `0x48` | CORBWP | u16 | 写指针（低 8 位）；写入触发命令排空 |
| `0x4A` | CORBRP | u16 | 读指针；bit15 复位 |
| `0x4C` | CORBCTL | u8 | bit1 RUN（DMA 使能），bit0 CMEIE |
| `0x4D` | CORBSTS | u8 | bit0 CMEI，W1C |
| `0x4E` | CORBSIZE | u8 | 项数/尺寸编码（QEMU 复位 `0x42`，本驱动不改） |
| `0x50` | RIRBLBASE | u32 | 响应环物理地址低 32 位 |
| `0x54` | RIRBUBASE | u32 | 高 32 位 |
| `0x58` | RIRBWP | u16 | 响应写指针；bit15 写 1 复位指针 |
| `0x5A` | RINTCNT | u16 | 每中断响应数；**必须 >0**，否则 CORB 停止排空 |
| `0x5C` | RIRBCTL | u8 | bit0 IRQ_EN，bit1 DMA_EN，bit2 OVERRUN_EN |
| `0x5D` | RIRBSTS | u8 | bit0 IRQ，bit2 OVERRUN，W1C |
| `0x5E` | RIRBSIZE | u8 | |
| `0x60` | ICW | u32 | 即时命令（本驱动未用） |
| `0x64` | IRR | u32 | 即时响应 |
| `0x68` | ICS | u16 | bit0 BUSY，bit1 VALID |

### 2.1 流描述符（stream descriptor）

QEMU 流编号：IN0..IN3 = sd 0..3，OUT0..OUT3 = sd 4..7；
`ST_REG(n,o) = 0x80 + n*0x20 + o`。本驱动用 **OUT0 = sd 4，基址 `0x100`**。

| 流内偏移 | 名 | 宽度 | 说明 |
|---|---|---|---|
| `0x00` | SD_CTL | u32 | bit0 SRST，bit1 RUN，bits23:20 stream tag |
| `0x03` | SD_STS | u8 | 状态字节（见下），W1C |
| `0x04` | SD_LPIB | u32 | 已播字节位置（只读回读） |
| `0x08` | SD_CBL | u32 | 整环字节数 |
| `0x0C` | SD_LVI | u16 | 最后有效 BDL 索引（低 8 位） |
| `0x12` | SD_FORMAT | u16 | 流格式字 |
| `0x18` | SD_BDLPL | u32 | BDL 物理地址低 32 位（低 7 位保留） |
| `0x1C` | SD_BDLPU | u32 | 高 32 位 |

SD_STS 状态位（状态字节在控制器 dword 的最高字节，Linux/QEMU 同布局）：
`0x04` COMPLETE（BCIS），`0x08` FIFO_ERR，`0x10` DESC_ERR，`0x20` FIFO_READY。

### 2.2 BDL 条目（16 字节，小端）

| 偏移 | 字段 | 宽度 |
|---|---|---|
| `0x00` | addr_lo | u32 |
| `0x04` | addr_hi | u32 |
| `0x08` | len | u32 |
| `0x0C` | flags | u32，bit0 = IOC |

`bentries = LVI + 1`；`CBL` = 环内总字节数。IOC 条目播完后，控制器在
SD_CTL 置完成位并把对应流号映射到 INTSTS 流位（`intel_hda_xfer` /
`intel_hda_update_int_sts`）。

## 3. Verb 编码与收发序列

### 3.1 Verb 字布局

控制器拆分（`intel_hda_send_command`）：

```
cad  = (word >> 28) & 0x0f
nid  = (word >> 20) & 0x7f
data =  word        & 0xfffff
```

4/16 位 verb：`verb = (data >> 8) & 0xf00`，`payload = data & 0xffff`；
12/8 位 verb（`0x7xx`）：`verb = (data >> 8) & 0xfff`，`payload = data & 0xff`。
本驱动构造：

```c
word = (cad << 28) | (nid << 20) | (verb << 8) | (payload & 0xffff);
```

响应环每项 8 字节：dword0 = 响应，dword1 = `(unsolicited << 4) | cad`。
第一条响应落在环索引 1（wp 从 0 起，先自增再写）。

### 3.2 用到的 verb / 参数 ID

| 用途 | verb | 说明 |
|---|---|---|
| GET_PARAMETERS | `0x0f00` | payload = 参数 ID |
| SET_STREAM_FORMAT | `0x200` | 写转换器格式字 |
| SET_AMP_GAIN_MUTE | `0x300` | 输出增益/静音 |
| SET_CHANNEL_STREAMID | `0x706` | 绑定 stream tag + 通道；payload = `(tag << 4) | channel` |
| SET_PIN_WIDGET_CONTROL | `0x707` | pin 输出使能 |

参数 ID：`0x00` VENDOR_ID，`0x04` NODE_COUNT，`0x05` FUNCTION_TYPE，
`0x09` AUDIO_WIDGET_CAP。

Widget cap 的类型字段：`(cap >> 20) & 0xf`；`0` = Audio Out，`4` = Pin Complex。

### 3.3 初始化 verb 序列（codec cad 0，DAC nid 2，tag 1）

1. `GET_PARAMETERS(0, VENDOR_ID)` → 读 codec id（静态推断 `0x1af40022`，见 §4）。
2. `GET_PARAMETERS(0, NODE_COUNT)` → 末节点号；逐节点 `GET_PARAMETERS(nid,
   AUDIO_WIDGET_CAP)` 找 type 0 的 DAC，type 4 的 pin。
3. `SET_STREAM_FORMAT(DAC, 0x11)` —— 48 kHz / 16 bit / 立体声。
4. `SET_CHANNEL_STREAMID(DAC, (1 << 4) | 0)` —— tag 1，通道 0。
5. `SET_AMP_GAIN_MUTE(DAC, OUT|LEFT|RIGHT, gain=0x4a)` —— 满增益、不静音。
6. （可选）`SET_PIN_WIDGET_CONTROL(pin, OUT_EN)`。

### 3.4 格式字（48k / 16bit / 2ch）

`hda_codec_parse_fmt()` 解码：

- 通道数 = `(fmt & 0x0f) + 1` → 立体声取 `1`
- 位深 = `(fmt >> 4) & 7` → `1` = S16（0=S8，2=S20，3=S24，4=S32）
- 基准率：bit14 = 0 → 48 kHz，=1 → 44.1 kHz；bit15 = PCM/Non-PCM

**源验证编码 = `0x11`**（`0x10` S16 + `0x01` 双声道，48k/PCM）。

> 与任务简报的差异：简报写 “SET_STREAM_FORMAT(0x02)”。按 QEMU
> `hda_codec_parse_fmt`，`0x02` 会解成 **S8 / 3 通道 / 48k**，不是 16bit 立体声；
> 因此驱动采用源验证的 `0x11`。简报里的 “SET_CONVERTER_FORMAT” 在 codec 模型
> 里没有独立 verb，对应控制器侧 `SD_FORMAT` 寄存器与 `SET_STREAM_FORMAT` 同一格式字。

## 4. Codec / widget 枚举结果（静态推断，依据 QEMU 源码）

`hda-duplex` 节点表（`hda-codec-common.h` `duplex_nodes_`）：

| nid | 名称 | 类型 | 备注 |
|---|---|---|---|
| `0x00` | root | — | VENDOR_ID `0x1af40022`（mixemu）/ `0x1af40021`（nomixemu）；NODE_COUNT `0x00010001` |
| `0x01` | func | AFG | FUNCTION_TYPE = 1 |
| `0x02` | dac | Audio Out (0) | stindex 0；OUT_AMP / STEREO / FORMAT_OVRD |
| `0x03` | out pin | Pin (4) | line-out，conn = {2}，pinctl OUT_EN |
| `0x04` | adc | Audio In (1) | stindex 1，conn = {5} |
| `0x05` | in pin | Pin (4) | line-in，pinctl IN_EN |

驱动不硬编码 nid 2：按 NODE_COUNT 逐节点读 WIDGET_CAP，取第一个 type 0 作为
DAC，第一个 type 4 作为 pin。真实 codec 节点顺序不同也能工作。

`QEMU_HDA_AMP_STEPS = 0x4a`（74 步）；`hda_volume(pct)` 把 0..100 线性映射到
0..74 步，静音靠增益 0（mute 位保持清 0）。

## 5. DMA 内存布局（0x580000 起，≤ 64 KiB）

| 物理地址 | 用途 | 大小 |
|---|---|---|
| `0x580000` | CORB 命令环，16 × 4 B | 64 B |
| `0x580040` | RIRB 响应环，16 × 8 B | 128 B |
| `0x580100` | BDL，8 × 16 B（实际用 2 条，128 B 对齐） | 128 B |
| `0x580200` | 缓冲 A，16 KiB | 16 KiB |
| `0x584200` | 缓冲 B，16 KiB | 16 KiB |

- 窗口 64 KiB 对齐；两个缓冲都不跨 64 KiB 边界。
- 低 64 MiB 恒等映射，物理地址即内核指针；未被帧分配器使用。
- 已占用窗口（不得踩踏）：`0x500000..0x548400` PCnet，`0x550000..0x560000` ES1371。
- BDL 地址低 7 位保留（写 `BDLPL` 时 `& ~0x7f`）。

## 6. 播放与完成判定

1. `hda_start()` 把 S16 立体声 PCM 拷入缓冲 A/B，组 BDL（仅最后一条带 IOC），
   写 `SD_FORMAT / BDLPL / BDLPU / CBL / LVI`，最后置 `SD_CTL = tag<<20 | RUN`。
2. 完成判据（按优先级）：
   - `hda_irq()` 读 INTSTS：本流光位（sd 4）或控制器位；读 SD_STS，BCIS 置位
     即清 `busy`，W1C 清 SD_STS 与 INTSTS。
   - `hda_playing()` 兜底：SD_STS BCIS、`LPIB >= CBL`、FIFO/DESC 错误、
     或 100 Hz tick 有界超时（`frames*100/48000 + 3` ticks）。
3. 轮询全部有固定上限，无 `hlt`、不等 timer 前进；缺设备时 probe 微秒级返回 0。

## 7. 构建与门禁证据

- `sh build.sh kernel`：通过，产物 `kernel_v25/build/kernel.bin` / `kernel.pe`。
- `python3 tools/check_link_layout.py kernel_v25/build/kernel.pe --strict`：RC=0，
  `layout OK: syscall-path tables are below the arena window`。
- 宿主自测：`gcc -std=c99 -Wall -Wextra -O2 tests/hda_pack_selftest.c` 通过，
  verb 打包 / 格式字解码 / BDL 偏移 / DMA 窗口几何 / tag 字段 / 音量步长全部断言
  通过（RC=0）。
- `src/hda.c` 单独以内核 CFLAGS 重编：无警告。

## 8. QEMU 侧未验证项（本窗口未起虚拟机，禁止声称“应该能响”）

1. **实机/实 QEMU 寄存器回读**：GCAP、STATESTS、CORB/RIRB 指针、SD_STS 等
   真实读回值未在运行实例上核对；当前结论来自源码静态推演。
2. **中断投递链路**：内核尚无通用 PCI 中断路由（intr.c 为硬编码开关），
   `hda_irq_line()` 只回读 PCI 0x3C；INTSTS/IRQ 线在真实中断上下文的触发与
   EOI 配合未验证。完成判定有 LPIB/tick 兜底，但中断路径本身待主代理独占窗口验收。
3. **真实 codec（VMware/Realtek/HDMI）**：pin → converter 连接列表遍历、
   `SET_CONNECT_SEL` 逐级接通、多 DAC/多 pin 选择未实现；本驱动只保证 QEMU
   `hda-duplex` 的直连 DAC 路径。
4. **格式范围**：仅通告 16 bit / 立体声 / 固定 48 kHz；8 bit、单声道、44.1k、
   96k、20/24/32 bit、Non-PCM 均未支持。`hda_start()` 不做重采样，`rate !=
   48000` 仍按 48 kHz 播。
5. **Position buffer（DPLBASE/DPUBASE）**：未启用；位置跟踪只用 LPIB 回读。
6. **64 位 DMA 地址**：BDL/环/缓冲全在低 32 位，`ubase` 恒 0；高于 4 GiB 的
   帧不适用（本内核低 64 MiB 恒等映射，无此场景）。
7. **欠载（xrun）行为**：QEMU 下 BDL 空转/欠载时 BCIS 是否如期置位未实测；
   驱动以 FIFO/DESC 错误位 + tick 超时兜底并累计 `UNDERRUNS`。
8. **nomixemu 变体**：`hda-duplex` 不带 mixer 时 amp cap 为 `AMP_NONE`，增益
   verb 的实际效果与 mixemu 不同；未分别验证。
9. **音频质量指标**：FFT 主频偏差 ≤0.5%、幅度 ≤15%、无削顶、左右串扰 ≥40 dB
   等验收指标，需主代理在 21:00–01:00 独占窗口用 `-audiodev wav,...
   -device ich9-intel-hda -device hda-duplex,audiodev=snd0` 抓 `/tmp/cap.wav`
   后判定，本驱动不预下结论。

## 9. 任务记录

- 分支：`feat/audio-hda`（基于 main `94a70f9`）。
- 改动：新增 `include/hda.h`、`src/hda.c`、`tests/hda_pack_selftest.c`；
  `build.sh` 源码清单与链接对象各加一行 `hda.c` / `hda.o`；未改其它既有文件。
- 用时：约 25 分钟（源码核对 QEMU v6.2.0 四文件 → 驱动实现 → 宿主自测 → 内核门禁）。
- 特殊说明：未起 QEMU（单实例窗口归主代理）；所有“未验证”项见 §8，未做假完成结论。
