# CatOS

一个面向 32 位 x86 的实验性操作系统内核，目标是向**可通用命令行操作系统**挺进
（路线图见 `docs/临时废弃/ROADMAP-通用操作系统.md`）。内核以 GRUB El Torito no-emulation ISO
引导启动，用户态 CE（CatOS Executable）应用通过一组**只增不改（append-only）** 的
ABI 表（v2.81 起 72 槽，P3 声明式块 ABI 追加 72..76）与内核通信。当前最新版本 **v2.82**。
**文档总入口：[`docs/README.md`](docs/README.md)** —— 开发者/用户/历史版本/临时废弃四类。开发者文档入口：[`docs/developer/README.md`](docs/developer/README.md)（本表能力更新到 v2.82，块化 GUI 与后续能力以开发者文档为准）。

**代理总则：[`AGENTS.md`](AGENTS.md)** —— 所有参与本项目的代理开工先读：红线、构建与门禁口径、批次与协作、交付规范、判例速查、官方版（`Nothing-Left2024/CatOS-Next`）学习协议。

## 能力一览

| 领域 | 能力 |
|---|---|
| 进程 | 多任务、spawn/wait、管道、`>`/`>>` 重定向、ELF32 PIE+ASLR 加载器 |
| 文件系统 | FAT32（双 FAT、脏扇区增量写、mount 时镜像自检 + `fsck`）、Unix 式 uid/gid/mode ACL |
| 用户 | 多用户账户（`/etc/passwd`）、7 位能力位（CAP_NET/KILL/FSADMIN/AUDIO/USERADM/DEVICE/SYS）、初始用户 root、`su`/`login`/`useradd`/`chmod`/`chown` |
| 诊断 | 致命故障记录（向量/ring/任务/eip/CR2）+ `faultinfo` 命令、`panic()` 统一入口 |
| 图形 | VGA 文本 + 800x600 24 位真彩，双后端（QEMU/Bochs VBE dispi 24bpp、VMware SVGA II 32bpp XRGB 承载 RGB24），用户态绘图 ABI（gfx_info/rect/blit）；`vbe` / `vbe24` / `gfx24` / `svgainfo` |
| 音频 | Sound Blaster 16（ISA DMA）PCM 驱动 |
| 网络 | 用户态网络栈（curl/netinfo 等应用，能力位门控）+ DHCP 客户端（VMware NAT 可用）+ TCP 服务端（v2.71 `sshd`：OpenSSH/paramiko 可直连 CatOS shell；v2.72 开机自启动 + host key 持久化） |
| 安全 | 二进制注册表 hive、命令契约（POSIX 风格参数校验）、能力策略/审计、CPKG02 签名包（RSA-512） |
| 应用 | 22+ 内置 CE 应用（node.js 子集解释器、微型 C 编译器 cc、ocntools 工具箱（文件管理器/十六进制编辑/搜索/版本控制）、adofai 音游、calc、curl…）；应用可从磁盘分发，内核内嵌副本仅作 fallback；`pkg install/remove` 装卸签名扩展 |
| 包管理 | 本地 `/pkg/` 仓库 + v2.70 远程仓库：`pkg repo [URL]` / `pkg update` / `pkg fetch NAME\|URL`，HTTP 拉签名包后验签安装（二进制安全下载 `net_http_download`） |
| 桌面 | 可拆卸图形桌面扩展（v2.69 P1 已落地，见 `docs/developer/93-设计规格/gui/CDE-模块化设计.md`）：`desktop.ce` 纯用户态桌面经 `pkg install/remove desktop` 装卸，内核只提供鼠标原语(gotoxy/gfx)+通用图形原语；新增 CE 槽 66..68 mouse_x/y/buttons |

## 文档索引

