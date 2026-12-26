# Handoff：Northstar 移植调研（CatOS v2.96）

## 1. 本轮状态

- 完成：源码拉取与规模/语言/依赖/构建/线程/syscall 调研；CatOS 平台能力对照；最小可编译模块选定与宿主自测；缺口三态表与挂账；v2.96 小步落地 G3（单调时钟 CE 槽）、G7（内核侧非阻塞 RX 钩子），各带宿主侧回归探针与日志。
- 未做（明确边界）：**未在 CatOS 内核上编译/运行 Northstar**；未重建 ISO / 未跑客态 QEMU 回归；未 push main；未触碰主工作树 `/home/user/wt/integ`。本轮内核改动仅追加式（ABI 槽 106、netstack 钩子），低冲突文件，待主线门禁后并入。
- 分支：`research/northstar`，基线 `b15e33db`（fast-forward 自调研 commit `64ca27cf`）；本分支产物在 `artifacts/review/v296-northstar/` 与 `tests/`。

## 2. 交付物（绝对路径）

| 文件 | 内容 |
|---|---|
| `/home/user/wt/northstar/artifacts/review/v296-northstar/northstar-survey.md` | 源码/版本/许可证/规模、Rust 专项、依赖清单与可裁剪性、构建系统、运行环境依赖、syscall/libc 需求表、阶段范围 |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/porting-checklist.md` | 平台缺口三态表（P1–P16）、阶段 A–F、验收/阻塞/依赖、Tier-0/1/2 最小可编译模块（文件清单 + 命令）、止损线 |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/handoff-northstar.md` | 本文件 |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/stats.txt` | 可复现规模统计输出 |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/scripts/survey_stats.sh` | 只读统计脚本 |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/scripts/build_tier0.sh` | Tier-0 宿主编译 + 自测脚本 |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/scripts/build_tier0.c` | Tier-0 自测 driver（断言） |
| `/home/user/wt/northstar/artifacts/review/v296-northstar/compat/ns-glib-lite.h` | Tier-0 GLib 类型 stub（最小，非完整 GLib 层） |

外部源码（未提交，仅供复核）：`/home/user/src/northstar-web-browser-main`、`/home/user/src/northstar`（git，tag/commit）、`/home/user/src/lexbor`（pinned `c7d7c4a`）。

## 3. 关键数字摘要

- **Northstar**：仓库 `github.com/nordstjernen-web/northstar-web-browser`；main `5902bb12`（1.0.35-dev），稳定基线 tag `1.0.34` `a435316b`；GPL-3.0-or-later。
- 规模：581 文件；引擎扁平 C **97 文件 / 220,923 LOC**；GTK 外壳 7,486；音频 3,896；web-text-lib 39,062 C + 12,021 H；pl_mpeg 4,450。
- **Rust：0**（全树、跨 tag 复核）；0 C++/0 汇编。Rust 线参考实现是家族的 Southstar（Rust/Cargo），不是 Northstar。
- 必需系统库：GLib/GObject/GIO ≥2.80、Cairo ≥1.18、HarfBuzz ≥8.3、FriBidi ≥1.0.6、fontconfig ≥2.15、GTK4 ≥4.14、libcurl ≥8.5、OpenSSL、libpsl、SQLite、zlib、libseccomp、SDL3；可选视频/音频/WebGL/AVIF/拼写全部可关。
- 子项目：lexbor `c7d7c4a`、QuickJS `6daaa0f`（11 patch）、Wuffs 0.4.0-alpha.13、WAMR 2.4.6、pdfjs 6.5.438。lexbor 单独实测 482,369 C LOC / 382,919 H LOC，纯 C、不依赖 glib/pthread。
- 线程：pthread + GLib GMainContext；引擎/curl/编译/解码/worker/WS/音频/下载多线程。
- CatOS 约束：32 位 i386、PSE 无 PAE、4 GiB 上限；CE 镜像 320 KiB / BSS 256 KiB；64 MB 最小可行、推荐 128–256 MiB；内核任务/互斥锁已有，无 ring3 pthread/futex/condvar；netstack 单连接阻塞；TLS 仅一次性 GET；FAT32 无 fd 模型；canvas 24bpp + 位图字体。

## 4. 最优先阻塞点（排序）

