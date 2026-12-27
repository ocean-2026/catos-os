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
3. 第二批收尾（2026-12-27）：BLOCKER-1 按方案①处置（保留嵌入 + GPLv2 通知与源码要约）；GAP-1（tiny-AES-c）已核实为 Unlicense / 公有领域并补头、落 LICENSE；GAP-2（ASCII 位图）隔离口径已说明；GAP-3（TTF）两份许可全文已随附；GAP-4（样本位图）已确认为仓内自生成；`tls_p384.c` SPDX 误标已更正为 Apache-2.0 自研。
4. 本线改动仅涉及许可 / 通知 / 文档 / 报告与注释；未改内核逻辑、ABI、槽位、MAX、栈、freestanding 红线或构建语义。
5. **验证状态**：本线仅做宿主侧 `sh build.sh kernel` clean 编译复核（rc=0，kernel.bin sha256 `ddefa504…5593a2`，与基线一致，二进制逐位相同；改动文件仅注释 / 许可头，无新增告警，现存两条告警在未改动的 `cap2p_render.c`、`locale.c`）。QEMU 全量门禁、install-boot、宿主 conformance/bootstrap/Tier-0 回归按批次集成纪律，留待集成分支由另一子代理统一验收；本报告不构成门禁通过结论。

## 2. 逐目录审计清单

| # | 路径 | 组件 / 作者 | 原始许可 | 版权 | 是否编入内核镜像 | 证据 / 处置 |
|---|---|---|---|---|---|---|
| 1 | `legal/GPL-3.0.txt`、`legal/GRUB-GPLv3-NOTICE.txt`、`legal/GRUB-SOURCE-OFFER.txt` | GNU GRUB 2.06 / Super Grub2 Disk 2.06s4 | GPLv3-or-later | FSF 1999-2024；Adrian Gibanel Lopez 等 2009-2015 | 否（独立引导程序，未链接进内核） | 三件套保留不动；独立程序，不被内核 GPL 传染 |
| 2 | `third_party/links/links-2.30/`（按需抓取，不入库）；`kernel_v25/extapp/bin/links-musl.elf`、`links.elf`、`links-musl-pie.elf` | Links 2.30 无头浏览器（Mikulas Patocka 等） | GPLv2 | 上游 AUTHORS 列出的作者 / 贡献者 | 部分：`links-musl.elf` 嵌入 fallback；另两个仅探针用 | 方案①：保留嵌入，随附 `legal/GPL-2.0.txt`、`LINKS-GPLv2-NOTICE.txt`、`LINKS-SOURCE-OFFER.txt`；源码不经 `build.sh:289` 编入 |
| 3 | `kernel_v25/src/third_party/uecc/`（`uECC.c`、`uECC.h`、`uECC_vli.h`、`types.h`、`curve-specific.inc`、`platform-specific.inc`） | uECC | BSD 2-Clause | Copyright 2014/2015 Kenneth MacKay | 是（`build.sh:289` 含 `src/third_party/uecc/uECC.c`） | 头注释保留原 BSD 声明；不重授权 |
| 4 | `kernel_v25/src/third_party/tiny-aes/`（`aes.c`、`aes.h`、`LICENSE`） | tiny-AES-c（`github.com/kokke/tiny-AES-c`） | 公有领域 / Unlicense | 上游未具名版权人 | 是（`build.sh:289` 含 `src/third_party/tiny-aes/aes.c`） | GAP-1 已闭环：补许可头与 LICENSE 记录 |
| 5 | `kernel_v25/src/crypto.c`（:377 起 TweetNaCl 段） | TweetNaCl X25519/Ed25519/SHA-512 | public domain | TweetNaCl, tweetnacl.cr.yp.to 20140427 | 是（`crypto.c` 在 `build.sh:289`） | 段首注释保留出处 |
| 6 | `third_party/stb/`（`stb_image.h`、`LICENSE-stb.txt`、`SOURCE.md`） | stb_image | public domain / MIT 双选 | Copyright (c) 2017 Sean Barrett | 否（无 `STB_IMAGE_IMPLEMENTATION`；`build.sh` 不含 stb） | 参考留存；`browser.c` 仅注释提及 |
| 7 | `kernel_v25/src/font_hz.inc` | GNU Unifont 16.0.01 GB2312 子集 | GPLv2+ 字体嵌入例外 / SIL OFL 1.1 双选 | GNU Unifont 贡献者 | 是（`render_font.c:21` 摄入） | 全文 `kernel_v25/tools/UNIFONT-LICENSE.txt`、`OFL-1.1.txt` |
| 8 | `kernel_v25/src/font_ascii.inc` | IBM VGA / CP437 8×16 位图 | 位图事实公有领域；输入脚本 SPDX GPL-2.0 | — | 是（`render_font.c:20` 摄入） | GAP-2：仅抽位图行，未拷贝 GPL 代码文本，口径已说明 |
| 9 | `kernel_v25/fonts/DejaVu-subset.ttf`、`LiberationSans-subset.ttf` | DejaVu / Liberation Sans 子集 | DejaVu：Bitstream Vera 式许可；Liberation：SIL OFL 1.1 | Bitstream/Tavmjong Bah；Google 2010 / Red Hat 2012 | 否（`src/ttf.c` 未接入 `build.sh`） | GAP-3：许可全文落 `legal/DEJAVU-LICENSE.txt`、`legal/LIBERATION-LICENSE.txt`；精确上游发行版本待发布前复核 |