- [`docs/README.md`](docs/README.md) —— **文档总入口：开发者 / 用户手册 / 历史版本 / 临时废弃**
- [`docs/developer/README.md`](docs/developer/README.md) —— **开发者文档入口（架构/上手/代码地图/GUI 契约/构建/门禁/排错）**
- [`docs/developer/90-待办/全局待办总表.md`](docs/developer/90-待办/全局待办总表.md) —— **当前待办与承诺回填**
- [`docs/developer/91-上游学习/README.md`](docs/developer/91-上游学习/README.md) —— 官方 `Nothing-Left2024/CatOS-Next` 学习与设备特定结论
- [`docs/developer/92-经验与判例/README.md`](docs/developer/92-经验与判例/README.md) —— 易错点、可复用经验、内核问题清单
- [`docs/developer/93-设计规格/README.md`](docs/developer/93-设计规格/README.md) —— GUI/ABI/网络/包/测试/战略设计规格
- [`docs/用户手册/README.md`](docs/用户手册/README.md) —— 快捷键、图形模式、桌面自启动
- [`docs/历史版本变更/README.md`](docs/历史版本变更/README.md) —— 全版本精华与各版本变更说明
- [`docs/临时废弃/README.md`](docs/临时废弃/README.md) —— 旧交接/旧报告/重复稿，**不是当前事实**
- [`docs/临时废弃/ROADMAP-通用操作系统.md`](docs/临时废弃/ROADMAP-通用操作系统.md) —— 通用化路线图（行动纲领）
- [`docs/developer/93-设计规格/gui/CDE-模块化设计.md`](docs/developer/93-设计规格/gui/CDE-模块化设计.md) —— 可拆卸可安装图形桌面扩展
- `kernel_v25/extapp/docs/API.txt` —— CE ABI 系统调用表（v2.14）
- `docs/` 其余文件 —— 设计文档与历史记录；新文档先放 `docs/临时废弃/`，用完提炼

## 目录结构

| 路径 | 说明 |
|---|---|
| `kernel_v25/` | **内核与构建的唯一源码事实**（`src/`、`include/`、`extapp/`、`build/`） |
| `kernel_v25/build/apps.list` | 内置应用**单一来源清单**（build.sh 与 gen_builtin.py 共用） |
| `kernel_v25/build/mkdisk.py` | 宿主侧生成预装应用的 FAT32 磁盘（#90） |
| `tests/` | CE 格式测试、CE 回归、QEMU 实机回归、宿主侧测试工具 |
| `docs/` | 四类文档：开发者 / 用户手册 / 历史版本 / 临时废弃，入口 `docs/README.md` |
| `CatOS_Logo/` | 品牌 Logo 源资产（16–1024 px PNG、ICO、像素 SVG） |
| `artifacts/` | 门禁日志、运行截图、交付索引（`artifacts/delivery/INDEX.md`） |
| `deliverables/` | 原型与阶段性交付附件 |
| `release/` | 本地发布归档；`release/archive/` 放旧 ISO/kernel，**gitignored** |
| `_archive/` | 本地快照/旧根文件备份（zip 等，**gitignored**） |
| `build.sh` | 根目录构建入口（委托给 `kernel_v25/build.sh`） |

## 构建

依赖：GNU 工具链（MSYS2 mingw32 的 `gcc` / `ld` / `objcopy`）、`python`（用于 CE 应用
打包与 ISO 生成）、以及 **已入库的 GRUB 引导模板** `kernel_v25/build/catos_work.iso`。

```sh
sh build.sh kernel   # 仅产出 kernel_v25/build/kernel.bin
sh build.sh iso      # 产出 kernel.bin 与 kernel_v25/catos.iso
sh build.sh disk     # 产出预装全部应用的 catos_disk.img（应用与内核解耦，#90）
```

在 Windows（Git Bash）下的推荐调用方式——显式给出 MinGW 路径，避免 `gcc` 被其他
工具链劫持：

```sh
cd kernel_v25 && env -i \
  PATH=/d/msys/mingw32/bin:/usr/bin:/bin HOME=/tmp TMP=/tmp TEMP=/tmp \
  PYTHON=/c/Users/Admin/.workbuddy/binaries/python/versions/3.13.12/python.exe \
  sh build.sh iso
```

