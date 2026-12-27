# v298 主仓许可落地审计报告

- 基线：main `620e469db949c4499d687d0bcbdd9e790544b9a2`
- 分支：`feat/v298-license-apache`（独立 worktree `/home/user/wt/license`，未合 main、未 push）
- 日期：2026-12-27
- 决策口径（用户已定，未改）：自研主体采用 Apache-2.0，版权行 `Copyright 2026 ocean-2026`；既有 GPL / 三方组件保留原许可、不重授权。
- 审计范围：`kernel_v25/src/`（含 `src/third_party/`）、`kernel_v25/extapp/`（不含 `extapp/bin/` 二进制）、`tools/`、`third_party/`、`kernel_v25/fonts/`、根目录脚本与头文件。
- 范围外（不在本报告逐件核对内）：`artifacts/`、`docs/临时废弃/`、`deliverables/`、`bench/`、`vmware/`、`simout*/`、`_archive/` 等历史 / 产物 / 归档目录。

## 1. 结论摘要

1. 自研主体（内核自研模块、CE 应用、工具链、脚本、自有文档）在源码注释中未见外部拷贝痕迹，可按 Apache-2.0 落地。
2. 逐件确认的第三方 / 既存组件共 **9 类**，清单已同步到 `README.md`「许可与交付」与 `legal/NOTICE`，三处口径一致。
3. 发现 **1 个对外发布前必须由父代理 / 用户拍板的 BLOCKER**（BLOCKER-1：Links GPLv2 预编译 fallback 二进制随镜像嵌入）与 **4 个许可缺口（GAP-1~4）**。本线未擅自删除、重授权或补写源码许可头。
4. 本线改动仅涉及 `LICENSE`、`README.md`、`legal/NOTICE`、本报告、待办与要点记录；未改任何 freestanding / 内核源码语义。
5. **验证状态**：本线仅做宿主侧 `sh build.sh kernel` clean 编译复核（rc=0，kernel.bin sha256 `ddefa504…5593a2`，与基线一致，无新增源码告警）。QEMU 全量门禁、install-boot、宿主 conformance/bootstrap/Tier-0 回归按批次集成纪律，留待集成分支由另一子代理统一验收；本报告不构成门禁通过结论。

## 2. 逐目录审计清单

| # | 路径 | 组件 / 作者 | 原始许可 | 版权 | 是否编入内核镜像 | 证据 / 处置 |
|---|---|---|---|---|---|---|
| 1 | `legal/GPL-3.0.txt`、`legal/GRUB-GPLv3-NOTICE.txt`、`legal/GRUB-SOURCE-OFFER.txt` | GNU GRUB 2.06 / Super Grub2 Disk 2.06s4 | GPLv3-or-later | FSF 1999-2024；Adrian Gibanel Lopez 等 2009-2015 | 否（独立引导程序，未链接进内核） | 三件套保留不动；独立程序，不被内核 GPL 传染 |
| 2 | `third_party/links/links-2.30/`（按需抓取，不入库）；`kernel_v25/extapp/bin/links-musl.elf`、`links.elf`、`links-musl-pie.elf` | Links 2.30 无头浏览器 | GPLv2 | Links 贡献者 | 部分：`links-musl.elf` 嵌入 fallback；另两个仅探针用 | 见 BLOCKER-1；源码不经 `build.sh:289` 编入 |
| 3 | `kernel_v25/src/third_party/uecc/`（`uECC.c`、`uECC.h`、`uECC_vli.h`、`types.h`、`curve-specific.inc`、`platform-specific.inc`） | uECC | BSD 2-Clause | Copyright 2014/2015 Kenneth MacKay | 是（`build.sh:289` 含 `src/third_party/uecc/uECC.c`） | 头注释保留原 BSD 声明；不重授权 |
| 4 | `kernel_v25/src/third_party/tiny-aes/`（`aes.c`、`aes.h`） | tiny-AES-c | 段内注释称 public domain / unlicense；源文件自身许可头缺失 | 待核 | 是（`build.sh:289` 含 `src/third_party/tiny-aes/aes.c`） | 见 GAP-1；未补写头 |
| 5 | `kernel_v25/src/crypto.c`（:377 起 TweetNaCl 段） | TweetNaCl X25519/Ed25519/SHA-512 | public domain | TweetNaCl, tweetnacl.cr.yp.to 20140427 | 是（`crypto.c` 在 `build.sh:289`） | 段首注释保留出处 |
| 6 | `third_party/stb/`（`stb_image.h`、`LICENSE-stb.txt`、`SOURCE.md`） | stb_image | public domain / MIT 双选 | Copyright (c) 2017 Sean Barrett | 否（无 `STB_IMAGE_IMPLEMENTATION`；`build.sh` 不含 stb） | 参考留存；`browser.c` 仅注释提及 |
| 7 | `kernel_v25/src/font_hz.inc` | GNU Unifont 16.0.01 GB2312 子集 | GPLv2+ 字体嵌入例外 / SIL OFL 1.1 双选 | GNU Unifont 贡献者 | 是（`render_font.c:21` 摄入） | 全文 `kernel_v25/tools/UNIFONT-LICENSE.txt`、`OFL-1.1.txt` |
| 8 | `kernel_v25/src/font_ascii.inc` | IBM VGA / CP437 8×16 位图 | 位图事实公有领域；输入脚本 SPDX GPL-2.0 | — | 是（`render_font.c:20` 摄入） | 见 GAP-2 |
| 9 | `kernel_v25/fonts/DejaVu-subset.ttf`、`LiberationSans-subset.ttf` | DejaVu / Liberation Sans 子集 | 许可文本待补 | DejaVu/Bitstream；Liberation（SIL OFL 1.1） | 否（`src/ttf.c` 未接入 `build.sh`） | 见 GAP-3；未删除 |

