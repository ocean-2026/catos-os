# CatOS v2.92.8 REPORT — sndtest 判据改造 / ES1371 审定 / HTTPS curl 与重定向实测

> 阶段范围：只做实现、构建、定向 QEMU 实测、报告。**全量门禁 / 3 轮压测 / 真机实拍 / 审美复审 / commit/push 均留给下一阶段**。
> 基线：仓库 `CatOs`，HEAD `71c92beb`（v2.92.7，已 push）；本轮源码改动保留在工作树，未提交。
> 构建口径：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`（CFLAGS 无 `-fstack-protector-all`）。

## 1. 本轮改动文件

| 文件 | 改动 |
|---|---|
| `kernel_v25/include/catos_version.h` | 版本 `2.92.7` → `2.92.8` |
| `kernel_v25/src/shell.c` | ① `cmd_sndtest` 判据重写（真实 PCM 才 PASS，soft/缺卡 → UNSUPPORTED/FAIL + 非零 rc）；② `cmd_dns` 增加 DNS 服务器/主机/IP 诊断与串口打点；③ `cmd_curl` 错误诊断（-2 打印域名/DNS/本地 IP/网关）、退出状态 rc、HTTPS trust 标注；④ 重定向分流：`curl ... > f` 时文件只写 raw body，横幅/bytes 行进屏幕串口，失败不落文件；⑤ `cmd_netdiag` 补 ip/gw/dns 行；⑥ `cmd_snddiag` 补 per-probe 位图 |
| `kernel_v25/src/es1371.c` | probe 增加串口诊断（slot/PCI id/BAR0/accept=io-bar 或 reject=mem-bar）；识别 `1274:1371` 与 `1274:5000` |
| `kernel_v25/src/netstack.c` | DHCP 无 option 6 时 DNS 回退到网关（兼容 VMware NAT；slirp 10.0.2.3 默认保留） |
| `tests/v2928_snd_matrix.py` | 新增：sndtest 声卡矩阵探针（none/es1370/ac97/sb16/hda） |
| `tests/v2928_curl_redirect.py` | 新增：NIC × DNS × curl × 重定向/追加/失败不落盘/共享 tee 回归探针 |

## 2. sndtest 行为矩阵（QEMU 6.2，`-m 256 -net none`，TEXTBOOT 盘停 shell）

命令：`sndtest 440 600 44100 1 2 70 0`（S16 立体声，600 ms，44.1 kHz）。证据：`artifacts/review/v2928/snd/<dev>.serial.log`、`<dev>.wav`。

| 场景 | QEMU 设备 | backend | 串口 verdict | rc | reason | frames | native(Hz) | irqs | busy | 捕获 wav |
|---|---|---|---|---|---|---|---|---|---|---|
| 无声卡（回落 PCSPK） | 无 | 5 = PCSPK | UNSUPPORTED | 3 | no-hw | 0 | 22050 | 0 | — | 无 |
| ES1370 | `-device es1370,audiodev=snd0` | 2 = ES1370/71 | PASS | 0 | ok | 16384 | 22050 | 0 | 0 | 67 524 B |
| AC97 | `-device AC97,audiodev=snd0` | 3 = AC97 | PASS | 0 | ok | 15360 | 48000 | 0 | 0 | 66 132 B |
| SB16 | `-device sb16,audiodev=snd0` | 1 = SB16 | PASS | 0 | ok | 16384 | 44100 | 1 | 0 | 63 704 B |
| HDA | `-device intel-hda` + `-device hda-duplex,audiodev=snd0` | 4 = HDA | PASS | 0 | ok | 12288 | 48000 | 1 | 0 | 45 300 B |

判据实现要点：
- **真实 PCM 后端**：SB16 / ES1370-1371 / AC97 / HDA / CS4231A；需 `frames>0`、播放完成（busy=0）、SB16 还需 IRQ 增量，才 `SNDTEST PASS`，串口 `[sndtest] rc=0 reason=ok`。
- **tone-only 后端**：PCSPK（PIT 方波）、OPL2（FM 合成）没有 PCM 引擎，一律 `SNDTEST UNSUPPORTED`，串口 `rc=3`（OPL2 `reason=no-pcm`，PCSPK `reason=no-hw`），**绝不可能 PASS**。
- 播放 `snd_play_fmt` 返回负值、超时仍 busy、frames==0、SB16 无 IRQ → `SNDTEST FAIL`，串口 `rc=1` + `reason=play/no-frames/timeout/no-irq`。
- 退出状态同时写入 shell `$?`（`g_last_rc`：0=PASS，1=FAIL，3=UNSUPPORTED）；串口保留机器可读 `[sndtest] rc= reason= back= frames= native= irqs= busy=`。
- 真实 PCM 门禁（如 `es1371_regress.py` 在 es1370 硬件上等 `SNDTEST PASS`）不受影响；缺卡/soft 场景由探针把 UNSUPPORTED 视为 SKIP/不判 RED（判据本身不放水）。

## 3. VMware 声卡（ES1371）审定

### 3.1 代码审查结论
- 驱动 `es1371.c` 匹配 PCI vendor `1274` (Ensoniq)，device `0x1371`（ES1371 / VMware AudioPCI）与 `0x5000`（QEMU ES1370）。
- ES1370 与 ES1371 同属 AudioPCI 家族，DAC1 环路 DMA / FRAMECNT 帧计数完成 / 采样率量化寄存器映射一致；本轮只做 DAC1 PCM 播放，不碰 mixer/音量寄存器。
- BAR：只接受 I/O BAR（`bar0 & 1`）；MEM BAR 被拒绝并在串口记 `reject=mem-bar`。probe 现已记录每个识别到的 Ensoniq 槽位：`slot= id= bar0= accept=io-bar|reject=mem-bar`。
- snddiag 增加 per-probe 位图（HDA bit0 / AC97 bit1 / ES1371 bit2 / SB16 bit3 / WSS bit4 / OPL2 bit5），可区分「无设备」与「设备在但 init 失败」。

### 3.2 未测边界
- **QEMU 6.2 没有 es1371 设备模型**（只有 es1370 / AC97 / sb16 / intel-hda / ich9-hda），真机 VMware ES1371 本轮**未在 VMware 上实测**；es1370 是最接近的替代（上表已 PASS，真实出帧 + wav 非空）。
- VMware 真机上若 ES1371 走 MEM BAR 或不同 IRQ/寄存器偏移，驱动会在 snddiag/串口给出 reject 原因，sndtest 报 UNSUPPORTED/FAIL，不会假 PASS。

### 3.3 推荐 vmx 声卡参数
```ini
sound.present      = "TRUE"
sound.autodetect   = "FALSE"
sound.virtualDev   = "es1371"        # VMware 默认；PCI 1274:1371，驱动已匹配
sound.fileName     = "-"              # 主机默认音频；留空可禁用
```
备选（真机若 es1371 异常）：`sound.virtualDev = "hda"`（HD Audio）或 `"sb16"`（ISA）。三者在 QEMU 侧 HDA/SB16 已验证可出帧；es1371 真机待下一阶段 VMware 实拍。

## 4. 网络 / DNS / curl / 重定向实测

### 4.1 网络驱动与 DNS 审查
- 驱动：e1000（Intel `8086:100E/100F/1004`，含 PCI-PCI bridge 次级总线扫描）与 PCnet-PCI（AMD `1022:2000`，vlance，16/32-bit CSR 自适应）。**vmxnet3（`15AD:07B0`）无驱动**。
- DNS：默认服务器 `10.0.2.3`（slirp）；DHCP option 6 覆盖；**v2.92.8 新增**：DHCP 未给 DNS 时回退到网关（VMware NAT 常把网关当解析器，或 option 6 为空）。`netcfg IP GW DNS` 可静态指定。
- DNS 解析：3 次重发，UDP:53，question/answer 压缩指针解析已处理；NXDOMAIN（ancount=0）判失败。
- 诊断：`dns NAME` 打印 DNS 服务器 + 主机 + 结果 IP；`netdiag` 打印 ip/gw/dns；`curl -2` 失败时打印域名、DNS 服务器、本地 IP、网关。

### 4.2 QEMU slirp 实测矩阵（`-netdev user,id=n0`，宿主可出外网）
证据：`artifacts/review/v2928/curl/<nic>.serial.log`；盘镜像宿主回读。

| 项 | e1000 | pcnet(vlance) |
|---|---|---|
| DNS neverssl.com | ✅ 64.20.100.155 (`6414649b`) | ✅ 64.20.100.155 |
| `curl http://neverssl.com/ > 1.txt` | ✅ 200，6365 B | 200，5393 B（部分收包） |
| `curl http://neverssl.com/ >> 1.txt` 追加 | ✅ `1.txt=12 730 B`（=2×6365），文件头 `<!DOCTYPE html>` | `1.txt=10 786 B`（=2×5393），文件头干净 |
| `curl https://example.com/` | ✅ 200，577 B，`trust=chain-hostname-noroot` | ✅ 200，577 B，同上 |
| `curl http://10.0.2.2:8765/big.txt > big.txt`（12 300 B 静态页） | ✅ `big.txt=12 300 B`，字节完全一致，>8 KB 无截断 | 200，5570 B（PCnet 大响应部分收包） |
| 连接失败 `curl http://10.0.2.2:9/nope > err.txt` | `-3`，**err.txt 未落盘（缺失）** | `-3`，err.txt 缺失 |
| 共享 tee 回归：`help > h.txt` | ✅ 8 788 B | ✅ 8 788 B |
| 共享 tee 回归：`ls > ls.txt` | ✅ 136 B | ✅ 136 B |

