# Northstar → CatOS 移植清单（可执行）

> 配套文档：`northstar-survey.md`（源码/依赖/规模证据）、`handoff-northstar.md`（交接与阻塞）。
> 基线：CatOS 分支 `research/northstar` @ `b15e33db`（调研 commit `64ca27cf`）；Northstar pin：release tag `1.0.34`（`a435316b`），参考 main `5902bb12`。
> 状态标记：**已有**（CatOS 可直接复用）／**需适配**（有相近能力，需包一层接口）／**缺失**（未实现，需新建）／**部分已修**（v2.96 内核侧已落地，残余后置）。
> 编号映射：本表 P1–P16 与根目录 `CatOS-内核问题清单.md` 的 G1–G16 一一对应（P1=G1 … P16=G16）。

## 1. 总原则

1. **先 leaf 模块，后引擎，再外壳**：不碰 GTK/Cairo/事件循环之前，先让纯计算/解析模块在 CatOS 工具链下编译通过。
2. **GLib 兼容层是第一道闸**：引擎 C 代码面数千处 GLib 调用；在没有最小 GLib-lite 层之前，任何引擎模块都上不了 CatOS cc。
3. **三条工具链线共用同一个验收目标**：cc 自举线、musl/交叉线、未来原生 ELF 线，第一阶段都以“Tier-0 模块可编译 + 可链接 + 自测输出一致”为共同验收，互不提前解锁下一阶段。
4. **架构级撞墙项不正面突破**：64 位地址空间、SMP、多进程隔离在 CatOS 路线图中属撞墙/后置项（见 `docs/developer/14-gap-closure-strategy.md`）；本清单只在 32 位单核、CE/扩展 ABI 边界内推进。

## 2. 平台缺口三态表（CatOS 现状 ↔ Northstar 需求）