### 2.1 其余已核为自研 / 无外部拷贝的位置

- `include/cc_std/`（`cc_rt.h`、`glib.h`、`limits.h`）：glib.h 明确声明未复制 GLib（LGPL）代码，为形状级独立重实现；其余为 freestanding 最小运行时。归 Apache-2.0。
- `tools/l3/`（`as386.c`、`ldce.c`、`packce.c` 等）：L3 自研 i386 扁平镜像工具链。归 Apache-2.0。
- `tools/clang-eval/freestanding-stub/string.h`、`tools/clang-eval/glib-lite/glib.h`：Northstar 编译线的最小桩头，注释明确「NORTHSTAR SOURCE IS NOT COPIED INTO THIS HEADER」。归 Apache-2.0。
- `kernel_v25/extapp/` 各 CE（含 `adofai.c`、`cc.c`、`go.c`、`curl.c` 等）：除 `adofai.c:2` 注明来自内部 2026-11-11 交接 zip（game.c）外，未见外部源码拷贝；`curl.c` 为参考样例、非发行 curl。除 `apps.list` 白名单 8 件外，其余 CE 不打进 ISO。
- `kernel_v25/node/node.c`、`TEST.JS`：自研节点探针；未在 `apps.list` 常驻。
- 样本图 `kernel_v25/extapp/samples/{demo.png,desktop.bmp,photo32.bmp}`：64×48 测试图，无第三方版权头，见 GAP-4。

## 3. 编入镜像的核实证据

### 3.1 内核 C 源文件清单（`kernel_v25/build.sh:289`）

- 清单内含：`src/third_party/tiny-aes/aes.c`、`src/third_party/uecc/uECC.c`。
- 清单内 **0 处** `links`、**0 处** `stb`（`grep -c` 核验）。
- 即：Links 不以源码形式编入内核；stb 头不编入。

### 3.2 内置文件系统嵌入（`kernel_v25/build/gen_builtin.py`）

- 内置 /bin 的 CE 由 `build/apps.list` 白名单决定：`vprobe e3probe cc allocprobe heaptest hw hello captest`；包由 `build/pkg.list` 决定。
- OPTIONAL 清单第 100 行：`("/bin/links-musl.elf", .../extapp/bin/links-musl.elf)` —— 该文件存在时被嵌入 fallback。
- `links.elf`、`links-musl-pie.elf` 不在嵌入清单，仅被 `tests/links_*.py`、`tests/v294_webdump_local_probe.py` 在宿主 / QEMU 探针中取用。

### 3.3 stb 未接线