### 4.3 重定向语义（本轮修复）
- `> 1.txt` / `>> 1.txt`：文件内**只有 HTTP raw body**；`--- url (HTTP 200) ---`、`--- N bytes ---` 等横幅只上屏幕/串口，不进文件。
- 失败（-1/-2/-3/-4/-7/-9 等）**不写目标文件**，错误走屏幕 + 串口；`>>` 追加语义正确。
- 正文直写目标文件，绕过共享 tee；`help`/`ls`/`dir` 等内置仍走原 tee 路径，未回归（上表 h.txt/ls.txt 非空即证据）。
- 命令缓冲 `static buf[32768]`，重定向缓冲 `SH_REDIR_BUF=16384`；12 300 B 静态页在 e1000 下完整落盘。

### 4.4 推荐 VMware 网络 vmx
```ini
ethernet0.virtualDev = "e1000"      # Intel 82540EM，驱动完整；推荐
# 备选: "vlance"（PCnet，能跑但大响应有部分收包，见 4.2）
# 不要用默认 "vmxnet3"（15AD:07B0，本内核无驱动，net_ready=0）
ethernet0.connectionType = "nat"    # NAT DHCP；DNS 缺省回退网关
```
VMware 真机 DNS：若 NAT DHCP option 6 为空，内核用网关当 DNS；仍不通可在 guest 内 `netcfg <guest-ip> <gateway> <dns-ip>` 静态指定。