| # | 能力域 | Northstar 需要 | CatOS 现状（证据文件） | 三态 | 缺口 / 最小适配接口建议 |
|---|---|---|---|---|---|
| P1 | libc 类型/头 | stdint/stddef/stdarg/stdbool/limits/string/stdio/stdlib/errno/time/locale/math | CE stub 仅少量字符串/atoi；内核 freestanding C99 | **缺失** | 先给适配层提供 `stdint/stddef/stdbool/stdarg` 固定宽度类型 + 字符串原语；stdio 流后置 |
| P2 | GLib 容器/分配 | g_new0/g_free、GString、GArray、GPtrArray、GHashTable、g_strdup/strndup、g_ascii_*、g_strstrip/strsplit | CE alloc/free + brk/mmap；内核 kvmalloc | **缺失** | 新建 `glib-lite` 兼容层：先实现 GString/GPtrArray/GHashTable + 分配/字符串，符号头文件隔离，不引入 GLib 事件循环 |
| P3 | 时间基准 | g_get_monotonic_time、time 格式化 | 内核 tick、`time_str`、CE 槽 106 `clock_ms()`（v2.96 落地） | **部分已修** | 单调时钟槽位已落地：`clock_ms()` 返回开机单调 ms；格式化/本地化后置 |
| P4 | 线程/同步 | pthread_create/join/detach/cancel、GMutex/GCond、atomic refcount、TLS | `task.c` 任务、`lock.c` mutex/wq、`task_signal`；无 ring3 线程/futex/condvar/TLS | **缺失（架构级）** | 首轮单线程模型；引擎内 worker 推迟到“扩展线程 ABI”之后；适配层先以串行队列替代并发 worker |
| P5 | 进程/信号 | fork/exec/wait、信号、worker 进程 | `posix_proc.c` fork/exec/waitpid、`task_signal`；CE spawn/wait | **需适配** | 若需要子进程走现有 task spawn；worker 线程需求不上 ring3 |
| P6 | 文件系统 | POSIX open/close/read/write/seek/stat、目录遍历、路径 | `fs.c` FAT32 行文本 + raw 读写；`fs_enum_entries` | **需适配** | 最小接口：`ns_open/read/write/lseek/stat/close` 包在 fs 助手之上；fd 表在适配层维护 |
| P7 | 网络 | getaddrinfo、socket、connect、send/recv、poll/select、多句柄复用、HTTP/2、WebSocket | `netstack.c` 单连接阻塞 TCP + listen/accept + UDP + DNS + 一次性 GET；v2.96 内核侧非阻塞钩子 `net_tcp_readable/recv_nb` | **部分已修** | 内核侧非阻塞 RX 钩子已落地；CE 事件循环/多路复用/多句柄 socket syscall 后置；HTTP/2、WebSocket 后置 |
| P8 | TLS/密码学 | OpenSSL EVP（AES/哈希/EC）、TLS 流 read/write | `tls.c` AES + 根证书 + 算法，公开仅 `tls_https_get` 一次性 GET | **需适配** | 暴露通用 TLS 流接口（connect/handshake/read/write）；WebCrypto 后置 |
| P9 | 字体/文本 | FreeType 光栅化、HarfBuzz shaping、FriBidi、fontconfig、行内换行 | `font8.c` 8×16 位图 + TTF 子集；`textlayout.c` | **缺失（后置）** | 首轮：位图字体 + 简单折行；shaping/双向/字体匹配后置 |
| P10 | 图形/绘制 | Cairo 矢量路径、帧缓冲合成、Canvas 2D、SVG | `canvas.c` 24bpp pixel/rect/blit；块树 `layout.c`；`chrome.c` 桌面 | **需适配（外壳层）** | 以 canvas blit/rect 承接页面位图；矢量路径/合成层后置；不追求 Cairo 语义等价 |
| P11 | 输入 | 键盘/鼠标事件队列、事件分发 | `input.c` 队列、`mouse.c` 状态、`keyboard`、`pollkey`、`gui_inject_key` | **已有（可复用）** | 浏览器视图从现有输入队列取事件，映射为 Northstar REQ_KEY/REQ_CLICK 类请求 |
| P12 | ELF / 加载器 | 系统动态链接、PIE、LTO、`.so` | CE01 扁平镜像（320 KiB image / 256 KiB BSS）；`dl.c` 内核任务间加载；`mkelf.py` | **缺失（大用户空间模型）** | 浏览器不能走 CE 镜像；需更大 ELF/动态堆模型，路线图后置；首轮仅编译目标不落地为 CE 应用 |
| P13 | 内存模型 | 大堆、mmap、共享缓冲、2 GiB+ 地址空间 | 32 位 PSE 无 PAE、4 GiB 上限；内核堆窗口 32 MiB；CE 512 KiB 窗口 | **缺失（撞墙约束）** | 不在 32 位内模拟 64 位；控制单页面内存预算；超出部分挂账 |
| P14 | 压缩/编码 | zlib、brotli、zstd 内容解码 | `deflate.h` 通道；brotli/zstd 无 | **需适配** | 先核对 deflate 能力；brotli/zstd 后置 |
| P15 | 持久化存储 | SQLite（IndexedDB）、Cookie/缓存分区 | fs 文本/raw 写盘 | **缺失（后置）** | 首轮无 IndexedDB；书签/历史可用 fs 文件兜底 |
| P16 | 硬化/沙箱 | seccomp、Landlock、PR_SET_NO_NEW_PRIVS | 无 seccomp/Landlock 概念 | **不适用** | CatOS 侧不移植过滤器；挂账记录 |

## 3. 移植阶段与验收

### 阶段 A：工具链自举验证（无 Northstar 代码依赖）
- **任务**：确认 cc 自举线 / 交叉线能编译一个无 libc、无 GLib、无堆的纯计算 C 模块；固定 gcc/cc 两套产物比对。
- **验收**：目标模块在宿主 gcc 与 CatOS 工具链下，自测用例输出一致（数值/解析结果）；产物大小、符号有记录。
- **阻塞**：cc 子集缺 `long`、`typedef`、多原型类型、`const` 参数等（见 §4）。
- **依赖**：无。