- 全仓无 `#define STB_IMAGE_IMPLEMENTATION`；`src/gui/browser.c:10` 仅注释提及图片解码为 v0 砍项。

### 3.4 字体接入

- `render_font.c:20-21` 同时摄入 `font_ascii.inc`、`font_hz.inc`，二者随内核编译进镜像。
- `src/ttf.c` 不在 `build.sh:289` 清单；两份子集 TTF 未被运行时读取（`ttf.c` 内无 `.ttf`/`fonts/` 路径引用）。

## 4. 缺口与遗留项

### GAP-1 tiny-AES-c 缺源文件许可头
- 现象：`aes.c` / `aes.h` 头注释无版权 / 许可行；`tls_aes.c:3-4` 标注 public domain / unlicense。
- 处置：需对照上游 tiny-AES-c 仓库确认许可文本后再决定是否补头；本线未擅自写入。**建议**：补上游 LICENSE 文本到 `third_party/tiny-aes/` 并在源文件头补回原始声明。

### GAP-2 ASCII 位图输入脚本为 GPL-2.0
- 现象：生成器输入 `kernel_v25/tools/font_8x16-linux.c` 标注 `SPDX-License-Identifier: GPL-2.0`（Linux 内核字体源）；产出 `font_ascii.inc` 注释称位图为事实公有领域。
- 处置：仅抽取位图行、未拷贝 GPL 代码文本；需法务 / 父代理确认「位图数据 vs GPL 代码」的隔离口径，必要时在 NOTICE 补注。

### GAP-3 子集 TTF 缺随附许可文本
- 现象：`DejaVu-subset.ttf`、`LiberationSans-subset.ttf` 入库但仓内无对应 LICENSE/OFL 全文。
- 处置：当前不编入镜像；对外发布前应补 DejaVu/Bitstream 许可与 Liberation SIL OFL 1.1 全文到 `legal/` 或 `kernel_v25/fonts/`。

### GAP-4 样本位图出处未标注
- 现象：`extapp/samples/` 三张测试图无来源 / 版权说明。
- 处置：确认是否自生成；若为外部素材，补出处与许可；本线未替换。

### 待父代理复核项
- `kernel_v25/src/tls_p384.c:21` 标注 `SPDX-License-Identifier: BSD-2-Clause`，但其正文为按教科书公开 ECC 算术的自研实现。许可声明与自研口径是否一致需复核；按纪律本线未改源码。

## 5. BLOCKER-1：Links GPLv2 预编译 fallback 随镜像嵌入（发布前拍板）

- 事实：`kernel_v25/extapp/bin/links-musl.elf`（Links 2.30，GPLv2 编译产物）由 `gen_builtin.py` OPTIONAL 嵌入 `/bin/`，随内核 / ISO 分发。
- 风险：GPLv2 二进制随作品分发时，通常对应 GPLv2 通知、对应源码 / 源码要约义务；而 Links 源码树 `third_party/links/links-2.30/` 不入库（按需 fetch）。
- 待决策（交父代理 / 用户）：
  1. 保留该 fallback 嵌入，并在发布物补齐 GPLv2 通知与对应源码 / 要约；或
  2. 从嵌入清单移除 `links-musl.elf`（探针线另行取用），使发行镜像不含 GPLv2 二进制；或
  3. 维持现状并由用户书面接受相应 GPL 义务。
- 本线未改动 `gen_builtin.py`、未删二进制、未重授权。

## 6. 三处清单一致性核对

- `README.md`「许可与交付」表、`legal/NOTICE` 第 1–9 节、本报告第 2 节：组件、路径、许可、是否入镜像口径逐项对齐。
- 不一致项已在本节显式标注：README / NOTICE 据实写明 `links-musl.elf` 为嵌入 fallback（与「Links 源码未编入」并存，二者不矛盾：源码不编入，预编译二进制嵌入）。
- `legal/` GRUB 三件套未改动。

## 7. 本线改动边界

- 新增 / 修改：`LICENSE`、`README.md`、`legal/NOTICE`、本报告、`全部待办.md` §4、`artifacts/nightshift/回复要点/`。
- 未改：内核 freestanding 源码、CE 源码、构建脚本语义、ABI、版本号、ISO / 打包；未合 main、未 push、未出 ISO。