### 2.1 其余已核为自研 / 无外部拷贝的位置

- `include/cc_std/`（`cc_rt.h`、`glib.h`、`limits.h`）：glib.h 明确声明未复制 GLib（LGPL）代码，为形状级独立重实现；其余为 freestanding 最小运行时。归 Apache-2.0。
- `tools/l3/`（`as386.c`、`ldce.c`、`packce.c` 等）：L3 自研 i386 扁平镜像工具链。归 Apache-2.0。
- `tools/clang-eval/freestanding-stub/string.h`、`tools/clang-eval/glib-lite/glib.h`：Northstar 编译线的最小桩头，注释明确「NORTHSTAR SOURCE IS NOT COPIED INTO THIS HEADER」。归 Apache-2.0。
- `kernel_v25/extapp/` 各 CE（含 `adofai.c`、`cc.c`、`go.c`、`curl.c` 等）：除 `adofai.c:2` 注明来自内部 2026-11-11 交接 zip（game.c）外，未见外部源码拷贝；`curl.c` 为参考样例、非发行 curl。除 `apps.list` 白名单 8 件外，其余 CE 不打进 ISO。
- `kernel_v25/node/node.c`、`TEST.JS`：自研节点探针；未在 `apps.list` 常驻。
- 样本图 `kernel_v25/extapp/samples/{demo.png,desktop.bmp,photo32.bmp}`：64×48 测试图，由仓内脚本 `kernel_v25/tools/gen_samples.py` 纯 Python 确定性生成（渐变 + 红蓝绿块），无外部素材，见 GAP-4。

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

### GAP-1 tiny-AES-c 许可头 —— 已闭环（已补）
- 核实：上游 `github.com/kokke/tiny-AES-c`，README 原话 "All material in this repository is in the public domain."；上游仓库未具名版权人、无独立 LICENSE 文件；第三方包注册库（ConanCenter、geekrepos、相关 third-party notices）归类为 Unlicense。核对日期 2026-12-27。
- 处置：`aes.c` / `aes.h` 头部补回许可 / 出处说明；目录内落 `kernel_v25/src/third_party/tiny-aes/LICENSE`，记录上游 URL、核对日期、许可判定依据与 Unlicense 全文。未编造版权人。
- 上游版本：仓内未记录精确上游 commit；子集化 / 快照来源为 CatOS links-port 线。

### GAP-2 ASCII 位图隔离口径 —— 已说明（口径闭环）
- 现象：生成器输入 `kernel_v25/tools/font_8x16-linux.c` 标注 `SPDX-License-Identifier: GPL-2.0`（Linux 内核字体源）；产出 `font_ascii.inc` 注释称位图为事实公有领域。
- 隔离口径：`font_ascii.inc` 仅抽取 8×16 位图数据行，未拷贝 GPL-2.0 代码文本、算法或注释；生成器脚本保留其自身 SPDX 标注不变。产出位图按事实公有领域处理。NOTICE §8 已补注。
- 遗留：若对外发行后法务对「位图数据 vs GPL 代码」隔离口径另有要求，再行复核；本线不改动 freestanding 源码。