### 阶段 B：Tier-0 纯 leaf 模块（本清单共同验收目标）
- **任务**：把 Northstar 最干净的 leaf 模块搬入适配树，用最小 GLib 类型 stub 编译，跑自测。
- **验收**：编译 0 警告以上（按 cc 能力放宽）；模块内公开函数在宿主自测用例下结果一致；无外部链接依赖。
- **阻塞**：P1（类型头）、P2 的最小类型 stub。
- **依赖**：阶段 A 通过。

### 阶段 C：GLib-lite 兼容层 v1
- **任务**：实现 GString、GArray、GPtrArray、GHashTable、`g_strdup/strnddup/g_strdup_printf/g_ascii_*`、`g_free/g_new0`、mutex 包装；头文件与实现分离。
- **验收**：一组引擎风格的容器/字符串用例（增删查、大小写、分裂、释放）通过；内存不泄漏（宿主 valgrind 或走查）。
- **阻塞**：P2、P3、P4（同步先单线程）。
- **依赖**：阶段 B。

### 阶段 D：纯引擎核心 leaf 集合
- **任务**：在 GLib-lite 之上编译少量无网络/无图形/无 JS 的引擎模块（字符串/编码辅助、URL 工具、日期、media type 判定等）。
- **验收**：模块集可链接为宿主静态库；自测覆盖解析边界；不引入 curl/gtk/openssl 头。
- **阻塞**：P1、P2、P6（若有路径）。
- **依赖**：阶段 C。

### 阶段 E：lexbor 最小子集（URL/编码）
- **任务**：裁剪 lexbor 只取 `url` + 最小 `encoding`，接 GLib-lite；不编 html/dom/css/selectors。
- **验收**：URL 解析（scheme/host/path/query、百分比编码、IDNA 子集）用例通过；LOC/符号预算有记录。
- **阻塞**：P2、P1；lexbor 编码表 318k LOC 的预算需评估。
- **依赖**：阶段 D。

### 阶段 F：网络与外壳（后置，不在 v2.96 承诺）
- **任务**：单请求 HTTP/TLS 接口对接 netstack/tls；页面位图走 canvas；输入接现有队列。
- **验收**：headless 拉取本地 fixture、文本转储；不追求 CSS 渲染/JS。
- **阻塞**：P7、P8、P10、P12、P13。
- **依赖**：阶段 E + 路线图内的网络事件循环/大用户空间模型。

## 4. 最小可编译模块（共同验收目标）

### 4.1 Tier-0：`ns_datetime`（三条工具链线共同验收目标）

> 三条线（cc 自举 / musl·交叉 / 未来原生 ELF）共用同一个最小可编译模块验收口径，**任一线通过才算该线阶段 A/B 达标**；互不以“宿主 gcc 能编”互相解锁。

- **模块名**：`ns_datetime`（Northstar 日期/时间纯计算模块）。
- **来源**：Northstar `src/datetime.c` + `src/datetime.h`（pin tag `1.0.34` `a435316b`）。
- **选择理由**：无堆分配、无系统调用、无 GLib 容器/分配调用；仅整数数学与字符串解析；唯一 GLib 痕迹是头文件 `<glib.h>` 与实现里的 `gboolean`。
- **文件清单（不可增删被编译单元）**：
  - `src/datetime.c`（138 行）
  - `src/datetime.h`（接口：`ns_dt_floormod / ns_dt_days_from_civil / ns_dt_civil_from_days / ns_dt_days_in_month / ns_dt_iso_weeks_in_year / ns_dt_iso_week1_monday / ns_dt_rd_digits / ns_dt_rd_date / ns_dt_rd_time`）
  - 适配 stub：`compat/ns-glib-lite.h`（`stddef.h` + `typedef int gboolean; typedef long gint64;`；头文件隔离，不引入 GLib 事件循环）
  - 自测 driver：`scripts/build_tier0.c`（宿主 gcc 路径）；cc 线探针 `artifacts/review/v296-cc-northstar/northstar/src/ns_dt_probe.c`（CE 路径，返回码 91）。