## 5. HTTPS/TLS 边界（如实记录）
- TLS1.2，ECDHE-RSA/ECDSA-AES128-GCM / ChaCha20；SNI、证书链签名、主机名、有效期检查均执行。
- **未内置根 CA 包**：链验证到签发链 + 主机名 + 过期，根锚点不受信；串口标注 `trust=chain-hostname-noroot`，不宣称全量校验。
- HTTPS 响应的 **chunked Transfer-Encoding 尚未解组**（TLS 路径）；example.com 等 Content-Length 响应正常；对 chunked/压缩(gzip) 站点可能 body 不全。
- 跨 scheme 跳转（http→https）不自动跟随，返回 `-7` 并提示直接请求 https URL。
- 本轮未测 `https://www.baidu.com/`（chunked/gzip 概率高，留给真机/门禁阶段覆盖）。

## 6. 管道（pipe）现状
- shell 的 `|` 管线只接线到 ring3 `.ce` 外部程序；内置 `cat`/`head`/`tail` 已 retired（指向 `edit -c`），因此 `curl ... | head` / `| cat` 在本构建无有效 RHS。
- 替代：`curl url > 1.txt`，宿主挂盘回读或 `ls -l 1.txt` 看大小；读文件用 `edit -c 1.txt`。

## 7. 交付物与构建核验
- ISO：`artifacts/delivery/catos-v2.92.8.iso`
  - 大小：**12 865 536 B**
  - sha256：`25418b0771b3a794cab69d868cd6f06549b2709061f1fd0fb285c13db3fc966c`
- 载荷 `kernel_v25/build/kernel.bin`：2 097 728 B，offset 10 725 376
  - sha256：`7d68c61d3d8593e5d103ae689e54ae751360335ba5d04e5488c6b953a57b125c`
- `tools/verify_iso_payload.py`：**RESULT=MATCH**（ISO 内载荷字节 == kernel.bin，rc=0）。

## 8. 本轮未完成（交下一阶段）
- 未跑全量门禁（g23 / netproof / playwav / playedge / animcontent / bootlogin / install-boot）；未做 3 轮压测、真机实拍、审美 r6、独立验收、文档回填。
- PCnet 大响应部分收包（rx 丢包）为既有驱动可靠性问题，未在本轮修复；推荐 e1000。
- VMware 真机 ES1371 声卡、vmxnet3 驱动、HTTPS chunked/gzip、baidu 等站点均待真机/门禁验证。
- 工作树改动**未 commit/push**；下一阶段门禁绿后再提交。