### GAP-3 子集 TTF 随附许可 —— 已补全文（版本待复核）
- 现象：`DejaVu-subset.ttf`、`LiberationSans-subset.ttf` 入库，仓内原无对应 LICENSE/OFL 全文。
- 处置：
  - `legal/DEJAVU-LICENSE.txt`：上游 dejavu-fonts/dejavu-fonts master LICENSE 原文（Bitstream Vera 式许可；DejaVu 改动公有领域；Arev 字形 (c) Tavmjong Bah），2026-12-27 抓取。
  - `legal/LIBERATION-LICENSE.txt`：上游 liberationfonts/liberation-fonts main LICENSE 原文（SIL OFL 1.1，Reserved Font Name "Liberation"；digitized data (c) 2010 Google，(c) 2012 Red Hat），2026-12-27 抓取。
- 遗留：子集 TTF 名表在子集化时被剥离，仓内未记录精确上游发行版本；对外发布前需按字形匹配回上游特定发行，复核其许可文件。两份 TTF 当前均未编入镜像（`src/ttf.c` 未接 `build.sh`）。

### GAP-4 样本位图出处 —— 已闭环（仓内自生成）
- 结论：`extapp/samples/demo.png`（64×48 索引色 PNG）、`desktop.bmp`（64×48 24bpp）、`photo32.bmp`（64×48 32bpp）均由仓内脚本 `kernel_v25/tools/gen_samples.py` 纯 Python（struct + zlib，无图像库）确定性生成：上半蓝 / 青渐变，下半红 / 绿两块调色板。
- 证据：提交 `cfc490bd`（ocean-2026，2026-12-10，"内置真实样例图(BMP24/32+PNG8索引)"）；`gen_samples.py` 头部 docstring 与 `px()` / `write_bmp()` / PNG 写出逻辑。无外部素材、无第三方版权头。归自研 Apache-2.0。

### `tls_p384.c` SPDX 口径复核 —— 已更正（自研 Apache-2.0）
- 逐段核对：文件内无版权串、无第三方标识、无 "adapted / derived / based on" 标记；函数命名与数据布局（`bw` 12×uint32_t  limb、`bmul24`、`rem_mod`、`af_add`、`jdbl`、`jadd_mixed`、`j_mul`）与仓内 BSD uECC（`uECC_vli_*` / `vli_*` / `muladd` / `XYcZ_add` / `EccPoint_mult`，`uECC_word_t` vli）无共享标识符或结构对应。
- 结论：确为按教科书公开 ECC 算术（ANSI X9.62 / SEC1、FIPS 186-4）自研，未拷贝 BSD 第三方 ECC 实现。原 `SPDX-License-Identifier: BSD-2-Clause` 系误标。
- 处置：头注释改为 `Copyright 2026 ocean-2026` / `SPDX-License-Identifier: Apache-2.0`，并注明自研来源与更正日期；未改动任何函数体或代码语义。编译复核 rc=0，kernel.bin 与基线逐位一致。

## 5. BLOCKER-1：Links GPLv2 预编译 fallback 随镜像嵌入 —— 方案①已落地