- **期望输出（两条路径必须一致通过）**：
  - 宿主 gcc driver：标准输出 `tier0 ns_datetime: OK`（见 `scripts/build_tier0.c` 末尾 `puts`）。
  - CE / cc 线：探针退出码 `rc=91`（探针内置断言全过；首条失败返回对应错误码）。
- **断言基准值（独立复算，不可改动）**：
  - `days_from_civil(1970,1,1) == 0`；`days_from_civil(2000,1,1) == 10957`。
  - 往返：`days_from_civil(2026,12,26)` → `civil_from_days` 还原 `y=2026 m=12 d=26`。
  - 月长/闰年：`days_in_month(2024,2)==29`，`(1900,2)==28`，`(2000,2)==29`，`(2026,2)==28`。
  - 日期解析：`rd_date("2026-12-26")` → 2026/12/26；`rd_date("2026-13-01")` 拒绝（NULL）。
  - 时间解析：`rd_time("12:30:45.500")` → `45045500` ms 午夜起；`rd_time("25:00")` 拒绝（NULL）。
  - ISO 周：`2026 == 53`，`2024 == 52`。
- **命令**：
  - 宿主 gcc（已验证）：
    ```sh
    sh artifacts/review/v296-northstar/scripts/build_tier0.sh
    # 内部：gcc -std=c99 -Wall -Wextra -c datetime.c -o datetime.o + build_tier0.c
    ```
  - cc 自举线（ce_sim 宿主侧，无 QEMU）：
    ```sh
    sh artifacts/review/v296-cc-northstar/scripts/run_probe.sh   # 期望 ns_dt rc=91
    ```
  - 交叉 / 原生 ELF 线：以同一文件清单 + 同一断言基准编译；产物符号与数值结果与宿主 driver 对齐后判过。
- **预计撞到的 C 特性 / 头文件 / 库缺口**：
  - 类型：`long`、`unsigned`、`const char *` 返回原型 —— cc 子集当前仅 int/char/void/指针/1 维数组，**需补 `long` 与原型宽度**（cc 线已在 `b3b07753` 补 cast-long、const-ptr-param；`typedef`/多原型类型仍挂账）。
  - 头文件：`stddef.h`（NULL）由 stub 提供；无 stdio/stdlib/string 依赖。
  - 库：无 libc、无 math、无 pthread 链接。

### 4.2 Tier-1 候选（GLib-lite v1 之后再上）

| 模块 | 文件 | GLib 依赖点 | 备注 |
|---|---|---|---|
| media types | `src/media_types.c/.h` | g_ascii_strdown/g_free/g_strdup/g_strfreev/g_strsplit/g_strstrip | MIME 判定，字符串密集 |
| download name | `src/download_name.c/.h` | GString、UTF8 遍历、g_string_* | 需 UTF8/字符串层 |
| fetch policy | `src/fetch_policy.c/.h` | atomic refcount、g_strdup/concat/printf | 原子量先单线程替代 |
| i18n | `src/i18n.c/.h` | 哈希表/数组/文件读取/环境 | 依赖文件层，后置 |

### 4.3 Tier-2：lexbor URL 子集

- 来源：lexbor `source/lexbor/url/url.c`（6,910 LOC）+ `core` 必要部分；编码表按需裁剪。
- 接口：WHATWG URL 解析/规范化/百分比编码。
- 阻塞：GLib-lite 字符串层、编译预算（lexbor 整体 482k C LOC，只取 url/core/最小 encoding）。

## 5. 风险与止损

- **GLib 渗透度被低估**：若统计显示引擎模块离开 GLib 后改写量过大，止损线为“只编译数据/算法纯函数层，容器与字符串由 CatOS 适配层重写”，不逐行移植 GLib 调用。
- **预算超支**：CE 镜像 320 KiB / BSS 256 KiB 无法承载浏览器；任何超出 CE 模型的产物都挂账为“需要大用户空间 ELF 模型”，不强行塞 CE。
- **64 位 / SMP 不正面做**：相关需求一律登记挂账，不在 32 位单核内核内模拟。
- **不宣称可运行**：阶段 F 之前，交付物只表述为“编译/自测通过”，不表述为“浏览器可在 CatOS 运行”。