ISO 的组装由 `kernel_v25/build/patch_work_iso.py` 完成：它读取 GRUB 模板
`build/catos_work.iso`，把 `kernel.bin` 作为 `kernel.bin;1` 目录项追加进去。
**该模板是构建的必需输入，必须随仓库一起分发**（详见 `.gitignore` 中的说明）。

## 运行

```sh
# 纯 ISO（应用来自内核内嵌 fallback）
qemu-system-i386 -cdrom kernel_v25/catos.iso -m 256

# ISO + 预装磁盘（应用来自磁盘，推荐，#90 之后的主形态）
qemu-system-i386 -cdrom kernel_v25/catos.iso -m 256 -hda kernel_v25/catos_disk.img
```

启动后即以 **root** 登录（提示符 `root@catos:/$`）。常用命令：`help` / `ls` / `cat` /
`cp` / `mv` / `rm` / `run` / `whoami` / `caps` / `faultinfo` / `fsck`；用户管理：
`useradd` / `su` / `login` / `passwd` / `chcaps` / `chmod` / `chown`；进阶工具：
`ocntools`（文件管理器/十六进制编辑/搜索/版本控制）、`adofai`（音游）。

## 测试

```sh
python tests/test_mkce.py          # CE01 格式单元测试（48 例）
python tests/ce_regress.py         # CE 应用回归（宿主模拟器）
python tests/test_app_list.py      # apps.list 单一来源守卫
python tests/qemu_regress.py kernel_v25/catos.iso --qemu 'C:\qemu-portable\qemu-system-i386.exe'
# 其余实机回归：ot_regress / diag_regress / disk_regress / user_regress / vprobe_regress /
#              snd_regress / gfx24_regress / svga24_regress（-vga vmware）/ heap_regress /
#              go_regress（各自独立 monitor 端口）
```

## 许可

仓库内代码与文档仅供学习与研究使用。

---

## 附录：v2.80 交付回填（2026-11-25，仅回填，不改上文正文）

- **交付基线**：main / `feat/gui-blocks` HEAD `70df122`；源码/ISO 基线提交 `502d203`（tree `20e607577b24815b91a018b6e2739705bd197c39`），其后均纯文档，`kernel_v25/` 源码未再变。
- **双 ISO**（各 12,079,104 B）：release `catos-v2.80.iso` `c6ebc9d3656e6adec74862eb551ec0deb391adebdce5338b24f841d1246099fe`；test `catos-v2.80-test.iso` `1cf2f08ecda65032fef19368294e6a18e7dcdd4a07e2486f6c3712b2e5adbdd8`。
- **门禁**：vprobe 10/10（157.1s）、E3 2/2（80.1s）、F11 9/9（161.8s），`check_link_layout.py --strict` RC=0；日志 `gate-{vprobe,e3,f11}-full-0930.log`。
- **ACPI 关机已入 main**：`502d203` 仅 cherry-pick `94f3ba1`——PM1_CNT 端口偏移 `0x48/0x4C → 0x40/0x44`、守卫 `paging_map_top()`、`poweroff` 别名 + 关机串口打点；纯加法 `paging_map_top()` 访问器，本线 `task_page_is_user()` 保留。
- **`feat/smp` 未整体合并**：其 merge-base 为旧基 `76d0f646`，整体合并会回退已交付的 TLS 状态码透传（`77f0ec0`）、browser v0.1、ring3 镜像 US 位修因（`8fea31e`）；故只做选择性 cherry-pick，未带 `6e99d5e` AHCI 骨架。
- **AHCI D4 实测**：本线未编入 AHCI 驱动（仅 `ata.c` IDE/ATAPI PIO）；AHCI 诊断 `PxTFD=0x130 / PxSIG=0x101 / DMA 全零`，HBA 未响应，IDENTIFY/DMA 未打通，D4 保持 🔶 deferred。