- 事实：`kernel_v25/extapp/bin/links-musl.elf`（Links 2.30，GPLv2 编译产物）由 `gen_builtin.py:100` OPTIONAL 嵌入 `/bin/links-musl.elf`，随内核 / ISO 分发。另两个 ELF（`links.elf` glibc 静态、`links-musl-pie.elf` musl PIE）不嵌入镜像，仅宿主 / QEMU 探针取用。
- 决策（2026-12-27 拍板，方案①）：**保留** `links-musl.elf` 嵌入，不移除、不删二进制、功能不回退；随发行物补齐 GPLv2 通知与对应源码 / 源码要约。
- 证据链（源码树获取方式 → 构建脚本 → 要约可履行性）：
  1. 上游源码：`https://links.twibright.com/download/links-2.30.tar.bz2`，6,569,493 B，sha256 `c4631c6b5a11527cdc3cb7872fc23b7f2b25c2b021d596be410dadb40315f166`，记于 `tools/links/SHA256SUMS`；2026-12-27 重新下载并与 manifest 校验一致。上游 `COPYING` 为 GPLv2，`AUTHORS` 列出 Mikulas Patocka、Petr Kulhavy、Karel Kulhavy、Martin Pergel 及贡献者。
  2. 可复现构建：`tools/links/fetch.sh` 校验 sha 后解压到 `third_party/links/links-2.30/`（tarball / 源码树 gitignored，仅脚本与 manifest 入库）；`tools/links/build_musl.sh` 钉 esmil/musl commit `194f9cf93da8ae62491b7386edf481ea8565ae4e` 构建静态 i386 musl 工具链；`LINKS_MODE=musl sh tools/links/build_links.sh` 调 `trim_intl.py` 裁英文 UI、纯文本无 SSL / 压缩 / 图形后端，静态链接后 strip 出 `links-musl.elf`。
  3. 二进制指纹：嵌入产物 sha256 `491d7b5b32845ceccfac944ee5a6aa7363ea98394f5fe533ce1fc3f802ff1da8`，812,188 B；`links.elf` `b54d5dda…d8be`；`links-musl-pie.elf` `8fe90205…62f074e`。
  4. 随附文本：`legal/GPL-2.0.txt`（gnu.org 官方 GPLv2 全文）、`legal/LINKS-GPLv2-NOTICE.txt`（归属、嵌入位置、独立程序、无担保声明）、`legal/LINKS-SOURCE-OFFER.txt`（URL、sha、构建步骤、三年书面要约口径）。
- 独立程序口径：Links 为独立静态程序，未链接进 CatOS 内核；内核与用户态是独立作品，不因携带 GPL 程序而被 GPL 传染。
- 遗留（发布前）：对外发行时需确认上述通知 / 要约文本随发行物实际送达；若未来改走方案②（移除嵌入）或方案③（书面接受义务），再相应更新本报告与 NOTICE。本线未改动 `gen_builtin.py`、未删二进制、未重授权。

## 6. 三处清单一致性核对

- `README.md`「许可与交付」表、`legal/NOTICE` 第 1–9 节、本报告第 2 节：组件、路径、许可、是否入镜像口径逐项对齐（第二批收尾后已复核一致）。
- 口径区分：`links-musl.elf` 为预编译二进制嵌入 fallback，而 Links 源码不经 `build.sh:289` 内核清单编译——二者不矛盾（源码不编入，二进制嵌入）。
- `legal/` GRUB 三件套未改动；第二批新增 `legal/GPL-2.0.txt`、`legal/LINKS-GPLv2-NOTICE.txt`、`legal/LINKS-SOURCE-OFFER.txt`、`legal/DEJAVU-LICENSE.txt`、`legal/LIBERATION-LICENSE.txt`。

## 7. 本线改动边界

- 第一批：`LICENSE`、`README.md`、`legal/NOTICE`、本报告、`全部待办.md` §4、`artifacts/nightshift/回复要点/`。
- 第二批：`legal/GPL-2.0.txt`、`legal/LINKS-GPLv2-NOTICE.txt`、`legal/LINKS-SOURCE-OFFER.txt`、`legal/DEJAVU-LICENSE.txt`、`legal/LIBERATION-LICENSE.txt`；`kernel_v25/src/third_party/tiny-aes/LICENSE`（新）；`aes.c`、`aes.h` 许可头注释；`kernel_v25/src/tls_p384.c` 头注释（SPDX 更正，函数体未动）；本报告、`README.md`、`legal/NOTICE`、待办与要点。
- 未改：内核 freestanding 逻辑、CE 源码、构建脚本语义、ABI、槽位、MAX、栈尺寸、版本号、ISO / 打包；未合 main、未 push、未出 ISO。生成物（`kernel_v25/src/symtab.inc`、`builtin_apps.inc`、`build/` 产物）gitignored，不入库。
