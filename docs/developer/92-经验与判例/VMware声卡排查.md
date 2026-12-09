# VMware（真机）声卡排查：四步、一行一义

面向在 VMware Workstation / ESXi 里跑 CatOS、`sndtest` 不出声的场景。整条链是
"snd_init 探测 → backend → sndtest"，任何一环断都在 `snddiag` 里能看到断点。

## 第 0 步：先分清"没设备"还是"没识别"

开机日志里如果出现 `snd: no audio device detected (audio disabled)`，或 shell 里
`SNDTEST SKIP`，那是 `snd_init()` 没选出 backend（不是 `sndtest` 的问题）。
先确认 VM 设置：**虚拟机设置 → 声卡 → 设备状态 = 已连接**，型号优先选
**HD Audio** 或 **AudioPCI（ES1371）**；选 **None** 时系统里连 PCI 音频设备都没有。

## 第 1 步：敲 `snddiag`（只读，不改任何寄存器）

输出分三段，按顺序看：

1. `snddiag：扫描 PCI class 0x04（音频），bus 0..7`
   之后每个候选一行，例如
   `  0000:0018.0 1274:5000 cls=040100 bar0=0000c001 -> ES1370/71（I/O BAR）可识别`
   - 第一列 `bus:dev.fn`：设备在总线上的位置。**如果 bus 不是 `0000`，现有驱动看不到它**
     （`es1371_probe`/`hda_probe`/`ac97_probe` 都只扫 bus 0），行尾会额外提示。
   - 第二列 `vendor:device`：VMware 常见的三种是 `1274:1371`（AudioPCI ES1371）、
     `1274:1373`（ES1373，同族但**未**在白名单）、`8086:293e`（ICH9 HD Audio）。
   - `cls=`：PCI class；`040100` 或 `040300` 都是音频，`040000` 是"其他多媒体"。
   - `bar0=`：BAR0 原值；**最低位为 1 = I/O BAR**。ES137x 驱动只收 I/O，
     HDA 只收 MEM（最低位 0）。
   - 行尾判定：`可识别` / `拒`，并给出原因（vendor 不匹配、device 不在白名单、
     BAR 类型不对、bus≠0）。
2. `（bus 0..7 上没有 class 0x04 设备：VM 声卡可能是 None）`
   —— 看到这句就回 VM 设置检查声卡是否 `None`，不要在系统里继续查。
3. `当前 backend=... ready=... err=...`
   - `backend`：`NONE/SB16/ES1370/71/AC97/HDA/PCSPK/CS4231A/OPL2`。
     有 PCI 候选却显示 `backend=NONE` 或 `PCSPK`，说明"识别到了但初始化失败"，
     看 `ready=0` 与 `err=`（`err` 非 0 是 `snd_last_err`，驱动各自的错误码）。
   - SB16 与 CS4231A 走 ISA，不出现在 PCI 扫描里：`ncand=0` 而 `backend=SB16`
     是正常的（当前 SB16 只试 `0x220`）。

串口（`-serial file:...` 或 VMware 串口重定向）里同一轮还有机器可读的
`[snddiag] slot=/id=/cls=/bar0=/verdict=`，`verdict` 1=ES137x 可识别、
2=HDA 可识别、3=AC97 可识别、11=BAR 类型不对、12=bus≠0、13=vendor 无后端、
14=device 不在白名单。

## 第 2 步：按判定动手

| `snddiag` 显示 | 处理 |
|---|---|
| 一句候选都没有 | VM 声卡 = None / 未连接；改 VM 设置 |
| `1274:1371` 可识别但 `backend=NONE` | 初始化失败，抓串口 `[es1370]` 行查 reset/`0xAA` |
| `1274:1373` 判"未纳入白名单" | ES1373 与 1371 同族、寄存器面一致，可纳入（先验证再改） |
| `8086:293e` 但 `BAR0` 是 I/O | 异常配置，看 VM 是否模拟了错误的 HDA |
| 候选在 bus≠0 | 驱动只扫 bus 0；需扩成全总线扫描（属改动，不是设置问题） |
| `ncand=0` 且 `backend=SB16`/`CS4231A` | 正常（ISA 路径），听不到再查 IRQ/DMA |

## 第 3 步：确认 snd_init 的时机

`kernel.c` 在 `K5`（`intr_enable()` 之后、`shell_run()` 之前）调用 `snd_init()`；
PCI 配置空间用 `0xCF8/0xCFC` 直读，**不依赖先有总线枚举**，所以 VMware 上
"boot 时没设备"只能是因为设备在 bus≠0 或本身不存在，不是"跑早了"。
`K5 snd_init` 的 btime 行能确认它确实执行过。