1. **GLib 兼容层缺失（P2，最高杠杆）**：引擎 C 代码面数千处 GLib 容器/字符串/分配调用，是任何引擎模块上 CatOS cc 的前置；建议先做 GString/GPtrArray/GHashTable + 字符串/分配最小集。
2. **CatOS cc 语言子集不足（P1/工具链）**：cc 自举线仅 int/char/void/指针/1 维数组与基础语句表达式，缺 `long`、`typedef`、原型类型、`const`、原子量；Tier-0 上 cc 前必须补这些最小语法。
3. **大用户空间模型缺失（P12/P13，架构级）**：浏览器本体超出 CE 320 KiB 镜像/BSS 上限；需独立 ELF + 动态堆/mmap 区间，属路线图后置项，不塞 CE。
4. **网络事件循环与多句柄（G7，部分已修）**：内核侧非阻塞 RX 钩子已落地；CE 事件循环/多路复用/多句柄/socket syscall 仍缺，cat 式单阻塞 TCP 尚无法承载 curl multi 模型；HTTP/2/WebSocket 后置。
5. **图形/文本外壳（G9/G10）**：无 Cairo/FreeType/HarfBuzz；首轮只能用 canvas 位图 + 位图字体，不追求现代排版。
6. **64 位 / SMP（G13，撞墙）**：不在 32 位单核内模拟；相关需求挂账。
7. ~~G3 单调时钟~~：已落地（CE 槽 106 `clock_ms()`），仅剩格式化/本地化。

## 5. 下一步建议

1. **阶段 A**：在 cc 自举线补最小语法（`long`、`typedef`、基础原型），用一个无依赖纯 C 例程固化 cc↔gcc 双产物比对门禁。
2. **阶段 B（验收目标）**：Tier-0 `ns_datetime`（`src/datetime.c/.h` + `compat/ns-glib-lite.h`）在 CatOS 工具链编译并通过 `build_tier0.c` 断言；宿主侧本轮已通过（`tier0 ns_datetime: OK`）。
3. **阶段 C**：实现 GLib-lite v1（容器 + 字符串 + 单线程同步），用引擎风格用例验收。
4. 之后再按 porting-checklist 阶段 D→E（lexbor URL 子集）→F（网络/外壳）推进；阶段 F 依赖路线图内的网络事件循环与大用户空间模型。
5. Rust 线另开：以 Southstar 为参考评估 `no_std`/分配器/任务 ABI 需求，不在 Northstar 上找 Rust 组件。

## 6. 挂账说明（CatOS-内核问题清单.md）

- 已在分支根目录 `CatOS-内核问题清单.md` 标题下新增小节「v2.96 Northstar 平台缺口（待集成）」，逐条登记 G1–G16 缺口、三态与最小适配接口。
- **本轮已落地的两项小步修复（commit `c4017a09`，仅本分支，待主线门禁并入）**：
  - **G3 单调时钟（已修-内核侧）**：CE ABI 槽 106 `clock_ms()`（append-only），dispatch 返回 `uptime_ms()`（开机单调 ms，不回卷）；适配层映射 GLib `g_get_monotonic_time()` / `CLOCK_MONOTONIC`。改动：`kernel_v25/include/ce_abi.h`、`kernel_v25/src/task.c`（枚举 `SYS_CLOCK_MS`、nargs 0、dispatch case）。回归：`tests/v296_g3_clock_ms_probe.py` → 构建 `.ce` 经 `tests/ce_sim.py` rc=91，日志 `artifacts/review/v296-northstar/g3_clock_ms_probe.log`。
  - **G7 非阻塞 RX（已修-内核侧）**：`netstack.c`/`net.h` 新增 `net_tcp_readable()`、`net_tcp_recv_nb()`，只 drain 已有缓冲、不 poll/yield；既有阻塞 `net_tcp_recv(buf,max,ticks)` 保留。回归：`tests/v296_g7_net_nb_probe.py`（对象编译 + 符号导出 + 非阻塞属性断言），日志 `artifacts/review/v296-northstar/g7_net_nb_probe.log`。
  - 残余：G7 的 CE 事件循环/多路复用/多句柄 socket syscall、G3 的 time 格式化/本地化仍后置。
- 未动工挂账：G1 libc 头/原语、G2 GLib-lite、G4 线程/同步（架构级）、G5 进程信号、G6 fd 文件模型、G8 TLS 流接口、G9 字体 shaping、G10 矢量绘制、G12 ELF/加载器、G13 内存/64 位、G14 压缩、G15 SQLite、G16 沙箱（不适用）。
- 注意：以上两项若并入主线，须在 integ 主线跑完整 build.sh + ISO + guest 回归；本分支不合并、不 push main。

## 7. 风险边界

- 不要把宿主 gcc 通过表述为 CatOS 可编译；阶段 F 之前不称“浏览器可在 CatOS 运行”。
- lexbor 整体 482k C LOC + 编码表 318k，预算需在阶段 E 重新核算，不得按整体引入。
- WAMR/PDF.js/视频/WebGL/AVIF/音频首轮一律 disabled，不纳入预算。
