# CatOS

**官方 CatOS 的 32 位 i386 发行版**：内核态块化 GUI + CE 应用生态 + 21 道门禁 + 每版可交付 ISO。

当前版本 **v2.97.0**（2026-12-26）· 上游官方版 [Nothing-Left2024/CatOS-Next](https://github.com/Nothing-Left2024/CatOS-Next)（Apache-2.0）

> **关系口径**：上游是**官方版本**，本仓库是它的**发行版（distribution）**。同一代 32 位 i386 + GRUB Multiboot 1 内核路线上，发行版额外提供块化 GUI 桌面、CE 应用集、门禁体系、安装/设置与交付流程。我们不直接 merge 上游，只做"读、学、试、记"的能力级借鉴。

<!--
对外首屏截图位（建议 2 张 + 1 段 10 秒 GIF，放在 docs/assets/ 下）：
![桌面](docs/assets/desktop.png)
![浏览器打开 https 站点](docs/assets/browser-https.png)
-->

## 仓库地图

CatOS 相关内容分散在 5 个仓库。**`catos-os` 是唯一门面**，其余为子件或历史出处：

| 仓库 | 可见性 | 定位 | 最近推送 |
|---|---|---|---|
| [`catos-os`](https://github.com/ocean-2026/catos-os) | 公开 | **唯一门面**：内核 + 块化 GUI + 21 道门禁 + 交付 | 2026-12-26 |
| [`CatOS`](https://github.com/ocean-2026/CatOS) | 私有 | 早期内核参考树，停在 2026-11 的 v2.2x 时代 | 2026-11-19 |
| [`catos-ce-tools`](https://github.com/ocean-2026/catos-ce-tools) | 公开 | CE 应用工具链与运行时的历史快照（工具已并入本仓） | 2026-11-14 |
| [`ocean-tools`](https://github.com/ocean-2026/ocean-tools) | 公开 | 用户态全屏 shell `ot`（`ocntools.c`）的源码出处 | 2026-11-05 |
| [`catos-cde`](https://github.com/ocean-2026/catos-cde) | 公开 | 可拆卸桌面外壳 CDE 的探索分支，独立于主线 | 2026-11-20 |

> 只有 `catos-os` 在活跃维护。其余四个保留作历史与出处，**不接收新功能**；长期无动作的按"归档（archive）"处理。

## 30 秒跑起来

```sh
qemu-system-i386 -cdrom catos-v2.97.0.iso -m 256 -hda catos_disk.img
```

启动即 root 登录（提示符 `root@catos:/$`）。常用：`help` / `ls` / `cat` / `run` / `caps` / `faultinfo` / `fsck` / `curl` / `webdump`；桌面用 `gui` 启动。

## 能力一览（v2.97.0）

| 域 | 现状 |
|---|---|
| 进程与内存 | 多任务、spawn/wait、管道、`>`/`>>` 重定向、ELF32 PIE + ASLR；Linux-ABI 加载器含 mmap/mprotect/munmap、`posix fork/exec/waitpid`。⚠️ fork 仍整页复制（无 COW）、`MAX_TASKS=16`、匿名 `mmap2` 有 `-ENOMEM` 缺陷 |
| 文件系统 | FAT32（双 FAT、脏扇区增量写、mount 自检、只读全卷 `fsck`）；Unix 式 uid/gid/mode ACL；MBR 分区。⚠️ 无 GPT、无事务日志 |
| 用户与权限 | `/etc/passwd` 多用户、7 位能力位（CAP_NET/KILL/FSADMIN/AUDIO/USERADM/DEVICE/SYS）、`su`/`login`/`useradd`/`chmod`/`chown`/`caps` |
| 图形桌面 | 800×600 24bpp，双后端（QEMU/Bochs VBE、VMware SVGA II 32bpp）；块化桌面（块树几何、层叠、脏位、合成单写者、画布唯一像素出口）；三套主题（Original/Fresh/Upstream）+ 高对比、四形光标、任务栏/开始菜单、任务管理器（PCB + GUI 会话合并）、玻璃合成零损伤跳帧 |
| 网络与 TLS | 用户态网络栈 + e1000/PCnet；DHCP；TCP 服务端 `sshd`（OpenSSH/paramiko 可直连 shell）；TLS 1.2（SHA-1/256/384/512、RSA、ECDSA-P256，P-384 在途）+ **115 个内置根锚点** + 完整链/主机名/有效期校验，真站验证 15/15 |
| 安全 | 能力位策略与审计、命令契约（POSIX 风格参数校验）、二进制注册表 hive、CPKG02 RSA-512 签名包 |
| 工具链 | 自带 `cc`（C 编译器）conformance **404/406**；`clang-14 + ld.lld-14` 交叉编译 CE 客态 8/8；Rust `no_std`（BrkAlloc + BTreeMap，`--gc-sections` 1.12 MiB → 21 KiB）；`glib-lite v1`；Northstar Tier-0 `datetime.c` 逐字编译并在客态通过日期断言 |
| 应用 | 内核态 GUI：终端 / 文件管理 / 设置 / 浏览器 / 记事本 / 计算器 / 任务管理器 / 图片。CE 源码 78 个（`kernel_v25/extapp/`），ISO 只装白名单 8 个（`vprobe e3probe cc allocprobe heaptest hw hello captest`） |
| 智能体桥 | `agentd` M1：COM1 行式 JSON-RPC，`screen.capture`（RLE+base64+光标）、`input.mouse/key`、`window.list`、`app.launch`、急停 `Ctrl+Alt+X`、审计环；46/46 |
| 门禁 | `tools/gate_all.sh` **21 门**（ce / e3 / vprobe / locktest / pixel / drag / dedup / kinds / stack×6 / link / playwav / playedge / smp / netproof / animcontent / bootlogin）+ 单列 `install-boot`；每份日志首行绑定 `kernel.pe` 的 sha256 |

## 三条架构不变量（本项目的核心资产）

1. **没有窗口系统，只有块树**：`layout.c` 是几何唯一写者，`compose.c` 是合成唯一写者，`cvchan.c` 是唯一像素出口；层级用 `layer`/`z` 显式表达，不靠创建顺序，不靠"看着像"。
2. **CE ABI 只增不改**：当前 **107 槽**（索引 0..106），新版本只在尾部追加，旧二进制继续可用；`blk_kind` 同样 append-only。
3. **门禁即证据**：构建产物 sha256 写进每份门禁日志首行，收尾断言全部日志与最终镜像一致——让"这个 ISO 被门禁验证过"成为文件事实，而不是人的记性。

## 构建

```sh
sh build.sh kernel   # kernel_v25/build/kernel.bin
sh build.sh iso      # + kernel_v25/catos.iso
sh build.sh disk     # + catos_disk.img（预装 /bin，应用与内核解耦）
```

依赖：GNU 工具链（`gcc -m32` / `ld` / `objcopy`）、`python`，以及入库的 GRUB 引导模板 `kernel_v25/build/catos_work.iso`（**必需输入**，随仓库分发）。Windows 下的 MinGW32 显式调用方式见 `kernel_v25/build.sh` 头部注释与 `docs/developer/06-build-and-link.md`。

## 测试与门禁

```sh
sh tools/gate_all.sh             # 构建 + 全 21 门
sh tools/gate_all.sh --no-build  # 不构建，用现有 kernel.pe 只跑门禁
```

证据落 `artifacts/gate/<YYYYmmdd-HHMMSS>/`；退出码 0 = 全绿且 sha 一致，非 0 = 有门禁红/缺失/sha 不一致。`tests/` 下有 347 个探针脚本（CE 格式、客态回归、GUI 像素断言、网络/TLS 真站与负例、用户/磁盘/音频/多核）。

## 项目路线

| 阶段 | 内容 | 状态 |
|---|---|---|
| **v2.98（当前批）** | HTTPS / Links 收口：P-384 验签、Links 原生 HTTPS、HTTP 第二丢包点、GUI 浏览器解阻断、客态 SAN 真负例 | 🚧 进行中 |
| **中期（非 64 位追平）** | 内存与进程基础（R-1b mmap2、COW fork、`MAX_TASKS=32`、多 fd 事件循环）、存储（AHCI 读写 / GPT / USB MSC / 网卡补齐）、工具链（cc 406/406、glib-lite v2） | 待办 |
| **远期一：Northstar** | 长期目标，不是放弃项。按 Tier 推进：Tier-0 `datetime.c` ✅ → Tier-1 七个逐字文件 → Tier-2 子系统（G1 libc 类型 / G2 GLib 兼容 / G7 事件循环）→ Tier-3 最小可用浏览器。当前只保证 Tier-0 口径不回退 | 📈 分阶段 |
| **远期二：64 位** | 进入条件：**非 64 位 P0/P1 追平 + 用户放行**。第一步不是写代码，是架构选型 ADR：32 位内核 + 64 位 ring3 桥（上游已验证）vs 整体 x86_64 迁移 | ⏳ 门槛未到 |

## 已知限制（诚实清单）

- **进程**：无 COW（fork 整页复制）、`MAX_TASKS=16`、匿名 `mmap2` 会返回 `-ENOMEM`
- **网络**：GUI 浏览器**主动阻断 `https://`**（CLI `curl`/`webdump` 已支持真站验证）；PCnet 大响应（>5 KB）丢段；TLS 1.3 未做
- **存储**：AHCI 仅只读探测（系统盘走 ATA PIO）、无 GPT、无 USB MSC
- **图形**：仅 BMP/PPM 解码；TTF 已解析但未接 GUI；固定 800×600
- **架构**：32 位 4 GiB 地址墙；SMP 仅拉起 AP 后 idle；CE 镜像 320 KiB / BSS 512 KiB 上限
- **媒体**：无 MP3/AAC 解码，仅 PCM/WAV

## 目录结构

| 路径 | 说明 |
|---|---|
| `kernel_v25/` | **内核与构建的唯一源码事实**（`src/`、`include/`、`extapp/`、`build/`） |
| `kernel_v25/build/apps.list` | 内置应用单一来源清单（build.sh 与 gen_builtin.py 共用） |
| `tests/` | CE 格式、客态回归、QEMU 实机回归、宿主侧探针 |
| `tools/gate_all.sh` | 门禁单一入口（21 门 + 证据落盘） |
| `docs/` | 四类文档：开发者 / 用户手册 / 历史版本 / 临时废弃 |
| `artifacts/` | 门禁日志、运行截图、交付索引 |
| `deliverables/` | 原型与阶段性交付附件 |

## 文档导航

| 我想…… | 去读 |
|---|---|
| 第一次接手、跑起来、改第一行 | [`docs/developer/01-getting-started.md`](docs/developer/01-getting-started.md) |
| 查架构、代码地图、GUI 契约、构建、门禁 | [`docs/developer/README.md`](docs/developer/README.md) |
| 看现在还有什么没做 | [`全部待办.md`](全部待办.md) |
| 学官方上游、查设备特定结论 | [`docs/developer/91-上游学习/README.md`](docs/developer/91-上游学习/README.md) |
| 查踩过的坑、可复用经验、缺陷编号 | [`docs/developer/92-经验与判例/README.md`](docs/developer/92-经验与判例/README.md) |
| 找设计规格（GUI/ABI/网络/包/测试） | [`docs/developer/93-设计规格/README.md`](docs/developer/93-设计规格/README.md) |
| 快捷键、图形模式、桌面自启动 | [`docs/用户手册/README.md`](docs/用户手册/README.md) |
| 代理开工红线与协作纪律 | [`AGENTS.md`](AGENTS.md) |

## 许可与交付

### 主仓许可

- 本仓库**自研主体**（内核源码、CE 应用、工具链、构建脚本与自有文档）采用 **Apache License 2.0**，版权行 `Copyright 2026 ocean-2026`；全文见根目录 [`LICENSE`](LICENSE)。
- 下列第三方 / 既存组件**保留各自原许可，未被 Apache-2.0 覆盖**；逐项归属、许可与是否编入内核镜像见 `legal/NOTICE` 与审计报告 `artifacts/review/v298-license/REPORT.md`。

### 第三方与既存组件（保留原许可）

| 路径 | 组件 / 作者 | 原许可 | 是否编入内核镜像 | 说明 |
|---|---|---|---|---|
| `legal/GPL-3.0.txt`、`legal/GRUB-GPLv3-NOTICE.txt`、`legal/GRUB-SOURCE-OFFER.txt` | GNU GRUB 2.06 / Super Grub2 Disk 2.06s4（FSF；Adrian Gibanel Lopez 等） | GPLv3+ | 否（独立引导程序，未链接进内核） | ISO 根目录随附三件套与对应源码要约 |
| `third_party/links/links-2.30/`（源码按需抓取、不入库）；预编译产物 `kernel_v25/extapp/bin/links-musl.elf`、`links.elf`、`links-musl-pie.elf` | Links 2.30 无头浏览器（Mikulas Patocka 等贡献者） | GPLv2 | 部分：`links-musl.elf` 作为内置 fallback 由 `kernel_v25/build/gen_builtin.py` 嵌入 `/bin/`；另两个仅宿主 / QEMU 探针使用，未嵌入 | 方案①：保留嵌入，随附 GPLv2 通知与源码要约（`legal/GPL-2.0.txt`、`legal/LINKS-GPLv2-NOTICE.txt`、`legal/LINKS-SOURCE-OFFER.txt`）；源码树不经 `build.sh:289` 内核清单编译 |
| `kernel_v25/src/third_party/uecc/`（`uECC.c/.h`、`uECC_vli.h`、`types.h`、`*.inc`） | Kenneth MacKay, Copyright 2014/2015 | BSD 2-Clause | 是（`build.sh:289` 内核清单） | 原 BSD 头注释保留 |
| `kernel_v25/src/third_party/tiny-aes/`（`aes.c`、`aes.h`、`LICENSE`） | tiny-AES-c（上游 `github.com/kokke/tiny-AES-c`） | 公有领域 / Unlicense（上游 README："All material in this repository is in the public domain"） | 是（`build.sh:289` 内核清单） | 已补源文件许可头与 LICENSE 记录；无具名版权人 |
| `kernel_v25/src/crypto.c`（:377 起 TweetNaCl 段） | TweetNaCl，tweetnacl.cr.yp.to 20140427 | 公有领域（public domain） | 是 | 段首注释保留出处 |
| `third_party/stb/`（`stb_image.h`、`LICENSE-stb.txt`、`SOURCE.md`） | Sean Barrett, Copyright (c) 2017 | 公有领域 / MIT 双选 | 否（未定义 `STB_IMAGE_IMPLEMENTATION`，未编入） | 仅参考留存 |
| `kernel_v25/src/font_hz.inc`（GNU Unifont 16.0.01 GB2312 子集） | GNU Unifont | GPLv2+（字体嵌入例外）/ SIL OFL 1.1 双选 | 是（`render_font.c` 摄入） | 全文：`kernel_v25/tools/UNIFONT-LICENSE.txt`、`kernel_v25/tools/OFL-1.1.txt` |
| `kernel_v25/src/font_ascii.inc` | IBM VGA / CP437 8×16 位图 | 位图事实公有领域；输入脚本 `kernel_v25/tools/font_8x16-linux.c` 标注 SPDX GPL-2.0 | 是 | 仅抽取位图行，未拷贝 GPL-2.0 代码文本；隔离口径见审计报告 GAP-2 |
| `kernel_v25/fonts/DejaVu-subset.ttf`、`LiberationSans-subset.ttf` | DejaVu / Liberation Sans 子集 | DejaVu：Bitstream Vera 式许可（见 `legal/DEJAVU-LICENSE.txt`）；Liberation Sans：SIL OFL 1.1（`legal/LIBERATION-LICENSE.txt`） | 否（`ttf.c` 未接入 `build.sh`） | 许可全文已随附；子集上游版本未在仓内记录，对外发布前需复核匹配发行 |

### 交付纪律

- 发布命名 `catos-vX.YY.Z.iso`（三段式递增，禁日期后缀）；sha256 与运行截图随交付记录留档。
